# 10.1인치 날짜·시각 이식

작성일 2026-12-10 · `sample-suite` · SD 실기기 검증과 독립적으로 진행한다.

## T1 · 공통 화면과 Windows 가상 시각

상태 `complete`. Dashboard와 Wi-Fi 서비스를 사용한다.

- 7인치판의 `modules/time/`, `platform/windows/time/`, `samples/suite/pages/date_time/`에서 날짜 규칙, 동기화 정책, 시각 편집과 테스트를 가져온다. 10인치 공통 상단바와 한·영 카탈로그를 연결하고, 앱이 페이지 전환과 무관하게 시각 모델을 유지한다.
- Windows는 기존 가상 Wi-Fi 연결 상태와 프로세스 내부 가상 시계를 사용한다. 편집·적용은 Windows 시스템 시계를 변경하지 않는다.
- 종료 기준은 아래 T1의 자동 검증과 두 해상도 UI 검증이다.

## T2 · 10.1인치 HMI의 시스템 시각과 SNTP

상태 `blocked`. 펌웨어 빌드, 입력 격리, V3의 인터넷 연결 후 시각 동기화를 확인했다. Wi-Fi를 끈 상태에서의 수동 설정과 Dashboard 복귀 후 시각 진행은 별도 확인이 남았다.

- `platform/hmi/time/`에서 V3의 Wi-Fi IP 상태, 시스템 시각과 SNTP를 연결한다. HMI 시각 표시에 한국 표준시를 사용한다. RTC의 I/O는 T3에서 연결한다.
- Wi-Fi에서 IP를 얻으면 동기화를 시작하고 실패 시 공통 정책에 따라 재시도한다. 날짜·시각 페이지 밖에서도 시계와 동기화 상태를 갱신한다.
- 종료 기준은 `sample-suite` 펌웨어 컴파일, 호스트 입력 격리 및 아래 T2의 실기기 조작이다.

## T3 · V3 RTC

상태 `blocked`. RTC 연동과 로컬 검증을 완료했으며 V3의 CR1220 장착·제거 상태에서 전원 재인가 확인이 남았다.

- BSP 회로도의 U9는 RX8025T-UC다. RTC는 터치와 I²C0(GPIO7 SDA, GPIO8 SCL)를 공유하고, BT1 CR1220과 ESP_3V3가 D7 BAT54C를 통해 VRTC를 공급한다. 실제 배터리 백업과 보드 부품은 전원 재인가 때 확인한다. [커넥터 및 RTC 회로도](../../_doc/JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/5-Schematic/4_CONN.png)
- Board는 RX8025T가 제공하는 데이터 손실 플래그와 달력 값을 검증한다. HMI 어댑터가 공통 시간 계약에 연결한다. 유효한 RTC는 부팅 시 시스템 시각을 초기화하고, 유효하지 않으면 기존 SNTP가 시각을 복구한다. 수동 설정과 SNTP 보정은 기존 컨트롤러 정책에 따라 RTC에 기록한다. [Epson RX-8025T 애플리케이션 매뉴얼](https://device.report/m/9762b149ae9f4cda76ef4b56c6d84e77e31052d1c51ce1f043cee062e1c306a5)
- 2026-12-10 사용자 확인에서 RTC 배터리 없이 전원을 껐다 켜면 시각이 초기화됐고, 인터넷에 연결하면 정상 시각으로 돌아왔다. 배터리를 장착한 상태의 시각 유지 검증은 RTC 연동 후 진행한다.

## 자동 검증 체크리스트

- [x] T1 `./samples_generate_fonts.bat --check`에서 한·영 문구 189개와 내장 글꼴 176블록을 확인했다. `./tools/project.bat build --host windows --profile sample-suite` 후 `./tools/project.bat check --host windows --profile sample-suite`의 테스트 13개가 통과했다.
- [x] T2 `./tools/project.bat build --host hmi --profile sample-suite`에서 V3 펌웨어를 생성했다. 정적 RAM 44,260바이트, 플래시 2,440,302바이트를 사용한다. `./tools/project.bat check --scope isolation`에서 Windows와 HMI의 `sample-suite` 입력을 확인했다.
- [x] T3 `./tools/project.bat build --host windows --profile sample-suite`와 같은 프로필의 `check`에서 테스트 14개가 통과했다. RX8025T BCD 변환, VLF 데이터 손실 거부, VDET만 설정된 시각 허용, SNTP 첫 보정 후 오프라인 RTC 복원을 확인했다. `./samples_generate_fonts.bat --check`와 `./tools/project.bat check --scope isolation`도 통과했다.
- [x] T3 `./tools/project.bat build --host hmi --profile sample-suite`가 Arduino 3.3.9 및 ESP-IDF 5.5.4에서 V3 펌웨어를 생성했다. 정적 RAM 44,260바이트, 플래시 2,441,558바이트를 사용한다.

## 수동 검증 체크리스트

- [x] T1 Windows 1024×600과 1280×800에서 실제 SDL 포인터 좌표로 편집과 적용을 확인했다. 한·영 및 테마 전환에서 편집 값을 유지했고, 모의 동기화와 재진입 시 시각 유지도 확인했다. 로컬 화면 캡처는 `.local/time-port-date-time*.png`에 있다.
- [x] T2 2026-12-10 사용자 확인으로 V3가 인터넷 연결 후 날짜·시각을 정상 갱신하고, 전원 재인가 후에도 재연결하면 시각이 복구되는 것을 확인했다.
- [x] T2 2026-12-10 사용자가 날짜·시각 화면의 Wi-Fi 상태 문구 개선이 V3에서 정상 동작한다고 확인했다.
- [ ] T2 [실기기 실행 절차](../../README.md#실기기에서-실행)로 V3를 준비한다. Wi-Fi를 끈 상태에서 **날짜와 시간 → 날짜·시각 적용**을 누르면 시스템 시각과 `수동 설정` 출처가 표시된다. Dashboard로 나갔다 돌아와도 시각이 진행한다.
- [ ] T3 CR1220 장착 상태에서 인터넷으로 한 번 동기화한 뒤 전원을 완전히 끊었다 켠다. Wi-Fi 없이 부팅해 시간 출처 `RTC`와 전원 차단 중 경과 시간이 반영된 시각을 확인한다.
  - 사용자 확인에서 Wi-Fi를 끄고 부팅했을 때 `RTC` 출처와 `RTC available`이 표시됐다. 전원 차단 중 경과 시간은 별도 확인 항목으로 남겨 둔다.
- [ ] T3 CR1220을 제거한 상태에서 전원을 완전히 끊었다 켠다. Wi-Fi 없이 부팅하면 시각이 미설정으로 표시되고, 인터넷 연결 후 `네트워크`로 복구된다. RTC 검사 전후 터치가 계속 동작한다.
