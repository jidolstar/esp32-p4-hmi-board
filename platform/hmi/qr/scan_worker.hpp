#pragma once

#include <atomic>

#if HMI_QR_CAMERA_PROBE
#include <Arduino.h>
#endif
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "hmi/qr/scanner.hpp"

namespace hmi::platform {

/** UI 태스크 밖에서 QR을 해독한다. 작업자와 스택은 첫 프레임을 받을 때 할당한다. */
class QrScanWorker {
 public:
  ~QrScanWorker() {
    if (!task_) return;
    stopping_.store(true, std::memory_order_release);
    xTaskNotifyGive(task_);
    while (!stopped_.load(std::memory_order_acquire)) vTaskDelay(1);
  }
  [[nodiscard]] qr::Scanner& scanner() noexcept { return scanner_; }

 private:
  static bool dispatch(void* context) noexcept {
    auto& worker = *static_cast<QrScanWorker*>(context);
    // ESP-IDF v5.5.4 xTaskCreate의 스택 크기는 바이트 단위다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/freertos/esp_additions/include/freertos/idf_additions.h
    constexpr std::uint32_t kStackBytes = 24U * 1024U;
    if (!worker.task_ &&
        xTaskCreate(entry, "qr-scan", kStackBytes, &worker, 1, &worker.task_) != pdPASS) return false;
    xTaskNotifyGive(worker.task_);
    return true;
  }

  static void entry(void* context) noexcept {
    auto& worker = *static_cast<QrScanWorker*>(context);
#if HMI_QR_CAMERA_PROBE
    unsigned minimum_stack = 0;
#endif
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      if (worker.stopping_.load(std::memory_order_acquire)) break;
      worker.scanner_.run_pending();
#if HMI_QR_CAMERA_PROBE
      const auto stack = static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
      if (!minimum_stack || stack < minimum_stack) {
        minimum_stack = stack;
        Serial.printf("[qr-scan] stack_free=%u bytes\n", stack);
      }
#endif
    }
    worker.stopped_.store(true, std::memory_order_release);
    vTaskDelete(nullptr);
  }

  qr::Scanner scanner_{this, dispatch};
  TaskHandle_t task_ = nullptr;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> stopped_{false};
};

}  // namespace hmi::platform
