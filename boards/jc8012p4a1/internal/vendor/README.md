# JC8012P4A1 제조사 드라이버

이 디렉터리의 `lcd/`와 `touch/`는 [제조사 Arduino LVGL 8 예제의 드라이버](../../../../_doc/JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/1-Demo/arduino-examples/esp32p4_lvgl_v8/src)에서 가져왔다. 파일별 저작권과 라이선스 표기는 원본 헤더에 있다.

`touch/esp_lcd_gsl3680.c`는 펌웨어 초기화 확인 또는 I²C 읽기에 실패하면 해당 오류를 호출자에게 반환한다. 보드 핀, 버퍼 수명, 터치 좌표 정규화와 LVGL 연결은 바깥의 보드 구현이 관리한다.

`../jd9365_v3_init.hpp`의 패널 레지스터 및 지연은 [EspControl의 JC8012P4A1 V3 하드웨어 설정](https://github.com/jtenniswood/espcontrol/blob/main/devices/guition-esp32-p4-jc8012p4a1-v3/device/device.yaml)의 V3 패널 값에 맞췄다. [DPI 타이밍 구현](https://github.com/jtenniswood/espcontrol/blob/main/components/mipi_dsi/dpi_timing.h)에 따라 요청한 70 MHz의 행 주기를 유지하도록 80 MHz와 수평 앞 여백 166픽셀을 사용한다.
