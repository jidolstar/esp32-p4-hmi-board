#pragma once

#include <cstdint>
#include "sdmmc_cmd.h"

namespace hmi::boards::jc8012p4a1::internal {

enum class UsbMscStop : std::uint8_t { released, host_busy, draining };

struct UsbMscStatus {
  bool can_release;
  bool io_failed;
  bool host_detected;
};

/** TinyUSB 세션이 SD카드 핸들을 빌린다. stop이 released를 돌려준 뒤에만 슬롯을 해제한다. */
bool start_usb_msc(sdmmc_card_t &card) noexcept;
UsbMscStop stop_usb_msc() noexcept;
UsbMscStatus usb_msc_status() noexcept;

}  // namespace hmi::boards::jc8012p4a1::internal
