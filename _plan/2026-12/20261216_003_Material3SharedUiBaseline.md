# Material Design 3 전환 전 샘플 기준

2026-12-16 · 기준 커밋 `101f55bd`의 작업 트리. 실행 시점의 기존 10.1인치 보드·HMI 호스트 및 WAV 페이지 로컬 변경을 포함한다. [개발 계획](20261216_003_Material3SharedUi.md)

## 화면 코드와 동작

소스 범위는 `samples/suite/app.cpp`, `ui/theme_tokens.hpp`, `dashboard/dashboard_page.cpp`, `page_registry.json`의 각 `sources.common`이다. 주석·문자열을 제외하고 직접 LVGL 생성·스타일·배치 호출과 화면 표현 호출이 있는 줄을 각각 센다. 표현 줄은 LVGL 위젯 생성·설정·이벤트 등록과 공통 `apply_*`, 레이블·버튼·모달 생성, 다중 행 및 문구·폰트 바인딩 호출을 포함하는 기계 집계다. 한 줄의 여러 표현 호출은 한 줄로 세고 인자만 이어지는 줄은 제외한다. 페이지 측정 범위로 옮긴 반복 조립 헬퍼도 후속 집계에 포함한다. 기준 집계 스크립트와 출력은 `build/material3-baseline/count_ui.py`와 `source-counts.txt`에 있다.

| 범위 | 직접 호출 | 표현 호출 줄 | 현행 동작과 이전 대상 |
| --- | ---: | ---: | --- |
| 셸·테마 | 40 | 65 | 앱바·뒤로·현재 화면 제목·언어와 모드 전환. 기존 테마·폰트 수명 재사용 |
| Dashboard | 23 | 45 | 3열 카드·스크롤 위치 복귀·페이지 레지스트리 |
| `basic` | 21 | 34 | 탭 카운터·재진입 초기화 |
| `ui-basics` | 37 | 61 | 누름·길게 누름·목록 스크롤·토스트·확인/취소 |
| `text-input` | 70 | 136 | 가상 키보드·한글 조합·커서 변경·검토 후 확인 |
| `display-audio` | 48 | 80 | 밝기·음량 조정·미리 듣기 |
| `wifi` | 124 | 241 | 목록·상태 패널·보안 입력·직접 입력·실패와 재시도 |
| `wifi-ap-web` | 72 | 125 | 전환 컨트롤·상태·QR 표시 |
| `sd-storage` | 27 | 46 | SD 상태·파일 확인·USB 공유 및 반환 |
| `date-time` | 0 | 1 | 공통 `DateTimeView` 사용, RTC/NTP 편집 및 동기화 |
| `wav-sounds` | 37 | 64 | 음원 목록·재생/정지/진행 상태·SD 상태 |
| `camera-gallery` | 44 | 65 | 가상 카메라·촬영·썸네일·뷰어와 삭제 확인 |
| `interfaces-info` | 25 | 52 | 보드별 목록·상세·복귀 |
| `mqtt-data` | 81 | 178 | 브로커 설정 모달·메시지 목록·상세·테스트 발행 |
| `power-saving` | 47 | 84 | 절전 설정·화면 깨우기의 첫 입력 소비 |
| 합계 | 696 | 1,277 | 22개 파일 |

감축 비교 범위가 Dashboard와 13페이지로 한정되면 기준은 656회와 1,212줄이다. 셸과 테마도 위 표의 별도 행으로 계속 추적한다.

7인치 원본의 `samples/suite/app.cpp`와 `apps/main/app.cpp`는 공통 `UiTheme`, `request_theme_toggle`, `rebuild_for_theme_toggle`을 사용한다. 통합 저장소의 `SampleSuiteApp`은 스타일을 제자리에서 갱신하고 `SamplePage::theme_changed()`를 통해 직접 그리는 색만 갱신한다. 앞으로 테마 API를 확장할 때 기존 `ThemeMode` 초기화·전환 및 스타일 갱신 공개 계약을 유지한다. 페이지는 `PageContext`가 넘기는 언어와 포트를 사용하며 현재 화면이 살아 있는 동안 `set_locale()`로 문구를 갱신한다.

## 빌드와 동작 기준

| 대상 | 검증 결과 | 정적 RAM | Flash |
| --- | --- | ---: | ---: |
| Windows `sample-suite` | 빌드 성공, 기존 CTest 46/46 통과 | 해당 없음 | 해당 없음 |
| 7인치 `jc1060p470c` | 펌웨어 빌드 성공 | 81,556 B | 3,362,984 B |
| 10.1인치 `jc8012p4a1` | 펌웨어 빌드 성공 | 140,076 B | 3,434,568 B |

로그와 기준 펌웨어는 `build/material3-baseline/`에 보존했다. 펌웨어 파일 이름은 `<board>-firmware.bin`, `<board>-firmware.factory.bin`이다. Windows 실행에서 확인한 가상 화면과 양 보드 컴파일 기준으로 기록한다. 실기기 힙과 지연은 기준 펌웨어로 5단계에서 측정한다.

Windows 7인치 앱에서 Light 부팅, Dark 전환 후 한글 조합 보존, KO 전환 이후 동일 조합 유지, Wi-Fi 보호망 입력 모달을 확인했다. 화면이 감광된 상태에서 목록 버튼에 첫 클릭이 닿았을 때 모달은 열린 상태로 화면만 켜졌고, 두 번째 클릭으로 목록이 열렸다. 대시보드 카드 내부에서 빠른 드래그를 한 번 보냈을 때 WAV 화면이 함께 열렸다. 포인터 드래그와 원래 액션의 분리는 2단계에서 동일한 시작점과 별도 이동 이벤트로 재현한다. 10.1인치 앱에서 Light 부팅, 카메라 프리뷰, 가상 촬영과 썸네일·선택 액션을 확인했다.

## Windows 창을 띄우는 재현 방법

Windows 빌드 후 SDL 실행 환경에서 `SDL_VIDEODRIVER=windows`, `HMI_TEST_VISIBLE=1`을 지정한다. 테스트용 음원은 `SDL_AUDIODRIVER=dummy`로 실행했다.

- `build/windows-sample-suite/selected-profile-tests/hmi_sample_suite_basic_test.exe`를 실행하면 1280×800, 1024×600 순서로 실제 SDL 창을 열고 SDL 포인터·키 이벤트를 보낸다. `HMI_TEST_SCREENSHOT_PREFIX`를 지정하면 Dashboard, 입력, 모달, Wi-Fi 등의 화면을 BMP로 남긴다.
- 같은 디렉터리의 `hmi_camera_gallery_interaction.exe`를 `--screenshot build/material3-baseline/1280-camera`로 실행하고, `--compact --screenshot build/material3-baseline/1024-camera`로 한 번 더 실행한다. 한·영과 라이트·다크의 촬영, 목록, 보기, 삭제 확인을 재현한다. 이 테스트는 사진 저장소를 가상화하고 화면 액션에는 LVGL 이벤트를 사용한다.
- 기준 캡처를 저장한 Windows 창 테스트는 본 샘플과 두 카메라 해상도 모두 종료 코드 0을 반환했다. 두 크기에서 Text Input과 Wi-Fi 캡처를 확인했고, 카메라는 7인치 Dark 선택 상태와 10.1인치 Light 삭제 확인을 확인했다.
