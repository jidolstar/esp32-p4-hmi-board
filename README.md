# ESP32-P4 7인치·10.1인치 HMI

Windows 시뮬레이터와 ESP32-P4 두 보드에서 같은 LVGL 화면과 앱 로직을 사용합니다. 7인치 JC1060P470C는 1024×600, 10.1인치 JC8012P4A1 V3는 1280×800으로 실행합니다.

| 실행할 앱 | 프로필 | Windows에서 시작 |
| --- | --- | --- |
| [GO 모니터링](apps/go/profile.json) · 측정값 조회, 이력과 그래프 비교 | `go` | `.\go_run_windows.bat` |
| [기능 샘플](samples/suite/profile.json) · 한·영 입력, Wi-Fi, MQTT, SD, 카메라 등 13개 화면 | `sample-suite` (기본값) | `.\samples_run_windows.bat` |

[하드웨어 참고자료](_doc/README.md) · [GO 펌웨어 서버 운영 가이드](_doc/go_hmi_firmware_server.html) · [개발 계획](_plan/README.md) · [공통 UI](modules/ui/README.md)

## 처음 실행하기

새 PC에는 `uv`를 설치합니다. 배치는 `%USERPROFILE%\.local\bin`과 PATH에서 `uv.exe`를 찾습니다. 저장소 루트에서 PowerShell을 열고 아래 명령으로 프로필을 확인한 뒤 원하는 앱을 실행합니다. 보드 선택 메뉴를 열려면 `--board`와 보드 ID를 생략합니다.

```powershell
.\tools\project.bat list
.\go_run_windows.bat --board jc8012p4a1
.\samples_run_windows.bat --board jc1060p470c
```

첫 실행 시 `uv`가 `.local/python/`에 Python 3.12를 준비하고 `.venv/`를 만듭니다. 배치가 가상환경을 사용하므로 따로 활성화할 필요가 없습니다. 첫 Windows 빌드에서는 필요한 빌드 도구와 LVGL, SDL2를 내려받습니다. 창을 닫거나 Esc를 누르면 종료합니다.

보드 참고자료까지 열려면 `git submodule update --init`으로 두 서브모듈을 받습니다. HMI 빌드에는 VS Code PlatformIO 확장의 Core 또는 별도로 설치한 PlatformIO Core가 필요합니다.

## GO 앱 실행과 빌드

루트의 `go_*.bat`는 `go` 프로필을 선택합니다. 대상 선택 메뉴에서 보드나 호스트를 고르면 다음에 바로 실행할 BAT 명령과 같은 작업을 하는 `tools/project.bat` 명령이 표시됩니다.

| BAT | 작업 |
| --- | --- |
| `go_run_windows.bat` | 7인치(1024×600) 또는 10.1인치(1280×800) 시뮬레이터 실행 |
| `go_prepare.bat` | Windows와 보드별 PlatformIO 빌드 입력 생성 |
| `go_build.bat` | Windows, 보드 하나 또는 두 보드, 전체 빌드 |
| `go_release.bat` | 관리자 로그인, 다음 버전 조회, 두 보드 빌드, 릴리스 등록 및 게시 선택 |
| `go_run_hmi.bat` | 선택한 보드와 COM 포트로 펌웨어 빌드 및 업로드 |
| `go_generate_fonts.bat` | GO 카탈로그와 고정 글꼴, 사이트·포인트 이름용 글꼴 생성. `--check`로 생성 결과 검사 |

```powershell
.\go_prepare.bat --host all
.\go_build.bat --host windows
.\go_build.bat --host hmi --board all
.\tools\project.bat check --host windows --profile go
.\go_generate_fonts.bat --check
```

HMI 빌드 결과는 `.pio/build/hmi/hmi-jc1060p470c-go/firmware.bin`과 `.pio/build/hmi/hmi-jc8012p4a1-go/firmware.bin`에 생성됩니다. 실기기 실행 메뉴에서는 연결한 보드의 실제 COM 포트를 선택합니다.

### GO 계정 연결과 그래프 비교

1. HMI에서 **설정 → Wi-Fi**를 열어 네트워크에 연결합니다. 숨겨진 SSID는 **직접 입력**을 선택합니다. Windows의 Wi-Fi는 가상 네트워크이며 GO 조회에는 PC 네트워크를 사용합니다.
2. **설정 → GO 계정 → API 키 등록·변경**에서 **직접 입력** 또는 **QR로 입력**을 선택합니다. 직접 입력할 때는 `go_data_` 뒤의 영문·숫자 48자를 입력합니다. QR을 스캔한 경우에도 키를 확인한 뒤 **API 키 등록**을 누릅니다.
3. **설정 → 표시 데이터**에서 모니터링할 측정 항목을 선택합니다. 모니터링 화면에서 항목을 눌러 이력을 확인합니다.
4. **그래프 비교**에서 종류와 단위가 같은 항목 2~3개를 선택한 뒤 **비교 보기**를 누릅니다. 이전 조합은 **최근 비교 다시 보기**에서 다시 열 수 있습니다.

HMI는 재시작 시 저장한 Wi-Fi와 API 키를 복원합니다. Windows 화면 테스트는 테스트 응답을 사용하므로 운영 키 없이 실행할 수 있습니다.

개발용 키를 빌드에 포함하려면 [예제 헤더](apps/go/go_api_credentials.example.hpp)를 `apps/go/go_api_credentials.local.hpp`로 복사해 사용합니다. 이 파일은 Git과 GO 릴리스 패키지 빌드에서 제외됩니다. 기존 빌드에서 헤더를 처음 추가하거나 제거한 경우 `(Get-Item .\apps\go\app.cpp).LastWriteTime = Get-Date`로 소스 수정 시각을 갱신한 다음 다시 빌드합니다.

### 기기에서 OTA 업데이트

서버에 등록된 HMI를 Wi-Fi에 연결하고 **업데이트 확인**에서 새 버전을 확인합니다. **업데이트 설치**를 승인하면 기기가 펌웨어를 내려받아 기록하고 검증한 뒤 재시작합니다. 재시작 후 표시된 버전을 확인합니다.

### GO 릴리스

**`.\go_release.bat`를 인자 없이 실행하면 빌드 성공 후 운영 서버에 두 이미지를 자동 등록합니다.** 게시 여부는 등록 후 선택합니다. 로컬 패키지만 만들려면 `.\go_release.bat --local`을 사용합니다.

프로젝트 명령으로는 `.\tools\project.bat go-release`를 실행합니다. 등록한 버전과 게시 상태는 [운영 관리자](https://go-secure.polylink.co.kr/hmi-firmware)에서 확인합니다.

1. 열린 브라우저에서 Google 관리자 계정으로 로그인합니다. 직접 실행한 터미널에 표시된 연결 코드를 5분 안에 입력하고 승인합니다. 승인 권한은 다음 버전 한 건에 한하며 최대 1시간 동안 유효합니다. 등록이 끝날 때까지 관리자 계정에서 로그아웃하지 마세요.
2. 서버가 알려 준 버전을 확인하고 변경 이력을 여러 줄로 입력합니다. 마침표 하나만 입력한 줄로 마칩니다. 바로 마침표를 입력하면 이력을 생략합니다.
3. 두 보드의 앱을 빌드합니다. 버전과 보드 표시를 검사한 뒤 두 이미지와 변경 이력, SHA-256을 담은 `release.json`을 `build/go-releases/` 아래에 보관합니다.
4. 빌드가 성공하면 두 이미지를 자동으로 업로드합니다. 서버가 반환한 크기와 SHA-256이 로컬 파일과 일치하면 게시 여부를 한 번 묻습니다. Y를 입력하면 즉시 게시합니다. N 또는 Enter를 누르면 서버에 등록된 상태로 남아 관리자 화면에서 나중에 게시할 수 있습니다.

이미 빌드한 패키지는 `.\go_release.bat --package <패키지_폴더>`로 다시 빌드하지 않고 등록할 수 있습니다. 서버의 다음 버전과 일치해야 하며 저장된 변경 이력을 그대로 사용합니다.

빌드 중 같은 버전이 먼저 등록되면 새 버전으로 다시 실행합니다. 전송 중 연결이 끊기면 재시도 전에 관리자에서 등록 및 게시 상태를 확인합니다.

| 명령 | 대상 |
| --- | --- |
| `.\go_release.bat --server dev` | [개발 관리자](https://ewave-go-admin.appabest.com/hmi-firmware) |
| `.\go_release.bat --version 1.0.14` | 지정한 버전으로 로컬 패키지만 생성 |
| `.\go_release.bat --local` | [프로필 기본 버전](apps/go/release_version.txt)으로 로컬 패키지만 생성 |

서버 연결에는 GO 관리자 웹의 연결 승인 화면과 `/api/admin/hmi/cli/` API가 함께 배포되어 있어야 합니다. 서버에는 변경 이력 열을 추가하는 마이그레이션, 요청 간에 공유되는 잠금 지원 캐시, 두 이미지를 한 번에 받을 수 있는 업로드 설정이 필요합니다. 서버 배포 전에는 로컬 패키지를 만들어 관리자에서 수동 등록할 수 있습니다.

## 샘플 실행과 검증

Dashboard에서 기능을 선택합니다. 상단 버튼으로 화면 언어를 바꾸고, `Text Input`의 가상 키보드에서 입력 언어를 따로 선택합니다. **MQTT 데이터**에서는 메시지를 수신하고 시험 메시지를 발행할 수 있습니다. 평문 MQTT를 사용하므로 신뢰할 수 있는 테스트망에서 [로컬 MQTT 테스트 서버](samples/mqtt-test-server/README.md)로 확인합니다.

```powershell
.\samples_build.bat --host windows
.\tools\project.bat check --host windows --profile sample-suite
```

메뉴에서 보드를 고르면 다음에 같은 보드를 바로 실행할 수 있는 명령이 표시됩니다. 자동 실행에서는 아래처럼 `--board` 옵션으로 보드를 지정합니다. 창 제목에서 선택한 보드를 확인할 수 있습니다.

```powershell
.\samples_run_windows.bat --board jc1060p470c
.\samples_run_windows.bat --board jc8012p4a1
```

Windows 실행 파일에 `--board jc1060p470c --screenshot <경로.bmp>`를 전달하면 7인치 시작 화면을 저장할 수 있습니다. `--board jc8012p4a1`을 선택하면 10.1인치 시작 화면을 저장합니다. Windows의 보드 ID는 화면 크기와 **인터페이스 정보**의 안내 대상을 선택합니다.

### 샘플 빌드와 PlatformIO 환경

`samples_prepare.bat`와 `samples_build.bat`에서 Windows, 7인치 HMI, 10.1인치 HMI, 전체를 선택할 수 있습니다. 전체를 선택하면 Windows와 두 HMI 보드를 차례로 처리합니다. 대상 선택 후에는 다음에 바로 쓸 BAT 명령과 같은 작업을 하는 `tools/project.bat` 명령이 표시됩니다. 여러 대상을 선택한 경우 BAT를 한 번 실행하거나 표시된 프로젝트 명령을 위에서부터 실행하면 됩니다.

```powershell
.\samples_prepare.bat --host all
.\samples_build.bat --host hmi --board jc1060p470c
.\samples_build.bat --host all
```

BAT와 VS Code는 같은 환경과 `.pio/build/hmi/<환경 이름>/firmware.bin`을 사용합니다.

| 보드 | PlatformIO 환경 |
| --- | --- |
| 7인치 JC1060P470C | `hmi-jc1060p470c-sample-suite` |
| 10.1인치 JC8012P4A1 V3 | `hmi-jc8012p4a1-sample-suite` |

Windows에서 Git이 PATH에 없으면 배치가 프로젝트 로컬 MinGit을 준비합니다. 설치 중 `WindowsLongPathError`가 발생하면 그 PowerShell 세션에서 짧은 PlatformIO 캐시 경로를 지정하고 다시 빌드합니다.

```powershell
$env:PLATFORMIO_CACHE_DIR = 'C:/p4-pio-cache'
.\samples_build.bat --host hmi --board jc8012p4a1
```

### VS Code PlatformIO에서 업로드

앱은 프로필로, 업로드 대상은 **보드 ID가 포함된 PlatformIO 환경**으로 고릅니다.

1. 새 체크아웃에서는 저장소 루트에서 `.\samples_prepare.bat --host all`로 Windows와 두 HMI 환경을 준비하고 이 폴더를 VS Code로 엽니다. `profile.json`, `page_registry.json` 등 빌드 입력 선택이 바뀌면 BAT를 다시 실행합니다. 환경 목록 갱신이 필요하면 **Developer: Reload Window**를 실행합니다.
2. PlatformIO **Project Tasks**에서 위 표의 보드 환경 아래 **Build** 또는 **Upload**를 선택합니다. 하단 환경 선택기에서 같은 이름을 고르면 툴바의 **Upload** 화살표를 사용할 수 있습니다. [PlatformIO VS Code 가이드](https://docs.piolabs.com/guides/ide/vscode#platformio-toolbar)
3. 여러 장치가 연결된 PC에서는 `.pio/ports.ini`에 각 환경의 실제 COM 포트를 지정합니다. 아래 COM 번호는 예시입니다. 파일은 PC별 설정이며 Git에서 제외됩니다. 환경 이름은 펌웨어 대상을 고르고 `upload_port`는 전송 포트를 고릅니다. [PlatformIO 포트 설정](https://docs.piolabs.com/reference/platformio-ini/env/upload-port)

```ini
[env:hmi-jc1060p470c-sample-suite]
upload_port = COM16
monitor_port = COM16

[env:hmi-jc8012p4a1-sample-suite]
upload_port = COM13
monitor_port = COM13
```

### BAT로 실기기에서 실행

`samples_run_hmi.bat`를 더블클릭하고 `1`로 7인치, `2`로 10.1인치를 선택한 뒤 Enter를 누릅니다. 연결한 보드의 COM 포트를 입력하면 다음에 바로 실행할 수 있는 `samples_run_hmi.bat` 명령과 같은 동작을 하는 `tools/project.bat` 명령이 표시됩니다. 이어서 펌웨어를 빌드하고 선택한 보드에 기록해 실행합니다. 보드 메뉴에 `Q`를 입력하거나 COM 포트 입력란에서 빈 Enter를 누르면 종료합니다.

시리얼 모니터가 열려 있으면 먼저 닫습니다. 아래 COM 번호를 장치 관리자에서 확인한 실제 포트로 바꿔 실행하면 메뉴를 건너뜁니다. 배치는 필요한 소스를 빌드하고 선택한 포트로 펌웨어를 업로드합니다.

```powershell
.\samples_run_hmi.bat --board jc1060p470c --port COM16
.\samples_run_hmi.bat --board jc8012p4a1 --port COM13
```

7인치는 장치 관리자에서 HMI의 USB CDC COM 포트를 확인합니다. 업로드 후 115200 모니터에서 `[hmi] sample-suite starting (JC1060P470C)`와 `[hmi] sample-suite ready`를 확인하고 1024×600 터치, SD 공유와 반환, 카메라, 오디오, 절전 복귀를 검사합니다. [두 실기기 인수 항목](_plan/2026-12/20261215_003_Jc1060p470cSampleSuiteIntegration.md#2-두-실기기-인수)

아래 절차는 10.1인치 V3를 기준으로 합니다.

장치 관리자에서 P4의 CH340 시리얼 COM 포트를 확인합니다. 현재 펌웨어는 ROM 로그에 `esp32p4-eco7`이 표시되는 JC8012P4A1 V3 보드용입니다. PlatformIO의 `esp32-p4_r3` 보드 설정이 생산 칩용 부트로더와 SDK를 선택하며, 앱은 V3 패널 초기화 설정을 사용합니다.

1. 업로드 후 CH340 포트의 시리얼 모니터를 115200으로 열고 필요하면 RESET을 누릅니다. `sample-suite starting (ESP32-P4 rev3)`, `JD9365 ready`, `GSL3680 ready`, `sample-suite ready`를 확인합니다.
2. 1280×800 가로 Dashboard에서 `Basic`을 엽니다. `Tap` 세 번에 `Count: 3`이 되는지 확인합니다.
3. 버튼 밖을 눌렀을 때는 카운터가 유지되는지 확인합니다.
4. Dashboard로 돌아가 `UI Basics`를 엽니다. 누름·길게 누름, 목록 스크롤, 토스트, 대화상자 취소·확인을 확인합니다.
5. Dashboard에서 `Text Input`을 열고 이름·메모·값을 한글과 영문으로 입력합니다. 입력 위치를 터치해 커서를 옮기고 글자 삭제, 입력 내용 수정, 검토와 확인을 검사합니다. Windows에서는 PC 키보드와 IME로도 입력할 수 있습니다.
6. Dashboard에서 `Basic`을 다시 열고 카운터가 0부터 시작하는지 확인합니다. 전원을 다시 켜면 Dashboard가 먼저 표시됩니다.
7. `Display & Audio`에서 밝기·음량 변경, 스피커 미리 듣기와 재부팅 후 설정 복원을 확인합니다. [화면과 음량 검증 항목](_plan/2026-12/20261209_002_DisplayAudioPort.md)
8. **SD 저장소**에서 카드 용량과 읽기·쓰기 검사를 확인합니다. 카드가 감지되지 않으면 삽입 상태를 확인하고, 마운트 실패가 표시되면 카드의 파일 시스템을 확인합니다. PC에서 SD를 사용하려면 고속 Type-C **USB P4**에 데이터 케이블을 연결하고 **PC에 SD 공유**를 누릅니다. 5초 안에 PC의 저장장치 요청이 없으면 포트와 케이블을 확인하라는 메시지가 표시됩니다. 케이블을 다시 연결하면 공유 상태가 자동으로 갱신됩니다. Windows에서 드라이브를 안전하게 꺼낸 뒤 **HMI로 SD 반환**을 누르면 HMI에서 카드를 다시 확인할 수 있습니다. 업로드와 시리얼 로그는 CH340이 연결된 **USB UART0 P4**를 사용합니다. [SD 저장소와 USB MSC 검증 항목](_plan/2026-12/20261209_004_SdStoragePort.md)

### 인터페이스 정보와 홈 화면 스크롤

Dashboard에서 **인터페이스 정보**를 열면 선택한 보드의 USB 포트, microSD, Wi-Fi, 확장 커넥터 등의 연결 위치와 용도를 확인할 수 있습니다. 목록에서 항목을 누르면 상세가 열립니다.

V3 일반 펌웨어는 홈 화면의 카드 배치와 스타일을 유지합니다. 마지막 화면 제출 이후 세로 이동이 1~48px이고 함께 갱신할 다른 영역이 없으면, 이전 픽셀을 재사용하고 새로 드러난 부분과 스크롤바 주변을 다시 그립니다. 이동량이 더 크거나 목록 내용이 바뀌면 기존 갱신 경로를 사용하므로 빠르게 길게 밀 때 지연이 느껴질 수 있습니다.

위의 일반 업로드 명령으로 적용됩니다. V3에서 일반 펌웨어를 올린 뒤 홈 화면을 확인했습니다. 업로드 후에는 짧은 위아래 방향 전환, 손을 뗀 뒤 잔상 여부, 카드 진입과 홈 복귀를 눈으로 확인하면 됩니다. [구현 및 실기기 검증 기록](_plan/2026-12/20261210_004_InterfacesInfoPort.md)

### 카메라와 사진

OV02C10이 장착된 V3에 일반 `sample-suite` 펌웨어를 적용한 뒤 Dashboard에서 **카메라와 사진**을 엽니다. 프레임이 들어오면 미리보기를 표시합니다. FAT 형식의 SD 카드가 있으면 **촬영**으로 JPEG를 저장하고, 오른쪽 목록에서 사진을 열거나 삭제할 수 있습니다. 저장 위치는 SD 카드의 `hmi/sample-suite/camera-gallery/`입니다.

카드를 교체한 뒤 **사진 새로고침**을 누릅니다. Windows에서 사진을 확인하려면 Dashboard로 돌아가 **SD 저장소 → PC에 SD 공유**를 선택합니다. PC에서 안전하게 꺼낸 뒤 **HMI로 SD 반환**을 눌러야 HMI에서 다시 파일을 사용할 수 있습니다. [카메라 실기기 인수 항목](_plan/2026-12/20261211_002_CameraGalleryPort.md#c5--v3-실기기-인수)

### 절전

Dashboard에서 **절전**을 엽니다. 기본 설정은 입력이 없으면 60초 뒤 감광하고 180초 뒤 화면을 끕니다. **지금 화면 끄기**로 바로 시험할 수 있습니다. 첫 터치로 화면을 깨운 뒤 다음 터치로 조작합니다.

화면이 꺼질 때 Wi-Fi 정지와 MCU 절전은 각각 설정에서 켤 수 있습니다. 실기기에서는 감광·깨우기부터 확인한 뒤 Wi-Fi 복귀와 MCU 절전을 검증합니다. [V3 실기기 인수 절차](_plan/2026-12/20261211_001_PowerSavingPort.md#p4--v3-실기기-인수)

### 공통 문구와 글꼴

Windows와 HMI는 같은 한·영 카탈로그와 내장 글꼴을 사용합니다. 한글 완성형과 기본 영문·숫자·기호 입력에 필요한 글꼴을 펌웨어에 포함합니다. 기본 빌드는 저장소에 포함된 생성물을 사용합니다.

문구나 글꼴 범위를 바꾼 경우 Node.js와 npm이 설치된 환경에서 `.\samples_generate_fonts.bat` 또는 `.\tools\project.bat samples fonts`를 실행합니다. 두 명령은 프로젝트의 Python 가상 환경을 사용해 카탈로그, 고정 글꼴, 사용자 글꼴을 다시 생성합니다. 생성 결과만 검증하려면 어느 명령에든 `--check`를 추가합니다. [글꼴 도구](tools/assets/typography/README.md) · [원본 글꼴과 라이선스](tools/assets/typography/source/pyeojin-gothic/README.md)

### 화면 스타일

상단바의 `테마 · 라이트` 또는 `Theme · Light`에서 테마를 열고 라이트나 다크를 선택합니다. 다크 모드는 중립 회색 표면을 사용합니다. 페이지를 이동해도 선택한 모드를 유지하며, 다음 부팅은 라이트로 시작합니다.

버튼·카드·대화상자는 공통 테마 프리셋에서 색상과 형태를 받습니다. Dashboard는 기능 데모와 장치 설정을 두 열로 배치합니다. 10.1인치에서는 13개 항목을 한 화면에서 볼 수 있고, 7인치에서는 두 열을 함께 세로로 스크롤합니다. [공통 UI 사용법](modules/ui/README.md)

자동 UI 테스트를 실제 Windows 창에서 보려면 Windows 빌드 후 PowerShell에서 다음과 같이 실행합니다. 테스트는 SDL 입력을 사용하며 기본 상호작용 시나리오는 두 해상도를 차례로 엽니다.

```powershell
$env:HMI_TEST_VISIBLE = '1'
.\tools\project.bat check --host windows --profile sample-suite
Remove-Item Env:HMI_TEST_VISIBLE
```

## 프로젝트 구조

[GO](apps/go/page_registry.json)와 [샘플](samples/suite/page_registry.json)은 각 앱의 `page_registry.json`에 화면을 등록합니다. `modules/`는 공통 기능을, [프로필 레지스트리](profiles/registry.json)는 기본 프로필과 앱 목록을, `hosts/`가 앱과 실행 환경의 조립을 담당합니다. Windows SDL 처리는 `platform/windows/`에 있습니다. 실기기 드라이버와 LVGL 포트는 `boards/jc1060p470c/`와 `boards/jc8012p4a1/`의 공개 `Board` 뒤에서 관리합니다. [10.1인치 드라이버 출처](boards/jc8012p4a1/internal/vendor/README.md)

### 공통 포트의 동작 기준

앱은 호스트가 전달한 포트로 요청하고 상태와 완료를 확인합니다. 보드 ID는 화면 크기나 장치 안내 데이터를 선택할 때 사용합니다.

| 포트 | 앱에서 지킬 동작 기준 |
| --- | --- |
| [오디오](include/hmi/audio/clip_playback_port.hpp) | 재생 중에 일시정지하고, 일시정지 상태에서 재개합니다. 잘못된 PCM과 음량 0인 재생 요청은 기존 상태를 유지한 채 거절됩니다. PCM 원본은 재생 종료 또는 정지 성공까지 유지합니다. |
| [SD·USB](modules/storage/include/hmi/storage/storage_access_port.hpp) | 작업이 진행 중이면 새 저장소 요청은 거절됩니다. HMI가 확인한 카드만 PC에 공유할 수 있고, PC 소유 중에는 HMI 파일 접근이 차단됩니다. 반환 후 재마운트에 실패하면 카드를 다시 확인할 수 있습니다. |
| [카메라·갤러리](modules/camera/include/hmi/camera/camera_gallery_ports.hpp) | 0이 아닌 토큰으로 한 작업씩 요청합니다. 완료를 수거하거나 작업을 취소하면 다음 요청을 보낼 수 있습니다. 카메라를 정지하거나 다른 사진을 열기 전에 호출자가 가진 프레임을 반환합니다. |

Windows 회귀 테스트와 두 보드의 빌드 결과, 실기기 확인 순서는 [공통 포트 검증 기록](_plan/2026-12/20261215_005_SharedPortContracts.md)에 정리했습니다.
