#pragma once

#include <lvgl.h>

#include "hmi/ui/theme.hpp"

namespace hmi::ui {

/** 공통 테마가 적용된 label을 만들며 반환된 widget의 수명은 parent가 소유한다. */
lv_obj_t *create_label(lv_obj_t *parent, const char *text, UiTheme &theme,
                       TextRole role) noexcept;

/** 공통 테마와 event callback이 적용된 button을 만든다. */
lv_obj_t *create_button(lv_obj_t *parent, const char *text, UiTheme &theme,
                        ButtonVariant variant, lv_event_cb_t callback,
                        void *user_data) noexcept;

/** 여러 줄 label의 폭, 높이, 줄 간격을 명시적으로 고정한다. */
void configure_multiline(lv_obj_t *label, lv_coord_t width, lv_coord_t height,
                         lv_coord_t line_space,
                         lv_text_align_t align = LV_TEXT_ALIGN_LEFT) noexcept;

/** 문구는 LVGL이 복사한다. 지정한 글꼴은 overlay가 닫힐 때까지 유효해야 한다. */
struct OverlayText {
  const char* text = nullptr;
  const lv_font_t* font = nullptr;
};

/** anchor가 속한 화면 전체를 덮는 입력 차단막이다. 호출자가 삭제 시점을 관리한다. */
[[nodiscard]] lv_obj_t* create_modal_scrim(lv_obj_t* anchor, UiTheme& theme) noexcept;

/** 전체 화면 차단막 가운데에 공통 테마 패널을 놓는다. 차단막이 패널을 소유한다. */
[[nodiscard]] lv_obj_t* create_modal_panel(lv_obj_t* scrim, UiTheme& theme,
                                          lv_coord_t maximum_width, lv_coord_t height) noexcept;

struct ProgressPanelWidgets {
  lv_obj_t* panel = nullptr;
  lv_obj_t* spinner = nullptr;
  lv_obj_t* message = nullptr;
};

/** 차단막 아래에 상태 패널을 만든다. 화면은 문구와 하단 동작 영역을 채운다. */
[[nodiscard]] ProgressPanelWidgets create_progress_panel(lv_obj_t* scrim, UiTheme& theme,
                                                         lv_coord_t footer_height = 0) noexcept;

inline constexpr lv_coord_t kInputModalMaxHeight = 620;
inline constexpr lv_coord_t kInputModalMargin = 40;
inline constexpr lv_coord_t kInputModalRowGap = 8;
inline constexpr lv_coord_t kInputModalHeaderHeight = 46;
// 제목과 키보드 사이에 둘 입력란 및 안내 영역의 전체 높이다.
inline constexpr lv_coord_t kInputModalBodyHeight = 204;

/** 전체 키보드를 사용하는 설정 화면의 공통 크기와 여백을 적용한다. */
[[nodiscard]] lv_obj_t* create_input_modal_panel(lv_obj_t* scrim, UiTheme& theme) noexcept;

/** 입력 패널의 현재 크기에 맞춰 공통 키보드 영역의 높이를 반환한다. */
[[nodiscard]] lv_coord_t input_modal_keyboard_height(lv_obj_t* panel) noexcept;

/** 입력 폼에서 편집 중인 필드의 공통 테두리를 적용한다. */
void style_input_focus(lv_obj_t* field, const UiTheme& theme, bool active) noexcept;

struct ConfirmationSpec {
  OverlayText title;
  OverlayText body;
  OverlayText cancel;
  OverlayText confirm;
  lv_event_cb_t on_cancel = nullptr;
  lv_event_cb_t on_confirm = nullptr;
  void* context = nullptr;
};

/** 화면이 소유하는 modal 위젯이다. 호출자가 화면 또는 테마를 교체하기 전에 닫는다. */
struct ConfirmationWidgets {
  lv_obj_t* scrim = nullptr;
  lv_obj_t* cancel = nullptr;
  lv_obj_t* confirm = nullptr;

  [[nodiscard]] explicit operator bool() const noexcept { return scrim != nullptr; }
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
  void dismiss() noexcept;

 private:
  static void expire(lv_timer_t* timer);
  lv_obj_t* panel_ = nullptr;
  lv_timer_t* timer_ = nullptr;
  OnExpired on_expired_ = nullptr;
  void* context_ = nullptr;
};

}  // namespace hmi::ui
