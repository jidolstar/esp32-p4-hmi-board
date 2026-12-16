#include "display_audio_page.hpp"

#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::settings::LevelSettingsResult;
using hmi::ui::ButtonVariant;
using hmi::ui::TextRole;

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
  using namespace hmi::ui;
  PanelLayout layout{lv_pct(100), lv_pct(100), 20, 14};
  layout.scroll = true;
  root_ = create_panel(parent, *theme_, PanelRole::surface, layout);
  description_ = create_label(root_, "", *theme_, TextRole::kMuted);
  if (!description_ || !mount_control(brightness_) || !mount_control(volume_)) return false;
  configure_multiline(description_, lv_pct(100), LV_SIZE_CONTENT, 5);

  auto *footer = create_panel(root_, *theme_, PanelRole::plain,
      {lv_pct(100), LV_SIZE_CONTENT, 0, 16, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  preview_ = create_action(footer, *theme_, {""}, ButtonVariant::kPrimary, on_preview, this, 180).button;
  status_ = create_label(footer, "", *theme_, TextRole::kMuted);
  if (!preview_ || !status_) return false;
  lv_obj_set_flex_grow(status_, 1);
  if (!levels_ || !levels_->ready()) {
    status_id_ = TextId::display_audio_status_unavailable;
  } else if (levels_->brightness_pending() || levels_->volume_pending()) {
    status_id_ = TextId::display_audio_status_apply_failed;
  }
  set_locale(context.locale);
  return true;
}

bool DisplayAudioPage::mount_control(Control &control) {
  using namespace hmi::ui;
  auto *card = create_panel(root_, *theme_, PanelRole::card, {lv_pct(100), LV_SIZE_CONTENT, 18, 8});
  control.title = create_label(card, "", *theme_, TextRole::kTitle);
  control.description = create_label(card, "", *theme_, TextRole::kMuted);
  auto *row = create_panel(card, *theme_, PanelRole::plain,
      {lv_pct(100), 52, 0, 22, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  control.minus = create_action(row, *theme_, {""}, ButtonVariant::kSecondary, on_adjust, &control, 56).button;
  control.slider = create_slider(row, *theme_, control.volume ? 0 : 1, 10);
  control.plus = create_action(row, *theme_, {""}, ButtonVariant::kSecondary, on_adjust, &control, 56).button;
  control.value = create_label(row, "", *theme_, TextRole::kTitle);
  if (!control.title || !control.description || !control.minus || !control.slider ||
      !control.plus || !control.value) return false;
  configure_multiline(control.description, lv_pct(100), LV_SIZE_CONTENT, 5);
  lv_obj_set_flex_grow(control.slider, 1);
  lv_obj_set_width(control.value, 130);
  lv_obj_set_style_text_align(control.value, LV_TEXT_ALIGN_RIGHT, 0);
  // 값은 드래그 중에 표시하고, 놓을 때만 저장 포트를 호출한다.
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_VALUE_CHANGED, &control);
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_RELEASED, &control);
  lv_obj_add_event_cb(control.slider, on_adjust, LV_EVENT_PRESS_LOST, &control);
  return true;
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

void DisplayAudioPage::render(Control &control, int level) {
  lv_slider_set_value(control.slider, level, LV_ANIM_OFF);
  const auto id = control.volume ? TextId::display_audio_volume_value : TextId::display_audio_brightness_value;
  suite_text::format_label(control.value, locale_, id, hmi::i18n::FormatArgument::number("level", level));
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
