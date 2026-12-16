#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <windows.h>

#include "app.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/mqtt/mqtt_monitor.hpp"
#include "hmi/mqtt/mqtt_receive_queue.hpp"
#include "hmi/ui/components.hpp"
#include "mqtt/registry_mqtt_settings_store.hpp"
#include "mqtt/winsock_mqtt_client.hpp"
#include "sdl_lvgl_port.hpp"
#include "tests/window_test_mode.hpp"

namespace {
using namespace hmi::mqtt;
using namespace hmi::samples::suite::generated;
using hmi::i18n::Locale;

struct Client {
  MqttLinkStatus status{};
  MqttReceiveQueue queue{};
  unsigned starts = 0;
  std::string outgoing;
  std::string expected_publish = "test/command";
  std::string deferred_host;

  MqttClientPort port() {
    return {this, [](void* self, const MqttConnectionSettings& settings) noexcept {
      auto& client = *static_cast<Client*>(self);
      ++client.starts;
      client.status.state = client.deferred_host == settings.host ? MqttLinkState::connecting
                                                                 : MqttLinkState::subscribed;
      client.status.last_error = MqttLinkError::none;
      return true;
    }, [](void*) noexcept {}, [](void* self) noexcept { return static_cast<Client*>(self)->status; },
    [](void* self, std::uint32_t after, std::uint8_t* data, std::size_t size, MqttMessageInfo& info) noexcept {
      return static_cast<Client*>(self)->queue.copy_after(after, data, size, info);
    }, [](void* self, std::string_view topic, const std::uint8_t* data, std::size_t size) noexcept {
      auto& client = *static_cast<Client*>(self);
      assert(topic == client.expected_publish);
      client.outgoing.assign(reinterpret_cast<const char*>(data), size);
      return MqttPublishResult::queued;
    }};
  }

  void receive(std::string_view payload, std::uint32_t total) {
    status.message_generation = queue.push("test/reply", 10,
        reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size(), total);
  }
};

struct Store {
  mutable MqttBrokerSettings record{};
  mutable unsigned writes = 0;
  bool fail = false;

  MqttSettingsStore port() const {
    return {this, [](const void* context, MqttBrokerSettings& output) noexcept {
      const auto& self = *static_cast<const Store*>(context);
      if (!self.record.valid()) return false;
      output = self.record;
      return true;
    }, [](const void* context, const MqttBrokerSettings& value) noexcept {
      const auto& self = *static_cast<const Store*>(context);
      if (self.fail) return false;
      self.record = value;
      ++self.writes;
      return true;
    }};
  }
};

void verify_registry_store() {
  const auto profile = "mqtt-test-" + std::to_string(GetCurrentProcessId());
  const auto path = "Software\\HmiSample\\" + profile;
  const auto store = hmi::platform::windows::mqtt::registry_mqtt_settings_store(profile.c_str());
  MqttBrokerSettings input;
  assert(input.assign("broker.local", 28883, "fixtures/+/data/#", "fixtures/commands"));
  assert(store.save(store.context, input));
  const auto reopened = hmi::platform::windows::mqtt::registry_mqtt_settings_store(profile.c_str());
  MqttBrokerSettings output;
  assert(reopened.load(reopened.context, output) && input.equals(output));
  assert(!input.assign("broker.local", 1883, "fixtures/#/data", "fixtures/commands"));
  assert(!input.assign("broker.local", 1883, "fixtures/+", "fixtures/#"));
  assert(input.assign("broker.local", 1883, "fixtures/+", "") && input.valid());
  input.schema = 0;
  assert(RegSetKeyValueA(HKEY_CURRENT_USER, path.c_str(), "mqtt_cfg", REG_BINARY, &input, sizeof(input)) == ERROR_SUCCESS);
  assert(!reopened.load(reopened.context, output));
  assert(RegDeleteKeyA(HKEY_CURRENT_USER, path.c_str()) == ERROR_SUCCESS);
}

lv_obj_t* find_label(lv_obj_t* object, std::string_view value) {
  if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(object, &lv_label_class) && value == lv_label_get_text(object)) return object;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(object); ++index) {
    if (auto* label = find_label(lv_obj_get_child(object, index), value)) return label;
  }
  return nullptr;
}

lv_obj_t* visible(std::string_view value) {
  auto* label = find_label(lv_scr_act(), value);
  if (!label) std::fprintf(stderr, "Missing MQTT UI label: %.*s\n", static_cast<int>(value.size()), value.data());
  assert(label);
  return label;
}

void verify_broker_progress(Locale locale, TextId status) {
  auto* panel = lv_obj_get_parent(visible(text(locale, status)));
  auto* spinner = lv_obj_get_child(panel, 0);
  assert(spinner && lv_obj_check_type(spinner, &lv_spinner_class));
  assert(!find_label(lv_scr_act(), text(locale, TextId::mqtt_data_broker_address)));
  assert(find_label(panel, text(locale, TextId::mqtt_data_broker_cancel)));
}

void update() {
  lv_tick_inc(260);
  lv_timer_handler();
  lv_obj_update_layout(lv_scr_act());
}

void click(std::string_view value, lv_event_code_t event = LV_EVENT_CLICKED, bool closes_menu = false) {
  auto* button = lv_obj_get_parent(visible(value));
  assert(!lv_obj_has_state(button, LV_STATE_DISABLED));
  lv_obj_scroll_to_view_recursive(button, LV_ANIM_OFF);
  assert(lv_event_send(button, event, nullptr) == (closes_menu ? LV_RES_INV : LV_RES_OK));
  update();
}

lv_obj_t* find_field(lv_obj_t* object) {
  if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(object, &lv_textarea_class)) return object;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(object); ++index) {
    if (auto* field = find_field(lv_obj_get_child(object, index))) return field;
  }
  return nullptr;
}

void enter_endpoint(hmi::samples::suite::SampleSuiteApp& app, Locale locale,
                    const char* host, const char* port, const char* subscribe = nullptr,
                    const char* publish = nullptr) {
  click(text(locale, TextId::mqtt_data_broker_settings), LV_EVENT_SHORT_CLICKED);
  auto* dialog = lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(
      visible(text(locale, TextId::mqtt_data_broker_address)))));
  const auto type = [&](TextId label, const char* value) {
    if (value == nullptr) return;
    auto* caption = find_label(dialog, text(locale, label));
    assert(caption);
    auto* field = find_field(lv_obj_get_parent(caption));
    assert(field);
    lv_textarea_set_text(field, "");
    assert(lv_event_send(field, LV_EVENT_CLICKED, nullptr) == LV_RES_OK);
    assert(app.handle_utf8_input(value));
    assert(std::strcmp(lv_textarea_get_text(field), value) == 0);
  };
  type(TextId::mqtt_data_broker_address, host);
  type(TextId::mqtt_data_broker_port, port);
  type(TextId::mqtt_data_broker_subscribe, subscribe);
  type(TextId::mqtt_data_publish_topic, publish);
}

void verify_modal_blocks_header(hmi::platform::windows::SdlLvglPort& display, Locale locale) {
  auto* dialog = lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(
      visible(text(locale, TextId::mqtt_data_broker_address)))));
  auto* scrim = lv_obj_get_parent(dialog);
  assert(lv_obj_get_parent(scrim) == lv_scr_act());
  lv_area_t cover{};
  lv_obj_get_coords(scrim, &cover);
  assert(cover.x1 == 0 && cover.y1 == 0 && cover.x2 == lv_disp_get_hor_res(nullptr) - 1 &&
         cover.y2 == lv_disp_get_ver_res(nullptr) - 1);

  const auto try_header = [&](std::string_view label) {
    lv_area_t bounds{};
    lv_obj_get_coords(lv_obj_get_parent(visible(label)), &bounds);
    for (const auto type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) {
      SDL_Event event{};
      event.type = type;
      event.button.button = SDL_BUTTON_LEFT;
      // 전체 입력 모달의 취소 버튼과 겹치지 않는 바깥쪽 여백을 누른다.
      event.button.x = bounds.x1 + 2;
      event.button.y = (bounds.y1 + bounds.y2) / 2;
      assert(SDL_PushEvent(&event) == 1 && display.process_events());
      SDL_Delay(25);
      display.tick();
    }
    update();
    visible(label);
    visible(text(locale, TextId::mqtt_data_broker_connect));
  };
  try_header(text(locale, TextId::common_back));
  const auto other = locale == Locale::en_us ? Locale::ko_kr : Locale::en_us;
  try_header(text(other, locale == Locale::en_us ? TextId::locale_ko : TextId::locale_en));
}

void verify_keyboard_layout(Locale locale) {
  using namespace hmi::ui;
  auto* dialog = lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(
      visible(text(locale, TextId::mqtt_data_broker_address)))));
  assert(lv_obj_get_width(dialog) == 960);
  assert(lv_obj_get_height(dialog) == std::min<lv_coord_t>(kInputModalMaxHeight,
      lv_disp_get_ver_res(nullptr) - kInputModalMargin));
  auto* digit = find_label(dialog, "1");
  assert(digit);
  // Wi-Fi 입력 모달과 같은 숫자행 크기와 시작 위치를 유지한다.
  lv_area_t digit_bounds{};
  lv_area_t panel_bounds{};
  lv_obj_get_coords(lv_obj_get_parent(digit), &digit_bounds);
  lv_obj_get_content_coords(dialog, &panel_bounds);
  assert(lv_area_get_width(&digit_bounds) >= kTouchTarget);
  assert(lv_area_get_height(&digit_bounds) >= kTouchTarget);
  assert(digit_bounds.y1 - panel_bounds.y1 == kInputModalHeaderHeight + kInputModalBodyHeight +
         2 * kInputModalRowGap);

  auto* caption = find_label(dialog, text(locale, TextId::mqtt_data_broker_subscribe));
  assert(caption);
  auto* filter = find_field(lv_obj_get_parent(caption));
  assert(filter);
  const std::string original = lv_textarea_get_text(filter);
  lv_textarea_set_cursor_pos(filter, LV_TEXTAREA_CURSOR_LAST);
  assert(lv_event_send(filter, LV_EVENT_CLICKED, nullptr) == LV_RES_OK);
  const auto toggle_symbols = [&] {
    auto* key = lv_obj_get_parent(visible(text(locale, TextId::text_input_keyboard_symbol)));
    // 모드 전환은 누른 키를 포함한 키 위젯을 다시 만든다.
    (void)lv_event_send(key, LV_EVENT_CLICKED, nullptr);
    update();
  };
  toggle_symbols();
  click("/");
  click(":");
  assert(original + "/:" == lv_textarea_get_text(filter));
  click(text(locale, TextId::text_input_keyboard_backspace));
  click(text(locale, TextId::text_input_keyboard_backspace));
  toggle_symbols();
  assert(original == lv_textarea_get_text(filter));
}

void live_exchange(hmi::platform::windows::SdlLvglPort& display, const char* screenshot,
                   const char* registry_profile, bool restore, bool expect_failure) {
  hmi::platform::windows::mqtt::WinsockMqttClient client;
  MqttMonitor monitor(client.port(), {nullptr, [](void*) noexcept { return true; }}, "LIVEUI");
  Store store;
  const auto settings_port = registry_profile
      ? hmi::platform::windows::mqtt::registry_mqtt_settings_store(registry_profile) : store.port();
  hmi::samples::suite::SampleSuiteApp app;
  hmi::profiles::AppContext context{};
  context.mqtt_monitor = &monitor;
  context.mqtt_settings_store = &settings_port;
  assert(app.begin(context));
  constexpr auto locale = Locale::en_us;
  click(text(locale, TextId::dashboard_card_mqtt_data_title));
  const char* host = std::getenv("HMI_MQTT_HOST");
  const char* port = std::getenv("HMI_MQTT_PORT");
  if (!restore) {
    enter_endpoint(app, locale, host ? host : "127.0.0.1", port ? port : "18883",
                   registry_profile ? "hmi-test/+/+" : nullptr,
                   registry_profile ? "hmi-test/device-01/command" : nullptr);
    verify_modal_blocks_header(display, locale);
    verify_keyboard_layout(locale);
    if (screenshot) {
      lv_refr_now(nullptr);
      assert(display.save_screenshot((std::string(screenshot) + ".dialog.bmp").c_str()));
    }
    click(text(locale, TextId::mqtt_data_broker_connect));
  }
  if (restore) {
    visible("127.0.0.1:18883");
    visible("hmi-test/+/+");
    visible("hmi-test/device-01/command");
  }

  const auto wait_for = [&](auto predicate) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < deadline) {
      monitor.tick(lv_tick_get());
      display.tick();
      if (predicate()) return true;
      SDL_Delay(25);
    }
    return false;
  };
  if (expect_failure) {
    assert(wait_for([&] {
      return find_label(lv_scr_act(), text(locale, TextId::mqtt_data_error_connect_failed)) != nullptr;
    }));
    assert(store.writes == 0);
    visible(text(locale, TextId::mqtt_data_broker_connect));
    std::puts("PASS unreachable broker left the dialog open and was not saved");
    return;
  }
  const auto received = [&](std::string_view suffix, std::string_view expected) {
    const auto& history = monitor.history();
    for (std::size_t index = 0; index < history.size(); ++index) {
      const auto entry = history.at(index);
      const std::string_view topic(entry.topic, entry.topic_length);
      const std::string_view data(reinterpret_cast<const char*>(entry.data), entry.length);
      if (topic.size() >= suffix.size() && topic.substr(topic.size() - suffix.size()) == suffix &&
          data.find(expected) != std::string_view::npos) return true;
    }
    return false;
  };
  assert(wait_for([&] {
    return find_label(lv_scr_act(), text(locale, TextId::mqtt_data_broker_connect)) == nullptr &&
           received("/telemetry", "\"seq\"");
  }));
  MqttBrokerSettings committed;
  assert(settings_port.load(settings_port.context, committed));
  click(text(locale, TextId::mqtt_data_publish_send), LV_EVENT_SHORT_CLICKED);
  visible(text(locale, TextId::mqtt_data_publish_queued));
  assert(wait_for([&] { return received("/reply", "mqtt-data-1"); }));
  if (screenshot) {
    lv_refr_now(nullptr);
    assert(display.save_screenshot(screenshot));
  }
  std::puts(restore ? "PASS new process restored saved settings and exchanged MQTT traffic" :
                     "PASS sample UI applied settings and exchanged MQTT traffic");
}
}  // namespace

int main(int argc, char** argv) {
  bool compact = false;
  bool live = false;
  bool restore = false;
  bool expect_failure = false;
  const char* registry_profile = nullptr;
  const char* screenshot = nullptr;
  for (int index = 1; index < argc; ++index) {
    if (std::strcmp(argv[index], "--compact") == 0) compact = true;
    else if (std::strcmp(argv[index], "--live") == 0) live = true;
    else if (std::strcmp(argv[index], "--live-failure") == 0) { live = true; expect_failure = true; }
    else if (std::strcmp(argv[index], "--restore") == 0) restore = true;
    else if (std::strcmp(argv[index], "--registry") == 0 && index + 1 < argc) registry_profile = argv[++index];
    else screenshot = argv[index];
  }
  hmi::platform::windows::SdlLvglPort display;
  lv_init();
  const bool show_window = hmi::samples::suite::test::show_window();
  assert(display.begin("MQTT interaction", show_window, compact ? 1024 : 1280, compact ? 600 : 800));
  if (live) {
    live_exchange(display, screenshot, registry_profile, restore, expect_failure);
    return 0;
  }
  assert(_putenv_s("HMI_MQTT_HOST", "remote.test") == 0);
  assert(_putenv_s("HMI_MQTT_PORT", "18883") == 0);
  assert(_putenv_s("HMI_MQTT_SUBSCRIBE_TOPIC", "test/reply") == 0);
  assert(_putenv_s("HMI_MQTT_PUBLISH_TOPIC", "test/command") == 0);
  Client client;
  verify_registry_store();
  Store store;
  const auto settings_port = store.port();
  MqttMonitor monitor(client.port(), {nullptr, [](void*) noexcept { return true; }}, "UI1");
  hmi::samples::suite::SampleSuiteApp app;
  hmi::profiles::AppContext context{};
  context.mqtt_monitor = &monitor;
  context.mqtt_settings_store = &settings_port;
  assert(app.begin(context));

  constexpr auto en = Locale::en_us;
  constexpr auto ko = Locale::ko_kr;
  click(text(en, TextId::dashboard_card_mqtt_data_title));
  assert(std::strcmp(monitor.host(), "remote.test") == 0 && monitor.port() == 18883 &&
         std::strcmp(monitor.topic(), "test/reply") == 0);
  visible(text(en, TextId::mqtt_data_status_waiting_message));
  auto* publish_button = lv_obj_get_parent(visible(text(en, TextId::mqtt_data_publish_send)));
  lv_area_t button_bounds{};
  lv_area_t card_bounds{};
  lv_obj_get_coords(publish_button, &button_bounds);
  lv_obj_get_content_coords(lv_obj_get_parent(lv_obj_get_parent(publish_button)), &card_bounds);
  assert(button_bounds.y1 >= card_bounds.y1 && button_bounds.y2 <= card_bounds.y2);
  click(text(en, TextId::mqtt_data_publish_send), LV_EVENT_SHORT_CLICKED);
  assert(client.outgoing == "mqtt-data-1");
  visible(text(en, TextId::mqtt_data_publish_queued));
  for (unsigned index = 1; index <= 52; ++index) {
    client.receive("telemetry", index == 52 ? 200 : 9);
    monitor.tick(lv_tick_get());
    update();
  }
  auto* latest = visible("#52  test/reply\ntelemetry...");
  auto* list = lv_obj_get_parent(latest);
  assert(lv_obj_get_child_cnt(list) == 49);
  assert(lv_obj_get_scroll_bottom(list) <= 8);
  lv_obj_scroll_to_y(list, 120, LV_ANIM_OFF);
  client.receive("next", 4);
  monitor.tick(lv_tick_get());
  update();
  assert(lv_obj_get_scroll_y(list) < 125 && lv_obj_get_scroll_bottom(list) > 8);

  const auto list_offset = lv_obj_get_scroll_y(list);
  click(text(ko, TextId::locale_ko));
  assert(lv_obj_get_parent(visible("#53  test/reply\nnext")) == list);
  assert(lv_obj_get_scroll_y(list) == list_offset);
  visible(text(ko, TextId::mqtt_data_status_receiving));
  click("테마 · 라이트");
  click(text(ko, TextId::theme_dark), LV_EVENT_CLICKED, true);
  visible("#53  test/reply\nnext");
  if (screenshot) {
    lv_refr_now(nullptr);
    assert(display.save_screenshot(screenshot));
  }
  click(text(ko, TextId::common_back));
  client.receive("from dashboard", 14);
  monitor.tick(lv_tick_get());
  click(text(ko, TextId::dashboard_card_mqtt_data_title));
  visible("#54  test/reply\nfrom dashboard");
  client.receive(std::string_view("A\0\xE2\x82", 4), 5);
  monitor.tick(lv_tick_get());
  update();
  visible("#55  test/reply\nA???...");
  assert(client.starts == 1);
  enter_endpoint(app, ko, "lan.example", "65536");
  verify_modal_blocks_header(display, ko);
  verify_keyboard_layout(ko);
  click(text(ko, TextId::mqtt_data_broker_connect));
  visible(text(ko, TextId::mqtt_data_broker_invalid));
  assert(client.starts == 1 && store.writes == 0);
  click(text(ko, TextId::mqtt_data_broker_cancel));

  client.deferred_host = "lan.example";
  enter_endpoint(app, ko, "lan.example", "18884", "other/+", "other/command");
  click(text(ko, TextId::mqtt_data_broker_connect));
  verify_broker_progress(ko, TextId::mqtt_data_status_connecting);
  if (screenshot) {
    lv_refr_now(nullptr);
    assert(display.save_screenshot((std::string(screenshot) + ".connecting.bmp").c_str()));
  }
  assert(store.writes == 0 && std::strcmp(monitor.host(), "lan.example") == 0);
  client.status.state = MqttLinkState::subscribing;
  monitor.tick(lv_tick_get());
  update();
  verify_broker_progress(ko, TextId::mqtt_data_status_subscribing);
  assert(store.writes == 0);
  client.status.last_error = MqttLinkError::subscribe_rejected;
  monitor.tick(lv_tick_get());
  update();
  visible(text(ko, TextId::mqtt_data_error_subscribe_rejected));
  auto* host_field = find_field(lv_obj_get_parent(visible(text(ko, TextId::mqtt_data_broker_address))));
  assert(host_field && std::strcmp(lv_textarea_get_text(host_field), "lan.example") == 0);
  assert(store.writes == 0 && std::strcmp(monitor.host(), "remote.test") == 0);

  click(text(ko, TextId::mqtt_data_broker_connect));
  lv_tick_inc(20100);
  update();
  visible(text(ko, TextId::mqtt_data_broker_timeout));
  assert(store.writes == 0 && std::strcmp(monitor.host(), "remote.test") == 0);

  click(text(ko, TextId::mqtt_data_broker_connect));
  click(text(ko, TextId::mqtt_data_broker_cancel));
  assert(store.writes == 0 && std::strcmp(monitor.host(), "remote.test") == 0);

  client.deferred_host.clear();
  store.fail = true;
  enter_endpoint(app, ko, "lan.example", "18884", "other/+", "other/command");
  click(text(ko, TextId::mqtt_data_broker_connect));
  update();
  visible(text(ko, TextId::mqtt_data_broker_save_failed));
  assert(store.writes == 0 && std::strcmp(monitor.host(), "remote.test") == 0);
  store.fail = false;
  client.expected_publish = "other/command";
  assert(app.handle_key(hmi::profiles::AppKey::enter));
  verify_broker_progress(ko, TextId::mqtt_data_status_connecting);
  assert(store.writes == 0);
  update();
  update();
  assert(find_label(lv_scr_act(), text(ko, TextId::mqtt_data_broker_connect)) == nullptr);
  visible("lan.example:18884");
  visible("other/+");
  visible("other/command");
  assert(store.writes == 1 && !monitor.snapshot().has_message);
  const auto starts_after_success = client.starts;
  enter_endpoint(app, ko, "lan.example", "18884");
  click(text(ko, TextId::mqtt_data_broker_connect));
  update();
  assert(client.starts == starts_after_success && store.writes == 1);
  click(text(ko, TextId::common_back));
  monitor.shutdown();
  click(text(ko, TextId::dashboard_card_mqtt_data_title));
  visible("lan.example:18884");
  visible("other/+");
  visible("other/command");
  assert(client.starts == starts_after_success + 1 && store.writes == 1);
  click(text(ko, TextId::mqtt_data_publish_send), LV_EVENT_SHORT_CLICKED);
  enter_endpoint(app, ko, "lan.example", "18884", "other/+", "");
  click(text(ko, TextId::mqtt_data_broker_connect));
  update();
  assert(find_label(lv_scr_act(), text(ko, TextId::mqtt_data_publish_send)) == nullptr);
}
