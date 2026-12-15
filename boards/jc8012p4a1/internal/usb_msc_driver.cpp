#include "usb_msc_driver.hpp"

#include <Arduino.h>
#include <USB.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp32-hal-tinyusb.h>

#include "msc_sector_transfer.hpp"
#include "sdmmc_bus.hpp"

namespace hmi::boards::jc8012p4a1::internal {
namespace {

/** TinyUSB 태스크와 저장소 태스크가 공유한다. 데이터 전송은 락 밖에서 실제 I/O를 끝낸다. */
struct Medium {
  sdmmc_card_t *card = nullptr;
  std::uint8_t *scratch = nullptr;
  std::uint32_t sectors = 0;
  bool accepting = false;
  bool host_accessed = false;
  bool in_flight = false;
  bool failed = false;
};

portMUX_TYPE medium_lock = portMUX_INITIALIZER_UNLOCKED;
Medium medium;
bool usb_started = false;
bool descriptor_registered = false;

// Arduino 3.3.9의 MSC와 같은 인터페이스 등록 경로를 사용한다. LUN 정보는 작업 중
// 서로 다른 태스크에서 접근하므로 자체 콜백에서 매체 상태와 섹터 수를 함께 읽는다.
// 디스크립터 등록 참고 코드 Copyright 2015-2021 Espressif Systems (Shanghai) PTE LTD
// SPDX-License-Identifier: Apache-2.0
// https://github.com/espressif/arduino-esp32/blob/3.3.9/cores/esp32/USBMSC.cpp
std::uint16_t load_descriptor(std::uint8_t *destination, std::uint8_t *interface) {
  const auto name = tinyusb_add_string_descriptor("HMI SD Storage");
  const auto ep = tinyusb_get_free_duplex_endpoint();
  if (!ep) {
    return 0;
  }
  const std::uint8_t descriptor[] = {
      TUD_MSC_DESCRIPTOR(*interface, name, ep, static_cast<std::uint8_t>(0x80 | ep),
                         CFG_TUD_ENDPOINT_SIZE)};
  ++*interface;
  std::memcpy(destination, descriptor, sizeof(descriptor));
  return sizeof(descriptor);
}

void clear_medium() {
  taskENTER_CRITICAL(&medium_lock);
  auto *scratch = medium.scratch;
  medium = {};
  taskEXIT_CRITICAL(&medium_lock);
  heap_caps_free(scratch);
}

std::uint32_t available_sectors() {
  taskENTER_CRITICAL(&medium_lock);
  const auto sectors = medium.accepting ? medium.sectors : 0;
  taskEXIT_CRITICAL(&medium_lock);
  return sectors;
}

std::int32_t transfer(std::uint8_t lun, bool writing, std::uint32_t lba,
                      std::uint32_t offset, void *buffer, std::uint32_t size) {
  taskENTER_CRITICAL(&medium_lock);
  if (lun != 0 || !medium.accepting || medium.in_flight) {
    taskEXIT_CRITICAL(&medium_lock);
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);
    return -1;
  }
  medium.host_accessed = true;
  medium.in_flight = true;
  const auto lease = medium;
  taskEXIT_CRITICAL(&medium_lock);

  const auto result = transfer_msc_sectors(writing, lba, offset, buffer, size, lease.sectors,
      lease.scratch,
      [&](std::uint8_t *bytes, std::uint32_t sector) {
        const SdmmcBusGuard bus;
        return sdmmc_read_sectors(lease.card, bytes, sector, 1) == ESP_OK;
      },
      [&](const std::uint8_t *bytes, std::uint32_t sector) {
        // 쓰기와 카드의 완료 상태 확인 사이에 C6 슬롯 전송이 들어오지 않게 한다.
        const SdmmcBusGuard bus;
        return sdmmc_write_sectors(lease.card, bytes, sector, 1) == ESP_OK;
      });
  taskENTER_CRITICAL(&medium_lock);
  medium.in_flight = false;
  medium.failed |= result < 0;
  taskEXIT_CRITICAL(&medium_lock);
  if (result < 0) {
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, writing ? 0x0c : 0x11, 0);
  }
  return result;
}

}  // namespace

bool start_usb_msc(sdmmc_card_t &card) noexcept {
  const auto sectors = static_cast<std::uint64_t>(card.csd.capacity);
  if (card.csd.sector_size != kMscSectorSize || !sectors || sectors > UINT32_MAX) {
    return false;
  }
  auto *scratch = static_cast<std::uint8_t *>(
      heap_caps_aligned_alloc(64, kMscSectorSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  if (!scratch) {
    return false;
  }
  esp_err_t probe;
  {
    const SdmmcBusGuard bus;
    probe = sdmmc_read_sectors(&card, scratch, 0, 1);
  }
  if (probe != ESP_OK) {
    ESP_LOGW("usb-msc", "sector probe failed: %s", esp_err_to_name(probe));
    heap_caps_free(scratch);
    return false;
  }
  if (!descriptor_registered) {
    descriptor_registered = tinyusb_enable_interface(USB_INTERFACE_MSC, TUD_MSC_DESC_LEN,
                                                       load_descriptor) == ESP_OK;
  }
  if (!descriptor_registered) {
    heap_caps_free(scratch);
    return false;
  }
  // USB.begin은 첫 세션에서만 High-Speed OTG를 시작한다. 다음 세션에서는
  // 같은 디스크립터로 다시 연결해 Windows가 매체를 재탐색하도록 한다.
  const bool started = usb_started ? tud_connect() : USB.begin();
  if (!started) {
    ESP_LOGW("usb-msc", "USB device start failed");
    heap_caps_free(scratch);
    return false;
  }
  usb_started = true;
  taskENTER_CRITICAL(&medium_lock);
  medium = {&card, scratch, static_cast<std::uint32_t>(sectors), true};
  taskEXIT_CRITICAL(&medium_lock);
  ESP_LOGI("usb-msc", "SD shared: %lu sectors", static_cast<unsigned long>(sectors));
  return true;
}

UsbMscStop stop_usb_msc() noexcept {
  taskENTER_CRITICAL(&medium_lock);
  if (medium.accepting && medium.host_accessed && tud_mounted()) {
    taskEXIT_CRITICAL(&medium_lock);
    return UsbMscStop::host_busy;
  }
  medium.accepting = false;
  taskEXIT_CRITICAL(&medium_lock);
  // 새 I/O를 막은 뒤 기존 콜백이 슬롯 핸들과 DMA 버퍼를 반납할 때까지 기다린다.
  const auto started = millis();
  for (;;) {
    taskENTER_CRITICAL(&medium_lock);
    const bool running = medium.in_flight;
    taskEXIT_CRITICAL(&medium_lock);
    if (!running) {
      break;
    }
    if (millis() - started >= 500) {
      ESP_LOGW("usb-msc", "SD callback still in flight");
      return UsbMscStop::draining;
    }
    delay(1);
  }
  if (usb_started) {
    tud_disconnect();
  }
  clear_medium();
  ESP_LOGI("usb-msc", "SD released");
  return UsbMscStop::released;
}

UsbMscStatus usb_msc_status() noexcept {
  taskENTER_CRITICAL(&medium_lock);
  // tud_mounted는 USB 구성 상태다. 재연결 때 이전 구성이 남을 수 있어 이번 MSC 세션의 요청도 확인한다.
  // https://github.com/hathach/tinyusb/blob/0.20.0/src/device/usbd.c#L430-L452
  const bool detected = medium.host_accessed && tud_mounted();
  const UsbMscStatus status{!medium.accepting || !detected, medium.failed, detected};
  taskEXIT_CRITICAL(&medium_lock);
  return status;
}

extern "C" void tud_msc_inquiry_cb(std::uint8_t lun, std::uint8_t vendor[8],
                                  std::uint8_t product[16], std::uint8_t revision[4]) {
  if (lun == 0) {
    std::memcpy(vendor, "HMI     ", 8);
    std::memcpy(product, "HMI SD Storage  ", 16);
    std::memcpy(revision, "1.0 ", 4);
  }
}

extern "C" bool tud_msc_test_unit_ready_cb(std::uint8_t lun) {
  taskENTER_CRITICAL(&medium_lock);
  const bool ready = lun == 0 && medium.accepting;
  medium.host_accessed |= ready;
  taskEXIT_CRITICAL(&medium_lock);
  if (ready) {
    return true;
  }
  tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);
  return false;
}

extern "C" void tud_msc_capacity_cb(std::uint8_t lun, std::uint32_t *blocks,
                                   std::uint16_t *size) {
  taskENTER_CRITICAL(&medium_lock);
  *blocks = lun == 0 && medium.accepting ? medium.sectors : 0;
  medium.host_accessed |= *blocks != 0;
  taskEXIT_CRITICAL(&medium_lock);
  *size = *blocks ? kMscSectorSize : 0;
}

extern "C" bool tud_msc_is_writable_cb(std::uint8_t lun) {
  return lun == 0 && available_sectors() != 0;
}

extern "C" bool tud_msc_start_stop_cb(std::uint8_t lun, std::uint8_t, bool start,
                                      bool load_eject) {
  if (lun != 0) {
    return false;
  }
  if (!start && load_eject) {
    taskENTER_CRITICAL(&medium_lock);
    medium.accepting = false;
    taskEXIT_CRITICAL(&medium_lock);
  }
  return !start || !load_eject || available_sectors() != 0;
}

extern "C" std::int32_t tud_msc_read10_cb(std::uint8_t lun, std::uint32_t lba,
                                         std::uint32_t offset, void *buffer,
                                         std::uint32_t size) {
  return transfer(lun, false, lba, offset, buffer, size);
}

extern "C" std::int32_t tud_msc_write10_cb(std::uint8_t lun, std::uint32_t lba,
                                          std::uint32_t offset, std::uint8_t *buffer,
                                          std::uint32_t size) {
  return transfer(lun, true, lba, offset, buffer, size);
}

extern "C" std::int32_t tud_msc_scsi_cb(std::uint8_t lun, const std::uint8_t command[16],
                                       void *, std::uint16_t) {
  // SD 쓰기가 카드의 idle 상태까지 기다리므로 USB 쪽에 남은 write cache가 없다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/sdmmc/sdmmc_cmd.c
  if (lun == 0 && (command[0] == 0x35 || command[0] == 0x91 || command[0] == 0x1e)) {
    return 0;
  }
  tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0);
  return -1;
}

}  // namespace hmi::boards::jc8012p4a1::internal
