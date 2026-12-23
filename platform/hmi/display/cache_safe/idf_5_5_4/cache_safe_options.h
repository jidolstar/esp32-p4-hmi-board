#pragma once

#include "sdkconfig.h"
#include "esp_idf_version.h"

#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(5, 5, 4)
#error "Review the cache-safe display sources against the Arduino ESP-IDF version"
#endif

// Arduino 패키지의 사전 빌드 설정은 수정하지 않는다. 교체한 IDF 소스에만 적용한다.
// https://github.com/espressif/esp-idf/blob/735507283d/components/esp_lcd/Kconfig
// https://github.com/espressif/esp-idf/blob/735507283d/components/esp_driver_cam/Kconfig
#define CONFIG_LCD_DSI_ISR_CACHE_SAFE 1
#define CONFIG_DW_GDMA_ISR_IRAM_SAFE 1
#define CONFIG_DW_GDMA_OBJ_DRAM_SAFE 1
#define CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE 1
