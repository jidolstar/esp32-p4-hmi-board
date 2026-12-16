#include "pages/mqtt_data/mqtt_data_page.hpp"

#include <charconv>
#include <cstdio>
#include <cstring>

#include "generated/fixed_fonts.hpp"
#include "hmi/text/utf8.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"
#include "pages/mqtt_data/mqtt_data_view.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using namespace hmi::ui;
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

  const auto text = [&](lv_obj_t* parent, TextId id, TextRole role) -> lv_obj_t* {
    auto* label = hmi::ui::create_label(parent, theme, suite_text::resolve(context_.locale, id), role);
    return broker_captions_.add(label, id) ? label : nullptr;
  };
  const auto row = [&](lv_coord_t height) {
    return create_panel(panel, theme, PanelRole::plain,
        {LV_PCT(100), height, 0, 12, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  };
  auto* header = row(kInputModalHeaderHeight);
  cancel_button_ = create_action(header, theme, suite_text::resolve(context_.locale, TextId::mqtt_data_broker_cancel),
      ButtonVariant::kSecondary, &MqttDataPage::handle_broker_event, this, 140,
      kInputModalHeaderHeight, LV_EVENT_ALL).button;
  if (!cancel_button_ ||
      !broker_captions_.add(lv_obj_get_child(cancel_button_, 0), TextId::mqtt_data_broker_cancel) ||
      !text(header, TextId::mqtt_data_broker_dialog_title, TextRole::kTitle)) return false;

  const auto input = [&](lv_obj_t* fields, TextId label, const char* chars, uint32_t length, lv_coord_t width) {
    PanelLayout layout{width, LV_PCT(100), 0, 4, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER};
    layout.grow = width == 0 ? 1 : 0;
    auto* column = create_panel(fields, theme, PanelRole::plain, layout);
    if (!column) return static_cast<lv_obj_t*>(nullptr);
    if (!text(column, label, hmi::ui::TextRole::kBody)) return static_cast<lv_obj_t*>(nullptr);
    auto* field = create_input_field(column, theme, length, chars);
    if (!field) return field;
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

  broker_feedback_ = hmi::ui::create_label(panel, "", theme, TextRole::kMuted);
  if (!broker_feedback_) return false;
  configure_multiline(broker_feedback_, LV_PCT(100), kFeedbackHeight, 5);

  const auto keyboard_height = hmi::ui::input_modal_keyboard_height(panel);
  if (!keyboard_.create(panel, fonts_, theme, generated::fixed_font(
          generated::typography(TextId::text_input_keyboard_shift)),
          lv_obj_get_content_width(panel), keyboard_height)) return false;
  keyboard_.set_event_handler(&MqttDataPage::handle_broker_keyboard, this);
  if (!render_broker_keyboard()) return false;

  broker_progress_ = hmi::ui::create_progress_panel(broker_settings_, theme, 48);
  if (broker_progress_.panel) {
    auto* cancel = hmi::ui::create_button(broker_progress_.footer,
        generated::text(context_.locale, TextId::mqtt_data_broker_cancel).data(), theme,
        hmi::ui::ButtonVariant::kSecondary, [](lv_event_t* event) {
          if (lv_event_get_code(event) == LV_EVENT_CLICKED) {
            auto* page = static_cast<MqttDataPage*>(lv_event_get_user_data(event));
            page->close_broker_settings();
          }
        }, this);
    if (cancel && broker_captions_.add(lv_obj_get_child(cancel, 0), TextId::mqtt_data_broker_cancel)) {
      set_catalog_text(lv_obj_get_child(cancel, 0), TextId::mqtt_data_broker_cancel);
      lv_obj_set_size(cancel, 140, hmi::ui::kInputModalHeaderHeight);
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
    broker_captions_.clear();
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
  broker_feedback_id_ = TextId::count;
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
  const bool port_invalid = parsed.ec != std::errc{} || parsed.ptr != end || port == 0 || port > 65535;
  hmi::ui::set_input_invalid(broker_port_input_, port_invalid);
  hmi::mqtt::MqttBrokerSettings candidate;
  if (port_invalid ||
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
  broker_feedback_id_ = id;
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
  hmi::ui::set_input_invalid(broker_port_input_, false);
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
