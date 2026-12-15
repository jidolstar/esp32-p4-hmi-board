#pragma once

#include "hmi/storage/storage_access_port.hpp"

namespace hmi::storage {

/**
 * 앱에 저장소 작업을 제공하고 확인된 소유권과 SD 재생 대여 상태로 전환을 제한한다.
 * 호스트의 플랫폼 포트를 빌린다. 호출과 상태 조회는 앱의 실행 스레드에서 수행한다.
 */
class StorageAccessController final : public StorageAccessPort {
 public:
  explicit StorageAccessController(StorageAccessPort& port) noexcept : port_(port) {}

  bool request(StorageOperation operation) noexcept override;
  [[nodiscard]] StorageSnapshot snapshot() const noexcept override;
  WavStatus request_wav(const char* path) noexcept override;
  /** 소비자가 재생을 정지하거나 완료한 뒤에 호출해 SD 재생 대여를 반환한다. */
  void cancel_wav() noexcept override;
  WavStatus wav_status() noexcept override;
  hmi::audio::PcmStream wav_stream() noexcept override;

 private:
  StorageAccessPort& port_;
  bool wav_owned_ = false;
};

static_assert(sizeof(StorageAccessController) <= 32U);

}  // namespace hmi::storage
