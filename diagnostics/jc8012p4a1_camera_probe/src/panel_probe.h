#pragma once

#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t panel_probe_start(i2c_master_bus_handle_t bus);
esp_err_t panel_probe_frame(bool *touch_seen);
void panel_probe_stop(void);

#ifdef __cplusplus
}
#endif
