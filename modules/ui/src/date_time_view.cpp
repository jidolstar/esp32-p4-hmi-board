#include "hmi/ui/date_time_view.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "hmi/ui/components.hpp"

namespace hmi::ui {
namespace {

constexpr std::array<DateTimeText, 12U> kCaptionIds = {
    DateTimeText::current_title, DateTimeText::source_title,
    DateTimeText::rtc_title, DateTimeText::network_title,
    DateTimeText::editor_title, DateTimeText::editor_note,
    DateTimeText::field_year, DateTimeText::field_month,
    DateTimeText::field_day, DateTimeText::field_hour,
    DateTimeText::field_minute, DateTimeText::field_second};

constexpr std::array<DateTimeField, 6U> kFields = {
    DateTimeField::year, DateTimeField::month, DateTimeField::day,
    DateTimeField::hour, DateTimeField::minute, DateTimeField::second};

void apply_font(lv_obj_t* label, const lv_font_t* font) noexcept {
  if (label && font && lv_obj_get_style_text_font(label, 0) != font) {
    lv_obj_set_style_text_font(label, font, 0);
  }
}

void update_value(lv_obj_t* label, const char* value) noexcept {
  if (std::strcmp(lv_label_get_text(label), value) != 0) {
    lv_label_set_text(label, value);
  }
}

DateTimeText source_text(const hmi::time::TimeSource source) noexcept {
  switch (source) {
    case hmi::time::TimeSource::manual:
      return DateTimeText::source_manual;
    case hmi::time::TimeSource::rtc:
      return DateTimeText::source_rtc;
    case hmi::time::TimeSource::network:
      return DateTimeText::source_network;
    case hmi::time::TimeSource::unset:
      return DateTimeText::source_unset;
  }
  return DateTimeText::source_unset;
}

DateTimeText rtc_text(const hmi::time::RtcStatus status) noexcept {
  switch (status) {
    case hmi::time::RtcStatus::ready:
      return DateTimeText::rtc_ready;
    case hmi::time::RtcStatus::invalid:
      return DateTimeText::rtc_invalid;
    case hmi::time::RtcStatus::not_detected:
      return DateTimeText::rtc_unsupported;
    case hmi::time::RtcStatus::read_error:
      return DateTimeText::rtc_read_error;
    case hmi::time::RtcStatus::write_error:
      return DateTimeText::rtc_write_error;
  }
  return DateTimeText::rtc_unsupported;
}

DateTimeText wifi_wait_text(DateTimeNetworkWait wait) noexcept {
  switch (wait) {
    case DateTimeNetworkWait::radio_off:
      return DateTimeText::network_wifi_off;
    case DateTimeNetworkWait::connecting:
      return DateTimeText::network_wifi_connecting;
    case DateTimeNetworkWait::awaiting_ip:
      return DateTimeText::network_waiting;
    case DateTimeNetworkWait::disconnected:
      return DateTimeText::network_wifi_disconnected;
    case DateTimeNetworkWait::no_network:
      return DateTimeText::network_wifi_unconfigured;
  }
  return DateTimeText::network_wifi_unconfigured;
}

DateTimeText network_text(hmi::time::NetworkState state,
                          const DateTimeViewContext& context) noexcept {
  switch (state) {
    case hmi::time::NetworkState::idle:
      return DateTimeText::network_idle;
    case hmi::time::NetworkState::waiting_for_ip:
      return wifi_wait_text(context.network_wait
                                ? context.network_wait(context.network_context)
                                : DateTimeNetworkWait::no_network);
    case hmi::time::NetworkState::syncing:
      return DateTimeText::network_syncing;
    case hmi::time::NetworkState::synced:
      return DateTimeText::network_synced;
    case hmi::time::NetworkState::retry_waiting:
      return DateTimeText::network_retry;
  }
  return DateTimeText::network_idle;
}

DateTimeText apply_text(const DateTimeViewSnapshot& state) noexcept {
  if (!state.has_apply_result) {
    return DateTimeText::apply_ready;
  }
  switch (state.last_apply) {
    case hmi::time::ManualApplyResult::applied:
      return DateTimeText::apply_success;
    case hmi::time::ManualApplyResult::applied_rtc_write_failed:
      return DateTimeText::apply_partial;
    case hmi::time::ManualApplyResult::invalid_value:
      return DateTimeText::apply_invalid;
    case hmi::time::ManualApplyResult::system_write_failed:
      return DateTimeText::apply_system_error;
  }
  return DateTimeText::apply_invalid;
}

void configure_container(lv_obj_t* object, UiTheme& theme,
                         const bool card) noexcept {
  if (card) {
    theme.apply_card(object);
  } else {
    theme.apply_transparent(object);
  }
  lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* create_summary_group(lv_obj_t* parent, UiTheme& theme) noexcept {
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

DateTimeView::~DateTimeView() { destroy(); }

bool DateTimeView::mount(lv_obj_t* parent, const DateTimeViewContext& context) {
  if (parent == nullptr || root_ != nullptr || context.theme == nullptr ||
      !context.theme->initialized() || context.caption == nullptr) {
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
  timer_ = lv_timer_create(&DateTimeView::handle_timer, 200U, this);
  if (timer_ == nullptr) {
    destroy();
    return false;
  }
  set_locale(context.locale);
  return true;
}

void DateTimeView::set_locale(hmi::i18n::Locale locale) noexcept {
  context_.locale = locale;
  if (!root_) {
    return;
  }
  for (std::size_t index = 0; index < kCaptionIds.size(); ++index) {
    update_caption(captions_[index], kCaptionIds[index]);
  }
  update_caption(lv_obj_get_child(reset_button_, 0), DateTimeText::action_reset);
  update_caption(lv_obj_get_child(apply_button_, 0), DateTimeText::action_apply);
  for (std::size_t index = 0; index < kFields.size(); ++index) {
    update_caption(lv_obj_get_child(decrement_buttons_[index], 0),
                   DateTimeText::action_decrease);
    update_caption(lv_obj_get_child(increment_buttons_[index], 0),
                   DateTimeText::action_increase);
  }
  refresh();
}

DateTimeCaption DateTimeView::caption(DateTimeText id) const noexcept {
  auto value = context_.caption(context_.locale, id);
  if (!value.text) {
    value.text = "";
  }
  return value;
}

void DateTimeView::update_caption(lv_obj_t* label, DateTimeText id) const noexcept {
  if (label) {
    const auto value = caption(id);
    apply_font(label, value.font);
    update_value(label, value.text);
  }
}

lv_obj_t* DateTimeView::create_label(lv_obj_t* parent, DateTimeText id,
                                    TextRole role) noexcept {
  const auto value = caption(id);
  auto* label = hmi::ui::create_label(parent, value.text, *context_.theme, role);
  apply_font(label, value.font);
  return label;
}

lv_obj_t* DateTimeView::create_button(lv_obj_t* parent, DateTimeText id,
                                     ButtonVariant variant) noexcept {
  const auto value = caption(id);
  auto* button = hmi::ui::create_button(parent, value.text, *context_.theme,
                                       variant, &DateTimeView::handle_event, this);
  if (button) {
    apply_font(lv_obj_get_child(button, 0), value.font);
  }
  return button;
}

bool DateTimeView::create_body(lv_obj_t* parent) noexcept {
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
      current_group, DateTimeText::current_title,
      TextRole::kTitle);
  current_date_label_ = create_label(
      current_group, DateTimeText::value_unset,
      TextRole::kDisplay);
  current_time_label_ = create_label(
      current_group, DateTimeText::value_unset,
      TextRole::kDisplay);
  lv_obj_t* source_title = create_label(
      source_group, DateTimeText::source_title,
      TextRole::kMuted);
  source_value_label_ = create_label(
      source_group, DateTimeText::source_unset,
      TextRole::kAccent);
  lv_obj_t* rtc_title = create_label(
      rtc_group, DateTimeText::rtc_title, TextRole::kMuted);
  rtc_value_label_ = create_label(
      rtc_group, DateTimeText::rtc_unsupported,
      TextRole::kBody);
  lv_obj_t* network_title = create_label(
      network_group, DateTimeText::network_title,
      TextRole::kMuted);
  network_value_label_ = create_label(
      network_group, DateTimeText::network_idle,
      TextRole::kBody);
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
      editor, DateTimeText::editor_title, TextRole::kTitle);
  lv_obj_t* editor_note = create_label(
      editor, DateTimeText::editor_note, TextRole::kMuted);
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
  if (!create_field(date_row, 0U, DateTimeText::field_year) ||
      !create_field(date_row, 1U, DateTimeText::field_month) ||
      !create_field(date_row, 2U, DateTimeText::field_day) ||
      !create_field(time_row, 3U, DateTimeText::field_hour) ||
      !create_field(time_row, 4U, DateTimeText::field_minute) ||
      !create_field(time_row, 5U, DateTimeText::field_second)) {
    return false;
  }
  lv_obj_t* action_spacer = lv_obj_create(action_row);
  reset_button_ = create_button(action_row, DateTimeText::action_reset,
                                ButtonVariant::kSecondary);
  apply_button_ = create_button(action_row, DateTimeText::action_apply,
                                ButtonVariant::kPrimary);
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

bool DateTimeView::create_field(lv_obj_t* parent, const std::size_t index,
                                const DateTimeText title) noexcept {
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

  lv_obj_t* title_label = create_label(field, title, TextRole::kMuted);
  captions_[6U + index] = title_label;
  draft_value_labels_[index] = create_label(
      field, DateTimeText::value_unset, TextRole::kTitle);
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
      controls, DateTimeText::action_decrease,
      ButtonVariant::kSecondary);
  increment_buttons_[index] = create_button(
      controls, DateTimeText::action_increase,
      ButtonVariant::kSecondary);
  if (decrement_buttons_[index] == nullptr ||
      increment_buttons_[index] == nullptr) {
    return false;
  }
  lv_obj_set_size(decrement_buttons_[index], 50, 40);
  lv_obj_set_size(increment_buttons_[index], 50, 40);
  return true;
}

bool DateTimeView::create_footer(lv_obj_t* parent) noexcept {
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
      footer, DateTimeText::apply_ready, TextRole::kAccent);
  if (result_label_ == nullptr) {
    return false;
  }
  hmi::ui::configure_multiline(result_label_, LV_PCT(100), LV_SIZE_CONTENT, 5,
                               LV_TEXT_ALIGN_LEFT);
  lv_obj_set_height(result_label_, LV_SIZE_CONTENT);
  return true;
}

void DateTimeView::handle_event(lv_event_t* event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto* self = static_cast<DateTimeView*>(lv_event_get_user_data(event));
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

void DateTimeView::handle_timer(lv_timer_t* timer) noexcept {
  auto* self = timer == nullptr
                   ? nullptr
                   : static_cast<DateTimeView*>(timer->user_data);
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

bool DateTimeView::adjust(const DateTimeField field, const int delta) noexcept {
  if (!root_) {
    return false;
  }
  if (delta == 0) {
    return true;
  }
  auto wrap = [delta](const int value, const int minimum,
                      const int maximum) noexcept {
    const int count = maximum - minimum + 1;
    int result = value - minimum + delta % count;
    result %= count;
    if (result < 0) {
      result += count;
    }
    return minimum + result;
  };
  switch (field) {
    case DateTimeField::year: {
      const int year = state_.draft.year;
      state_.draft.year = static_cast<std::uint16_t>(
          year + std::clamp(delta, 2000 - year, 2099 - year));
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

void DateTimeView::advance_draft_seconds(const std::uint32_t seconds) noexcept {
  if (seconds == 0U || !hmi::time::is_valid(state_.draft)) {
    return;
  }
  hmi::time::advance_seconds(state_.draft, seconds);
  refresh_draft();
}

bool DateTimeView::set_draft(
    const hmi::time::DateTimeValue& value) noexcept {
  if (!root_) {
    return false;
  }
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

hmi::time::ManualApplyResult DateTimeView::apply_draft() noexcept {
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

void DateTimeView::reset_draft() noexcept {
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

void DateTimeView::clamp_day() noexcept {
  const std::uint8_t maximum =
      hmi::time::days_in_month(state_.draft.year, state_.draft.month);
  if (state_.draft.day > maximum) {
    state_.draft.day = maximum;
  }
}

void DateTimeView::refresh() noexcept {
  refresh_current();
  refresh_draft();
  refresh_status();
}

void DateTimeView::refresh_current() noexcept {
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
    update_caption(current_date_label_, DateTimeText::value_unset);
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
  const auto update_clock_label = [&](lv_obj_t* label, DateTimeText id) {
    const auto format = caption(id);
    if (std::strftime(buffer.data(), buffer.size(), format.text, &local)) {
      apply_font(label, format.font);
      update_value(label, buffer.data());
    }
  };
  update_clock_label(current_date_label_, DateTimeText::current_date_format);
  update_clock_label(current_time_label_, DateTimeText::current_time_format);
}

void DateTimeView::refresh_draft() noexcept {
  if (draft_value_labels_[0] == nullptr) {
    return;
  }
  std::array<char, 8U> buffer{};
  const std::array<unsigned, 6U> values = {
      state_.draft.year, state_.draft.month, state_.draft.day,
      state_.draft.hour, state_.draft.minute, state_.draft.second};
  const auto* font = caption(DateTimeText::current_title).font;
  for (std::size_t index = 0U; index < values.size(); ++index) {
    std::snprintf(buffer.data(), buffer.size(), index == 0U ? "%04u" : "%02u",
                  values[index]);
    apply_font(draft_value_labels_[index], font);
    update_value(draft_value_labels_[index], buffer.data());
  }
}

void DateTimeView::refresh_status() noexcept {
  if (context_.time_runtime != nullptr && context_.time_runtime->valid()) {
    state_.sync = context_.time_runtime->controller->snapshot();
  }
  const DateTimeText source_id = source_text(state_.source);
  const DateTimeText rtc_id = rtc_text(state_.sync.rtc_status);
  const DateTimeText network_id = network_text(state_.sync.network_state, context_);
  const DateTimeText result_id = apply_text(state_);
  update_caption(source_value_label_, source_id);
  update_caption(rtc_value_label_, rtc_id);
  update_caption(network_value_label_, network_id);
  update_caption(result_label_, result_id);
}

DateTimeViewSnapshot DateTimeView::snapshot() const noexcept {
  return state_;
}

void DateTimeView::destroy() noexcept {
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

}  // namespace hmi::ui
