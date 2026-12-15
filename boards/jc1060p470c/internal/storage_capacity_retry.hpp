#pragma once

namespace hmi::boards::jc1060p470c::internal {

/** 호출자가 매체를 독점한 동안 조회 실패에만 한 번 재마운트한다. */
template <typename Read, typename Remount>
bool read_capacity_with_retry(Read read, Remount remount) noexcept {
  return read() || (remount() && read());
}

}  // namespace hmi::boards::jc1060p470c::internal
