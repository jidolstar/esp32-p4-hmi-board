#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t frames;
    uint32_t max_frame_gap_us;
    uint32_t max_dma_gap_us;
    uint32_t max_transfer_us;
    uint32_t underruns;
    uint32_t underruns_in_flash;
} hmi_scanout_timing_t;

// 10.1인치 GO의 LCD 태스크와 플래시 작업자가 회전·제출과 플래시 호출을 직렬화한다.
void hmi_scanout_init(void);
void hmi_scanout_lock(void);
void hmi_scanout_unlock(void);
void hmi_scanout_trace(bool enabled);
void hmi_scanout_flash_busy(bool busy);
void hmi_scanout_transfer_time(uint32_t elapsed_us);
hmi_scanout_timing_t hmi_scanout_take_timing(void);

#ifdef __cplusplus
}
#endif
