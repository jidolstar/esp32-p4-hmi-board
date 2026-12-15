#pragma once

#include <atomic>
#include <cstdint>

#include "usb_msc_driver.hpp"

namespace hmi::boards::jc1060p470c::internal {

enum class UsbBusSignal : std::uint8_t { started, stopped, suspended, resumed };

/** 콜백의 I/O 예약과 저장소 작업자의 반환 결정을 하나의 atomic word로 직렬화한다. */
class UsbMscEventState {
 public:
  void start_session() noexcept {
    state_.store(kActive | kMedia, std::memory_order_release);
    mark_event();
  }
  void finish_close() noexcept { change(kActive, 0U); }

  [[nodiscard]] bool try_begin_io() noexcept { return note_host(kOneFlight); }
  void end_io() noexcept { state_.fetch_sub(kOneFlight, std::memory_order_acq_rel); }

  /** 승인된 닫기는 콜백 종료 대기 시간이 초과된 뒤에도 재개할 수 있다. */
  [[nodiscard]] bool begin_close() noexcept {
    auto current = state_.load(std::memory_order_acquire);
    while (can_release(current)) {
      if (state_.compare_exchange_weak(current, current & ~kMedia, std::memory_order_acq_rel)) {
        mark_event();
        return true;
      }
    }
    return false;
  }

  template <typename NotifyEject>
  bool on_start_stop(bool start, bool load_eject, NotifyEject notify_eject) noexcept {
    if (start) return note_host(0U);
    if (!load_eject) return true;
    auto current = state_.load(std::memory_order_acquire);
    while ((current & (kActive | kMedia)) == (kActive | kMedia) &&
           (current >> kFlightShift) != 0xffffU) {
      const auto next = ((current & ~(kHostActive | kMedia)) | kEjected) + kOneFlight;
      if (state_.compare_exchange_weak(current, next, std::memory_order_acq_rel)) {
        mark_event();
        // SDK의 매체 상태 통지가 끝나기 전에는 작업자가 LUN을 해제할 수 없다.
        notify_eject();
        end_io();
        break;
      }
    }
    return true;
  }

  void on_bus_signal(UsbBusSignal signal) noexcept {
    switch (signal) {
      case UsbBusSignal::started: change(kStopped, kStarted); break;
      case UsbBusSignal::stopped: change(kStarted | kSuspended | kHostActive, kStopped); break;
      case UsbBusSignal::suspended: change(0U, kSuspended); break;
      case UsbBusSignal::resumed: change(kSuspended, 0U); break;
    }
  }
  void set_io_error() noexcept { change(0U, kIoError); }

  [[nodiscard]] UsbMscDriverSnapshot snapshot() const noexcept {
    const auto state = state_.load(std::memory_order_acquire);
    return {has(state, kActive), has(state, kMedia), has(state, kHostSeen),
            has(state, kHostActive), has(state, kEjected), has(state, kStarted),
            has(state, kStopped), has(state, kSuspended), has(state, kIoError),
            state >> kFlightShift, event_revision_.load(std::memory_order_acquire),
            can_release(state)};
  }

 private:
  static constexpr std::uint32_t kActive = 1U << 0;
  static constexpr std::uint32_t kMedia = 1U << 1;
  static constexpr std::uint32_t kHostSeen = 1U << 2;
  static constexpr std::uint32_t kHostActive = 1U << 3;
  static constexpr std::uint32_t kEjected = 1U << 4;
  static constexpr std::uint32_t kStarted = 1U << 5;
  static constexpr std::uint32_t kStopped = 1U << 6;
  static constexpr std::uint32_t kSuspended = 1U << 7;
  static constexpr std::uint32_t kIoError = 1U << 8;
  static constexpr unsigned kFlightShift = 16;
  static constexpr std::uint32_t kOneFlight = 1U << kFlightShift;

  static bool has(std::uint32_t state, std::uint32_t bit) noexcept { return (state & bit) != 0U; }
  static bool can_release(std::uint32_t state) noexcept {
    return (state & (kActive | kHostActive)) == kActive;
  }

  bool note_host(std::uint32_t reserve) noexcept {
    auto current = state_.load(std::memory_order_acquire);
    while ((current & (kActive | kMedia | kStopped)) == (kActive | kMedia) &&
           (current >> kFlightShift) != 0xffffU) {
      const auto next = (current | kHostSeen | kHostActive) + reserve;
      if (state_.compare_exchange_weak(current, next, std::memory_order_acq_rel)) {
        mark_event();
        return true;
      }
    }
    return false;
  }

  void change(std::uint32_t clear, std::uint32_t set) noexcept {
    auto current = state_.load(std::memory_order_acquire);
    while (has(current, kActive)) {
      if (state_.compare_exchange_weak(current, (current & ~clear) | set,
                                       std::memory_order_acq_rel)) {
        mark_event();
        return;
      }
    }
  }
  void mark_event() noexcept { event_revision_.fetch_add(1U, std::memory_order_relaxed); }
  std::atomic<std::uint32_t> state_{0U};
  std::atomic<std::uint32_t> event_revision_{0U};
};

}  // namespace hmi::boards::jc1060p470c::internal
