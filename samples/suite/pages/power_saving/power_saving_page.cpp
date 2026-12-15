#include "pages/power_saving/power_saving_page.hpp"

#include <array>

#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"
#include "pages/power_saving/power_saving_view.hpp"

namespace hmi::samples::suite {
namespace {

using TextId = generated::TextId;

constexpr std::uint32_t kRefreshPeriodMs = 250U;
constexpr lv_coord_t kSummaryWidth = 380;
constexpr lv_coord_t kValueWidth = 120;
constexpr lv_coord_t kStepButtonWidth = 64;

void apply_fixed_font(lv_obj_t* label, const TextId id) noexcept {
  if (label != nullptr) {
    lv_obj_set_style_text_font(
        label, generated::fixed_font(generated::typography(id)), 0);
  }
}

void configure_container(lv_obj_t* object, hmi::ui::UiTheme& theme,
                         const bool card) noexcept {
  if (card) {
    theme.apply_card(object);
  } else {
    theme.apply_transparent(object);
  }
  lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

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
  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    destroy();
    return false;
  }
  configure_container(root_, *context_.theme, false);
  lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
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
  lv_obj_t* label = hmi::ui::create_label(
      parent, generated::text(context_.locale, id).data(), *context_.theme, role);
  apply_fixed_font(label, id);
  return label;
}

lv_obj_t* PowerSavingPage::create_button(
    lv_obj_t* parent, const TextId id,
    const hmi::ui::ButtonVariant variant) noexcept {
  lv_obj_t* button = hmi::ui::create_button(
      parent, generated::text(context_.locale, id).data(), *context_.theme,
      variant, &PowerSavingPage::handle_event, this);
  if (button != nullptr) {
    apply_fixed_font(lv_obj_get_child(button, 0), id);
  }
  return button;
}

void PowerSavingPage::set_locale(hmi::i18n::Locale locale) {
  if (!root_) return;
  auto* parent = lv_obj_get_parent(root_);
  auto context = context_;
  context.locale = locale;
  destroy();
  mount(parent, context);
}

void PowerSavingPage::theme_changed() { set_locale(context_.locale); }

lv_obj_t* PowerSavingPage::create_group(lv_obj_t* parent, const TextId title) noexcept {
  lv_obj_t* group = lv_obj_create(parent);
  if (group == nullptr) {
    return nullptr;
  }
  context_.theme->apply_surface(group);
  lv_obj_set_size(group, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_clear_flag(group, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(group, 10, 0);
  lv_obj_set_style_pad_all(group, 8, 0);
  lv_obj_set_style_pad_row(group, 3, 0);
  lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
  if (create_text(group, title, hmi::ui::TextRole::kMuted) == nullptr) {
    return nullptr;
  }
  lv_obj_t* value = create_text(group, TextId::power_saving_state_awake,
                                hmi::ui::TextRole::kBody);
  if (value != nullptr) {
    lv_obj_set_width(value, LV_PCT(100));
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
  }
  return value;
}

lv_obj_t* PowerSavingPage::create_row(lv_obj_t* parent, const TextId title) noexcept {
  lv_obj_t* row = lv_obj_create(parent);
  if (row == nullptr) {
    return nullptr;
  }
  configure_container(row, *context_.theme, false);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_column(row, 10, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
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
  lv_obj_t* body = lv_obj_create(parent);
  if (body == nullptr) {
    return false;
  }
  configure_container(body, *context_.theme, false);
  lv_obj_set_width(body, LV_PCT(100));
  lv_obj_set_flex_grow(body, 1);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_pad_column(body, 12, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
  return create_summary(body) && create_settings(body);
}

bool PowerSavingPage::create_summary(lv_obj_t* parent) noexcept {
  lv_obj_t* summary = lv_obj_create(parent);
  if (summary == nullptr) {
    return false;
  }
  configure_container(summary, *context_.theme, true);
  lv_obj_set_size(summary, kSummaryWidth, LV_PCT(100));
  lv_obj_set_style_pad_all(summary, 10, 0);
  lv_obj_set_style_pad_row(summary, 8, 0);
  lv_obj_set_flex_flow(summary, LV_FLEX_FLOW_COLUMN);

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
  lv_obj_t* settings = lv_obj_create(parent);
  if (settings == nullptr) {
    return false;
  }
  configure_container(settings, *context_.theme, true);
  lv_obj_set_size(settings, 0, LV_PCT(100));
  lv_obj_set_flex_grow(settings, 1);
  const bool compact = lv_disp_get_ver_res(lv_obj_get_disp(settings)) <= 600;
  lv_obj_set_style_pad_hor(settings, 16, 0);
  lv_obj_set_style_pad_ver(settings, compact ? 8 : 16, 0);
  // 1024×600에서는 버튼 높이와 안내 줄 간격을 유지하고, 행 사이 여백을 줄인다.
  lv_obj_set_style_pad_row(settings, compact ? 5 : 12, 0);
  lv_obj_set_flex_flow(settings, LV_FLEX_FLOW_COLUMN);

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
  lv_obj_set_width(mcu_wifi_notice_, LV_PCT(100));
  lv_label_set_long_mode(mcu_wifi_notice_, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(mcu_wifi_notice_, 5, 0);
  if (!create_step_row(settings, TextId::power_saving_mcu_after, mcu_after_)) {
    return false;
  }
  result_label_ = create_text(settings, TextId::power_saving_result_ready,
                              hmi::ui::TextRole::kMuted);
  if (result_label_ == nullptr) {
    return false;
  }
  lv_obj_set_width(result_label_, LV_PCT(100));
  lv_label_set_long_mode(result_label_, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(result_label_, 5, 0);
  return true;
}

bool PowerSavingPage::create_footer(lv_obj_t* parent) noexcept {
  lv_obj_t* footer = create_text(parent, TextId::power_saving_footer,
                                 hmi::ui::TextRole::kMuted);
  if (footer == nullptr) {
    return false;
  }
  lv_obj_set_width(footer, LV_PCT(100));
  lv_label_set_long_mode(footer, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(footer, 5, 0);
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
  toggle.on = create_button(
      toggle.row, TextId::power_saving_enabled_on,
      value ? hmi::ui::ButtonVariant::kPrimary : hmi::ui::ButtonVariant::kSecondary);
  toggle.off = create_button(
      toggle.row, TextId::power_saving_enabled_off,
      value ? hmi::ui::ButtonVariant::kSecondary : hmi::ui::ButtonVariant::kPrimary);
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
  lv_label_set_text(label, generated::text(context_.locale, id).data());
  apply_fixed_font(label, id);
}

void PowerSavingPage::set_duration(lv_obj_t* label, std::uint16_t seconds) noexcept {
  const power_saving::DurationText duration = power_saving::duration_text(seconds);
  const hmi::i18n::FormatArgument argument =
      hmi::i18n::FormatArgument::number("count", duration.count);
  std::array<char, 32U> buffer{};
  if (hmi::i18n::format_to(generated::text(context_.locale, duration.id), &argument,
                           1U, buffer.data(), buffer.size())
          .status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(label, buffer.data());
    apply_fixed_font(label, duration.id);
  }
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
  std::array<char, 48U> buffer{};
  if (hmi::i18n::format_to(
          generated::text(context_.locale, TextId::power_saving_remaining),
          &argument, 1U, buffer.data(), buffer.size())
          .status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(label, buffer.data());
    apply_fixed_font(label, TextId::power_saving_remaining);
  }
}

void PowerSavingPage::set_mcu_state(const hmi::power::ScreenPowerSnapshot& snapshot,
                                    const bool available) noexcept {
  const power_saving::McuStateText state =
      power_saving::mcu_state_text(available, snapshot);
  // 문구마다 쓰는 숫자가 달라도 같은 인자 묶음을 넘긴다. 쓰지 않는 인자는 무시된다.
  const std::array<hmi::i18n::FormatArgument, 2U> arguments = {
      hmi::i18n::FormatArgument::number("seconds", state.seconds),
      hmi::i18n::FormatArgument::number("count", state.count)};
  std::array<char, 96U> buffer{};
  if (hmi::i18n::format_to(generated::text(context_.locale, state.id),
                           arguments.data(), arguments.size(), buffer.data(),
                           buffer.size())
          .status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(mcu_label_, buffer.data());
    apply_fixed_font(mcu_label_, state.id);
  }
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
