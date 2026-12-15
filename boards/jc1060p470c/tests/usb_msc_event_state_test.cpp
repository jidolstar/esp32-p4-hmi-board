#include <cassert>

#include "boards/jc1060p470c/internal/usb_msc_event_state.hpp"

using hmi::boards::jc1060p470c::internal::UsbBusSignal;
using hmi::boards::jc1060p470c::internal::UsbMscEventState;

int main() {
  UsbMscEventState state;
  const auto no_notification = [] {};
  state.start_session();
  state.on_bus_signal(UsbBusSignal::started);
  assert(state.snapshot().usb_started && !state.snapshot().host_seen);
  assert(state.snapshot().can_release);

  // 실제 접근 뒤에는 suspend 또는 일반 STOP이 반환을 허용하지 않는다.
  assert(state.try_begin_io());
  assert(state.snapshot().in_flight == 1U);
  assert(state.snapshot().host_seen && state.snapshot().host_active);
  state.on_bus_signal(UsbBusSignal::suspended);
  assert(state.snapshot().suspended);
  assert(state.on_start_stop(false, false, no_notification));
  assert(!state.begin_close());
  state.on_bus_signal(UsbBusSignal::resumed);
  assert(!state.snapshot().suspended);

  // 안전 제거가 새 요청을 막고, 이미 진행 중인 콜백은 반납할 수 있다.
  assert(state.on_start_stop(false, true, [&] {
    assert(state.snapshot().in_flight == 2U);
    assert(state.begin_close());
    assert(!state.try_begin_io());
  }));
  assert(state.snapshot().host_ejected && !state.snapshot().media_present);
  assert(state.snapshot().can_release && state.begin_close());
  assert(!state.try_begin_io() && !state.on_start_stop(true, true, no_notification));
  assert(state.snapshot().in_flight == 1U);
  state.end_io();
  assert(state.begin_close() && state.snapshot().in_flight == 0U);
  state.finish_close();
  assert(!state.snapshot().active);

  // 다음 공유의 케이블 재연결은 지난 안전 제거 상태를 사용하지 않는다.
  state.start_session();
  assert(!state.snapshot().host_ejected && !state.snapshot().host_seen);
  assert(state.try_begin_io());
  state.end_io();
  state.on_bus_signal(UsbBusSignal::stopped);
  assert(state.snapshot().usb_stopped && state.snapshot().can_release);
  assert(!state.try_begin_io());
  state.on_bus_signal(UsbBusSignal::started);
  assert(state.try_begin_io());
  assert(!state.begin_close());
  state.end_io();

  state.start_session();
  assert(state.begin_close());
  state.on_bus_signal(UsbBusSignal::started);
  assert(!state.try_begin_io());
}
