#include "pages/mqtt_data/mqtt_data_page.hpp"

#include <charconv>
#include <cstdio>
#include <cstring>

#include "generated/fixed_fonts.hpp"
#include "hmi/text/utf8.hpp"
#include "hmi/ui/components.hpp"
#include "pages/mqtt_data/mqtt_data_view.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
constexpr char kHostCharacters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-_";
constexpr char kPortCharacters[] = "0123456789";
constexpr std::uint32_t kBrokerAttemptTimeoutMs = 20000;
constexpr lv_coord_t kFieldRowHeight = 76;
constexpr lv_coord_t kFeedbackHeight = hmi::ui::kInputModalBodyHeight -
    2 * kFieldRowHeight - 2 * hmi::ui::kInputModalRowGap;

}  // namespace

bool MqttDataPage::create_broker_settings() noexcept {
  auto& theme = *context_.theme;
  broker_settings_ = hmi::ui::create_modal_scrim(root_, theme);
  auto* panel = broker_form_ = hmi::ui::create_input_modal_panel(broker_settings_, theme);
  if (!panel) return false;

  const auto row = [&](lv_coord_t height) -> lv_obj_t* {
    auto* fields = lv_obj_create(panel);
    if (!fields) return nullptr;
    theme.apply_transparent(fields);
    lv_obj_set_size(fields, LV_PCT(100), height);
    lv_obj_set_style_pad_all(fields, 0, 0);
    lv_obj_set_style_pad_column(fields, 12, 0);
    lv_obj_set_flex_flow(fields, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(fields, LV_OBJ_FLAG_SCROLLABLE);
    return fields;
  };
  auto* header = row(hmi::ui::kInputModalHeaderHeight);
  if (!header) return false;
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  cancel_button_ = hmi::ui::create_button(header, generated::text(context_.locale, TextId::mqtt_data_broker_cancel).data(),
      theme, hmi::ui::ButtonVariant::kSecondary, &MqttDataPage::handle_broker_event, this);
  if (!cancel_button_ || !create_text(header, TextId::mqtt_data_broker_dialog_title, hmi::ui::TextRole::kTitle)) return false;
  lv_obj_set_style_text_font(lv_obj_get_child(cancel_button_, 0),
                            generated::fixed_font(generated::typography(TextId::mqtt_data_broker_cancel)), 0);
  lv_obj_set_size(cancel_button_, 140, hmi::ui::kInputModalHeaderHeight);

  const auto input = [&](lv_obj_t* fields, TextId label, const char* chars, uint32_t length, lv_coord_t width) {
    auto* column = lv_obj_create(fields);
    if (!column) return static_cast<lv_obj_t*>(nullptr);
    theme.apply_transparent(column);
    lv_obj_set_size(column, width, LV_PCT(100));
    lv_obj_set_style_pad_all(column, 0, 0);
    lv_obj_set_style_pad_row(column, 4, 0);
    if (width == 0) lv_obj_set_flex_grow(column, 1);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_clear_flag(column, LV_OBJ_FLAG_SCROLLABLE);
    if (!create_text(column, label, hmi::ui::TextRole::kBody)) return static_cast<lv_obj_t*>(nullptr);
    auto* field = lv_textarea_create(column);
    if (!field) return field;
    theme.apply_surface(field);
    theme.apply_label(field, hmi::ui::TextRole::kBody);
    lv_textarea_set_one_line(field, true);
    lv_textarea_set_max_length(field, length);
    lv_textarea_set_accepted_chars(field, chars);
    lv_textarea_set_text_selection(field, true);
    lv_obj_set_size(field, LV_PCT(100), 48);
    lv_obj_set_style_pad_ver(field, 10, 0);
    lv_obj_add_event_cb(field, &MqttDataPage::handle_broker_event, LV_EVENT_ALL, this);
    return field;
  };
  auto* broker_row = row(kFieldRowHeight);
  auto* topics_row = row(kFieldRowHeight);
  if (!broker_row || !topics_row) return false;
  broker_host_input_ = input(broker_row, TextId::mqtt_data_broker_address, kHostCharacters,
                             hmi::mqtt::kMqttHostCapacity - 1, 0);
  broker_port_input_ = input(broker_row, TextId::mqtt_data_broker_port, kPortCharacters, 5, 126);
  subscribe_input_ = input(topics_row, TextId::mqtt_data_broker_subscribe, nullptr, hmi::mqtt::kMqttTopicCapacity - 1, 0);
  publish_input_ = input(topics_row, TextId::mqtt_data_publish_topic, nullptr, hmi::mqtt::kMqttTopicCapacity - 1, 0);
  if (!broker_host_input_ || !broker_port_input_ || !subscribe_input_ || !publish_input_) return false;
  lv_textarea_set_placeholder_text(broker_host_input_, "127.0.0.1");

  broker_feedback_ = create_text(panel, TextId::mqtt_data_broker_invalid, hmi::ui::TextRole::kMuted);
  if (!broker_feedback_) return false;
  lv_obj_set_size(broker_feedback_, LV_PCT(100), kFeedbackHeight);
  lv_label_set_long_mode(broker_feedback_, LV_LABEL_LONG_WRAP);

  const auto keyboard_height = hmi::ui::input_modal_keyboard_height(panel);
  if (!keyboard_.create(panel, fonts_, theme, generated::fixed_font(
          generated::typography(TextId::text_input_keyboard_shift)),
          lv_obj_get_content_width(panel), keyboard_height)) return false;
  keyboard_.set_event_handler(&MqttDataPage::handle_broker_keyboard, this);
  if (!render_broker_keyboard()) return false;

  broker_progress_ = hmi::ui::create_progress_panel(broker_settings_, theme, 48);
  if (broker_progress_.panel) {
    auto* cancel = hmi::ui::create_button(broker_progress_.panel,
        generated::text(context_.locale, TextId::mqtt_data_broker_cancel).data(), theme,
        hmi::ui::ButtonVariant::kSecondary, [](lv_event_t* event) {
          if (lv_event_get_code(event) == LV_EVENT_CLICKED) {
            auto* page = static_cast<MqttDataPage*>(lv_event_get_user_data(event));
            page->close_broker_settings();
          }
        }, this);
    if (cancel) {
      set_catalog_text(lv_obj_get_child(cancel, 0), TextId::mqtt_data_broker_cancel);
      lv_obj_set_size(cancel, 140, hmi::ui::kInputModalHeaderHeight);
      lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, 0);
      lv_obj_add_flag(broker_progress_.panel, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_del(broker_progress_.panel);
      broker_progress_ = {};
    }
  }
  return true;
}

void MqttDataPage::open_broker_settings() noexcept {
  if (!broker_settings_ && !create_broker_settings()) {
    if (broker_settings_) lv_obj_del(broker_settings_);
    broker_settings_ = nullptr;
    return;
  }
  char port[6]{};
  std::snprintf(port, sizeof(port), "%u", static_cast<unsigned>(config_.subscription.port));
  lv_textarea_set_text(broker_host_input_, config_.subscription.host ? config_.subscription.host : "");
  lv_textarea_set_text(broker_port_input_, port);
  lv_textarea_set_text(subscribe_input_, config_.subscription.topic);
  lv_textarea_set_text(publish_input_, config_.publish_topic);
  focus_broker_field(broker_host_input_);
  lv_label_set_text(broker_feedback_, "");
  lv_obj_clear_flag(broker_settings_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(broker_settings_);
}

void MqttDataPage::close_broker_settings() noexcept {
  cancel_broker_attempt();
  active_broker_field_ = nullptr;
  lv_obj_add_flag(broker_settings_, LV_OBJ_FLAG_HIDDEN);
}

void MqttDataPage::apply_broker_settings() noexcept {
  if (broker_attempt_ != BrokerAttempt::idle) return;
  const char* port_text = lv_textarea_get_text(broker_port_input_);
  const char* end = port_text + std::strlen(port_text);
  unsigned port = 0;
  const auto parsed = std::from_chars(port_text, end, port);
  hmi::mqtt::MqttBrokerSettings candidate;
  if (parsed.ec != std::errc{} || parsed.ptr != end || port > 65535 ||
      !candidate.assign(lv_textarea_get_text(broker_host_input_), static_cast<std::uint16_t>(port),
                        lv_textarea_get_text(subscribe_input_), lv_textarea_get_text(publish_input_)) ||
      !mqtt_data::topics_are_utf8(candidate)) {
    show_broker_feedback(TextId::mqtt_data_broker_invalid);
    return;
  }
  const auto defaults = mqtt_data::configuration();
  const auto proposed = mqtt_data::with_broker(defaults, candidate);
  if (!context_.mqtt_monitor || !context_.mqtt_monitor->accepts(proposed.subscription)) {
    show_broker_feedback(TextId::mqtt_data_status_invalid_settings);
    return;
  }
  pending_broker_ = candidate;
  broker_attempt_ = BrokerAttempt::queued;
  set_broker_input_enabled(false);
  show_broker_feedback(TextId::mqtt_data_status_connecting);
}

void MqttDataPage::poll_broker_attempt() noexcept {
  using namespace hmi::mqtt;
  if (broker_attempt_ == BrokerAttempt::idle) return;
  auto& monitor = *context_.mqtt_monitor;
  if (broker_attempt_ == BrokerAttempt::queued) {
    const auto proposed = mqtt_data::with_broker(mqtt_data::configuration(), pending_broker_);
    const auto result = monitor.request(proposed.subscription);
    if (result != MqttRequestResult::accepted && result != MqttRequestResult::unchanged) {
      cancel_broker_attempt();
      show_broker_feedback(TextId::mqtt_data_status_invalid_settings);
      return;
    }
    broker_attempt_replaced_link_ = result == MqttRequestResult::accepted;
    broker_attempt_started_ = lv_tick_get();
    broker_attempt_ = BrokerAttempt::connecting;
    return;
  }

  const auto snapshot = monitor.snapshot();
  if (snapshot.state != MqttMonitorState::receiving) {
    const bool failed = snapshot.state == MqttMonitorState::reconnecting ||
                        snapshot.state == MqttMonitorState::start_failed ||
                        (snapshot.state == MqttMonitorState::subscribing && snapshot.last_error != MqttLinkError::none);
    if ((failed && snapshot.last_error != MqttLinkError::none) ||
        lv_tick_elaps(broker_attempt_started_) >= kBrokerAttemptTimeoutMs) {
      const auto reason = failed && snapshot.last_error != MqttLinkError::none
          ? mqtt_data::error_text(snapshot.last_error) : TextId::mqtt_data_broker_timeout;
      cancel_broker_attempt();
      show_broker_feedback(reason);
    } else {
      const auto status = mqtt_data::status_kind({true, true, false}, snapshot);
      show_broker_feedback(mqtt_data::status_text(status));
    }
    return;
  }

  // receiving은 수신 메시지 유무와 관계없이 브로커가 구독을 승인한 상태다.
  const auto* store = context_.mqtt_settings_store;
  if (!pending_broker_.equals(saved_broker_) &&
      !(store && store->save && store->save(store->context, pending_broker_))) {
    cancel_broker_attempt();
    show_broker_feedback(TextId::mqtt_data_broker_save_failed);
    return;
  }
  saved_broker_ = pending_broker_;
  config_ = mqtt_data::with_broker(mqtt_data::configuration(), saved_broker_);
  settings_rejected_ = false;
  if (broker_attempt_replaced_link_) clear_entries();
  broker_attempt_ = BrokerAttempt::idle;
  broker_attempt_replaced_link_ = false;
  set_broker_input_enabled(true);
  lv_obj_add_flag(publish_status_, LV_OBJ_FLAG_HIDDEN);
  close_broker_settings();
  refresh_endpoint();
  refresh(true);
}

void MqttDataPage::cancel_broker_attempt() noexcept {
  if (broker_attempt_ == BrokerAttempt::idle) return;
  broker_attempt_ = BrokerAttempt::idle;
  if (broker_attempt_replaced_link_) {
    broker_attempt_replaced_link_ = false;
    if (config_.configured() && !settings_rejected_) request_subscription();
    else context_.mqtt_monitor->shutdown();
    clear_entries();
    rendered_ = false;
  }
  set_broker_input_enabled(true);
}

void MqttDataPage::show_broker_feedback(TextId id) noexcept {
  auto* label = broker_attempt_ != BrokerAttempt::idle && broker_progress_.message
      ? broker_progress_.message : broker_feedback_;
  if (generated::text(context_.locale, id) != lv_label_get_text(label)) {
    set_catalog_text(label, id);
  }
}

void MqttDataPage::set_broker_input_enabled(bool enabled) noexcept {
  if (broker_progress_.panel) {
    if (enabled) {
      lv_obj_add_flag(broker_progress_.panel, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(broker_form_, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(broker_form_, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(broker_progress_.panel, LV_OBJ_FLAG_HIDDEN);
    }
    return;
  }
  for (auto* widget : {broker_host_input_, broker_port_input_, subscribe_input_, publish_input_}) {
    if (enabled) lv_obj_clear_state(widget, LV_STATE_DISABLED);
    else lv_obj_add_state(widget, LV_STATE_DISABLED);
    hmi::ui::style_input_focus(widget, *context_.theme, enabled && widget == active_broker_field_);
  }
  for (std::size_t index = 0; index < keyboard_.key_count(); ++index) {
    auto* key = keyboard_.key_object(index);
    if (enabled) lv_obj_clear_state(key, LV_STATE_DISABLED);
    else lv_obj_add_state(key, LV_STATE_DISABLED);
  }
}

void MqttDataPage::focus_broker_field(lv_obj_t* field) noexcept {
  for (auto* input : {broker_host_input_, broker_port_input_, subscribe_input_, publish_input_}) {
    if (input == field) lv_obj_add_state(input, LV_STATE_FOCUSED);
    else lv_obj_clear_state(input, LV_STATE_FOCUSED);
    hmi::ui::style_input_focus(input, *context_.theme, input == field);
  }
  active_broker_field_ = field;
}

bool MqttDataPage::render_broker_keyboard() noexcept {
  const auto caption = [this](TextId id) { return generated::text(context_.locale, id).data(); };
  const hmi::ui::VirtualKeyboardCaptions captions{
      caption(TextId::text_input_keyboard_shift), caption(TextId::text_input_keyboard_symbol), nullptr,
      caption(TextId::text_input_keyboard_space), caption(TextId::text_input_keyboard_backspace),
      caption(TextId::mqtt_data_broker_connect),
  };
  return keyboard_.render(broker_keyboard_symbols_ ? hmi::text::KeyboardMode::symbol : hmi::text::KeyboardMode::latin,
                          broker_keyboard_shift_, captions);
}

void MqttDataPage::handle_broker_keyboard(void* context, const hmi::ui::VirtualKeyEvent& event) noexcept {
  auto& page = *static_cast<MqttDataPage*>(context);
  if (!page.active_broker_field_ || page.broker_attempt_ != BrokerAttempt::idle) return;
  using hmi::ui::VirtualKeyAction;
  switch (event.action) {
    case VirtualKeyAction::layout_character:
    case VirtualKeyAction::literal_character: {
      const auto codepoint = hmi::text::utf8::encode(event.codepoint);
      const char text[5] = {codepoint.bytes[0], codepoint.bytes[1], codepoint.bytes[2], codepoint.bytes[3], '\0'};
      page.handle_utf8_input(text);
      break;
    }
    case VirtualKeyAction::space: page.handle_utf8_input(" "); break;
    case VirtualKeyAction::backspace: page.handle_key(profiles::AppKey::backspace); break;
    case VirtualKeyAction::submit: page.apply_broker_settings(); break;
    case VirtualKeyAction::symbol:
      page.broker_keyboard_symbols_ = !page.broker_keyboard_symbols_;
      page.render_broker_keyboard();
      break;
    case VirtualKeyAction::shift:
      page.broker_keyboard_shift_ = !page.broker_keyboard_shift_;
      page.render_broker_keyboard();
      break;
    case VirtualKeyAction::language: break;
  }
}

bool MqttDataPage::handle_back() noexcept {
  if (!broker_settings_ || lv_obj_has_flag(broker_settings_, LV_OBJ_FLAG_HIDDEN)) return false;
  close_broker_settings();
  return true;
}

bool MqttDataPage::handle_utf8_input(const char* text) noexcept {
  if (!broker_settings_ || lv_obj_has_flag(broker_settings_, LV_OBJ_FLAG_HIDDEN) || !text) return false;
  if (broker_attempt_ != BrokerAttempt::idle) return true;
  if (active_broker_field_) lv_textarea_add_text(active_broker_field_, text);
  return true;
}

bool MqttDataPage::handle_key(profiles::AppKey key) noexcept {
  if (!broker_settings_ || lv_obj_has_flag(broker_settings_, LV_OBJ_FLAG_HIDDEN)) return false;
  if (broker_attempt_ != BrokerAttempt::idle) return true;
  auto* field = active_broker_field_;
  if (!field) return false;
  switch (key) {
    case profiles::AppKey::backspace: lv_textarea_del_char(field); break;
    case profiles::AppKey::cursor_left: lv_textarea_cursor_left(field); break;
    case profiles::AppKey::cursor_right: lv_textarea_cursor_right(field); break;
    case profiles::AppKey::enter: apply_broker_settings(); break;
  }
  return true;
}

void MqttDataPage::handle_broker_event(lv_event_t* event) {
  auto& page = *static_cast<MqttDataPage*>(lv_event_get_user_data(event));
  auto* target = lv_event_get_target(event);
  const auto code = lv_event_get_code(event);
  if (code == LV_EVENT_CLICKED && (target == page.broker_host_input_ || target == page.broker_port_input_ ||
                                  target == page.subscribe_input_ || target == page.publish_input_)) {
    page.focus_broker_field(target);
  } else if (code == LV_EVENT_CLICKED && target == page.cancel_button_) {
    page.close_broker_settings();
  }
}

}  // namespace hmi::samples::suite
