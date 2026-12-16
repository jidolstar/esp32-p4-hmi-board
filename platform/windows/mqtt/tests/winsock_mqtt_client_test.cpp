#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "mqtt/mqtt_packet_codec.hpp"
#include "mqtt/winsock_mqtt_client.hpp"

namespace {

using hmi::mqtt::MqttConnectionSettings;
using hmi::mqtt::MqttLinkError;
using hmi::mqtt::MqttLinkState;
using hmi::mqtt::MqttLinkStatus;
using hmi::mqtt::MqttMessageInfo;
using hmi::platform::windows::mqtt::WinsockMqttClient;
using Clock = std::chrono::steady_clock;

struct ReceivedPacket {
  std::uint8_t header = 0U;
  std::vector<std::uint8_t> body;
};

bool receive_all(SOCKET socket_handle, std::uint8_t* output, std::size_t length) {
  std::size_t received = 0U;
  while (received < length) {
    const int count = recv(socket_handle, reinterpret_cast<char*>(output + received),
                           static_cast<int>(length - received), 0);
    if (count <= 0) {
      return false;
    }
    received += static_cast<std::size_t>(count);
  }
  return true;
}

bool read_packet(SOCKET socket_handle, ReceivedPacket& packet) {
  if (!receive_all(socket_handle, &packet.header, 1U)) {
    return false;
  }
  std::uint32_t remaining = 0U;
  std::uint32_t multiplier = 1U;
  for (int index = 0; index < 4; ++index) {
    std::uint8_t digit = 0U;
    if (!receive_all(socket_handle, &digit, 1U)) {
      return false;
    }
    remaining += static_cast<std::uint32_t>(digit & 0x7FU) * multiplier;
    if ((digit & 0x80U) == 0U) {
      packet.body.assign(remaining, 0U);
      return remaining == 0U ||
             receive_all(socket_handle, packet.body.data(), remaining);
    }
    multiplier *= 128U;
  }
  return false;
}

void send_bytes(SOCKET socket_handle, const std::vector<std::uint8_t>& bytes) {
  const int sent = send(socket_handle, reinterpret_cast<const char*>(bytes.data()),
                        static_cast<int>(bytes.size()), 0);
  assert(sent == static_cast<int>(bytes.size()));
}

std::vector<std::uint8_t> publish_packet(const std::string& topic,
                                         const std::string& payload,
                                         std::uint8_t qos = 0U,
                                         std::uint16_t packet_id = 0U) {
  std::vector<std::uint8_t> body;
  body.push_back(static_cast<std::uint8_t>(topic.size() >> 8U));
  body.push_back(static_cast<std::uint8_t>(topic.size() & 0xFFU));
  body.insert(body.end(), topic.begin(), topic.end());
  if (qos != 0U) {
    body.push_back(static_cast<std::uint8_t>(packet_id >> 8U));
    body.push_back(static_cast<std::uint8_t>(packet_id & 0xFFU));
  }
  body.insert(body.end(), payload.begin(), payload.end());
  std::uint8_t length[4]{};
  const std::size_t length_size =
      hmi::platform::windows::mqtt::encode_remaining_length(
          static_cast<std::uint32_t>(body.size()), length);
  std::vector<std::uint8_t> packet;
  packet.push_back(static_cast<std::uint8_t>(0x30U | (qos << 1U)));
  packet.insert(packet.end(), length, length + length_size);
  packet.insert(packet.end(), body.begin(), body.end());
  return packet;
}

// 한 test 동안 127.0.0.1 임의 port에서 정해진 대본대로 응답하는 broker다.
class FakeBroker {
 public:
  FakeBroker() {
    WSADATA data{};
    assert(WSAStartup(MAKEWORD(2, 2), &data) == 0);
    listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(listen_socket_ != INVALID_SOCKET);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0U;
    assert(bind(listen_socket_, reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) == 0);
    assert(listen(listen_socket_, 4) == 0);
    int length = sizeof(address);
    assert(getsockname(listen_socket_, reinterpret_cast<sockaddr*>(&address),
                       &length) == 0);
    port_ = ntohs(address.sin_port);
  }

  ~FakeBroker() {
    closesocket(listen_socket_);
    if (thread_.joinable()) {
      thread_.join();
    }
    WSACleanup();
  }

  [[nodiscard]] std::uint16_t port() const { return port_; }

  // handler는 연결 순번과 client socket을 받는다. 순번마다 새 연결을 accept한다.
  void serve(int connections, std::function<void(int, SOCKET)> handler) {
    thread_ = std::thread([this, connections, handler] {
      for (int index = 0; index < connections; ++index) {
        SOCKET client = accept(listen_socket_, nullptr, nullptr);
        if (client == INVALID_SOCKET) {
          return;
        }
        handler(index, client);
        closesocket(client);
      }
    });
  }

 private:
  SOCKET listen_socket_ = INVALID_SOCKET;
  std::uint16_t port_ = 0U;
  std::thread thread_;
};

MqttConnectionSettings client_settings(std::uint16_t port) {
  MqttConnectionSettings settings{};
  std::strcpy(settings.host, "127.0.0.1");
  std::strcpy(settings.client_id, "test-client");
  std::strcpy(settings.username, "user");
  std::strcpy(settings.password, "secret");
  std::strcpy(settings.topic, "site/data/1");
  settings.port = port;
  settings.keepalive_seconds = 30U;
  settings.reconnect_delay_ms = 1000U;
  return settings;
}

template <typename Predicate>
bool wait_until(WinsockMqttClient& client, std::uint32_t timeout_ms,
                Predicate predicate) {
  const auto started = Clock::now();
  while (Clock::now() - started < std::chrono::milliseconds(timeout_ms)) {
    if (predicate(client.status())) {
      return true;
    }
    // std::this_thread::sleep_for는 PATH의 오래된 MinGW runtime에 없는 nanosleep64를 요구한다.
    Sleep(20);
  }
  return false;
}

bool contains(const std::vector<std::uint8_t>& bytes, const char* text) {
  const std::size_t length = std::strlen(text);
  for (std::size_t index = 0U; index + length <= bytes.size(); ++index) {
    if (std::memcmp(bytes.data() + index, text, length) == 0) {
      return true;
    }
  }
  return false;
}

// CONNACK와 SUBACK까지 정상 응답하고 받은 CONNECT body를 돌려준다.
std::vector<std::uint8_t> accept_session(SOCKET client) {
  ReceivedPacket connect_packet;
  assert(read_packet(client, connect_packet));
  assert(connect_packet.header == 0x10U);
  send_bytes(client, {0x20U, 0x02U, 0x00U, 0x00U});
  ReceivedPacket subscribe_packet;
  assert(read_packet(client, subscribe_packet));
  assert(subscribe_packet.header == 0x82U);
  assert(contains(subscribe_packet.body, "site/data/1"));
  send_bytes(client, {0x90U, 0x03U, subscribe_packet.body[0],
                      subscribe_packet.body[1], 0x00U});
  return connect_packet.body;
}

void wait_for_close(SOCKET client) {
  ReceivedPacket packet;
  while (read_packet(client, packet)) {
  }
}

void test_subscribes_and_copies_latest_payload() {
  FakeBroker broker;
  std::vector<std::uint8_t> connect_body;
  broker.serve(1, [&](int, SOCKET client) {
    connect_body = accept_session(client);
    // JSON 한 건 뒤에 항목별 하위 topic 메시지를 연달아 보낸다.
    std::vector<std::uint8_t> burst =
        publish_packet("site/data/1", R"({"ad":3001,"d1":6.0})");
    for (const char* item : {"d1", "d2", "d3"}) {
      const auto packet = publish_packet(std::string("site/data/1/") + item,
                                         std::string("2") + item[1]);
      burst.insert(burst.end(), packet.begin(), packet.end());
    }
    send_bytes(client, burst);
    wait_for_close(client);
  });

  WinsockMqttClient client;
  assert(client.start(client_settings(broker.port())));
  assert(wait_until(client, 5000U, [](const MqttLinkStatus& status) {
    return status.state == MqttLinkState::subscribed &&
           status.message_generation >= 4U;
  }));
  std::uint8_t payload[512]{};
  MqttMessageInfo info{};
  assert(client.copy_after(0U, payload, sizeof(payload), info));
  assert(info.generation == 1U);
  assert(info.copied_bytes == 20U && info.total_bytes == 20U);
  assert(std::memcmp(payload, R"({"ad":3001,"d1":6.0})", 20U) == 0);
  assert(std::strcmp(info.topic, "site/data/1") == 0);
  // 같은 TCP 묶음으로 온 메시지도 순서와 topic을 잃지 않는다.
  for (std::uint32_t generation = 2U; generation <= 4U; ++generation) {
    assert(client.copy_after(generation - 1U, payload, sizeof(payload), info));
    assert(info.generation == generation);
    const std::string expected_topic =
        "site/data/1/d" + std::to_string(generation - 1U);
    assert(expected_topic == info.topic);
    assert(info.copied_bytes == 2U && payload[1] == '0' + (generation - 1U));
  }
  assert(!client.copy_after(4U, payload, sizeof(payload), info));

  const auto stop_started = Clock::now();
  client.stop();
  assert(Clock::now() - stop_started < std::chrono::seconds(2));
  assert(client.status().state == MqttLinkState::idle);

  // CONNECT flag 0xC2와 client ID, 계정이 들어 있어야 한다.
  assert(connect_body.size() > 10U && connect_body[7] == 0xC2U);
  assert(contains(connect_body, "test-client"));
  assert(contains(connect_body, "user"));
  assert(contains(connect_body, "secret"));
}

void test_reports_auth_rejection() {
  FakeBroker broker;
  broker.serve(1, [](int, SOCKET client) {
    ReceivedPacket connect_packet;
    assert(read_packet(client, connect_packet));
    send_bytes(client, {0x20U, 0x02U, 0x00U, 0x05U});
  });
  WinsockMqttClient client;
  assert(client.start(client_settings(broker.port())));
  assert(wait_until(client, 5000U, [](const MqttLinkStatus& status) {
    return status.state == MqttLinkState::reconnecting &&
           status.last_error == MqttLinkError::auth_rejected;
  }));
  client.stop();
}

void test_reconnects_acknowledges_qos1_and_truncates() {
  FakeBroker broker;
  std::atomic<bool> puback_seen{false};
  broker.serve(2, [&](int index, SOCKET client) {
    accept_session(client);
    if (index == 0) {
      send_bytes(client, publish_packet("site/data/1", std::string(700U, 'a'), 1U, 7U));
      ReceivedPacket ack;
      assert(read_packet(client, ack));
      puback_seen = ack.header == 0x40U && ack.body.size() == 2U &&
                    ack.body[0] == 0x00U && ack.body[1] == 0x07U;
      return;  // 연결을 끊어 client 재연결을 유도한다.
    }
    send_bytes(client, publish_packet("site/data/1", "again"));
    wait_for_close(client);
  });

  WinsockMqttClient client;
  assert(client.start(client_settings(broker.port())));
  assert(wait_until(client, 5000U, [](const MqttLinkStatus& status) {
    return status.message_generation >= 1U;
  }));
  std::uint8_t payload[512]{};
  MqttMessageInfo info{};
  assert(client.copy_after(0U, payload, sizeof(payload), info));
  assert(info.copied_bytes == 512U);
  assert(info.total_bytes == 700U);

  assert(wait_until(client, 8000U, [](const MqttLinkStatus& status) {
    return status.state == MqttLinkState::subscribed &&
           status.message_generation >= 2U;
  }));
  assert(puback_seen.load());
  assert(client.copy_after(1U, payload, sizeof(payload), info));
  assert(info.copied_bytes == 5U && std::memcmp(payload, "again", 5U) == 0);
  client.stop();
}

void test_reports_connect_failure() {
  std::uint16_t closed_port = 0U;
  {
    FakeBroker unused;
    closed_port = unused.port();
  }
  WinsockMqttClient client;
  assert(client.start(client_settings(closed_port)));
  assert(wait_until(client, 10000U, [](const MqttLinkStatus& status) {
    return status.state == MqttLinkState::reconnecting &&
           status.last_error == MqttLinkError::connect_failed;
  }));
  client.stop();
}

}  // namespace

int main() {
  test_subscribes_and_copies_latest_payload();
  test_reports_auth_rejection();
  test_reconnects_acknowledges_qos1_and_truncates();
  test_reports_connect_failure();
  return 0;
}
