#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"

#include <algorithm>
#include <new>
#include <utility>

namespace hmi::ui {

void style_status_badge(lv_obj_t *label, const UiTheme &theme, StatusTone tone) noexcept {
  const auto &palette = theme.palette();
  const bool dark = theme.mode() == ThemeMode::kDark;
  auto ink = palette.muted;
  switch (tone) {
    case StatusTone::neutral: break;
    case StatusTone::success: ink = dark ? 0x9CE4C4 : 0x17604A; break;
    case StatusTone::attention: ink = dark ? 0xFFD695 : 0x7A4B11; break;
    case StatusTone::error: ink = dark ? palette.error : 0xA22830; break;
  }
  const auto fg = lv_color_hex(ink);
  const auto bg = lv_color_mix(fg, lv_color_hex(palette.elevated), LV_OPA_10);
  if (lv_obj_get_style_text_color(label, 0).full != fg.full)
    lv_obj_set_style_text_color(label, fg, 0);
  if (lv_obj_get_style_bg_color(label, 0).full != bg.full)
    lv_obj_set_style_bg_color(label, bg, 0);
}
namespace {

constexpr lv_coord_t kGridGap = 16;
constexpr lv_coord_t kMinimumCardWidth = 312;
constexpr lv_coord_t kNavigationDragThreshold = 10;
constexpr lv_state_t kPointerClickCancelled = LV_STATE_USER_3;

void guard_pointer_release(lv_event_t *event) noexcept {
  const auto code = lv_event_get_code(event);
  const bool click = code == LV_EVENT_CLICKED || code == LV_EVENT_SHORT_CLICKED;
  if (!click && code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED) return;
  auto *input = lv_indev_get_act();
  if (!input || lv_event_get_indev(event) != input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) return;
  auto *object = lv_event_get_current_target(event);
  if (object != lv_event_get_target(event)) return;
  if (code == LV_EVENT_PRESSED) {
    lv_obj_clear_state(object, kPointerClickCancelled);
    return;
  }
  lv_point_t position{};
  lv_indev_get_point(input, &position);
  if (!lv_obj_hit_test(object, &position)) {
    lv_obj_add_state(object, kPointerClickCancelled);
    lv_obj_clear_state(object, LV_STATE_PRESSED);
  }
  // 스위치처럼 전환 가능한 위젯은 클릭 이벤트 전에 RELEASED에서 상태가 바뀐다.
  const bool toggles = code == LV_EVENT_RELEASED && lv_obj_has_flag(object, LV_OBJ_FLAG_CHECKABLE);
  if ((click || toggles) && lv_obj_has_state(object, kPointerClickCancelled)) lv_event_stop_processing(event);
}

struct NavigationPress {
  lv_point_t origin{};
  bool dragged = false;
};

void guard_navigation_click(lv_event_t *event) noexcept {
  auto *press = static_cast<NavigationPress *>(lv_event_get_user_data(event));
  const auto code = lv_event_get_code(event);
  if (code == LV_EVENT_DELETE) {
    lv_mem_free(press);
    return;
  }
  auto *input = lv_indev_get_act();
  if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) return;

  // 화면에 목록이 다 들어가면 LVGL은 스크롤을 시작하지 않으므로 직접 탭과 드래그를 구분한다.
  if (code == LV_EVENT_PRESSED) {
    lv_indev_get_point(input, &press->origin);
    press->dragged = false;
  } else if (code == LV_EVENT_PRESSING || code == LV_EVENT_CLICKED) {
    lv_point_t point{};
    lv_indev_get_point(input, &point);
    press->dragged |= LV_ABS(point.x - press->origin.x) >= kNavigationDragThreshold ||
                      LV_ABS(point.y - press->origin.y) >= kNavigationDragThreshold;
    if (code == LV_EVENT_CLICKED && press->dragged) lv_event_stop_processing(event);
  }
}

void reflow_cards(lv_obj_t *grid) noexcept {
  const int available = lv_obj_get_content_width(grid);
  if (available <= 0) return;
  const int columns = std::clamp((available + kGridGap) / (kMinimumCardWidth + kGridGap), 1, 3);
  const auto width = static_cast<lv_coord_t>((available - kGridGap * (columns - 1)) / columns);
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(grid); ++index) {
    lv_obj_set_width(lv_obj_get_child(grid, index), width);
  }
}

void resize_card_grid(lv_event_t *event) noexcept {
  auto *grid = lv_event_get_current_target(event);
  if (lv_event_get_target(event) == grid) reflow_cards(grid);
}

void configure_overlay_text(lv_obj_t* label, const lv_font_t* font) noexcept {
  if (font) lv_obj_set_style_text_font(label, font, 0);
  configure_multiline(label, LV_PCT(100), LV_SIZE_CONTENT, 6, LV_TEXT_ALIGN_CENTER);
}

void update_overlay_text(lv_obj_t *label, OverlayText text) noexcept {
  if (!label || !text.text) return;
  if (text.font) lv_obj_set_style_text_font(label, text.font, 0);
  lv_label_set_text(label, text.text);
}

lv_obj_t* overlay_label(lv_obj_t* parent, OverlayText text, UiTheme& theme,
                        TextRole role) noexcept {
  auto* label = create_label(parent, text.text, theme, role);
  if (label) configure_overlay_text(label, text.font);
  return label;
}

lv_coord_t panel_width(lv_obj_t* screen) noexcept {
  return std::min<lv_coord_t>(520, lv_disp_get_hor_res(lv_obj_get_disp(screen)) - 32);
}

}  // namespace

void require_pointer_release_inside(lv_obj_t *object) noexcept {
  // 손가락이 다른 버튼에 들어가도 같은 터치가 그 버튼의 새 클릭이 되지 않게 한다.
  lv_obj_add_flag(object, LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_add_event_cb(object, guard_pointer_release,
      static_cast<lv_event_code_t>(LV_EVENT_ALL | LV_EVENT_PREPROCESS), nullptr);
}

lv_obj_t *create_panel(lv_obj_t *parent, UiTheme &theme, PanelRole role,
                       const PanelLayout &layout) noexcept {
  if (!parent) return nullptr;
  auto *panel = lv_obj_create(parent);
  if (!panel) return nullptr;
  lv_obj_remove_style_all(panel);
  switch (role) {
    case PanelRole::plain: theme.apply_transparent(panel); break;
    case PanelRole::screen: theme.apply_screen(panel); break;
    case PanelRole::header: theme.apply_header(panel); break;
    case PanelRole::surface: theme.apply_surface(panel); break;
    case PanelRole::card: theme.apply_card(panel); break;
    case PanelRole::status: theme.apply_status(panel); break;
    case PanelRole::list_item: theme.apply_list_item(panel); break;
    case PanelRole::tonal: theme.apply_tonal_surface(panel); break;
    case PanelRole::input: theme.apply_input(panel); break;
  }
  lv_obj_set_size(panel, layout.width, layout.height);
  lv_obj_set_style_pad_all(panel, layout.padding, 0);
  lv_obj_set_style_pad_row(panel, layout.gap, 0);
  lv_obj_set_style_pad_column(panel, layout.gap, 0);
  if (layout.scroll) {
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);
  } else {
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  }
  if (layout.flex) {
    lv_obj_set_flex_flow(panel, layout.flow);
    lv_obj_set_flex_align(panel, layout.main_align, layout.cross_align, layout.cross_align);
  }
  if (layout.grow) lv_obj_set_flex_grow(panel, layout.grow);
  return panel;
}

lv_obj_t *create_card_grid(lv_obj_t *parent, UiTheme &theme) noexcept {
  PanelLayout layout{LV_PCT(100), 0, 20, kGridGap, LV_FLEX_FLOW_ROW_WRAP};
  layout.grow = 1;
  layout.scroll = true;
  auto *grid = create_panel(parent, theme, PanelRole::surface, layout);
  if (grid) {
    lv_obj_add_event_cb(grid, resize_card_grid, LV_EVENT_SIZE_CHANGED, nullptr);
  }
  return grid;
}

lv_obj_t *create_label(lv_obj_t *parent, const char *text, UiTheme &theme,
                       TextRole role) noexcept {
  if (parent == nullptr || text == nullptr) {
    return nullptr;
  }
  lv_obj_t *label = lv_label_create(parent);
  if (label == nullptr) {
    return nullptr;
  }
  lv_label_set_text(label, text);
  theme.apply_label(label, role);
  return label;
}

namespace {

lv_obj_t *make_button(lv_obj_t *parent, const char *text, UiTheme &theme,
                      ButtonVariant variant, lv_event_cb_t callback, void *user_data,
                      lv_event_code_t event) noexcept {
  if (parent == nullptr || text == nullptr || callback == nullptr) {
    return nullptr;
  }
  lv_obj_t *button = lv_btn_create(parent);
  if (button == nullptr) {
    return nullptr;
  }
  lv_obj_remove_style_all(button);
  theme.apply_button(button, variant);
  require_pointer_release_inside(button);
  lv_obj_add_event_cb(button, callback, event, user_data);
  TextRole role = TextRole::kBody;
  switch (variant) {
    case ButtonVariant::kPrimary: role = TextRole::kInverse; break;
    case ButtonVariant::kTonal: role = TextRole::kOnTonal; break;
    case ButtonVariant::kText:
    case ButtonVariant::kIcon: role = TextRole::kAccent; break;
    case ButtonVariant::kSecondary:
    case ButtonVariant::kGhost: break;
  }
  lv_obj_t *label = create_label(button, text, theme, role);
  if (label == nullptr) {
    lv_obj_del(button);
    return nullptr;
  }
  lv_obj_center(label);
  return button;
}

}  // namespace

lv_obj_t *create_button(lv_obj_t *parent, const char *text, UiTheme &theme,
                        ButtonVariant variant, lv_event_cb_t callback,
                        void *user_data, lv_event_code_t event) noexcept {
  return create_action(parent, theme, {text}, variant, callback, user_data,
                       LV_SIZE_CONTENT, kTouchTarget, event).button;
}

lv_obj_t *create_label(lv_obj_t *parent, UiTheme &theme, OverlayText text, TextRole role) noexcept {
  auto *label = create_label(parent, text.text, theme, role);
  if (label && text.font) lv_obj_set_style_text_font(label, text.font, 0);
  return label;
}

ActionButton create_action(lv_obj_t *parent, UiTheme &theme, OverlayText text,
    ButtonVariant variant, lv_event_cb_t callback, void *context,
    lv_coord_t width, lv_coord_t height, lv_event_code_t event) noexcept {
  auto *button = make_button(parent, text.text, theme, variant, callback, context, event);
  if (!button) return {};
  auto *caption = lv_obj_get_child(button, 0);
  lv_obj_set_size(button, width, height);
  lv_obj_set_style_pad_hor(button, variant == ButtonVariant::kIcon ? 0 : 14, 0);
  lv_obj_set_style_min_width(button, kTouchTarget, 0);
  lv_obj_set_style_min_height(button, kTouchTarget, 0);
  if (text.font) lv_obj_set_style_text_font(caption, text.font, 0);
  return {button, caption};
}

lv_obj_t *create_segmented_group(lv_obj_t *parent, UiTheme &theme) noexcept {
  if (!parent) return nullptr;
  auto *group = lv_obj_create(parent);
  if (!group) return nullptr;
  lv_obj_remove_style_all(group);
  theme.apply_card(group);
  lv_obj_set_size(group, LV_SIZE_CONTENT, kTouchTarget + 6);
  lv_obj_set_style_max_width(group, LV_PCT(100), 0);
  lv_obj_set_style_pad_all(group, 2, 0);
  lv_obj_set_style_pad_column(group, 2, 0);
  lv_obj_set_flex_flow(group, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(group, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(group, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(group, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(group, LV_DIR_HOR);
  lv_obj_set_scrollbar_mode(group, LV_SCROLLBAR_MODE_OFF);
  return group;
}

ActionButton create_segment(lv_obj_t *group, UiTheme &theme, OverlayText text,
    bool selected, lv_event_cb_t on_select, void *context) noexcept {
  const auto action = create_action(group, theme, text, selected ? ButtonVariant::kTonal : ButtonVariant::kText,
                                    on_select, context);
  if (action && selected) lv_obj_add_state(action.button, LV_STATE_CHECKED);
  return action;
}

lv_obj_t *create_slider(lv_obj_t *parent, UiTheme &theme, std::int32_t minimum,
                        std::int32_t maximum) noexcept {
  if (!parent || minimum >= maximum) return nullptr;
  auto *slider = lv_slider_create(parent);
  if (!slider) return nullptr;
  constexpr lv_coord_t track_height = 12;
  theme.apply_slider(slider);
  lv_obj_set_height(slider, track_height);
  lv_obj_set_ext_click_area(slider, (kTouchTarget - track_height) / 2);
  lv_slider_set_range(slider, minimum, maximum);
  return slider;
}

lv_obj_t *create_spinner(lv_obj_t *parent, UiTheme &theme, lv_coord_t size,
                         std::uint16_t arc_length) noexcept {
  if (!parent || size <= 0) return nullptr;
  auto *spinner = lv_spinner_create(parent, 900, arc_length);
  if (!spinner) return nullptr;
  lv_obj_set_size(spinner, size, size);
  theme.apply_spinner(spinner);
  return spinner;
}

lv_obj_t *create_meter(lv_obj_t *parent, UiTheme &theme, std::int32_t maximum) noexcept {
  if (!parent || maximum <= 0) return nullptr;
  auto *meter = lv_bar_create(parent);
  if (!meter) return nullptr;
  theme.apply_meter(meter);
  lv_obj_set_size(meter, LV_PCT(100), 14);
  lv_bar_set_range(meter, 0, maximum);
  return meter;
}

lv_obj_t *create_input_field(lv_obj_t *parent, UiTheme &theme,
                             std::uint32_t maximum_length, const char *accepted_chars) noexcept {
  if (!parent || maximum_length == 0) return nullptr;
  auto *field = lv_textarea_create(parent);
  if (!field) return nullptr;
  theme.apply_input(field);
  theme.apply_label(field, TextRole::kBody);
  lv_textarea_set_one_line(field, true);
  lv_textarea_set_max_length(field, maximum_length);
  lv_textarea_set_accepted_chars(field, accepted_chars);
  lv_textarea_set_text_selection(field, true);
  lv_obj_set_size(field, LV_PCT(100), kTouchTarget);
  lv_obj_set_style_pad_ver(field, 10, 0);
  return field;
}

lv_obj_t *create_paragraph(lv_obj_t *parent, UiTheme &theme, TextRole role,
                           lv_coord_t line_space) noexcept {
  auto *paragraph = create_label(parent, "", theme, role);
  configure_multiline(paragraph, LV_PCT(100), LV_SIZE_CONTENT, line_space);
  return paragraph;
}

TopicRow create_topic_row(lv_obj_t *parent, UiTheme &theme, lv_event_cb_t on_select,
                          void *context) noexcept {
  auto *row = create_navigation_row(parent, theme, LV_SYMBOL_LIST, on_select, context);
  if (!row) return {};
  return {lv_obj_get_child(row, 0), lv_obj_get_child(row, 1)};
}

lv_obj_t *create_readout(lv_obj_t *parent, UiTheme &theme, OverlayText title,
                          OverlayText initial_value) noexcept {
  auto *group = create_panel(parent, theme, PanelRole::surface, {LV_PCT(100), LV_SIZE_CONTENT, 8, 3});
  if (!group) return nullptr;
  auto *heading = create_label(group, title.text, theme, TextRole::kMuted);
  auto *value = create_label(group, initial_value.text, theme, TextRole::kBody);
  if (!heading || !value) {
    lv_obj_del(group);
    return nullptr;
  }
  update_overlay_text(heading, title);
  update_overlay_text(value, initial_value);
  configure_multiline(value, LV_PCT(100), LV_SIZE_CONTENT, 5);
  return value;
}

lv_obj_t *create_navigation_card(lv_obj_t *grid, UiTheme &theme,
    lv_event_cb_t on_select, void *context) noexcept {
  if (!grid || !on_select) return nullptr;
  auto *card = lv_btn_create(grid);
  if (!card) return nullptr;
  lv_obj_remove_style_all(card);
  theme.apply_card(card);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_set_style_min_height(card, 172, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(card, 20, 0);
  lv_obj_set_style_pad_row(card, 12, 0);
  lv_obj_add_flag(card, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  require_pointer_release_inside(card);
  lv_obj_add_event_cb(card, on_select, LV_EVENT_CLICKED, context);

  auto *title = create_label(card, "", theme, TextRole::kTitle);
  auto *description = create_label(card, "", theme, TextRole::kMuted);
  auto *arrow = create_label(card, LV_SYMBOL_RIGHT, theme, TextRole::kAccent);
  if (!title || !description || !arrow) {
    lv_obj_del(card);
    return nullptr;
  }
  configure_multiline(title, lv_pct(100), LV_SIZE_CONTENT, 5);
  configure_multiline(description, lv_pct(100), LV_SIZE_CONTENT, 5);
  lv_obj_set_style_min_height(description, 50, 0);
  lv_obj_set_style_text_font(arrow, &lv_font_montserrat_24, 0);
  lv_obj_set_width(arrow, lv_pct(100));
  lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);
  reflow_cards(grid);
  return card;
}

void set_navigation_card_text(lv_obj_t *card, OverlayText title, OverlayText description) noexcept {
  update_overlay_text(lv_obj_get_child(card, 0), title);
  update_overlay_text(lv_obj_get_child(card, 1), description);
}

lv_obj_t *create_section_heading(lv_obj_t *parent, UiTheme &theme, const char *symbol) noexcept {
  auto *band = create_panel(parent, theme, PanelRole::tonal,
      {lv_pct(100), 56, 12, 14, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  auto *icon = create_label(band, symbol, theme, TextRole::kOnTonal);
  auto *heading = create_label(band, "", theme, TextRole::kOnTonal);
  if (!icon || !heading) {
    if (band) lv_obj_del(band);
    return nullptr;
  }
  lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
  configure_multiline(heading, 0, LV_SIZE_CONTENT, 5);
  lv_obj_set_flex_grow(heading, 1);
  return heading;
}

lv_obj_t *create_navigation_row(lv_obj_t *parent, UiTheme &theme, const char *symbol,
                                  lv_event_cb_t on_select, void *context) noexcept {
  if (!parent || !on_select) return nullptr;
  auto *row = lv_btn_create(parent);
  if (!row) return nullptr;
  lv_obj_remove_style_all(row);
  theme.apply_card(row);
  lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_min_height(row, 72, 0);
  lv_obj_set_style_pad_left(row, 66, 0);
  lv_obj_set_style_pad_right(row, 42, 0);
  lv_obj_set_style_pad_ver(row, 8, 0);
  lv_obj_set_style_pad_row(row, 2, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

  auto *title = create_label(row, "", theme, TextRole::kTitle);
  auto *description = create_label(row, "", theme, TextRole::kMuted);
  auto *arrow = create_label(row, LV_SYMBOL_RIGHT, theme, TextRole::kAccent);
  auto *avatar = create_panel(row, theme, PanelRole::tonal,
      {42, 42, 0, 0, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER});
  auto *icon = create_label(avatar, symbol, theme, TextRole::kOnTonal);
  if (!title || !description || !arrow || !icon) {
    lv_obj_del(row);
    return nullptr;
  }

  configure_multiline(title, lv_pct(100), LV_SIZE_CONTENT, 5);
  configure_multiline(description, lv_pct(100), LV_SIZE_CONTENT, 5);
  // 아이콘은 좌우 여백에 배치하고 행 높이는 제목과 설명에 맞춘다.
  lv_obj_add_flag(arrow, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_add_flag(avatar, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, 26, 0);
  lv_obj_align(avatar, LV_ALIGN_LEFT_MID, -54, 0);
  auto *storage = lv_mem_alloc(sizeof(NavigationPress));
  if (!storage) {
    lv_obj_del(row);
    return nullptr;
  }
  auto *press = new (storage) NavigationPress{};
  require_pointer_release_inside(row);
  lv_obj_add_event_cb(row, guard_navigation_click, LV_EVENT_ALL, press);
  lv_obj_add_event_cb(row, on_select, LV_EVENT_CLICKED, context);
  return row;
}

void set_navigation_row_text(lv_obj_t *row, OverlayText title, OverlayText description) noexcept {
  update_overlay_text(lv_obj_get_child(row, 0), title);
  update_overlay_text(lv_obj_get_child(row, 1), description);
}

lv_obj_t *create_selection_mark(lv_obj_t *parent, UiTheme &theme) noexcept {
  auto *mark = create_label(parent, "", theme, TextRole::kAccent);
  if (mark) lv_obj_set_width(mark, 18);
  return mark;
}

void set_selection_mark(lv_obj_t *mark, bool selected) noexcept {
  if (mark) lv_label_set_text_static(mark, selected ? LV_SYMBOL_OK : "");
}

void configure_multiline(lv_obj_t *label, lv_coord_t width, lv_coord_t height,
                         lv_coord_t line_space, lv_text_align_t align) noexcept {
  if (label == nullptr) {
    return;
  }
  lv_obj_set_size(label, width, height);
  lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(label, line_space, 0);
  lv_obj_set_style_text_align(label, align, 0);
}

void ConfirmationWidgets::close() noexcept {
  auto* layer = scrim;
  *this = {};
  if (layer) lv_obj_del(layer);
}

void ConfirmationWidgets::set_text(OverlayText heading, OverlayText message,
                                   OverlayText decline, OverlayText accept) noexcept {
  update_overlay_text(title, heading);
  update_overlay_text(body, message);
  if (cancel) update_overlay_text(lv_obj_get_child(cancel, 0), decline);
  if (confirm) update_overlay_text(lv_obj_get_child(confirm, 0), accept);
}

lv_obj_t* create_modal_scrim(lv_obj_t* anchor, UiTheme& theme) noexcept {
  if (!anchor) return nullptr;
  auto* screen = lv_obj_get_screen(anchor);
  auto* scrim = lv_obj_create(screen);
  if (!scrim) return nullptr;
  // 화면에 직접 붙여 page의 padding과 flex가 입력 차단 영역에 영향을 주지 않게 한다.
  lv_obj_remove_style_all(scrim);
  theme.apply_scrim(scrim);
  lv_obj_add_flag(scrim, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(scrim, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_size(scrim, lv_disp_get_hor_res(lv_obj_get_disp(screen)),
                  lv_disp_get_ver_res(lv_obj_get_disp(screen)));
  lv_obj_center(scrim);
  return scrim;
}

lv_obj_t* create_modal_panel(lv_obj_t* scrim, UiTheme& theme,
                            lv_coord_t maximum_width, lv_coord_t height) noexcept {
  if (!scrim) return nullptr;
  const auto width = std::min<lv_coord_t>(maximum_width, lv_disp_get_hor_res(lv_obj_get_disp(scrim)) - 32);
  if (width <= 0) return nullptr;
  auto* panel = lv_obj_create(scrim);
  if (!panel) return nullptr;
  theme.apply_dialog(panel);
  lv_obj_set_size(panel, width, height);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_center(panel);
  return panel;
}

ProgressPanelWidgets create_progress_panel(lv_obj_t* scrim, UiTheme& theme,
                                           lv_coord_t footer_height) noexcept {
  auto* panel = create_modal_panel(scrim, theme, 420, LV_SIZE_CONTENT);
  if (!panel) return {};
  lv_obj_set_style_pad_all(panel, 20, 0);
  lv_obj_set_style_pad_row(panel, 16, 0);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  auto* spinner = create_spinner(panel, theme, 58);
  auto* message = create_label(panel, "", theme, TextRole::kBody);
  auto* footer = footer_height > 0
      ? create_panel(panel, theme, PanelRole::plain,
          {lv_pct(100), footer_height, 0, 8, LV_FLEX_FLOW_ROW,
           LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER})
      : nullptr;
  if (!spinner || !message || (footer_height > 0 && !footer)) {
    lv_obj_del(panel);
    return {};
  }
  configure_multiline(message, LV_PCT(100), LV_SIZE_CONTENT, 5, LV_TEXT_ALIGN_CENTER);
  return {panel, spinner, message, footer};
}

lv_obj_t* create_input_modal_panel(lv_obj_t* scrim, UiTheme& theme) noexcept {
  if (!scrim) return nullptr;
  auto* display = lv_obj_get_disp(scrim);
  const auto width = std::min<lv_coord_t>(960, lv_disp_get_hor_res(display) - kInputModalMargin);
  const auto height = std::min<lv_coord_t>(kInputModalMaxHeight, lv_disp_get_ver_res(display) - kInputModalMargin);
  auto* panel = create_modal_panel(scrim, theme, width, height);
  if (panel) {
    theme.apply_input_dialog(panel);
    lv_obj_set_style_pad_all(panel, 18, 0);
    lv_obj_set_style_pad_row(panel, kInputModalRowGap, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  }
  return panel;
}

lv_coord_t input_modal_keyboard_height(lv_obj_t* panel) noexcept {
  lv_obj_update_layout(panel);
  return lv_obj_get_content_height(panel) - kInputModalHeaderHeight -
      kInputModalBodyHeight - 2 * kInputModalRowGap;
}

void style_input_focus(lv_obj_t* field, const UiTheme&, bool active) noexcept {
  if (active) lv_obj_add_state(field, LV_STATE_USER_1);
  else lv_obj_clear_state(field, LV_STATE_USER_1);
}

void set_input_invalid(lv_obj_t* field, bool invalid) noexcept {
  if (invalid) lv_obj_add_state(field, LV_STATE_USER_2);
  else lv_obj_clear_state(field, LV_STATE_USER_2);
}

ConfirmationWidgets show_confirmation(lv_obj_t* anchor, UiTheme& theme,
                                       const ConfirmationSpec& spec) noexcept {
  if (!anchor || !spec.title.text || !spec.confirm.text || !spec.on_confirm ||
      (spec.cancel.text && !spec.on_cancel)) return {};
  ConfirmationWidgets widgets;
  widgets.scrim = create_modal_scrim(anchor, theme);
  if (!widgets.scrim) return {};

  auto* panel = create_modal_panel(widgets.scrim, theme, 520, LV_SIZE_CONTENT);
  if (!panel) {
    widgets.close();
    return {};
  }
  lv_obj_set_style_pad_all(panel, 24, 0);
  lv_obj_set_style_pad_row(panel, 16, 0);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  widgets.title = overlay_label(panel, spec.title, theme, TextRole::kTitle);
  if (spec.body.text) widgets.body = overlay_label(panel, spec.body, theme, TextRole::kMuted);
  if (!widgets.title || (spec.body.text && !widgets.body)) {
    widgets.close();
    return {};
  }
  lv_obj_set_style_text_align(widgets.title, LV_TEXT_ALIGN_LEFT, 0);
  if (widgets.body) lv_obj_set_style_text_align(widgets.body, LV_TEXT_ALIGN_LEFT, 0);

  auto* actions = create_panel(panel, theme, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW_WRAP, LV_FLEX_ALIGN_END});
  if (!actions) {
    widgets.close();
    return {};
  }
  if (spec.cancel.text) {
    widgets.cancel = create_action(actions, theme, spec.cancel, ButtonVariant::kText,
                                   spec.on_cancel, spec.context, LV_SIZE_CONTENT,
                                   kTouchTarget, LV_EVENT_ALL).button;
  }
  const auto confirm = create_action(actions, theme, spec.confirm,
      spec.destructive ? ButtonVariant::kText : ButtonVariant::kPrimary, spec.on_confirm,
      spec.context, LV_SIZE_CONTENT, kTouchTarget, LV_EVENT_ALL);
  widgets.confirm = confirm.button;
  if (confirm && spec.destructive) theme.apply_label(confirm.caption, TextRole::kError);
  if (!widgets.confirm || (spec.cancel.text && !widgets.cancel)) widgets.close();
  return widgets;
}

bool Toast::show(lv_obj_t* anchor, UiTheme& theme, OverlayText message,
                 std::uint32_t duration_ms, OnExpired on_expired, void* context) noexcept {
  dismiss();
  if (!anchor || !message.text || duration_ms == 0U) return false;
  auto* screen = lv_obj_get_screen(anchor);
  if (panel_width(screen) <= 0) return false;
  panel_ = lv_obj_create(screen);
  if (!panel_) return false;
  theme.apply_toast(panel_);
  lv_obj_add_flag(panel_, LV_OBJ_FLAG_FLOATING);
  lv_obj_clear_flag(panel_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(panel_, panel_width(screen), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(panel_, 20, 0);
  lv_obj_set_style_pad_ver(panel_, 15, 0);
  lv_obj_align(panel_, LV_ALIGN_BOTTOM_MID, 0, -18);
  auto* text = overlay_label(panel_, message, theme, TextRole::kOnSnackbar);
  if (text) {
    lv_obj_center(text);
    timer_ = lv_timer_create(expire, duration_ms, this);
  }
  if (!timer_) {
    dismiss();
    return false;
  }
  on_expired_ = on_expired;
  context_ = context;
  return true;
}

void Toast::dismiss() noexcept {
  if (timer_) lv_timer_del(std::exchange(timer_, nullptr));
  if (panel_) lv_obj_del(std::exchange(panel_, nullptr));
  on_expired_ = nullptr;
  context_ = nullptr;
}

void Toast::set_text(OverlayText message) noexcept {
  if (panel_) update_overlay_text(lv_obj_get_child(panel_, 0), message);
}

void Toast::expire(lv_timer_t* timer) {
  auto& toast = *static_cast<Toast*>(timer->user_data);
  const auto callback = toast.on_expired_;
  auto* context = toast.context_;
  toast.dismiss();
  if (callback) callback(context);
}

}  // namespace hmi::ui
