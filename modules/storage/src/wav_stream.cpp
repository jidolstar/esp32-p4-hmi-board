#include "hmi/storage/wav_stream.hpp"

#include <algorithm>
#include <climits>

namespace hmi::storage {
namespace {
constexpr auto kRate = hmi::audio::PreviewClip::kSampleRate;
}

void WavStream::reset() noexcept {
  close();
  info_ = {};
  write_.store(0, std::memory_order_relaxed);
  read_.store(0, std::memory_order_relaxed);
  input_size_ = input_at_ = 0;
  bytes_left_ = sample_ticks_ = 0;
  total_frames_ = 0;
  status_.store(WavStatus::loading, std::memory_order_release);
}

bool WavStream::read_at(void *context, std::uint64_t offset, std::uint8_t *data, std::size_t size) {
  auto *file = static_cast<std::FILE *>(context);
  return offset <= LONG_MAX && std::fseek(file, static_cast<long>(offset), SEEK_SET) == 0 &&
         std::fread(data, 1, size, file) == size;
}

void WavStream::open(std::FILE *file) noexcept {
  file_ = file;
  if (!file_) {
    fail(WavStatus::missing);
    return;
  }
  const long size = std::fseek(file_, 0, SEEK_END) == 0 ? std::ftell(file_) : -1L;
  if (size < 0) {
    fail(WavStatus::read_failed);
    return;
  }
  const auto parsed = parse_wav(read_at, file_, static_cast<std::uint64_t>(size), info_);
  if (parsed != WavResult::ok) {
    fail(std::ferror(file_) ? WavStatus::read_failed :
         parsed == WavResult::unsupported ? WavStatus::unsupported : WavStatus::invalid);
    return;
  }
  total_frames_ = static_cast<std::size_t>(
      std::uint64_t{info_.data_bytes / wav_frame_bytes(info_)} * kRate / info_.sample_rate);
  if (!total_frames_) {
    fail(WavStatus::invalid);
    return;
  }
  if (std::fseek(file_, static_cast<long>(info_.data_offset), SEEK_SET) != 0) {
    fail(WavStatus::read_failed);
    return;
  }
  bytes_left_ = info_.data_bytes;
}

bool WavStream::next_sample() noexcept {
  if (input_at_ == input_size_) {
    const auto count = std::min<std::size_t>(input_.size(), bytes_left_);
    if (!count || std::fread(input_.data(), 1, count, file_) != count) {
      return false;
    }
    bytes_left_ -= count;
    input_size_ = count;
    input_at_ = 0;
  }
  source_sample_ = wav_mono_sample(input_.data() + input_at_, info_);
  input_at_ += wav_frame_bytes(info_);
  sample_ticks_ = kRate;
  return true;
}

void WavStream::fill() noexcept {
  if (!file_) {
    return;
  }
  auto write = write_.load(std::memory_order_relaxed);
  const auto read = read_.load(std::memory_order_acquire);
  const auto count = std::min<std::size_t>({kQueueFrames - (write - read), total_frames_ - write, 1024});
  for (std::size_t index = 0; index < count; ++index) {
    // 출력 구간과 겹치는 원본 샘플을 길이로 가중 평균한다. 버퍼 경계에서도 위상을 유지한다.
    std::int32_t sum = 0;
    for (auto remaining = info_.sample_rate; remaining != 0;) {
      if (!sample_ticks_ && !next_sample()) {
        fail(WavStatus::read_failed);
        return;
      }
      const auto take = std::min(sample_ticks_, remaining);
      sum += source_sample_ * static_cast<std::int32_t>(take);
      sample_ticks_ -= take;
      remaining -= take;
    }
    pcm_[write++ % kQueueFrames] = static_cast<std::int16_t>(sum / static_cast<std::int32_t>(info_.sample_rate));
  }
  write_.store(write, std::memory_order_release);
  if (write == total_frames_) {
    close();
  }
  if (write >= 2048 || write == total_frames_) {
    status_.store(WavStatus::ready, std::memory_order_release);
  }
}

std::size_t WavStream::peek(std::int16_t *out, std::size_t capacity) const noexcept {
  const auto read = read_.load(std::memory_order_relaxed);
  const auto write = write_.load(std::memory_order_acquire);
  const auto count = std::min<std::size_t>(capacity, write - read);
  for (std::size_t index = 0; index < count; ++index) {
    out[index] = pcm_[(read + index) % kQueueFrames];
  }
  return count;
}

hmi::audio::PcmStream WavStream::stream() noexcept {
  if (status() != WavStatus::ready) {
    return {};
  }
  return {this, total_frames_,
          [](void *self, std::int16_t *out, std::size_t count) {
            return static_cast<WavStream *>(self)->peek(out, count);
          },
          [](void *self, std::size_t count) {
            static_cast<WavStream *>(self)->read_.fetch_add(count, std::memory_order_release);
          }};
}

void WavStream::fail(WavStatus status) noexcept {
  close();
  status_.store(status, std::memory_order_release);
}

void WavStream::close() noexcept {
  if (file_) {
    std::fclose(file_);
    file_ = nullptr;
  }
}

}  // namespace hmi::storage
