#include "pages/mqtt_data/mqtt_data_view.hpp"

namespace hmi::samples::suite::mqtt_data {
namespace {

using hmi::mqtt::MqttLinkError;
using hmi::mqtt::MqttMonitorState;
using TextId = generated::TextId;

}  // namespace

StatusKind status_kind(const StatusInput& input,
                       const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept {
  if (!input.monitor_available) {
    return StatusKind::unavailable;
  }
  if (!input.configured) {
    return StatusKind::not_configured;
  }
  if (input.settings_rejected) {
    return StatusKind::invalid_settings;
  }
  switch (snapshot.state) {
    case MqttMonitorState::inactive:
    case MqttMonitorState::connecting:
      return StatusKind::connecting;
    case MqttMonitorState::waiting_network:
      return StatusKind::waiting_network;
    case MqttMonitorState::subscribing:
      return StatusKind::subscribing;
    case MqttMonitorState::receiving:
      return snapshot.has_message ? StatusKind::receiving
                                  : StatusKind::waiting_message;
    case MqttMonitorState::reconnecting:
      return StatusKind::reconnecting;
    case MqttMonitorState::start_failed:
      return StatusKind::start_failed;
  }
  return StatusKind::connecting;
}

TextId status_text(StatusKind kind) noexcept {
  switch (kind) {
    case StatusKind::unavailable:
      return TextId::mqtt_data_status_unavailable;
    case StatusKind::not_configured:
      return TextId::mqtt_data_status_not_configured;
    case StatusKind::invalid_settings:
      return TextId::mqtt_data_status_invalid_settings;
    case StatusKind::waiting_network:
      return TextId::mqtt_data_status_waiting_network;
    case StatusKind::connecting:
      return TextId::mqtt_data_status_connecting;
    case StatusKind::subscribing:
      return TextId::mqtt_data_status_subscribing;
    case StatusKind::waiting_message:
      return TextId::mqtt_data_status_waiting_message;
    case StatusKind::receiving:
      return TextId::mqtt_data_status_receiving;
    case StatusKind::reconnecting:
      return TextId::mqtt_data_status_reconnecting;
    case StatusKind::start_failed:
      return TextId::mqtt_data_status_start_failed;
  }
  return TextId::mqtt_data_status_connecting;
}

bool shows_error(StatusKind kind, MqttLinkError error) noexcept {
  if (error == MqttLinkError::none) {
    return false;
  }
  return kind == StatusKind::waiting_network || kind == StatusKind::connecting ||
         kind == StatusKind::subscribing || kind == StatusKind::reconnecting ||
         kind == StatusKind::start_failed;
}

TextId error_text(MqttLinkError error) noexcept {
  switch (error) {
    case MqttLinkError::none:
      return TextId::count;
    case MqttLinkError::resolve_failed:
      return TextId::mqtt_data_error_resolve_failed;
    case MqttLinkError::connect_failed:
      return TextId::mqtt_data_error_connect_failed;
    case MqttLinkError::auth_rejected:
      return TextId::mqtt_data_error_auth_rejected;
    case MqttLinkError::connect_rejected:
      return TextId::mqtt_data_error_connect_rejected;
    case MqttLinkError::subscribe_rejected:
      return TextId::mqtt_data_error_subscribe_rejected;
    case MqttLinkError::protocol_error:
      return TextId::mqtt_data_error_protocol_error;
    case MqttLinkError::connection_lost:
      return TextId::mqtt_data_error_connection_lost;
    case MqttLinkError::start_failed:
      return TextId::mqtt_data_error_start_failed;
  }
  return TextId::count;
}

std::size_t to_display_text(const std::uint8_t* payload, std::size_t length,
                            char* output, std::size_t capacity) noexcept {
  if (output == nullptr || capacity == 0U) {
    return 0U;
  }
  std::size_t written = 0U;
  for (std::size_t index = 0U;
       payload != nullptr && index < length && written + 1U < capacity; ++index) {
    const std::uint8_t value = payload[index];
    if (value == '\r') {
      continue;
    }
    if (value == '\n' || (value >= 0x20U && value <= 0x7EU)) {
      output[written++] = static_cast<char>(value);
    } else if (value == '\t') {
      output[written++] = ' ';
    } else {
      output[written++] = '?';
    }
  }
  output[written] = '\0';
  return written;
}

}  // namespace hmi::samples::suite::mqtt_data
