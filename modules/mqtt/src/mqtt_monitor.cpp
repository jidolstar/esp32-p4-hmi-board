#include "hmi/mqtt/mqtt_monitor.hpp"

#include <cstring>

namespace hmi::mqtt {
namespace {

// MQTT 3.1.1 broker가 반드시 받아야 하는 client ID 최대 길이다.
constexpr std::size_t kMaximumClientIdBytes = 23U;
constexpr std::uint32_t kMinimumReconnectDelayMs = 1000U;

// nullptr은 빈 문자열로 본다. 용량을 넘으면 출력을 바꾸지 않고 실패한다.
bool copy_text(char* output, std::size_t capacity, const char* input) noexcept {
  const char* source = input != nullptr ? input : "";
  const std::size_t length = std::strlen(source);
  if (length >= capacity) {
    return false;
  }
  std::memcpy(output, source, length + 1U);
  return true;
}

bool build_settings(const MqttSubscriptionRequest& request, const char* suffix,
                    MqttConnectionSettings& settings) noexcept {
  if (request.host == nullptr || request.host[0] == '\0' ||
      request.topic == nullptr || request.topic[0] == '\0' ||
      request.port == 0U || request.keepalive_seconds == 0U ||
      request.reconnect_delay_ms < kMinimumReconnectDelayMs) {
    return false;
  }
  const char* prefix =
      request.client_id_prefix != nullptr ? request.client_id_prefix : "";
  const std::size_t prefix_length = std::strlen(prefix);
  const std::size_t suffix_length = std::strlen(suffix);
  if (prefix_length + suffix_length == 0U ||
      prefix_length + suffix_length > kMaximumClientIdBytes) {
    return false;
  }
  if (!copy_text(settings.host, sizeof(settings.host), request.host) ||
      !copy_text(settings.topic, sizeof(settings.topic), request.topic) ||
      !copy_text(settings.username, sizeof(settings.username),
                 request.username) ||
      !copy_text(settings.password, sizeof(settings.password),
                 request.password)) {
    return false;
  }
  if (settings.username[0] == '\0' && settings.password[0] != '\0') return false;
  std::memcpy(settings.client_id, prefix, prefix_length);
  std::memcpy(settings.client_id + prefix_length, suffix, suffix_length);
  settings.client_id[prefix_length + suffix_length] = '\0';
  settings.port = request.port;
  settings.keepalive_seconds = request.keepalive_seconds;
  settings.reconnect_delay_ms = request.reconnect_delay_ms;
  return true;
}

bool same_settings(const MqttConnectionSettings& left,
                   const MqttConnectionSettings& right) noexcept {
  return std::strcmp(left.host, right.host) == 0 &&
         std::strcmp(left.client_id, right.client_id) == 0 &&
         std::strcmp(left.username, right.username) == 0 &&
         std::strcmp(left.password, right.password) == 0 &&
         std::strcmp(left.topic, right.topic) == 0 &&
         left.port == right.port &&
         left.keepalive_seconds == right.keepalive_seconds &&
         left.reconnect_delay_ms == right.reconnect_delay_ms;
}

// 끊긴 뒤 IP도 없으면 재연결보다 network 대기가 사용자에게 더 정확한 원인이다.
MqttMonitorState map_link_state(MqttLinkState state, bool has_ip) noexcept {
  switch (state) {
    case MqttLinkState::idle:
    case MqttLinkState::connecting:
      return MqttMonitorState::connecting;
    case MqttLinkState::subscribing:
      return MqttMonitorState::subscribing;
    case MqttLinkState::subscribed:
      return MqttMonitorState::receiving;
    case MqttLinkState::reconnecting:
      return has_ip ? MqttMonitorState::reconnecting
                    : MqttMonitorState::waiting_network;
  }
  return MqttMonitorState::connecting;
}

// 비밀번호가 담긴 설정은 stack에 남기지 않는다.
void secure_clear(MqttConnectionSettings& settings) noexcept {
  volatile char* cursor = settings.password;
  for (std::size_t index = 0U; index < sizeof(settings.password); ++index) {
    cursor[index] = '\0';
  }
}

}  // namespace

MqttMonitor::MqttMonitor(const MqttClientPort& client,
                         const MqttConnectivityPort& connectivity,
                         const char* client_id_suffix) noexcept
    : client_(client), connectivity_(connectivity) {
  if (client_id_suffix != nullptr) {
    std::size_t length = std::strlen(client_id_suffix);
    if (length >= sizeof(client_id_suffix_)) {
      length = sizeof(client_id_suffix_) - 1U;
    }
    std::memcpy(client_id_suffix_, client_id_suffix, length);
    client_id_suffix_[length] = '\0';
  }
}

MqttMonitor::~MqttMonitor() { shutdown(); }

MqttRequestResult MqttMonitor::request(const MqttSubscriptionRequest& request,
                                       std::uint32_t now_ms) noexcept {
  if (!client_.valid() || !connectivity_.valid()) {
    return MqttRequestResult::unavailable;
  }
  MqttConnectionSettings next{};
  if (!build_settings(request, client_id_suffix_, next)) {
    secure_clear(next);
    return MqttRequestResult::invalid_settings;
  }
  if (requested_ && same_settings(next, settings_)) {
    secure_clear(next);
    return MqttRequestResult::unchanged;
  }
  if (started_) {
    client_.stop(client_.context);
    started_ = false;
  }
  settings_ = next;
  secure_clear(next);
  requested_ = true;
  reset_messages();
  last_error_ = MqttLinkError::none;
  state_ = MqttMonitorState::inactive;
  ++revision_;
  tick(now_ms);
  return MqttRequestResult::accepted;
}

MqttRequestResult MqttMonitor::request(
    const MqttSubscriptionRequest& request) noexcept {
  return this->request(request, current_ms_);
}

bool MqttMonitor::accepts(const MqttSubscriptionRequest& request) const noexcept {
  if (!client_.valid() || !connectivity_.valid()) return false;
  MqttConnectionSettings candidate{};
  const bool valid = build_settings(request, client_id_suffix_, candidate);
  secure_clear(candidate);
  return valid;
}

void MqttMonitor::tick(std::uint32_t now_ms) noexcept {
  current_ms_ = now_ms;
  if (!requested_ || !client_.valid() || !connectivity_.valid()) {
    return;
  }
  const bool has_ip = connectivity_.has_ip(connectivity_.context);
  if (!started_) {
    if (!has_ip) {
      set_state(MqttMonitorState::waiting_network, last_error_);
      return;
    }
    if (state_ == MqttMonitorState::start_failed &&
        now_ms - start_failed_ms_ < settings_.reconnect_delay_ms) {
      return;
    }
    if (!client_.start(client_.context, settings_)) {
      start_failed_ms_ = now_ms;
      set_state(MqttMonitorState::start_failed, MqttLinkError::start_failed);
      return;
    }
    started_ = true;
    // 이전 연결에서 받은 generation을 새 구독의 수신으로 세지 않는다.
    observed_generation_ = client_.status(client_.context).message_generation;
  }

  const MqttLinkStatus status = client_.status(client_.context);
  if (status.message_generation != observed_generation_) {
    receive_messages(now_ms);
  }
  set_state(has_ip ? map_link_state(status.state, has_ip) : MqttMonitorState::waiting_network,
            status.last_error);
}

MqttPublishResult MqttMonitor::publish(std::string_view topic, const std::uint8_t* payload,
                                       std::size_t size) noexcept {
  if (client_.publish == nullptr) return MqttPublishResult::unavailable;
  if (!started_ || !connectivity_.has_ip(connectivity_.context)) {
    return MqttPublishResult::disconnected;
  }
  return client_.publish(client_.context, topic, payload, size);
}

void MqttMonitor::shutdown() noexcept {
  if (started_ && client_.valid()) {
    client_.stop(client_.context);
  }
  const bool changed = requested_ || started_;
  started_ = false;
  requested_ = false;
  state_ = MqttMonitorState::inactive;
  secure_clear(settings_);
  if (changed) {
    ++revision_;
  }
}

MqttMonitorSnapshot MqttMonitor::snapshot(std::uint32_t now_ms) const noexcept {
  MqttMonitorSnapshot value{};
  value.state = state_;
  value.last_error = last_error_;
  value.has_message = has_message_;
  value.payload_bytes = payload_bytes_;
  value.payload_total_bytes = payload_total_bytes_;
  value.payload_truncated = payload_total_bytes_ > payload_bytes_;
  value.message_count = message_count_;
  // 단조 tick의 차이만 사용하므로 uint32_t wraparound 뒤에도 경과 시간이 맞다.
  value.last_message_elapsed_ms = has_message_ ? now_ms - last_message_ms_ : 0U;
  value.revision = revision_;
  return value;
}

void MqttMonitor::set_state(MqttMonitorState state,
                            MqttLinkError error) noexcept {
  if (state_ == state && last_error_ == error) {
    return;
  }
  state_ = state;
  last_error_ = error;
  ++revision_;
}

void MqttMonitor::receive_messages(std::uint32_t now_ms) noexcept {
  // adapter queue에 밀린 메시지를 오래된 순서로 꺼낸다. queue보다 많이 밀렸으면 adapter가
  // 남긴 것만 받고, generation 차이로 놓친 수를 센다.
  for (std::size_t index = 0U; index < kMqttReceiveQueueCapacity; ++index) {
    MqttMessageInfo info{};
    if (!client_.copy_after(client_.context, observed_generation_, payload_,
                            sizeof(payload_), info) ||
        info.generation <= observed_generation_ ||
        info.copied_bytes > sizeof(payload_)) {
      return;
    }
    info.topic[sizeof(info.topic) - 1U] = '\0';
    message_count_ += info.generation - observed_generation_;
    observed_generation_ = info.generation;
    payload_bytes_ = info.copied_bytes;
    payload_total_bytes_ = info.total_bytes < info.copied_bytes
                               ? info.copied_bytes
                               : info.total_bytes;
    has_message_ = true;
    last_message_ms_ = now_ms;
    // 놓친 메시지가 있으면 sequence가 그만큼 건너뛰므로 화면이 누락을 구분할 수 있다.
    history_.append(message_count_, info.topic, payload_, payload_bytes_,
                    payload_total_bytes_, now_ms);
    ++revision_;
  }
}

void MqttMonitor::reset_messages() noexcept {
  std::memset(payload_, 0, sizeof(payload_));
  history_.clear();
  has_message_ = false;
  payload_bytes_ = 0U;
  payload_total_bytes_ = 0U;
  observed_generation_ = 0U;
  message_count_ = 0U;
  last_message_ms_ = 0U;
  start_failed_ms_ = 0U;
}

}  // namespace hmi::mqtt
