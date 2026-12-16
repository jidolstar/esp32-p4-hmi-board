# Samples Material 3 컴포넌트 전수 조사와 수정 계획

기준은 `main10`의 `566f2ff0`이다. 공통 LVGL UI, 상단바·테마 선택기·대시보드, 레지스트리에 있는 13개 Samples 페이지, AP 웹 제어의 휴대폰 화면을 조사했다. 공통 API와 화면 내부에서 직접 만드는 위젯을 함께 추적했다. 기존 1024×600·1280×800 Windows 캡처와 테스트는 해당 장면의 증거로만 사용했다. 실기기 터치, 화면에 표시된 모든 상태의 대비, 보조 입력은 별도 검증 대상이다.

시각 판정에 사용한 기준물은 `build/material3-visual/`의 `final-dashboard-ko-1280.bmp`, `final-dashboard-dark-1024.bmp`, `final-text-input-en-light-1024.bmp`, `final-date-time-1024.bmp`, `final-display-audio-dark-1024.bmp`, `final-dialog-dark-1024.bmp`다. 대화상자 스크림과 화면 절전 상태가 포함된 이미지는 배치 확인에 사용했고, 대비 수치는 `modules/ui/src/theme.cpp`의 원본 RGB 토큰에서 산출했다. 기존 `basic_interaction_test.cpp`의 대비 단언은 일부 팔레트 쌍, 터치 단언은 대표 버튼·행·키보드를 다룬다.

현재 구현은 Material 3의 역할형 색상과 버튼 위계, 목록의 기본 구조를 일부 적용한다. **제품 공통 기준으로 확정하기 전에 터치 크기, 입력과 상태, 텍스트와 적응형 배치를 수정해야 한다.** 공식 가이드의 구성·역할·접근성을 적용하고, 사용자가 요청한 작은 모서리 반경, Light 기본값, 중립 Dark, 내장 한·영 글꼴은 제품 설정으로 유지한다. Android의 dp·sp와 LVGL 좌표는 별도로 평가한다. [Material 3 기초](https://m3.material.io/foundations/) · [적응형 레이아웃](https://developer.android.com/codelabs/adaptive-material-guidance)

## 공통 컴포넌트 조사

| 항목 | 확인한 구현과 차이 | 수정 기준 |
| --- | --- | --- |
| Filled·Tonal·Outlined·Text 버튼 | `create_action()`은 최소 48×48을 적용하지만 `create_button()`은 기본 LVGL 스타일을 남기고 하한도 적용하지 않는다. Material 프리셋의 Filled에도 outline이 붙고, Outlined 별칭은 불투명 `elevated` 표면을 쓰며 Ghost도 테두리를 그린다. Outlined와 Ghost의 강조 차이가 호출부에서 일관되지 않는다. | 외곽선 없는 Filled, 낮은 강조의 Tonal, 표면을 따르는 Outlined, 무테 Text의 역할을 토큰과 API에서 고정한다. 기존 API는 호환 경로로 넘긴다. 외곽선은 필요한 변형만 쓰고 보이는 크기와 입력 영역을 각각 검증한다. Elevated는 실제 사용처가 생길 때 도입한다. [버튼 가이드](https://m3.material.io/components/buttons/) |
| 아이콘 버튼과 조작 버튼 | `kIcon`이 Text와 스타일을 공유한다. Wi-Fi 비밀번호 눈 아이콘은 24px 기호와 48px 하한이 있으나 공통 선택 의미, 아이콘 슬롯 및 동작 이름 계약이 없다. 날짜·시간의 50×40 스테퍼와 132×46·192×46 초기화/적용은 별도 확장 영역 설정이 없어 48px 하한을 밑돈다. Display & Audio의 56×48 증감은 하한을 충족한다. | 뒤로·표시 전환·증감·페이지 이동의 아이콘과 텍스트 의미를 명시하고 토글은 누르기 전후의 동작을 표시한다. 스테퍼의 가시 크기와 무관하게 입력 영역 48×48 이상, 인접 영역 비겹침을 보장한다. [아이콘 버튼](https://m3.material.io/components/icon-buttons/overview) · [Google 터치 영역](https://support.google.com/accessibility/android/answer/7101858?hl=en) |
| 누름·포커스·비활성·선택 | `UiTheme`은 버튼 누름 배경과 키 포커스 윤곽을 제공한다. 비활성은 전체 투명도 50%이며, 카드 포커스는 테두리 색만 변경한다. 리스트의 checked는 배경과 테두리만, 슬라이더는 공통 포커스 스타일 없이 비활성만 적용한다. 위젯 상태가 결합될 때의 표시와 명암을 현행 테스트가 전부 증명하지 않는다. | 변형별 상태 레이어, 포커스 표시, disabled 토큰, 선택 체크·텍스트를 정의한다. 터치 눌림이 크기 변화를 유발하지 않게 하고, RGB565 합성 이후 정상 텍스트 4.5:1과 필수 경계·기호 3:1을 검사한다. 비활성은 활성 상태의 대비 판정과 별도로 오인·입력 차단을 검사한다. [상호작용 상태](https://m3.material.io/foundations/) · [텍스트 대비](https://m3.material.io/styles/typography/applying-type) |
| 선택형 버튼·스위치·칩 | 절전의 상호배타 옵션은 Filled/Outlined를 다시 칠하는 일반 버튼이다. Wi-Fi·WAV·갤러리 선택은 `apply_selection()`의 checked 테두리 위주다. `apply_chip()`은 표면과 반경만 제공한다. 웹의 네 컨트롤은 네이티브 버튼과 `aria-pressed`, 상태 텍스트를 이미 제공하지만 카드형 버튼이다. | 상호배타 모드에는 단일 선택 그룹, 독립 설정에는 스위치, 목록 선택에는 체크와 선택 상태를 표시한다. Chip은 표시용 상태 라벨과 조작 가능한 필터·선택 용도를 구분하며 소비 화면이 있는 변형만 만든다. [세그먼트 버튼](https://m3.material.io/components/segmented-buttons/overview) · [스위치](https://m3.material.io/components/switch/overview) · [칩](https://m3.material.io/components/chips/overview) |
| 목록·상세·카드·상태 패널 | 대시보드 행 전체 터치, 아이콘/제목/설명 순서와 드래그 방지는 적절하다. `create_navigation_row()`는 높이 84px, 제목 잘림 모드, 설명 위치 고정이다. `create_topic_row()`는 Ghost 버튼, Wi-Fi·WAV·갤러리는 서로 다른 카드/버튼 조립을 쓴다. `PanelRole::card` 하나에 외곽선과 elevated 표면을 섞고, status의 강조선은 한 색을 공용한다. | 1·2·3줄에 따라 내부 여백과 행 높이를 계산하고 leading/trailing 슬롯을 통일한다. 개별 항목 이동과 선택의 시각 언어를 분리한다. Filled/Outlined 카드 및 상태 readout의 역할을 명시하고, 한 화면에 맞추기 위해 글자나 행을 강제 축소하지 않는다. [목록](https://m3.material.io/components/lists) · [카드](https://m3.material.io/components/cards/overview) |
| 상단바·테마 선택 메뉴 | 뒤로/테마/언어가 각각 넓은 문자 버튼이다. 58px 바의 32px 제목은 남은 폭에서 `LV_LABEL_LONG_CLIP`을 사용한다. 테마 선택기는 화면 중앙 scrim과 일반 버튼 3개로 구성되고 현재 선택은 Filled 강조로 표시한다. | 공통 상단바에 탐색·제목·전역 동작 슬롯을 둔다. 좁은 폭에서는 지역화된 이름을 가진 아이콘 버튼과 유연한 제목 배치를 사용한다. 짧은 단일 선택은 앵커 메뉴로 옮기고 체크, 닫기, 포커스 복귀를 검증한다. [상단바](https://m3.material.io/components/app-bars/guidelines) · [메뉴](https://m3.material.io/components/menus/overview) |
| 텍스트 필드·비밀번호·커서 | `create_input_field()`는 48px 단일 행 textarea에 일반 surface 스타일을 적용한다. Text Input과 Wi-Fi에서 별도 편집 표면을 구성하고 MQTT는 textarea를 쓴다. `style_input_focus()`는 테두리를 직접 덮어쓰며 공통 상태 메시지 슬롯이 없다. 기본 경계 `border`와 필드 표면의 원본 토큰 대비는 Light 약 **1.34:1**, Dark 약 **1.94:1**이다. 실제 렌더링 색은 추가 확인이 필요하다. | 유지되는 라벨, placeholder, 보조/오류 문구, 후행 동작과 focused/invalid/disabled 스타일을 공유한다. 경계가 필드 구분의 유일한 표시일 때 3:1 이상을 확인한다. 동적 글꼴, 가림, 복사된 문자열의 수명과 커서·조합 상태를 지킨다. [텍스트 필드](https://m3.material.io/components/text-fields/overview) · [Outline 역할](https://m3.material.io/styles/color/the-color-system/key-colors-tones) |
| 가상 키보드·검토 화면 | 공통 키보드는 기존 케이스에서 키 크기와 비겹침 검증이 있다. 문자·동작 키가 LVGL 버튼을 각각 직접 생성하고 SHIFT는 색 강조를 바꾼다. 다섯 행, 자판/언어/기호 전환과 한글 조합은 제품 입력 요구다. Text Input 검토는 620×410 고정 패널이다. | 일반 키·수정자·제출 키 스타일, 눈에 보이는 활성 상태와 긴 라벨 여유를 정의한다. 키보드 종류별 유효 입력 영역과 하단 동작을 확인한다. 검토는 내용 높이 기반 본문 스크롤과 고정 액션 영역을 사용한다. |
| 슬라이더·스테퍼·날짜/시간 선택 | 볼륨/밝기 슬라이더는 12px 레일에 상하좌우 확장 클릭을 적용한다. 비활성 트랙과 채움의 원본 대비는 Light 약 1.39:1, Dark 약 1.73:1로 레일만 보고 진행 구분을 하기 어렵다. 숫자 표시는 따로 있고 공통 포커스·드래그 중 값 표시가 없다. 날짜·시간은 ± 필드와 고정 높이로 편집한다. | 눈에 보이는 위치/값/포커스, 확장 영역과 ± 버튼의 비겹침을 검사한다. 밝기·볼륨의 정수 단계는 유지한다. 날짜·시간은 24시간 입력과 유효 범위 제약을 우선하며, 현장 증감 흐름에 맞는 스테퍼 또는 가이드의 직접 입력 패턴을 사용한다. [슬라이더](https://m3.material.io/components/sliders/overview) · [날짜](https://m3.material.io/components/date-pickers/overview) · [시간](https://m3.material.io/components/time-pickers/overview) |
| 진행률·로딩·오류·빈 상태 | WAV 14px bar와 슬라이더가 같은 트랙 토큰을 쓴다. 스피너는 호 색을 공통화했지만 42·48·58 등 화면마다 크기가 다르고 진행 패널 메시지는 높이 50px 고정이다. 화면별로 상태 띠와 문구·조작 방식이 다르다. | 퍼센트형과 대기형을 독립 컴포넌트로 정의한다. 진행 수치를 아는 경우 값을 보이고 모르는 경우 대기 안내를 쓴다. 빈 상태, 오류, 재시도, 진행 취소를 모델 상태와 연결하고 긴 문장과 버튼을 잘리지 않게 한다. [진행 표시](https://m3.material.io/components/progress-indicators/overview) |
| 확인 대화상자·편집 모달·스낵바 | 확인창은 폭 최대 520px, 28px 여백, 중앙 문구와 동일 폭 버튼, 공통 18px 반경이다. 공식 기본 대화상자는 내용 높이, 아이콘 없을 때 시작점 정렬, 24dp 여백과 28dp 반경을 제시한다. WLAN/MQTT 전체 편집 모달과 일반 확인창의 스타일 분리가 부족하다. Toast는 하단 비차단 배치가 적합하나 모든 알림이 성공 색상이며 액션 슬롯이 없다. | 짧은 확인, 삭제/중지, 편집, 상태 알림을 용도별 구조로 적용한다. 삭제와 작업 중단은 구체적 동사와 명시적 취소를 유지한다. 일반 알림에는 중립 inverse surface, 필요한 경우만 재시도/되돌리기 슬롯을 쓴다. 작은 반경은 아래 제품 예외로 유지한다. [대화상자 사양](https://m3.material.io/components/dialogs/specs) · [스낵바](https://m3.material.io/components/snackbar/overview) |
| 타입·공간·테마·비표준 표현 | 화면/섹션 32px, 목록 24px, 본문과 주 버튼 18px, 상태 16px 기반이다. 생성 글꼴 역할과 LVGL 대체 역할의 크기가 이원화되어 있다. 여백과 높이가 화면마다 직접 지정되고, 레이아웃에 좁은 폭에서 바뀌는 패턴이 제한적이다. 카메라 이미지, QR, MQTT 로그는 업무용 표현이다. | 앱바/섹션/행/본문/라벨의 타입와 줄 높이, 간격·표면·상태 토큰을 공통화한다. 초기 시안은 화면 제목 32px, 섹션 24–28px, 행 제목 20–22px, 본문 18px로 캡처 비교한다. 컬러는 중립 Light/Dark의 의미와 대비를 유지한다. QR의 흑백 모듈과 여백, 사진 종횡비, 조합 표시를 유지한다. [타이포그래피](https://m3.material.io/styles/typography/applying-type) · [색 역할](https://m3.material.io/styles/color/the-color-system/key-colors-tones) |

## 화면별 수정 대상

| 화면 | 수정하거나 검증할 항목 | 코드 근거 |
| --- | --- | --- |
| 공통 셸·Dashboard | 상단바 제목 잘림, 뒤로/언어/테마 액션 위계, 선택기 체크·복귀, 행 높이와 두 열의 스크롤. 10.1인치에서 전체 항목 가시성을 확인하고 7인치에서는 터치 크기와 마지막 항목 접근을 우선한다. | `samples/suite/app.cpp`, `samples/suite/dashboard/dashboard_page.cpp` |
| Basic | 카운터 값과 라벨의 위계 및 252px 고정 패널의 여백을 정리하고, 80px Tap을 데모의 명시적인 큰 버튼으로 유지할지 두 크기에서 비교한다. | `pages/basic/basic_page.cpp` |
| UI Basics | 네 동작의 강조 수준과 Press/Hold 상태를 구분한다. 읽기 전용 목록이 버튼처럼 보이지 않게 하고 Toast와 확인창을 공통 컴포넌트 검증 장면으로 사용한다. | `pages/ui_basics/ui_basics_page.cpp` |
| Text Input | Name/Memo/Value의 라벨·포커스·오류, Clear의 강조, Next/Done/편집 버튼, 상태 길이, 긴 검토 값과 키보드 가림을 검증한다. | `pages/text_input/text_input_page.cpp`, `modules/ui/src/virtual_keyboard.cpp` |
| Wi-Fi | 목록에서 연결됨·선택·보안·신호의 의미를 분리하고 SSID 줄바꿈과 수동 입력 버튼을 정리한다. 비밀번호 보기, 검색·연결 대기, 실패·재시도·연결 해제 액션의 화면 배치를 공통화한다. | `pages/wifi/wifi_settings_page.cpp` |
| Wi-Fi AP Web Control | HMI의 시작/중지/확인, 연결 중 표시, QR 읽기 순서와 URL을 검증한다. 휴대폰 웹의 네 토글은 상태 텍스트와 접근성 의미를 보존하고 모양·포커스·테마 대비를 별도로 정리한다. | `pages/wifi_ap_web/wifi_ap_web_page.cpp`, `pages/wifi_ap_web/web/` |
| Display & Audio | 두 조절 행의 ±, 값 표시, 실제 슬라이더 히트 영역과 미리듣기 위계를 검증한다. 최소·최대·음소거·장치 미지원 상태를 구분한다. | `pages/display_audio/display_audio_page.cpp` |
| Power Saving | 상호배타 모드, 개별 활성 설정, 시간 스테퍼, 저장 버튼과 읽기 전용 상태의 시각적 구별. 정책 적용·저장 여부를 선택 시점과 구분해 보여준다. | `pages/power_saving/power_saving_page.cpp` |
| SD Storage | 새로 조회·파일 검사·USB 공유/회수의 중요도와 상태 안내를 구분한다. 미삽입·공유 중·실패·작업 중 상태에서 액션 이름과 비활성 이유가 드러나야 한다. | `pages/sd_storage/sd_storage_page.cpp` |
| Date & Time | ±와 적용/초기화의 하한 확보, 날짜와 시간 필드 묶음, 24시간 형식, 동기화 오류·진행·저장 상태와 온스크린 편집 동작을 확인한다. | `pages/date_time/date_time_page.cpp`, `modules/ui/src/date_time_view.cpp` |
| Interface Information | 주제 목록과 상세의 제목·요약·진입 표시를 공통화한다. 짧은 화면의 순차 전환과 넓은 화면의 목록/상세 동시 표시를 비교하며 세부 문단을 잘리지 않게 한다. | `pages/interfaces_info/interfaces_info_page.cpp` |
| WAV Sounds | 소리 선택, 재생/일시정지/재개와 Stop의 위계, 진행률과 시간 숫자, SD 미삽입·공유·손상과 복구 상태를 구별한다. | `pages/wav_sounds/wav_sounds_page.cpp` |
| Camera & Gallery | 촬영/미리보기/재시도/삭제, 썸네일 선택과 이전/다음, 삭제 확인과 긴 오류 상태 문구를 정리한다. 파일 삭제 동작과 사진 비율을 보존한다. | `pages/camera_gallery/camera_gallery_page.cpp` |
| MQTT Data | 브로커 설정/발행의 위계, 입력 검증·진행·취소, 연결 상태와 빈 로그·오류 로그를 정리한다. 메시지 목록의 기존 보존·스크롤 동작은 회귀 검증한다. | `pages/mqtt_data/mqtt_data_page.cpp`, `pages/mqtt_data/mqtt_data_broker_settings.cpp` |

표의 `pages/` 경로는 `samples/suite/` 기준이다. FAB, 탭, 드로어처럼 인벤토리에 소비처가 없는 패턴은 이번 수정 범위에서 요구하지 않는다. 커스텀 키보드, QR, 로그, 카메라에는 접근성·타이포그래피·표면 원칙을 적용한다.

## 단계별 수정 및 통과 기준

단계 1–5는 순서대로 진행한다. Windows 공통 검증은 매 단계 `.	oolsproject.bat build --host windows --profile sample-suite` 후 같은 프로필의 `check`를 실행한다. 상호작용에 영향을 주는 단계는 `HMI_TEST_VISIBLE=1`로 실제 SDL 창을 열고 `HMI_TEST_SCREENSHOT_PREFIX`를 지정한다. 같은 장면은 크기·테마·언어별로 구별해 저장한다. 문구나 글꼴이 바뀌면 `.samples_generate_fonts.bat`와 `.samples_generate_fonts.bat --check`를 실행한다. 단계마다 변경된 동작에 해당하는 검증을 먼저 추가하거나 기존 검증을 확장한다.

### 1단계 · 터치 및 공통 버튼 상태 · `complete`

- 선행 조건은 조사 기준 커밋과 캡처 확보다. `modules/ui/src/components.cpp`, `theme.cpp`, `date_time_view.cpp`, `virtual_keyboard.cpp`의 버튼 경로를 통일하고 기존 공개 API 호환을 확인한다.
- [x] Windows 빌드 및 창 표시 모드에서 CTest 47/47 통과. 독립 소비자의 세 테마와 버튼 상태, 날짜/시간 버튼 14개의 터치 하한·비겹침, 기존 롱프레스·드래그·깨우기 시나리오를 검증했다.
- [x] 두 해상도에서 날짜/시간 스테퍼의 동작과 누름 상태, Wi-Fi 비밀번호 표시, UI Basics의 조작, 키보드 입력 및 상태 표시를 확인했다. 로그와 캡처는 `build/material3-audit-phase1/`에 있다.

### 2단계 · 텍스트·앱바·선택·목록·카드 · `complete`

- 1단계 완료 후 타입·간격·표면 토큰과 공통 상단바, 단일 선택, 목록 슬롯을 정의한다. 셸·대시보드·절전·장치 정보·Wi-Fi/WAV/갤러리의 리스트에 적용한다.
- [x] 한·영 글꼴 검사와 Windows 테스트 47개 통과. 아이콘을 레지스트리로 이동한 뒤 도구 테스트 5/5와 양 보드·Windows 격리 검사를 통과했다. 변경 후 병렬 검사에서 한 차례 실패한 Wi-Fi 상호작용은 동일 바이너리 단독 재실행에서 두 해상도를 통과했다.
- [x] 두 해상도에서 자연스러운 행 높이, 1280×800 마지막 행 가시성, 1024×600 스크롤, 선택 표시와 테마 메뉴를 검증했다. 독립 소비자는 긴 번역이 행을 늘리는지 검사한다. 캡처와 로그는 `build/material3-audit-phase2/`에 있다.

### 3단계 · 폼·키보드·수치 입력과 날짜/시간 · `complete`

- 2단계 완료 후 Wi-Fi/MQTT/Text Input의 폼, Display & Audio·Date & Time·Power Saving의 수치 입력을 공통 컴포넌트에 연결한다. 입력 로직 및 정책 범위는 기존 계약을 따른다.
- [x] Windows 빌드 및 창 표시 CTest 47/47 통과. Wi-Fi 인증 오류의 필드 경계, 슬라이더 레일 바깥의 유효 히트 영역, 세 종류의 입력 폼 상태와 기존 입력·조합 동작을 검사했다.
- [x] 두 창에서 Text Input, Wi-Fi, MQTT 편집과 검토/취소/적용을 검증했다. 로그와 대표 장면은 `build/material3-audit-phase3/`에 있다.

### 4단계 · 모달·피드백·업무 화면·웹 · `complete`

- 3단계 완료 후 확인창·편집 모달·스낵바·상태/진행 표현을 통일하고 화면별 수정 표의 잔여 항목을 적용한다. 웹은 `web/` 원본과 생성 번들을 변경하며 LVGL 코드를 공유하지 않는 환경에서 색의 의미와 조작 위계를 일치시킨다.
- 폴리링크 CI 적용 요청에 따라 [CI 가이드](../../_doc/polylink_ci/index.html)의 색과 로고를 Samples 전용 프리셋으로 적용한다. 공통 Material 테마 계약과 다른 앱의 기본 프리셋은 그대로 쓴다.
- [x] Windows CTest에서 모달 배경 차단, 확인·취소, 삭제, 재시도, 진행 상태 및 재진입을 통과했다. 기존 확인창의 짧은 클릭 이벤트 계약을 보존했다.
- [x] AP 웹 번들 검사와 도구 테스트 5/5 통과. 브라우저 320px에서 한글 Light·영어 Dark의 토글 버튼 4개, Tab 포커스, 토글, 연결 끊김 및 복귀를 모의 연결로 확인했다. 캡처는 `build/polylink-ci-review/`에 있다.
- [x] 두 Windows 해상도에서 주요 모달, 취소·확인, 진행 상태와 46자 입력 값의 끝까지 가로 스크롤을 검증했다. 캡처는 `build/material3-final/`에 있다. 실물 QR 스캔은 5단계에서 확인한다.

### 5단계 · 전체 재검증 및 실기기 인수 · `blocked`

- 4단계 완료 후 공통 소비자와 Samples 전체를 검증한다. 펌웨어 컴파일과 실제 LCD·터치 인수를 구분하고, 인수를 기다리는 동안에도 자동 검증 결과와 미확인 사항은 기록한다.
- [x] 최종 Windows 창 표시 CTest **47/47** 통과. 두 해상도의 Light/Dark·KO/EN에서 13개 페이지 탐색을 확인했다. 기능별 테스트로 주요 조작과 상태를 확인했고 독립 소비자에서 모달 100회 반복, 입력·커서 보존, 위젯 해제를 검사했다.
- [x] JC1060P470C와 JC8012P4A1 펌웨어 컴파일, 두 보드와 Windows 프로필 격리 검사 통과. JC1060P470C 정적 RAM 81,812 B/Flash 3,383,536 B, JC8012P4A1 정적 RAM 140,340 B/Flash 3,455,124 B. 로그는 `build/material3-final/`에 있다.
- [ ] 사용자 적용 후 실제 두 LCD에서 한글·영어 글자 크기, Light/Dark 대비, 인접 키·슬라이더·스테퍼 오입력, 리스트 드래그 후 열리지 않는 동작, AP 웹 QR, 깨우기 첫 터치를 인수한다. 실기기 확인 전에는 해당 판정을 보류한다.

## 자동 검증 체크리스트

- [x] 공통 API 호출부와 레지스트리 대조에서 전 화면이 수정 표와 검증 매트릭스에 연결된다.
- [x] 공통 버튼 상태, 폼 경계, 목록 선택 표시, 활성 영역 좌표를 검사했다. 팔레트 대비와 적용된 LVGL 픽셀 색상을 단언했다. 양산 LCD의 실제 명암과 인접 조작은 실기기 기준으로 남겼다.
- [x] Windows 빌드·CTest, 한·영 글꼴·웹 번들 검사 및 두 펌웨어 컴파일이 통과했다. 최종 Windows 실행에서 SD WAV 재생·오류·스토리지 정리 시나리오가 통과했다.

## 수동 검증 체크리스트

- [x] 두 크기 Windows 창에서 대시보드, 주요 페이지와 모달·키보드 장면을 확인했다. 조작 영역과 확인 버튼이 보이고, 긴 검토 값의 끝은 가로 스크롤로 확인할 수 있다.
- [ ] 두 실기기에서 실제 표시 너비와 터치 영역을 확인한다. 최소 48px은 명목상 7인치 약 7.2mm, 10.1인치 약 8.2mm이므로 자주 사용하는 조작은 약 9mm의 물리 터치 목표와 인접 오입력 여부를 함께 평가한다.
- [ ] 실제 LCD의 세부 글자와 낮은 밝기 Dark 대비, Wi-Fi/SD/카메라/QR/절전과 모달·취소 흐름을 확인한다. 자동화는 펌웨어를 장치에 적용하지 않는다.
