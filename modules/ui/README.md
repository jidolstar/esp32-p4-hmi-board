# 공통 Material 3 UI

Windows, JC1060P470C, JC8012P4A1 프로필에서 같은 LVGL 8.4 기반 UI를 사용한다. 앱 프로필의 `modules`에 `ui`를 등록하고 화면에서 공개 헤더를 포함한다. 화면 문구와 글꼴, 페이지 구성, I/O 동작은 앱이 제공한다.

| API | 용도 |
| --- | --- |
| `hmi/ui/theme.hpp` | `UiTheme`, Light/Dark 프리셋과 앱별 테마 등록. 공유 스타일을 갱신해 기존 위젯과 입력값을 유지한다. |
| `hmi/ui/layout.hpp` | 가용 폭에 맞추는 카드 그리드, 화면·앱바·카드·상태 패널의 행과 열. 폭과 높이는 부모 내용 영역의 기준을 사용한다. |
| `hmi/ui/components.hpp` | Filled, Tonal, Outlined, Text, Icon 버튼, 아이콘이 있는 섹션 제목과 탐색 행, 목록 항목, 입력란, 슬라이더, 진행 막대, 상태 표시, 모달, 토스트. `create_action()`은 48×48 논리 단위의 최소 영역을 적용한다. |
| `hmi/ui/virtual_keyboard.hpp` | 동적 사용자 글꼴과 화면이 정한 키 동작을 연결한다. 키의 최소 크기와 겹치지 않는 배치는 키보드가 담당한다. |

## 앱에서 사용하는 순서

1. 앱 수명에 `UiTheme`을 두고 `initialize(material_theme_definitions())`를 호출한다. 기본 모드는 Light다.
2. 화면에서 `create_panel()`로 본문을 구성하고 `create_action()`, `create_topic_row()`, `create_input_field()` 같은 공통 구성 요소를 조립한다. 버튼 콜백에는 앱이 소유하는 컨텍스트를 넘긴다.
3. 앱의 i18n 카탈로그에서 문자열과 글꼴을 해석해 `OverlayText`로 전달한다. 화면 언어가 바뀌면 현재 위젯의 문구를 갱신하고 입력 키보드의 언어 상태는 독립적으로 관리한다.
4. 색을 바꾸려면 `set_theme(id)`를 호출한다. 제품 전용 테마는 정적 `ThemeDefinition` 목록에 추가하고 앱 카탈로그에 표시 이름을 추가한다. 목록에는 `kLightTheme`가 있어야 한다. 선택할 수 없는 ID는 전환을 거부하며 초기 ID가 잘못된 경우 Light로 시작한다.
5. 화면을 닫을 때 모달과 토스트를 정리하고 부모 위젯을 삭제한다. 부모가 자식 위젯을 소유하며, 이를 참조하는 페이지 바인딩과 콜백은 같은 화면 수명을 따른다. 테마 정의 배열, 이벤트 컨텍스트, 표시 글꼴과 입력란의 허용 문자 목록은 이를 참조하는 위젯보다 오래 유지한다.

샘플 Dashboard는 `create_section_heading()`과 `create_navigation_row()`를 써서 기능 데모와 장치 설정을 두 열로 구성한다. 각 행의 아이콘과 선택 콜백은 화면에서 넘긴다. 언어를 바꿀 때 `set_navigation_row_text()`로 같은 행의 제목과 설명을 갱신한다. `PanelRole::tonal`은 `TextRole::kOnTonal`과 함께 목록 제목과 주요 정보에 쓴다.

```cpp
using namespace hmi::ui;
// theme은 앱이 소유하고 이 화면의 위젯보다 오래 유지한다.
auto *form = create_panel(parent, theme, PanelRole::card,
                          {LV_PCT(100), LV_SIZE_CONTENT, 16, 8});
auto *device = create_input_field(form, theme, 32);
const auto apply = create_action(form, theme, translated_apply,
                                 ButtonVariant::kFilled, save_device, page);
```

`hmi_material_ui_consumer`는 Samples 코드나 생성 카탈로그에 링크하지 않고 자체 문구와 세 번째 테마로 폼·카드·액션을 실행한다. 두 화면 크기에서 그리드 배치와 터치 크기를 검사하며, 모달·테마·문구 전환을 각 100회 반복해 입력값과 커서, 위젯 정리를 검증한다. Windows 앱 창에서의 화면 캡처와 보드별 인수 항목은 [Material 3 계획](../../_plan/2026-12/20261216_003_Material3SharedUi.md)을 따른다.
