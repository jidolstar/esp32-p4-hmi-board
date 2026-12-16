#include "mqtt/winsock_mqtt_client.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstring>

#include "mqtt/mqtt_packet_codec.hpp"

namespace hmi::platform::windows::mqtt {
namespace {

using hmi::mqtt::kMqttPayloadCapacity;
using hmi::mqtt::kMqttTopicCapacity;
using hmi::mqtt::MqttClientPort;
using hmi::mqtt::MqttConnectionSettings;
using hmi::mqtt::MqttLinkError;
using hmi::mqtt::MqttLinkState;
using hmi::mqtt::MqttLinkStatus;
using hmi::mqtt::MqttMessageInfo;
using Clock = std::chrono::steady_clock;

constexpr std::uintptr_t kInvalidSocket =
    static_cast<std::uintptr_t>(INVALID_SOCKET);
constexpr std::uint16_t kSubscribePacketId = 1U;
// stop 요청을 빨리 관찰하도록 blocking 대기를 짧은 구간으로 나눈다.
constexpr std::uint32_t kWaitSliceMs = 200U;
constexpr std::uint32_t kConnectTimeoutMs = 5000U;
constexpr std::uint32_t kReplyTimeoutMs = 10000U;
// topic, packet ID와 표시 상한 payload까지 담는다. 그보다 긴 body는 읽어서 버린다.
constexpr std::size_t kBodyCapacity =
    2U + kMqttTopicCapacity + 2U + kMqttPayloadCapacity;
// CONNECT 최대 168 byte(client ID 23, 계정 63+63)와 SUBSCRIBE 최대 135 byte를 모두 담는다.
constexpr std::size_t kOutputCapacity = hmi::mqtt::kMqttTopicCapacity + hmi::mqtt::kMqttPayloadCapacity + 7U;
constexpr std::uint8_t kConnackBadCredentials = 4U;
constexpr std::uint8_t kConnackNotAuthorized = 5U;

enum class IoResult : std::uint8_t { ok, timeout, closed, stopped, error };

struct Packet {
  std::uint8_t header = 0U;
  std::uint32_t remaining = 0U;
  std::size_t available = 0U;
  std::uint8_t body[kBodyCapacity]{};
};

std::uint32_t elapsed_ms(Clock::time_point since) noexcept {
  const auto value = std::chrono::duration_cast<std::chrono::milliseconds>(
                         Clock::now() - since)
                         .count();
  return value < 0 ? 0U : static_cast<std::uint32_t>(value);
}

IoResult wait_readable(SOCKET socket_handle, std::uint32_t timeout_ms,
                       const std::atomic<bool>& stop) noexcept {
  const auto started = Clock::now();
  for (;;) {
    if (stop.load()) {
      return IoResult::stopped;
    }
    const std::uint32_t elapsed = elapsed_ms(started);
    if (elapsed >= timeout_ms) {
      return IoResult::timeout;
    }
    const std::uint32_t slice = std::min(kWaitSliceMs, timeout_ms - elapsed);
    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(socket_handle, &read_set);
    timeval timeout{0, static_cast<long>(slice * 1000U)};
    const int ready = select(0, &read_set, nullptr, nullptr, &timeout);
    if (ready > 0) {
      return IoResult::ok;
    }
    if (ready == SOCKET_ERROR) {
      return IoResult::error;
    }
  }
}

IoResult receive_exact(SOCKET socket_handle, std::uint8_t* output,
                       std::size_t length, std::uint32_t timeout_ms,
                       const std::atomic<bool>& stop) noexcept {
  const auto started = Clock::now();
  std::size_t received = 0U;
  while (received < length) {
    const std::uint32_t elapsed = elapsed_ms(started);
    if (elapsed >= timeout_ms) {
      return IoResult::timeout;
    }
    const IoResult ready = wait_readable(socket_handle, timeout_ms - elapsed, stop);
    if (ready != IoResult::ok) {
      return ready;
    }
    const std::size_t wanted = std::min<std::size_t>(length - received, INT_MAX);
    const int count = recv(socket_handle,
                           reinterpret_cast<char*>(output + received),
                           static_cast<int>(wanted), 0);
    if (count == 0) {
      return IoResult::closed;
    }
    if (count == SOCKET_ERROR) {
      if (WSAGetLastError() == WSAEWOULDBLOCK) {
        continue;
      }
      return IoResult::error;
    }
    received += static_cast<std::size_t>(count);
  }
  return IoResult::ok;
}

IoResult discard_exact(SOCKET socket_handle, std::size_t length,
                       std::uint32_t timeout_ms,
                       const std::atomic<bool>& stop) noexcept {
  std::uint8_t scratch[256];
  while (length != 0U) {
    const std::size_t chunk = std::min(length, sizeof(scratch));
    const IoResult result =
        receive_exact(socket_handle, scratch, chunk, timeout_ms, stop);
    if (result != IoResult::ok) {
      return result;
    }
    length -= chunk;
  }
  return IoResult::ok;
}

bool send_all(SOCKET socket_handle, const std::uint8_t* data,
              std::size_t length) noexcept {
  std::size_t sent = 0U;
  while (sent < length) {
    const int count = send(socket_handle,
                           reinterpret_cast<const char*>(data + sent),
                           static_cast<int>(length - sent), 0);
    if (count == SOCKET_ERROR || count == 0) {
      return false;
    }
    sent += static_cast<std::size_t>(count);
  }
  return true;
}

// 표시 상한을 넘는 body는 앞부분만 보관하고 나머지를 socket에서 비운다.
IoResult read_packet(SOCKET socket_handle, Packet& packet,
                     std::uint32_t timeout_ms, const std::atomic<bool>& stop,
                     bool& malformed) noexcept {
  malformed = false;
  IoResult result = receive_exact(socket_handle, &packet.header, 1U, timeout_ms, stop);
  if (result != IoResult::ok) {
    return result;
  }
  std::uint8_t length_bytes[4]{};
  for (std::size_t index = 0U; index < sizeof(length_bytes); ++index) {
    result = receive_exact(socket_handle, &length_bytes[index], 1U, timeout_ms, stop);
    if (result != IoResult::ok) {
      return result;
    }
    std::size_t used = 0U;
    const LengthDecode decoded = decode_remaining_length(
        length_bytes, index + 1U, packet.remaining, used);
    if (decoded == LengthDecode::complete) {
      packet.available = std::min<std::size_t>(packet.remaining, kBodyCapacity);
      result = receive_exact(socket_handle, packet.body, packet.available,
                             timeout_ms, stop);
      if (result != IoResult::ok) {
        return result;
      }
      return discard_exact(socket_handle, packet.remaining - packet.available,
                           timeout_ms, stop);
    }
    if (decoded == LengthDecode::malformed) {
      break;
    }
  }
  malformed = true;
  return IoResult::error;
}

MqttLinkError connack_error(std::uint8_t return_code) noexcept {
  return return_code == kConnackBadCredentials ||
                 return_code == kConnackNotAuthorized
             ? MqttLinkError::auth_rejected
             : MqttLinkError::connect_rejected;
}

bool start_thunk(void* context, const MqttConnectionSettings& settings) noexcept {
  return static_cast<WinsockMqttClient*>(context)->start(settings);
}

void stop_thunk(void* context) noexcept {
  static_cast<WinsockMqttClient*>(context)->stop();
}

MqttLinkStatus status_thunk(void* context) noexcept {
  return static_cast<WinsockMqttClient*>(context)->status();
}

bool copy_thunk(void* context, std::uint32_t after_generation, std::uint8_t* output,
                std::size_t capacity, MqttMessageInfo& info) noexcept {
  return static_cast<WinsockMqttClient*>(context)->copy_after(after_generation, output,
                                                              capacity, info);
}

}  // namespace

WinsockMqttClient::WinsockMqttClient() noexcept
    : active_socket_(kInvalidSocket) {
  WSADATA data{};
  winsock_ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

WinsockMqttClient::~WinsockMqttClient() {
  stop();
  std::memset(settings_.password, 0, sizeof(settings_.password));
  if (stop_event_ != nullptr) {
    CloseHandle(static_cast<HANDLE>(stop_event_));
  }
  if (winsock_ready_) {
    WSACleanup();
  }
}

MqttClientPort WinsockMqttClient::port() noexcept {
  return {this, &start_thunk, &stop_thunk, &status_thunk, &copy_thunk,
          [](void* self, std::string_view topic, const std::uint8_t* payload, std::size_t size) noexcept {
            return static_cast<WinsockMqttClient*>(self)->publish(topic, payload, size);
          }};
}

bool WinsockMqttClient::start(const MqttConnectionSettings& settings) noexcept {
  if (!winsock_ready_ || stop_event_ == nullptr) {
    return false;
  }
  stop();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    settings_ = settings;
    status_.state = MqttLinkState::connecting;
    status_.last_error = MqttLinkError::none;
    stop_requested_ = false;
  }
  ResetEvent(static_cast<HANDLE>(stop_event_));
  try {
    worker_ = std::thread([this] { run(); });
  } catch (...) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_.state = MqttLinkState::idle;
    status_.last_error = MqttLinkError::start_failed;
    return false;
  }
  return true;
}

void WinsockMqttClient::stop() noexcept {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_requested_ = true;
    // 진행 중인 recv와 send를 즉시 끝내도록 socket을 닫기 전 shutdown한다.
    if (active_socket_ != kInvalidSocket) {
      shutdown(static_cast<SOCKET>(active_socket_), SD_BOTH);
    }
  }
  if (stop_event_ != nullptr) {
    SetEvent(static_cast<HANDLE>(stop_event_));
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  std::lock_guard<std::mutex> lock(mutex_);
  status_.state = MqttLinkState::idle;
  outgoing_.clear();
}

hmi::mqtt::MqttPublishResult WinsockMqttClient::publish(
    std::string_view topic, const std::uint8_t* payload, std::size_t size) noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  return outgoing_.push(topic, payload, size,
                        status_.state == MqttLinkState::subscribed && !stop_requested_.load());
}

MqttLinkStatus WinsockMqttClient::status() const noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  return status_;
}

bool WinsockMqttClient::copy_after(std::uint32_t after_generation,
                                   std::uint8_t* output, std::size_t capacity,
                                   MqttMessageInfo& info) const noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  return messages_.copy_after(after_generation, output, capacity, info);
}

void WinsockMqttClient::run() noexcept {
  while (!stop_requested_.load()) {
    MqttLinkError previous = MqttLinkError::none;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      previous = status_.last_error;
    }
    // 새 연결이 성공하기 전까지 직전 실패 원인을 화면에 유지한다.
    set_link(MqttLinkState::connecting, previous);
    const MqttLinkError error = run_session();
    if (stop_requested_.load()) {
      break;
    }
    set_link(MqttLinkState::reconnecting,
             error == MqttLinkError::none ? MqttLinkError::connection_lost : error);
    if (wait_for_stop(settings_.reconnect_delay_ms)) {
      break;
    }
  }
}

MqttLinkError WinsockMqttClient::run_session() noexcept {
  char port_text[8]{};
  std::snprintf(port_text, sizeof(port_text), "%u",
                static_cast<unsigned>(settings_.port));
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  addrinfo* results = nullptr;
  if (getaddrinfo(settings_.host, port_text, &hints, &results) != 0 ||
      results == nullptr) {
    return MqttLinkError::resolve_failed;
  }

  const auto publish_socket = [this](SOCKET value) {
    std::lock_guard<std::mutex> lock(mutex_);
    active_socket_ = static_cast<std::uintptr_t>(value);
  };
  const auto close_socket = [this](SOCKET value) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      active_socket_ = kInvalidSocket;
    }
    closesocket(value);
  };

  SOCKET socket_handle = INVALID_SOCKET;
  for (addrinfo* entry = results; entry != nullptr && !stop_requested_.load();
       entry = entry->ai_next) {
    SOCKET candidate =
        socket(entry->ai_family, entry->ai_socktype, entry->ai_protocol);
    if (candidate == INVALID_SOCKET) {
      continue;
    }
    publish_socket(candidate);
    u_long non_blocking = 1U;
    ioctlsocket(candidate, FIONBIO, &non_blocking);
    bool connected =
        connect(candidate, entry->ai_addr, static_cast<int>(entry->ai_addrlen)) == 0;
    if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
      // 연결 대기도 짧게 나눠 stop 요청과 timeout을 함께 확인한다.
      const auto started = Clock::now();
      while (!stop_requested_.load() && elapsed_ms(started) < kConnectTimeoutMs) {
        fd_set write_set;
        fd_set error_set;
        FD_ZERO(&write_set);
        FD_ZERO(&error_set);
        FD_SET(candidate, &write_set);
        FD_SET(candidate, &error_set);
        timeval timeout{0, static_cast<long>(kWaitSliceMs * 1000U)};
        const int ready = select(0, nullptr, &write_set, &error_set, &timeout);
        if (ready == SOCKET_ERROR || FD_ISSET(candidate, &error_set)) {
          break;
        }
        if (ready > 0 && FD_ISSET(candidate, &write_set)) {
          int socket_error = 0;
          int length = sizeof(socket_error);
          connected = getsockopt(candidate, SOL_SOCKET, SO_ERROR,
                                 reinterpret_cast<char*>(&socket_error),
                                 &length) == 0 &&
                      socket_error == 0;
          break;
        }
      }
    }
    if (connected) {
      socket_handle = candidate;
      break;
    }
    close_socket(candidate);
  }
  freeaddrinfo(results);
  if (socket_handle == INVALID_SOCKET) {
    return stop_requested_.load() ? MqttLinkError::none
                                  : MqttLinkError::connect_failed;
  }

  // 작은 control packet만 보내므로 송신은 blocking으로 두고 수신은 select로 기다린다.
  u_long blocking = 0U;
  ioctlsocket(socket_handle, FIONBIO, &blocking);
  DWORD send_timeout = kConnectTimeoutMs;
  setsockopt(socket_handle, SOL_SOCKET, SO_SNDTIMEO,
             reinterpret_cast<const char*>(&send_timeout), sizeof(send_timeout));

  const auto finish = [&](MqttLinkError error) {
    close_socket(socket_handle);
    return stop_requested_.load() ? MqttLinkError::none : error;
  };
  const auto io_error = [](IoResult result, bool malformed) {
    if (malformed) {
      return MqttLinkError::protocol_error;
    }
    return result == IoResult::timeout ? MqttLinkError::protocol_error
                                       : MqttLinkError::connection_lost;
  };

  std::uint8_t output[kOutputCapacity]{};
  std::size_t length = encode_connect(settings_, output, sizeof(output));
  const bool connect_sent = length != 0U && send_all(socket_handle, output, length);
  std::memset(output, 0, sizeof(output));
  if (!connect_sent) {
    return finish(length == 0U ? MqttLinkError::protocol_error
                               : MqttLinkError::connection_lost);
  }

  Packet packet;
  bool malformed = false;
  IoResult result =
      read_packet(socket_handle, packet, kReplyTimeoutMs, stop_requested_, malformed);
  if (result != IoResult::ok) {
    return finish(io_error(result, malformed));
  }
  std::uint8_t return_code = 0U;
  if ((packet.header & 0xF0U) != kPacketConnack ||
      !parse_connack(packet.body, packet.available, return_code)) {
    return finish(MqttLinkError::protocol_error);
  }
  if (return_code != 0U) {
    return finish(connack_error(return_code));
  }

  set_link(MqttLinkState::subscribing, MqttLinkError::none);
  length = encode_subscribe(kSubscribePacketId, settings_.topic, output,
                            sizeof(output));
  if (length == 0U || !send_all(socket_handle, output, length)) {
    return finish(length == 0U ? MqttLinkError::protocol_error
                               : MqttLinkError::connection_lost);
  }

  const std::uint32_t keepalive_ms =
      static_cast<std::uint32_t>(settings_.keepalive_seconds) * 1000U;
  auto last_send = Clock::now();
  auto ping_sent = Clock::now();
  bool ping_pending = false;
  bool subscribed = false;
  hmi::mqtt::MqttPublication publication{};
  const auto subscribe_started = Clock::now();

  while (!stop_requested_.load()) {
    if (!subscribed && elapsed_ms(subscribe_started) >= kReplyTimeoutMs) {
      return finish(MqttLinkError::protocol_error);
    }
    if (!ping_pending && elapsed_ms(last_send) >= keepalive_ms / 2U) {
      length = encode_pingreq(output, sizeof(output));
      if (!send_all(socket_handle, output, length)) {
        return finish(MqttLinkError::connection_lost);
      }
      ping_pending = true;
      ping_sent = Clock::now();
      last_send = ping_sent;
    }
    if (ping_pending && elapsed_ms(ping_sent) >= keepalive_ms) {
      return finish(MqttLinkError::connection_lost);
    }

    bool send_publication = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      send_publication = outgoing_.pop(publication);
    }
    if (send_publication) {
      length = encode_publish(publication, output, sizeof(output));
      if (length == 0 || !send_all(socket_handle, output, length)) {
        return finish(MqttLinkError::connection_lost);
      }
      last_send = Clock::now();
    }
    result = wait_readable(socket_handle, kWaitSliceMs, stop_requested_);
    if (result == IoResult::timeout || result == IoResult::stopped) {
      continue;
    }
    if (result != IoResult::ok) {
      return finish(MqttLinkError::connection_lost);
    }
    result = read_packet(socket_handle, packet, kReplyTimeoutMs, stop_requested_,
                         malformed);
    if (result == IoResult::stopped) {
      continue;
    }
    if (result != IoResult::ok) {
      return finish(io_error(result, malformed));
    }

    const std::uint8_t type = static_cast<std::uint8_t>(packet.header & 0xF0U);
    if (type == kPacketSuback && !subscribed) {
      std::uint8_t granted = kSubackFailure;
      if (!parse_suback(packet.body, packet.available, kSubscribePacketId,
                        granted)) {
        return finish(MqttLinkError::protocol_error);
      }
      if (granted == kSubackFailure) {
        return finish(MqttLinkError::subscribe_rejected);
      }
      subscribed = true;
      set_link(MqttLinkState::subscribed, MqttLinkError::none);
    } else if (type == kPacketPublish) {
      PublishView view{};
      // QoS 0만 요청했으므로 broker는 QoS 2를 보낼 수 없다.
      if (!parse_publish(packet.header, packet.body, packet.available,
                         packet.remaining, view) ||
          view.qos == 2U) {
        return finish(MqttLinkError::protocol_error);
      }
      if (view.qos == 1U) {
        length = encode_puback(view.packet_id, output, sizeof(output));
        if (!send_all(socket_handle, output, length)) {
          return finish(MqttLinkError::connection_lost);
        }
        last_send = Clock::now();
      }
      store_message(view.topic, view.topic_length, view.payload,
                    view.payload_available, view.payload_total);
    } else if (type == kPacketPingresp) {
      ping_pending = false;
    }
  }

  length = encode_disconnect(output, sizeof(output));
  send_all(socket_handle, output, length);
  return finish(MqttLinkError::none);
}

void WinsockMqttClient::set_link(MqttLinkState state,
                                 MqttLinkError error) noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state != MqttLinkState::subscribed) outgoing_.clear();
  status_.state = state;
  status_.last_error = error;
}

void WinsockMqttClient::store_message(const std::uint8_t* topic,
                                      std::size_t topic_length,
                                      const std::uint8_t* payload,
                                      std::size_t available,
                                      std::uint32_t total) noexcept {
  std::lock_guard<std::mutex> lock(mutex_);
  status_.message_generation = messages_.push(reinterpret_cast<const char*>(topic),
                                              topic_length, payload, available, total);
}

bool WinsockMqttClient::wait_for_stop(std::uint32_t milliseconds) noexcept {
  // stop()이 event를 먼저 set해도 manual-reset이므로 대기 시작 전 통지를 놓치지 않는다.
  WaitForSingleObject(static_cast<HANDLE>(stop_event_), milliseconds);
  return stop_requested_.load();
}

}  // namespace hmi::platform::windows::mqtt
