#include "pages/wifi_ap_web/switch_web_application.hpp"

#include <cstdio>
#include <cstring>
#include <limits>

#include "hmi/connectivity/wifi_ap_web_json.hpp"

namespace hmi::samples::suite::wifi_ap_web {
namespace {

using hmi::connectivity::web_json::JsonCursor;
using hmi::connectivity::web_json::consume;
using hmi::connectivity::web_json::finish_object;
using hmi::connectivity::web_json::parse_string;
using hmi::connectivity::web_json::skip_space;

bool parse_uint32(JsonCursor& cursor, std::uint32_t& output) noexcept {
  skip_space(cursor);
  if (cursor.current >= cursor.end || *cursor.current < '0' ||
      *cursor.current > '9') {
    return false;
  }
  std::uint32_t value = 0U;
  do {
    const std::uint32_t digit =
        static_cast<std::uint32_t>(*cursor.current - '0');
    if (value > (std::numeric_limits<std::uint32_t>::max() - digit) / 10U) {
      return false;
    }
    value = value * 10U + digit;
    ++cursor.current;
  } while (cursor.current < cursor.end && *cursor.current >= '0' &&
           *cursor.current <= '9');
  output = value;
  return true;
}

bool parse_bool(JsonCursor& cursor, bool& output) noexcept {
  skip_space(cursor);
  const std::size_t remaining =
      static_cast<std::size_t>(cursor.end - cursor.current);
  if (remaining >= 4U && std::memcmp(cursor.current, "true", 4U) == 0) {
    cursor.current += 4U;
    output = true;
    return true;
  }
  if (remaining >= 5U && std::memcmp(cursor.current, "false", 5U) == 0) {
    cursor.current += 5U;
    output = false;
    return true;
  }
  return false;
}

bool parse_command_frame(const char* frame, const std::size_t size,
                         SwitchCommand& command) noexcept {
  JsonCursor cursor{frame, frame + size};
  if (!consume(cursor, '{')) {
    return false;
  }

  bool has_id = false;
  bool has_value = false;
  bool has_revision = false;
  for (std::size_t field = 0U; field < 3U; ++field) {
    char key[17]{};
    if (!parse_string(cursor, key, sizeof(key)) || !consume(cursor, ':')) {
      return false;
    }
    if (std::strcmp(key, "id") == 0) {
      std::uint32_t id = 0U;
      if (has_id || !parse_uint32(cursor, id) || id > 255U) {
        return false;
      }
      command.switch_id = static_cast<std::uint8_t>(id);
      has_id = true;
    } else if (std::strcmp(key, "value") == 0) {
      if (has_value || !parse_bool(cursor, command.value)) {
        return false;
      }
      has_value = true;
    } else if (std::strcmp(key, "revision") == 0) {
      if (has_revision ||
          !parse_uint32(cursor, command.expected_revision)) {
        return false;
      }
      has_revision = true;
    } else {
      return false;
    }

    skip_space(cursor);
    if (field < 2U && !consume(cursor, ',')) {
      return false;
    }
  }
  return has_id && has_value && has_revision && finish_object(cursor);
}

const char* command_result_name(const CommandStatus status) noexcept {
  switch (status) {
    case CommandStatus::applied:
      return "applied";
    case CommandStatus::unchanged:
      return "unchanged";
    case CommandStatus::invalid_switch:
      return "invalid_switch";
    case CommandStatus::inactive:
      return "inactive";
    case CommandStatus::stale_revision:
      return "stale_revision";
    case CommandStatus::revision_exhausted:
      return "revision_exhausted";
  }
  return "inactive";
}

}  // namespace

CommandResult SwitchWebApplication::apply(
    const SwitchCommand& command, const bool ready) noexcept {
  CommandResult result{};
  result.revision = switches_.revision;
  result.switch_id = command.switch_id;

  if (command.switch_id < static_cast<std::uint8_t>(SwitchId::one) ||
      command.switch_id > static_cast<std::uint8_t>(SwitchId::four)) {
    result.status = CommandStatus::invalid_switch;
    return result;
  }

  const std::size_t index = static_cast<std::size_t>(command.switch_id - 1U);
  result.value = switches_.switch_values[index];
  if (!ready) {
    result.status = CommandStatus::inactive;
    return result;
  }
  if (command.expected_revision != switches_.revision) {
    result.status = CommandStatus::stale_revision;
    return result;
  }
  if (command.value == switches_.switch_values[index]) {
    result.status = CommandStatus::unchanged;
    return result;
  }
  if (switches_.revision == std::numeric_limits<std::uint32_t>::max()) {
    result.status = CommandStatus::revision_exhausted;
    return result;
  }

  switches_.switch_values[index] = command.value;
  ++switches_.revision;
  result.status = CommandStatus::applied;
  result.revision = switches_.revision;
  result.value = command.value;
  return result;
}

hmi::connectivity::WifiApWebFrameStatus SwitchWebApplication::enqueue(
    const std::uint32_t client_id, const char* frame, const std::size_t size) noexcept {
  using hmi::connectivity::WifiApWebFrameStatus;
  SwitchCommand command{};
  if (!parse_command_frame(frame, size, command)) {
    return WifiApWebFrameStatus::malformed;
  }
  if (queue_size_ >= kCommandQueueCapacity) {
    return WifiApWebFrameStatus::queue_full;
  }
  const std::size_t tail =
      (static_cast<std::size_t>(queue_head_) + queue_size_) %
      kCommandQueueCapacity;
  command_queue_[tail] = {command, client_id};
  ++queue_size_;
  return WifiApWebFrameStatus::queued;
}

bool SwitchWebApplication::process(
    const hmi::connectivity::WifiApWebController& session,
    std::uint32_t& client_id, char* output,
    const std::size_t capacity) noexcept {
  while (queue_size_ > 0U) {
    const PendingCommand pending = command_queue_[queue_head_];
    command_queue_[queue_head_] = {};
    queue_head_ = static_cast<std::uint8_t>(
        (static_cast<std::size_t>(queue_head_) + 1U) %
        kCommandQueueCapacity);
    --queue_size_;
    if (!session.client_authenticated(pending.client_id)) {
      continue;
    }
    const auto state = session.snapshot();
    const auto result = apply(pending.command,
        state.runtime.state == hmi::connectivity::WifiApRuntimeState::ready);
    client_id = pending.client_id;
    return write_snapshot(state.authenticated_client_count, output, capacity,
                                  command_result_name(result.status));
  }
  return false;
}

bool SwitchWebApplication::write_snapshot(
    const std::uint8_t client_count, char* output, const std::size_t capacity,
    const char* result) const noexcept {
  if (output == nullptr || capacity == 0U) {
    return false;
  }
  const int written = result == nullptr
                          ? std::snprintf(
                                output, capacity,
                                "{\"type\":\"snapshot\",\"revision\":%lu,"
                                "\"switches\":[%s,%s,%s,%s],\"clients\":%u}",
                                static_cast<unsigned long>(switches_.revision),
                                switches_.switch_values[0] ? "true" : "false",
                                switches_.switch_values[1] ? "true" : "false",
                                switches_.switch_values[2] ? "true" : "false",
                                switches_.switch_values[3] ? "true" : "false",
                                static_cast<unsigned>(client_count))
                          : std::snprintf(
                                output, capacity,
                                "{\"type\":\"snapshot\",\"revision\":%lu,"
                                "\"switches\":[%s,%s,%s,%s],\"clients\":%u,"
                                "\"result\":\"%s\"}",
                                static_cast<unsigned long>(switches_.revision),
                                switches_.switch_values[0] ? "true" : "false",
                                switches_.switch_values[1] ? "true" : "false",
                                switches_.switch_values[2] ? "true" : "false",
                                switches_.switch_values[3] ? "true" : "false",
                                static_cast<unsigned>(client_count), result);
  if (written < 0 || static_cast<std::size_t>(written) >= capacity) {
    output[0] = '\0';
    return false;
  }
  return true;
}

bool SwitchWebApplication::copy_snapshot(const std::uint8_t client_count, char* output,
                                          const std::size_t capacity) const noexcept {
  return write_snapshot(client_count, output, capacity);
}

void SwitchWebApplication::reset_state() noexcept {
  switches_ = {};
}

void SwitchWebApplication::discard_pending() noexcept {
  command_queue_.fill({});
  queue_head_ = 0U;
  queue_size_ = 0U;
}

}  // namespace hmi::samples::suite::wifi_ap_web
