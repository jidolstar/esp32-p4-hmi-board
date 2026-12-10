#ifndef LV_CONF_H
#define LV_CONF_H

/* Windows와 HMI가 공유할 RGB565 표시 계약이다. */
#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0

/* 실제 heap은 각 플랫폼 구현이 소유한다. */
#define LV_MEM_CUSTOM 1
#define LV_MEM_CUSTOM_INCLUDE "hmi_lvgl_mem.h"
#define LV_MEM_CUSTOM_ALLOC hmi_lvgl_malloc
#define LV_MEM_CUSTOM_FREE hmi_lvgl_free
#define LV_MEM_CUSTOM_REALLOC hmi_lvgl_realloc

#define LV_TICK_CUSTOM 0
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

/* 생성한 한·영 글꼴의 압축 비트맵을 Windows와 HMI에서 같은 방식으로 읽는다. */
#define LV_USE_FONT_COMPRESSED 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_DEFAULT &lv_font_montserrat_16

/* Wi-Fi 접속과 로컬 웹 주소를 같은 LVGL QR 위젯으로 표시한다. */
#define LV_USE_QRCODE 1
#endif  // LV_CONF_H
