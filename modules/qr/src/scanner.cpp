#include "hmi/qr/scanner.hpp"

#include <algorithm>
#include <cstring>
#include <new>

#include "hmi/camera/rgb565_frame.hpp"
#include "third_party/quirc/quirc.h"

namespace hmi::qr {
namespace {

constexpr unsigned kMaxScanWidth = static_cast<unsigned>(ScanResolution::high);

void wipe(void* memory, std::size_t size) noexcept {
  auto* bytes = static_cast<volatile std::uint8_t*>(memory);
  while (size--) *bytes++ = 0U;
}

void grayscale_crop(const camera::CameraFrameView& frame, std::uint8_t* destination,
                     unsigned width) noexcept {
  const unsigned span = std::min(frame.width, frame.height);
  const unsigned left = (frame.width - span) / 2U;
  const unsigned top = (frame.height - span) / 2U;
  for (unsigned y = 0; y < width; ++y) {
    const auto* row = frame.pixels + (top + y * span / width) * frame.stride_bytes;
    for (unsigned x = 0; x < width; ++x) {
      const auto* pixel = row + 2U * (left + x * span / width);
      const unsigned rgb = pixel[0] | (static_cast<unsigned>(pixel[1]) << 8);
      const unsigned red = ((rgb >> 11) & 31U) << 3;
      const unsigned green = ((rgb >> 5) & 63U) << 2;
      const unsigned blue = (rgb & 31U) << 3;
      *destination++ = static_cast<std::uint8_t>((77U * red + 150U * green + 29U * blue) >> 8);
    }
  }
}

/** 화면 중앙과 가장자리의 밝기가 다를 때 주변 밝기와 비교해 QR의 흑백 대비를 복원한다. */
void threshold_locally(const std::uint8_t* gray, std::uint8_t* output, unsigned width) noexcept {
  const unsigned radius = width / 20U;
  constexpr unsigned noise_margin = 5U;
  std::array<unsigned, kMaxScanWidth> columns{};
  for (unsigned y = 0U; y <= radius; ++y) {
    for (unsigned x = 0U; x < width; ++x) columns[x] += gray[y * width + x];
  }
  for (unsigned y = 0U; y < width; ++y) {
    const unsigned top = y > radius ? y - radius : 0U;
    const unsigned bottom = std::min(y + radius, width - 1U);
    const unsigned rows = bottom - top + 1U;
    unsigned sum = 0U;
    for (unsigned x = 0U; x <= radius; ++x) sum += columns[x];
    for (unsigned x = 0U; x < width; ++x) {
      const unsigned left = x > radius ? x - radius : 0U;
      const unsigned right = std::min(x + radius, width - 1U);
      const unsigned area = rows * (right - left + 1U);
      const auto index = y * width + x;
      output[index] = (gray[index] + noise_margin) * area < sum ? 0U : 255U;
      if (x >= radius) sum -= columns[left];
      if (right + 1U < width) sum += columns[right + 1U];
    }
    for (unsigned x = 0U; x < width; ++x) {
      if (y >= radius) columns[x] -= gray[top * width + x];
      if (bottom + 1U < width) columns[x] += gray[(bottom + 1U) * width + x];
    }
  }
}

}  // namespace

struct Scanner::Scratch {
  explicit Scratch(unsigned side) noexcept : width(side) {}
  [[nodiscard]] std::size_t bytes() const noexcept { return static_cast<std::size_t>(width) * width; }
  const unsigned width;
  quirc* decoder = nullptr;
  quirc_code code;
  quirc_data data;
  std::uint8_t* gray = nullptr;
  ~Scratch() {
    if (decoder) quirc_destroy(decoder);
    delete[] gray;
    wipe(&code, sizeof(code));
    wipe(&data, sizeof(data));
  }
};

void ScanResult::clear() noexcept {
  wipe(text_.data(), text_.size());
  length_ = 0;
  status_ = ScanStatus::no_code;
  used_local_threshold_ = false;
}

Scanner::~Scanner() {
  clear_image();
  delete scratch_;
}

bool Scanner::prepare(ScanResolution resolution) noexcept {
  if (resolution != ScanResolution::standard && resolution != ScanResolution::high) return false;
  const auto width = static_cast<unsigned>(resolution);
  if (scratch_ && scratch_->width == width) return true;
  clear_image();
  delete scratch_;
  scratch_ = nullptr;
  auto* scratch = new (std::nothrow) Scratch(width);
  if (!scratch) return false;
  scratch->decoder = quirc_new();
  scratch->gray = new (std::nothrow) std::uint8_t[scratch->bytes()];
  if (!scratch->decoder || !scratch->gray || quirc_resize(scratch->decoder, width, width) < 0) {
    delete scratch;
    return false;
  }
  scratch_ = scratch;
  return true;
}

SubmitStatus Scanner::submit(camera::CameraFrameLease&& source, ScanResolution resolution) noexcept {
  auto frame = std::move(source);
  if (state_.load(std::memory_order_acquire) != State::idle) return SubmitStatus::busy;
  if (!frame || !camera::valid_rgb565(frame.view())) return SubmitStatus::invalid_frame;
  if (!dispatch_ || !prepare(resolution)) return SubmitStatus::unavailable;
  grayscale_crop(frame.view(), scratch_->gray, scratch_->width);
  frame.reset();
  state_.store(State::pending, std::memory_order_release);
  if (dispatch_(context_)) return SubmitStatus::accepted;
  clear_image();
  state_.store(State::idle, std::memory_order_release);
  return SubmitStatus::unavailable;
}

bool Scanner::take(ScanResult& result) noexcept {
  if (state_.load(std::memory_order_acquire) != State::ready) return false;
  result.status_ = result_.status_;
  result.used_local_threshold_ = result_.used_local_threshold_;
  result.length_ = result_.length_;
  result.text_ = result_.text_;
  result_.clear();
  state_.store(State::idle, std::memory_order_release);
  return true;
}

void Scanner::cancel() noexcept {
  auto state = state_.load(std::memory_order_acquire);
  while (state == State::pending || state == State::running) {
    if (state_.compare_exchange_weak(state, State::cancelled, std::memory_order_acq_rel)) return;
  }
  if (state == State::cancelled) return;
  result_.clear();
  delete scratch_;
  scratch_ = nullptr;
  state_.store(State::idle, std::memory_order_release);
}

void Scanner::run_pending() noexcept {
  auto state = State::pending;
  if (state_.compare_exchange_strong(state, State::running, std::memory_order_acq_rel)) {
    auto& scratch = *scratch_;
    auto* image = quirc_begin(scratch.decoder, nullptr, nullptr);
    std::memcpy(image, scratch.gray, scratch.bytes());
    result_.status_ = decode();
    if ((result_.status_ == ScanStatus::no_code || result_.status_ == ScanStatus::unreadable) &&
        state_.load(std::memory_order_acquire) == State::running) {
      threshold_locally(scratch.gray, quirc_begin(scratch.decoder, nullptr, nullptr), scratch.width);
      const auto recovered = decode();
      if (recovered != ScanStatus::no_code) {
        result_.status_ = recovered;
        result_.used_local_threshold_ = true;
      }
    }
    clear_image();
    state = State::running;
    if (state_.compare_exchange_strong(state, State::ready, std::memory_order_acq_rel)) return;
  } else if (state != State::cancelled) {
    return;
  } else {
    clear_image();
  }
  result_.clear();
  delete scratch_;
  scratch_ = nullptr;
  state_.store(State::idle, std::memory_order_release);
}

void Scanner::clear_image() noexcept {
  if (!scratch_) return;
  wipe(quirc_begin(scratch_->decoder, nullptr, nullptr), scratch_->bytes());
  wipe(scratch_->gray, scratch_->bytes());
}

ScanStatus Scanner::decode() noexcept {
  // quirc v1.2의 begin/end 및 반전 재시도 순서를 사용한다.
  // https://github.com/dlbeer/quirc/blob/542848dd6b9b0eaa9587bbf25b9bc67bd8a71fca/README.md
  auto& scratch = *scratch_;
  quirc_end(scratch.decoder);
  const int count = quirc_count(scratch.decoder);
  if (!count) return ScanStatus::no_code;
  if (count > 1) return ScanStatus::multiple;
  quirc_extract(scratch.decoder, 0, &scratch.code);
  auto error = quirc_decode(&scratch.code, &scratch.data);
  if (error == QUIRC_ERROR_DATA_ECC) {
    quirc_flip(&scratch.code);
    error = quirc_decode(&scratch.code, &scratch.data);
  }
  auto status = ScanStatus::unreadable;
  if (error == QUIRC_SUCCESS) {
    const int length = scratch.data.payload_len;
    const auto* payload = scratch.data.payload;
    status = ScanStatus::unsupported_payload;
    if (length > 0 && static_cast<std::size_t>(length) <= result_.text_.size() &&
        std::all_of(payload, payload + length, [](std::uint8_t c) { return c >= 0x20 && c <= 0x7E; })) {
      result_.length_ = static_cast<std::size_t>(length);
      std::memcpy(result_.text_.data(), payload, result_.length_);
      status = ScanStatus::text;
    }
  }
  wipe(&scratch.code, sizeof(scratch.code));
  wipe(&scratch.data, sizeof(scratch.data));
  return status;
}

}  // namespace hmi::qr
