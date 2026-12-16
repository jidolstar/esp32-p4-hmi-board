#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>

#include "hmi/mqtt/mqtt_monitor.hpp"
#include "hmi/mqtt/mqtt_receive_queue.hpp"

namespace {

using hmi::mqtt::kMqttPayloadCapacity;
using hmi::mqtt::kMqttReceiveQueueCapacity;
using hmi::mqtt::MqttClientPort;
using hmi::mqtt::MqttConnectionSettings;
using hmi::mqtt::MqttConnectivityPort;
using hmi::mqtt::MqttLinkError;
using hmi::mqtt::MqttLinkState;
using hmi::mqtt::MqttLinkStatus;
using hmi::mqtt::MqttMessageInfo;
using hmi::mqtt::MqttMonitor;
using hmi::mqtt::MqttMonitorState;
using hmi::mqtt::MqttRequestResult;
using hmi::mqtt::MqttSubscriptionRequest;

struct FakeClient {
  bool start_ok = true;
  unsigned starts = 0U;
  unsigned stops = 0U;
  MqttConnectionSettings last_settings{};
  MqttLinkStatus status{};
  // 실제 adapter와 같은 최근 메시지 queue다.
  hmi::mqtt::MqttReceiveQueue queue{};
  bool has_ip = false;
};

bool fake_start(void* context, const MqttConnectionSettings& settings) noexcept {
  auto& fake = *static_cast<FakeClient*>(context);
  ++fake.starts;
  fake.last_settings = settings;
  if (fake.start_ok) {
    fake.status.state = MqttLinkState::connecting;
  }
  return fake.start_ok;
}

void fake_stop(void* context) noexcept {
  auto& fake = *static_cast<FakeClient*>(context);
  ++fake.stops;
  fake.status.state = MqttLinkState::idle;
}

MqttLinkStatus fake_status(void* context) noexcept {
  return static_cast<FakeClient*>(context)->status;
}

bool fake_copy(void* context, std::uint32_t after_generation, std::uint8_t* output,
               std::size_t capacity, MqttMessageInfo& info) noexcept {
  return static_cast<FakeClient*>(context)->queue.copy_after(after_generation, output,
                                                             capacity, info);
}

bool fake_has_ip(void* context) noexcept {
  return static_cast<FakeClient*>(context)->has_ip;
}

MqttClientPort client_port(FakeClient& fake) {
  return {&fake, &fake_start, &fake_stop, &fake_status, &fake_copy};
}

MqttConnectivityPort connectivity_port(FakeClient& fake) {
  return {&fake, &fake_has_ip};
}

MqttSubscriptionRequest default_request() {
  MqttSubscriptionRequest request{};
  request.host = "broker.example";
  request.port = 1883U;
  request.topic = "site/data/1";
  request.username = "user";
  request.password = "secret";
  request.client_id_prefix = "hmi-sample-";
  request.keepalive_seconds = 30U;
  request.reconnect_delay_ms = 5000U;
  return request;
}

void publish(FakeClient& fake, const std::string& payload,
             const char* topic = "site/data/1") {
  fake.status.message_generation = fake.queue.push(
      topic, std::strlen(topic), reinterpret_cast<const std::uint8_t*>(payload.data()),
      payload.size(), static_cast<std::uint32_t>(payload.size()));
}

void test_inactive_before_request() {
  FakeClient fake;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "A1B2C3D4");
  monitor.tick(10U);
  const auto snapshot = monitor.snapshot(10U);
  assert(snapshot.state == MqttMonitorState::inactive);
  assert(!snapshot.has_message);
  assert(fake.starts == 0U);
}

void test_waits_for_ip_then_starts_with_settings() {
  FakeClient fake;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "A1B2C3D4");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
  assert(monitor.snapshot(0U).state == MqttMonitorState::waiting_network);
  assert(fake.starts == 0U);

  fake.has_ip = true;
  monitor.tick(100U);
  assert(fake.starts == 1U);
  assert(monitor.snapshot(100U).state == MqttMonitorState::connecting);
  assert(std::strcmp(fake.last_settings.host, "broker.example") == 0);
  assert(fake.last_settings.port == 1883U);
  assert(std::strcmp(fake.last_settings.topic, "site/data/1") == 0);
  assert(std::strcmp(fake.last_settings.username, "user") == 0);
  assert(std::strcmp(fake.last_settings.password, "secret") == 0);
  assert(std::strcmp(fake.last_settings.client_id, "hmi-sample-A1B2C3D4") == 0);
  assert(fake.last_settings.keepalive_seconds == 30U);
  assert(fake.last_settings.reconnect_delay_ms == 5000U);
  assert(std::strcmp(monitor.host(), "broker.example") == 0);
  assert(std::strcmp(monitor.topic(), "site/data/1") == 0);
  assert(monitor.port() == 1883U);

  monitor.tick(200U);
  assert(fake.starts == 1U);
}

void test_maps_link_states_and_errors() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);

  fake.status.state = MqttLinkState::subscribing;
  monitor.tick(1U);
  assert(monitor.snapshot(1U).state == MqttMonitorState::subscribing);

  fake.status.state = MqttLinkState::subscribed;
  monitor.tick(2U);
  auto snapshot = monitor.snapshot(2U);
  assert(snapshot.state == MqttMonitorState::receiving);
  assert(!snapshot.has_message);

  const std::uint32_t revision = snapshot.revision;
  monitor.tick(3U);
  assert(monitor.snapshot(3U).revision == revision);

  fake.status.state = MqttLinkState::reconnecting;
  fake.status.last_error = MqttLinkError::auth_rejected;
  monitor.tick(4U);
  snapshot = monitor.snapshot(4U);
  assert(snapshot.state == MqttMonitorState::reconnecting);
  assert(snapshot.last_error == MqttLinkError::auth_rejected);
  assert(snapshot.revision > revision);

  fake.has_ip = false;
  monitor.tick(5U);
  assert(monitor.snapshot(5U).state == MqttMonitorState::waiting_network);
  assert(fake.stops == 0U);
}

void test_copies_messages_and_counts_missed_generations() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
  fake.status.state = MqttLinkState::subscribed;

  publish(fake, R"({"ad":3001,"d1":6.0})");
  monitor.tick(1000U);
  auto snapshot = monitor.snapshot(1000U);
  assert(snapshot.has_message);
  assert(snapshot.message_count == 1U);
  assert(snapshot.payload_bytes == 20U);
  assert(!snapshot.payload_truncated);
  assert(std::memcmp(monitor.payload(), R"({"ad":3001,"d1":6.0})", 20U) == 0);
  assert(monitor.snapshot(2500U).last_message_elapsed_ms == 1500U);

  // 화면 tick 사이에 지나간 두 메시지도 횟수에 포함한다.
  publish(fake, "x");
  publish(fake, "y");
  publish(fake, "last");
  monitor.tick(3000U);
  snapshot = monitor.snapshot(3000U);
  assert(snapshot.message_count == 4U);
  assert(snapshot.payload_bytes == 4U);
  assert(std::memcmp(monitor.payload(), "last", 4U) == 0);
  assert(snapshot.last_message_elapsed_ms == 0U);
}

void test_truncated_payload_keeps_total_size() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
  publish(fake, std::string(kMqttPayloadCapacity + 188U, 'a'));
  monitor.tick(10U);
  const auto snapshot = monitor.snapshot(10U);
  assert(snapshot.payload_bytes == kMqttPayloadCapacity);
  assert(snapshot.payload_total_bytes == kMqttPayloadCapacity + 188U);
  assert(snapshot.payload_truncated);
}

void test_same_request_keeps_connection_and_changes_restart() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
  fake.status.state = MqttLinkState::subscribed;
  publish(fake, "keep");
  monitor.tick(1U);
  assert(monitor.request(default_request(), 2U) == MqttRequestResult::unchanged);
  assert(fake.starts == 1U);
  assert(fake.stops == 0U);
  assert(monitor.snapshot(2U).has_message);

  auto changed = default_request();
  changed.topic = "site/data/2";
  assert(monitor.request(changed, 3U) == MqttRequestResult::accepted);
  assert(fake.stops == 1U);
  assert(fake.starts == 2U);
  const auto snapshot = monitor.snapshot(3U);
  assert(!snapshot.has_message);
  assert(snapshot.message_count == 0U);
  assert(std::strcmp(fake.last_settings.topic, "site/data/2") == 0);

  // 재시작 전 generation은 새 구독의 수신으로 세지 않는다.
  publish(fake, "new");
  monitor.tick(4U);
  assert(monitor.snapshot(4U).message_count == 1U);
}

void test_rejects_invalid_settings() {
  FakeClient fake;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "A1B2C3D4");
  auto request = default_request();
  request.host = "";
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  request = default_request();
  request.topic = nullptr;
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  request = default_request();
  request.port = 0U;
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  request = default_request();
  request.reconnect_delay_ms = 10U;
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  request = default_request();
  // prefix 16 byte + suffix 8 byte는 MQTT 3.1.1 기본 상한 23 byte를 넘는다.
  request.client_id_prefix = "hmi-sample-long-";
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  std::string long_topic(200U, 't');
  request = default_request();
  request.topic = long_topic.c_str();
  assert(monitor.request(request, 0U) == MqttRequestResult::invalid_settings);
  assert(monitor.snapshot(0U).state == MqttMonitorState::inactive);
  assert(fake.starts == 0U);

  MqttMonitor unavailable(MqttClientPort{}, connectivity_port(fake), "01");
  assert(unavailable.request(default_request(), 0U) ==
         MqttRequestResult::unavailable);
}

void test_start_failure_retries_after_delay() {
  FakeClient fake;
  fake.has_ip = true;
  fake.start_ok = false;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 1000U) == MqttRequestResult::accepted);
  auto snapshot = monitor.snapshot(1000U);
  assert(snapshot.state == MqttMonitorState::start_failed);
  assert(snapshot.last_error == MqttLinkError::start_failed);
  monitor.tick(5999U);
  assert(fake.starts == 1U);
  fake.start_ok = true;
  monitor.tick(6000U);
  assert(fake.starts == 2U);
  assert(monitor.snapshot(6000U).state == MqttMonitorState::connecting);
}

void test_elapsed_survives_tick_wraparound() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0xFFFFFF00U) ==
         MqttRequestResult::accepted);
  publish(fake, "w");
  monitor.tick(0xFFFFFF00U);
  assert(monitor.snapshot(0x00000100U).last_message_elapsed_ms == 0x200U);
  // 기록 항목의 경과 시간도 wraparound 뒤에 맞다.
  monitor.tick(0x00000100U);
  assert(monitor.elapsed_ms(monitor.history().at(0U)) == 0x200U);
}

void test_history_records_each_observed_message() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
  publish(fake, "first");
  monitor.tick(1U);
  // 한 장치가 항목별 하위 topic을 연달아 보내도 한 tick에서 순서대로 모두 기록한다.
  publish(fake, "27.6", "go/value/30103325/d1");
  publish(fake, "88.6", "go/value/30103325/d2");
  publish(fake, "6405.0", "go/value/30103325/d3");
  monitor.tick(2U);
  const auto& history = monitor.history();
  assert(history.size() == 4U);
  assert(history.at(0U).sequence == 1U);
  assert(std::memcmp(history.at(0U).data, "first", 5U) == 0);
  assert(std::string(history.at(0U).topic, history.at(0U).topic_length) == "site/data/1");
  for (std::size_t index = 1U; index < 4U; ++index) {
    assert(history.at(index).sequence == index + 1U);
  }
  assert(std::string(history.at(3U).topic, history.at(3U).topic_length) ==
         "go/value/30103325/d3");
  assert(std::memcmp(history.at(3U).data, "6405.0", 6U) == 0);
  assert(monitor.snapshot(2U).message_count == 4U);
  // 기록마다 받은 tick 시각을 남기고, 경과 시간은 마지막 tick 기준이다.
  assert(history.at(0U).received_ms == 1U && history.at(3U).received_ms == 2U);
  assert(monitor.elapsed_ms(history.at(0U)) == 1U);
  assert(monitor.elapsed_ms(history.at(3U)) == 0U);

  // queue 상한보다 많이 밀리면 adapter에 남은 최근 메시지만 받고 놓친 수는 sequence로 건너뛴다.
  for (std::size_t index = 0U; index < kMqttReceiveQueueCapacity + 3U; ++index) {
    publish(fake, "burst");
  }
  monitor.tick(3U);
  assert(monitor.snapshot(3U).message_count == 4U + kMqttReceiveQueueCapacity + 3U);
  assert(history.size() == 4U + kMqttReceiveQueueCapacity);
  assert(history.at(4U).sequence == 4U + 3U + 1U);
  assert(history.at(history.size() - 1U).sequence ==
         4U + kMqttReceiveQueueCapacity + 3U);

  auto changed = default_request();
  changed.topic = "site/data/2";
  assert(monitor.request(changed, 3U) == MqttRequestResult::accepted);
  assert(monitor.history().size() == 0U);
}

void test_overloads_use_last_host_tick_time() {
  FakeClient fake;
  fake.has_ip = true;
  MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
  // host 시계(millis)가 화면 시계와 달라도 monitor는 host tick 시각만 사용한다.
  monitor.tick(50000U);
  assert(monitor.request(default_request()) == MqttRequestResult::accepted);
  assert(fake.starts == 1U);
  publish(fake, "p");
  monitor.tick(51000U);
  assert(monitor.snapshot().last_message_elapsed_ms == 0U);
  monitor.tick(53500U);
  assert(monitor.snapshot().last_message_elapsed_ms == 2500U);
  assert(monitor.request(default_request()) == MqttRequestResult::unchanged);
}

void test_shutdown_and_destructor_stop_client() {
  FakeClient fake;
  fake.has_ip = true;
  {
    MqttMonitor monitor(client_port(fake), connectivity_port(fake), "01");
    assert(monitor.request(default_request(), 0U) == MqttRequestResult::accepted);
    monitor.shutdown();
    assert(fake.stops == 1U);
    assert(monitor.snapshot(0U).state == MqttMonitorState::inactive);
    monitor.tick(1U);
    assert(fake.starts == 1U);
    assert(monitor.request(default_request(), 2U) == MqttRequestResult::accepted);
    assert(fake.starts == 2U);
  }
  assert(fake.stops == 2U);
}

}  // namespace

int main() {
  test_inactive_before_request();
  test_waits_for_ip_then_starts_with_settings();
  test_maps_link_states_and_errors();
  test_copies_messages_and_counts_missed_generations();
  test_truncated_payload_keeps_total_size();
  test_same_request_keeps_connection_and_changes_restart();
  test_rejects_invalid_settings();
  test_start_failure_retries_after_delay();
  test_elapsed_survives_tick_wraparound();
  test_history_records_each_observed_message();
  test_overloads_use_last_host_tick_time();
  test_shutdown_and_destructor_stop_client();
  return 0;
}
