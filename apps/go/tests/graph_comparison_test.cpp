#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <string>

#include "app.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "interaction_support.hpp"
#include "settings/memory_text_settings.hpp"

namespace {
using namespace hmi::apps::go::tests;

struct CompareTransport {
  const std::string &sites, &latest;
  const std::array<std::string, 3> &histories;
  unsigned history_calls = 0;
  hmi::http::Result result{};

  hmi::http::HttpsClientPort port() noexcept {
    using namespace hmi::http;
    return {this, [](void *owner, const Request &request, std::uint8_t *out, std::size_t capacity) noexcept {
      auto &transport = *static_cast<CompareTransport *>(owner);
      const std::string_view url(request.url);
      std::string_view reply;
      if (url.ends_with("/sites")) reply = transport.sites;
      else if (url.ends_with("/data/value")) {
        const std::string_view body(request.body);
        if (body.find("extrema") != body.npos) reply = R"({"success":true,"data":{"type":"extrema","items":[]}})";
        else if (body.find("\"cmp0\"") != body.npos)
          reply = R"({"success":true,"data":{"type":"usage","items":[{"point_id":"cmp0","today":{"value":"12.5"}}]}})";
        else reply = R"({"success":true,"data":{"type":"usage","items":[]}})";
      }
      else if (url.ends_with("/data/query")) {
        const std::string_view body(request.body);
        if (body.find("\"history\"") == std::string_view::npos) reply = transport.latest;
        else {
          ++transport.history_calls;
          constexpr std::string_view ids[] = {"\"cmp0\"", "\"cmp1\"", "\"cmp2\""};
          for (std::size_t i = 0; i < std::size(ids); ++i)
            if (body.find(ids[i]) != std::string_view::npos) reply = transport.histories[i];
        }
      }
      if (reply.empty() || reply.size() > capacity) return false;
      std::memcpy(out, reply.data(), reply.size());
      transport.result = {State::completed, Error::none, 200, reply.size()};
      return true;
    }, [](void *owner) noexcept { return static_cast<CompareTransport *>(owner)->result; },
    [](void *owner) noexcept {
      static_cast<CompareTransport *>(owner)->result = {State::failed, Error::cancelled};
    }};
  }
};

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
  for (std::size_t i = 0; i < 34; ++i) {
    const auto id = "cmp" + std::to_string(i);
    const std::string name = i < std::size(names) ? names[i] : i == 7
        ? "북쪽 환기동 출입구 인근 보조 유량계" : "추가 유량 " + std::to_string(i);
    if (i) { sites += ','; latest += ','; }
    sites += "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"unit\":\"L\",\"kind\":\"" +
        (i == 4 ? "instant" : "cumulative") + "\"}";
    latest += "{\"point_id\":\"" + id +
        "\",\"data_list\":[[\"1\",\"2026-12-17 09:40:00\",\"" + std::to_string(i == 6 ? 0 : i * 431 + 258) +
        "\",\"" + (i == 10 ? "missing" : "available") + "\"]]}";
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
  CompareTransport fixture{sites, latest, histories};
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
  platform::settings::MemoryTextSettings preferences;
  context.text_settings = preferences.port();
  context.board_id = board_id;
  context.wifi_registration = &wifi;
  context.go_data = &data;
  apps::go::GoApp app;
  assert(app.begin(context));
  for (int i = 0; i < 8 && !data.connection_verified(); ++i) pump_data(port, data);
  assert(data.connection_verified());
  pump_data(port, data);
  const auto enter_site = [&]() {
    click(port, TextId::home_start, ko);
    lv_obj_t *site = nullptr;
    for (int i = 0; i < 8 && !site; ++i) {
      pump_data(port, data);
      site = find_label(lv_scr_act(), "비교 농장");
    }
    assert(site);
    click_at(port, lv_obj_get_parent(site));
    pump_data(port, data);
  };
  enter_site();
  const auto modal = [&](TextId heading) {
    auto *title = require_label(heading, ko);
    return lv_obj_get_parent(lv_obj_get_parent(title));
  };
  const auto picker = [&]() { return modal(TextId::monitor_compare_items); };
  const auto choose = [&](lv_obj_t *panel, std::string_view caption) {
    auto *label = find_label(panel, caption);
    assert(label);
    click_at(port, lv_obj_get_parent(label));
    pump_data(port, data);
  };
  const auto launch = [&]() {
    click(port, TextId::monitor_compare_select, ko);
    pump_data(port, data);
    auto *types = modal(TextId::monitor_compare_kind);
    auto *single = find_label(types, "유량 (L) · 평균");
    assert(single && !lv_obj_has_flag(lv_obj_get_parent(single), LV_OBJ_FLAG_CLICKABLE));
    check_repository_font(single);
    capture(port, "compare-kinds");
    choose(types, "유량 (L) · 누적값");
    require_label(TextId::monitor_compare_items, ko);
  };
  const auto select = [&](std::size_t i) { choose(picker(), names[i]); };
  const auto compare_button = [&]() {
    auto *label = find_label(picker(), text(ko, TextId::monitor_compare_open));
    assert(label);
    return lv_obj_get_parent(label);
  };
  launch();
  assert(find_label(picker(), text(ko, TextId::monitor_compare_today_usage)));
  select(0);
  if (!directory) {
    assert(find_label(picker(), "12.5 L"));
    assert(!find_label(picker(), "689 L"));
  }
  assert(lv_obj_has_state(compare_button(), LV_STATE_DISABLED));
  assert(!find_label(picker(), names[4]));
  if (!directory) {
    assert(find_label(picker(), "1 / 2"));
    choose(picker(), text(ko, TextId::monitor_next));
    assert(find_label(picker(), "2 / 2") && find_label(picker(), "선택 1 / 3"));
    capture(port, "compare-second-page");
    choose(picker(), text(ko, TextId::monitor_previous));
    assert(find_label(picker(), "선택 1 / 3"));
  } else assert(!find_label(picker(), "1 / 2"));
  select(1);
  select(2);
  select(3);
  assert(find_label(picker(), "선택 3 / 3"));
  capture(port, "compare-selection");
  click_at(port, compare_button());
  if (!directory) {
    // 첫 응답만 완료시키고 다음 두 요청은 대기 상태로 유지한다.
    for (int i = 0; i < 15 && !data.history_status(0).has_data; ++i) data.tick(lv_tick_get());
    SDL_Delay(250);
    port.tick();
    auto *graph = modal(TextId::monitor_compare_title);
    for (std::size_t i = 0; i < histories.size(); ++i) {
      auto *name = find_label(graph, names[i]);
      assert(name);
      auto *entry = lv_obj_get_parent(lv_obj_get_parent(name));
      assert(bool(find_label(entry, text(ko, TextId::monitor_reading_loading))) == (i != 0));
    }
    capture(port, "compare-pending");
  }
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
  auto *graph = modal(TextId::monitor_compare_title);
  auto *refresh = find_label(graph, text(ko, TextId::monitor_refresh));
  auto *close = find_label(graph, text(ko, TextId::monitor_compare_close));
  assert(refresh && close && lv_obj_get_x(lv_obj_get_parent(refresh)) < lv_obj_get_x(lv_obj_get_parent(close)));
  capture(port, "compare-interval-usage");
  auto *plot = lv_obj_get_child(lv_obj_get_child(graph, -1), 1);
  assert(plot && lv_obj_has_flag(plot, LV_OBJ_FLAG_CLICKABLE));
  lv_area_t bounds{};
  lv_obj_get_coords(plot, &bounds);
  const auto x = bounds.x2 - 24, y = (bounds.y1 + bounds.y2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, x, y);
  pointer_at(port, SDL_MOUSEBUTTONUP, x, y);
  auto *tooltip = lv_obj_get_child(plot, -1);
  assert(tooltip && !lv_obj_has_flag(tooltip, LV_OBJ_FLAG_HIDDEN));
  const std::string_view lines(lv_label_get_text(tooltip));
  assert(std::count(lines.begin(), lines.end(), '\n') == 3);
  check_repository_font(tooltip);
  capture(port, "compare-tooltip");
  const auto calls = fixture.history_calls;
  click(port, TextId::monitor_compare_total, ko);
  pump_data(port, data);
  assert(fixture.history_calls == calls);
  capture(port, "compare-counter-total");
  click(port, TextId::monitor_detail_list, ko);
  pump_data(port, data);
  assert(find_label(picker(), "선택 3 / 3"));
  click_at(port, compare_button());
  pump_data(port, data);
  assert(data.history_info(0).range_seconds == 21600);
  click(port, TextId::monitor_compare_close, ko);
  pump_data(port, data);
  click(port, TextId::nav_home, ko);
  pump_data(port, data);
  const auto &settings = context.text_settings;
  const auto history = [&]() {
    char saved[2800]{};
    assert(settings.load(settings.context, "go_compare_v1", saved, sizeof(saved)));
    return std::string(saved);
  };
  if (!directory) {
    auto saved = history();
    const auto prefix = saved.substr(0, saved.find("cmp0"));
    for (int i = 5; i <= 13; ++i) saved += prefix + "cmp0\tcmp" + std::to_string(i) + "\n";
    assert(settings.save(settings.context, "go_compare_v1", saved.c_str()));
  }
  enter_site();
  launch();
  assert(find_label(picker(), "선택 3 / 3"));
  if (!directory) {
    select(2);
    click_at(port, compare_button());
    pump_data(port, data);
    const auto saved = history();
    assert(std::count(saved.begin(), saved.end(), '\n') == 10 && saved.find("cmp13") == saved.npos);
    assert(saved.substr(0, saved.find('\n')).ends_with("cmp0\tcmp1"));
    click(port, TextId::monitor_detail_list, ko);
    pump_data(port, data);
  }
  choose(picker(), text(ko, TextId::monitor_compare_recent));
  auto *recent = modal(TextId::monitor_compare_recent);
  capture(port, "compare-recent");
  if (!directory) {
    choose(recent, text(ko, TextId::monitor_next));
    assert(find_label(modal(TextId::monitor_compare_recent), "추가 유량 12"));
    choose(modal(TextId::monitor_compare_recent), text(ko, TextId::monitor_previous));
  }
  choose(modal(TextId::monitor_compare_recent), names[2]);
  if (!directory) {
    const auto saved = history();
    assert(std::count(saved.begin(), saved.end(), '\n') == 10);
    assert(saved.substr(0, saved.find('\n')).ends_with("cmp0\tcmp1\tcmp2"));
  }
  require_label(TextId::monitor_compare_title, ko);
  click(port, TextId::monitor_compare_close, ko);
  pump_data(port, data);
  if (!directory) {
    const auto update_types = [&](std::string_view points, std::size_t expected) {
      sites = R"({"success":true,"data":{"site_list":[{"id":"compare-site","name":"비교 농장","point_list":[)" +
          std::string(points) + R"(]}]},"meta":{"generated_at":"2026-12-17 09:42:18"}})";
      data.request_catalog();
      for (int attempt = 0; attempt < 10 &&
           (!data.catalog() || data.catalog()->point_count != expected); ++attempt) pump_data(port, data);
      assert(data.catalog() && data.catalog()->point_count == expected);
      pump_data(port, data);
      lv_event_send(button_for(TextId::monitor_compare_select, ko), LV_EVENT_CLICKED, nullptr);
      pump_data(port, data);
    };
    update_types(R"({"id":"cmp0","name":"유량 A","unit":"L","kind":"cumulative"},
                     {"id":"cmp1","name":"유량 B","unit":"L","kind":"cumulative"})", 2);
    require_label(TextId::monitor_compare_items, ko);
    assert(!find_label(picker(), "1 / 2"));
    click(port, TextId::monitor_compare_close, ko);
    pump_data(port, data);
    update_types(R"({"id":"cmp0","name":"유량 A","unit":"L","kind":"cumulative"})", 1);
    require_label(TextId::monitor_compare_unavailable, ko);
  }
}

}  // namespace

int main(int argc, char **argv) {
  const bool compact = argc > 1 && std::strcmp(argv[1], "--compact") == 0;
  SdlLvglPort port;
  assert(port.begin("GO graph comparison", false, compact ? 1024 : 1280, compact ? 600 : 800));
  test_comparison(port, compact ? "jc1060p470c" : "jc8012p4a1");
}
