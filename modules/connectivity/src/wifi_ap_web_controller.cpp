#include "hmi/connectivity/wifi_ap_web_controller.hpp"

#include <cstdio>
#include <cstring>

#include "hmi/connectivity/wifi_ap_web_json.hpp"

namespace hmi::connectivity {
namespace {

constexpr char kPasswordAlphabet[] =
    "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
constexpr std::size_t kGeneratedPasswordBytes = 12U;

void secure_clear(void* data, const std::size_t size) noexcept {
  volatile auto* bytes = static_cast<volatile std::uint8_t*>(data);
  for (std::size_t index = 0U; index < size; ++index) {
    bytes[index] = 0U;
  }
}

void copy_text(const char* source, char* output,
               const std::size_t capacity) noexcept {
  if (output == nullptr || capacity == 0U) {
    return;
  }
  std::strncpy(output, source == nullptr ? "" : source, capacity - 1U);
  output[capacity - 1U] = '\0';
}

bool is_hex(const char value) noexcept {
  return (value >= '0' && value <= '9') ||
         (value >= 'A' && value <= 'F') ||
         (value >= 'a' && value <= 'f');
}

bool valid_suffix(const char suffix[5]) noexcept {
  return suffix != nullptr && is_hex(suffix[0]) && is_hex(suffix[1]) &&
         is_hex(suffix[2]) && is_hex(suffix[3]) && suffix[4] == '\0';
}

bool valid_token(const char* token) noexcept {
  if (token == nullptr) {
    return false;
  }
  for (std::size_t index = 0U; index < kWifiApWebTokenHexBytes; ++index) {
    if (!is_hex(token[index])) {
      return false;
    }
  }
  return token[kWifiApWebTokenHexBytes] == '\0';
}

bool constant_time_equal(const char* left, const char* right,
                         const std::size_t size) noexcept {
  std::uint8_t difference = 0U;
  for (std::size_t index = 0U; index < size; ++index) {
    difference |= static_cast<std::uint8_t>(left[index]) ^
                  static_cast<std::uint8_t>(right[index]);
  }
  return difference == 0U;
}

using web_json::JsonCursor;
using web_json::consume;
using web_json::finish_object;
using web_json::parse_string;

bool parse_auth_frame(const char* frame, const std::size_t size,
                      char token[kWifiApWebTokenHexBytes + 1U]) noexcept {
  JsonCursor cursor{frame, frame + size};
  if (!consume(cursor, '{')) {
    return false;
  }
  char key[9]{};
  if (!parse_string(cursor, key, sizeof(key)) ||
      std::strcmp(key, "token") != 0 || !consume(cursor, ':') ||
      !parse_string(cursor, token, kWifiApWebTokenHexBytes + 1U) ||
      !valid_token(token)) {
    return false;
  }
  return finish_object(cursor);
}

}  // namespace

WifiApWebController::~WifiApWebController() {
  secure_clear(session_token_, sizeof(session_token_));
}

bool WifiApWebController::start(const char* ssid, const char* password,
                                const std::uint32_t now_ms) noexcept {
  if (!runtime_.start(ssid, password, now_ms)) {
    return false;
  }
  if (application_) {
    application_->reset_state();
  }
  clear_web_session();
  return true;
}

bool WifiApWebController::start_session(const std::uint32_t now_ms) noexcept {
  if (!session_source_.random.valid() ||
      !valid_suffix(session_source_.device_suffix)) {
    return false;
  }

  std::uint8_t random_bytes[kGeneratedPasswordBytes + 16U]{};
  char password[kGeneratedPasswordBytes + 1U]{};
  char token[kWifiApWebTokenHexBytes + 1U]{};
  char ssid[32]{};
  const bool filled = session_source_.random.fill(
      session_source_.random.context, random_bytes, sizeof(random_bytes));
  if (!filled) {
    secure_clear(random_bytes, sizeof(random_bytes));
    return false;
  }

  constexpr std::size_t alphabet_size = sizeof(kPasswordAlphabet) - 1U;
  for (std::size_t index = 0U; index < kGeneratedPasswordBytes; ++index) {
    password[index] = kPasswordAlphabet[random_bytes[index] % alphabet_size];
  }
  constexpr char kHex[] = "0123456789ABCDEF";
  for (std::size_t index = 0U; index < 16U; ++index) {
    const std::uint8_t value = random_bytes[kGeneratedPasswordBytes + index];
    token[index * 2U] = kHex[value >> 4U];
    token[index * 2U + 1U] = kHex[value & 0x0FU];
  }
  std::snprintf(ssid, sizeof(ssid), "HMI-Control-%s",
                session_source_.device_suffix);

  const bool started = start(ssid, password, now_ms);
  const bool session_ready = started && begin_web_session(token);
  if (started && !session_ready) {
    shutdown(now_ms);
  }
  secure_clear(password, sizeof(password));
  secure_clear(token, sizeof(token));
  secure_clear(random_bytes, sizeof(random_bytes));
  return session_ready;
}

bool WifiApWebController::stop(const std::uint32_t now_ms) noexcept {
  return runtime_.stop(now_ms);
}

void WifiApWebController::tick(const std::uint32_t now_ms) noexcept {
  runtime_.tick(now_ms);
  if (runtime_.snapshot().state == WifiApRuntimeState::off &&
      session_token_[0] != '\0') {
    clear_web_session();
  }
}

void WifiApWebController::shutdown(const std::uint32_t now_ms) noexcept {
  runtime_.shutdown(now_ms);
  if (application_) {
    application_->reset_state();
  }
  clear_web_session();
}

WifiApWebSnapshot WifiApWebController::snapshot() const noexcept {
  return {runtime_.snapshot(), authenticated_client_count_};
}

bool WifiApWebController::bind_application(WifiApWebApplication& application,
                                            const char* bundle,
                                            const std::size_t size) noexcept {
  if (application_ || runtime_.snapshot().state != WifiApRuntimeState::off ||
      !bundle || size == 0U || size > 24U * 1024U) {
    return false;
  }
  application_ = &application;
  web_bundle_ = bundle;
  web_bundle_size_ = size;
  return true;
}

void WifiApWebController::unbind_application(WifiApWebApplication& application,
                                             const std::uint32_t now_ms) noexcept {
  if (application_ == &application) {
    shutdown(now_ms);
    application_ = nullptr;
    web_bundle_ = nullptr;
    web_bundle_size_ = 0U;
  }
}

bool WifiApWebController::begin_web_session(const char* token) noexcept {
  if (!valid_token(token)) {
    return false;
  }
  clear_web_session();
  std::memcpy(session_token_, token, kWifiApWebTokenHexBytes);
  session_token_[kWifiApWebTokenHexBytes] = '\0';
  return true;
}

bool WifiApWebController::web_session_ready() const noexcept {
  return web_bundle_ != nullptr && web_bundle_size_ > 0U &&
         session_token_[0] != '\0' &&
         runtime_.snapshot().state == WifiApRuntimeState::ready;
}

void WifiApWebController::copy_session_token(
    char* output, const std::size_t capacity) const noexcept {
  copy_text(session_token_, output, capacity);
}

void WifiApWebController::copy_ssid(char* output,
                                    const std::size_t capacity) const noexcept {
  runtime_.copy_ssid(output, capacity);
}

void WifiApWebController::copy_password(
    char* output, const std::size_t capacity) const noexcept {
  runtime_.copy_password(output, capacity);
}

void WifiApWebController::copy_ipv4(char* output,
                                    const std::size_t capacity) const noexcept {
  runtime_.copy_ipv4(output, capacity);
}

void WifiApWebController::copy_sta_ipv4(
    char* output, const std::size_t capacity) const noexcept {
  runtime_.copy_sta_ipv4(output, capacity);
}

bool WifiApWebController::open_web_client(
    const std::uint32_t client_id) noexcept {
  if (client_id == 0U || session_token_[0] == '\0' ||
      runtime_.snapshot().state != WifiApRuntimeState::ready) {
    return false;
  }
  if (find_web_client(client_id) != nullptr) {
    return true;
  }
  for (WebClient& client : web_clients_) {
    if (!client.connected) {
      client = {client_id, true, false};
      return true;
    }
  }
  return false;
}

void WifiApWebController::close_web_client(
    const std::uint32_t client_id) noexcept {
  WebClient* client = find_web_client(client_id);
  if (client != nullptr) {
    *client = {};
    update_authenticated_client_count();
  }
}

WifiApWebFrameStatus WifiApWebController::receive_web_frame(
    const std::uint32_t client_id, const char* frame,
    const std::size_t size) noexcept {
  WebClient* client = find_web_client(client_id);
  if (client == nullptr) {
    return WifiApWebFrameStatus::unknown_client;
  }
  if (runtime_.snapshot().state != WifiApRuntimeState::ready ||
      session_token_[0] == '\0') {
    return WifiApWebFrameStatus::inactive;
  }
  if (frame == nullptr || size == 0U) {
    return WifiApWebFrameStatus::malformed;
  }
  if (size > kWifiApWebMaximumFrameBytes) {
    return WifiApWebFrameStatus::frame_too_large;
  }

  if (!client->authenticated) {
    char candidate[kWifiApWebTokenHexBytes + 1U]{};
    const bool parsed = parse_auth_frame(frame, size, candidate);
    const bool matches = parsed && constant_time_equal(
                                      candidate, session_token_,
                                      kWifiApWebTokenHexBytes);
    secure_clear(candidate, sizeof(candidate));
    if (!matches) {
      return WifiApWebFrameStatus::denied;
    }
    client->authenticated = true;
    update_authenticated_client_count();
    return WifiApWebFrameStatus::authenticated;
  }

  return application_ ? application_->enqueue(client_id, frame, size)
                      : WifiApWebFrameStatus::inactive;
}

bool WifiApWebController::client_authenticated(std::uint32_t client_id) const noexcept {
  const auto* client = find_web_client(client_id);
  return client && client->authenticated;
}

bool WifiApWebController::process_web_command(
    std::uint32_t& client_id, char* output, const std::size_t capacity) noexcept {
  return application_ && application_->process(*this, client_id, output, capacity);
}

bool WifiApWebController::copy_web_snapshot(char* output,
                                             const std::size_t capacity) const noexcept {
  return application_ && application_->copy_snapshot(authenticated_client_count_, output, capacity);
}

std::uint32_t WifiApWebController::web_revision() const noexcept {
  return application_ ? application_->revision() : 0U;
}

void WifiApWebController::clear_web_session() noexcept {
  secure_clear(session_token_, sizeof(session_token_));
  for (WebClient& client : web_clients_) {
    client = {};
  }
  if (application_) {
    application_->discard_pending();
  }
  authenticated_client_count_ = 0U;
}

void WifiApWebController::update_authenticated_client_count() noexcept {
  authenticated_client_count_ = 0U;
  for (const WebClient& client : web_clients_) {
    if (client.connected && client.authenticated) {
      ++authenticated_client_count_;
    }
  }
}

WifiApWebController::WebClient* WifiApWebController::find_web_client(
    const std::uint32_t client_id) noexcept {
  for (WebClient& client : web_clients_) {
    if (client.connected && client.id == client_id) {
      return &client;
    }
  }
  return nullptr;
}

const WifiApWebController::WebClient* WifiApWebController::find_web_client(
    const std::uint32_t client_id) const noexcept {
  for (const WebClient& client : web_clients_) {
    if (client.connected && client.id == client_id) {
      return &client;
    }
  }
  return nullptr;
}

}  // namespace hmi::connectivity
