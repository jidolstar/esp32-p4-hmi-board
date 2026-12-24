#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <windows.h>

#include "app.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "connectivity/windows_wifi_station_settings_store.hpp"
#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/camera/camera_gallery_ports.hpp"
#include "hmi/goapi/api_key_store.hpp"
#include "hmi/goapi/go_api_time.hpp"
#include "hmi/goapi/go_data_service.hpp"
#include "hmi/power/screen_power_controller.hpp"
#include "hmi/qr/scanner.hpp"
#include "hmi/ui/time_series_plot.hpp"
#include "modules/qr/tests/qr_fixtures.hpp"
#include "monitoring_fixture.hpp"
#include "level_settings_adapter.hpp"
#include "power/memory_screen_power_settings.hpp"
#include "power/registry_screen_power_settings.hpp"
#include "sdl_lvgl_port.hpp"
#include "settings/memory_text_settings.hpp"
#include "settings/registry_settings.hpp"
#include "storage/virtual_storage_access.hpp"
#include "time/virtual_time_sync_ports.hpp"

namespace {

using hmi::apps::go::generated::TextId;
using hmi::apps::go::generated::text;
using hmi::i18n::Locale;
using hmi::platform::windows::SdlLvglPort;

class QrFixtureCamera final : public hmi::camera::CameraPort {
 public:
  bool request_start(std::uint32_t token) noexcept override {
    if (active_) return false;
    active_ = true;
    pending_ = token;
    return true;
  }
  bool request_capture(std::uint32_t) noexcept override { return false; }
  bool take_completion(hmi::camera::CameraCompletion &output) noexcept override {
    if (!pending_) return false;
    output = {pending_, error, {}};
    pending_ = 0;
    return true;
  }
  hmi::camera::CameraFrameLease acquire_preview() noexcept override {
    if (!active_ || pending_ || outstanding_) return {};
    outstanding_ = true;
    ++offered_frames;
    return {{pixels_.data(), pixels_.size(), offered_frames, kSide, kSide, kSide * 2U},
        this, [](void *owner, std::uint32_t) noexcept {
          auto &self = *static_cast<QrFixtureCamera *>(owner);
          assert(self.outstanding_);
          self.outstanding_ = false;
        }};
  }
  void stop() noexcept override {
    assert(!outstanding_);
    active_ = false;
    pending_ = 0;
  }
  [[nodiscard]] bool active() const noexcept { return active_; }

  template<std::size_t Size>
  void show(const std::string_view (&matrix)[Size]) {
    assert(!outstanding_);
    constexpr unsigned scale = 5;
    const auto margin = (kSide - Size * scale) / 2U;
    std::fill(pixels_.begin(), pixels_.end(), 255);
    for (unsigned y = 0; y < Size * scale; ++y) {
      for (unsigned x = 0; x < Size * scale; ++x) {
        const auto offset = ((margin + y) * kSide + margin + x) * 2U;
        pixels_[offset] = pixels_[offset + 1] = matrix[y / scale][x / scale] == '1' ? 0 : 255;
      }
    }
  }

  hmi::camera::CameraError error = hmi::camera::CameraError::none;
  unsigned offered_frames = 0;

 private:
  static constexpr unsigned kSide = 320;
  std::vector<std::uint8_t> pixels_ = std::vector<std::uint8_t>(kSide * kSide * 2U, 255);
  std::uint32_t pending_ = 0;
  bool active_ = false;
  bool outstanding_ = false;
};

std::string detail_history(bool second) {
  hmi::goapi::KstSeconds newest = 0;
  assert(hmi::goapi::parse_kst("2026-12-17 09:41:00", newest));
  std::string reply = R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[{"point_id":"dp_01","data_list":[)";
  for (unsigned row = 0; row < 600; ++row) {
    const auto index = row + (second ? 600U : 0U);
    char stamp[20]{}, entry[96]{};
    hmi::goapi::format_kst(newest - index * 60U, stamp, sizeof(stamp));
    std::snprintf(entry, sizeof(entry), "%s[\"%u\",\"%s\",\"4.%u\",\"available\"]",
                  row ? "," : "", index + 1, stamp, index % 10);
    reply += entry;
  }
  reply += second ? R"(]}]},"meta":{"mode":"history","next_cursor":null}})"
                  : R"(]}]},"meta":{"mode":"history","next_cursor":"c2"}})";
  return reply;
}

std::string instant_series_fixture(std::string_view body) {
  const auto field = [&](std::string_view key) {
    const auto offset = body.find(key);
    assert(offset != std::string_view::npos);
    const auto start = offset + key.size();
    return body.substr(start, body.find('"', start) - start);
  };
  const auto from_text = field(R"("from":")");
  const auto to_text = field(R"("to":")");
  hmi::goapi::KstSeconds from = 0, to = 0;
  assert(hmi::goapi::parse_kst(from_text, from) && hmi::goapi::parse_kst(to_text, to));
  constexpr auto width = 600;
  assert(body.ends_with(R"("bucket_seconds":600})"));
  const auto origin = from - from % width;
  const auto count = (to - origin + width - 1) / width;
  char origin_text[24]{};
  assert(hmi::goapi::format_kst(origin, origin_text, sizeof(origin_text)));
  std::string response = R"({"success":true,"data":{"point_id":"dp_01","from":")";
  response.append(from_text).append(R"(","to":")").append(to_text);
  response.append(R"(","origin":")").append(origin_text).append(R"(","bucket_seconds":600,"buckets":[)");
  for (auto i = 0; i < count; ++i) {
    if (i) response += ',';
    response += i > count / 2 && i < count / 2 + 4 ? R"([3,"4.1","4.8","4.45"])" : "null";
  }
  return response + "]}}";
}

struct FixtureTransport {
  hmi::http::Result result;
  const std::string *sites = nullptr;
  const std::string *latest = nullptr;
  const std::array<std::string, 3> *compare_history = nullptr;
  const std::string *firmware = nullptr;
  unsigned firmware_checks = 0;
  const char *required_key = nullptr;
  unsigned requests = 0;
  unsigned probes = 0;
  hmi::http::Error transport_error = hmi::http::Error::none;
  std::uint16_t http_status = 0;
  bool hold_response = false;
  bool hold_latest = false;
  bool hold_values = false;
  bool hold_history = false;
  bool history_request = false;
  unsigned history_calls = 0;
  bool series_enabled = false;
  unsigned series_calls = 0;
  unsigned cancellations = 0;
  bool latest_request = false;
  bool values_request = false;
  std::uint16_t values_http_status = 0;
  hmi::http::HttpsClientPort port() {
    using namespace hmi::http;
    return {this, [](void *owner, const Request &request, std::uint8_t *out, std::size_t capacity) noexcept {
      auto &fake = *static_cast<FixtureTransport *>(owner);
      ++fake.requests;
      const std::string_view url(request.url);
      fake.history_request = url.ends_with("/data/query") && std::strstr(request.body, "\"history\"");
      fake.latest_request = url.ends_with("/data/query") && !fake.history_request;
      fake.values_request = url.ends_with("/data/value");
      if (fake.firmware && (url.ends_with("/registration") || url.ends_with("/releases/latest"))) {
        const bool check = url.ends_with("/releases/latest");
        assert(request.method == Method::post);
        if (check) {
          assert(std::strstr(request.body, "\"serial\":\"go-hmi-202612-0001\""));
          ++fake.firmware_checks;
        }
        const std::string_view response = check ? std::string_view(*fake.firmware) :
            R"({"success":true,"data":{"status":"registered","serial":"go-hmi-202612-0001"}})";
        if (response.size() > capacity) return false;
        std::memcpy(out, response.data(), response.size());
        fake.result = {State::completed, Error::none, 200, response.size()};
        return true;
      }
      if (request.header_count == 1 && std::strcmp(request.headers[0].name, "Accept") == 0) {
        assert(request.method == Method::get && url.ends_with("/sites"));
        ++fake.probes;
      }
      if (fake.transport_error != Error::none) {
        fake.result = {State::failed, fake.transport_error};
        return true;
      }
      const auto http_status = fake.values_request && fake.values_http_status ?
          fake.values_http_status : fake.http_status;
      if (http_status) {
        fake.result = {State::completed, Error::none, http_status};
        return true;
      }
      if (fake.required_key && std::strcmp(request.headers[0].value, fake.required_key) != 0) {
        fake.result = {};
        fake.result.state = State::completed;
        fake.result.status_code = 401;
        return true;
      }
      if (url.ends_with("/data/series")) {
        ++fake.series_calls;
        if (!fake.series_enabled) {
          fake.result = {State::completed, Error::none, 404};
          return true;
        }
        const auto series = instant_series_fixture(request.body);
        if (series.size() > capacity) return false;
        std::memcpy(out, series.data(), series.size());
        fake.result = {State::completed, Error::none, 200, series.size()};
        return true;
      }
      std::string_view reply;
      std::string history;
      if (url.find("/sites") != std::string_view::npos) reply = fake.sites ? std::string_view(*fake.sites) : go_fixture::kSites;
      else if (fake.history_request) {
        ++fake.history_calls;
        if (fake.compare_history) {
          for (std::size_t i = 0; i < fake.compare_history->size(); ++i) {
            const auto id = "\"cmp" + std::to_string(i) + "\"";
            if (std::strstr(request.body, id.c_str())) reply = (*fake.compare_history)[i];
          }
        } else {
          history = detail_history(std::strstr(request.body, "\"c2\"") != nullptr);
          reply = history;
        }
      } else if (url.find("/data/query") != std::string_view::npos)
        reply = fake.latest ? std::string_view(*fake.latest) : go_fixture::kLatest;
      else if (url.find("/data/value") != std::string_view::npos)
        reply = std::strstr(request.body, "\"daily_water\"") ?
            R"({"success":true,"data":{"type":"daily_water","items":[{"days":[
            {"date":"2026-12-14","values":[{"point_id":"dp_10","value":"21460"}]},
            {"date":"2026-12-15","values":[{"point_id":"dp_10","value":"23080"}]},
            {"date":"2026-12-16","values":[{"point_id":"dp_10","value":"14290"}]}]}]}})" :
            fake.sites ? R"({"success":true,"data":{"type":"extrema","items":[]}})" :
            std::strstr(request.body, "usage") ? go_fixture::kUsage : go_fixture::kExtrema;
      if (reply.empty() || reply.size() > capacity) return false;
      std::memcpy(out, reply.data(), reply.size());
      fake.result = {};
      fake.result.state = State::completed;
      fake.result.status_code = 200;
      fake.result.body_bytes = reply.size();
      return true;
    }, [](void *owner) noexcept {
      const auto &fake = *static_cast<FixtureTransport *>(owner);
      const bool held = fake.hold_response || (fake.latest_request && fake.hold_latest) ||
                        (fake.values_request && fake.hold_values) || (fake.history_request && fake.hold_history);
      return held ? Result{State::running} : fake.result;
    },
    [](void *owner) noexcept {
      auto &fake = *static_cast<FixtureTransport *>(owner);
      ++fake.cancellations;
      fake.result = {State::failed, Error::cancelled};
      fake.history_request = fake.latest_request = fake.values_request = false;
    }};
  }
};

lv_obj_t *find_label(lv_obj_t *node, std::string_view caption, const lv_font_t *font = nullptr) {
  if (lv_obj_has_flag(node, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(node, &lv_label_class) && (caption.empty() || caption == lv_label_get_text(node)) &&
      (!font || lv_obj_get_style_text_font(node, LV_PART_MAIN) == font)) return node;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(node); ++index) {
    if (auto *label = find_label(lv_obj_get_child(node, index), caption, font)) return label;
  }
  return nullptr;
}

lv_obj_t *require_label(TextId id, Locale locale) {
  lv_obj_update_layout(lv_scr_act());
  lv_obj_update_layout(lv_layer_top());
  auto *label = find_label(lv_scr_act(), text(locale, id));
  if (!label) label = find_label(lv_layer_top(), text(locale, id));
  if (!label) std::fprintf(stderr, "Missing label: %s\n", text(locale, id).data());
  assert(label);
  lv_area_t area{};
  lv_obj_get_coords(label, &area);
  assert(area.x1 >= 0 && area.y1 >= 0);
  assert(area.x2 < lv_disp_get_hor_res(nullptr) && area.y2 < lv_disp_get_ver_res(nullptr));
  return label;
}

lv_obj_t *button_for(TextId id, Locale locale) {
  auto *button = lv_obj_get_parent(require_label(id, locale));
  assert(lv_obj_check_type(button, &lv_btn_class));
  assert(lv_obj_get_width(button) >= hmi::ui::kTouchTarget);
  assert(lv_obj_get_height(button) >= hmi::ui::kTouchTarget);
  return button;
}

void pointer_at(SdlLvglPort &port, Uint32 type, int x, int y) {
  SDL_Event event{};
  event.type = type;
  if (type == SDL_MOUSEMOTION) {
    event.motion.x = x;
    event.motion.y = y;
  } else {
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
  }
  assert(SDL_PushEvent(&event) == 1 && port.process_events());
  SDL_Delay(LV_INDEV_DEF_READ_PERIOD + 5);
  port.tick();
}

void click_at(SdlLvglPort &port, lv_obj_t *object) {
  lv_area_t bounds{};
  lv_obj_get_coords(object, &bounds);
  const auto x = (bounds.x1 + bounds.x2) / 2;
  const auto y = (bounds.y1 + bounds.y2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, x, y);
  pointer_at(port, SDL_MOUSEBUTTONUP, x, y);
  SDL_Delay(8);
  port.tick();
}

void click(SdlLvglPort &port, TextId id, Locale locale) { click_at(port, button_for(id, locale)); }

lv_obj_t *verify_settings_header(TextId id, Locale locale, bool detail) {
  auto *title = find_label(lv_scr_act(), text(locale, id), &hmi_go_card_title_24_bold);
  if (!title) std::fprintf(stderr, "Missing settings header: %s\n", text(locale, id).data());
  assert(title);
  auto *back = find_label(lv_obj_get_parent(title), text(locale, TextId::common_back));
  assert((back != nullptr) == detail);
  if (back) assert(lv_obj_get_style_text_font(back, 0) == &hmi_go_control_18_bold);
  return title;
}

void pump_data(SdlLvglPort &port, hmi::goapi::GoDataService &service) {
  for (unsigned i = 0; i < 9; ++i) {
    SDL_Delay(30);
    port.tick();
    service.tick(lv_tick_get());
  }
  lv_obj_update_layout(lv_scr_act());
}

void capture(SdlLvglPort &port, const char *scene) {
  const auto *prefix = SDL_getenv("HMI_TEST_SCREENSHOT_PREFIX");
  if (!prefix) return;
  char path[512]{};
  const int length = std::snprintf(path, sizeof(path), "%s-%s-%d.bmp", prefix, scene,
                                   static_cast<int>(lv_disp_get_hor_res(nullptr)));
  assert(length > 0 && static_cast<std::size_t>(length) < sizeof(path));
  lv_refr_now(nullptr);
  assert(port.save_screenshot(path));
}

void test_comparison(SdlLvglPort &port, const char *board_id) {
  using namespace hmi;
  constexpr auto ko = Locale::ko_kr;
  const auto *directory = SDL_getenv("HMI_TEST_COMPARE_DATA");
  const auto fixture_file = [&](const char *name) {
    std::ifstream input(std::string(directory) + "/" + name, std::ios::binary);
    assert(input);
    return std::string(std::istreambuf_iterator<char>(input), {});
  };
  std::string sites = R"({"success":true,"data":{"site_list":[{"id":"compare-site","name":"비교 농장","point_list":[)";
  std::string latest = R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[)";
  constexpr const char *names[] = {"유량 A", "유량 B", "유량 C", "유량 D", "순간 유량"};
  std::array<std::string, 3> histories;
  for (std::size_t i = 0; i < std::size(names); ++i) {
    const auto id = "cmp" + std::to_string(i);
    if (i) { sites += ','; latest += ','; }
    sites += "{\"id\":\"" + id + "\",\"name\":\"" + names[i] + "\",\"unit\":\"L\",\"kind\":\"" +
        (i == 4 ? "instant" : "cumulative") + "\"}";
    latest += "{\"point_id\":\"" + id +
        "\",\"data_list\":[[\"1\",\"2026-12-17 09:40:00\",\"1000000\",\"available\"]]}";
    if (i >= histories.size()) continue;
    const auto offset = std::to_string(i * 100);
    histories[i] =
        R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[{"point_id":")" +
        id + R"(","data_list":[["1","2026-12-17 09:40:00","1001)" + offset +
        R"(","available"],["2","2026-12-17 09:35:00","1000)" + offset +
        R"(","available"],["3","2026-12-17 09:30:00","999000","available"]]}]},"meta":{"mode":"history","next_cursor":null}})";
  }
  sites += R"(]}]},"meta":{"generated_at":"2026-12-17 09:42:18"}})";
  latest += "]}}";
  if (directory) {
    sites = fixture_file("sites.json");
    latest = fixture_file("latest.json");
    const char *files[] = {"history0.json", "history1.json", "history2.json"};
    for (std::size_t i = 0; i < histories.size(); ++i) histories[i] = fixture_file(files[i]);
  }
  FixtureTransport fixture{};
  fixture.sites = &sites;
  fixture.latest = &latest;
  fixture.compare_history = &histories;
  goapi::GoDataService data(fixture.port(), {nullptr, [](void *) noexcept { return true; }});
  assert(data.begin() && data.configure({"https://go-fixture.invalid/v1", "test-fixture"}));
  platform::connectivity::VirtualWifiSta radio;
  platform::connectivity::MemoryWifiStationSettingsStore store;
  connectivity::WifiStationCredential network{};
  constexpr char ssid[] = "Guest-Network";
  std::memcpy(network.ssid, ssid, sizeof(ssid));
  network.ssid_length = sizeof(ssid) - 1;
  assert(store.save(network));
  connectivity::WifiStaRegistration wifi(radio, store);
  profiles::AppContext context{};
  context.board_id = board_id;
  context.wifi_registration = &wifi;
  context.go_data = &data;
  apps::go::GoApp app;
  assert(app.begin(context));
  for (int i = 0; i < 8 && !data.connection_verified(); ++i) pump_data(port, data);
  assert(data.connection_verified());
  pump_data(port, data);
  click(port, TextId::home_start, ko);
  lv_obj_t *site = nullptr;
  for (int i = 0; i < 8 && !site; ++i) {
    pump_data(port, data);
    site = find_label(lv_scr_act(), "비교 농장");
  }
  assert(site);
  click_at(port, lv_obj_get_parent(site));
  pump_data(port, data);
  click(port, TextId::monitor_compare_select, ko);
  pump_data(port, data);
  const auto select = [&](std::size_t i) {
    auto *name = find_label(lv_scr_act(), names[i]);
    assert(name);
    click_at(port, lv_obj_get_parent(lv_obj_get_parent(name)));
    pump_data(port, data);
  };
  const auto open = [](const char *caption) {
    auto *label = find_label(lv_scr_act(), caption);
    assert(label);
    auto *button = lv_obj_get_parent(label);
    assert(lv_obj_get_x2(button) < lv_disp_get_hor_res(nullptr));
    return button;
  };
  select(0);
  assert(lv_obj_has_state(open("비교 보기 1/3"), LV_STATE_DISABLED));
  select(4);
  assert(lv_obj_has_state(open("비교 보기 1/3"), LV_STATE_DISABLED));
  select(1);
  select(2);
  select(3);
  capture(port, "compare-selection");
  click_at(port, open("비교 보기 3/3"));
  pump_data(port, data);
  click(port, TextId::monitor_detail_six_hours, ko);
  for (int i = 0; i < 10 && !data.history_status(2).has_data; ++i) pump_data(port, data);
  pump_data(port, data);
  double combined_usage = 0;
  for (std::size_t i = 0; i < histories.size(); ++i) {
    assert(data.history_status(i).has_data && data.history(i)->stats(true).count > 0);
    combined_usage += data.history(i)->stats(true).usage;
    assert(data.history_info(i).range_seconds == 21600);
  }
  assert(combined_usage > 0);
  capture(port, "compare-interval-usage");
  const auto calls = fixture.history_calls;
  click(port, TextId::monitor_compare_total, ko);
  pump_data(port, data);
  assert(fixture.history_calls == calls);
  capture(port, "compare-counter-total");
  click(port, TextId::monitor_detail_list, ko);
  pump_data(port, data);
  click_at(port, open("비교 보기 3/3"));
  pump_data(port, data);
  assert(data.history_info(0).range_seconds == 21600);
  click(port, TextId::monitor_detail_list, ko);
  pump_data(port, data);
  click(port, TextId::monitor_compare_select, ko);
  pump_data(port, data);
  click(port, TextId::monitor_compare_select, ko);
  pump_data(port, data);
  assert(lv_obj_has_state(open("비교 보기 0/3"), LV_STATE_DISABLED));
}

void test_firmware_update_notice(SdlLvglPort &port, const char *board_id) {
  using namespace hmi;
  constexpr auto ko = Locale::ko_kr;
  platform::connectivity::VirtualWifiSta radio;
  platform::connectivity::MemoryWifiStationSettingsStore networks;
  connectivity::WifiStationCredential network{};
  constexpr char ssid[] = "Guest-Network";
  std::memcpy(network.ssid, ssid, sizeof(ssid));
  network.ssid_length = sizeof(ssid) - 1;
  assert(networks.save(network));
  connectivity::WifiStaRegistration wifi(radio, networks);
  const auto *fixture_env = std::strcmp(board_id, "jc1060p470c") == 0 ?
      "GO_TEST_DOCKER_FIRMWARE_7" : "GO_TEST_DOCKER_FIRMWARE_10";
  const auto *docker_reply = SDL_getenv(fixture_env);
  const std::string firmware = docker_reply ? std::string(docker_reply) :
      std::string(R"({"success":true,"data":{"status":"update_available","release":{"board":")") +
          board_id + R"(","version":"1.0.6","ota":{"size":3000000,"sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","path":"/api/hmi/v1/releases/13/ota"}}}})";
  FixtureTransport fixture{};
  fixture.firmware = &firmware;
  goapi::GoDataService data(fixture.port(), {&wifi, [](void *owner) noexcept {
    return static_cast<connectivity::WifiStaRegistration *>(owner)->snapshot().has_ip;
  }});
  assert(data.begin() && data.configure({"https://go-fixture.invalid/v1", "test-fixture"}));
  profiles::AppContext context{};
  context.board_id = board_id;
  context.hardware_id = "02aabbccddee";
  context.wifi_registration = &wifi;
  context.go_data = &data;
  struct Installer {
    unsigned starts = 0;
    unsigned restarts = 0;
    goapi::OtaProgress progress{};
    goapi::OtaInstallRequest request{};
  } installer;
  const goapi::OtaInstallPort install_port{&installer,
      [](void* object, const goapi::OtaInstallRequest& request) noexcept {
        auto &mock = *static_cast<Installer*>(object);
        mock.request = request;
        mock.progress = {goapi::OtaPhase::preparing};
        ++mock.starts;
        return true;
      },
      [](void* object) noexcept { return static_cast<Installer*>(object)->progress; },
      [](void* object) noexcept { ++static_cast<Installer*>(object)->restarts; }};
  context.ota_install = &install_port;
  apps::go::GoApp app;
  assert(app.begin(context));
  assert(!find_label(lv_scr_act(), "새 버전 1.0.6"));
  for (int attempt = 0; attempt < 12 &&
      !find_label(lv_scr_act(), "새 버전 1.0.6"); ++attempt) pump_data(port, data);
  auto *notice = find_label(lv_scr_act(), "새 버전 1.0.6");
  assert(notice && fixture.firmware_checks == 1);
  lv_area_t bounds{};
  lv_obj_get_coords(notice, &bounds);
  assert(bounds.y1 >= 0 && bounds.y2 < lv_disp_get_ver_res(nullptr));
  capture(port, "firmware-home-ko-light");
  click_at(port, lv_obj_get_parent(notice));
  verify_settings_header(TextId::settings_title, ko, false);
  auto *install = button_for(TextId::updates_install, ko);
  assert(find_label(install, "새 버전 1.0.6"));
  click_at(port, install);
  require_label(TextId::updates_install_prompt, ko);
  assert(installer.starts == 0);
  click(port, TextId::updates_cancel, ko);
  assert(installer.starts == 0);
  click_at(port, install);
  auto *confirm = find_label(lv_layer_top(), text(ko, TextId::updates_install));
  if (!confirm) {
    auto *title = require_label(TextId::updates_install_prompt, ko);
    confirm = find_label(lv_obj_get_parent(title), text(ko, TextId::updates_install));
  }
  assert(confirm);
  click_at(port, lv_obj_get_parent(confirm));
  pump_data(port, data);
  assert(installer.starts == 1 && fixture.firmware_checks == 1);
  assert(std::strstr(installer.request.image_marker, board_id));
  assert(std::strstr(installer.request.body, board_id));
  installer.progress = {goapi::OtaPhase::downloading, goapi::OtaError::none, installer.request.size / 2};
  pump_data(port, data);
  require_label(TextId::updates_downloading, ko);
  assert(find_label(lv_layer_top(), "50%"));
  capture(port, "firmware-install-ko-light");
  installer.progress = {goapi::OtaPhase::verifying, goapi::OtaError::none, installer.request.size};
  pump_data(port, data);
  require_label(TextId::updates_verifying, ko);
  installer.progress = {goapi::OtaPhase::failed, goapi::OtaError::image};
  pump_data(port, data);
  require_label(TextId::updates_verify_failed, ko);
  assert(installer.restarts == 0);
  click(port, TextId::updates_retry, ko);
  pump_data(port, data);
  assert(installer.starts == 2);
  installer.progress = {goapi::OtaPhase::restarting, goapi::OtaError::none, installer.request.size};
  pump_data(port, data);
  require_label(TextId::updates_restarting, ko);
  for (int attempt = 0; attempt < 5 && installer.restarts == 0; ++attempt) pump_data(port, data);
  assert(installer.restarts == 1);
}

void test_device_setup(SdlLvglPort &port, const char *board_id) {
  using namespace hmi;
  constexpr auto ko = Locale::ko_kr;
  constexpr char fixture_key[] = "go_data_0123456789012345678901234567890123456789AbCdEfGh";
  constexpr char rejected_key[] = "go_data_0123456789012345678901234567890123456789AbCdEfGz";
  static_assert(goapi::valid_api_key(fixture_key) && goapi::valid_api_key(rejected_key));
  static_assert(!goapi::valid_api_key("go_data_0123456789012345678901234567890123456789AbCdEfG_"));
  static_assert(!goapi::valid_api_key("GO_data_0123456789012345678901234567890123456789AbCdEfGh"));
  goapi::ApiKey saved;
  const auto *scope = saved.bytes.data();
  const goapi::ApiKeyStore store{scope,
      [](const char *source, goapi::ApiKey &target) noexcept {
        if (!*source) return false;
        std::strcpy(target.bytes.data(), source);
        return true;
      },
      [](const char *destination, std::string_view key) noexcept {
        if (!goapi::valid_api_key(key)) return false;
        auto *buffer = const_cast<char *>(destination);
        std::memcpy(buffer, key.data(), key.size());
        buffer[key.size()] = '\0';
        return true;
      }};
  platform::connectivity::MemoryWifiStationSettingsStore networks;
  {
    platform::connectivity::VirtualWifiSta radio;
    QrFixtureCamera qr_camera;
    qr::Scanner qr_scanner(nullptr, [](void *) noexcept { return true; });
    connectivity::WifiStaRegistration wifi(radio, networks);
    FixtureTransport fixture{};
    fixture.required_key = fixture_key;
    goapi::GoDataService data(fixture.port(), {&wifi, [](void *owner) noexcept {
      return static_cast<connectivity::WifiStaRegistration *>(owner)->snapshot().has_ip;
    }});
    assert(data.begin());
    profiles::AppContext context{};
    context.board_id = board_id;
    context.wifi_registration = &wifi;
    context.go_data = &data;
    context.go_api_key_store = &store;
    context.camera_preview = &qr_camera;
    context.qr_scanner = &qr_scanner;
    apps::go::GoApp app;
    assert(app.begin(context));
    pump_data(port, data);
    require_label(TextId::home_setup_wifi, ko);
    assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_open_account)));
    assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    capture(port, "setup-required-ko");
    click(port, TextId::home_setup_later, ko);
    click(port, TextId::home_start, ko);
    assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_required)));
    assert(!lv_obj_has_state(button_for(TextId::home_recovery_wifi, ko), LV_STATE_DISABLED));
    capture(port, "setup-deferred-ko");
    click(port, TextId::nav_settings, ko);
    verify_settings_header(TextId::settings_title, ko, false);
    require_label(TextId::settings_appearance, ko);
    auto *unconfigured = require_label(TextId::settings_device_unconfigured, ko);
    const auto red = lv_obj_get_style_text_color(unconfigured, LV_PART_MAIN);
    assert(red.full == lv_color_hex(0xA22830).full);
    capture(port, "settings-hub-ko");
    click(port, TextId::settings_dark, ko);
    const auto dark_red = lv_obj_get_style_text_color(unconfigured, LV_PART_MAIN);
    assert(dark_red.full == lv_color_hex(0xFFB4AC).full);
    capture(port, "settings-hub-dark-unconfigured-ko");
    click(port, TextId::settings_wifi, ko);
    click(port, TextId::wifi_action_manual_entry, ko);
    require_label(TextId::wifi_field_ssid, ko);
    require_label(TextId::text_input_keyboard_next, ko);
    auto *character = find_label(lv_layer_top(), "q");
    assert(character);
    auto *character_key = lv_obj_get_parent(character);
    auto *shift_key = button_for(TextId::text_input_keyboard_shift, ko);
    const auto character_fill = lv_obj_get_style_bg_color(character_key, LV_PART_MAIN);
    const auto glyph_color = lv_obj_get_style_text_color(character, LV_PART_MAIN);
    assert(lv_color_brightness(glyph_color) - lv_color_brightness(character_fill) > 100);
    assert(lv_obj_get_style_border_width(character_key, LV_PART_MAIN) == 0);
    assert(lv_obj_get_style_bg_color(shift_key, LV_PART_MAIN).full != character_fill.full);
    capture(port, "wifi-manual-dark-ko");
    click(port, TextId::text_input_keyboard_shift, ko);
    assert(find_label(lv_layer_top(), "Q"));
    assert(lv_obj_get_style_border_width(button_for(TextId::text_input_keyboard_shift, ko), LV_PART_MAIN) == 1);
    capture(port, "wifi-manual-dark-shift-ko");
    click(port, TextId::wifi_action_cancel, ko);
    click(port, TextId::common_back, ko);
    click(port, TextId::settings_light, ko);
    click(port, TextId::settings_account, ko);
    require_label(TextId::setup_wifi_required, ko);
    assert(lv_obj_has_state(button_for(TextId::setup_key_edit, ko), LV_STATE_DISABLED));
    assert(lv_obj_has_state(button_for(TextId::setup_key_retry, ko), LV_STATE_DISABLED));
    click(port, TextId::setup_key_edit, ko);
    assert(!app.handle_utf8_input(fixture_key));
    capture(port, "account-wifi-required-ko");
    click(port, TextId::common_back, ko);
    click(port, TextId::dashboard_card_display_data_title, ko);
    require_label(TextId::setup_wifi_required, ko);
    capture(port, "display-data-wifi-required-ko");
    assert(data.catalog_status().state == goapi::FetchState::idle && fixture.requests == 0);
    click(port, TextId::home_setup_open_wifi, ko);
    require_label(TextId::wifi_scan_refresh, ko);
    click(port, TextId::common_back, ko);
    click(port, TextId::nav_home, ko);
    click(port, TextId::home_setup_open_wifi, ko);
    auto *blocked_monitor = button_for(TextId::nav_monitor, ko);
    assert(lv_obj_has_state(blocked_monitor, LV_STATE_DISABLED));
    click_at(port, blocked_monitor);
    for (int attempt = 0; attempt < 5 && !find_label(lv_scr_act(), "HMI-LAB"); ++attempt)
      pump_data(port, data);
    auto *network = find_label(lv_scr_act(), "HMI-LAB");
    assert(network);
    capture(port, "wifi-scan-ko");
    click_at(port, network);
    require_label(TextId::wifi_editor_selected_title, ko);
    capture(port, "wifi-password-ko");
    auto *letter = find_label(lv_layer_top(), "s");
    assert(letter);
    auto *key = lv_obj_get_parent(letter);
    assert(lv_obj_get_height(key) >= hmi::ui::kTouchTarget);
    const int glyph_brightness = lv_color_brightness(lv_obj_get_style_text_color(letter, LV_PART_MAIN));
    const int key_brightness = lv_color_brightness(lv_obj_get_style_bg_color(key, LV_PART_MAIN));
    assert(key_brightness - glyph_brightness > 100);
    click_at(port, key);
    assert(app.handle_utf8_input("tarter123"));
    auto *eye = find_label(lv_layer_top(), LV_SYMBOL_EYE_OPEN);
    assert(eye);
    auto *password = lv_obj_get_parent(lv_obj_get_parent(eye));
    assert(find_label(password, "*") && !find_label(password, "s"));
    click_at(port, lv_obj_get_parent(eye));
    assert(find_label(password, LV_SYMBOL_EYE_CLOSE) && find_label(password, "s"));
    click_at(port, lv_obj_get_parent(find_label(password, LV_SYMBOL_EYE_CLOSE)));
    assert(find_label(password, "*") && !find_label(password, "s"));
    fixture.transport_error = http::Error::network;
    click(port, TextId::wifi_action_connect, ko);
    require_label(TextId::wifi_status_connecting, ko);
    for (int attempt = 0; attempt < 5 &&
        !find_label(lv_scr_act(), text(ko, TextId::wifi_status_connected)); ++attempt) pump_data(port, data);
    assert(wifi.snapshot().has_ip && wifi.snapshot().has_saved_credential);
    assert(networks.save_count() == 1);

    click(port, TextId::common_back, ko);
    require_label(TextId::settings_title, ko);
    click(port, TextId::nav_home, ko);
    require_label(TextId::monitor_status_unreachable, ko);
    assert(fixture.probes == 1 && !data.configured());
    assert(!lv_obj_has_state(button_for(TextId::home_recovery_retry, ko), LV_STATE_DISABLED));
    assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_account)));
    capture(port, "go-unreachable-ko");
    click(port, TextId::nav_settings, ko);
    click(port, TextId::settings_account, ko);
    assert(!lv_obj_has_state(button_for(TextId::setup_key_edit, ko), LV_STATE_DISABLED));
    fixture.transport_error = http::Error::tls;
    click(port, TextId::setup_key_retry, ko);
    pump_data(port, data);
    require_label(TextId::monitor_status_tls, ko);
    click(port, TextId::setup_key_edit, ko);
    require_label(TextId::setup_qr_start, ko);
    assert(app.handle_utf8_input(rejected_key));
    click(port, TextId::setup_cancel, ko);
    assert(!saved.bytes[0] && !data.configured());
    fixture.transport_error = http::Error::timeout;
    click(port, TextId::setup_key_retry, ko);
    pump_data(port, data);
    require_label(TextId::monitor_status_timeout, ko);
    fixture.transport_error = http::Error::none;
    fixture.http_status = 503;
    click(port, TextId::setup_key_retry, ko);
    pump_data(port, data);
    require_label(TextId::monitor_status_server, ko);
    fixture.http_status = 0;
    click(port, TextId::setup_key_retry, ko);
    pump_data(port, data);
    assert(data.reachability_status().state == goapi::FetchState::ready && !data.configured());
    click(port, TextId::setup_key_edit, ko);
    capture(port, "account-keyboard-light-ko");
    assert(app.handle_utf8_input("cancelledDraft"));
    click(port, TextId::setup_cancel, ko);
    assert(!saved.bytes[0] && !data.configured());
    click(port, TextId::common_back, ko);
    click(port, TextId::settings_dark, ko);
    click(port, TextId::nav_home, ko);
    require_label(TextId::home_setup_account, ko);
    assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    click(port, TextId::home_setup_open_account, ko);
    click(port, TextId::setup_key_edit, ko);
    capture(port, "account-keyboard-dark-ko");
    assert(!find_label(lv_layer_top(), "등록") && !find_label(lv_layer_top(), "저장 및 조회"));
    assert(!find_label(lv_layer_top(), "보기"));
    assert(!find_label(lv_layer_top(), text(ko, TextId::text_input_keyboard_symbol)));
    for (const auto *caption : {",", ".", "_"}) assert(!find_label(lv_layer_top(), caption));
    auto *prefix = find_label(lv_layer_top(), goapi::kApiKeyPrefix);
    assert(prefix);
    auto *field = lv_obj_get_child(lv_obj_get_parent(prefix), 1);
    assert(lv_obj_check_type(field, &lv_textarea_class));
    assert(!lv_textarea_get_password_mode(field) && std::strlen(lv_textarea_get_text(field)) == 0);
    click(port, TextId::text_input_keyboard_shift, ko);
    auto *uppercase_key = find_label(lv_layer_top(), "A");
    assert(uppercase_key);
    click_at(port, lv_obj_get_parent(uppercase_key));
    auto *digit = find_label(lv_layer_top(), "0");
    assert(digit);
    click_at(port, lv_obj_get_parent(digit));
    assert(app.handle_utf8_input("_"));
    require_label(TextId::setup_key_invalid, ko);
    assert(app.handle_utf8_input("é"));
    assert(std::strcmp(lv_label_get_text(lv_textarea_get_label(field)), "A0") == 0);
    click(port, TextId::text_input_keyboard_backspace, ko);
    click(port, TextId::text_input_keyboard_backspace, ko);
    click(port, TextId::text_input_keyboard_backspace, ko);
    assert(find_label(lv_layer_top(), goapi::kApiKeyPrefix));
    char long_key[goapi::kApiKeySuffixLength + 2]{};
    std::memset(long_key, 'A', sizeof(long_key) - 1);
    assert(app.handle_utf8_input(long_key));
    require_label(TextId::setup_key_too_long, ko);
    assert(std::strlen(lv_textarea_get_text(field)) == 0);
    long_key[goapi::kApiKeySuffixLength] = '\0';
    assert(app.handle_utf8_input(long_key));
    assert(std::strlen(lv_textarea_get_text(field)) == goapi::kApiKeySuffixLength);
    assert(app.handle_utf8_input("X"));
    require_label(TextId::setup_key_too_long, ko);
    assert(std::strlen(lv_textarea_get_text(field)) == goapi::kApiKeySuffixLength);
    click(port, TextId::setup_cancel, ko);
    click(port, TextId::setup_key_edit, ko);
    click(port, TextId::setup_key_save, ko);
    require_label(TextId::setup_key_invalid, ko);
    assert(!saved.bytes[0] && !data.configured());
    assert(app.handle_utf8_input("short"));
    click(port, TextId::setup_key_save, ko);
    require_label(TextId::setup_key_invalid, ko);
    assert(!saved.bytes[0] && !data.configured());
    const auto requests_before_paste = fixture.requests;
    // CTest의 가상 클립보드에서만 단축키를 재현하고 실사용 클립보드는 건드리지 않는다.
    if (std::strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0) {
      port.set_text_input({&app, [](void *context, const char *text) {
        static_cast<apps::go::GoApp *>(context)->handle_utf8_input(text);
      }});
      assert(SDL_SetClipboardText(rejected_key) == 0);
      SDL_Event paste{};
      paste.type = SDL_KEYDOWN;
      paste.key.keysym.sym = SDLK_v;
      paste.key.keysym.scancode = SDL_SCANCODE_V;
      paste.key.keysym.mod = KMOD_LCTRL;
      assert(SDL_PushEvent(&paste) == 1 && port.process_events());
      port.set_text_input({});
    } else {
      assert(app.handle_utf8_input(rejected_key));
    }
    auto *paste_prefix = find_label(lv_layer_top(), goapi::kApiKeyPrefix);
    assert(paste_prefix);
    auto *paste_field = lv_obj_get_child(lv_obj_get_parent(paste_prefix), 1);
    assert(std::strcmp(lv_textarea_get_text(paste_field),
                       rejected_key + goapi::kApiKeyPrefix.size()) == 0);
    assert(!saved.bytes[0] && !data.configured() && fixture.requests == requests_before_paste);
    fixture.transport_error = http::Error::tls;
    click(port, TextId::setup_key_save, ko);
    pump_data(port, data);
    require_label(TextId::monitor_status_tls, ko);
    assert(std::strcmp(saved.bytes.data(), rejected_key) == 0);
    click(port, TextId::setup_key_edit, ko);
    require_label(TextId::setup_qr_start, ko);
    click(port, TextId::setup_cancel, ko);
    fixture.transport_error = http::Error::none;
    click(port, TextId::setup_key_retry, ko);
    pump_data(port, data);
    require_label(TextId::monitor_status_auth, ko);
    click(port, TextId::common_back, ko);
    click(port, TextId::nav_home, ko);
    require_label(TextId::home_setup_auth, ko);
    assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    click(port, TextId::home_setup_open_account, ko);
    click(port, TextId::setup_key_edit, ko);
    auto *qr_prefix = find_label(lv_layer_top(), goapi::kApiKeyPrefix);
    assert(qr_prefix);
    auto *qr_field = lv_obj_get_child(lv_obj_get_parent(qr_prefix), 1);
    assert(app.handle_utf8_input("draft"));
    lv_textarea_set_cursor_pos(qr_field, 2);

    qr_camera.error = camera::CameraError::probe_failed;
    click(port, TextId::setup_qr_start, ko);
    pump_data(port, data);
    require_label(TextId::setup_qr_unavailable, ko);
    assert(!qr_camera.active());
    assert(std::strcmp(lv_textarea_get_text(qr_field), "draft") == 0);
    assert(lv_textarea_get_cursor_pos(qr_field) == 2);

    qr_camera.error = camera::CameraError::none;
    qr_camera.show(qr::fixtures::kGoKey);
    click(port, TextId::setup_qr_start, ko);
    for (unsigned i = 0; i < 4 && !qr_camera.offered_frames; ++i) pump_data(port, data);
    assert(qr_camera.offered_frames > 0 && qr_camera.active());
    assert(!find_label(lv_layer_top(), text(ko, TextId::setup_key_save)));
    capture(port, "account-qr-scan-dark-ko");
    click(port, TextId::setup_qr_manual, ko);
    qr_scanner.run_pending();
    pump_data(port, data);
    assert(!qr_camera.active());
    assert(std::strcmp(lv_textarea_get_text(qr_field), "draft") == 0);
    assert(lv_textarea_get_cursor_pos(qr_field) == 2);

    qr_camera.show(qr::fixtures::kText);
    click(port, TextId::setup_qr_start, ko);
    for (unsigned i = 0; i < 5 && !find_label(lv_layer_top(), text(ko, TextId::setup_qr_invalid)); ++i) {
      pump_data(port, data);
      qr_scanner.run_pending();
    }
    require_label(TextId::setup_qr_invalid, ko);
    assert(qr_camera.active());
    const auto requests_before_qr = fixture.requests;
    const auto probes_before_qr = fixture.probes;
    qr_camera.show(qr::fixtures::kGoKey);
    for (unsigned i = 0; i < 5 && qr_camera.active(); ++i) {
      pump_data(port, data);
      qr_scanner.run_pending();
    }
    require_label(TextId::setup_key_save, ko);
    assert(!qr_camera.active() && std::strcmp(lv_textarea_get_text(qr_field),
        fixture_key + goapi::kApiKeyPrefix.size()) == 0);
    require_label(TextId::setup_qr_complete, ko);
    assert(find_label(lv_layer_top(), "48/48"));
    assert(app.handle_key(profiles::AppKey::enter));
    assert(std::strcmp(saved.bytes.data(), rejected_key) == 0);
    assert(fixture.requests == requests_before_qr && fixture.probes == probes_before_qr);
    click(port, TextId::setup_key_save, ko);
    pump_data(port, data);
    assert(data.latest_status().has_data && std::strcmp(saved.bytes.data(), fixture_key) == 0);
    require_label(TextId::monitor_status_ready, ko);
    capture(port, "api-ready-ko");
    click(port, TextId::common_back, ko);
    require_label(TextId::settings_theme, ko);
    click(port, TextId::settings_light, ko);
    click(port, TextId::nav_home, ko);
    assert(!lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
    assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_required)));
    click(port, TextId::home_start, ko);
    pump_data(port, data);
    assert(find_label(lv_scr_act(), "가상농장"));
    fixture.http_status = 503;
    click(port, TextId::monitor_refresh, ko);
    pump_data(port, data);
    if (!find_label(lv_scr_act(), text(ko, TextId::monitor_refresh))) pump_data(port, data);
    require_label(TextId::monitor_stale, ko);
    assert(find_label(lv_scr_act(), "가상농장"));
    assert(lv_obj_has_state(button_for(TextId::nav_monitor, ko), LV_STATE_DISABLED));
    fixture.http_status = 0;
    click(port, TextId::monitor_refresh, ko);
    pump_data(port, data);
    assert(find_label(lv_scr_act(), "가상농장"));
    click(port, TextId::nav_settings, ko);
    click(port, TextId::settings_account, ko);
    click(port, TextId::setup_key_edit, ko);
    click(port, TextId::setup_qr_start, ko);
    assert(qr_camera.active());
    radio.force_disconnect();
    pump_data(port, data);
    require_label(TextId::setup_wifi_required, ko);
    qr_scanner.run_pending();
    assert(!qr_camera.active() && !find_label(lv_layer_top(), text(ko, TextId::setup_qr_manual)));
    assert(!find_label(lv_scr_act(), "가상농장"));
    assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_refresh)));
  }
  platform::connectivity::VirtualWifiSta radio;
  radio.set_scenario(platform::connectivity::VirtualWifiScenario::authentication_failure);
  connectivity::WifiStaRegistration wifi(radio, networks);
  FixtureTransport fixture{};
  fixture.required_key = fixture_key;
  goapi::GoDataService data(fixture.port(), {&wifi, [](void *owner) noexcept {
    return static_cast<connectivity::WifiStaRegistration *>(owner)->snapshot().has_ip;
  }});
  assert(data.begin());
  profiles::AppContext context{};
  context.board_id = board_id;
  context.wifi_registration = &wifi;
  context.go_data = &data;
  context.go_api_key_store = &store;
  apps::go::GoApp app;
  assert(app.begin(context) && data.configured());
  for (int attempt = 0; attempt < 12 &&
      wifi.snapshot().state != connectivity::WifiRegistrationState::connecting; ++attempt) {
    SDL_Delay(25);
    port.tick();
  }
  require_label(TextId::home_wifi_connecting, ko);
  require_label(TextId::monitor_status_offline, ko);
  assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_required)));
  assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
  assert(fixture.requests == 0);
  capture(port, "home-wifi-connecting-ko");
  for (int attempt = 0; attempt < 8 &&
      !find_label(lv_scr_act(), text(ko, TextId::home_setup_wifi)); ++attempt) pump_data(port, data);
  require_label(TextId::home_setup_wifi, ko);
  assert(wifi.snapshot().has_saved_credential && !wifi.snapshot().has_ip);
  assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
  assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_open_account)));
  assert(data.catalog_status().state == goapi::FetchState::idle && fixture.requests == 0);
  radio.set_scenario(platform::connectivity::VirtualWifiScenario::normal);
  fixture.hold_response = true;
  constexpr char retry_ssid[] = "Guest-Network";
  assert(wifi.connect_hidden(reinterpret_cast<const std::uint8_t *>(retry_ssid), sizeof(retry_ssid) - 1,
                             nullptr, 0, connectivity::WifiSecurity::open));
  for (int attempt = 0; attempt < 5 && fixture.requests == 0; ++attempt) pump_data(port, data);
  assert(wifi.snapshot().has_ip && fixture.requests > 0);
  require_label(TextId::home_connected, ko);
  require_label(TextId::monitor_status_loading, ko);
  assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_required)));
  assert(lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
  capture(port, "home-go-connecting-ko");
  click(port, TextId::nav_settings, ko);
  click(port, TextId::settings_dark, ko);
  click(port, TextId::nav_home, ko);
  require_label(TextId::monitor_status_loading, ko);
  capture(port, "home-go-connecting-dark-ko");
  fixture.hold_response = false;
  for (int attempt = 0; attempt < 5 &&
      !find_label(lv_scr_act(), text(ko, TextId::monitor_status_ready)); ++attempt) pump_data(port, data);
  assert(wifi.snapshot().has_ip && data.latest_status().has_data);
  require_label(TextId::monitor_status_ready, ko);
  assert(!lv_obj_has_state(button_for(TextId::home_start, ko), LV_STATE_DISABLED));
  assert(!find_label(lv_scr_act(), text(ko, TextId::home_setup_required)));
}

void test_original_settings(SdlLvglPort &port, const char *board_id) {
  using namespace hmi;
  constexpr auto ko = Locale::ko_kr;
  struct Levels {
    std::uint8_t brightness = 8;
    std::uint8_t volume = 5;
    unsigned previews = 0;
    bool has_clip = false;
  } levels;
  const settings::LevelSettingsPort level_port{
      &levels,
      [](void *ctx, std::uint8_t &brightness, std::uint8_t &volume, bool &has_brightness, bool &has_volume) {
        const auto &current = *static_cast<Levels *>(ctx);
        brightness = current.brightness;
        volume = current.volume;
        has_brightness = has_volume = true;
        return true;
      },
      [](void *ctx, std::uint8_t value) { static_cast<Levels *>(ctx)->brightness = value; return true; },
      [](void *ctx, std::uint8_t value) { static_cast<Levels *>(ctx)->volume = value; return true; },
      [](void *, std::uint8_t) { return true; },
      [](void *, std::uint8_t) { return true; },
      [](void *ctx) {
        auto &current = *static_cast<Levels *>(ctx);
        ++current.previews;
        return current.has_clip;
      },
      [](void *) { return true; },
      [](void *ctx, audio::PreviewClip clip) { static_cast<Levels *>(ctx)->has_clip = clip.valid(); }};
  power::ScreenPowerController power_controller;
  platform::windows::power::MemoryScreenPowerSettings power_store;
  power::PowerSavingPorts power_ports{};
  power_ports.backlight = {nullptr, [](void *, power::BacklightMode) noexcept { return true; }};
  power_ports.store = power_store.store();
  assert(power_controller.begin(power_ports));

  platform::windows::time::VirtualTimeSyncPorts virtual_clock;
  virtual_clock.set_rtc({2026, 11, 7, 11, 10, 0});
  virtual_clock.set_network_time({2026, 11, 7, 11, 11, 22});
  auto time_ports = virtual_clock.ports();
  const bool has_rtc = std::strcmp(board_id, "jc1060p470c") != 0;
  if (!has_rtc) time_ports.rtc = {};
  platform::windows::VirtualStorageAccess storage;
  struct SettingsScope {
    char profile[48]{};
    ~SettingsScope() {
      char path[96]{};
      std::snprintf(path, sizeof(path), "Software\\HmiSample\\%s\\Settings", profile);
      RegDeleteKeyA(HKEY_CURRENT_USER, path);
      std::snprintf(path, sizeof(path), "Software\\HmiSample\\%s", profile);
      RegDeleteKeyA(HKEY_CURRENT_USER, path);
    }
  } scope;
  std::snprintf(scope.profile, sizeof(scope.profile), "go-settings-test-%lu",
      static_cast<unsigned long>(GetCurrentProcessId()));
  platform::windows::RegistrySettings registry(scope.profile);
  platform::windows::LevelSettingsAdapter persisted_levels(port, &registry);
  const auto persisted_level_port = persisted_levels.port();
  assert(persisted_level_port.save_brightness(persisted_level_port.context, 7));
  assert(persisted_level_port.save_volume(persisted_level_port.context, 0));
  const auto disk_power = platform::windows::power::registry_screen_power_settings(registry);
  power::ScreenPowerSettings saved_power;
  saved_power.dim_after_seconds = 30;
  assert(disk_power.save(disk_power.context, saved_power));
  platform::connectivity::VirtualWifiSta radio;
  platform::connectivity::MemoryWifiStationSettingsStore networks;
  connectivity::WifiStationCredential saved_network{};
  constexpr char ssid[] = "Guest-Network";
  std::memcpy(saved_network.ssid, ssid, sizeof(ssid));
  saved_network.ssid_length = sizeof(ssid) - 1;
  assert(networks.save(saved_network));
  connectivity::WifiStaRegistration wifi(radio, networks);
  FixtureTransport fixture{};
  goapi::GoDataService data(fixture.port(), {nullptr, [](void *) noexcept { return true; }});
  assert(data.begin() && data.configure({"https://go-fixture.invalid/v1", "test-fixture"}));
  profiles::AppContext context{};
  context.board_id = board_id;
  context.level_settings = level_port;
  context.screen_power = &power_controller;
  context.time_ports = &time_ports;
  context.wifi_registration = &wifi;
  context.go_data = &data;
  context.storage = &storage;
  context.text_settings = registry.text_port();
  std::optional<apps::go::GoApp> app(std::in_place);
  assert(app->begin(context));
  for (int attempt = 0; attempt < 8 && !data.latest_status().has_data; ++attempt) pump_data(port, data);
  assert(wifi.snapshot().has_ip && data.latest_status().has_data);
  click(port, TextId::nav_settings, ko);
  capture(port, "settings-full-ko");
  const struct {
    TextId tile;
    TextId title;
    const char *scene;
  } pages[] = {
      {TextId::dashboard_card_display_data_title, TextId::page_display_data_title, "display-data"},
      {TextId::dashboard_card_display_audio_title, TextId::page_display_audio_title, "display-audio"},
      {TextId::settings_wifi, TextId::page_wifi_title, "wifi"},
      {TextId::dashboard_card_power_saving_title, TextId::page_power_saving_title, "power-saving"},
      {TextId::dashboard_card_date_time_title, TextId::page_date_time_title, "date-time"},
      {TextId::dashboard_card_sd_storage_title, TextId::page_sd_storage_title, "sd-storage"},
      {TextId::settings_account, TextId::page_account_title, "go-account"},
  };
  virtual_clock.set_has_ip(true);
  for (const auto mode : {TextId::settings_light, TextId::settings_dark}) {
    click(port, mode, ko);
    verify_settings_header(TextId::settings_title, ko, false);
    const auto *theme = mode == TextId::settings_dark ? "dark" : "light";
    char scene[80]{};
    std::snprintf(scene, sizeof(scene), "review-settings-ko-%s", theme);
    capture(port, scene);
    for (const auto &page : pages) {
      click(port, page.tile, ko);
      verify_settings_header(page.title, ko, true);
      if (page.title == TextId::page_wifi_title || page.title == TextId::page_date_time_title) {
        for (unsigned i = 0; i < 3; ++i) {
          pump_data(port, data);
          virtual_clock.tick();
        }
      }
      std::snprintf(scene, sizeof(scene), "review-%s-ko-%s", page.scene, theme);
      capture(port, scene);
      click(port, TextId::common_back, ko);
    }
  }
  click(port, TextId::settings_light, ko);

  click(port, TextId::dashboard_card_display_audio_title, ko);
  require_label(TextId::display_audio_brightness_title, ko);
  capture(port, "display-audio-ko");
  click(port, TextId::display_audio_action_increase, ko);
  assert(levels.brightness == 9);
  click(port, TextId::display_audio_action_play, ko);
  assert(levels.previews == 1 && levels.has_clip);
  require_label(TextId::display_audio_status_preview_playing, ko);
  click(port, TextId::common_back, ko);

  click(port, TextId::dashboard_card_power_saving_title, ko);
  capture(port, "power-saving-ko");
  click(port, TextId::power_saving_action_sleep_now, ko);
  assert(power_controller.snapshot().forced_off);
  click(port, TextId::common_back, ko);

  click(port, TextId::dashboard_card_date_time_title, ko);
  require_label(TextId::date_time_current_title, ko);
  assert(!find_label(lv_scr_act(), "날짜·시각 적용"));
  virtual_clock.set_has_ip(true);
  for (int attempt = 0; attempt < 5 &&
      !find_label(lv_scr_act(), text(ko, TextId::date_time_network_synced)); ++attempt) {
    pump_data(port, data);
    virtual_clock.tick();
  }
  require_label(TextId::date_time_network_synced, ko);
  auto *date = find_label(lv_scr_act(), "2026년 11월 07일", &hmi_go_clock_date_40_bold);
  auto *clock = find_label(lv_scr_act(), "", &hmi_go_clock_time_48_bold);
  assert(date && clock);
  const std::string_view korean_time(lv_label_get_text(clock));
  assert(korean_time.starts_with("11시 11분 ") && korean_time.ends_with("초 AM"));
  lv_area_t clock_bounds{}, face_bounds{};
  lv_obj_get_coords(clock, &clock_bounds);
  lv_obj_get_content_coords(lv_obj_get_parent(clock), &face_bounds);
  assert(clock_bounds.x1 >= face_bounds.x1 && clock_bounds.x2 <= face_bounds.x2);
  capture(port, "date-time-ko");
  assert(virtual_clock.rtc_write_count() == (has_rtc ? 1U : 0U));
  click(port, TextId::common_back, ko);

  click(port, TextId::dashboard_card_display_data_title, ko);
  for (int attempt = 0; attempt < 5 &&
      !find_label(lv_scr_act(), text(ko, TextId::display_data_sites_title)); ++attempt) pump_data(port, data);
  require_label(TextId::display_data_sites_title, ko);
  auto *site_name = find_label(lv_scr_act(), "가상농장");
  assert(site_name);
  auto *site_row = lv_obj_get_parent(lv_obj_get_parent(site_name));
  auto *site_switch = lv_obj_get_child(site_row, -1);
  assert(site_switch && lv_obj_check_type(site_switch, &lv_switch_class));
  assert(lv_obj_has_state(site_switch, LV_STATE_CHECKED));
  lv_area_t switch_bounds{};
  lv_obj_get_coords(site_switch, &switch_bounds);
  const auto switch_y = (switch_bounds.y1 + switch_bounds.y2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, (switch_bounds.x1 + switch_bounds.x2) / 2, switch_y);
  pointer_at(port, SDL_MOUSEBUTTONUP, switch_bounds.x1 - 2, switch_y);
  assert(lv_obj_has_state(site_switch, LV_STATE_CHECKED));
  assert(find_label(lv_scr_act(), "분만사 1실 전류"));
  assert(find_label(lv_scr_act(), "북쪽 환기동 출입구 인근 암모니아 센서 A-03"));
  capture(port, "display-data-ko");
  click(port, TextId::display_data_hide_all, ko);
  char stored[512]{};
  assert(context.text_settings.load(context.text_settings.context, "mon_hidden", stored, sizeof(stored)));
  assert(std::strstr(stored, "dp_01\n") != nullptr);
  click(port, TextId::common_back, ko);

  click(port, TextId::dashboard_card_sd_storage_title, ko);
  require_label(TextId::storage_card_capacity, ko);
  assert(find_label(lv_scr_act(), "32.0 GiB"));
  click(port, TextId::storage_action_refresh, ko);
  click(port, TextId::storage_action_verify, ko);
  require_label(TextId::storage_message_verified, ko);
  capture(port, "sd-storage-ko");
  storage.set_usb_host_connected(true);
  click(port, TextId::storage_action_connect, ko);
  assert(storage.snapshot().usb_active);
  require_label(TextId::storage_lock_active_title, ko);
  capture(port, "sd-pc-ko");
  storage.set_usb_host_connected(false);
  for (int attempt = 0; attempt < 5 &&
      !find_label(lv_scr_act(), text(ko, TextId::storage_message_returned)); ++attempt) pump_data(port, data);
  assert(!storage.snapshot().usb_active);
  require_label(TextId::storage_message_returned, ko);

  click(port, TextId::nav_monitor, ko);
  pump_data(port, data);
  assert(!find_label(lv_scr_act(), "가상농장") && find_label(lv_scr_act(), "북부 스마트팜"));

  constexpr auto en = Locale::en_us;
  click(port, TextId::nav_settings, ko);
  click(port, TextId::settings_english, ko);
  click(port, TextId::dashboard_card_date_time_title, en);
  assert(find_label(lv_scr_act(), "11/07/2026", &hmi_go_clock_date_40_bold));
  clock = find_label(lv_scr_act(), "", &hmi_go_clock_time_48_bold);
  assert(clock);
  const std::string_view english_time(lv_label_get_text(clock));
  assert(english_time.starts_with("11:11:") && english_time.ends_with(" AM"));
  capture(port, "date-time-en-light");
  click(port, TextId::common_back, en);
  click(port, TextId::settings_dark, en);
  app.reset();

  platform::windows::RegistrySettings reopened(scope.profile);
  platform::windows::LevelSettingsAdapter reopened_levels(port, &reopened);
  const auto reopened_level_port = reopened_levels.port();
  std::uint8_t brightness = 0, volume = 10;
  bool has_brightness = false, has_volume = false;
  assert(reopened_level_port.load(reopened_level_port.context, brightness, volume, has_brightness, has_volume));
  assert(brightness == 7 && volume == 0 && has_brightness && has_volume);
  const auto reopened_power = platform::windows::power::registry_screen_power_settings(reopened);
  power::ScreenPowerSettings restored_power;
  assert(reopened_power.load(reopened_power.context, restored_power) && restored_power == saved_power);

  context.text_settings = reopened.text_port();
  app.emplace();
  assert(app->begin(context));
  click(port, TextId::nav_settings, en);
  assert(lv_obj_has_state(button_for(TextId::settings_english, en), LV_STATE_CHECKED));
  assert(lv_obj_has_state(button_for(TextId::settings_dark, en), LV_STATE_CHECKED));
  for (int attempt = 0; attempt < 8 && !find_label(lv_scr_act(), "북부 스마트팜"); ++attempt) {
    pump_data(port, data);
    if (!find_label(lv_scr_act(), text(en, TextId::monitor_title)) &&
        !lv_obj_has_state(button_for(TextId::nav_monitor, en), LV_STATE_DISABLED))
      click(port, TextId::nav_monitor, en);
  }
  assert(!find_label(lv_scr_act(), "가상농장") && find_label(lv_scr_act(), "북부 스마트팜"));
}

void test_dense_monitoring(SdlLvglPort &port, const char *board_id) {
  using namespace hmi;
  constexpr auto ko = Locale::ko_kr;
  constexpr int counts[] = {26, 9, 12, 77, 2, 8};
  constexpr const char *units[] = {"A", "ppm", "t/h"};
  std::string sites = R"({"success":true,"data":{"site_list":[)";
  std::string latest = R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[)";
  int number = 0;
  for (int site = 0; site < 6; ++site) {
    if (site) sites += ',';
    const auto id = std::to_string(site + 1);
    sites += "{\"id\":\"site-" + id + "\",\"name\":\"현장 " + id + "\",\"point_list\":[";
    for (int point = 0; point < counts[site]; ++point) {
      if (point) sites += ',';
      if (number) latest += ',';
      const auto key = std::to_string(++number);
      sites += "{\"id\":\"p" + key + "\",\"name\":\"북쪽 환기동 출입구 인근 측정 항목 " +
          key + "\",\"kind\":\"instant\",\"unit\":\"" + units[point % 3] + "\"}";
      latest += "{\"point_id\":\"p" + key +
          "\",\"data_list\":[[\"1\",\"2026-12-17 09:41:48\",\"12.3\",\"available\"]]}";
    }
    sites += "]}";
  }
  sites += R"(]},"meta":{"generated_at":"2026-12-17 09:42:18"}})";
  latest += "]}}";
  FixtureTransport fixture{};
  fixture.sites = &sites;
  fixture.latest = &latest;
  goapi::GoDataService service(fixture.port(), {nullptr, [](void *) noexcept { return true; }});
  assert(service.begin() && service.configure({"https://go-fixture.invalid/v1", "test-fixture"}));
  platform::connectivity::VirtualWifiSta radio;
  platform::connectivity::MemoryWifiStationSettingsStore store;
  connectivity::WifiStationCredential network{};
  constexpr char ssid[] = "Guest-Network";
  std::memcpy(network.ssid, ssid, sizeof(ssid));
  network.ssid_length = sizeof(ssid) - 1;
  assert(store.save(network));
  connectivity::WifiStaRegistration wifi(radio, store);
  profiles::AppContext context{};
  context.board_id = board_id;
  context.wifi_registration = &wifi;
  context.go_data = &service;
  apps::go::GoApp app;
  assert(app.begin(context));
  for (int attempt = 0; attempt < 8 && !service.connection_verified(); ++attempt) pump_data(port, service);
  pump_data(port, service);
  click(port, TextId::home_start, ko);
  pump_data(port, service);
  assert(find_label(lv_scr_act(), "사이트 6 / 측정 항목 134개"));
  auto *last = find_label(lv_scr_act(), "현장 6");
  assert(last && lv_obj_get_y2(lv_obj_get_parent(last)) < lv_disp_get_ver_res(nullptr));
  capture(port, "dense-sites-ko");
  auto *first = find_label(lv_scr_act(), "현장 1");
  assert(first);
  click_at(port, lv_obj_get_parent(first));
  pump_data(port, service);
  assert(find_label(lv_scr_act(), "측정 항목 26개") && find_label(lv_scr_act(), "12.3"));
  click(port, TextId::monitor_next, ko);
  pump_data(port, service);
  assert(find_label(lv_scr_act(), "2 / 3") && find_label(lv_scr_act(), "12.3"));
  capture(port, "dense-second-page-ko");
}

}  // namespace

void test_windows_wifi_credentials_reopen() {
  using namespace hmi::connectivity;
  using hmi::platform::connectivity::VirtualWifiSta;
  using hmi::platform::connectivity::WindowsWifiStationSettingsStore;
  char profile[40]{};
  std::snprintf(profile, sizeof(profile), "wifi-reopen-test-%llu",
                static_cast<unsigned long long>(SDL_GetPerformanceCounter()));
  WindowsWifiStationSettingsStore cleanup(profile);
  WifiStationCredential credential{};
  assert(cleanup.load(credential) == WifiStationSettingsLoadStatus::not_found);
  const auto run_connection = [](WifiStaRegistration &wifi) {
    for (std::uint32_t elapsed = 50; elapsed <= 500; elapsed += 50) wifi.tick(elapsed);
    assert(wifi.snapshot().state == WifiRegistrationState::saved && wifi.snapshot().has_ip);
    assert(std::strcmp(wifi.snapshot().current_ssid, "HMI-LAB") == 0);
  };
  {
    VirtualWifiSta radio;
    WindowsWifiStationSettingsStore store(profile);
    WifiStaRegistration wifi(radio, store);
    assert(wifi.begin(0, true));
    constexpr std::uint8_t ssid[] = "HMI-LAB";
    constexpr std::uint8_t password[] = "starter123";
    assert(wifi.connect_hidden(ssid, sizeof(ssid) - 1, password, sizeof(password) - 1, WifiSecurity::personal));
    run_connection(wifi);
  }
  {
    VirtualWifiSta radio;
    WindowsWifiStationSettingsStore store(profile);
    WifiStaRegistration wifi(radio, store);
    assert(wifi.begin(0, true));
    assert(wifi.snapshot().has_saved_credential);
    run_connection(wifi);
    assert(wifi.forget());
  }
  assert(cleanup.load(credential) == WifiStationSettingsLoadStatus::not_found);
  assert(cleanup.erase());
}

int main(int argc, char **argv) {
  const bool compact = argc > 1 && std::strcmp(argv[1], "--compact") == 0;
  const bool visible = SDL_getenv("HMI_TEST_SHOW_WINDOW") != nullptr;
  SdlLvglPort port;
  assert(port.begin("GO interaction", visible, compact ? 1024 : 1280, compact ? 600 : 800));
  test_comparison(port, compact ? "jc1060p470c" : "jc8012p4a1");
  if (SDL_getenv("HMI_TEST_COMPARE_DATA")) return 0;
  test_windows_wifi_credentials_reopen();
  const auto *axis_font = &hmi_go_settings_status_16_regular;
  lv_font_glyph_dsc_t comma{};
  assert(lv_font_get_glyph_dsc(axis_font, &comma, ',', '0') && !comma.is_placeholder);
  const auto flow_axis = hmi::ui::make_plot_y_axis(0, 40000, axis_font);
  assert(std::strcmp(flow_axis.ticks[1].data(), "10,000") == 0);
  assert(std::strcmp(flow_axis.ticks.back().data(), "40,000") == 0);
  const auto fine_axis = hmi::ui::make_plot_y_axis(-0.005, 0.005, axis_font);
  assert(std::strcmp(fine_axis.ticks[1].data(), "-0.0025") == 0);
  assert(std::strcmp(fine_axis.ticks[2].data(), "0") == 0);
  const auto large_axis = hmi::ui::make_plot_y_axis(0, 40000000, axis_font);
  assert(std::strcmp(large_axis.ticks.back().data(), "40,000,000") == 0);
  assert(large_axis.left_margin > flow_axis.left_margin);
  test_device_setup(port, compact ? "jc1060p470c" : "jc8012p4a1");
  test_firmware_update_notice(port, compact ? "jc1060p470c" : "jc8012p4a1");
  test_original_settings(port, compact ? "jc1060p470c" : "jc8012p4a1");
  test_dense_monitoring(port, compact ? "jc1060p470c" : "jc8012p4a1");
  hmi::profiles::AppContext context{};
  context.board_id = compact ? "jc1060p470c" : "jc8012p4a1";
  hmi::platform::connectivity::VirtualWifiSta radio;
  hmi::platform::connectivity::MemoryWifiStationSettingsStore wifi_store;
  hmi::connectivity::WifiStationCredential network{};
  constexpr char ssid[] = "Guest-Network";
  std::memcpy(network.ssid, ssid, sizeof(ssid));
  network.ssid_length = sizeof(ssid) - 1;
  assert(wifi_store.save(network));
  hmi::connectivity::WifiStaRegistration wifi(radio, wifi_store);
  context.wifi_registration = &wifi;
  FixtureTransport fixture{};
  hmi::goapi::GoDataService service(fixture.port(), {nullptr, [](void *) noexcept { return true; }});
  assert(service.begin() && service.configure({"https://go-fixture.invalid/v1", "test-fixture"}));
  context.go_data = &service;
  hmi::apps::go::GoApp app;
  assert(app.begin(context));

  constexpr auto en = Locale::en_us;
  constexpr auto ko = Locale::ko_kr;
  auto *root = lv_obj_get_child(lv_scr_act(), 0);
  const auto light = lv_obj_get_style_bg_color(root, 0).full;
  for (int attempt = 0; attempt < 8 &&
      !find_label(lv_scr_act(), text(ko, TextId::monitor_status_ready)); ++attempt) pump_data(port, service);
  assert(service.latest_status().has_data && service.catalog()->point_count == 21);
  require_label(TextId::home_title, ko);
  auto *updated = find_label(lv_scr_act(), "09:42:18");
  assert(updated);
  const auto *font = lv_obj_get_style_text_font(updated, 0);
  for (const char character : std::string_view("09:42:18")) {
    lv_font_glyph_dsc_t glyph{};
    assert(lv_font_get_glyph_dsc(font, &glyph, static_cast<unsigned char>(character), 0));
  }
  capture(port, "home-ko-light");
  click(port, TextId::home_start, ko);
  pump_data(port, service);
  auto *site = find_label(lv_scr_act(), "가상농장");
  assert(site);
  auto *site_card = lv_obj_get_parent(site);
  auto *count_label = find_label(site_card, "측정 항목 12개");
  assert(count_label && lv_obj_get_style_text_font(count_label, 0) == &hmi_go_body_18_regular);
  for (const char *kind : {"전류 2", "유량 9", "암모니아 1"}) {
    auto *chip = find_label(site_card, kind);
    assert(chip && lv_obj_get_style_text_font(chip, 0) == &hmi_go_control_18_bold);
    assert(lv_obj_get_x2(chip) <= lv_obj_get_x2(site_card));
  }
  auto *attention = find_label(site_card, text(ko, TextId::monitor_site_attention));
  auto *normal = require_label(TextId::monitor_normal, ko);
  assert(attention && lv_obj_get_style_text_font(attention, 0) == lv_obj_get_style_text_font(normal, 0));
  capture(port, "sites-ko-light");
  fixture.hold_values = true;
  click_at(port, site_card);
  pump_data(port, service);
  require_label(TextId::monitor_data_loading, ko);
  require_label(TextId::monitor_reading_loading, ko);
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_missing)));
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_no_time)));
  capture(port, "points-loading-ko-light");
  fixture.hold_values = false;
  pump_data(port, service);
  require_label(TextId::monitor_missing, ko);
  const auto *value = find_label(lv_scr_act(), "1,184");
  assert(value && find_label(lv_scr_act(), "0"));
  assert(lv_obj_get_style_text_font(value, 0) == &hmi_go_reading_30_bold);
  const auto *meta = find_label(lv_scr_act(), "어제 4,122 L");
  assert(meta && lv_obj_get_style_text_font(meta, 0) == &hmi_go_monitor_14_regular);
  auto *rail = lv_obj_get_parent(button_for(TextId::nav_monitor, ko));
  assert(lv_obj_get_width(rail) == 88);
  auto *mark = lv_obj_get_child(lv_obj_get_child(rail, 0), 0);
  assert(lv_obj_check_type(mark, &lv_img_class));
  assert(find_label(lv_scr_act(), "—"));
  auto *back = button_for(TextId::monitor_sites_back, ko);
  assert(find_label(back, text(ko, TextId::monitor_sites_back), &hmi_go_control_18_bold));
  auto *all_filter = find_label(lv_scr_act(), "전체 12", &hmi_go_control_18_bold);
  auto *flow_filter = find_label(lv_scr_act(), "유량 9", &hmi_go_control_18_bold);
  assert(all_filter && flow_filter);
  auto *all_segment = lv_obj_get_parent(all_filter);
  auto *flow_segment = lv_obj_get_parent(flow_filter);
  assert(lv_obj_get_parent(all_segment) == lv_obj_get_parent(flow_segment));
  assert(lv_obj_has_state(all_segment, LV_STATE_CHECKED) && !lv_obj_has_state(flow_segment, LV_STATE_CHECKED));
  const auto *next = button_for(TextId::monitor_next, ko);
  const auto *refresh = button_for(TextId::monitor_refresh, ko);
  assert(lv_obj_get_parent(back) == lv_obj_get_parent(refresh));
  assert(lv_obj_get_y(next) == lv_obj_get_y(refresh));
  auto *last_title = find_label(lv_scr_act(), "북쪽 환기동 출입구 인근 암모니아 센서 A-03");
  assert(last_title && lv_obj_get_y2(lv_obj_get_parent(last_title)) < lv_disp_get_ver_res(nullptr));
  const auto card_bounds = [](const char *name) {
    auto *title = find_label(lv_scr_act(), name);
    assert(title);
    lv_area_t bounds{};
    lv_obj_get_coords(lv_obj_get_parent(title), &bounds);
    return bounds;
  };
  const auto first_slot = card_bounds("분만사 1실 전류");
  const auto require_first_slot = [&](const char *name) {
    const auto bounds = card_bounds(name);
    assert(bounds.x1 == first_slot.x1 && bounds.x2 == first_slot.x2);
    assert(bounds.y1 == first_slot.y1 && bounds.y2 == first_slot.y2);
  };
  capture(port, "points-ko-light");
  fixture.hold_latest = true;
  fixture.values_http_status = 503;
  auto *refresh_button = button_for(TextId::monitor_refresh, ko);
  assert(lv_event_send(refresh_button, LV_EVENT_CLICKED, nullptr) == LV_RES_OK);
  assert(button_for(TextId::monitor_refreshing, ko) == refresh_button);
  assert(lv_obj_has_state(refresh_button, LV_STATE_DISABLED));
  pump_data(port, service);
  require_label(TextId::monitor_data_loading, ko);
  assert(find_label(lv_scr_act(), "1,184") && find_label(lv_scr_act(), "4.6"));
  assert(lv_obj_has_state(button_for(TextId::monitor_refreshing, ko), LV_STATE_DISABLED));
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_status_ready)));
  capture(port, "points-refreshing-ko");
  fixture.hold_latest = false;
  pump_data(port, service);
  require_label(TextId::monitor_reading_failed, ko);
  assert(find_label(lv_scr_act(), "1,184"));
  assert(!lv_obj_has_state(button_for(TextId::monitor_refresh, ko), LV_STATE_DISABLED));
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_missing)));
  fixture.values_http_status = 0;
  click(port, TextId::monitor_refresh, ko);
  pump_data(port, service);
  if (!find_label(lv_scr_act(), text(ko, TextId::monitor_refresh))) pump_data(port, service);
  require_label(TextId::monitor_status_ready, ko);
  assert(!lv_obj_has_state(button_for(TextId::monitor_refresh, ko), LV_STATE_DISABLED));
  require_label(TextId::monitor_missing, ko);
  assert(find_label(lv_scr_act(), "1,184"));
  click(port, TextId::monitor_next, ko);
  pump_data(port, service);
  assert(find_label(lv_scr_act(), "자돈사 9동 유량"));
  require_first_slot("자돈사 7동 유량");
  capture(port, "points-last-page");
  click_at(port, lv_obj_get_parent(find_label(lv_scr_act(), "자돈사 7동 유량")));
  for (int attempt = 0; attempt < 4 && !find_label(lv_scr_act(), "59,530 L"); ++attempt) pump_data(port, service);
  assert(service.daily_info().days == 7 && service.daily_status().state == hmi::goapi::FetchState::ready);
  require_label(TextId::monitor_detail_usage, ko);
  assert(find_label(lv_scr_act(), "59,530 L"));
  capture(port, "detail-daily-ko");
  click(port, TextId::monitor_detail_list, ko);
  pump_data(port, service);
  require_first_slot("자돈사 7동 유량");
  auto *filter = find_label(lv_scr_act(), "전류 2");
  assert(filter);
  click_at(port, lv_obj_get_parent(filter));
  pump_data(port, service);
  auto *selected_filter = find_label(lv_scr_act(), "전류 2", &hmi_go_control_18_bold);
  assert(selected_filter && lv_obj_has_state(lv_obj_get_parent(selected_filter), LV_STATE_CHECKED));
  assert(find_label(lv_scr_act(), "분만사 2실 전류") && !find_label(lv_scr_act(), "자돈사 1동 유량"));
  require_first_slot("분만사 1실 전류");
  capture(port, "points-filter-two");
  const auto neighbor = card_bounds("분만사 2실 전류");
  const auto card_x = (first_slot.x1 + first_slot.x2) / 2;
  const auto card_y = (first_slot.y1 + first_slot.y2) / 2;
  const auto neighbor_x = (neighbor.x1 + neighbor.x2) / 2;
  const auto history_before_tap = fixture.history_calls;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, card_x, card_y);
  pointer_at(port, SDL_MOUSEMOTION, neighbor_x, card_y);
  pointer_at(port, SDL_MOUSEBUTTONUP, neighbor_x, card_y);
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_detail_list)));
  pointer_at(port, SDL_MOUSEBUTTONDOWN, card_x, card_y);
  pointer_at(port, SDL_MOUSEMOTION, neighbor_x, card_y);
  pointer_at(port, SDL_MOUSEMOTION, card_x, card_y);
  pointer_at(port, SDL_MOUSEBUTTONUP, card_x, card_y);
  assert(!find_label(lv_scr_act(), text(ko, TextId::monitor_detail_list)));
  assert(fixture.history_calls == history_before_tap);
  click_at(port, lv_obj_get_parent(find_label(lv_scr_act(), "분만사 1실 전류")));
  for (int attempt = 0; attempt < 4 && !find_label(lv_scr_act(), "4.45 A"); ++attempt) pump_data(port, service);
  assert(service.history_info().pages == 2 && service.history_info().rows == 1200);
  assert(find_label(lv_scr_act(), "4.6") && find_label(lv_scr_act(), "4.45 A"));
  auto *detail_value = find_label(lv_scr_act(), "4.6");
  lv_area_t value_area{}, value_parent{};
  lv_obj_get_coords(detail_value, &value_area);
  lv_obj_get_content_coords(lv_obj_get_parent(detail_value), &value_parent);
  assert(value_area.x1 >= value_parent.x1 && value_area.x2 <= value_parent.x2);
  auto *legend = find_label(lv_scr_act(), "평균  ·  최소–최대");
  assert(legend);
  auto *plot = lv_obj_get_parent(legend);
  assert(find_label(lv_scr_act(), text(ko, TextId::monitor_detail_list), &hmi_go_control_18_bold));
  assert(lv_obj_get_height(plot) >= 240);
  const auto check_period = [](Locale locale, TextId selected) {
    constexpr TextId periods[] = {TextId::monitor_detail_hour, TextId::monitor_detail_six_hours,
                                   TextId::monitor_detail_day, TextId::monitor_detail_week};
    auto *group = lv_obj_get_parent(button_for(selected, locale));
    for (const auto period : periods) {
      auto *button = button_for(period, locale);
      assert(lv_obj_get_parent(button) == group);
      assert(lv_obj_has_state(button, LV_STATE_CHECKED) == (period == selected));
    }
  };
  check_period(ko, TextId::monitor_detail_day);
  capture(port, "detail-periods-ko-light");
  lv_area_t chart{};
  lv_obj_get_coords(plot, &chart);
  const auto chart_y = (chart.y1 + chart.y2) / 2;
  const auto chart_x = (chart.x1 + chart.x2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, chart_x, chart_y);
  auto *tooltip = lv_obj_get_child(plot, -1);
  assert(tooltip && !lv_obj_has_flag(tooltip, LV_OBJ_FLAG_HIDDEN));
  const std::string tooltip_before_drag(lv_label_get_text(tooltip));
  const auto chart_drag_x = (chart_x + chart.x2) / 2;
  pointer_at(port, SDL_MOUSEMOTION, chart_drag_x, chart_y);
  assert(tooltip_before_drag != lv_label_get_text(tooltip));
  pointer_at(port, SDL_MOUSEBUTTONUP, chart_drag_x, chart_y);
  capture(port, "detail-current-ko");
  fixture.hold_history = true;
  const auto previous_history_calls = fixture.history_calls;
  click(port, TextId::monitor_refresh, ko);
  for (int attempt = 0; attempt < 4 && fixture.history_calls == previous_history_calls; ++attempt)
    pump_data(port, service);
  assert(fixture.history_calls == previous_history_calls + 1 && service.history_pending());
  require_label(TextId::monitor_refreshing, ko);
  assert(find_label(lv_scr_act(), "4.6") && find_label(lv_scr_act(), "4.45 A"));
  assert(find_label(lv_scr_act(), "평균  ·  최소–최대"));
  capture(port, "detail-refreshing-ko");
  fixture.hold_history = false;
  for (int attempt = 0; attempt < 4 &&
      !find_label(lv_scr_act(), text(ko, TextId::monitor_refresh)); ++attempt) pump_data(port, service);
  require_label(TextId::monitor_status_ready, ko);
  assert(service.history_info().rows == 1200);
  fixture.hold_history = true;
  click(port, TextId::monitor_detail_six_hours, ko);
  pump_data(port, service);
  check_period(ko, TextId::monitor_detail_six_hours);
  const auto cancelled = fixture.cancellations;
  lv_area_t back_bounds{};
  lv_obj_get_coords(button_for(TextId::monitor_detail_list, ko), &back_bounds);
  const auto back_x = (back_bounds.x1 + back_bounds.x2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, back_x, (back_bounds.y1 + back_bounds.y2) / 2);
  pointer_at(port, SDL_MOUSEBUTTONUP, back_x, back_bounds.y2 + 2);
  require_label(TextId::monitor_detail_list, ko);
  assert(fixture.cancellations == cancelled);
  click(port, TextId::monitor_detail_list, ko);
  pump_data(port, service);
  fixture.hold_history = false;
  assert(fixture.cancellations == cancelled + 1);
  require_first_slot("분만사 1실 전류");
  assert(!find_label(lv_scr_act(), "자돈사 1동 유량"));
  capture(port, "detail-restored-filter-ko");
  fixture.series_enabled = true;
  fixture.hold_values = true;
  const std::uint16_t index = static_cast<std::uint16_t>(service.catalog()->find_point("dp_01"));
  assert(service.request_values(&index, 1));
  service.tick(lv_tick_get());
  pump_data(port, service);
  assert(fixture.values_request && service.values_status().state == hmi::goapi::FetchState::loading);
  const auto before_value_cancel = fixture.cancellations;
  const auto before_series = fixture.series_calls;
  const auto before_raw = fixture.history_calls;
  click_at(port, lv_obj_get_parent(find_label(lv_scr_act(), "분만사 1실 전류")));
  for (int attempt = 0; attempt < 4 && !find_label(lv_scr_act(), "4.45 A"); ++attempt) pump_data(port, service);
  assert(fixture.series_calls == before_series + 1 && fixture.history_calls == before_raw);
  assert(fixture.cancellations == before_value_cancel + 1 && service.values_status().has_data);
  assert(service.history_info().pages == 1 && service.history_info().rows == 9);
  assert(find_label(lv_scr_act(), "4.1 A") && find_label(lv_scr_act(), "4.8 A") && find_label(lv_scr_act(), "4.45 A"));
  click(port, TextId::monitor_detail_list, ko);
  fixture.series_enabled = false;
  fixture.hold_values = false;
  pump_data(port, service);
  require_first_slot("분만사 1실 전류");
  click(port, TextId::monitor_sites_back, ko);
  pump_data(port, service);
  assert(find_label(lv_scr_act(), "북부 스마트팜"));
  click(port, TextId::nav_settings, ko);
  auto *settings = verify_settings_header(TextId::settings_title, ko, false);
  click(port, TextId::settings_dark, ko);
  assert(lv_obj_get_style_bg_color(root, 0).full != light);
  assert(lv_obj_has_state(button_for(TextId::settings_dark, ko), LV_STATE_CHECKED));
  click(port, TextId::settings_english, ko);
  assert(verify_settings_header(TextId::settings_title, en, false) == settings);
  assert(lv_obj_has_state(button_for(TextId::settings_english, en), LV_STATE_CHECKED));
  capture(port, "settings-en-dark");
  click(port, TextId::nav_monitor, en);
  pump_data(port, service);
  require_label(TextId::monitor_title, en);
  assert(lv_obj_has_state(button_for(TextId::nav_monitor, en), LV_STATE_CHECKED));
  capture(port, "sites-en-dark");
  site = find_label(lv_scr_act(), "가상농장");
  assert(site);
  click_at(port, lv_obj_get_parent(site));
  pump_data(port, service);
  capture(port, "points-en-dark");
  click_at(port, lv_obj_get_parent(find_label(lv_scr_act(), "분만사 1실 전류")));
  for (int attempt = 0; attempt < 4 && !find_label(lv_scr_act(), "4.45 A"); ++attempt) pump_data(port, service);
  assert(find_label(lv_scr_act(), "4.45 A"));
  check_period(en, TextId::monitor_detail_day);
  capture(port, "detail-periods-en-dark");
  click(port, TextId::monitor_detail_list, en);
  pump_data(port, service);
  click(port, TextId::monitor_sites_back, en);
  pump_data(port, service);
  click(port, TextId::common_back, en);
  require_label(TextId::home_title, en);
  capture(port, "home-en-dark");

  click(port, TextId::nav_settings, en);
  assert(lv_obj_has_state(button_for(TextId::settings_dark, en), LV_STATE_CHECKED));
  click(port, TextId::settings_korean, en);
  click(port, TextId::settings_light, ko);
  assert(lv_obj_get_style_bg_color(root, 0).full == light);
  capture(port, "settings-ko-light");
  click(port, TextId::nav_home, ko);
  require_label(TextId::home_title, ko);
}
