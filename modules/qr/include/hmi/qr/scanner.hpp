#pragma once

#include <array>
#include <atomic>
#include <string_view>

#include "hmi/camera/camera_frame_lease.hpp"

namespace hmi::qr {

enum class ScanStatus : std::uint8_t { no_code, text, unreadable, multiple, unsupported_payload };
enum class SubmitStatus : std::uint8_t { accepted, busy, invalid_frame, unavailable };
enum class ScanResolution : unsigned { standard = 480U, high = 640U };

/** 한 프레임에서 읽은 인쇄 가능한 ASCII 결과다. 내용은 다음 clear 또는 파괴까지 유효하다. */
class ScanResult {
 public:
  static constexpr std::size_t kTextCapacity = 128U;
  ScanResult() = default;
  ~ScanResult() { clear(); }
  ScanResult(const ScanResult&) = delete;
  ScanResult& operator=(const ScanResult&) = delete;

  [[nodiscard]] ScanStatus status() const noexcept { return status_; }
  [[nodiscard]] std::string_view text() const noexcept { return {text_.data(), length_}; }
  [[nodiscard]] bool used_local_threshold() const noexcept { return used_local_threshold_; }
  void clear() noexcept;

 private:
  friend class Scanner;
  std::array<char, kTextCapacity> text_{};
  std::size_t length_ = 0U;
  ScanStatus status_ = ScanStatus::no_code;
  bool used_local_threshold_ = false;
};

/**
 * 카메라 lease를 제출 호출 안에서 돌려주고 복사한 중앙 화면 한 장만 작업자에 전달한다.
 * submit·take·cancel은 한 호출 태스크에서 쓰며, 작업자는 run_pending만 호출한다.
 * Scanner를 파괴하기 전에 작업자를 먼저 종료해야 한다.
 */
class Scanner {
 public:
  using Dispatch = bool (*)(void* context) noexcept;
  static constexpr unsigned kScanWidth = static_cast<unsigned>(ScanResolution::standard);
  Scanner(void* context, Dispatch dispatch) noexcept : context_(context), dispatch_(dispatch) {}
  ~Scanner();
  Scanner(const Scanner&) = delete;
  Scanner& operator=(const Scanner&) = delete;

  [[nodiscard]] SubmitStatus submit(camera::CameraFrameLease&& source,
                                     ScanResolution resolution = ScanResolution::standard) noexcept;
  [[nodiscard]] bool take(ScanResult& result) noexcept;
  void cancel() noexcept;
  void run_pending() noexcept;

 private:
  enum class State : std::uint8_t { idle, pending, running, cancelled, ready };
  struct Scratch;
  [[nodiscard]] bool prepare(ScanResolution resolution) noexcept;
  [[nodiscard]] ScanStatus decode() noexcept;
  void clear_image() noexcept;

  void* context_;
  Dispatch dispatch_;
  Scratch* scratch_ = nullptr;
  ScanResult result_;
  std::atomic<State> state_{State::idle};
};

}  // namespace hmi::qr
