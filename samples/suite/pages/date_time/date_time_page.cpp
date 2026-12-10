#include "pages/date_time/date_time_page.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "i18n/catalog.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::samples::suite {
namespace {

using TextId = generated::TextId;

constexpr std::array<TextId, 12U> kCaptionIds = {
    TextId::date_time_current_title, TextId::date_time_source_title,
    TextId::date_time_rtc_title, TextId::date_time_network_title,
    TextId::date_time_editor_title, TextId::date_time_editor_note,
    TextId::date_time_field_year, TextId::date_time_field_month,
    TextId::date_time_field_day, TextId::date_time_field_hour,
    TextId::date_time_field_minute, TextId::date_time_field_second};

constexpr std::array<DateTimeField, 6U> kFields = {
    DateTimeField::year, DateTimeField::month, DateTimeField::day,
    DateTimeField::hour, DateTimeField::minute, DateTimeField::second};

void apply_fixed_font(lv_obj_t* label, const TextId id) noexcept {
  const auto* font = generated::fixed_font(generated::typography(id));
  if (label && lv_obj_get_style_text_font(label, 0) != font) {
    lv_obj_set_style_text_font(label, font, 0);
  }
}

void update_value(lv_obj_t* label, const char* value) noexcept {
  if (std::strcmp(lv_label_get_text(label), value) != 0) {
    lv_label_set_text(label, value);
  }
}

void update_caption(lv_obj_t* label, hmi::i18n::Locale locale, TextId id) {
  if (label && lv_label_get_text(label) != generated::text(locale, id).data()) {
    suite_text::label(label, locale, id);
  }
}

TextId source_text(const hmi::time::TimeSource source) noexcept {
  switch (source) {
    case hmi::time::TimeSource::manual:
      return TextId::date_time_source_manual;
    case hmi::time::TimeSource::rtc:
      return TextId::date_time_source_rtc;
    case hmi::time::TimeSource::network:
      return TextId::date_time_source_network;
    case hmi::time::TimeSource::unset:
      return TextId::date_time_source_unset;
  }
  return TextId::date_time_source_unset;
}

TextId rtc_text(const hmi::time::RtcStatus status) noexcept {
  switch (status) {
    case hmi::time::RtcStatus::ready:
      return TextId::date_time_rtc_ready;
    case hmi::time::RtcStatus::invalid:
      return TextId::date_time_rtc_invalid;
    case hmi::time::RtcStatus::not_detected:
      return TextId::date_time_rtc_unsupported;
    case hmi::time::RtcStatus::read_error:
      return TextId::date_time_rtc_read_error;
    case hmi::time::RtcStatus::write_error:
      return TextId::date_time_rtc_write_error;
  }
  return TextId::date_time_rtc_unsupported;
}

TextId wifi_wait_text(const hmi::connectivity::WifiStaRegistration* registration) noexcept {
  if (!registration) {
    return TextId::date_time_network_wifi_unconfigured;
  }
  if (registration->suspended_for_power()) {
    return TextId::date_time_network_wifi_off;
  }
  // 실제 연결 진행 중에만 연결 대기나 IP 대기를 표시한다.
  const auto status = registration->snapshot();
  if (status.link_connected && !status.has_ip) {
    return TextId::date_time_network_waiting;
  }
  using hmi::connectivity::WifiRegistrationState;
  if (status.state == WifiRegistrationState::connecting ||
      status.state == WifiRegistrationState::restoring) {
    return TextId::wifi_status_connecting;
  }
  return status.has_saved_credential ? TextId::date_time_network_wifi_disconnected
                                     : TextId::date_time_network_wifi_unconfigured;
}

TextId network_text(const hmi::time::NetworkState state,
                    const hmi::connectivity::WifiStaRegistration* registration) noexcept {
  switch (state) {
    case hmi::time::NetworkState::idle:
      return TextId::date_time_network_idle;
    case hmi::time::NetworkState::waiting_for_ip:
      return wifi_wait_text(registration);
    case hmi::time::NetworkState::syncing:
      return TextId::date_time_network_syncing;
    case hmi::time::NetworkState::synced:
      return TextId::date_time_network_synced;
    case hmi::time::NetworkState::retry_waiting:
      return TextId::date_time_network_retry;
  }
  return TextId::date_time_network_idle;
}

TextId apply_text(const DateTimePageSnapshot& state) noexcept {
  if (!state.has_apply_result) {
    return TextId::date_time_apply_ready;
  }
  switch (state.last_apply) {
    case hmi::time::ManualApplyResult::applied:
      return TextId::date_time_apply_success;
    case hmi::time::ManualApplyResult::applied_rtc_write_failed:
      return TextId::date_time_apply_partial;
    case hmi::time::ManualApplyResult::invalid_value:
      return TextId::date_time_apply_invalid;
    case hmi::time::ManualApplyResult::system_write_failed:
      return TextId::date_time_apply_system_error;
  }
  return TextId::date_time_apply_invalid;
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

lv_obj_t* create_summary_group(lv_obj_t* parent, hmi::ui::UiTheme& theme) noexcept {
  lv_obj_t* group = lv_obj_create(parent);
  if (group == nullptr) {
    return nullptr;
  }
  // 서로 관련된 제목과 값만 한 구획에 담아 상태 항목의 경계를 분명하게 보인다.
  theme.apply_surface(group);
  lv_obj_set_size(group, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_clear_flag(group, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(group, 10, 0);
  lv_obj_set_style_pad_all(group, 8, 0);
  lv_obj_set_style_pad_row(group, 3, 0);
  lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
  return group;
}

}  // namespace

DateTimePage::~DateTimePage() { destroy(); }

bool DateTimePage::mount(lv_obj_t* parent, const PageContext& context) {
  if (parent == nullptr || root_ != nullptr || context.theme == nullptr) {
    return false;
  }
  context_ = context;
  refresh_current();
  reset_draft();

  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    destroy();
    return false;
  }
  lv_obj_remove_style_all(root_);
  context.theme->apply_surface(root_);
  lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_pad_all(root_, 16, 0);
  lv_obj_set_style_pad_row(root_, 10, 0);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(root_, LV_DIR_VER);

  if (!create_body(root_) || !create_footer(root_)) {
    destroy();
    return false;
  }
  timer_ = lv_timer_create(&DateTimePage::handle_timer, 200U, this);
  if (timer_ == nullptr) {
    destroy();
    return false;
  }
  set_locale(context.locale);
  return true;
}

void DateTimePage::set_locale(hmi::i18n::Locale locale) {
  context_.locale = locale;
  for (std::size_t index = 0; index < kCaptionIds.size(); ++index) {
    suite_text::label(captions_[index], locale, kCaptionIds[index]);
  }
  suite_text::label(lv_obj_get_child(reset_button_, 0), locale, TextId::date_time_action_reset);
  suite_text::label(lv_obj_get_child(apply_button_, 0), locale, TextId::date_time_action_apply);
  refresh();
}

lv_obj_t* DateTimePage::create_label(lv_obj_t* parent, const TextId id,
                                     const hmi::ui::TextRole role) noexcept {
  lv_obj_t* label = hmi::ui::create_label(
      parent, generated::text(context_.locale, id).data(), *context_.theme, role);
  apply_fixed_font(label, id);
  return label;
}

lv_obj_t* DateTimePage::create_button(
    lv_obj_t* parent, const TextId id,
    const hmi::ui::ButtonVariant variant) noexcept {
  lv_obj_t* button = hmi::ui::create_button(
      parent, generated::text(context_.locale, id).data(), *context_.theme,
      variant, &DateTimePage::handle_event, this);
  if (button != nullptr) {
    apply_fixed_font(lv_obj_get_child(button, 0), id);
  }
  return button;
}

bool DateTimePage::create_body(lv_obj_t* parent) noexcept {
  auto& theme = *context_.theme;
  lv_obj_t* body = lv_obj_create(parent);
  if (body == nullptr) {
    return false;
  }
  configure_container(body, theme, false);
  lv_obj_set_width(body, LV_PCT(100));
  lv_obj_set_height(body, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_pad_column(body, 12, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);

  lv_obj_t* summary = lv_obj_create(body);
  lv_obj_t* editor = lv_obj_create(body);
  if (summary == nullptr || editor == nullptr) {
    return false;
  }
  configure_container(summary, theme, true);
  configure_container(editor, theme, true);
  lv_obj_set_size(summary, 330, LV_SIZE_CONTENT);
  lv_obj_set_size(editor, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(editor, 1);
  lv_obj_set_style_pad_all(summary, 10, 0);
  lv_obj_set_style_pad_row(summary, 8, 0);
  lv_obj_set_flex_flow(summary, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(editor, 18, 0);
  lv_obj_set_style_pad_row(editor, 10, 0);
  lv_obj_set_flex_flow(editor, LV_FLEX_FLOW_COLUMN);

  lv_obj_t* current_group = create_summary_group(summary, theme);
  lv_obj_t* source_group = create_summary_group(summary, theme);
  lv_obj_t* rtc_group = create_summary_group(summary, theme);
  lv_obj_t* network_group = create_summary_group(summary, theme);
  if (current_group == nullptr || source_group == nullptr ||
      rtc_group == nullptr || network_group == nullptr) {
    return false;
  }

  lv_obj_t* current_title = create_label(
      current_group, TextId::date_time_current_title,
      hmi::ui::TextRole::kTitle);
  current_date_label_ = create_label(
      current_group, TextId::date_time_value_unset,
      hmi::ui::TextRole::kDisplay);
  current_time_label_ = create_label(
      current_group, TextId::date_time_value_unset,
      hmi::ui::TextRole::kDisplay);
  lv_obj_t* source_title = create_label(
      source_group, TextId::date_time_source_title,
      hmi::ui::TextRole::kMuted);
  source_value_label_ = create_label(
      source_group, TextId::date_time_source_unset,
      hmi::ui::TextRole::kAccent);
  lv_obj_t* rtc_title = create_label(
      rtc_group, TextId::date_time_rtc_title, hmi::ui::TextRole::kMuted);
  rtc_value_label_ = create_label(
      rtc_group, TextId::date_time_rtc_unsupported,
      hmi::ui::TextRole::kBody);
  lv_obj_t* network_title = create_label(
      network_group, TextId::date_time_network_title,
      hmi::ui::TextRole::kMuted);
  network_value_label_ = create_label(
      network_group, TextId::date_time_network_idle,
      hmi::ui::TextRole::kBody);
  captions_[0] = current_title;
  captions_[1] = source_title;
  captions_[2] = rtc_title;
  captions_[3] = network_title;
  if (current_title == nullptr || current_date_label_ == nullptr ||
      current_time_label_ == nullptr || source_title == nullptr ||
      source_value_label_ == nullptr || rtc_title == nullptr ||
      rtc_value_label_ == nullptr || network_title == nullptr ||
      network_value_label_ == nullptr) {
    return false;
  }
  hmi::ui::configure_multiline(rtc_value_label_, LV_PCT(100), LV_SIZE_CONTENT, 5,
                               LV_TEXT_ALIGN_LEFT);
  hmi::ui::configure_multiline(network_value_label_, LV_PCT(100), LV_SIZE_CONTENT, 5,
                               LV_TEXT_ALIGN_LEFT);

  lv_obj_t* editor_title = create_label(
      editor, TextId::date_time_editor_title, hmi::ui::TextRole::kTitle);
  lv_obj_t* editor_note = create_label(
      editor, TextId::date_time_editor_note, hmi::ui::TextRole::kMuted);
  captions_[4] = editor_title;
  captions_[5] = editor_note;
  if (editor_title == nullptr || editor_note == nullptr) {
    return false;
  }
  hmi::ui::configure_multiline(editor_note, LV_PCT(100), LV_SIZE_CONTENT, 5);

  lv_obj_t* date_row = lv_obj_create(editor);
  lv_obj_t* time_row = lv_obj_create(editor);
  lv_obj_t* action_row = lv_obj_create(editor);
  if (date_row == nullptr || time_row == nullptr || action_row == nullptr) {
    return false;
  }
  for (lv_obj_t* row : {date_row, time_row, action_row}) {
    configure_container(row, theme, false);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
  }
  lv_obj_set_height(date_row, 110);
  lv_obj_set_height(time_row, 110);
  lv_obj_set_height(action_row, 50);
  if (!create_field(date_row, 0U, TextId::date_time_field_year) ||
      !create_field(date_row, 1U, TextId::date_time_field_month) ||
      !create_field(date_row, 2U, TextId::date_time_field_day) ||
      !create_field(time_row, 3U, TextId::date_time_field_hour) ||
      !create_field(time_row, 4U, TextId::date_time_field_minute) ||
      !create_field(time_row, 5U, TextId::date_time_field_second)) {
    return false;
  }
  lv_obj_t* action_spacer = lv_obj_create(action_row);
  reset_button_ = create_button(action_row, TextId::date_time_action_reset,
                                hmi::ui::ButtonVariant::kSecondary);
  apply_button_ = create_button(action_row, TextId::date_time_action_apply,
                                hmi::ui::ButtonVariant::kPrimary);
  if (action_spacer == nullptr || reset_button_ == nullptr ||
      apply_button_ == nullptr) {
    return false;
  }
  configure_container(action_spacer, theme, false);
  lv_obj_set_height(action_spacer, 1);
  lv_obj_set_flex_grow(action_spacer, 1);
  lv_obj_set_size(reset_button_, 132, 46);
  lv_obj_set_size(apply_button_, 192, 46);
  return true;
}

bool DateTimePage::create_field(lv_obj_t* parent, const std::size_t index,
                                const TextId title) noexcept {
  if (index >= kFields.size()) {
    return false;
  }
  auto& theme = *context_.theme;
  lv_obj_t* field = lv_obj_create(parent);
  if (field == nullptr) {
    return false;
  }
  configure_container(field, theme, false);
  lv_obj_set_height(field, LV_PCT(100));
  lv_obj_set_width(field, 0);
  lv_obj_set_flex_grow(field, 1);
  lv_obj_set_style_pad_all(field, 0, 0);
  lv_obj_set_style_pad_row(field, 5, 0);
  lv_obj_set_flex_flow(field, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(field, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  lv_obj_t* title_label = create_label(field, title, hmi::ui::TextRole::kMuted);
  captions_[6U + index] = title_label;
  draft_value_labels_[index] = create_label(
      field, TextId::date_time_value_unset, hmi::ui::TextRole::kTitle);
  lv_obj_t* controls = lv_obj_create(field);
  if (title_label == nullptr || draft_value_labels_[index] == nullptr ||
      controls == nullptr) {
    return false;
  }
  configure_container(controls, theme, false);
  lv_obj_set_size(controls, LV_PCT(100), 42);
  lv_obj_set_style_pad_all(controls, 0, 0);
  lv_obj_set_style_pad_column(controls, 8, 0);
  lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  decrement_buttons_[index] = create_button(
      controls, TextId::date_time_action_decrease,
      hmi::ui::ButtonVariant::kSecondary);
  increment_buttons_[index] = create_button(
      controls, TextId::date_time_action_increase,
      hmi::ui::ButtonVariant::kSecondary);
  if (decrement_buttons_[index] == nullptr ||
      increment_buttons_[index] == nullptr) {
    return false;
  }
  lv_obj_set_size(decrement_buttons_[index], 50, 40);
  lv_obj_set_size(increment_buttons_[index], 50, 40);
  return true;
}

bool DateTimePage::create_footer(lv_obj_t* parent) noexcept {
  lv_obj_t* footer = lv_obj_create(parent);
  if (footer == nullptr) {
    return false;
  }
  context_.theme->apply_status(footer);
  lv_obj_set_size(footer, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(footer, 10, 0);
  lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_COLUMN);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
  result_label_ = create_label(
      footer, TextId::date_time_apply_ready, hmi::ui::TextRole::kAccent);
  if (result_label_ == nullptr) {
    return false;
  }
  hmi::ui::configure_multiline(result_label_, LV_PCT(100), LV_SIZE_CONTENT, 5,
                               LV_TEXT_ALIGN_LEFT);
  lv_obj_set_height(result_label_, LV_SIZE_CONTENT);
  return true;
}

void DateTimePage::handle_event(lv_event_t* event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto* self = static_cast<DateTimePage*>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  lv_obj_t* target = lv_event_get_target(event);
  if (target == self->reset_button_) {
    self->refresh_current();
    self->reset_draft();
    self->refresh_draft();
    self->refresh_status();
  } else if (target == self->apply_button_) {
    static_cast<void>(self->apply_draft());
  } else {
    for (std::size_t index = 0U; index < kFields.size(); ++index) {
      if (target == self->decrement_buttons_[index]) {
        static_cast<void>(self->adjust(kFields[index], -1));
        return;
      }
      if (target == self->increment_buttons_[index]) {
        static_cast<void>(self->adjust(kFields[index], 1));
        return;
      }
    }
  }
}

void DateTimePage::handle_timer(lv_timer_t* timer) noexcept {
  auto* self = timer == nullptr
                   ? nullptr
                   : static_cast<DateTimePage*>(timer->user_data);
  if (self != nullptr) {
    const std::uint32_t now_ms = lv_tick_get();
    const std::uint32_t elapsed_ms = now_ms - self->editor_tick_ms_;
    self->editor_tick_ms_ = now_ms;
    const std::uint64_t accumulated =
        static_cast<std::uint64_t>(self->editor_remainder_ms_) + elapsed_ms;
    self->editor_remainder_ms_ =
        static_cast<std::uint32_t>(accumulated % 1000U);
    self->refresh_current();
    if (!self->state_.draft_modified && self->state_.has_current) {
      if (self->state_.draft != self->state_.current) {
        self->state_.draft = self->state_.current;
        self->refresh_draft();
      }
    } else {
      self->advance_draft_seconds(static_cast<std::uint32_t>(accumulated / 1000U));
    }
    self->refresh_status();
  }
}

bool DateTimePage::adjust(const DateTimeField field, const int delta) noexcept {
  if (delta == 0) {
    return true;
  }
  auto wrap = [delta](const int value, const int minimum,
                      const int maximum) noexcept {
    const int count = maximum - minimum + 1;
    int result = value - minimum + delta;
    result %= count;
    if (result < 0) {
      result += count;
    }
    return minimum + result;
  };
  switch (field) {
    case DateTimeField::year: {
      const int candidate = static_cast<int>(state_.draft.year) + delta;
      state_.draft.year = static_cast<std::uint16_t>(
          candidate < 2000 ? 2000 : (candidate > 2099 ? 2099 : candidate));
      clamp_day();
      break;
    }
    case DateTimeField::month:
      state_.draft.month = static_cast<std::uint8_t>(
          wrap(state_.draft.month, 1, 12));
      clamp_day();
      break;
    case DateTimeField::day: {
      const int maximum = hmi::time::days_in_month(
          state_.draft.year, state_.draft.month);
      state_.draft.day = static_cast<std::uint8_t>(
          wrap(state_.draft.day, 1, maximum));
      break;
    }
    case DateTimeField::hour:
      state_.draft.hour = static_cast<std::uint8_t>(
          wrap(state_.draft.hour, 0, 23));
      break;
    case DateTimeField::minute:
      state_.draft.minute = static_cast<std::uint8_t>(
          wrap(state_.draft.minute, 0, 59));
      break;
    case DateTimeField::second:
      state_.draft.second = static_cast<std::uint8_t>(
          wrap(state_.draft.second, 0, 59));
      break;
  }
  state_.draft_modified = true;
  state_.has_apply_result = false;
  refresh_draft();
  refresh_status();
  return true;
}

void DateTimePage::advance_draft_seconds(const std::uint32_t seconds) noexcept {
  if (seconds == 0U || !hmi::time::is_valid(state_.draft)) {
    return;
  }
  hmi::time::advance_seconds(state_.draft, seconds);
  refresh_draft();
}

bool DateTimePage::set_draft(
    const hmi::time::DateTimeValue& value) noexcept {
  if (!hmi::time::is_valid(value)) {
    state_.last_apply = hmi::time::ManualApplyResult::invalid_value;
    state_.has_apply_result = true;
    refresh_status();
    return false;
  }
  state_.draft = value;
  state_.draft_modified = true;
  state_.has_apply_result = false;
  refresh_draft();
  refresh_status();
  return true;
}

hmi::time::ManualApplyResult DateTimePage::apply_draft() noexcept {
  if (context_.time_runtime == nullptr || !context_.time_runtime->valid()) {
    state_.last_apply = hmi::time::ManualApplyResult::system_write_failed;
  } else {
    state_.last_apply =
        context_.time_runtime->controller->apply_manual(state_.draft, lv_tick_get());
  }
  state_.has_apply_result = true;
  if (state_.last_apply == hmi::time::ManualApplyResult::applied ||
      state_.last_apply ==
          hmi::time::ManualApplyResult::applied_rtc_write_failed) {
    state_.draft_modified = false;
    refresh_current();
  }
  refresh();
  return state_.last_apply;
}

void DateTimePage::reset_draft() noexcept {
  if (state_.has_current) {
    state_.draft = state_.current;
  } else {
    state_.draft = {2026U, 1U, 1U, 0U, 0U, 0U};
  }
  state_.draft_modified = false;
  state_.has_apply_result = false;
  editor_tick_ms_ = lv_tick_get();
  editor_remainder_ms_ = 0U;
}

void DateTimePage::clamp_day() noexcept {
  const std::uint8_t maximum =
      hmi::time::days_in_month(state_.draft.year, state_.draft.month);
  if (state_.draft.day > maximum) {
    state_.draft.day = maximum;
  }
}

void DateTimePage::refresh() noexcept {
  refresh_current();
  refresh_draft();
  refresh_status();
}

void DateTimePage::refresh_current() noexcept {
  if (context_.time_runtime == nullptr || !context_.time_runtime->valid()) {
    state_.has_current = false;
    state_.source = hmi::time::TimeSource::unset;
  } else {
    const auto& model = *context_.time_runtime->model;
    state_.has_current = model.has_value();
    state_.source = model.source();
    if (state_.has_current) {
      state_.current = model.value();
    }
  }
  if (current_date_label_ == nullptr || current_time_label_ == nullptr) {
    return;
  }
  if (!state_.has_current) {
    update_caption(current_date_label_, context_.locale, TextId::date_time_value_unset);
    lv_obj_add_flag(current_time_label_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(current_time_label_, LV_OBJ_FLAG_HIDDEN);
  std::tm local{};
  local.tm_year = state_.current.year - 1900;
  local.tm_mon = state_.current.month - 1;
  local.tm_mday = state_.current.day;
  local.tm_hour = state_.current.hour;
  local.tm_min = state_.current.minute;
  local.tm_sec = state_.current.second;
  std::array<char, 24U> buffer{};
  const auto update_clock_label = [&](lv_obj_t* label, TextId id) {
    if (std::strftime(buffer.data(), buffer.size(),
                      generated::text(context_.locale, id).data(), &local)) {
      apply_fixed_font(label, id);
      update_value(label, buffer.data());
    }
  };
  update_clock_label(current_date_label_, TextId::date_time_current_date_format);
  update_clock_label(current_time_label_, TextId::date_time_current_time_format);
}

void DateTimePage::refresh_draft() noexcept {
  if (draft_value_labels_[0] == nullptr) {
    return;
  }
  std::array<char, 8U> buffer{};
  const std::array<unsigned, 6U> values = {
      state_.draft.year, state_.draft.month, state_.draft.day,
      state_.draft.hour, state_.draft.minute, state_.draft.second};
  for (std::size_t index = 0U; index < values.size(); ++index) {
    std::snprintf(buffer.data(), buffer.size(), index == 0U ? "%04u" : "%02u",
                  values[index]);
    apply_fixed_font(draft_value_labels_[index], TextId::date_time_current_title);
    update_value(draft_value_labels_[index], buffer.data());
  }
}

void DateTimePage::refresh_status() noexcept {
  if (context_.time_runtime != nullptr && context_.time_runtime->valid()) {
    state_.sync = context_.time_runtime->controller->snapshot();
  }
  const TextId source_id = source_text(state_.source);
  const TextId rtc_id = rtc_text(state_.sync.rtc_status);
  const TextId network_id = network_text(state_.sync.network_state, context_.wifi_registration);
  const TextId result_id = apply_text(state_);
  update_caption(source_value_label_, context_.locale, source_id);
  update_caption(rtc_value_label_, context_.locale, rtc_id);
  update_caption(network_value_label_, context_.locale, network_id);
  update_caption(result_label_, context_.locale, result_id);
}

DateTimePageSnapshot DateTimePage::date_time_snapshot() const noexcept {
  return state_;
}

void DateTimePage::destroy() noexcept {
  if (timer_ != nullptr) {
    lv_timer_del(timer_);
    timer_ = nullptr;
  }
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  root_ = nullptr;
  captions_.fill(nullptr);
  current_date_label_ = nullptr;
  current_time_label_ = nullptr;
  source_value_label_ = nullptr;
  rtc_value_label_ = nullptr;
  network_value_label_ = nullptr;
  draft_value_labels_.fill(nullptr);
  decrement_buttons_.fill(nullptr);
  increment_buttons_.fill(nullptr);
  reset_button_ = nullptr;
  apply_button_ = nullptr;
  result_label_ = nullptr;
  editor_tick_ms_ = 0U;
  editor_remainder_ms_ = 0U;
  context_ = {};
  state_ = {};
}

}  // namespace hmi::samples::suite
