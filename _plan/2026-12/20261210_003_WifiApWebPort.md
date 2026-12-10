# 10.1인치 Wi-Fi AP 웹 제어 이식

작성일 2026-12-10 · `sample-suite` · V3 인수 `complete` · 후속 실기기 회귀 `pending`

## 목표와 구현 결정

10.1인치 V3에서 공유기에 연결된 STA의 IPv4와 통신을 유지하면서 휴대폰을 HMI의 SoftAP에 연결한다. 화면에 Wi-Fi 접속 QR과 웹 주소 QR을 순서대로 안내하고, 웹과 HMI에서 스위치 4개를 어느 쪽에서 눌러도 같은 상태를 표시한다. **AP 종료** 또는 **뒤로 → 종료 확인**을 누르면 브라우저 세션과 AP를 정리하고 기존 STA 통신을 유지한다. 공유기 연결이 없는 상태에서도 휴대폰으로 로컬 웹을 열 수 있어야 한다.

- 7인치 기준은 `samples/suite/pages/wifi_ap_web/`의 페이지·QR·내장 웹, `modules/connectivity/`의 `WifiApRuntime`·`WifiApWebController`·프로토콜, 두 호스트의 AP 어댑터와 관련 테스트다. 7인치 계획 `_plan/2026-11/20261108_018_WifiApWebControlPage.md`에는 AP+STA 공존 인수 기록과 출시 전 확인 항목이 있다. 실제 휴대폰의 QR 두 단계와 양방향 제어는 10.1인치 인수에서 직접 확인한다.
- 10.1인치는 `WifiStaRegistration`과 Hosted STA 어댑터가 있고 V3에서 STA 인수를 마쳤다. `sample-suite`의 레지스트리에는 `wifi`가 있다. 여기에 `wifi-ap-web` 카드, AP 계약, 어댑터와 웹 번들을 추가한다. 날짜·시간, SD 및 WAV의 후속 실기기 검증은 이식의 선행 조건에서 제외한다. [STA 인수 기록](20261209_003_WifiStationPort.md) · [샘플 이식 로드맵](20261208_002_SampleSuitePortRoadmap.md)
- `WifiApStationPolicy::keep_connected`를 기본으로 사용한다. 진행 중인 STA 검색·연결 작업은 원본의 대기/실패 정책을 재사용한다. AP 시작 실패를 STA 중단으로 우회하면 공존 기준을 충족할 수 없으므로 원인을 기록하고 재시도 경로를 검증한다.
- 활성 세션의 상태와 revision은 컨트롤러가 소유한다. HMI 이벤트와 인증된 웹 명령은 같은 계약으로 적용한다. 이전 revision의 명령은 상태를 바꾸지 않고 최신 스냅샷으로 다시 맞춘다. 브라우저 재접속 시 전체 상태를 받고, AP를 다시 시작하면 새 자격 정보와 초기 상태를 제공한다.

## 변경 범위

| 위치 | 구현 범위 |
| --- | --- |
| `modules/connectivity/` | 7인치 AP 포트·수명 모델·revision 컨트롤러·웹 프로토콜과 검증을 이식한다. 페이지와 브라우저 문구는 샘플이 소유한다. |
| `samples/suite/pages/wifi_ap_web/`, `samples/suite/i18n/catalog.json` | 공유 LVGL 페이지와 QR 페이로드, HTML/CSS/JS, 한·영 HMI 문구를 이식한다. 기존 테마와 글꼴 생성기를 사용하고, QR의 여백·대비와 설치된 LVGL 위젯 설정을 확인한다. |
| `platform/windows/connectivity/`, `platform/hmi/connectivity/` | Windows는 가상 AP 상태와 입력을 공급한다. HMI는 기존 STA와 같은 Hosted 무선에서 AP 모드·DHCP·HTTP/WebSocket을 제공한다. AP 초기화는 기존 `esp_hosted_wifi_common.hpp`의 설정을 사용한다. |
| `profiles/runtime/app_contract.hpp`, `hosts/windows/main.cpp`, `hosts/hmi/main.cpp`, `samples/suite/app.cpp` | 호스트가 AP 포트·런타임·컨트롤러를 조립하고 `AppContext`로 전달한다. AP와 STA에 동일한 서비스 인스턴스를 사용하며 각각의 tick 실행 지점을 하나로 정한다. LVGL 페이지는 스냅샷을 읽고 화면 이탈 시 페이지 소유 콜백·타이머를 해제한다. |
| `samples/suite/page_registry.json`, `samples/suite/profile.json`, `samples/suite/CMakeLists.txt`, `tools/hmi_project/generate.py` | 기존 registry와 생성 입력을 따라 공통·호스트 소스, 자산 및 테스트를 선택한다. 호스트 코드에서 페이지 ID를 직접 판별할 필요가 없도록 구성한다. |

이 범위에서는 브라우저 레이아웃 변경은 `web/`, QR 문구 변경은 샘플 페이지와 카탈로그, Hosted 차이는 HMI 어댑터에서 처리한다. 10.1인치 STA에서 검증한 ESP-Hosted·SDIO 설정을 사용한다. Board API 또는 C6 펌웨어 변경이 필요한 증거가 생기면 그 원인과 영향 범위를 계획에 먼저 기록한다. [ESP-IDF v5.5.4 AP+STA 예제](https://github.com/espressif/esp-idf/blob/v5.5.4/examples/wifi/softap_sta/main/softap_sta.c) · [ESP32-C6 AP+STA 채널 규칙](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32c6/api-guides/wifi.html#home-channel)

## 실행 단계

### A1 · 공통 상태 및 Windows 화면

상태 `complete` · 2026-12-10 Windows 검증 완료.

- 7인치 계약과 10.1인치 `WifiStaRegistration`의 검색·연결·취소·절전·IP 상태를 대조한다. AP 런타임, 컨트롤러, Windows 가상 AP와 QR 페이지를 이식하고 Dashboard 카드에 연결한다. 본문과 상태 문구는 카탈로그에서 가져온다.
- 공통 테스트로 중복 시작, STA 작업 중 대기, 시작 실패와 재시도, 정상 종료, STA IP 유지, revision 충돌, 재접속 스냅샷, QR 문자열 이스케이프와 화면 이탈을 검증한다. Windows 빌드 후 같은 프로필의 `check`를 실행한다.
- SDL 1024×600 및 1280×800에서 AP 시작 → Wi-Fi QR → URL QR → 스위치 → 종료 확인 흐름을 가상 입력으로 재현한다. 한·영 라이트/다크에서 안내와 버튼이 잘리지 않고 상태가 유지되는지 확인한다.
- [x] Windows `sample-suite` 빌드 후 21개 테스트가 통과했다. 1024×600 및 1280×800에서 두 QR 단계, 양방향 명령, 브라우저 재접속 상태, 언어/테마 변경 및 종료 확인을 검증했다. 화면 캡처는 `.local/wifi-ap-web-*.png`에 있다.

### A2 · 웹 번들과 Hosted AP+STA 조립

상태 `complete` · 2026-12-10 웹 화면 검증, V3 컴파일 및 격리 검사 완료.

- 7인치 `tools/assets/web/embed_web_bundle.py`, `tools/tests/test_web_bundle.py` 및 `web_bundle.json`을 이식해 HTML/CSS/JS를 재생성하고 HMI에 연결한다. 페이지를 제공하는 `/`, 상태 확인용 `/healthz`, 제어용 `/ws`를 기존 계약과 대조한다. 7인치 서버는 포트만 지정하므로 10.1인치에서는 실제 SoftAP 주소로 수신 범위를 제한하고 일반 LAN에서 STA 주소로 접속을 시도해 제한을 확인한다.
- HMI에서 `WIFI_AP_STA` 진입 시 진행 중인 STA 작업과 충돌하지 않게 하고, 종료·부분 시작 실패에서 AP와 소켓만 정리한다. 기존 STA 포트의 초기화 또는 절전·복귀 경로가 무선 전체를 전환하는 경우를 대조한다. STA가 AP와 같은 채널을 사용하므로 공유기 재연결 후 휴대폰 WebSocket이 다시 연결되고 상태를 복구하는지 확인한다.
- 로컬 브라우저에서 테스트 응답을 주입해 360×800 및 390×844 화면, 초기 인증과 스위치 갱신·재접속을 검증한다. V3 펌웨어를 컴파일해 RAM/플래시를 직전 `sample-suite` 빌드와 비교하고, 두 호스트의 생성 입력으로 격리 검사를 실행한다. 소켓·QR 버퍼 수명과 네트워크 처리 중 LVGL 응답성에 영향을 줄 수 있는 호출을 검토한다.
- [x] 웹 번들 테스트 4개와 생성물 일치 확인을 통과했다. Chrome 360×800 및 390×844에서 테스트 WebSocket으로 인증·명령·재접속·접근 거부를 검증했다. 브라우저 캡처는 `.local/wifi-ap-browser-*.png`에 있다.
- [x] Arduino 3.3.9의 `NetworkServer` 대신 IPv4와 AP 인터페이스를 지정하는 lwIP 소켓을 사용했다. AP 종료와 부분 시작 실패 시 소켓을 닫고 `WiFi.enableAP(false)`를 호출한다. AP 사용 중 기존 저장 STA가 끊기면 5초 간격으로 복구를 시도하며, 가상 STA 강제 단절 테스트가 통과했다. 실제 C6 채널 전환과 LAN에서의 접속 제한 검증은 A3에서 실시한다.
- [x] 최종 Windows 테스트 21개, V3 `sample-suite` 컴파일과 두 호스트 프로필 격리 검사가 통과했다. 정적 RAM 113,772바이트, 플래시 3,001,816바이트다. 직전 계획의 WAV 빌드 기록과 비교하면 각각 336바이트, 83,266바이트 증가했다. 새 소켓 슬롯은 3개로 제한하며 HTML은 플래시의 번들을 참조한다.

### A3 · V3와 휴대폰 인수

상태 `complete` · 2026-12-10 사용자가 V3의 휴대폰 웹 제어 동작과 AP 전환 중 기존 STA 통신 유지를 확인했다. [실기기 실행 절차](../../README.md#실기기에서-실행)

- 빌드 결과는 `.pio/build/hmi/sample-suite/hmi-sample-suite/firmware.factory.bin`에 있다. V3에서 Dashboard의 **Wi-Fi 설정**을 열어 STA 주소를 확인하고 같은 공유기의 PC에서 그 주소로 연속 ping을 실행한다. 이어서 **Wi-Fi AP 웹 제어 → AP 시작**을 누른다. UART0 115200에서 `[wifi-ap] ready`, `[wifi-ap] stopped`, `heap`, `min_heap`을 확인한다.
- [x] 같은 공유기의 PC에서 `ping -t 192.168.10.29`를 실행했다. 사용자가 AP를 껐다 켜는 동안 V3의 같은 STA 주소에서 ping 응답이 계속 왔다고 확인했다.

#### 첫 실기기 확인

- V3의 STA는 채널 9에서 IPv4를 받았고, 휴대폰 연결 뒤 HMI에 **2단계 · 웹 열기**가 표시됐다. AP 시작 로그의 주소는 `192.168.4.1`이었다. 휴대폰 브라우저에서는 `http://192.168.4.1/healthz`에 연결할 수 없었다. AP 연결 표시는 DHCP 주소 할당과 HTTP 통신의 검증 근거에서 제외한다.
- 비교 빌드는 서버 수신 주소를 SoftAP IPv4에 바인딩하고 `SO_BINDTODEVICE`를 제외한다. 2026-12-10 V3 컴파일에 성공했다. 정적 RAM은 113,772바이트, 플래시는 3,002,054바이트다. 정상 STA 주소에서 포트 80이 열리지 않는지 다시 확인한다. UART의 `listener`, `associated`, `tcp accepted`, `http health`로 DHCP 및 HTTP 진행 단계를 확인한다. 요청 전문, AP 비밀번호와 세션 토큰은 기록하지 않는다.
- 2026-12-10 휴대폰이 `192.168.4.2`를 할당받았고, 비교 펌웨어 업로드 안내 뒤 사용자가 웹 연결이 정상 동작한다고 확인했다. 이 결과는 로컬 웹 연결의 실기기 근거로 기록한다.

### A4 · 후속 실기기 회귀

상태 `pending` · A3 인수 뒤 별도 일정에서 수행한다. 아래 A4 항목은 연결 복구, 접속 제한, 반복 동작의 검증 기준으로 유지한다.

## 자동 검증 체크리스트

- [x] A1/A2 `./tools/project.bat build --host windows --profile sample-suite` 후 `./tools/project.bat check --host windows --profile sample-suite`에서 21개가 통과했다. 인증·revision 충돌·이전 세션 거부와 공유기 단절 뒤 저장 STA 복구를 자동 검증했다.
- [x] A1 `./samples_generate_fonts.bat --check`에서 한·영 274개 문구와 내장 사용자 글꼴 176개 블록을 확인했다. 페이지 재진입과 두 QR 문자열 검증도 통과했다.
- [x] A2 `./.venv/Scripts/python.exe tools/assets/web/embed_web_bundle.py --config samples/suite/pages/wifi_ap_web/web_bundle.json --check`와 `./.venv/Scripts/python.exe -m unittest discover -s tools/tests -p test_web_bundle.py -v`가 통과했다.
- [x] A2 `./tools/project.bat build --host hmi --profile sample-suite` 후 `./tools/project.bat check --scope isolation`이 갱신된 Windows/HMI `sample-suite` 입력을 확인했다. 빌드 로그는 `.local/wifi-ap-web-hmi-build.log`에 있다.

## 수동 검증 체크리스트

- [x] A1 Windows 1024×600과 1280×800의 한·영 라이트/다크 캡처에서 두 QR 안내, 수동 접속 정보, 스위치 4개와 종료 확인의 배치를 검사했다.
- [x] A2 로컬 브라우저에서 인증 대기, 정상 접속, 연결 끊김과 재접속을 모의 응답으로 확인했다. 360×800 한국어 라이트와 390×844 영어 다크에서 가로 스크롤 없이 조작된다.
- [x] A3 같은 공유기의 PC에서 `192.168.10.29`로 연속 ping을 실행했다. 사용자가 AP 종료·시작 중에도 응답이 유지됐다고 확인했다.
- [ ] A4 두 QR의 접속 흐름과 휴대폰의 인터넷 없음 안내 중 로컬 접속을 확인한다. 유효한 토큰 없이 스위치를 바꿀 수 없고, 공유기 LAN에서 HMI의 STA 주소로 제어 페이지와 WebSocket을 열 수 없다.
- [ ] A4 HMI→웹, 웹→HMI 각각 네 스위치의 상태를 확인한다. 7인치 기준의 300 ms 목표를 같은 화면 녹화로 비교한다. 브라우저 새로고침과 휴대폰 재연결 뒤 현재의 네 상태가 복구된다.
- [ ] A4 AP 동작 중 공유기 연결이 끊겼다가 돌아오면 STA와 웹이 복구되고 스위치 상태가 유지된다. STA 연결 없이 시작해도 휴대폰이 로컬 웹에 접속한다.
- [ ] A4 종료 취소 시 세션이 유지되고, 종료 확인 뒤 AP와 웹 연결이 닫힌다. 재시작 뒤 이전 URL 토큰은 사용할 수 없다. 시작·종료·페이지 왕복 10회 동안 재부팅, 멈춤, 중복 동작 또는 반복적인 내부 힙 감소가 없다.
