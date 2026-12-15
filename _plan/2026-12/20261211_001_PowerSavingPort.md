# 10.1인치 화면 절전 이식

작성일 2026-12-11 · 갱신일 2026-12-15 · `sample-suite` · P0~P3 로컬 구현 · P4 V3 기본 동작 확인

## 목표와 구현 결정

7인치 `power-saving`을 Windows 시뮬레이터와 JC8012P4A1 V3에서 같은 화면과 정책으로 실행한다. 화면 감광·꺼짐·깨우기, Wi-Fi 정지·복원, 터치 기반 MCU light sleep을 구현했다. 사용자의 전체 개발 요청에 따라 실기기 인수는 마지막 P4에 모았다. [카메라·갤러리 이식 계획](20261211_002_CameraGalleryPort.md)

- 기본값은 절전 사용, 60초 후 감광, 180초 후 화면 끄기다. `감광 < 꺼짐`과 7인치의 시간 선택 목록을 유지한다. 감광은 밝기 1단계, 화면 꺼짐은 출력 0으로 적용하고, 깨울 때 사용자가 저장한 밝기로 돌아간다.
- 감광·꺼짐 상태에서 깨우는 첫 입력은 손을 뗄 때까지 화면 조작에 전달하지 않는다. 다음 입력은 정상 처리하며 Dashboard와 다른 페이지에도 같은 규칙을 적용한다. `지금 화면 끄기`는 자동 절전 설정과 관계없이 즉시 화면을 끈다.
- Wi-Fi 끄기와 MCU 절전은 기본적으로 꺼져 있다. MCU 절전 대기 시간의 기본값은 30초다. 카운트다운은 자동 꺼짐 시점 또는 `지금 화면 끄기`를 누른 시점부터 시작한다. MCU 절전 직전에는 Wi-Fi 설정과 관계없이 무선 정지가 확인되어야 한다. 화면이 켜지면 이전 STA 연결을 복원한다.

## 기존 구현과 이식 경계

| 영역 | 재사용 및 변경 범위 |
| --- | --- |
| 7인치 기준 | `../esp32-p4-hmi-board-main/`의 `modules/power/`, `modules/ui/src/screen_wake_guard.cpp`, `samples/suite/pages/power_saving/`, `samples/suite/tests/screen_wake_guard_test.cpp`, `platform/{windows,hmi}/power/`와 두 host의 호출 순서를 대조한다. 기준 동작과 테스트는 형제 저장소의 `_plan/2026-11/20261113_001_PowerSavingPage.md`에 있다. |
| 공통 정책과 화면 | `modules/power/`의 `ScreenPowerController` 및 백라이트·저장·무선·MCU port를 재사용한다. `samples/suite/pages/power_saving/`의 화면, `samples/suite/app.*`의 공통 깨우기 처리, `samples/suite/i18n/`의 한·영 문구를 연결한다. `samples/suite/profile.json`, `page_registry.json`, `CMakeLists.txt`에 적용 범위와 테스트를 선언한다. |
| 플랫폼과 조립 | `platform/windows/`는 SDL 밝기와 가상 입력·저장을 제공하고, `platform/hmi/`는 Board 공개 기능과 Preferences를 연결한다. HMI 설정 키·타입은 기존 `pwr_*`와 대조하고, 설정이 없거나 잘못되면 기본값을 쓴다. 두 `hosts/*/main.cpp`는 서비스 수명, LVGL 무활동 시간과 tick 순서를 조립한다. `profiles/` 공통 진입 계약에는 필요한 서비스만 추가한다. 현재 등록 프로필은 `sample-suite`다. |
| Board | `boards/jc8012p4a1/board.*`가 밝기 모드와 절전 준비·결과를 공개한다. JD9365 계열 DSI, PPA 회전, GSL3680과 LVGL 재연결은 `boards/jc8012p4a1/internal/`이 맡는다. 기존 `set_backlight_level()`과 `disp_level`을 유지하고 모드가 바뀌어도 사용자 밝기 설정을 덮어쓰지 않는다. |
| 무선 | `modules/connectivity/`의 `WifiApRuntime::set_station_power_suspended()`와 `WifiStaRegistration`을 재사용한다. 현재 무선 끄기 실패를 무시하는 `suspend_for_power()`는 실제 정지 확인과 실패 복구가 가능하도록 수정한다. AP 진단과 STA 검색·연결 중에는 정지를 미룬다. |

시간 목록이 바뀌면 `modules/power/`와 해당 정책 테스트를, 문구가 바뀌면 `samples/suite/i18n/`을 수정한다. 패널·터치가 다른 보드는 해당 Board의 절전 구현과 플랫폼 어댑터에서 대응한다. `camera-gallery`의 활성 상태를 차단 조건에 연결한다. USB CDC 자산 수신은 프로필에서 활성 경로가 확인되면 사용 중 상태를 차단 조건에 연결하고, 도입이 남았다면 이식 시 검증을 추가한다. `mqtt-data`는 이 페이지의 선행 의존성이 없다.

## 실행 단계

### P0 · 공개 계약과 V3 하드웨어 확인

- **상태·의존성** `complete` · V3 카메라 사용자 확인 뒤 착수했다. 부팅 로그의 ESP32-P4 ECO7 v3.2, BSP와 현재 Board의 JD9365·GSL3680 GPIO21, ESP-IDF v5.5.4를 대조했다. GSL3680 INT 파형은 P4에서 확인한다.
- **범위·산출물** 7인치 공개 API·저장 키·테스트, 현재 작업 트리의 Board·HMI 변경, V3 회로도와 BSP를 대조해 재사용 표를 확정한다. `touch_controller.cpp`의 GPIO21 설정을 시작점으로 INT 극성과 펄스·레벨 유지 여부를 조사한다. `platformio.ini` 및 설치 패키지에서 적용되는 ESP-IDF 버전과 GPIO wake, DSI/DPI, PSRAM, LEDC 설정을 확인한다. 구현 시 확인한 태그 또는 커밋의 링크와 참고 동작을 해당 코드 옆에 기록한다. [하드웨어 참고자료](../../_doc/README.md) · [ESP-IDF v5.5.4 ESP32-P4 절전 가이드](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/system/sleep_modes.html)
- **자동 검증** `./tools/project.bat list`로 프로필을 확인하고, `rg`로 양쪽의 절전 계약과 10.1인치 서비스 상태, SDK 헤더를 대조한다. 앱 코드에서 사용할 API와 Board 내부에 남길 동작, 활성·미도입 서비스가 표로 확인되어야 한다.
- **종료 조건** [x] 공개 API·저장 키·V3 주변장치·SDK 버전·활성 차단 조건을 대조했다. 프로필에서 USB MSC, SD 작업자, WAV와 카메라를 확인했다. USB CDC 자산 수신은 이 프로필에 도입될 때 차단 조건을 연결한다.

### P1 · 화면 절전과 첫 입력 차단

- **상태·의존성** `complete` · P0 완료. V3 수동 인수는 P4로 옮겼다.
- **범위·산출물** 공통 controller·화면·guard와 두 호스트의 백라이트·저장 어댑터를 연결한다. 1280×800 UI에서 상태, 시간 설정, `지금 화면 끄기`를 배치한다. HMI는 Preferences에 저장하고 Windows는 7인치와 같이 실행 중 메모리에 보관한다. 입력 처리 순서를 맞춰 누른 채 유지·드래그·손 떼기까지 첫 입력이 소비되도록 한다.
- **자동 검증** 카탈로그 검사와 Windows build/check, HMI build, 입력 격리 검사를 실행한다. 7인치 controller·상태·화면·guard 테스트를 이식해 기본값, 잘못된 시간, 저장 실패, 강제 꺼짐, 화면 전환과 첫 입력 차단을 확인한다.
- **종료 조건** [x] 두 호스트 빌드와 Windows의 언어·테마 전환 및 SDL 입력 회귀를 확인했다.

### P2 · 화면 꺼짐에 따른 Wi-Fi 정지와 복원

- **상태·의존성** `complete` · P1 완료. V3 무선 인수는 P4로 옮겼다.
- **범위·산출물** `RadioPowerPort`를 기존 STA/AP 서비스와 연결한다. 무선 정지 실패 시 기존 연결 복원 또는 재시도가 가능하도록 상태를 정리하고, 실패를 상위 정책으로 돌려준다. 중복 요청은 연결을 반복해서 끊지 않도록 처리한다. 이전에 연결된 STA만 복원하며, 시간 동기화 등 기존 연결성 사용 경로도 확인한다.
- **자동 검증** Windows build/check와 HMI build를 실행한다. 가상 STA/AP에서 옵션 OFF, 정상 정지·복원, 검색·연결·AP 진단 중 보류, 드라이버 정지·복원 실패와 재시도를 검증한다.
- **종료 조건** [x] 가상 STA에서 정지 실패 시 기존 IP 유지, 복원 실패 시 정지 상태 유지와 재시도 후 재연결을 확인했다.

### P3 · MCU light sleep과 터치 복원

- **상태·의존성** `complete` · P2 완료. V3 전류·반복 복원은 P4로 옮겼다.
- **범위·산출물** 7인치 `light_sleep_ready()`와 `light_sleep_until_touch()` 계약을 기준으로 Board 구현과 HMI `McuSleepPort`를 연결한다. 진입 직전 터치와 활성 서비스를 재확인한다. USB MSC, WAV 시작·재생·일시 정지 전환, 카메라 스트림·정리, 활성 AP 및 무선 정지 실패 시 진입을 보류한다. 활성화된 USB CDC 자산 수신이 있으면 같은 경로로 차단한다. Windows는 입력 대기를 모사하고 클릭·터치·키 입력과 창 종료를 처리한다.
- **화면과 복구** 진행 중인 PPA 회전·LVGL flush·프레임 전송을 마친 뒤 DSI 자원을 실제 SDK의 소유권 순서로 정리한다. GSL3680 INT를 기본 wake 후보로 검증하고, 필요하면 타이머 기상 후 터치 판독 방식의 짧은 탭 검출과 전류를 비교한다. 진입 실패와 복귀 시 설정한 wake source를 해제하고 DSI/PPA·LVGL을 재연결해 전체 프레임을 그린 뒤 밝기를 복구한다. 복원이 불가능할 때는 로그를 남기고 Board의 재시작 경로로 복구한다.
- **자동 검증** Windows build/check, HMI build 및 최종 입력 격리 검사를 실행한다. 자동 꺼짐 이후 지연, 진입 보류·실패, 복구 후 다음 무활동 구간, 첫 입력 차단, SDL 종료를 검사한다. HMI 빌드의 RAM/Flash와 버퍼·콜백 수명, Board 경계 검색 결과를 기록한다.
- **종료 조건** [x] HMI 펌웨어 생성, 실패 때 무선 복원, Windows에서 깨우기 입력 소비와 창 닫기를 확인했다. 펌웨어 빌드는 RAM 117,368/327,680 B, Flash 3,175,170/6,553,600 B다.

### P4 · V3 실기기 인수

- **상태·의존성** V3 기본 동작을 사용자가 확인했다. 반복·계측과 아래 잔여 항목은 별도 검증으로 남긴다. 최초 인수용 `build/power-saving-v3.bin` 병합 이미지와 일반 업로드 절차를 마련했다. [실기기 실행 절차](../../README.md#실기기에서-실행)
- **이미지 SHA-256** `a772e649ebe60a0546db548b4de0b4343203aefb9b25b9f31565355517999e8f`
- **화면·터치** Dashboard에서 **절전**을 연다. 감광과 소등, **지금 화면 끄기**, 첫 터치 길게 누르기와 다음 터치, 설정 밝기 및 재부팅 뒤 절전 설정 복원을 확인한다. 카메라 페이지의 상단 Back으로 Dashboard가 열리는지 확인한다.
- **무선** 화면이 꺼질 때 Wi-Fi 끄기를 해제한 상태에서 STA 연결이 유지되는지 확인한다. 옵션을 켜면 STA가 끊기고 깨운 후 같은 AP에서 IP를 다시 얻어야 한다. AP 웹이 활성 상태이면 무선 끄기가 보류돼야 한다.
- **MCU** MCU 절전을 켜고 대기 시간을 짧게 설정한 뒤 화면을 끈다. GPIO21 wake와 250ms 타이머 폴백이 있으며, 짧은 탭·길게 누르기·진입 때 터치한 상태를 구분해 10회 반복한다. 화면·밝기·앱 상태·터치 좌표·STA가 복원되고 첫 터치가 버튼을 작동시키지 않아야 한다.
- **활성 서비스** USB MSC 전송, SD 작업, WAV 시작·재생, 카메라 미리보기·촬영, AP 웹 연결 중에는 MCU가 잠들지 않아야 한다. 서비스를 끝낸 뒤 절전 진입을 확인한다.
- **측정** 시리얼의 `screen-power` 로그와 복귀 시간, 반복 뒤 가용 메모리를 기록한다. 같은 밝기·무선 조건에서 화면만 껐을 때와 MCU까지 잠들었을 때 보드 입력 전류를 비교한다.
- **종료 조건** [ ] V3 터치 복원 10회, 활성 서비스 보호, STA 복원, 입력 전류와 반복 메모리를 기록했다.

#### 2026-12-15 · 실기기 확인과 UART 진단

- 사용자가 V3의 화면 소등과 터치 복원을 확인했다. MCU 절전과 Wi-Fi 복원 결과는 아래 로그에 기록했다.
- 진단 빌드 `build/power-saving-v3-diagnostics.bin`의 앱 체크섬과 UART 로그 문자열을 확인했다. 병합 이미지 SHA-256은 `284df9748623f97e0f3983243bf8abd6b6be86c39d3edee6e1df7b3a2ba2935f`다.
- 기존 이미지에는 SDK 로그 수준 설정 때문에 절전 진입·복귀 메시지가 빠져 있었다. 진단을 포함한 일반 펌웨어는 **USB UART0 P4**의 CH340 포트, 115200에서 `[screen-power]` 메시지를 출력한다. `sleep end result=ESP_OK`와 `cycles`가 1 이상이면 실제 light sleep에서 돌아온 것이다. `wake=gpio`는 GPIO 깨우기, `wake=touch_poll`은 타이머로 깬 뒤의 터치 판독을 뜻한다. `cycles=0` 또는 `sleep skipped`는 MCU가 잠들기 전에 터치한 경우에도 표시될 수 있다.
- MCU는 절전 화면에서 **MCU 절전 사용**을 켜고 대기 시간을 10초로 설정해 확인한다. **지금 화면 끄기**를 누르고 15초 이상 기다린 뒤 터치한다. Wi-Fi는 MCU 절전을 끄고 별도로 시험한다. 같은 LAN의 PC에서 HMI IP에 연속 ping을 보내고 화면 꺼짐 Wi-Fi 옵션을 껐다 켜며 비교한다. `wifi_radio=started`는 무선 재개를 뜻한다. AP 연결과 IP 재획득은 HMI Wi-Fi 화면 또는 공유기에서 확인한다.
- V3에서 `wifi_radio=stopped` → `sleep begin gpio_armed=1` → `sleep end result=ESP_OK wake=gpio cycles=374 polls=373` → `wifi_radio=started` 순서를 확인했다. MCU light sleep과 터치 GPIO 복귀 한 건을 확인했다. 사용자가 터치 복귀 후 STA가 IP를 다시 받아 연결된 것도 확인했다.
- V3에서 사용자가 USB로 SD를 공유하는 동안 화면이 꺼져도 PC에서 SD를 계속 사용할 수 있음을 확인했다. PC에서 안전하게 제거한 뒤 HMI로 반환하고 MCU 절전이 재개되는지는 추가 확인한다.
- 남은 절전 인수 항목은 감광·즉시 소등, 복원 10회와 첫 터치 차단, 밝기·설정 복원, MCU 절전과 Wi-Fi 끄기 옵션을 모두 끈 상태의 STA 유지, 활성 서비스 보호, 복귀 시간·가용 메모리·입력 전류 비교다.

#### 카메라 사용 중 절전 보류

- V3에서 카메라 미리보기 중 무입력 시간이 지나면 화면과 Wi-Fi가 꺼지는 현상이 확인됐다. 기존 카메라 차단은 MCU light sleep 진입 시점에 적용되고 있었다.
- 공통 카메라 페이지는 시작·미리보기·촬영 상태에서 표시 장치의 무입력 시간을 갱신한다. Dashboard로 나가거나 저장된 사진 보기로 전환하면 일반 무입력 시간이 흐른다. Windows와 V3에서 같은 동작을 사용한다.
- Windows 카메라 상호작용 테스트에서 자동 소등 시간을 넘긴 미리보기에 화면과 Wi-Fi가 유지되고, Back으로 Dashboard에 나온 뒤에는 타이머가 다시 적용되는지 검증한다. V3에서는 카메라 미리보기와 Dashboard에서 각각 같은 소등 시간을 넘겨 확인한다.
- V3 확인용 이미지 `build/power-saving-v3-camera-fix.bin`의 앱 체크섬과 기존 UART 진단 문자열을 확인했다. 병합 이미지 SHA-256은 `ff4f451c21c162090c3ba2e2367398504ee599d965931addb5bc32a30ad83270`이다.

## 자동 검증 체크리스트

- [x] P0 `./tools/project.bat list` 및 7인치·10.1인치 공개 계약 대조 결과가 단계 기록과 일치한다.
- [x] P1 `./samples_generate_fonts.bat --check`로 391개 문구와 폰트 입력을 확인했다.
- [x] P1~P3 Windows `sample-suite` 빌드 후 전체 CTest 31/31을 통과했다. 절전 정책·상태·SDL 깨우기, STA 복원 실패와 카메라 Back이 포함됐다.
- [x] P1~P3 HMI `sample-suite` 빌드와 두 호스트 입력 격리가 통과했다.
- [x] P3 플랫폼 어댑터는 공개 Board API를 사용하며, HMI의 LVGL 펌프와 복귀 시 재그리기는 Board의 `LvglPort`에 있다.
