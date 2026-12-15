# 7인치·10.1인치 공통 앱과 보드별 빌드

한 `sample-suite` 소스를 Windows의 두 화면 크기와 두 HMI 보드에 연결한다. 보드 공통 동작을 검증한 뒤 7인치의 기존 `main`을 같은 구조에 연결한다. VS Code의 PlatformIO 환경 이름은 `hmi-<board-id>-<profile-id>`로 통일한다. 현재 실행 명령과 업로드 절차는 [프로젝트 README](../../README.md)에 둔다.

## 기준 구현과 변경 범위

| 대상 | 기준과 책임 |
| --- | --- |
| 7인치 기존 프로젝트 | 형제 프로젝트 `esp32-p4-hmi-board-main`의 `profiles/registry.json`에는 `main`과 `sample-suite`가 있다. `boards/jc1060p470c/config.hpp`는 1024×600을, `platformio.ini`는 `esp32-p4-evboard`와 부팅 시 USB CDC 사용을 정의한다. |
| 10.1인치 현재 프로젝트 | `profiles/registry.json`에는 `sample-suite`가 있다. Windows는 1280×800이 기본이고 HMI는 `esp32-p4_r3`, UART0와 ECO7용 SDK를 사용한다. 화면·터치 초기화는 `boards/jc8012p4a1/`에서 관리한다. |
| 앱·UI | `samples/suite/`와 `modules/`의 소스·페이지·자산을 함께 사용한다. 레이아웃은 표시 영역에 맞추고, 하드웨어 동작은 `AppContext`의 서비스로 전달한다. |
| Windows | `hosts/windows/`가 선택한 보드의 논리 해상도로 기존 SDL 포트를 열고 공통 앱을 조립한다. 화면 표시 모드는 같은 실행 파일의 `run --board`로 선택한다. |
| HMI | `tools/hmi_project/`가 프로필과 보드 조합에서 PlatformIO 환경 및 소스 목록을 생성한다. `hosts/hmi/`와 `platform/hmi/`가 Board 공개 API를 공통 앱 서비스에 연결한다. |

## P1. Windows 두 크기와 10.1인치 개발 환경

- **상태** `complete`
- **의존성** 없음.
- **목표와 산출물** 같은 Windows 실행 파일이 `jc1060p470c`와 `jc8012p4a1`을 선택할 수 있다. PlatformIO와 BAT가 `hmi-jc8012p4a1-sample-suite`를 공용으로 사용한다. VS Code에서는 `jc8012p4a1_prepare_vscode.bat`로 환경을 준비하고 필요할 때 `.pio/ports.ini`에서 포트를 고정한다.
- **자동 검증** `build --host windows --profile sample-suite` 후 `check --host windows --profile sample-suite`에서 두 부팅 검사를 실행한다. `Basic` 카운터와 화면 복귀는 두 해상도의 기존 SDL 입력 테스트로 확인한다. `jc8012p4a1_prepare_vscode.bat`, `pio project config`, `samples_build_hmi.bat`, `pio run -e hmi-jc8012p4a1-sample-suite`, `check --scope isolation`을 검사한다. 지원되지 않는 7인치 HMI 지정이 준비 명령에서 거부되는지 확인한다.
- **수동 검증** Windows 두 크기의 화면 캡처에서 Dashboard 배치를 검토한다. VS Code 하단 환경 선택기에서 10.1인치 환경을 선택하고 PlatformIO 프로젝트 갱신 결과를 확인한다. 실기기 업로드는 P3에서 확인한다.
- [x] 두 Windows 시작 화면이 1024×600 및 1280×800으로 생성됐다. `Basic` 상호작용과 두 부팅 검사를 포함한 CTest 34개가 통과했다.
- [x] 10.1인치 환경에서 `esp32-p4_r3`, 보드 옵션 및 로컬 포트 설정의 병합을 확인했다. BAT와 PlatformIO 직접 실행이 같은 경로에 펌웨어를 생성했고, 두 호스트의 생성 입력 격리 검사와 잘못된 보드 지정 거부가 통과했다.
- [x] 두 Dashboard 캡처를 검토했다. VS Code에서 예전 `hmi-sample-suite` 선택을 `hmi-jc8012p4a1-sample-suite`로 바꾼 뒤 프로젝트 갱신 성공 메시지를 확인했다.

## P2. 7인치 Board 패키지와 공통 샘플 조립

[7인치 실기기용 sample-suite 실행 계획](20261215_003_Jc1060p470cSampleSuiteIntegration.md)에서 구현 순서, VS Code 환경, 펌웨어 빌드와 실기기 인수 항목을 관리한다.

- **상태** `complete`
- **의존성** P1 완료.
- **목표와 산출물** 두 HMI에서 같은 `sample-suite` 페이지를 컴파일한다. 기존 7인치 `Board`의 `audio()`·`camera()` 참조 반환, USB MSC 소유권 전환, 저장소 재시도, USB 자산 업데이트 계약을 검토한다. 10.1인치의 nullable 카메라, RTC와 다른 저장소 수명 계약도 실제 호출부와 대조한다. 공통 포트는 유지하고 `platform/hmi/`가 보드별 차이를 연결한다.
- **빌드 입력** `profiles/`의 HMI 보드 선언을 확장하고 `tools/hmi_project/`의 생성 경로와 보드별 설정에 보드 ID를 반영한다. `hmi-jc1060p470c-sample-suite`를 추가하고, 생성 입력과 결과물을 보드별로 고립시킨다. GPIO·화면 회전·터치 좌표 및 보드 기능 상태는 `boards/`와 HMI 어댑터에서 관리한다. Windows의 두 화면은 계속 같은 페이지 소스를 쓴다.
- **자동 검증** `build --host hmi --profile sample-suite --board jc1060p470c`와 같은 명령의 `--board jc8012p4a1` 조합이 모두 성공한다. `check --scope isolation`이 두 HMI 대상을 확인한다. 두 환경의 전처리 플래그와 보드 소스 목록을 대조한다.
- **수동 검증** 제조사 문서와 기존 7인치 구현을 보며 패널·터치·부트 설정, 전원·카메라·저장소 사용 조건을 대조한다. 실제 보드의 판정은 P3에서 기록한다.
- [x] 기존 공개 계약을 대조했고 두 대상의 펌웨어를 생성했다.
- [x] 동일한 샘플 소스와 대상별 드라이버가 포함되는 것을 생성 입력 검사로 확인했다.

## P3. 두 실기기 검증과 main 이식

- **상태** `pending`
- **의존성** P2 완료. `main` 이식은 아래의 두 `sample-suite` 실기기 확인 뒤 시작한다.
- **목표와 산출물** 기존 7인치와 새 두 보드에서 샘플 동작을 비교한 뒤 `apps/main/`과 그 프로필·자산을 연결한다. 7인치의 기존 화면·입력·저장소 동작을 기준으로 유지한다.
- **자동 검증** `main` 등록 후 Windows `build`와 `check`, 7인치·10.1인치 HMI `build --profile main --board <id>`, 그리고 생성 입력 격리 검사를 실행한다.
- **수동 검증** 각 보드에서 지정한 환경과 UART 포트로 사용자가 업로드한다. 부팅 로그, LCD 방향과 터치 네 모서리, 페이지 탐색, 밝기·음량, SD 공유와 반환, 카메라, 절전 복귀를 확인한다. `main`에서도 두 보드의 주요 조작과 자산 로딩을 확인한다.
- [ ] 두 `sample-suite` 실기기 결과가 기존 동작 기준을 만족한다.
- [ ] 두 보드용 `main` 빌드와 실기기 인수가 완료된다.

## 자동 검증 체크리스트

- [x] P1에서 Windows 양쪽 해상도 시작 검사, 10.1인치 펌웨어 컴파일, 생성 입력 격리를 확인했다.
- [x] P2에서 두 `sample-suite` HMI 빌드와 격리를 확인했다.
- [ ] P3에서 Windows `main` 테스트와 두 HMI 펌웨어를 확인한다.

## 수동 검증 체크리스트

- [x] Windows 두 크기의 Dashboard와 VS Code에서 선택하고 갱신한 보드 환경을 확인했다. 카운터·탐색과 빌드는 위 자동 검증 결과에 기록했다.
- [ ] 두 실기기의 LCD·터치·주변장치와 부팅 로그를 확인한다.
- [ ] `main`의 주요 기능과 자산 로딩을 두 실기기에서 확인한다.
