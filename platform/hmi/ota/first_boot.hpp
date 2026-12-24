#pragma once

#include <cstdint>
#include <cstdio>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <nvs_flash.h>

namespace hmi::platform::hmi_host::ota {

// 첫 부팅 시험에서만 사용한다. Arduino 초기화와 UI 태스크는 순서대로 접근한다.
inline esp_timer_handle_t first_boot_timer = nullptr;
inline constexpr std::uint64_t kFirstBootTimeoutUs = 30'000'000;

/** 저장소나 UI 작업을 기다리지 않고 미승인 슬롯을 재부팅해 복귀시킨다. */
[[noreturn]] inline void reject_first_boot(const char *reason) {
  std::printf("[go-boot] rollback: %s\n", reason);
  // 복귀 가능한 슬롯이 있으면 이 호출이 재부팅한다. 오류가 나도 슬롯을 승인하지 않는다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/app_update/esp_ota_ops.c
  static_cast<void>(esp_ota_mark_app_invalid_rollback_and_reboot());
  esp_restart();
}

/** Arduino 기본 승인 전에 호출하고, 검증 대기 슬롯에만 고정 부팅 제한 시간을 건다. */
inline void begin_first_boot() {
  const auto *partition = esp_ota_get_running_partition();
  esp_ota_img_states_t state{};
  if (!partition || esp_ota_get_state_partition(partition, &state) != ESP_OK ||
      state != ESP_OTA_IMG_PENDING_VERIFY) return;

  // ESP timer 서비스 태스크에서 리셋하므로 setup()이나 LCD 처리가 막혀도 동작한다.
  // 미승인 상태로 재시작하면 부트로더가 시험 슬롯을 제외한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_timer/include/esp_timer.h
  esp_timer_create_args_t deadline{};
  deadline.callback = [](void *) { esp_restart(); };
  deadline.dispatch_method = ESP_TIMER_TASK;
  deadline.name = "go_first_boot";
  if (esp_timer_create(&deadline, &first_boot_timer) != ESP_OK ||
      esp_timer_start_once(first_boot_timer, kFirstBootTimeoutUs) != ESP_OK) {
    reject_first_boot("cannot arm boot deadline");
  }

  // initArduino()는 일부 NVS 오류에서 파티션을 지운다. 시험 부팅 중에는 먼저 검증해
  // 오류 시 지우기 전에 복귀한다. 성공 뒤 Arduino가 다시 호출해도 이미 초기화된 상태다.
  // https://github.com/espressif/arduino-esp32/blob/3.3.9/cores/esp32/esp32-hal-misc.c
  if (nvs_flash_init() != ESP_OK) reject_first_boot("settings storage unavailable");
  std::printf("[go-boot] waiting for first home frame\n");
}

[[nodiscard]] inline bool first_boot_pending() noexcept { return first_boot_timer != nullptr; }

/** 호스트가 홈 프레임의 LCD 갱신을 확인한 뒤 호출한다. */
inline void approve_first_boot() {
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) reject_first_boot("cannot approve app slot");
  static_cast<void>(esp_timer_stop(first_boot_timer));
  static_cast<void>(esp_timer_delete(first_boot_timer));
  first_boot_timer = nullptr;
  std::printf("[go-boot] first home frame confirmed; app slot valid\n");
}

}  // namespace hmi::platform::hmi_host::ota
