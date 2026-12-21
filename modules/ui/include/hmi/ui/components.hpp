#pragma once

#include <lvgl.h>

#include "hmi/ui/theme.hpp"

namespace hmi::ui {

/** 공통 테마가 적용된 label을 만들며 반환된 widget의 수명은 parent가 소유한다. */
lv_obj_t *create_label(lv_obj_t *parent, const char *text, UiTheme &theme,
                       TextRole role) noexcept;

/** create_action과 같은 최소 터치 크기를 적용하고 기존 버튼 반환 계약을 유지한다. */
lv_obj_t *create_button(lv_obj_t *parent, const char *text, UiTheme &theme,
                        ButtonVariant variant, lv_event_cb_t callback,
                        void *user_data, lv_event_code_t event = LV_EVENT_ALL) noexcept;

/** 여러 줄 label의 폭, 높이, 줄 간격을 명시적으로 고정한다. */
void configure_multiline(lv_obj_t *label, lv_coord_t width, lv_coord_t height,
                         lv_coord_t line_space,
                         lv_text_align_t align = LV_TEXT_ALIGN_LEFT) noexcept;

/** 문구는 LVGL이 복사한다. 지정한 글꼴은 overlay가 닫힐 때까지 유효해야 한다. */
struct OverlayText {
  const char* text = nullptr;
  const lv_font_t* font = nullptr;
};

enum class StatusTone : std::uint8_t { neutral, success, attention, error };

/** 상태 문구의 배경과 전경을 테마 및 의미에 맞춰 함께 갱신한다. */
void style_status_badge(lv_obj_t *label, const UiTheme &theme, StatusTone tone) noexcept;

[[nodiscard]] lv_obj_t *create_label(lv_obj_t *parent, UiTheme &theme,
                                     OverlayText text, TextRole role) noexcept;

inline constexpr lv_coord_t kTouchTarget = 48;

struct ActionButton {
  lv_obj_t *button = nullptr;
  lv_obj_t *caption = nullptr;

  [[nodiscard]] explicit operator bool() const noexcept { return button != nullptr; }
};

/** 포인터가 조작 영역을 벗어나면 그 터치의 클릭을 취소한다. 드래그 입력에는 적용하지 않는다. */
void require_pointer_release_inside(lv_obj_t *object) noexcept;

/** 버튼의 가시 영역과 클릭 영역을 최소 48×48로 만들고 지정 이벤트만 전달한다. */
[[nodiscard]] ActionButton create_action(lv_obj_t *parent, UiTheme &theme, OverlayText text,
    ButtonVariant variant, lv_event_cb_t callback, void *context,
    lv_coord_t width = LV_SIZE_CONTENT, lv_coord_t height = kTouchTarget,
    lv_event_code_t event = LV_EVENT_CLICKED) noexcept;

/** 같은 화면의 단일 선택을 표시하는 가로 그룹이다. 넘치는 항목은 가로로 스크롤한다. */
[[nodiscard]] lv_obj_t *create_segmented_group(lv_obj_t *parent, UiTheme &theme) noexcept;
/** 선택 상태의 원본은 호출자가 관리하고, 각 항목은 클릭 이벤트만 전달한다. */
[[nodiscard]] ActionButton create_segment(lv_obj_t *group, UiTheme &theme, OverlayText text,
    bool selected, lv_event_cb_t on_select, void *context) noexcept;

/** 12px 레일의 유효 입력 높이를 48px로 넓힌다. 행에는 양옆 18px 이상의 간격을 둔다. */
[[nodiscard]] lv_obj_t *create_slider(lv_obj_t *parent, UiTheme &theme,
                                      std::int32_t minimum, std::int32_t maximum) noexcept;
[[nodiscard]] lv_obj_t *create_spinner(lv_obj_t *parent, UiTheme &theme, lv_coord_t size,
                                       std::uint16_t arc_length = 75) noexcept;
[[nodiscard]] lv_obj_t *create_meter(lv_obj_t *parent, UiTheme &theme, std::int32_t maximum) noexcept;
/** 한 줄 터치 입력란이다. 허용 문자 목록을 지정하면 위젯과 같은 수명 동안 유지해야 한다. */
[[nodiscard]] lv_obj_t *create_input_field(lv_obj_t *parent, UiTheme &theme,
                                            std::uint32_t maximum_length,
                                            const char *accepted_chars = nullptr) noexcept;
[[nodiscard]] lv_obj_t *create_paragraph(lv_obj_t *parent, UiTheme &theme, TextRole role,
                                         lv_coord_t line_space = 5) noexcept;

struct TopicRow {
  lv_obj_t *title = nullptr;
  lv_obj_t *summary = nullptr;
};

/** 두 제목 영역과 48px 이상의 클릭 영역을 가진 목록 상세 진입 행이다. */
[[nodiscard]] TopicRow create_topic_row(lv_obj_t *parent, UiTheme &theme,
                                         lv_event_cb_t on_select, void *context) noexcept;

/** 작은 제목과 줄바꿈되는 값의 카드다. 반환값은 상태 변경에 쓰는 값 레이블이다. */
[[nodiscard]] lv_obj_t *create_readout(lv_obj_t *parent, UiTheme &theme, OverlayText title,
                                      OverlayText initial_value) noexcept;

/** 카드의 자식 레이블은 공통 UI가 관리한다. 앱은 카탈로그에서 해석한 문구를 제공한다. */
[[nodiscard]] lv_obj_t *create_navigation_card(lv_obj_t *grid, UiTheme &theme,
    lv_event_cb_t on_select, void *context) noexcept;
void set_navigation_card_text(lv_obj_t *card, OverlayText title, OverlayText description) noexcept;

/** 목록의 제목 띠를 만든다. 반환된 레이블에 앱의 지역화 문구를 설정한다. */
[[nodiscard]] lv_obj_t *create_section_heading(lv_obj_t *parent, UiTheme &theme,
                                                const char *symbol) noexcept;

/** 아이콘, 제목, 설명이 있는 터치 행이다. 반환된 행과 그 레이블은 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_navigation_row(lv_obj_t *parent, UiTheme &theme, const char *symbol,
    lv_event_cb_t on_select, void *context) noexcept;
void set_navigation_row_text(lv_obj_t *row, OverlayText title, OverlayText description) noexcept;

/** 선택 표시를 위한 레이블이다. 호출자가 배치하고 선택 상태를 갱신한다. */
[[nodiscard]] lv_obj_t *create_selection_mark(lv_obj_t *parent, UiTheme &theme) noexcept;
void set_selection_mark(lv_obj_t *mark, bool selected) noexcept;

/** anchor가 속한 화면 전체를 덮는 입력 차단막이다. 호출자가 삭제 시점을 관리한다. */
[[nodiscard]] lv_obj_t* create_modal_scrim(lv_obj_t* anchor, UiTheme& theme) noexcept;

/** 전체 화면 차단막 가운데에 공통 테마 패널을 놓는다. 차단막이 패널을 소유한다. */
[[nodiscard]] lv_obj_t* create_modal_panel(lv_obj_t* scrim, UiTheme& theme,
                                          lv_coord_t maximum_width, lv_coord_t height) noexcept;

struct ProgressPanelWidgets {
  lv_obj_t* panel = nullptr;
  lv_obj_t* spinner = nullptr;
  lv_obj_t* message = nullptr;
  lv_obj_t* footer = nullptr;
};

/** 차단막 아래에 상태 패널을 만든다. 화면은 문구와 하단 동작 영역을 채운다. */
[[nodiscard]] ProgressPanelWidgets create_progress_panel(lv_obj_t* scrim, UiTheme& theme,
                                                         lv_coord_t footer_height = 0) noexcept;

inline constexpr lv_coord_t kInputModalMaxHeight = 620;
inline constexpr lv_coord_t kInputModalMargin = 24;
inline constexpr lv_coord_t kInputModalRowGap = 8;
inline constexpr lv_coord_t kInputModalHeaderHeight = 48;
// 제목과 키보드 사이에 둘 입력란 및 안내 영역의 전체 높이다.
inline constexpr lv_coord_t kInputModalBodyHeight = 204;

/** 전체 키보드를 사용하는 설정 화면의 공통 크기와 여백을 적용한다. */
[[nodiscard]] lv_obj_t* create_input_modal_panel(lv_obj_t* scrim, UiTheme& theme) noexcept;

/** 입력 패널의 현재 크기에 맞춰 공통 키보드 영역의 높이를 반환한다. */
[[nodiscard]] lv_coord_t input_modal_keyboard_height(lv_obj_t* panel) noexcept;

/** 입력 폼에서 편집 중인 필드의 공통 테두리를 적용한다. */
void style_input_focus(lv_obj_t* field, const UiTheme& theme, bool active) noexcept;
/** 폼 문구와 함께 오류를 표시하며, 현재 테마의 오류 경계색을 따라간다. */
void set_input_invalid(lv_obj_t* field, bool invalid) noexcept;

struct ConfirmationSpec {
  OverlayText title;
  OverlayText body;
  OverlayText cancel;
  OverlayText confirm;
  lv_event_cb_t on_cancel = nullptr;
  lv_event_cb_t on_confirm = nullptr;
  void* context = nullptr;
  bool destructive = false;
};

/** 화면이 소유하는 modal 위젯이다. 호출자가 화면 또는 테마를 교체하기 전에 닫는다. */
struct ConfirmationWidgets {
  lv_obj_t* scrim = nullptr;
  lv_obj_t* cancel = nullptr;
  lv_obj_t* confirm = nullptr;
  lv_obj_t* title = nullptr;
  lv_obj_t* body = nullptr;

  [[nodiscard]] explicit operator bool() const noexcept { return scrim != nullptr; }
  void set_text(OverlayText heading, OverlayText message, OverlayText decline,
                OverlayText accept) noexcept;
  void close() noexcept;
};

/** anchor가 속한 화면에 modal을 띄운다. cancel 문구를 비우면 단일 확인 버튼을 표시한다. */
[[nodiscard]] ConfirmationWidgets show_confirmation(
    lv_obj_t* anchor, UiTheme& theme, const ConfirmationSpec& spec) noexcept;

/** 화면 위의 입력을 통과시키는 toast와 자동 종료 timer를 함께 소유한다. */
class Toast {
 public:
  using OnExpired = void (*)(void*) noexcept;
  Toast() = default;
  Toast(const Toast&) = delete;
  Toast& operator=(const Toast&) = delete;
  ~Toast() { dismiss(); }

  /** 화면이나 테마를 교체하기 전에 dismiss를 호출한다. */
  bool show(lv_obj_t* anchor, UiTheme& theme, OverlayText message,
            std::uint32_t duration_ms, OnExpired on_expired, void* context) noexcept;
  void set_text(OverlayText message) noexcept;
  void dismiss() noexcept;

 private:
  static void expire(lv_timer_t* timer);
  lv_obj_t* panel_ = nullptr;
  lv_timer_t* timer_ = nullptr;
  OnExpired on_expired_ = nullptr;
  void* context_ = nullptr;
};

}  // namespace hmi::ui
