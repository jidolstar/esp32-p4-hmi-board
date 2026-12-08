# 10.1인치 HMI 프로젝트 기반과 첫 샘플 이식 계획

작성일 2026-12-08 · 구현·빌드 검증 완료 · 실기기 인수 `blocked`

## 1. 목적과 결정 요약

`sample-suite`에 화면 하나를 만들어 Windows 시뮬레이터에서 실행하고, 같은 화면 코드가 JC8012P4A1 10.1인치 보드에서 부팅되어 터치에 응답하도록 한다. 루트의 `samples_run_windows.bat`와 `samples_build_hmi.bat`를 각각 Windows 실행과 펌웨어 빌드의 진입점으로 제공한다.

첫 화면은 제목 `HMI Sample`, 버튼 `Tap`, 상태 `Count: 0`으로 시작한다. 클릭 또는 터치가 끝날 때마다 카운터가 한 번 증가한다. 재실행하면 0에서 시작한다. 기본 LVGL 글꼴을 사용하므로 외부 글꼴, 이미지, SD 카드, 네트워크가 필요 없다. 첫 목표는 가로 1280×800의 화면 출력과 터치 정합이다.

`main`과 추가 샘플을 같은 호스트·프로필 구조에 연결할 수 있게 한다. 첫 범위의 활성 프로필은 `sample-suite` 하나다. 기존 `main` 제품 앱, 기존 샘플 페이지, 오디오·Wi-Fi·카메라·SD·RTC 등은 첫 샘플 인수 뒤 각각 이식한다.

## 2. 현재 상태와 확인 근거

- 10인치 프로젝트에는 AI 지침, 계획 폴더, [하드웨어 참고자료](../../_doc/README.md)가 있다. 루트 CMake/PlatformIO 진입점과 앱 소스는 도입 전이다.
- 형제 폴더 `../esp32-p4-hmi-board-main/`의 `tools/project.py`, `tools/hmi_project/`, `cmake/`, `profiles/`는 프로필별 대상 생성과 빌드 흐름을 제공한다. Windows는 CMake/Ninja/SDL2, HMI는 PlatformIO/Arduino를 사용하고 양쪽은 LVGL 8.4.0으로 맞춰져 있다. `windows_tools.py`의 도구 캐시·검증 흐름도 재사용 후보로 삼는다.
- 7인치 SDK에서 가져올 수 있는 것은 호스트 조립, 배치 실행, 프로필 선택 방식이다. 원본 `sdl_lvgl_port.hpp`와 보드 설정은 1024×600을 사용하고, 보드 드라이버는 JD9165·GT911용이다.
- [10인치 제조사 Arduino LVGL 8 예제](../../_doc/JC8012P4A1_BSP_ESP32P4/Demos_and_Docs/1-Demo/arduino-examples/esp32p4_lvgl_v8)는 네이티브 800×1280 JD9365 MIPI-DSI 패널과 GSL3680 터치를 사용한다. 예제의 LCD reset/백라이트는 GPIO 27/23, 터치 reset/interrupt는 GPIO 22/21, I²C SDA/SCL은 GPIO 7/8이다. 구현 전에 예제와 회로도를 대조하고 보드 리비전의 차이가 확인되면 그 근거를 기록한다.

## 3. 목표 구조와 배치 파일

유지보수 기준은 변경 이유에 맞춰 책임을 배치하는 것이다. 화면과 상태 변경은 페이지에, 프로필 선택과 실행 흐름은 호스트에, 출력과 입력 장치 변경은 플랫폼·보드 구현에 둔다. 새 샘플은 페이지와 레지스트리를 추가해 연결한다. 같은 의미의 동작을 여러 호출자가 사용하게 될 때 기존 계약을 먼저 재사용한다.

| 경로 | 책임 |
| --- | --- |
| `profiles/registry.json`, `profiles/schema/`, `profiles/runtime/` | 기본 프로필 `sample-suite`, 프로필 선언 및 공통 앱 계약 |
| `samples/suite/profile.json`, `samples/suite/page_registry.json`, `samples/suite/app.*`, `samples/suite/pages/basic/` | 공통 앱 및 기본 페이지 한 개. 화면, 카운터와 입력 동작은 이곳에서 관리 |
| `hosts/windows/`, `hosts/hmi/` | 선택된 앱 생성·시작과 이벤트 루프. 프로필 ID에 따른 앱별 분기는 두지 않음 |
| `platform/windows/`, `platform/hmi/` | SDL 표시·마우스 처리와 필요한 ESP 플랫폼 연결. 첫 화면에 필요한 구현부터 도입 |
| `boards/jc8012p4a1/board.*`, `boards/jc8012p4a1/internal/` | `Board` 공개 초기화·구동 경계, JD9365/GSL3680, 백라이트, LVGL 포트 및 좌표 변환 |
| `include/`, `cmake/`, `tools/`, `CMakeLists.txt`, `platformio.ini` | 공통 화면 규격과 LVGL 설정, 프로필 생성, 빌드 및 검사 |
| `apps/main/`, `modules/` | 후속 제품 앱과 실제 재사용 계약이 들어갈 위치. 첫 샘플의 런타임 의존성은 필요 파일만 이관 |

- `samples_run_windows.bat`는 자체 위치를 작업 폴더로 삼아 `python tools/project.py run --host windows --profile sample-suite`를 호출한다. 7인치판처럼 설치된 도구 또는 프로젝트 로컬 도구 캐시를 사용하고, 빌드 실패 시 종료 코드를 반환한다.
- `samples_build_hmi.bat`는 같은 방식으로 `python tools/project.py build --host hmi --profile sample-suite`를 호출하고 펌웨어 산출 위치를 안내한다. 명령줄 검증 경로는 같은 Python 진입점을 사용한다.
- `main_run_windows.bat`와 `main_build_hmi.bat`는 `main` 등록 시 추가한다. `*_update_hmi_assets.bat`는 전송할 외부 자산이 도입되는 프로필에 맞춰 추가한다.

## 4. 구현 단계

### 1단계 — 프로필과 두 호스트의 빌드 진입점

- 상태 `complete` · 의존성 없음.
- 목표는 한 프로필에서 Windows와 HMI용 빌드 입력을 생성하는 것이다. 기존 manifest/schema와 도구의 `list`, `doctor`, `prepare`, `build`, `check`, `run` 계약을 유지하는 데 필요한 부분을 이관한다. 루트 CMake/PlatformIO, 공통 LVGL 8.4.0 설정, 샘플 프로필·페이지 목록과 최소 앱 진입점을 제공한다. 7인치 환경의 pioarduino 55.03.39와 `esp32-p4-evboard`를 초기 컴파일 기준으로 두고, 실제 보드의 플래시·파티션, PSRAM 및 칩 리비전 요구는 BSP와 대조한다. 물리 장치 초기화는 2단계 범위다.
- 자동 검증은 `python tools/project.py list`에서 기본 프로필이 `sample-suite`인지 확인하고, 양쪽 `doctor`와 `prepare`를 실행한다. 양쪽 생성 입력에서 공통 샘플 진입점과 각 호스트 소스가 정확히 선택되는지 검사한다. 수동 실기기 확인은 이 단계에 없다.
- [x] `list`, 양쪽 `doctor`와 `prepare`, `check --scope isolation` 통과. CMake·Ninja·GCC는 형제 프로젝트에 캐시된 실행 파일을 사용했다. PlatformIO Core를 확인했으며 ESP32 SDK 설치와 컴파일은 2단계에 포함한다.

### 2단계 — 공통 샘플과 10인치 펌웨어

- 상태 `complete` · 1단계 완료. SDK 압축 해제 경로 제약은 세션의 짧은 PlatformIO 캐시로 해결했다.
- 공통 LVGL 페이지의 제목·버튼·카운터를 구현한다. HMI 호스트는 공개 `Board`를 시작하고 앱을 조립한다. 보드 내부에는 제조사 예제의 JD9365 초기화·MIPI-DSI 타이밍·백라이트와 GSL3680 초기화에 필요한 코드만 이식한다. LVGL 포트가 tick/flush와 입력 등록을 맡는다.
- 패널 네이티브 800×1280과 앱의 가로 1280×800을 구분한다. 회전은 LVGL 또는 보드 포트 한 곳에서 담당하고, 터치에도 같은 방향을 적용한다. 보드 내부의 순수 좌표 변환에는 네 모서리와 중앙이 예상 논리 좌표에 매핑되는지 확인하는 컴파일 타임 검사를 둔다.
- RGB565 전체 프레임은 2,048,000바이트다. DPI 프레임버퍼, LVGL draw buffer, 회전에 필요한 메모리를 합산하고, 드라이버의 DMA 메모리 요구와 전송 완료 시점에 맞춰 소유권을 정한다. 할당 실패와 초기화 단계별 오류는 시리얼에 남긴다.
- 자동 검증은 `python tools/project.py build --host hmi --profile sample-suite`와 HMI 빌드 배치의 정상 종료, 펌웨어 산출물과 RAM/flash 출력 확인이다. 생성된 소스 목록에 10인치 드라이버가 포함되고, 공통 페이지에 Arduino·ESP-IDF·SDL·보드 내부 헤더가 없는지 검사한다. 실기기 검증은 4단계의 별도 인수 작업이다.
- [x] `samples_build_hmi.bat` 종료 코드 0. `.pio/build/hmi/sample-suite/hmi-sample-suite/`에 `firmware.bin`과 `firmware.factory.bin` 생성. PlatformIO 기준 정적 RAM 34,900 B, 프로그램 플래시 703,046 B. 좌표의 모서리·중앙·경계 컴파일 검사 통과.

### 3단계 — Windows 실행과 화면 검증

- 상태 `complete` · 1단계와 공통 페이지 구현 완료. HMI SDK 설치 중 독립적인 Windows 포트를 구현했으며 양쪽 빌드가 통과했다.
- SDL/LVGL 포트를 이관해 공통 페이지를 가로 1280×800 논리 해상도로 실행한다. 화면에 맞게 창을 축소해야 하면 논리 해상도와 종횡비를 유지하고, 마우스 좌표도 같은 좌표계로 환산한다. `samples_run_windows.bat`를 연결하고 루트 README에 배치별 사용법, 필요 환경, 첫 실행 시 도구 준비 과정을 적는다.
- 자동 검증은 `python tools/project.py build --host windows --profile sample-suite` 후 `python tools/project.py check --host windows --profile sample-suite`다. CTest에서 시작 상태와 단일 입력당 카운터 증가를 확인한다. 두 대상의 생성 입력을 갱신한 뒤 `python tools/project.py check --scope isolation`을 실행하고 Windows와 HMI 양쪽이 검사됐는지 확인한다.
- Windows 배치가 샘플 프로세스를 실행하는 것을 확인했다. 데스크톱 캡처 도구가 창을 계속 대상으로 잡을 수 없어 SDL 캡처로 1280×800 화면의 제목·버튼·카운터가 잘리지 않는지 확인했다. 세 번 누른 뒤 3이 되는 동작과 재시작 초기값 0은 SDL 입력 및 페이지 재생성 테스트로 확인했다.
- [x] Windows 빌드 및 CTest 2개 통과. 배치 실행 확인, SDL 캡처 `build/windows-sample-suite/sample-screen.png` 검토, 양쪽 빌드 입력 격리 검사 통과.

### 4단계 — 10.1인치 보드 인수

- 상태 `blocked` · 2단계와 3단계 완료. 실제 보드에서 사용자 업로드와 화면·터치 확인이 필요하다.
- 최종 `samples_build_hmi.bat` 재빌드가 통과했다. `firmware.bin`과 `firmware.factory.bin`의 존재와 ESP32-P4 이미지 생성을 확인했다.
- 사용자는 생성된 펌웨어를 프로젝트 문서에 기록한 절차로 올린다. 전원 재인가 후 부팅 로그에서 LCD·터치 초기화를 확인하고, 가로 화면 방향, 표시 영역, 글자와 버튼, 버튼 세 번 입력 및 바깥쪽 터치 무반응을 확인한다. 화면 가장자리까지 좌표가 맞는지는 진단 로그로 네 모서리와 중앙을 확인한다.
- [ ] 종료 기준은 실기기에서 가로 화면과 터치가 모두 맞고, 재부팅 뒤 같은 동작을 다시 확인한 것이다.

## 자동 검증 체크리스트

- [x] `list`에 기본 프로필 `sample-suite`가 표시되고, `doctor`와 `prepare`가 Windows/HMI 모두에서 성공한다.
- [x] HMI 빌드가 성공했고 2단계에 펌웨어 산출 경로와 RAM/flash 사용량을 기록했다.
- [x] Windows 빌드 및 `check`에서 CTest 2개가 통과했다. `check --scope isolation`에서 Windows/HMI 생성 입력을 모두 검사했다.
- [x] 배치 두 개 모두 `sample-suite` CLI를 사용한다. Windows는 샘플 프로세스가 실행됐고 HMI 배치는 펌웨어를 생성하고 종료 코드 0을 반환했다.

## 수동 검증 체크리스트

- [x] Windows 배치 실행을 확인했다. 1280×800 SDL 캡처를 검토하고 입력 세 번에 0 → 3, 앱 재생성 시 0을 CTest로 확인했다.
- [ ] 실제 10.1인치 보드의 부팅 로그에서 LCD·터치 초기화 성공을 확인했다.
- [ ] 실기기의 가로 방향과 표시 영역, 네 모서리·중앙 터치 위치, 버튼 입력 횟수 및 버튼 바깥 터치 무반응을 확인했다.
- [ ] 전원을 껐다 켠 뒤 같은 화면이 표시되고, 카운터가 0부터 다시 동작한다.
