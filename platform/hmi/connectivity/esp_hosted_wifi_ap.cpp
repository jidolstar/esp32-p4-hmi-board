#include "connectivity/esp_hosted_wifi_ap.hpp"

#include <Arduino.h>
#include <SHA1Builder.h>
#include <WiFi.h>
#include <base64.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <strings.h>

#include <algorithm>
#include <cerrno>

#include <cstdio>
#include <cstring>
#include <new>

#include "connectivity/esp_hosted_wifi_common.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"

namespace hmi::platform::connectivity {
namespace {

constexpr std::size_t kHttpHeaderBytes = 768U;
constexpr std::size_t kSocketBufferBytes =
    hmi::connectivity::kWifiApWebMaximumFrameBytes + 16U;
constexpr char kWebSocketGuid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

constexpr std::uint32_t kRequestTimeoutMs = 5000U;
constexpr std::size_t kHttpChunkBytes = 2048U;

// ESP-IDF v5.5.4 TCP 예제의 socket → bind → listen 순서를 따른다. AP IPv4를
// 수신 주소로 지정해 STA 주소의 포트는 열지 않는다. Hosted AP의 수신 경로는
// lwIP 인터페이스 인덱스로 제한하지 않고 비차단으로 처리한다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/examples/protocols/sockets/tcp_server/main/tcp_server.c
int open_listener(const IPAddress& address, esp_netif_t* ap_netif) {
  if (ap_netif == nullptr) {
    return -1;
  }
  const int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd < 0) {
    return -1;
  }
  const int reuse = 1;
  sockaddr_in endpoint{};
  endpoint.sin_family = AF_INET;
  endpoint.sin_port = htons(80);
  endpoint.sin_addr.s_addr = static_cast<std::uint32_t>(address);
  if (lwip_setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0 ||
      lwip_fcntl(fd, F_SETFL, O_NONBLOCK) != 0 ||
      lwip_bind(fd, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) != 0 ||
      lwip_listen(fd, hmi::connectivity::kWifiApWebMaximumClients + 1U) != 0) {
    const int error = errno;
    lwip_close(fd);
    Serial.printf("[wifi-ap] listen failed errno=%d\n", error);
    return -1;
  }
  esp_netif_dhcp_status_t dhcp_status{};
  const esp_err_t dhcp_result = esp_netif_dhcps_get_status(ap_netif, &dhcp_status);
  Serial.printf("[wifi-ap] listener bind=ap-ipv4 port=80 dhcp=%s\n",
                dhcp_result == ESP_OK && dhcp_status == ESP_NETIF_DHCP_STARTED ? "started" : "unavailable");
  return fd;
}

void log_session(const char* event, const char* ip) {
  constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  Serial.printf("[wifi-ap] %s ipv4=%s heap=%u min_heap=%u\n", event, ip,
                static_cast<unsigned>(heap_caps_get_free_size(caps)),
                static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)));
}

const char* find_header_value(const char* request, const char* name) noexcept {
  const auto name_size = std::strlen(name);
  for (const char* end = std::strstr(request, "\r\n"); end != nullptr;) {
    const char* line = end + 2;
    end = std::strstr(line, "\r\n");
    if (end == nullptr || line == end) {
      break;
    }
    if (static_cast<std::size_t>(end - line) > name_size &&
        strncasecmp(line, name, name_size) == 0) {
      line += name_size;
      while (*line == ' ' || *line == '\t') {
        ++line;
      }
      return line;
    }
  }
  return nullptr;
}

}  // namespace

class EspHostedWifiAp::Impl {
 public:
  ~Impl() { stop(); }

  void attach_web_controller(
      hmi::connectivity::WifiApWebController* controller) noexcept {
    web_controller_ = controller;
  }

  bool start(const hmi::connectivity::WifiApConfig& config) {
    using hmi::connectivity::WifiApPortState;
    if (state_ != WifiApPortState::off || web_controller_ == nullptr ||
        config.ssid_length == 0U || config.password_length < 8U ||
        !detail::ensure_esp_hosted_pins()) {
      return false;
    }
    state_ = WifiApPortState::starting;
    WiFi.persistent(false);
    // AP+STA 모드는 기존 STA 비트를 보존한다. 종료 시에는 AP 비트만 내린다.
    // https://github.com/espressif/arduino-esp32/blob/3.3.9/libraries/WiFi/src/WiFiGeneric.cpp
    if (!WiFi.mode(WIFI_AP_STA) ||
        !WiFi.softAP(config.ssid, config.password, 1, 0,
                     hmi::connectivity::kWifiApWebMaximumClients, false, WIFI_AUTH_WPA2_PSK)) {
      return fail_start("radio");
    }

    const IPAddress address = WiFi.softAPIP();
    if (static_cast<std::uint32_t>(address) == 0U) {
      return fail_start("address");
    }
    listener_ = open_listener(address, WiFi.AP.netif());
    if (listener_ < 0) {
      return fail_start("listener");
    }
    std::snprintf(ipv4_, sizeof(ipv4_), "%u.%u.%u.%u",
                  static_cast<unsigned>(address[0]), static_cast<unsigned>(address[1]),
                  static_cast<unsigned>(address[2]), static_cast<unsigned>(address[3]));
    next_client_id_ = 1U;
    diagnostic_events_left_ = 16U;
    last_broadcast_revision_ = 0U;
    last_client_sample_ms_ = millis() - 200U;
    state_ = WifiApPortState::ready;
    log_session("ready", ipv4_);
    return true;
  }

  void stop() {
    using hmi::connectivity::WifiApPortState;
    if (state_ == WifiApPortState::off) {
      return;
    }
    for (SocketSlot& slot : slots_) {
      close_slot(slot);
    }
    if (listener_ >= 0) {
      lwip_close(listener_);
      listener_ = -1;
    }
    client_count_ = 0U;
    ipv4_[0] = '\0';
    const bool stopped = WiFi.enableAP(false);
    state_ = stopped ? WifiApPortState::off : WifiApPortState::failed;
    log_session(stopped ? "stopped" : "stop failed", "-");
  }

  void poll() {
    if (listener_ < 0) {
      return;
    }
    const auto now = millis();
    accept_client(now);
    for (SocketSlot& slot : slots_) {
      service_slot(slot, now);
    }
    process_commands();
    // 접속 인원 조회는 C6 RPC다. 웹 소켓 I/O와 달리 매 UI 루프에서 호출하지 않는다.
    if (now - last_client_sample_ms_ >= 200U) {
      const auto clients = WiFi.softAPgetStationNum();
      if (clients != client_count_) {
        client_count_ = clients;
        Serial.printf("[wifi-ap] associated=%u\n", static_cast<unsigned>(client_count_));
      }
      last_client_sample_ms_ = now;
    }
  }

  [[nodiscard]] hmi::connectivity::WifiApPortSnapshot snapshot() const noexcept {
    return {state_, client_count_, listener_ >= 0};
  }

  void copy_ipv4(char* output, const std::size_t capacity) const noexcept {
    if (output == nullptr || capacity == 0U) {
      return;
    }
    std::strncpy(output, ipv4_, capacity - 1U);
    output[capacity - 1U] = '\0';
  }

 private:
  // 수신 헤더와 송신 헤더는 같은 버퍼를 쓴다. 웹 번들은 플래시의 정적 데이터를
  // 참조하며 소켓마다 복사하지 않는다.
  struct SocketSlot {
    int fd = -1;
    std::uint32_t id = 0U;
    std::uint32_t opened_ms = 0U;
    std::size_t size = 0U;
    std::size_t sent = 0U;
    const char* response_body = nullptr;
    std::size_t response_size = 0U;
    bool responding = false;
    bool websocket = false;
    char buffer[kHttpHeaderBytes + 1U]{};
  };
  static_assert(sizeof(SocketSlot) <= 848U, "AP HTTP and WebSocket must share a bounded buffer");

  bool fail_start(const char* stage) {
    Serial.printf("[wifi-ap] start failed stage=%s\n", stage);
    // 런타임이 실패를 처리하며 AP와 소켓을 정리한다.
    state_ = hmi::connectivity::WifiApPortState::failed;
    return false;
  }

  // 처음 수신된 연결만 진단한다. 요청 전문과 세션 자격 정보는 로그에 넣지 않는다.
  void trace_request(const char* stage, const std::uint32_t id) {
    if (diagnostic_events_left_ != 0U) {
      --diagnostic_events_left_;
      Serial.printf("[wifi-ap] %s client=%lu\n", stage, static_cast<unsigned long>(id));
    }
  }

  void accept_client(const std::uint32_t now) {
    const int fd = lwip_accept(listener_, nullptr, nullptr);
    if (fd < 0) {
      return;
    }
    const int enabled = 1;
    const int idle_seconds = 10;
    const int interval_seconds = 3;
    const int probes = 3;
    lwip_setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof(enabled));
    lwip_setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &enabled, sizeof(enabled));
    lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle_seconds, sizeof(idle_seconds));
    lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval_seconds, sizeof(interval_seconds));
    lwip_setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &probes, sizeof(probes));
    for (SocketSlot& slot : slots_) {
      if (slot.fd < 0) {
        slot.fd = fd;
        slot.id = next_client_id_++;
        if (next_client_id_ == 0U) {
          next_client_id_ = 1U;
        }
        slot.opened_ms = now;
        trace_request("tcp accepted", slot.id);
        return;
      }
    }
    lwip_close(fd);
  }

  void close_slot(SocketSlot& slot) {
    if (slot.fd < 0) {
      return;
    }
    if (web_controller_ != nullptr && slot.websocket) {
      web_controller_->close_web_client(slot.id);
    }
    lwip_close(slot.fd);
    slot = {};
  }

  void write_http(SocketSlot& slot, const char* status,
                  const char* content_type, const char* body,
                  const std::size_t body_size) {
    const int written = std::snprintf(
        slot.buffer, sizeof(slot.buffer),
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
        status, content_type, static_cast<unsigned>(body_size));
    if (written <= 0 || static_cast<std::size_t>(written) >= sizeof(slot.buffer)) {
      close_slot(slot);
      return;
    }
    slot.size = static_cast<std::size_t>(written);
    slot.sent = 0U;
    slot.response_body = body;
    slot.response_size = body_size;
    slot.responding = true;
  }

  void service_http_response(SocketSlot& slot) {
    const auto total = slot.size + slot.response_size;
    const bool header_pending = slot.sent < slot.size;
    const auto offset = header_pending ? slot.sent : slot.sent - slot.size;
    const char* data = header_pending ? slot.buffer : slot.response_body;
    const auto remaining = (header_pending ? slot.size : slot.response_size) - offset;
    const int sent = lwip_send(slot.fd, data + offset, std::min(remaining, kHttpChunkBytes),
                               MSG_DONTWAIT);
    if (sent > 0) {
      slot.sent += static_cast<std::size_t>(sent);
    }
    if (slot.sent == total || (sent <= 0 && errno != EWOULDBLOCK && errno != EAGAIN)) {
      close_slot(slot);
    }
  }

  void service_slot(SocketSlot& slot, const std::uint32_t now) {
    if (slot.fd < 0) {
      return;
    }
    if (now - slot.opened_ms >= kRequestTimeoutMs &&
        (!slot.websocket || !authenticated(slot.id))) {
      trace_request(slot.responding ? "http send timeout" : "request timeout", slot.id);
      close_slot(slot);
      return;
    }
    if (slot.responding) {
      service_http_response(slot);
      return;
    }
    const std::size_t limit = slot.websocket ? kSocketBufferBytes : kHttpHeaderBytes;
    const int received = lwip_recv(slot.fd, slot.buffer + slot.size, limit - slot.size,
                                   MSG_DONTWAIT);
    if (received <= 0) {
      if (received == 0 || (errno != EWOULDBLOCK && errno != EAGAIN)) {
        close_slot(slot);
      }
      return;
    }
    slot.size += static_cast<std::size_t>(received);
    slot.buffer[slot.size] = '\0';
    if (slot.websocket) {
      service_websocket_frames(slot);
    } else if (slot.size >= 3U && static_cast<unsigned char>(slot.buffer[0]) == 0x16U &&
               slot.buffer[1] == 0x03) {
      trace_request("TLS received on HTTP port", slot.id);
      close_slot(slot);
    } else if (std::strstr(slot.buffer, "\r\n\r\n") != nullptr) {
      service_http(slot);
    } else if (slot.size == limit) {
      constexpr char kLarge[] = "request header too large\n";
      write_http(slot, "431 Request Header Fields Too Large", "text/plain",
                 kLarge, sizeof(kLarge) - 1U);
    }
  }

  void service_http(SocketSlot& slot) {
    char method[8]{};
    char path[128]{};
    if (std::sscanf(slot.buffer, "%7s %127s", method, path) != 2) {
      constexpr char kBad[] = "bad request\n";
      write_http(slot, "400 Bad Request", "text/plain", kBad,
                 sizeof(kBad) - 1U);
      return;
    }
    const char* upgrade_header = find_header_value(slot.buffer, "Upgrade:");
    const bool upgrade = upgrade_header != nullptr &&
                         strncasecmp(upgrade_header, "websocket\r\n", 11U) == 0;
    const auto route = hmi::connectivity::wifi_ap_web_route(method, path, upgrade);
    using hmi::connectivity::WifiApWebHttpRoute;
    trace_request(route == WifiApWebHttpRoute::health ? "http health" : "http received", slot.id);
    switch (route) {
      case WifiApWebHttpRoute::bundle:
        if (web_controller_ == nullptr ||
            web_controller_->web_bundle() == nullptr) {
          constexpr char kUnavailable[] = "web control unavailable\n";
          write_http(slot, "503 Service Unavailable", "text/plain",
                     kUnavailable, sizeof(kUnavailable) - 1U);
        } else {
          write_http(slot, "200 OK", "text/html; charset=utf-8",
                     web_controller_->web_bundle(),
                     web_controller_->web_bundle_size());
        }
        return;
      case WifiApWebHttpRoute::favicon:
        write_http(slot, "204 No Content", "image/x-icon", nullptr, 0U);
        return;
      case WifiApWebHttpRoute::health: {
        constexpr char kHealth[] = "ok\n";
        write_http(slot, "200 OK", "text/plain", kHealth,
                   sizeof(kHealth) - 1U);
        return;
      }
      case WifiApWebHttpRoute::websocket:
        if (!upgrade_websocket(slot) && !slot.responding) {
          close_slot(slot);
        }
        return;
      case WifiApWebHttpRoute::method_not_allowed: {
        constexpr char kMethod[] = "method not allowed\n";
        write_http(slot, "405 Method Not Allowed", "text/plain",
                   kMethod, sizeof(kMethod) - 1U);
        break;
      }
      case WifiApWebHttpRoute::bad_upgrade: {
        constexpr char kUpgrade[] = "websocket upgrade required\n";
        write_http(slot, "426 Upgrade Required", "text/plain",
                   kUpgrade, sizeof(kUpgrade) - 1U);
        break;
      }
      case WifiApWebHttpRoute::not_found: {
        constexpr char kMissing[] = "not found\n";
        write_http(slot, "404 Not Found", "text/plain", kMissing,
                   sizeof(kMissing) - 1U);
        break;
      }
    }
  }

  bool upgrade_websocket(SocketSlot& slot) {
    if (web_controller_ == nullptr ||
        !web_controller_->open_web_client(slot.id)) {
      constexpr char kBusy[] = "websocket unavailable\n";
      write_http(slot, "503 Service Unavailable", "text/plain", kBusy,
                 sizeof(kBusy) - 1U);
      return false;
    }
    const char* value = find_header_value(slot.buffer, "Sec-WebSocket-Key:");
    if (value == nullptr) {
      web_controller_->close_web_client(slot.id);
      constexpr char kBad[] = "missing websocket key\n";
      write_http(slot, "400 Bad Request", "text/plain", kBad,
                 sizeof(kBad) - 1U);
      return false;
    }
    const char* end = std::strstr(value, "\r\n");
    if (end == nullptr || end == value ||
        static_cast<std::size_t>(end - value) > 64U) {
      web_controller_->close_web_client(slot.id);
      return false;
    }
    char joined[128]{};
    const std::size_t key_size = static_cast<std::size_t>(end - value);
    std::memcpy(joined, value, key_size);
    std::memcpy(joined + key_size, kWebSocketGuid, sizeof(kWebSocketGuid));

    SHA1Builder sha1;
    std::uint8_t digest[SHA1_HASH_SIZE]{};
    sha1.begin();
    sha1.add(reinterpret_cast<const std::uint8_t*>(joined),
             key_size + sizeof(kWebSocketGuid) - 1U);
    sha1.calculate();
    sha1.getBytes(digest);
    const String accept = base64::encode(digest, sizeof(digest));
    char response[224]{};
    const int written = std::snprintf(
        response, sizeof(response),
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",
        accept.c_str());
    if (written <= 0 || static_cast<std::size_t>(written) >= sizeof(response) ||
        lwip_send(slot.fd, response, static_cast<std::size_t>(written), MSG_DONTWAIT) != written) {
      web_controller_->close_web_client(slot.id);
      return false;
    }
    slot.websocket = true;
    slot.size = 0U;
    slot.buffer[0] = '\0';
    return true;
  }

  void service_websocket_frames(SocketSlot& slot) {
    while (slot.fd >= 0 && slot.size >= 2U) {
      const auto* bytes = reinterpret_cast<const std::uint8_t*>(slot.buffer);
      const bool fin = (bytes[0] & 0x80U) != 0U;
      const std::uint8_t opcode = bytes[0] & 0x0FU;
      const bool masked = (bytes[1] & 0x80U) != 0U;
      std::size_t payload_size = bytes[1] & 0x7FU;
      std::size_t header_size = 2U;
      if (payload_size == 126U) {
        if (slot.size < 4U) {
          return;
        }
        payload_size = (static_cast<std::size_t>(bytes[2]) << 8U) | bytes[3];
        header_size = 4U;
      } else if (payload_size == 127U) {
        close_slot(slot);
        return;
      }
      if (!fin || !masked || (bytes[0] & 0x70U) != 0U ||
          (opcode >= 0x8U && payload_size > 125U) || payload_size >
                                  hmi::connectivity::kWifiApWebMaximumFrameBytes) {
        close_slot(slot);
        return;
      }
      const std::size_t frame_size = header_size + 4U + payload_size;
      if (slot.size < frame_size) {
        return;
      }
      const std::uint8_t* mask = bytes + header_size;
      const std::uint8_t* payload = mask + 4U;
      char decoded[hmi::connectivity::kWifiApWebMaximumFrameBytes + 1U]{};
      for (std::size_t index = 0U; index < payload_size; ++index) {
        decoded[index] = static_cast<char>(payload[index] ^ mask[index % 4U]);
      }
      consume_frame(slot, frame_size);
      if (opcode == 0x8U) {
        close_slot(slot);
        return;
      }
      if (opcode == 0x9U) {
        send_websocket(slot, decoded, payload_size, 0xAU);
        continue;
      }
      if (opcode != 0x1U || web_controller_ == nullptr) {
        close_slot(slot);
        return;
      }
      const auto status =
          web_controller_->receive_web_frame(slot.id, decoded, payload_size);
      using hmi::connectivity::WifiApWebFrameStatus;
      if (status == WifiApWebFrameStatus::authenticated) {
        char snapshot[hmi::connectivity::kWifiApWebMaximumReplyBytes]{};
        if (web_controller_->copy_web_snapshot_json(snapshot, sizeof(snapshot))) {
          send_websocket(slot, snapshot, std::strlen(snapshot), 0x1U);
        }
      } else if (status == WifiApWebFrameStatus::queue_full) {
        char snapshot[hmi::connectivity::kWifiApWebMaximumReplyBytes]{};
        if (web_controller_->copy_web_snapshot_json(snapshot, sizeof(snapshot))) {
          send_websocket(slot, snapshot, std::strlen(snapshot), 0x1U);
        }
      } else if (status != WifiApWebFrameStatus::queued) {
        constexpr char kDenied[] = "{\"type\":\"denied\"}";
        constexpr char kError[] = "{\"type\":\"error\",\"code\":\"rejected\"}";
        const bool denied = status == WifiApWebFrameStatus::denied;
        send_websocket(slot, denied ? kDenied : kError,
                       denied ? sizeof(kDenied) - 1U : sizeof(kError) - 1U,
                       0x1U);
        close_slot(slot);
        return;
      }
    }
  }

  void consume_frame(SocketSlot& slot, const std::size_t size) noexcept {
    slot.size -= size;
    if (slot.size > 0U) {
      std::memmove(slot.buffer, slot.buffer + size, slot.size);
    }
    slot.buffer[slot.size] = '\0';
  }

  void send_websocket(SocketSlot& slot, const char* payload,
                      const std::size_t size, const std::uint8_t opcode) {
    if (slot.fd < 0 || !slot.websocket || payload == nullptr ||
        size > hmi::connectivity::kWifiApWebMaximumReplyBytes) {
      return;
    }
    std::uint8_t frame[hmi::connectivity::kWifiApWebMaximumReplyBytes + 4U]{};
    std::size_t header_size = 2U;
    frame[0] = 0x80U | opcode;
    if (size < 126U) {
      frame[1] = static_cast<std::uint8_t>(size);
    } else {
      frame[1] = 126U;
      frame[2] = static_cast<std::uint8_t>(size >> 8U);
      frame[3] = static_cast<std::uint8_t>(size & 0xFFU);
      header_size = 4U;
    }
    std::memcpy(frame + header_size, payload, size);
    const auto frame_size = header_size + size;
    // 프레임을 쓸 수 없는 상대는 연결을 정리하고 브라우저 재접속 시 최신 상태를 보낸다.
    if (lwip_send(slot.fd, frame, frame_size, MSG_DONTWAIT) != static_cast<int>(frame_size)) {
      close_slot(slot);
    }
  }

  bool authenticated(const std::uint32_t client_id) const noexcept {
    if (web_controller_ == nullptr) {
      return false;
    }
    std::uint32_t clients[hmi::connectivity::kWifiApWebMaximumClients]{};
    const std::size_t count = web_controller_->copy_authenticated_web_clients(
        clients, hmi::connectivity::kWifiApWebMaximumClients);
    for (std::size_t index = 0U; index < count; ++index) {
      if (clients[index] == client_id) {
        return true;
      }
    }
    return false;
  }

  void broadcast(const char* payload) {
    const std::size_t size = std::strlen(payload);
    for (SocketSlot& slot : slots_) {
      if (slot.websocket && authenticated(slot.id)) {
        send_websocket(slot, payload, size, 0x1U);
      }
    }
  }

  void process_commands() {
    if (web_controller_ == nullptr) {
      return;
    }
    char reply[hmi::connectivity::kWifiApWebMaximumReplyBytes]{};
    std::uint32_t source_client = 0U;
    bool sent = false;
    while (web_controller_->process_web_command(source_client, reply,
                                                sizeof(reply))) {
      broadcast(reply);
      sent = true;
    }
    const std::uint32_t revision = web_controller_->snapshot().revision;
    if (!sent && revision != last_broadcast_revision_ &&
        web_controller_->copy_web_snapshot_json(reply, sizeof(reply))) {
      broadcast(reply);
    }
    last_broadcast_revision_ = revision;
  }

  int listener_ = -1;
  std::uint32_t last_client_sample_ms_ = 0U;
  hmi::connectivity::WifiApWebController* web_controller_ = nullptr;
  SocketSlot slots_[hmi::connectivity::kWifiApWebMaximumClients + 1U]{};
  hmi::connectivity::WifiApPortState state_ =
      hmi::connectivity::WifiApPortState::off;
  char ipv4_[16]{};
  std::uint32_t next_client_id_ = 1U;
  std::uint32_t last_broadcast_revision_ = 0U;
  std::uint8_t client_count_ = 0U;
  std::uint8_t diagnostic_events_left_ = 0U;
};

EspHostedWifiAp::EspHostedWifiAp() : impl_(new (std::nothrow) Impl()) {}

EspHostedWifiAp::~EspHostedWifiAp() = default;

bool EspHostedWifiAp::start(const hmi::connectivity::WifiApConfig& config) {
  return impl_ != nullptr && impl_->start(config);
}

void EspHostedWifiAp::request_stop() {
  if (impl_ != nullptr) {
    impl_->stop();
  }
}

void EspHostedWifiAp::poll() {
  if (impl_ != nullptr) {
    impl_->poll();
  }
}

hmi::connectivity::WifiApPortSnapshot EspHostedWifiAp::snapshot()
    const noexcept {
  return impl_ != nullptr ? impl_->snapshot()
                          : hmi::connectivity::WifiApPortSnapshot{
                                hmi::connectivity::WifiApPortState::failed};
}

void EspHostedWifiAp::copy_ipv4(char* output,
                                const std::size_t capacity) const noexcept {
  if (impl_ != nullptr) {
    impl_->copy_ipv4(output, capacity);
  } else if (output != nullptr && capacity != 0U) {
    output[0] = '\0';
  }
}

void EspHostedWifiAp::attach_web_controller(
    hmi::connectivity::WifiApWebController* controller) noexcept {
  if (impl_ != nullptr) {
    impl_->attach_web_controller(controller);
  }
}

bool EspHostedWifiAp::ready() const noexcept { return impl_ != nullptr; }

}  // namespace hmi::platform::connectivity
