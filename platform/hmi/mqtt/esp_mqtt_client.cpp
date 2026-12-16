#include "mqtt/esp_mqtt_client.hpp"

#include <mqtt_client.h>

#include <algorithm>
#include <cstring>

#if __has_include(<esp_tls_errors.h>)
#include <esp_tls_errors.h>
#endif

namespace hmi::platform::hmi_host::mqtt {
namespace {

using hmi::mqtt::MqttClientPort;
using hmi::mqtt::MqttConnectionSettings;
using hmi::mqtt::MqttLinkError;
using hmi::mqtt::MqttLinkState;
using hmi::mqtt::MqttLinkStatus;
using hmi::mqtt::MqttMessageInfo;

// 한 PUBLISH가 이보다 크면 esp-mqtt가 여러 DATA event로 나눠 준다.
constexpr int kMqttBufferBytes = 1024;
// 연결·송수신이 멈췄을 때 task가 포기하는 시간이다. stop 지연의 상한이기도 하다.
constexpr int kNetworkTimeoutMs = 5000;

bool start_thunk(void* context, const MqttConnectionSettings& settings) noexcept {
  return static_cast<EspMqttClient*>(context)->start(settings);
}

void stop_thunk(void* context) noexcept {
  static_cast<EspMqttClient*>(context)->stop();
}

MqttLinkStatus status_thunk(void* context) noexcept {
  return static_cast<EspMqttClient*>(context)->status();
}

bool copy_thunk(void* context, std::uint32_t after_generation, std::uint8_t* output,
                std::size_t capacity, MqttMessageInfo& info) noexcept {
  return static_cast<EspMqttClient*>(context)->copy_after(after_generation, output,
                                                          capacity, info);
}

bool connected_state(MqttLinkState state) noexcept {
  return state == MqttLinkState::subscribing ||
         state == MqttLinkState::subscribed;
}

MqttLinkError transport_error(const esp_mqtt_error_codes_t& error,
                              bool was_connected) noexcept {
#if defined(ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME)
  if (error.esp_tls_last_esp_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) {
    return MqttLinkError::resolve_failed;
  }
#endif
  return was_connected ? MqttLinkError::connection_lost
                       : MqttLinkError::connect_failed;
}

MqttLinkError refused_error(esp_mqtt_connect_return_code_t code) noexcept {
  return code == MQTT_CONNECTION_REFUSE_BAD_USERNAME ||
                 code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED
             ? MqttLinkError::auth_rejected
             : MqttLinkError::connect_rejected;
}

}  // namespace

EspMqttClient::~EspMqttClient() {
  stop();
  std::memset(settings_.password, 0, sizeof(settings_.password));
}

MqttClientPort EspMqttClient::port() noexcept {
  return {this, &start_thunk, &stop_thunk, &status_thunk, &copy_thunk,
          [](void* self, std::string_view topic, const std::uint8_t* payload, std::size_t size) noexcept {
            return static_cast<EspMqttClient*>(self)->publish(topic, payload, size);
          }};
}

bool EspMqttClient::start(const MqttConnectionSettings& settings) noexcept {
  stop();
  settings_ = settings;

  esp_mqtt_client_config_t config{};
  config.broker.address.hostname = settings_.host;
  config.broker.address.port = settings_.port;
  config.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  config.credentials.client_id = settings_.client_id;
  config.credentials.username =
      settings_.username[0] != '\0' ? settings_.username : nullptr;
  config.credentials.authentication.password =
      settings_.password[0] != '\0' ? settings_.password : nullptr;
  config.session.keepalive = settings_.keepalive_seconds;
  config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
  // 재연결 간격은 공통 설정 값을 사용해 Windows adapter와 같은 정책을 따른다.
  config.network.reconnect_timeout_ms =
      static_cast<int>(settings_.reconnect_delay_ms);
  config.network.timeout_ms = kNetworkTimeoutMs;
  config.buffer.size = kMqttBufferBytes;

  esp_mqtt_client_handle_t client = esp_mqtt_client_init(&config);
  if (client == nullptr) {
    set_link(MqttLinkState::idle, MqttLinkError::start_failed);
    return false;
  }
  set_link(MqttLinkState::connecting, MqttLinkError::none);
  client_ = client;
  if (esp_mqtt_client_register_event(client, MQTT_EVENT_ANY,
                                     &EspMqttClient::handle_event,
                                     this) != ESP_OK ||
      esp_mqtt_client_start(client) != ESP_OK) {
    esp_mqtt_client_destroy(client);
    client_ = nullptr;
    set_link(MqttLinkState::idle, MqttLinkError::start_failed);
    return false;
  }
  sender_done_ = xSemaphoreCreateBinaryStatic(&sender_done_storage_);
  sender_stopping_ = false;
  if (xTaskCreate(&EspMqttClient::publish_worker, "mqtt-send", 4096, this,
                  tskIDLE_PRIORITY + 1, &sender_) != pdPASS) {
    stop();
    set_link(MqttLinkState::idle, MqttLinkError::start_failed);
    return false;
  }
  return true;
}

void EspMqttClient::stop() noexcept {
  if (sender_ != nullptr) {
    taskENTER_CRITICAL(&mux_);
    sender_stopping_ = true;
    outgoing_.clear();
    taskEXIT_CRITICAL(&mux_);
    xTaskNotifyGive(sender_);
    xSemaphoreTake(sender_done_, portMAX_DELAY);
    sender_ = nullptr;
  }
  if (client_ != nullptr) {
    // destroy는 task를 멈추고 기다린다. 반환 뒤에는 handler가 더 호출되지 않는다.
    esp_mqtt_client_destroy(client_);
    client_ = nullptr;
  }
  taskENTER_CRITICAL(&mux_);
  outgoing_.clear();
  status_.state = MqttLinkState::idle;
  taskEXIT_CRITICAL(&mux_);
}

hmi::mqtt::MqttPublishResult EspMqttClient::publish(
    std::string_view topic, const std::uint8_t* payload, std::size_t size) noexcept {
  taskENTER_CRITICAL(&mux_);
  const auto result = outgoing_.push(topic, payload, size,
      sender_ != nullptr && status_.state == MqttLinkState::subscribed);
  taskEXIT_CRITICAL(&mux_);
  if (result == hmi::mqtt::MqttPublishResult::queued) xTaskNotifyGive(sender_);
  return result;
}

void EspMqttClient::publish_worker(void* context) {
  auto& self = *static_cast<EspMqttClient*>(context);
  hmi::mqtt::MqttPublication message{};
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    for (;;) {
      taskENTER_CRITICAL(&self.mux_);
      const bool stopping = self.sender_stopping_;
      const bool pending = !stopping && self.outgoing_.pop(message);
      taskEXIT_CRITICAL(&self.mux_);
      if (stopping) {
        xSemaphoreGive(self.sender_done_);
        vTaskDelete(nullptr);
        return;
      }
      if (!pending) break;
      // QoS 0 publish는 호출 task에서 송신하며, 연결이 끊긴 상태에서는 보관하지 않는다.
      // https://github.com/espressif/esp-mqtt/blob/6af4446a48ea7fa54948edc4e62277ed70abb6e1/include/mqtt_client.h
      const auto* payload = message.size == 0 ? nullptr : reinterpret_cast<const char*>(message.payload);
      esp_mqtt_client_publish(self.client_, message.topic, payload,
                              static_cast<int>(message.size), 0, 0);
    }
  }
}

MqttLinkStatus EspMqttClient::status() const noexcept {
  taskENTER_CRITICAL(&mux_);
  const MqttLinkStatus value = status_;
  taskEXIT_CRITICAL(&mux_);
  return value;
}

bool EspMqttClient::copy_after(std::uint32_t after_generation, std::uint8_t* output,
                               std::size_t capacity, MqttMessageInfo& info) const noexcept {
  taskENTER_CRITICAL(&mux_);
  const bool copied = messages_.copy_after(after_generation, output, capacity, info);
  taskEXIT_CRITICAL(&mux_);
  return copied;
}

void EspMqttClient::handle_event(void* argument, const char*, std::int32_t,
                                 void* data) {
  auto* self = static_cast<EspMqttClient*>(argument);
  if (self != nullptr && data != nullptr) {
    self->on_event(data);
  }
}

void EspMqttClient::on_event(void* data) noexcept {
  const auto* event = static_cast<esp_mqtt_event_handle_t>(data);
  const MqttLinkStatus current = status();
  switch (event->event_id) {
    case MQTT_EVENT_BEFORE_CONNECT:
      // 새 연결이 성공하기 전까지 직전 실패 원인을 화면에 유지한다.
      set_link(MqttLinkState::connecting, current.last_error);
      break;
    case MQTT_EVENT_CONNECTED:
      set_link(MqttLinkState::subscribing, MqttLinkError::none);
      if (esp_mqtt_client_subscribe_single(event->client, settings_.topic, 0) < 0) {
        set_link(MqttLinkState::subscribing, MqttLinkError::protocol_error);
      }
      break;
    case MQTT_EVENT_SUBSCRIBED: {
      const bool failed =
          (event->error_handle != nullptr &&
           event->error_handle->error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED) ||
          (event->data != nullptr && event->data_len >= 1 &&
           static_cast<std::uint8_t>(event->data[0]) == 0x80U);
      set_link(failed ? MqttLinkState::subscribing : MqttLinkState::subscribed,
               failed ? MqttLinkError::subscribe_rejected : MqttLinkError::none);
      break;
    }
    case MQTT_EVENT_DATA:
      receive_chunk(event->topic, event->topic_len, event->data, event->data_len,
                    event->current_data_offset, event->total_data_len);
      break;
    case MQTT_EVENT_ERROR: {
      MqttLinkError error = MqttLinkError::connect_failed;
      if (event->error_handle != nullptr) {
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
          error = refused_error(event->error_handle->connect_return_code);
        } else if (event->error_handle->error_type ==
                   MQTT_ERROR_TYPE_TCP_TRANSPORT) {
          error = transport_error(*event->error_handle,
                                  connected_state(current.state));
        }
      }
      set_link(MqttLinkState::reconnecting, error);
      break;
    }
    case MQTT_EVENT_DISCONNECTED: {
      // ERROR event가 먼저 기록한 구체적인 원인을 연결 끊김으로 덮지 않는다.
      MqttLinkError error = current.last_error;
      if (connected_state(current.state)) {
        error = MqttLinkError::connection_lost;
      } else if (error == MqttLinkError::none) {
        error = MqttLinkError::connect_failed;
      }
      set_link(MqttLinkState::reconnecting, error);
      break;
    }
    default:
      break;
  }
}

void EspMqttClient::receive_chunk(const char* topic, int topic_length, const char* data,
                                  int length, int offset, int total) noexcept {
  // 빈 payload는 data가 nullptr일 수 있지만 수신 한 건으로 센다.
  if ((data == nullptr && length != 0) || length < 0 || offset < 0 ||
      total < 0 || offset > total || length > total - offset) {
    return;
  }
  if (offset == 0) {
    staging_total_ = static_cast<std::uint32_t>(total);
    staging_copied_ = 0U;
    const std::size_t topic_copy =
        topic == nullptr || topic_length <= 0
            ? 0U
            : std::min<std::size_t>(static_cast<std::size_t>(topic_length),
                                    sizeof(staging_topic_) - 1U);
    if (topic_copy != 0U) {
      std::memcpy(staging_topic_, topic, topic_copy);
    }
    staging_topic_length_ = static_cast<std::uint16_t>(topic_copy);
  }
  // 표시 상한 밖의 byte는 버리고 전체 크기만 남긴다.
  if (static_cast<std::size_t>(offset) < sizeof(staging_)) {
    const std::size_t copied = std::min<std::size_t>(
        static_cast<std::size_t>(length),
        sizeof(staging_) - static_cast<std::size_t>(offset));
    if (copied != 0U) {
      std::memcpy(staging_ + offset, data, copied);
    }
    staging_copied_ = static_cast<std::uint16_t>(
        std::max<std::size_t>(staging_copied_, offset + copied));
  }
  if (offset + length < total) {
    return;
  }
  taskENTER_CRITICAL(&mux_);
  status_.message_generation =
      messages_.push(staging_topic_, staging_topic_length_, staging_, staging_copied_,
                     staging_total_);
  taskEXIT_CRITICAL(&mux_);
}

void EspMqttClient::set_link(MqttLinkState state, MqttLinkError error) noexcept {
  taskENTER_CRITICAL(&mux_);
  if (state != MqttLinkState::subscribed) outgoing_.clear();
  status_.state = state;
  status_.last_error = error;
  taskEXIT_CRITICAL(&mux_);
}

}  // namespace hmi::platform::hmi_host::mqtt
