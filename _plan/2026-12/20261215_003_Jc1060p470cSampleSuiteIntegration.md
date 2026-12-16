# JC1060P470C 7인치 실기기용 sample-suite 통합

10.1인치 저장소의 `sample-suite`를 7인치 JC1060P470C에서도 빌드한다. 기존 7인치 Board와 검증된 장치 동작을 이식 기준으로 삼고 두 보드에 한 앱·페이지 레지스트리를 사용한다. 보드 등록, 호스트 연결, VS Code 환경과 두 펌웨어 빌드는 **한 구현 작업**으로 진행한다. [통합 로드맵의 P2](20261215_002_DualBoardBuild.md#p2-7인치-board-패키지와-공통-샘플-조립)를 이 계획에서 구체화한다.

## 범위와 기준

- 대상은 [현재 `sample-suite`의 12개 페이지](../../samples/suite/page_registry.json)와 그 서비스다. 두 보드가 지원하는 공통 기능은 기존 7인치 동작을 기준으로 대조한다. 7인치 원본의 `mqtt-data`, `polylink`, `polylink2`는 기존 페이지 이식 로드맵에서 추적하며, `main`은 실기기 인수 후 기존 통합 로드맵에서 진행한다. [페이지 이식 로드맵](20261208_002_SampleSuitePortRoadmap.md)
- 형제 프로젝트 `esp32-p4-hmi-board-main`의 `boards/jc1060p470c/`, `platform/hmi/`, `hosts/hmi/main.cpp`, `platformio.ini`를 대조한다. 실제 앱 시작 순서, 드라이버의 의존 파일, USB·SD·카메라의 수명 계약부터 확인한다. 재사용 파일과 불가피한 수정은 구현 결과에 기록한다.
- 7인치 기존 설정은 1024×600, `esp32-p4-evboard`, `ARDUINO_USB_CDC_ON_BOOT=1`이다. 10.1인치 기존 설정은 1280×800, `esp32-p4_r3`, `ARDUINO_USB_CDC_ON_BOOT=0`이다. 양쪽은 현재 고정된 Arduino/PlatformIO/LVGL 버전을 공유한다. 보드 구분은 [PlatformIO 설정](../../platformio.ini)과 프로필에서 확인한다.

## 1. 보드 통합, VS Code 환경, 두 펌웨어 빌드

**상태** `complete`

**의존성** 통합 로드맵 P1 완료.

### 구현 순서

1. **검증된 7인치 구동 코드를 가져온다.** `boards/jc1060p470c/`의 LCD, 터치, LVGL 포트, 백라이트와 부팅 순서를 유지하고 공통 샘플에서 사용하는 오디오, SD/USB MSC, 카메라, 절전까지 연결한다. 기존 드라이버 소스의 설정, 출처와 공개 계약을 함께 옮긴다. 7인치 USB 자산 갱신 경로는 `Board`의 기존 초기화 및 빌드 의존성을 확인하고, 현재 프로필의 자산 선언으로 사용 여부를 결정한다. 기존 7인치 프로젝트는 비교 기준으로 사용한다.
2. **보드별 서비스를 기존 앱 계약에 연결한다.** [HMI 호스트](../../hosts/hmi/main.cpp)는 생성된 보드 대상에 맞는 조립 코드와 하나의 `SelectedProfileApp`을 시작하고, [앱 계약](../../profiles/runtime/app_contract.hpp)의 서비스 포트에 연결한다. `platform/hmi/`의 기존 10.1인치 어댑터 경로를 유지하고, 7인치 공개 API와 달라지는 부분에만 7인치 어댑터를 추가한다. 공통 의미가 검증된 초기화·실행 루프나 ESP-Hosted 처리만 재사용한다. 빌드별로 하나의 Board와 한 세트의 어댑터가 링크된다.
3. **`sample-suite`에 두 보드를 등록한다.** `samples/suite/profile.json`의 HMI 선언을 `boards` 목록과 `default_board`로 확장하고 현재 기본값 `jc8012p4a1`을 사용한다. 기존 단일 `board` 선언을 읽는 경로는 계속 처리한다. `tools/project.py`와 `tools/hmi_project/{manifest,commands,generate}.py`에서 보드 해석을 한 곳으로 모아 `prepare`, `build`, `upload`가 동일한 대상을 선택하게 한다. 등록되지 않은 조합은 PlatformIO를 호출하기 전에 오류로 처리한다.
4. **생성 입력과 결과물을 분리한다.** HMI 생성 경로는 `.generated/hmi/<board-id>/<profile-id>/`, Windows는 기존 `.generated/windows/<profile-id>/`를 사용한다. HMI 대상의 메타데이터와 입력 해시에는 보드 ID를 포함한다. `platformio.ini`의 include glob을 새 HMI 경로에 맞춰 이전 단일 보드 생성물이 중복 환경으로 로드될 가능성을 없앤다. `check --scope isolation`은 두 HMI 대상과 Windows를 보고하고 각 HMI 대상에 상대 보드 소스나 어댑터가 들어가면 실패한다.
5. **IDE와 BAT가 같은 대상을 보게 한다.** `platformio.ini`에 `[board_jc1060p470c]`를 추가하고 생성된 `hmi-jc1060p470c-sample-suite`와 기존 `hmi-jc8012p4a1-sample-suite`를 함께 표시한다. 두 환경을 준비하는 공용 `samples_prepare_vscode.bat`를 추가하고 기존 `jc8012p4a1_prepare_vscode.bat`는 10.1인치 진입점으로 유지한다. 기존 10.1인치 빌드·업로드 BAT에 대응하는 7인치 `jc1060p470c_build_hmi.bat`와 `jc1060p470c_upload_hmi.bat COMx`를 추가한다. `.pio/ports.ini`에 환경별 `upload_port`와 `monitor_port`를 설정하는 방법과 두 보드의 펌웨어 경로를 README에 적는다.

### 구현에서 대조할 보드 계약

| 영역 | 조립 결정과 확인 항목 |
| --- | --- |
| LCD·터치·절전 | 두 Board의 기존 `begin()`·`tick()`과 LVGL 펌프, 회전·좌표 정규화, 절전 복귀를 각각 유지한다. 현재 10.1인치 스크롤 최적화와 진단 훅의 적용 대상도 확인한다. |
| 오디오 | 7인치 `Board::audio()`의 기존 재생 경로를 공통 `ClipPlaybackPort`에 연결한다. 10.1인치의 Board 재생 메서드와 같은 시작·일시정지·재개·정지 상태를 전달한다. SD 스트림 반납과 재생 중 잠자기 조건을 대조한다. |
| SD·USB MSC | 7인치 기존 `enter_usb_msc()`·`exit_usb_msc()`와 재마운트 경로를 재사용한다. PC에 카드가 넘어가는 동안 사진·WAV 등의 파일 작업이 카드에 접근할 수 없게 하고 반환 성공 후 다시 연다. 10.1인치의 별도 USB 상태·SD 소유권 전환을 보존한다. |
| 카메라 | 7인치 `camera()` 참조와 기존 작업자 계약을 대조하고 공통 갤러리 포트로 연결한다. 프레임을 빌린 뒤 반납하는 시점, SD 저장과 카메라 정지의 순서, 카메라가 없는 실기기의 오류 경로를 확인한다. |
| 시간·Wi-Fi | 7인치의 네트워크 시각과 RTC 미사용 경로를 유지하고 10.1인치 RX8025T 경로를 그대로 연결한다. ESP-Hosted 핀 상수는 두 소스에서 일치함을 확인했다. 10.1인치 SDMMC·Hosted 링크 래퍼는 기존 적용 범위인 10.1인치에서만 사용한다. 같은 Wi-Fi 등록·AP 상태 정책을 두 보드에서 재사용한다. |
| 인터페이스 안내·저장 데이터 | 7인치/10.1인치의 USB 위치·용도와 장치별 기능을 `interfaces-info`의 보드별 데이터로 제공한다. 페이지는 공통 화면 코드를 사용한다. 기존 NVS namespace와 SD 경로를 대조해 설정과 사용자 파일을 유지하고, 변경이 필요한 키나 파일 형식은 호환 처리를 검증한다. Windows 두 크기의 기존 화면 시나리오를 유지한다. |

### 산출물과 자동 검증

| 보드 | VS Code PlatformIO 환경 | 펌웨어 경로 |
| --- | --- | --- |
| 7인치 | `hmi-jc1060p470c-sample-suite` | `.pio/build/hmi/hmi-jc1060p470c-sample-suite/firmware.bin` |
| 10.1인치 | `hmi-jc8012p4a1-sample-suite` | `.pio/build/hmi/hmi-jc8012p4a1-sample-suite/firmware.bin` |

```powershell
.\samples_prepare.bat --host all
pio project config
.\tools\project.bat build --host hmi --profile sample-suite --board jc1060p470c
.\tools\project.bat build --host hmi --profile sample-suite --board jc8012p4a1
.\tools\project.bat build --host windows --profile sample-suite
.\tools\project.bat check --host windows --profile sample-suite
.\tools\project.bat check --scope isolation
.\.venv\Scripts\python.exe -m unittest discover -s tools/tests -v
```

빌드 구성이 바뀐 한 가지 회귀를 집중 검사한다. 빈 생성 경로에서 두 환경을 함께 준비하고 7인치 → 10.1인치 순으로 생성한 뒤 7인치 입력을 다시 비교한다. 두 환경 이름, 플랫폼 보드 값, USB CDC 플래그, 보드 전용 소스, 공통 페이지 목록을 비교하고 10.1인치 기본값이 유지되는지 확인한다. 각 빌드의 RAM·플래시 사용량과 생성된 바이너리 위치를 기록한다. 실행 중인 IDE 빌드와 같은 환경에 대한 BAT 빌드가 겹치면 해당 환경의 빌드를 순서대로 실행한다.

**수동 검증** VS Code의 같은 프로젝트 창에서 환경 선택기를 열어 두 환경 이름을 확인하고 한번씩 선택한다. Project Tasks에서 각 환경의 Build·Upload 항목과 실제 포트의 대응 방법을 확인한다. 실기기 쓰기는 아래 인수 단계에서 사용자가 수행한다.

- [x] 7인치의 기존 LCD·터치·LVGL·SD/USB·카메라·절전 구동을 가져왔다. 실제 변경은 공통 파일 경로 처리, 스트림 lease, 카메라 활성 상태, 기존 ES8311 작업자에 PCM 입력을 연결하는 부분이다. 공통 페이지 목록과 보드 소스 격리를 검사했다.
- [x] 명시적 보드 지정으로 두 펌웨어가 빌드됐다. 7인치는 RAM 82,692 B와 프로그램 플래시 3,113,092 B, 10.1인치는 RAM 117,312 B와 프로그램 플래시 3,186,412 B를 사용했다. 10.1인치 기본값과 기존 BAT 진입점도 확인했다.
- [x] Windows CTest 35개, 기존 7인치 Board 단위 테스트 6개, 도구 테스트 5개, 폰트·카탈로그 검사, 세 대상의 생성 입력 격리, 미등록 보드 거부가 통과했다. 1024×600과 1280×800에서 보드별 인터페이스 안내와 한·영 전환, 목록 복귀를 확인했다.
- [x] 같은 VS Code 창에서 두 보드 이름을 선택했고 프로젝트 갱신을 확인했다. 10.1인치 환경으로 돌려두었다. 격리된 PlatformIO 설정에서 두 환경에 서로 다른 포트 값을 적용했다.

## 2. 두 실기기 인수

**상태** `blocked`

**의존성** 1단계 완료와 각 실기기 사용 가능.

**목표와 산출물** 7인치의 기존 동작과 10.1인치 빌드의 회귀를 실기기에서 비교하고 그 결과를 이 문서에 기록한다. 펌웨어 컴파일과 VS Code 환경 검증을 마친 뒤 한 번에 인수한다.

**자동 검증** 1단계에서 검증한 바이너리와 선택한 환경의 경로가 일치하는지 확인한다. 코드 수정이 필요하면 영향받은 대상의 컴파일과 검사를 다시 실행한다.

**수동 검증** 한 번에 한 보드 또는 보드별로 고정한 COM 포트를 사용한다. 사용자가 PlatformIO Upload를 실행한 뒤 해당 보드의 부팅 로그와 아래 체크리스트를 확인한다. 비교 기록에는 모델명, 사용한 환경, 확인한 증상과 결과를 적는다.

이 실행에서 생성한 펌웨어의 장치 인수 결과는 아직 없다. [장치 작업 지침](../../.agents/skills/no-direct-upload/SKILL.md)에 따라 업로드와 실제 USB 전송은 사용자가 진행한다.

- [ ] 두 보드에서 공통 샘플이 시작되고 각 보드의 지원 기능이 기존 기준대로 동작한다.
- [ ] 남은 차이 또는 실패를 보드·환경별로 기록했고 필요한 수정과 재검증이 끝났다.

## 자동 검증 체크리스트

- [x] PlatformIO의 두 환경과 보드 설정, 기본 보드, 로컬 포트 설정 적용 범위를 확인했다.
- [x] 두 HMI 빌드가 성공했고 각 경로에 `firmware.bin`이 생성됐다.
- [x] Windows 빌드와 두 해상도 테스트, 생성 입력 격리, 도구 테스트가 통과했다.
- [x] 이전 단일 보드 생성물이 있는 실제 체크아웃과 새 생성 경로를 쓰는 분리된 설정에서 두 환경을 확인했다.

## 수동 검증 체크리스트

- [x] VS Code에서 `hmi-jc1060p470c-sample-suite`와 `hmi-jc8012p4a1-sample-suite`를 선택했다.
- [ ] 7인치 1024×600과 10.1인치 1280×800에서 부팅, LCD 방향, 터치 네 모서리, 샘플 진입·복귀를 확인한다.
- [ ] 두 실기기에서 밝기·음량, WAV 정지·재개, SD 공유·반환, Wi-Fi STA·AP, 화면 깨우기를 확인한다.
- [ ] 카메라 장착 기기에서 미리보기·촬영·SD 저장을 확인한다. 날짜·시간은 7인치 네트워크 동기화와 10.1인치 RTC 복원을 각각 확인한다.
