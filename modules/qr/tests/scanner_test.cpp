#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

#include "hmi/goapi/api_key_store.hpp"
#include "hmi/qr/scanner.hpp"
#include "qr/scan_worker.hpp"
#include "qr_fixtures.hpp"

namespace {

using namespace hmi;
using namespace hmi::qr;
using namespace hmi::qr::fixtures;

class Frame {
 public:
  static constexpr unsigned kSide = Scanner::kScanWidth;
  static constexpr unsigned kMargin = 52;
  explicit Frame(unsigned side = kSide)
      : side_(side), stride_((side + 2 * kMargin) * 2 + 4), pixels_(side_ * stride_, 255) {}

  template<std::size_t Size>
  void draw(const std::string_view (&matrix)[Size], unsigned left, unsigned top, unsigned scale,
            bool rotated = false) {
    for (unsigned y = 0; y < Size * scale; ++y) {
      for (unsigned x = 0; x < Size * scale; ++x) {
        const bool dark = matrix[y / scale][x / scale] == '1';
        put(rotated ? side_ - 1 - (top + y) : left + x,
            rotated ? left + x : top + y, dark);
      }
    }
  }

  void put(unsigned x, unsigned y, bool dark) {
    const auto offset = y * stride_ + (x + kMargin) * 2;
    pixels_[offset] = pixels_[offset + 1] = dark ? 0 : 255;
  }

  void shade(unsigned x, unsigned y, std::uint8_t gray) {
    const auto offset = y * stride_ + (x + kMargin) * 2;
    const auto pixel = static_cast<std::uint16_t>(
        ((gray >> 3) << 11) | ((gray >> 2) << 5) | (gray >> 3));
    pixels_[offset] = static_cast<std::uint8_t>(pixel);
    pixels_[offset + 1] = static_cast<std::uint8_t>(pixel >> 8);
  }

  camera::CameraFrameLease borrow(bool invalid = false) noexcept {
    assert(!outstanding);
    outstanding = true;
    return {{pixels_.data(), invalid ? 5U : pixels_.size(), 1,
             static_cast<std::uint16_t>(side_ + 2 * kMargin),
             static_cast<std::uint16_t>(side_), stride_},
        this, [](void* owner, std::uint32_t id) noexcept {
          auto& frame = *static_cast<Frame*>(owner);
          assert(id == 1 && frame.outstanding);
          frame.outstanding = false;
          ++frame.returns;
        }};
  }

  bool outstanding = false;
  unsigned returns = 0;

 private:
  unsigned side_;
  std::size_t stride_;
  std::vector<std::uint8_t> pixels_;
};

bool accept_job(void*) noexcept { return true; }
bool reject_job(void*) noexcept { return false; }

void expect(Scanner& scanner, Frame& frame, ScanStatus status) {
  const auto returned = frame.returns;
  assert(scanner.submit(frame.borrow()) == SubmitStatus::accepted);
  assert(!frame.outstanding && frame.returns == returned + 1);
  scanner.run_pending();
  ScanResult result;
  assert(scanner.take(result) && result.status() == status);
  if (status != ScanStatus::text) assert(result.text().empty());
  assert(!scanner.take(result));
}

void test_payloads() {
  Scanner scanner(nullptr, accept_job);
  Frame rotated;
  rotated.draw(kGoKey, 32, 32, 5, true);
  assert(scanner.submit(rotated.borrow()) == SubmitStatus::accepted && rotated.returns == 1);
  scanner.run_pending();
  ScanResult result;
  assert(scanner.take(result) && result.status() == ScanStatus::text && goapi::valid_api_key(result.text()));
  assert(result.text() == "go_data_0123456789012345678901234567890123456789AbCdEfGh");

  Frame dual;
  dual.draw(kText, 20, 90, 4);
  dual.draw(kText, 175, 90, 4);
  expect(scanner, dual, ScanStatus::multiple);
  Frame binary;
  binary.draw(kBinary, 25, 25, 8);
  expect(scanner, binary, ScanStatus::unsupported_payload);
  Frame oversized;
  oversized.draw(kOversize, 20, 20, 5);
  expect(scanner, oversized, ScanStatus::unsupported_payload);
  Frame damaged;
  damaged.draw(kGoKey, 32, 32, 5);
  for (unsigned y = 85; y < 235; ++y)
    for (unsigned x = 85; x < 235; ++x) damaged.put(x, y, false);
  assert(scanner.submit(damaged.borrow()) == SubmitStatus::accepted);
  scanner.run_pending();
  assert(scanner.take(result) && result.status() != ScanStatus::text && result.text().empty());
}

void test_cancel_and_reuse() {
  Scanner scanner(nullptr, accept_job);
  Frame frame;
  frame.draw(kText, 25, 25, 8);
  ScanResult result;
  for (unsigned i = 0; i < 12; ++i) {
    assert(scanner.submit(frame.borrow()) == SubmitStatus::accepted && !frame.outstanding);
    assert(scanner.submit(frame.borrow()) == SubmitStatus::busy && !frame.outstanding);
    scanner.cancel();
    assert(!scanner.take(result));
    scanner.run_pending();
    assert(!scanner.take(result));
    assert(scanner.submit(frame.borrow()) == SubmitStatus::accepted);
    scanner.run_pending();
    scanner.cancel();
    assert(!scanner.take(result));
  }
  expect(scanner, frame, ScanStatus::text);
  assert(scanner.submit(frame.borrow(true)) == SubmitStatus::invalid_frame && !frame.outstanding);
  Scanner unavailable(nullptr, reject_job);
  assert(unavailable.submit(frame.borrow()) == SubmitStatus::unavailable && !frame.outstanding);
  assert(!unavailable.take(result));
}

void test_uneven_lighting() {
  Scanner scanner(nullptr, accept_job);
  Frame frame;
  constexpr unsigned origin = 60;
  constexpr unsigned pitch = 7;
  constexpr unsigned end = origin + std::size(kGoKey) * pitch;
  for (unsigned y = 0; y < Frame::kSide; ++y) {
    for (unsigned x = 0; x < Frame::kSide; ++x) {
      const bool dark = x >= origin && x < end && y >= origin && y < end &&
          kGoKey[(y - origin) / pitch][(x - origin) / pitch] == '1';
      frame.shade(x, y, static_cast<std::uint8_t>(30U + x / 3U + (dark ? 0U : 33U)));
    }
  }
  assert(scanner.submit(frame.borrow()) == SubmitStatus::accepted && !frame.outstanding);
  scanner.run_pending();
  ScanResult result;
  assert(scanner.take(result) && result.status() == ScanStatus::text && result.used_local_threshold());
  assert(goapi::valid_api_key(result.text()));
}

void test_windows_worker() {
  platform::QrScanWorker worker;
  Frame frame;
  frame.draw(kText, 25, 25, 8);
  auto& scanner = worker.scanner();
  assert(scanner.submit(frame.borrow()) == SubmitStatus::accepted && !frame.outstanding);
  ScanResult result;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (!scanner.take(result) && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  assert(result.status() == ScanStatus::text && result.text() == "QR scanner fixture");
}

void test_scan_resolutions() {
  Scanner scanner(nullptr, accept_job);
  Frame native_frame(728);
  native_frame.draw(kGoKey, 168, 168, 8, true);
  ScanResult result;
  for (const auto resolution : {ScanResolution::standard, ScanResolution::high, ScanResolution::standard}) {
    assert(scanner.submit(native_frame.borrow(), resolution) == SubmitStatus::accepted);
    assert(!native_frame.outstanding);
    scanner.run_pending();
    assert(scanner.take(result));
    if (result.status() != ScanStatus::text) {
      std::fprintf(stderr, "%u px scan status: %u\n",
                   static_cast<unsigned>(resolution), static_cast<unsigned>(result.status()));
    }
    assert(result.status() == ScanStatus::text && goapi::valid_api_key(result.text()));
  }
}

}  // namespace

int main() {
  test_payloads();
  test_cancel_and_reuse();
  test_uneven_lighting();
  test_scan_resolutions();
  test_windows_worker();
}
