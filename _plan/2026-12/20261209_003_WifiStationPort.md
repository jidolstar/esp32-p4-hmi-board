# 10.1인치 Wi-Fi 스테이션 이식

작성일 2026-12-09 · 상태 `complete` · 2026-12-09 10.1인치 V3 사용자 인수 완료

## 목표와 구현 결정

Dashboard에서 주변 2.4 GHz AP를 검색하고 연결한다. IP를 얻은 연결만 저장하고, 인증 실패 후 선택한 SSID에서 암호를 다시 입력할 수 있게 한다. [화면과 음량](20261209_002_DisplayAudioPort.md) 인수를 완료했고, 기존 Dashboard와 공통 입력을 사용한다.

- 7인치의 `modules/connectivity/` STA 상태 관리와 제한된 검색 결과, `platform/windows/connectivity/virtual_wifi_sta.*` 및 회귀 검사를 재사용한다. AP 설정, 웹 제어, 실제 절전 화면은 후속 페이지가 담당한다.
- 10.1인치 BSP의 C6 4비트 SDIO 슬롯 1, 40 MHz, CLK/CMD/D0–D3/RESET GPIO `18/19/14/15/16/17/54`를 설치된 Arduino ESP32 3.3.9 SDK 설정과 대조했다. ESP-Hosted 2.12.8, esp_wifi_remote 1.6.0과 일치하는 7인치 호스트 구현을 기준으로 한다. 제조사 출고 C6 펌웨어 표기는 v0.0.6이다. 장착된 C6의 실제 펌웨어와 호스트 호환성은 통신으로 확인한다. [BSP 핀 표](../../_doc/JC8012P4A1_BSP_ESP32P4/README.md#sdio-4-bit-transport-host---slave) · [ESP-IDF v5.5.4 STA 예제](https://github.com/espressif/esp-idf/blob/v5.5.4/examples/wifi/getting_started/station/main/station_example_main.c)
- 기존 Arduino 패키지에 포함된 Hosted 경로를 사용하면 SDK와 보드 드라이버를 그대로 유지할 수 있다. 별도 ESP-IDF 빌드나 C6 펌웨어 교체는 호환성 실패가 확인됐을 때 원인을 좁히는 데 사용한다.
- 검색은 LVGL 루프 밖에서 실행한다. 7인치 작업 스레드 기준으로 시작하고, 32개 상한과 취소 후 결과 해제를 유지한다. 이벤트 기반 검색은 스택 사용량을 줄일 수 있으므로 현 보드에서 검색 소요 시간, 최소 여유 내부 힙, UI 응답을 기록한 뒤 개선 필요성을 판단한다. `WIFI_EVENT_SCAN_DONE` 방식도 결과를 소비하거나 해제해야 한다. [ESP-IDF v5.5.4 Wi-Fi 이벤트](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/api-guides/wifi.html#wifi-event-scan-done)

## 실행 단계

### W1 · STA 공통 모델과 Windows 검증

상태 `complete` · Dashboard 탐색과 `display-audio` 인수 후 진행했다.

- 범위와 산출물은 `modules/connectivity/`의 STA 등록·검색·저장 계약, Windows 가상 STA와 메모리 저장소, 기존 회귀 검사 및 `sample-suite` 모듈 등록이다. 화면과 실기기 서비스 조립은 W2·W3에 둔다.
- 종료 기준은 Windows `sample-suite` 빌드 및 검사에서 검색, 정상 IP 획득, 인증 실패, 취소, 저장 오류와 이전 연결 복구 테스트가 통과하는 것이다. 실기기 확인 항목은 없다.
- Windows 빌드와 테스트 10개가 통과했다. `hmi_wifi_sta_registration`에서 검색, 인증 실패, 취소, 시간 초과, 저장 실패와 이전 연결 복구를 검증했다. 스캔 배치는 최대 32 × 48바이트이며 작업 스택 대신 한 힙 배치의 소유권을 이동한다.

### W2 · Hosted STA 및 NVS 연결

상태 `complete` · W1 완료 후 진행했다.

- `platform/hmi/connectivity/`에 SDK와 핀을 컴파일 때 확인하는 어댑터 및 저장소를 둔다. 검색 또는 저장된 연결 요청 시 무선을 시작한다. 암호는 로그와 UI 상태에서 제외한다. P4↔C6 연동, DHCP, AP 미발견 및 인증 실패를 구분할 수 있는 상태를 제공한다.
- 종료 기준은 HMI `sample-suite` 컴파일 및 Windows/HMI 소스 격리 검사다. 실기기 검색과 DHCP는 W3 화면으로 실행해 W4에서 인수한다.
- ESP32-P4 rev3 컴파일 및 Windows/HMI `sample-suite` 생성 입력 격리 검사가 통과했다. SDK 버전과 SDIO 설정은 컴파일 시 대조하며 Arduino 자체 자격 증명 저장은 끈다.

### W3 · 두 호스트 공통 Wi-Fi 페이지

상태 `complete` · W1·W2 완료 후 진행했다.

- `samples/suite/pages/wifi/`, 페이지 레지스트리, 한·영 카탈로그와 글꼴을 추가한다. AP 목록과 암호 입력을 분리하고, 7인치의 입력·실패 복구 흐름을 현재 상단바·테마에 연결한다. 두 호스트는 같은 공통 STA 모델에 각 어댑터를 주입한다.
- 종료 기준은 두 해상도의 Windows 페이지 테스트에서 검색, 선택, 연결, 인증 실패 후 재입력, 취소·복귀가 통과하고, HMI 빌드와 생성 입력 격리, 글꼴 검사가 통과하는 것이다. Windows에서 목록과 입력 화면의 잘림 및 터치 영역을 확인한다.
- 두 해상도에서 검색, 편집 취소, 잘못된 암호와 재입력, IPv4 표시, Dashboard 복귀를 검사했다. 목록·암호 입력·연결 완료 캡처를 확인했다. 1024×600에서도 키 높이 44px 이상을 확보했다.
- HMI 최종 빌드는 정적 RAM 42,384바이트, 플래시 2,337,350바이트를 사용한다. 한·영 카탈로그 132개 및 내장 글꼴 176블록 검사가 통과했다.

### W4 · 10.1인치 실기기 인수

상태 `complete` · 2026-12-09 사용자가 아래 수동 검증 흐름의 정상 동작과 인수 완료를 확인했다. 반복 검색 시간과 최소 여유 내부 힙의 추가 수치는 보고되지 않았다.

- 아래 수동 검증 결과와 보드 리비전, 호스트·C6 버전, 검색 시간 및 내부 힙을 이 계획에 남긴다. 사용자 실기기 확인이 종료 기준이다.
- 사용자가 ESP32-P4 rev3 펌웨어를 올린 뒤 UART0을 115200으로 열고 Dashboard의 Wi-Fi 설정에 진입한다. 검색이 끝날 때 `[wifi] scan` 로그에 결과, 소요 시간, 시도 횟수, 최소 여유 내부 힙과 C6 버전이 나온다. 첫 검색과 새로고침의 로그를 비교한다.
- 실기기 첫 확인에서 C6 `2.3.2`, 검색 7,818 ms, 2회 시도 후 AP 0개가 보고됐다. 진단 펌웨어는 기존 검색에 결과가 없으면 SDK 기본 옵션으로 다시 실행한다. `[wifi] scan pass=`에 각 시도의 `start`, `count`, `aps`를 출력한다. `aps=-1`은 유효한 AP 개수를 받지 못한 경우다.
- 인접한 공개 2.4 GHz 핫스팟에서 검색한 뒤 Wi-Fi 설정의 `네트워크 직접 입력`으로 같은 AP에 연결한다. `[wifi] connect` 로그로 AP 연결, IPv4 획득, 연결 해제 사유를 구분한다. SSID와 암호는 진단 로그에 포함하지 않는다.
- 검색 진단 추가 후 ESP32-P4 rev3 컴파일이 통과했다. 정적 RAM 42,384바이트, 플래시 2,338,498바이트다.
- 입력 확인용 HMI 빌드는 `PLATFORMIO_BUILD_SRC_FLAGS=-DHMI_WIFI_SERIAL_CREDENTIALS=1`로 생성한다. `연결`을 직접 누를 때만 `[wifi] input`에 SSID와 암호를 평문으로 출력한다. 자동 복원, 재시도 및 일반 빌드의 `[wifi] scan`·`[wifi] connect` 로그는 자격 증명을 출력하지 않는다.
- 입력 지연을 줄이기 위해 타이핑은 활성 입력칸만 갱신하고, 150 ms 타이머는 화면에 표시하는 Wi-Fi 상태가 바뀔 때만 목록과 상태를 다시 그린다. 체감 응답은 V3에서 확인한다.

#### 회로도와 초기화 재검토

- [P4 회로도](../../_doc/JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/3_ESP32-P4.png)와 [C6 회로도](../../_doc/JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/5_ESP32-C6.png)의 `SD2_*` 네트를 대조했다. CLK는 P4 GPIO18 ↔ C6 GPIO19, CMD는 P4 GPIO19 ↔ C6 GPIO18, D0~D3는 P4 GPIO14~17 ↔ C6 GPIO20~23, 리셋은 P4 GPIO54 ↔ C6 EN이다. BSP README의 C6 CLK·CMD 번호는 두 회로도 및 [ESP-IDF C6 고정 핀 정의](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32c6/api-reference/peripherals/sdio_slave.html#connections)와 순서가 반대다. P4의 펌웨어 핀은 회로도와 일치한다.
- C6는 ESP_3V3에서 공급받고 EN은 R59 10 kΩ과 C82 1 µF로 풀업·지연된다. Hosted가 첫 초기화 시 EN을 낮췄다가 높인 뒤 1,500 ms를 대기한다. 슬롯 1, 4-bit, 40 MHz, 스트리밍 RX는 BSP와 현재 SDK가 같다. LCD·터치·오디오 초기화에서 SDIO와 EN 핀을 점유하는 코드는 없으며 TF는 별도 SD 슬롯과 GPIO39~44를 사용한다.
- 실기기에서 `custom`과 `default` 두 검색 모두 `start=ESP_OK count=ESP_OK aps=0`이었다. 수동 연결은 `NO_AP_FOUND(201)` 후 재시도에서 `AUTH_EXPIRE(2)`를 반환했다. 이 응답으로 제어 경로가 동작한다는 점은 확인했고 전원 파형, RF 상태, C6 버전 차이의 영향은 실기기 확인이 남았다.
- C6 비교 이미지는 [ESP-Hosted 2.12.8 ESP32-C6 SDIO 예제](https://components.espressif.com/components/espressif/esp_hosted/versions/2.12.8/examples/slave?language=en)와 ESP-IDF 5.5.4로 빌드했다. `esptool image-info`로 C6 칩 ID, 앱 버전, 체크섬과 검증 해시를 확인했다. 제조사 이미지와 두 이미지 헤더의 4 MB DIO 설정 및 다섯 파티션 경계를 대조했다. P4는 동일 펌웨어로 두고 C6만 바꾼 뒤 같은 AP에서 검색과 수동 연결을 비교한다.

#### 케이스를 열지 않는 검색 비교

- 사용자 실기기의 P4 전용 진단에서 호스트 `2.12.8`과 C6 `2.3.2` 조합으로 기본 능동 검색 5개와 완료 이벤트를 사용하는 수동 검색 3개를 확인했다. 해당 조합에서 검색 자체가 가능하므로 C6 업데이트보다 HMI 실행 환경의 차이를 먼저 확인한다.
- HMI 비교 빌드에는 `PLATFORMIO_BUILD_SRC_FLAGS=-DHMI_WIFI_BRINGUP_PROBE=1`을 사용한다. 동일한 HMI 검색 태스크를 Board 초기화 전(`before-board`)과 직후(`after-board`)에 각각 실행하고, 실패 또는 0건이면 Arduino 루프 태스크에서 SDK 기본 검색을 추가로 실행한다. Board 초기화 직후에는 LCD·터치·LVGL이 준비되며 앱의 저장 Wi-Fi 복원이나 페이지 폴링은 아직 시작하지 않는다.
- 사용자 검증은 케이스와 C6를 그대로 두고 P4 COM13에서 같은 2.4 GHz AP를 대상으로 실시한다. 두 단계의 `[probe]`·`[wifi]` 로그와 Dashboard 진입 후 Wi-Fi 카드에서의 검색 결과를 비교한다. 초기화 전 검색으로 C6가 먼저 시작되므로 초기화 후 검색이 성공하면 초기화 순서와 앱 실행 상태를 추가로 분리한다.
- 실기기 비교에서 `before-board` 작업 태스크는 AP 6개를 확인했고, `after-board`에서 작업 태스크와 Arduino 루프 태스크 모두 0개였다. 이 시점은 앱 초기화보다 앞선다.
- Board 구간 비교 빌드는 `HMI_WIFI_BRINGUP_PROBE=1`과 `HMI_WIFI_BOARD_STAGE_PROBE=1`을 켠다. 표준 SDK 능동 검색을 `before-board-repeat`, `dsi-bus-dark`, `lcd-dark`, `touch-dark`, `lvgl-dark`, `backlight-on`에서 실행한다. 실제 AP 환경을 유지하고 첫 0건 구간을 확인한다.
- 실기기 구간 비교에서 초기 반복 검색부터 `lvgl-dark`까지 모두 AP 3개를 찾았고, `backlight-on`에서만 0개였다. SDK 검색 시작과 결과 조회는 모두 `ESP_OK`였다. V3 회로도에서 GPIO23의 `LCD_PWM`이 MP3202 백라이트 승압 회로의 EN으로 연결된다.
- `HMI_WIFI_BACKLIGHT_PROBE=1`을 추가한 비교 빌드는 LEDC 설정 후 소등, PWM 밝기 10·1·5단계, EN 연속 High, EN 연속 Low 순으로 각각 검색한다. 상태 전환 후 300ms를 기다리고, 소등 구간에서 사라진 AP가 다시 검색되는지 본다. 마지막에 기본 밝기 10을 복원하고 검색 결과를 다시 기록한다. 이 결과로 유효한 밝기 범위와 PWM 전환 없이 점등했을 때의 영향을 확인한다.
- V3 실기기에서 LEDC 설정 후 소등은 AP 3개, 밝기 10은 0개, 밝기 1은 3개, 밝기 5는 2개, EN 연속 High는 0개, 재소등은 3개, 밝기 10 복원은 0개였다. 모든 검색 시작과 AP 수 조회가 `ESP_OK`였고 각 검색에는 약 2.5초가 걸렸다. 연속 High에서도 재현돼 EN의 PWM 에지 없이도 증상이 발생한다. 전원 변동과 RF 간섭의 영향은 아직 구분하지 못했다.
- 사용자가 밝기 1에서 검색이 동작함을 확인했다. 이어 안테나 위치를 옮기자 같은 보드에서 밝기와 음량을 모두 최대로 설정해도 Wi-Fi가 잘 동작했다고 보고했다. 이 보드에서는 안테나 재배치를 적용하고 밝기 제한은 도입하지 않는다. 이후 사용자 실기기 인수에서 IPv4 획득과 재부팅 후 자동 재연결을 포함한 동작이 정상임을 확인했다.

## 자동 검증 체크리스트

- [x] `./tools/project.bat build --host windows --profile sample-suite` 후 `./tools/project.bat check --host windows --profile sample-suite` 테스트 10개 통과.
- [x] `./tools/project.bat build --host hmi --profile sample-suite` 및 `./tools/project.bat check --scope isolation` 통과.
- [x] `./samples_generate_fonts.bat --check`와 1280×800, 1024×600의 Windows 페이지 검증 통과.

## 수동 검증 체크리스트

- [x] 10.1인치 V3에서 안테나 재배치 후 최대 밝기·음량에서 Wi-Fi가 동작한다는 사용자 확인.
- [x] 10.1인치 V3에서 Hosted 초기화·검색 완료를 확인하고, 정상 연결 시 IPv4가 표시된다.
- [x] 암호 오류 후 같은 SSID에서 재입력할 수 있고, AP 없음·연결 시간 초과를 구분한다. 연결 해제와 재부팅 후 설정 복원도 확인한다.
- [x] 검색·취소·재검색과 페이지 왕복을 10회 반복한다. UI 터치가 동작하고 리셋이나 암호 로그가 없다. 검색 시간은 위 진단 기록을 참고한다. 이번 인수에서 최소 여유 내부 힙과 추가 타이밍 수치는 보고되지 않았다.
