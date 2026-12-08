# ESP32-P4 10.1인치 HMI

JC8012P4A1 보드와 Windows 시뮬레이터에서 같은 LVGL 샘플을 실행합니다. `sample-suite`의 기본 화면은 가로 1280×800이며, `Tap` 버튼을 누를 때마다 카운터가 증가합니다.

[하드웨어 참고자료](_doc/README.md) · [첫 샘플 이식 계획](_plan/2026-12/20261208_001_Jc8012p4a1SampleBootstrap.md)

## Windows에서 실행

루트의 `samples_run_windows.bat`를 실행합니다. 첫 실행에서는 `uv`가 프로젝트의 `.local/python/`에 Python 3.12를 준비하고 `.venv/`를 만듭니다. 이후 Windows 실행과 HMI 빌드는 모두 `.venv/Scripts/python.exe`로 프로젝트 명령을 실행합니다. 가상환경 활성화는 배치 실행에 필요하지 않습니다.

새 PC에서는 `uv`를 먼저 설치합니다. 배치는 사용자 설치 경로인 `%USERPROFILE%\.local\bin`과 PATH에서 `uv.exe`를 찾습니다. Windows 첫 빌드에서는 CMake, Ninja, 컴파일러와 Git 중 필요한 도구를 프로젝트 로컬 캐시에 준비하고 LVGL과 SDL2를 가져옵니다. 창 닫기 또는 Esc로 종료합니다.

```powershell
.\tools\project.bat build --host windows --profile sample-suite
.\tools\project.bat check --host windows --profile sample-suite
```

Windows 실행 파일에 `--screenshot <경로.bmp>`를 전달하면 1280×800 시작 화면을 저장할 수 있습니다.

## 10.1인치 보드용 펌웨어 빌드

PlatformIO Core를 준비하고 `samples_build_hmi.bat`를 실행합니다. Windows에서 Git이 PATH에 없으면 배치가 프로젝트 로컬 MinGit을 사용하고, 캐시가 비어 있으면 첫 빌드 때 준비합니다. 생성되는 펌웨어는 `.pio/build/hmi/sample-suite/hmi-sample-suite/firmware.bin`입니다. 설치 중 `WindowsLongPathError`가 발생하면 그 PowerShell 세션에서 짧은 PlatformIO 캐시 경로를 지정하고 다시 빌드합니다.

```powershell
$env:PLATFORMIO_CACHE_DIR = 'C:/p4-pio-cache'
.\samples_build_hmi.bat
```

### 실기기에서 실행

장치 관리자에서 P4의 CH340 시리얼 COM 포트를 확인합니다. 현재 펌웨어는 ROM 로그에 `esp32p4-eco7`이 표시되는 JC8012P4A1 V3 보드용입니다. PlatformIO의 `esp32-p4_r3` 환경이 생산 칩용 부트로더와 SDK를 선택하며, 앱은 V3 패널 초기화 설정을 사용합니다.

시리얼 모니터가 열려 있으면 먼저 닫습니다. 아래 예시의 `COM13`에 보드가 연결되어 있으면 그대로 실행합니다. 배치는 필요한 소스를 빌드하고 선택한 포트로 펌웨어를 업로드합니다. 업로드가 성공하면 보드가 재시작해 샘플 화면을 엽니다.

```powershell
.\samples_upload_hmi.bat COM13
```

1. 업로드 후 CH340 포트의 시리얼 모니터를 115200으로 열고 필요하면 RESET을 누릅니다. `sample-suite starting (ESP32-P4 rev3)`, `JD9365 ready`, `GSL3680 ready`, `sample-suite ready`를 확인합니다.
2. 가로 화면에 `HMI Sample`, `Count: 0`, `Tap`이 표시되는지 확인합니다. 버튼 세 번에 `Count: 3`이 되어야 합니다.
3. 화면 네 모서리와 중앙을 눌러 로그의 `[touch] x=… y=…`가 누른 위치와 일치하는지 확인합니다. 버튼 밖에서는 카운터가 유지되어야 합니다.
4. 전원을 다시 켠 뒤 화면이 열리고 카운터가 0부터 시작하는지 확인합니다.

## 프로젝트 구조

`samples/suite/`가 샘플과 화면 상태를, `profiles/`가 프로필 선택을, `hosts/`가 앱과 실행 환경의 조립을 담당합니다. Windows SDL 처리는 `platform/windows/`에 있습니다. JD9365, GSL3680 및 실기기 LVGL 포트는 `boards/jc8012p4a1/`의 공개 `Board` 뒤에서 관리합니다. [보드 드라이버 출처](boards/jc8012p4a1/internal/vendor/README.md)
