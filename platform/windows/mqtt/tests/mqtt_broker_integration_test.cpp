#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>

#include "hmi/mqtt/mqtt_monitor.hpp"
#include "mqtt/winsock_mqtt_client.hpp"

namespace {
using namespace hmi::mqtt;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

template <typename Predicate>
bool wait_for(MqttMonitor& monitor, Predicate predicate) {
  const auto deadline = Clock::now() + 20s;
  while (Clock::now() < deadline) {
    monitor.tick(static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        Clock::now().time_since_epoch()).count()));
    if (predicate()) return true;
    std::this_thread::sleep_for(20ms);
  }
  std::fprintf(stderr, "MQTT timeout: state=%u error=%u count=%lu\n",
      static_cast<unsigned>(monitor.snapshot().state), static_cast<unsigned>(monitor.snapshot().last_error),
      static_cast<unsigned long>(monitor.snapshot().message_count));
  return false;
}

bool received(MqttMonitor& monitor, const std::string& topic, std::uint32_t after,
              const std::uint8_t* payload = nullptr, std::size_t size = 0) {
  const auto& history = monitor.history();
  for (std::size_t index = 0; index < history.size(); ++index) {
    const auto entry = history.at(index);
    if (entry.sequence > after && std::string_view(entry.topic, entry.topic_length) == topic &&
        (payload == nullptr || (size == entry.length && size == entry.total_bytes &&
                               (size == 0 || std::memcmp(entry.data, payload, size) == 0)))) return true;
  }
  return false;
}

bool round_trip(MqttMonitor& monitor, const std::string& root, std::uint8_t seed,
                std::uint32_t minimum_sequence) {
  if (!wait_for(monitor, [&] {
        return monitor.snapshot().state == MqttMonitorState::receiving &&
               received(monitor, root + "/telemetry", minimum_sequence);
      })) return false;

  const std::string command = root + "/command";
  const std::string reply = root + "/reply";
  std::array<std::uint8_t, kMqttPayloadCapacity> data{};
  for (std::size_t index = 0; index < data.size(); ++index) data[index] = static_cast<std::uint8_t>(index + seed);
  for (const auto size : {data.size(), std::size_t{0}}) {
    const auto after = monitor.snapshot().message_count;
    auto input = data;
    if (monitor.publish(command, input.data(), size) != MqttPublishResult::queued) return false;
    input.fill(0);  // 작업자가 나중에 전송해도 접수 시점 원본이 전달되어야 한다.
    if (!wait_for(monitor, [&] { return received(monitor, reply, after, data.data(), size); })) return false;
  }
  return monitor.publish(root + "/+", nullptr, 0) == MqttPublishResult::invalid_topic &&
         monitor.publish(command, data.data(), data.size() + 1) == MqttPublishResult::payload_too_large;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 5) return 2;
  const int port = std::atoi(argv[2]);
  if (port < 1 || port > 65535) return 2;
  const std::string root = std::string("hmi-test/") + argv[3];
  const std::string subscription = root + "/+";
  char suffix[9]{};
  std::snprintf(suffix, sizeof(suffix), "%08X", static_cast<unsigned>(std::random_device{}()));
  hmi::platform::windows::mqtt::WinsockMqttClient client;
  MqttMonitor monitor(client.port(), {nullptr, [](void*) noexcept { return true; }}, suffix);
  MqttSubscriptionRequest request;
  request.host = argv[1];
  request.port = static_cast<std::uint16_t>(port);
  request.topic = subscription.c_str();
  request.client_id_prefix = "test-";
  request.keepalive_seconds = 4;
  request.reconnect_delay_ms = 1000;
  if (monitor.request(request) != MqttRequestResult::accepted || !round_trip(monitor, root, 17, 0)) return 1;
  std::puts("PASS C++ subscribe/publish (binary 512 bytes and empty payload)");
  std::fflush(stdout);
  if (std::strcmp(argv[4], "--restart") != 0) return 0;

  if (!wait_for(monitor, [&] { return monitor.snapshot().state == MqttMonitorState::reconnecting; }) ||
      monitor.publish(root + "/command", nullptr, 0) != MqttPublishResult::disconnected) return 1;
  const auto before_recovery = monitor.snapshot().message_count;
  std::puts("PASS C++ detected disconnect and rejected offline publish");
  std::fflush(stdout);
  if (!round_trip(monitor, root, 41, before_recovery)) return 1;
  std::puts("PASS same C++ client reconnected, resubscribed and resumed publish");
}
