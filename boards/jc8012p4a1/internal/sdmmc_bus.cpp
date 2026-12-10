#include "sdmmc_bus.hpp"

#if HMI_PROFILE_HAS_STORAGE && HMI_PROFILE_HAS_CONNECTIVITY
#include "driver/sdmmc_host.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#if HMI_SD_WIFI_PROBE
#include "diagnostics/sd_wifi/probe.hpp"
#endif

namespace {

StaticSemaphore_t lock_storage;
const auto bus_lock = xSemaphoreCreateRecursiveMutexStatic(&lock_storage);
static_assert(SOC_SDMMC_NUM_SLOTS == 2);
bool slot_active[SOC_SDMMC_NUM_SLOTS]{};

using hmi::boards::jc8012p4a1::internal::SdmmcBusGuard;
using hmi::boards::jc8012p4a1::internal::BoundedSdmmcSession;

// BoundedSdmmcSession이 bus_lock을 보유하는 동안에만 아래 주소가 유효하다.
int64_t guard_deadline_us = 0;
bool *guard_timed_out = nullptr;

#if HMI_SD_WIFI_PROBE
hmi::diagnostics::sd_wifi::BusSample sample;
bool sampling = false;
int last_slot = -1;
#endif

}  // namespace

SdmmcBusGuard::SdmmcBusGuard() noexcept {
  xSemaphoreTakeRecursive(bus_lock, portMAX_DELAY);
}

SdmmcBusGuard::~SdmmcBusGuard() {
  xSemaphoreGiveRecursive(bus_lock);
}

BoundedSdmmcSession::BoundedSdmmcSession() noexcept {
  guard_deadline_us = esp_timer_get_time() + 500000;
  guard_timed_out = &timed_out_;
}

BoundedSdmmcSession::~BoundedSdmmcSession() {
  guard_timed_out = nullptr;
}

// ESP-IDF는 transaction과 초기화·클럭 변경을 서로 직렬화하지 않는다.
// SDK와 사전 빌드된 Hosted가 호출하는 경계를 링크에서 묶는다. SDIO 인터럽트
// 대기는 장시간 블록되므로 잠금 범위 밖에 두고, 인터럽트 설정만 보호한다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_sdmmc/include/driver/sdmmc_host.h
#define SERIALIZE_SDMMC(name, parameters, arguments) \
  extern "C" esp_err_t __real_##name parameters; \
  extern "C" esp_err_t __wrap_##name parameters { \
    const SdmmcBusGuard guard; \
    return __real_##name arguments; \
  }

SERIALIZE_SDMMC(sdmmc_host_init, (), ())
SERIALIZE_SDMMC(sdmmc_host_set_bus_width, (int slot, size_t width), (slot, width))
SERIALIZE_SDMMC(sdmmc_host_set_card_clk, (int slot, uint32_t khz), (slot, khz))
SERIALIZE_SDMMC(sdmmc_host_set_bus_ddr_mode, (int slot, bool enabled), (slot, enabled))
SERIALIZE_SDMMC(sdmmc_host_set_cclk_always_on, (int slot, bool enabled), (slot, enabled))
SERIALIZE_SDMMC(sdmmc_host_set_input_delay, (int slot, sdmmc_delay_phase_t phase), (slot, phase))
SERIALIZE_SDMMC(sdmmc_host_io_int_enable, (int slot), (slot))
#undef SERIALIZE_SDMMC

#if HMI_SD_WIFI_PROBE
namespace hmi::diagnostics::sd_wifi {

void begin_bus_sample() noexcept {
  const SdmmcBusGuard guard;
  sample = {};
  last_slot = -1;
  sampling = true;
}

BusSample end_bus_sample() noexcept {
  const SdmmcBusGuard guard;
  sample.hosted_slot = slot_active[SDMMC_HOST_SLOT_1];
  sampling = false;
  return sample;
}

}  // namespace hmi::diagnostics::sd_wifi
#endif

extern "C" esp_err_t __real_sdmmc_host_do_transaction(int slot, sdmmc_command_t *command);

extern "C" esp_err_t __wrap_sdmmc_host_do_transaction(int slot, sdmmc_command_t *command) {
  const SdmmcBusGuard guard;
  if (slot == SDMMC_HOST_SLOT_0 && guard_timed_out && esp_timer_get_time() >= guard_deadline_us) {
    *guard_timed_out = true;
#if HMI_SD_WIFI_PROBE
    if (sampling) {
      sample.guard_budget_exceeded = true;
    }
#endif
    return ESP_ERR_TIMEOUT;
  }
#if HMI_SD_WIFI_PROBE
  if (!sampling) {
    return __real_sdmmc_host_do_transaction(slot, command);
  }
  if (last_slot != -1 && last_slot != slot) {
    ++sample.slot_switches;
  }
  last_slot = slot;
  if (slot == SDMMC_HOST_SLOT_0) {
    ++sample.sd_commands;
  } else if (slot == SDMMC_HOST_SLOT_1) {
    ++sample.hosted_commands;
  }
  const auto started = esp_timer_get_time();
  const auto result = __real_sdmmc_host_do_transaction(slot, command);
  const auto error = result != ESP_OK ? result : command->error;
  // SDK는 전송 상태의 오류를 반환값 또는 command->error에 남긴다.
  // https://github.com/espressif/esp-idf/blob/735507283d/components/esp_driver_sdmmc/src/sdmmc_transaction.c
  if (slot == SDMMC_HOST_SLOT_0 && command->data && error != ESP_OK && ++sample.data_errors == 1) {
    sample.first_opcode = command->opcode;
    sample.first_response = command->response[0];
    sample.first_elapsed_us = static_cast<std::uint32_t>(esp_timer_get_time() - started);
    sample.first_error = error;
  }
  return result;
#else
  return __real_sdmmc_host_do_transaction(slot, command);
#endif
}

extern "C" esp_err_t __real_sdmmc_host_init_slot(int slot, const sdmmc_slot_config_t *config);
extern "C" esp_err_t __real_sdmmc_host_deinit_slot(int slot);
extern "C" esp_err_t __real_sdmmc_host_deinit();
extern "C" void *__real_hosted_sdio_init();

extern "C" void *__wrap_hosted_sdio_init() {
  // Hosted가 컨트롤러를 얻은 시점부터 슬롯 1을 등록할 때까지 TF 해제를 막는다.
  const SdmmcBusGuard guard;
  return __real_hosted_sdio_init();
}

extern "C" esp_err_t __wrap_sdmmc_host_init_slot(int slot, const sdmmc_slot_config_t *config) {
  const SdmmcBusGuard guard;
  const auto result = __real_sdmmc_host_init_slot(slot, config);
  if (result == ESP_OK) {
    slot_active[slot] = true;
  }
  return result;
}

extern "C" esp_err_t __wrap_sdmmc_host_deinit_slot(int slot) {
  const SdmmcBusGuard guard;
  if (slot < 0 || slot >= SOC_SDMMC_NUM_SLOTS) {
    return ESP_ERR_INVALID_ARG;
  }
  // VFS는 슬롯 초기화 실패 후에도 deinit을 호출한다. 상대 슬롯의 참조 수를 보존한다.
  if (!slot_active[slot] && slot_active[1 - slot]) {
    return ESP_OK;
  }
  const auto result = __real_sdmmc_host_deinit_slot(slot);
  if (result == ESP_OK) {
    slot_active[slot] = false;
  }
  return result;
}

extern "C" esp_err_t __wrap_sdmmc_host_deinit() {
  const SdmmcBusGuard guard;
  // 이 프로필에서 전체 해제를 호출하는 쪽은 슬롯 1의 ESP-Hosted다.
  // TF 마운트가 있으면 Hosted가 소유한 슬롯만 해제한다.
  if (slot_active[SDMMC_HOST_SLOT_0]) {
    return __wrap_sdmmc_host_deinit_slot(SDMMC_HOST_SLOT_1);
  }
  const auto result = __real_sdmmc_host_deinit();
  if (result == ESP_OK) {
    slot_active[SDMMC_HOST_SLOT_1] = false;
  }
  return result;
}
#else
hmi::boards::jc8012p4a1::internal::SdmmcBusGuard::SdmmcBusGuard() noexcept = default;
hmi::boards::jc8012p4a1::internal::SdmmcBusGuard::~SdmmcBusGuard() = default;
hmi::boards::jc8012p4a1::internal::BoundedSdmmcSession::BoundedSdmmcSession() noexcept = default;
hmi::boards::jc8012p4a1::internal::BoundedSdmmcSession::~BoundedSdmmcSession() = default;
#endif
