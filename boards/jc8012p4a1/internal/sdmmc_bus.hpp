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

/** FAT 용량 조회를 직렬화하며 500 ms 후 다음 SD 명령을 중단한다. */
class BoundedSdmmcSession {
 public:
  BoundedSdmmcSession() noexcept;
  ~BoundedSdmmcSession();
  [[nodiscard]] bool timed_out() const noexcept { return timed_out_; }

 private:
  SdmmcBusGuard guard_;
  bool timed_out_ = false;
};

}  // namespace hmi::boards::jc8012p4a1::internal
