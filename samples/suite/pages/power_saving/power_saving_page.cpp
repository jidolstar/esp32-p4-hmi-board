#include "pages/power_saving/power_saving_page.hpp"

#include <array>

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"
#include "pages/power_saving/power_saving_view.hpp"

namespace hmi::samples::suite {
namespace {

using TextId = generated::TextId;

constexpr std::uint32_t kRefreshPeriodMs = 250U;
constexpr lv_coord_t kSummaryWidth = 380;
constexpr lv_coord_t kValueWidth = 120;
constexpr lv_coord_t kStepButtonWidth = 64;

using namespace hmi::ui;

void set_control_enabled(lv_obj_t* control, const bool enabled) noexcept {
  if (control == nullptr) {
    return;
  }
  if (enabled) {
    lv_obj_clear_state(control, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(control, LV_STATE_DISABLED);
  }
}

}  // namespace

PowerSavingPage::~PowerSavingPage() { destroy(); }

bool PowerSavingPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (parent == nullptr || root_ != nullptr || context.theme == nullptr ||
      !context.theme->initialized()) {
    return false;
  }
  context_ = context;
  root_ = create_panel(parent, *context_.theme, PanelRole::plain, {LV_PCT(100), LV_PCT(100)});
  if (!root_) return false;
  if (!create_body(root_) || !create_footer(root_)) {
    destroy();
    return false;
  }
  timer_ = lv_timer_create(&PowerSavingPage::handle_timer, kRefreshPeriodMs, this);
  if (timer_ == nullptr) {
    destroy();
    return false;
  }
  refresh(true, true);
  return true;
}

lv_obj_t* PowerSavingPage::create_text(lv_obj_t* parent, const TextId id,
                                       const hmi::ui::TextRole role) noexcept {
  auto* label = hmi::ui::create_label(parent, *context_.theme, suite_text::resolve(context_.locale, id), role);
  if (captions_.add(label, id)) return label;
  if (label) lv_obj_del(label);
  return nullptr;
}

lv_obj_t* PowerSavingPage::create_button(
    lv_obj_t* parent, const TextId id,
    const hmi::ui::ButtonVariant variant, bool persistent) noexcept {
  const auto action = create_action(parent, *context_.theme, suite_text::resolve(context_.locale, id),
      variant, &PowerSavingPage::handle_event, this, LV_SIZE_CONTENT, kTouchTarget,
      LV_EVENT_SHORT_CLICKED);
  if (!action || !persistent || captions_.add(action.caption, id)) return action.button;
  lv_obj_del(action.button);
  return nullptr;
}

void PowerSavingPage::set_locale(hmi::i18n::Locale locale) {
  if (!root_) return;
  context_.locale = locale;
  captions_.refresh(locale);
  for (const auto* toggle : {&enable_, &wifi_off_, &mcu_sleep_}) {
    if (toggle->on) set_catalog_text(lv_obj_get_child(toggle->on, 0), TextId::power_saving_enabled_on);
    if (toggle->off) set_catalog_text(lv_obj_get_child(toggle->off, 0), TextId::power_saving_enabled_off);
  }
  refresh(true, true);
}

lv_obj_t* PowerSavingPage::create_group(lv_obj_t* parent, const TextId title) noexcept {
  auto* value = create_readout(parent, *context_.theme, suite_text::resolve(context_.locale, title),
                        suite_text::resolve(context_.locale, TextId::power_saving_state_awake));
  if (!value) return nullptr;
  auto* group = lv_obj_get_parent(value);
  if (captions_.add(lv_obj_get_child(group, 0), title)) return value;
  lv_obj_del(group);
  return nullptr;
}

lv_obj_t* PowerSavingPage::create_row(lv_obj_t* parent, const TextId title) noexcept {
  auto* row = create_panel(parent, *context_.theme, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 10, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  if (!row) return nullptr;
  lv_obj_t* label = create_text(row, title, hmi::ui::TextRole::kBody);
  if (label == nullptr) {
    return nullptr;
  }
  // 제목이 남는 폭을 차지해 조작 버튼을 오른쪽 끝에 모은다.
  lv_obj_set_flex_grow(label, 1);
  lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
  return row;
}

bool PowerSavingPage::create_step_row(lv_obj_t* parent, const TextId title,
                                      StepRow& row) noexcept {
  lv_obj_t* container = create_row(parent, title);
  if (container == nullptr) {
    return false;
  }
  row.decrease = create_button(container, TextId::power_saving_action_decrease,
                               hmi::ui::ButtonVariant::kSecondary);
  row.value = create_text(container, TextId::power_saving_duration_minutes,
                          hmi::ui::TextRole::kAccent);
  row.increase = create_button(container, TextId::power_saving_action_increase,
                               hmi::ui::ButtonVariant::kSecondary);
  if (row.decrease == nullptr || row.value == nullptr || row.increase == nullptr) {
    return false;
  }
  lv_obj_set_width(row.decrease, kStepButtonWidth);
  lv_obj_set_width(row.increase, kStepButtonWidth);
  lv_obj_set_width(row.value, kValueWidth);
  lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_CENTER, 0);
  return true;
}

bool PowerSavingPage::create_body(lv_obj_t* parent) noexcept {
  PanelLayout layout{LV_PCT(100), 0, 0, 12, LV_FLEX_FLOW_ROW};
  layout.grow = 1;
  auto* body = create_panel(parent, *context_.theme, PanelRole::plain, layout);
  return body && create_summary(body) && create_settings(body);
}

bool PowerSavingPage::create_summary(lv_obj_t* parent) noexcept {
  PanelLayout layout{kSummaryWidth, LV_PCT(100), 10, 8};
  layout.scroll = true;
  auto* summary = create_panel(parent, *context_.theme, PanelRole::card, layout);
  if (!summary) return false;

  state_label_ = create_group(summary, TextId::power_saving_state_title);
  until_dim_label_ = create_group(summary, TextId::power_saving_until_dim_title);
  until_off_label_ = create_group(summary, TextId::power_saving_until_off_title);
  wifi_label_ = create_group(summary, TextId::power_saving_wifi_title);
  mcu_label_ = create_group(summary, TextId::power_saving_mcu_title);
  // 상태를 확인한 자리에서 바로 끌 수 있도록 즉시 끄기는 상태 카드 아래에 둔다.
  sleep_button_ = create_button(summary, TextId::power_saving_action_sleep_now,
                                hmi::ui::ButtonVariant::kPrimary);
  return state_label_ != nullptr && until_dim_label_ != nullptr &&
         until_off_label_ != nullptr && wifi_label_ != nullptr &&
         mcu_label_ != nullptr && sleep_button_ != nullptr;
}

bool PowerSavingPage::create_settings(lv_obj_t* parent) noexcept {
  const bool compact = lv_disp_get_ver_res(lv_obj_get_disp(parent)) <= 600;
  PanelLayout layout{0, LV_PCT(100), compact ? lv_coord_t{8} : lv_coord_t{16},
                     compact ? lv_coord_t{5} : lv_coord_t{12}};
  layout.grow = 1;
  layout.scroll = true;
  auto* settings = create_panel(parent, *context_.theme, PanelRole::card, layout);
  if (!settings) return false;

  if (create_text(settings, TextId::power_saving_settings_title,
                  hmi::ui::TextRole::kTitle) == nullptr) {
    return false;
  }
  enable_.row = create_row(settings, TextId::power_saving_enabled);
  if (enable_.row == nullptr ||
      !create_step_row(settings, TextId::power_saving_dim_after, dim_) ||
      !create_step_row(settings, TextId::power_saving_off_after, off_)) {
    return false;
  }
  wifi_off_.row = create_row(settings, TextId::power_saving_wifi_off);
  mcu_sleep_.row = create_row(settings, TextId::power_saving_mcu_sleep);
  if (wifi_off_.row == nullptr || mcu_sleep_.row == nullptr) {
    return false;
  }
  mcu_wifi_notice_ = create_text(settings, TextId::power_saving_mcu_wifi_notice,
                                 hmi::ui::TextRole::kMuted);
  if (mcu_wifi_notice_ == nullptr) {
    return false;
  }
  configure_multiline(mcu_wifi_notice_, LV_PCT(100), LV_SIZE_CONTENT, 5);
  if (!create_step_row(settings, TextId::power_saving_mcu_after, mcu_after_)) {
    return false;
  }
  result_label_ = create_text(settings, TextId::power_saving_result_ready,
                              hmi::ui::TextRole::kMuted);
  if (result_label_ == nullptr) {
    return false;
  }
  configure_multiline(result_label_, LV_PCT(100), LV_SIZE_CONTENT, 5);
  return true;
}

bool PowerSavingPage::create_footer(lv_obj_t* parent) noexcept {
  lv_obj_t* footer = create_text(parent, TextId::power_saving_footer,
                                 hmi::ui::TextRole::kMuted);
  if (footer == nullptr) {
    return false;
  }
  configure_multiline(footer, LV_PCT(100), LV_SIZE_CONTENT, 5);
  return true;
}

bool PowerSavingPage::rebuild_toggle(ToggleRow& toggle, const bool value,
                                     const bool supported) noexcept {
  if (toggle.on != nullptr) {
    lv_obj_del(toggle.on);
  }
  if (toggle.off != nullptr) {
    lv_obj_del(toggle.off);
  }
  // theme style이 쌓이지 않도록 선택이 바뀔 때마다 두 버튼을 새로 만든다.
  toggle.on = create_button(toggle.row, TextId::power_saving_enabled_on, ButtonVariant::kOutlined, false);
  toggle.off = create_button(toggle.row, TextId::power_saving_enabled_off, ButtonVariant::kOutlined, false);
  if (!toggle.on || !toggle.off) return false;
  for (auto* button : {toggle.on, toggle.off}) {
    auto* mark = create_selection_mark(button, *context_.theme);
    if (!mark) return false;
    lv_obj_set_style_pad_left(button, 31, 0);
    lv_obj_align(mark, LV_ALIGN_LEFT_MID, -22, 0);
    const bool selected = (button == toggle.on) == value;
    context_.theme->apply_selection(button);
    if (selected) lv_obj_add_state(button, LV_STATE_CHECKED);
    set_selection_mark(mark, selected);
  }
  set_control_enabled(toggle.on, supported);
  set_control_enabled(toggle.off, supported);
  toggle.rendered_value = value;
  toggle.rendered_supported = supported;
  return toggle.on != nullptr && toggle.off != nullptr;
}

void PowerSavingPage::set_catalog_text(lv_obj_t* label, const TextId id) noexcept {
  if (label == nullptr) {
    return;
  }
  suite_text::label(label, context_.locale, id);
}

void PowerSavingPage::set_duration(lv_obj_t* label, std::uint16_t seconds) noexcept {
  const power_saving::DurationText duration = power_saving::duration_text(seconds);
  const hmi::i18n::FormatArgument argument =
      hmi::i18n::FormatArgument::number("count", duration.count);
  suite_text::format_label<32>(label, context_.locale, duration.id, argument);
}

void PowerSavingPage::set_remaining(lv_obj_t* label, bool enabled,
                                    std::uint32_t seconds) noexcept {
  if (!enabled) {
    set_catalog_text(label, TextId::power_saving_remaining_disabled);
    return;
  }
  if (seconds == 0U) {
    set_catalog_text(label, TextId::power_saving_remaining_reached);
    return;
  }
  const hmi::i18n::FormatArgument argument =
      hmi::i18n::FormatArgument::number("seconds", seconds);
  suite_text::format_label<48>(label, context_.locale, TextId::power_saving_remaining, argument);
}

void PowerSavingPage::set_mcu_state(const hmi::power::ScreenPowerSnapshot& snapshot,
                                    const bool available) noexcept {
  const power_saving::McuStateText state =
      power_saving::mcu_state_text(available, snapshot);
  // 문구마다 쓰는 숫자가 달라도 같은 인자 묶음을 넘긴다. 쓰지 않는 인자는 무시된다.
  const std::array<hmi::i18n::FormatArgument, 2U> arguments = {
      hmi::i18n::FormatArgument::number("seconds", state.seconds),
      hmi::i18n::FormatArgument::number("count", state.count)};
  suite_text::format_label(mcu_label_, context_.locale, state.id, arguments.data(), arguments.size());
}

void PowerSavingPage::apply(const hmi::power::ScreenPowerSettings& settings) noexcept {
  if (context_.screen_power == nullptr) {
    return;
  }
  last_result_ = context_.screen_power->apply_settings(settings);
  has_result_ = true;
  refresh(true, false);
}

void PowerSavingPage::refresh(bool force, bool allow_rebuild) noexcept {
  const bool available = context_.screen_power != nullptr;
  const hmi::power::ScreenPowerSnapshot snapshot =
      available ? context_.screen_power->snapshot() : hmi::power::ScreenPowerSnapshot{};
  const bool changed = force || !rendered_ || snapshot.revision != rendered_revision_;
  if (changed || snapshot.seconds_until_dim != rendered_until_dim_ ||
      snapshot.seconds_until_off != rendered_until_off_ ||
      snapshot.seconds_until_mcu_sleep != rendered_until_mcu_) {
    set_catalog_text(state_label_, power_saving::state_text(available, snapshot.state));
    const bool enabled = available && snapshot.settings.enabled;
    set_remaining(until_dim_label_, enabled, snapshot.seconds_until_dim);
    set_remaining(until_off_label_, enabled, snapshot.seconds_until_off);
    set_mcu_state(snapshot, available);
  }
  const bool radio_supported = available && snapshot.radio_supported;
  const bool mcu_supported = available && snapshot.mcu_sleep_supported;
  if (changed) {
    if (radio_supported && mcu_supported && snapshot.settings.mcu_sleep_enabled &&
        !snapshot.settings.wifi_off_when_screen_off) {
      lv_obj_clear_flag(mcu_wifi_notice_, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(mcu_wifi_notice_, LV_OBJ_FLAG_HIDDEN);
    }
    set_catalog_text(wifi_label_, power_saving::wifi_state_text(available, snapshot));
    set_duration(dim_.value, snapshot.settings.dim_after_seconds);
    set_duration(off_.value, snapshot.settings.off_after_seconds);
    set_duration(mcu_after_.value, snapshot.settings.mcu_sleep_after_seconds);
    TextId result = TextId::power_saving_result_ready;
    if (snapshot.backlight_error) {
      result = TextId::power_saving_result_backlight_error;
    } else if (has_result_ && last_result_ == hmi::power::SettingsResult::saved) {
      result = TextId::power_saving_result_saved;
    } else if (has_result_ && last_result_ == hmi::power::SettingsResult::save_failed) {
      result = TextId::power_saving_result_save_failed;
    }
    set_catalog_text(result_label_, result);
    for (lv_obj_t* control : {dim_.decrease, dim_.increase, off_.decrease,
                              off_.increase, sleep_button_}) {
      set_control_enabled(control, available);
    }
    set_control_enabled(mcu_after_.decrease, mcu_supported);
    set_control_enabled(mcu_after_.increase, mcu_supported);
  }
  if (allow_rebuild) {
    const auto needs_rebuild = [this](const ToggleRow& toggle, bool value,
                                      bool supported) {
      return !rendered_ || toggle.on == nullptr || toggle.rendered_value != value ||
             toggle.rendered_supported != supported;
    };
    const bool enabled = available && snapshot.settings.enabled;
    const bool wifi_off = available && snapshot.settings.wifi_off_when_screen_off;
    const bool mcu_sleep = available && snapshot.settings.mcu_sleep_enabled;
    if (needs_rebuild(enable_, enabled, available)) {
      rebuild_toggle(enable_, enabled, available);
    }
    if (needs_rebuild(wifi_off_, wifi_off, radio_supported)) {
      rebuild_toggle(wifi_off_, wifi_off, radio_supported);
    }
    if (needs_rebuild(mcu_sleep_, mcu_sleep, mcu_supported)) {
      rebuild_toggle(mcu_sleep_, mcu_sleep, mcu_supported);
    }
  }
  rendered_ = true;
  rendered_revision_ = snapshot.revision;
  rendered_until_dim_ = snapshot.seconds_until_dim;
  rendered_until_off_ = snapshot.seconds_until_off;
  rendered_until_mcu_ = snapshot.seconds_until_mcu_sleep;
}

void PowerSavingPage::handle_event(lv_event_t* event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto* self = static_cast<PowerSavingPage*>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  lv_obj_t* target = lv_event_get_target(event);
  hmi::power::ScreenPowerController* power = self->context_.screen_power;
  if (power == nullptr) {
    return;
  }
  hmi::power::ScreenPowerSettings settings = power->snapshot().settings;
  if (target == self->sleep_button_) {
    power->sleep_now();
    self->refresh(true, false);
  } else if (target == self->enable_.on || target == self->enable_.off) {
    settings.enabled = target == self->enable_.on;
    self->apply(settings);
  } else if (target == self->wifi_off_.on || target == self->wifi_off_.off) {
    settings.wifi_off_when_screen_off = target == self->wifi_off_.on;
    self->apply(settings);
  } else if (target == self->mcu_sleep_.on || target == self->mcu_sleep_.off) {
    settings.mcu_sleep_enabled = target == self->mcu_sleep_.on;
    self->apply(settings);
  } else if ((target == self->dim_.decrease &&
              power_saving::adjust_dim(settings, -1)) ||
             (target == self->dim_.increase &&
              power_saving::adjust_dim(settings, 1)) ||
             (target == self->off_.decrease &&
              power_saving::adjust_off(settings, -1)) ||
             (target == self->off_.increase &&
              power_saving::adjust_off(settings, 1)) ||
             (target == self->mcu_after_.decrease &&
              power_saving::adjust_mcu_after(settings, -1)) ||
             (target == self->mcu_after_.increase &&
              power_saving::adjust_mcu_after(settings, 1))) {
    self->apply(settings);
  }
}

void PowerSavingPage::handle_timer(lv_timer_t* timer) noexcept {
  auto* self =
      timer == nullptr ? nullptr : static_cast<PowerSavingPage*>(timer->user_data);
  if (self != nullptr) {
    self->refresh(false, true);
  }
}

void PowerSavingPage::destroy() noexcept {
  captions_.clear();
  if (timer_ != nullptr) {
    lv_timer_del(timer_);
    timer_ = nullptr;
  }
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  root_ = nullptr;
  state_label_ = nullptr;
  until_dim_label_ = nullptr;
  until_off_label_ = nullptr;
  wifi_label_ = nullptr;
  mcu_label_ = nullptr;
  mcu_wifi_notice_ = nullptr;
  enable_ = {};
  wifi_off_ = {};
  mcu_sleep_ = {};
  dim_ = {};
  off_ = {};
  mcu_after_ = {};
  sleep_button_ = nullptr;
  result_label_ = nullptr;
  last_result_ = hmi::power::SettingsResult::unchanged;
  has_result_ = false;
  rendered_ = false;
  rendered_revision_ = 0U;
  rendered_until_dim_ = 0U;
  rendered_until_off_ = 0U;
  rendered_until_mcu_ = 0U;
  context_ = {};
}

}  // namespace hmi::samples::suite
