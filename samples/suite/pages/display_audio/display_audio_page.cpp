#include "display_audio_page.hpp"

#include "hmi/i18n/format.hpp"
#include "hmi/ui/theme.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::settings::LevelSettingsResult;
using hmi::ui::ButtonVariant;
using hmi::ui::TextRole;

lv_obj_t *button(lv_obj_t *parent, hmi::ui::UiTheme &theme, int width,
                 ButtonVariant variant = ButtonVariant::kSecondary) {
  auto *object = lv_btn_create(parent);
  lv_obj_remove_style_all(object);
  theme.apply_button(object, variant);
  lv_obj_set_size(object, width, 48);
  lv_obj_set_style_opa(object, LV_OPA_50, LV_STATE_DISABLED);
  auto *label = lv_label_create(object);
  theme.apply_label(label, variant == ButtonVariant::kPrimary ? TextRole::kInverse : TextRole::kTitle);
  lv_obj_center(label);
  return object;
}

void set_enabled(lv_obj_t *object, bool enabled) {
  if (enabled) {
    lv_obj_clear_state(object, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(object, LV_STATE_DISABLED);
  }
}

}  // namespace

DisplayAudioPage::~DisplayAudioPage() {
  if (levels_) {
    levels_->stop_preview();
  }
  if (root_) {
    lv_obj_del(root_);
  }
}

bool DisplayAudioPage::mount(lv_obj_t *parent, const PageContext &context) {
  levels_ = context.levels;
  theme_ = context.theme;
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  theme_->apply_surface(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  lv_obj_set_style_pad_all(root_, 20, 0);
  lv_obj_set_style_pad_row(root_, 14, 0);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(root_, LV_DIR_VER);

  description_ = lv_label_create(root_);
  theme_->apply_label(description_, TextRole::kMuted);
  lv_obj_set_width(description_, lv_pct(100));
  mount_control(brightness_);
  mount_control(volume_);

  auto *footer = lv_obj_create(root_);
  lv_obj_remove_style_all(footer);
  lv_obj_set_size(footer, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_column(footer, 16, 0);
  lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  preview_ = button(footer, *theme_, 180, ButtonVariant::kPrimary);
  lv_obj_add_event_cb(preview_, on_preview, LV_EVENT_CLICKED, this);
  status_ = lv_label_create(footer);
  theme_->apply_label(status_, TextRole::kMuted);
  lv_obj_set_flex_grow(status_, 1);
  if (!levels_ || !levels_->ready()) {
    status_id_ = TextId::display_audio_status_unavailable;
  } else if (levels_->brightness_pending() || levels_->volume_pending()) {
    status_id_ = TextId::display_audio_status_apply_failed;
  }
  set_locale(context.locale);
  theme_changed();
  return true;
}

void DisplayAudioPage::mount_control(Control &control) {
  auto *card = lv_obj_create(root_);
  lv_obj_remove_style_all(card);
  theme_->apply_card(card);
  lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(card, 18, 0);
  lv_obj_set_style_pad_row(card, 8, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  control.title = lv_label_create(card);
  theme_->apply_label(control.title, TextRole::kTitle);
  control.description = lv_label_create(card);
  theme_->apply_label(control.description, TextRole::kMuted);
  lv_obj_set_width(control.description, lv_pct(100));

  auto *row = lv_obj_create(card);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), 52);
  lv_obj_set_style_pad_column(row, 22, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  control.minus = button(row, *theme_, 56);
  control.slider = lv_slider_create(row);
  lv_obj_set_height(control.slider, 12);
  lv_obj_set_flex_grow(control.slider, 1);
  // LVGL 8.4의 고급 히트 테스트는 레일 대신 손잡이와 그 주변 여유 영역을 검사한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/widgets/lv_slider.c#L110-L128
  lv_obj_add_flag(control.slider, LV_OBJ_FLAG_ADV_HITTEST);
  lv_obj_set_ext_click_area(control.slider, 8);
  lv_slider_set_range(control.slider, control.volume ? 0 : 1, 10);
  control.plus = button(row, *theme_, 56);
  control.value = lv_label_create(row);
  theme_->apply_label(control.value, TextRole::kTitle);
  lv_obj_set_width(control.value, 130);
  lv_obj_set_style_text_align(control.value, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_add_event_cb(control.minus, on_adjust, LV_EVENT_CLICKED, &control);
  lv_obj_add_event_cb(control.plus, on_adjust, LV_EVENT_CLICKED, &control);
  // 드래그 중 표시값을 갱신하고 놓을 때만 NVS에 기록한다.
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_VALUE_CHANGED, &control);
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_RELEASED, &control);
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_PRESS_LOST, &control);
}

void DisplayAudioPage::set_locale(hmi::i18n::Locale locale) {
  locale_ = locale;
  suite_text::label(description_, locale, TextId::page_display_audio_description);
  suite_text::label(brightness_.title, locale, TextId::display_audio_brightness_title);
  suite_text::label(brightness_.description, locale, TextId::display_audio_brightness_description);
  suite_text::label(volume_.title, locale, TextId::display_audio_volume_title);
  suite_text::label(volume_.description, locale, TextId::display_audio_volume_description);
  for (auto *control : {&brightness_, &volume_}) {
    suite_text::label(lv_obj_get_child(control->minus, 0), locale, TextId::display_audio_action_decrease);
    suite_text::label(lv_obj_get_child(control->plus, 0), locale, TextId::display_audio_action_increase);
    render(*control, control->volume ? (levels_ ? levels_->volume() : 10)
                                    : (levels_ ? levels_->brightness() : 10));
  }
  suite_text::label(lv_obj_get_child(preview_, 0), locale, TextId::display_audio_action_play);
  suite_text::label(status_, locale, status_id_);
}

void DisplayAudioPage::theme_changed() {
  const auto &palette = theme_->palette();
  for (auto *control : {&brightness_, &volume_}) {
    lv_obj_set_style_bg_color(control->slider, lv_color_hex(palette.border), LV_PART_MAIN);
    lv_obj_set_style_bg_color(control->slider, lv_color_hex(palette.primary), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(control->slider, lv_color_hex(palette.accent), LV_PART_KNOB);
    lv_obj_set_style_pad_all(control->slider, 9, LV_PART_KNOB);
  }
}

void DisplayAudioPage::render(Control &control, int level) {
  lv_slider_set_value(control.slider, level, LV_ANIM_OFF);
  const auto id = control.volume ? TextId::display_audio_volume_value : TextId::display_audio_brightness_value;
  const auto argument = hmi::i18n::FormatArgument::number("level", level);
  char text[32]{};
  if (hmi::i18n::format_to(generated::text(locale_, id), &argument, 1, text, sizeof(text)).status ==
      hmi::i18n::FormatStatus::ok) {
    lv_obj_set_style_text_font(control.value, generated::fixed_font(generated::typography(id)), 0);
    lv_label_set_text(control.value, text);
  }
  const bool ready = levels_ && levels_->ready();
  set_enabled(control.slider, ready);
  set_enabled(control.minus, ready && level > (control.volume ? 0 : 1));
  set_enabled(control.plus, ready && level < 10);
  if (control.volume) {
    set_enabled(preview_, ready && level != 0);
  }
}

void DisplayAudioPage::on_adjust(lv_event_t *event) {
  auto &control = *static_cast<Control *>(lv_event_get_user_data(event));
  auto &page = *control.page;
  if (!page.levels_ || !page.levels_->ready()) {
    return;
  }
  const auto *target = lv_event_get_target(event);
  const int confirmed = control.volume ? page.levels_->volume() : page.levels_->brightness();
  if (lv_event_get_code(event) == LV_EVENT_PRESS_LOST) {
    page.render(control, confirmed);
    return;
  }
  const int level = target == control.slider ? lv_slider_get_value(control.slider)
                                           : confirmed + (target == control.minus ? -1 : 1);
  if (lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED) {
    page.render(control, level);
    return;
  }
  const auto result = control.volume ? page.levels_->set_volume(level) : page.levels_->set_brightness(level);
  page.render(control, control.volume ? page.levels_->volume() : page.levels_->brightness());
  page.update_status(result);
}

void DisplayAudioPage::on_preview(lv_event_t *event) {
  auto &page = *static_cast<DisplayAudioPage *>(lv_event_get_user_data(event));
  const auto result = page.levels_->play_preview();
  if (result == LevelSettingsResult::ok) {
    page.status_id_ = TextId::display_audio_status_preview_playing;
    suite_text::label(page.status_, page.locale_, page.status_id_);
  } else {
    page.update_status(result);
  }
}

void DisplayAudioPage::update_status(LevelSettingsResult result) {
  switch (result) {
    case LevelSettingsResult::ok: status_id_ = TextId::display_audio_status_saved; break;
    case LevelSettingsResult::apply_failed: status_id_ = TextId::display_audio_status_apply_failed; break;
    case LevelSettingsResult::save_failed: status_id_ = TextId::display_audio_status_save_failed; break;
    case LevelSettingsResult::preview_unavailable: status_id_ = TextId::display_audio_status_preview_unavailable; break;
    case LevelSettingsResult::unavailable: status_id_ = TextId::display_audio_status_unavailable; break;
    case LevelSettingsResult::invalid:
    case LevelSettingsResult::unchanged: return;
  }
  suite_text::label(status_, locale_, status_id_);
}

}  // namespace hmi::samples::suite
