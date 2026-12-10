#pragma once

namespace hmi::boards::jc8012p4a1::internal {

/** TF 슬롯의 마운트·해제 전체가 Hosted 전송과 겹치지 않도록 보호한다. */
class SdmmcBusGuard {
 public:
  SdmmcBusGuard() noexcept;
  ~SdmmcBusGuard();
  SdmmcBusGuard(const SdmmcBusGuard &) = delete;
  SdmmcBusGuard &operator=(const SdmmcBusGuard &) = delete;
};

}  // namespace hmi::boards::jc8012p4a1::internal
