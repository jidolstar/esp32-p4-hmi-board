# ESP32-P4 Cache-safe DSI

Arduino SDK와 같은 [ESP-IDF 735507283d](https://github.com/espressif/esp-idf/tree/735507283d)의 DPI, DW-GDMA 및 CSI 소스를 lcd-cache-safe 모듈을 선택한 HMI 빌드에 링크한다. 라이선스와 저작권 표기는 원본을 따른다. DPI와 CSI는 DW-GDMA의 같은 인터럽트를 공유하므로 함께 cache-safe로 구성한다.

- [DPI](https://github.com/espressif/esp-idf/blob/735507283d/components/esp_lcd/dsi/esp_lcd_panel_dpi.c)와 [DW-GDMA](https://github.com/espressif/esp-idf/blob/735507283d/components/esp_hw_support/dma/dw_gdma.c)의 Kconfig 옵션을 해당 소스에서만 활성화한다. 사전 빌드 SDK의 아카이브 전용 링커 규칙 밖에서 링크하므로 ISR과 호출 대상에 IRAM_ATTR을 직접 적용하고 ISR 경로의 일반 로그는 사용하지 않는다.
- [CSI](https://github.com/espressif/esp-idf/blob/735507283d/components/esp_driver_cam/csi/src/esp_cam_ctlr_csi.c) 완료 ISR의 메타데이터는 내부 RAM에 둔다. LCD·카메라의 픽셀 버퍼는 DMA가 읽는 PSRAM에 유지한다.
- Arduino SDK를 올릴 때 versions.txt의 IDF 커밋 및 두 보드의 ISR 링크 위치를 대조한다.
