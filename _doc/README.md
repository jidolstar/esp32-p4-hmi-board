# JC8012P4A1 10.1인치 HMI 참고자료

BSP 참고자료는 서브모듈에 있다. 저장소를 복제한 뒤 루트에서 `git submodule update --init`을 실행하면 아래 BSP 링크를 로컬에서 열 수 있다.

[GO HMI 펌웨어 관리와 업로드](go_hmi_firmware_server.html)에서 서버 구성, 관리자 승인, 두 보드의 등록·게시와 OTA 장애 대응 절차를 확인할 수 있다.

[폴리링크 브랜드 CI](polylink_ci/index.html)에서 로고, 색, 지정 서체와 Samples 적용 기준을 확인할 수 있다.

LCD·터치 구동을 조사할 때는 **제품 사양서**, **LCD 회로도**, **LVGL 위젯 예제**를 먼저 확인한다. 화면 방향과 장착 치수는 **기구 도면**과 **ref9**에서 확인한다. 전원, 통신, 저장장치, 오디오는 아래의 회로도와 BSP 예제에서 찾을 수 있다.

## 제품 사양, 기구 도면, 매뉴얼

| 자료 | 확인할 내용 |
| --- | --- |
| [제품 사양서 v1.1](JC8012P4A1C_I_W%20Specifications-EN-v1.1%282%29_1776046792385.pdf) | JC8012P4A1C_I_W 영문 사양서, 7쪽 |
| [BSP에 포함된 사양서](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/2-Specification/JC8012P4A1C_I_W%20Specifications-EN-v1.1%282%29.pdf) | 위 사양서와 바이트가 동일한 사본 |
| [기구 도면](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/3-Structure_Diagram/JC8012P4A1.pdf) | 외형 및 장착 치수 |
| [기구 참고 이미지](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/3-Structure_Diagram) | 제조사 이미지 2장과 기구 도면 |
| [시작 가이드](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/6-User_Manual/Getting_started_JC8012P4A1C_I_W_Y.pdf) | JC8012P4A1C_I_W_Y 사용자 매뉴얼, 12쪽 |
| [ESP32-P4 칩 데이터시트](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/4-Driver_IC_Data_Sheet/ESP32_P4_Chip_Datasheet_CN_v0.4.1_0320.pdf) | ESP32-P4 칩 사양, 중국어 v0.4.1 |
| [JD9365 계열 LCD 초기화 자료](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/4-Driver_IC_Data_Sheet/C-JD9365DA-H3_HKC10.1_IPS%28QP101BS01-1%29_800x1280_FP7721_ZigZag_G2.2_20221205_andy%282lane%29.txt) | 800×1280 패널의 2레인 초기화 시퀀스 |
| [LCD 드라이버 참고 이미지](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/4-Driver_IC_Data_Sheet/1.png) | 제조사 드라이버 자료에 포함된 이미지 |

## 회로도

| 자료 | 확인할 내용 |
| --- | --- |
| [전원](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/1_PWR.png) | 전원 회로 |
| [LCD](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/2_LCD.png) | LCD 연결 |
| [ESP32-P4](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/3_ESP32-P4.png) | 메인 MCU 및 핀 연결 |
| [커넥터](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/4_CONN.png) | 보드 커넥터 연결 |
| [ESP32-C6](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/5_ESP32-C6.png) | 무선 코프로세서 연결 |
| [USB](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/6_USB.png) | USB 인터페이스 |
| [오디오 코덱](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/7_CODEC.png) | 코덱 및 오디오 회로 |

## BSP와 예제

| 자료 | 확인할 내용 |
| --- | --- |
| [BSP README](JC8012P4A1_BSP_ESP32P4/README.md) | 보드 부품과 커넥터, P4↔C6 SDIO, TF 카드, I²C 및 I²S 핀 |
| [제조사 자료 모음](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs) | 데모, 사양서, 기구 도면, 드라이버 자료, 회로도, 사용자 매뉴얼, 도구, 플래시 자료 |
| [LVGL 위젯 예제](JC8012P4A1_BSP_ESP32P4/LVGL%20Widgets%20example) | PlatformIO 예제. JD9365 LCD, GSL3680 터치, BSP 초기화 및 LVGL 9 포트의 구현 |
| [ESP-Hosted Wi-Fi 예제](JC8012P4A1_BSP_ESP32P4/Simple_WiFi_hosted) | ESP32-P4와 ESP32-C6의 Wi-Fi 연동 |
| [Arduino 예제](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/1-Demo/arduino-examples) | LVGL 8·9 예제와 설치 참고 이미지 |
| [ESP-IDF 예제](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/1-Demo/idf-examples) | LVGL 8·9, GSL3680 터치, 카메라·비디오, USB 보조 화면 등 |
| [드라이버 및 도구](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/7-Drivers%20%26%20Tools) | CH340 USB 시리얼 드라이버와 제조사 보조 도구 |
| [플래시 자료](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/8-Burn%20operation) | 제조사 플래시 절차, 안내 이미지, P4·C6 바이너리 및 Flash Download Tool 3.9.7 |
| [Flash Download Tool 매뉴얼 (영문)](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/8-Burn%20operation/flash_download_tool_3.9.7/doc/Flash_Download_Tool__en.pdf) | Windows 플래시 도구 사용 설명서 |
| [Flash Download Tool 매뉴얼 (중문)](JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/8-Burn%20operation/flash_download_tool_3.9.7/doc/Flash_Download_Tool__cn.pdf) | Windows 플래시 도구 사용 설명서 |

## 제품 참고 이미지

| 자료 | 확인할 내용 |
| --- | --- |
| [ref1](ref_images/ref1.png) | 판매 페이지와 제품 외형 치수 |
| [ref2](ref_images/ref2.png) | 제품 설명과 기능 개요 |
| [ref3](ref_images/ref3.png) | SKU, 패널 드라이버, 해상도, 전원 등 사양표 |
| [ref4](ref_images/ref4.png) | 디스플레이와 주요 하드웨어 특성 |
| [ref5](ref_images/ref5.png) | 주변장치 및 IPS 패널 시야각 |
| [ref6](ref_images/ref6.png) | 후면 커버 잠금부, 전원 버튼, 카메라 위치 |
| [ref7](ref_images/ref7.png) | PCB 부품 및 내부 커넥터 위치 |
| [ref8](ref_images/ref8.png) | 제품 외형 치수 242.8 × 158.7 mm |
| [ref9](ref_images/ref9.png) | 정면·측면·후면 도면, LCD 유효 영역, 두께 및 장착 홀 간격 |
