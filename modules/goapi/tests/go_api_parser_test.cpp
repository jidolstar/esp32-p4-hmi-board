#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "hmi/goapi/go_api_parser.hpp"
#include "hmi/goapi/go_api_time.hpp"

namespace {

using namespace hmi::goapi;

// 2026-11-13 실제 응답과 같은 구조의 가상 값이다. 이름은 `\u` escape, 단위의 `/`는 `\/`로 온다.
const char* const kSites =
    R"({"success":true,"data":{"site_list":[)"
    R"({"id":"11111111-1111-4111-8111-111111111111","name":"가상농장","latitude":36.1,"longitude":127.2,"point_list":[)"
    R"({"id":"dp_aaaaaaaa-0000-4000-8000-000000000001","name":"자돈사 1동 유량","device_sn":"30100001","source_field":"d1","kind":"cumulative","unit":"L","scale_factor":"1.0000000000","latitude":null,"longitude":null},)"
    R"({"id":"dp_aaaaaaaa-0000-4000-8000-000000000002","name":"후보사 암모니아","device_sn":"30100002","source_field":"d2","kind":"instant","unit":"ppm","scale_factor":"0.5","extra":{"nested":[1,2]}})"
    R"(]},)"
    R"({"id":"22222222-2222-4222-8222-222222222222","name":"두번째","point_list":[)"
    R"({"id":"dp_bbbbbbbb-0000-4000-8000-000000000003","name":"상부 유속","device_sn":30100003,"source_field":"d1","kind":"instant","unit":"t\/h","scale_factor":"bad"},)"
    R"({"name":"id 없음","unit":"A"},)"
    R"({"id":"dp_bbbbbbbb-0000-4000-8000-000000000004","name":"전류","kind":"other","unit":"A"})"
    R"(]}]},"meta":{"generated_at":"2026-11-13 22:43:33"}})";

void test_sites() {
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  assert(catalog->site_count == 2U && catalog->point_count == 4U);
  // id 없는 포인트는 버린다.
  assert(catalog->truncated);
  const Site& first = catalog->sites[0];
  assert(std::strcmp(first.name, "가상농장") == 0);
  assert(first.first_point == 0U && first.point_count == 2U);
  assert(catalog->sites[1].first_point == 2U && catalog->sites[1].point_count == 2U);
  const Point& flow = catalog->points[0];
  assert(std::strcmp(flow.name, "자돈사 1동 유량") == 0);
  assert(std::strcmp(flow.unit, "L") == 0 && flow.kind == PointKind::cumulative);
  assert(std::strcmp(flow.device_sn, "30100001") == 0 && std::strcmp(flow.source_field, "d1") == 0);
  assert(flow.scale == 1.0 && flow.site == 0U);
  assert(catalog->points[1].kind == PointKind::instant && catalog->points[1].scale == 0.5);
  const Point& speed = catalog->points[2];
  assert(std::strcmp(speed.unit, "t/h") == 0 && speed.site == 1U);
  // 숫자로 온 device_sn은 원문을 쓰고, 읽을 수 없는 배율은 1이다.
  assert(std::strcmp(speed.device_sn, "30100003") == 0 && speed.scale == 1.0);
  assert(catalog->points[3].kind == PointKind::unknown);
  // 2026-11-18 실제 응답: 음수밸브는 kind `state`, unit null이다. null 단위는 빈 문자열이다.
  {
    auto valves = std::make_unique<Catalog>();
    assert(parse_sites(
               R"({"success":true,"data":{"site_list":[{"id":"s","name":"v","point_list":[)"
               R"({"id":"dp_v","name":"1동 음수밸브","device_sn":"1","source_field":"d3","kind":"state","unit":null}]}]}})",
               *valves) == ParseStatus::ok);
    assert(valves->point_count == 1U && valves->points[0].kind == PointKind::state);
    assert(valves->points[0].unit[0] == '\0');
  }
  assert(catalog->has_generated_at);
  KstSeconds expected = 0;
  assert(parse_kst("2026-11-13 22:43:33", expected) && catalog->generated_at == expected);
  assert(catalog->find_point("dp_bbbbbbbb-0000-4000-8000-000000000003") == 2U);
  assert(catalog->find_point("dp_none") == catalog->point_count);
  assert(catalog->find_site("22222222-2222-4222-8222-222222222222") == 1U);

  // 오류 응답, 깨진 JSON, data 없음은 목록을 비운다.
  assert(parse_sites(R"({"success":false,"code":"UNAUTHORIZED","message":"x","errors":null})",
                     *catalog) == ParseStatus::api_error);
  assert(catalog->site_count == 0U && catalog->point_count == 0U);
  assert(parse_sites(R"({"success":true,"data":{"site_list":[)", *catalog) ==
         ParseStatus::malformed);
  assert(parse_sites(R"({"success":true})", *catalog) == ParseStatus::malformed);
  assert(parse_sites(R"({"data":{"site_list":[]}})", *catalog) == ParseStatus::malformed);
  // 빈 목록도 정상이다.
  assert(parse_sites(R"({"success":true,"data":{"site_list":[]},"meta":{}})", *catalog) ==
         ParseStatus::ok);
  assert(catalog->site_count == 0U && !catalog->has_generated_at);

  const ApiErrorBody error =
      parse_error_body(R"({"success":false,"code":"INVALID_QUERY","message":"조회","errors":null})");
  assert(error.present && std::strcmp(error.code, "INVALID_QUERY") == 0);
  assert(!parse_error_body(R"({"success":true,"code":"X"})").present);
  assert(!parse_error_body("<html>").present);
}

void test_site_limits() {
  // 사이트 상한을 넘으면 뒤 사이트와 그 포인트를 버린다.
  std::string body = R"({"success":true,"data":{"site_list":[)";
  for (std::size_t site = 0U; site < kMaxSites + 2U; ++site) {
    if (site != 0U) {
      body += ",";
    }
    body += R"({"id":"s)" + std::to_string(site) + R"(","name":"n","point_list":[)";
    for (std::size_t point = 0U; point < 20U; ++point) {
      if (point != 0U) {
        body += ",";
      }
      body += R"({"id":"p)" + std::to_string(site) + "_" + std::to_string(point) +
              R"(","name":"x","unit":"L","kind":"instant"})";
    }
    body += "]}";
  }
  body += "]}}";
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(body, *catalog) == ParseStatus::ok);
  assert(catalog->truncated);
  assert(catalog->site_count == kMaxSites);
  // 포인트 상한 256개를 넘는 사이트의 남은 포인트는 버리지만 사이트는 남는다.
  assert(catalog->point_count == kMaxPoints);
  std::size_t total = 0U;
  for (std::size_t index = 0U; index < catalog->site_count; ++index) {
    total += catalog->sites[index].point_count;
  }
  assert(total == kMaxPoints);

  // 너무 긴 이름은 UTF-8 경계에서 자르고, 너무 긴 id의 포인트는 버린다.
  std::string long_name(200U, 'a');
  std::string long_id(kIdCapacity + 5U, 'b');
  const std::string limited = R"({"success":true,"data":{"site_list":[{"id":"s","name":")" +
                              long_name + R"(","point_list":[{"id":")" + long_id +
                              R"(","name":"x"},{"id":"ok","name":"가가가"}]}]}})";
  assert(parse_sites(limited, *catalog) == ParseStatus::ok);
  assert(catalog->truncated && catalog->point_count == 1U);
  assert(std::strlen(catalog->sites[0].name) == kNameCapacity - 1U);
  assert(std::strcmp(catalog->points[0].id, "ok") == 0);
}

void test_latest() {
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  auto readings = std::make_unique<Readings>();
  LatestResult result;
  const char* const latest =
      R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[)"
      R"({"point_id":"dp_aaaaaaaa-0000-4000-8000-000000000001","data_list":[["5928160","2026-11-13 22:38:31","1244820","available"]]},)"
      R"({"point_id":"dp_aaaaaaaa-0000-4000-8000-000000000002","data_list":[["1","2026-11-13 22:38:08","3","available"],["0","2026-11-13 22:33:00","9","available"]]},)"
      R"({"point_id":"dp_bbbbbbbb-0000-4000-8000-000000000003","data_list":[["2","2026-11-13 22:30:00",null,"invalid"]]},)"
      R"({"data_list":[["3","2026-11-13 22:30:00","4.6","available"]],"point_id":"dp_bbbbbbbb-0000-4000-8000-000000000004"},)"
      R"({"point_id":"dp_unknown","data_list":[["4","2026-11-13 22:30:00","1","available"]]},)"
      R"({"point_id":"dp_bbbbbbbb-0000-4000-8000-000000000004","data_list":[]})"
      R"(]},"meta":{"mode":"latest","from":null,"to":null,"next_cursor":null}})";
  assert(parse_latest(latest, *catalog, *readings, result) == ParseStatus::ok);
  // 마지막 항목은 행이 없어 갱신하지 않는다. id가 data_list 뒤에 오는 항목도 latest에서는 쓰지 않는다.
  assert(result.updated == 3U && result.unknown == 2U);
  KstSeconds time = 0;
  assert((*readings)[0].valid && (*readings)[0].value == 1244820.0);
  assert(parse_kst("2026-11-13 22:38:31", time) && (*readings)[0].received_at == time);
  // 첫 행만 쓴다. 서버가 배율을 이미 곱했으므로 다시 곱하지 않는다(배율 0.5 포인트).
  assert((*readings)[1].valid && (*readings)[1].value == 3.0);
  assert((*readings)[2].present && !(*readings)[2].valid);
  assert(!(*readings)[3].present);

  // 깨진 응답은 이전 값을 그대로 둔다.
  const char* const broken =
      R"({"success":true,"data":{"point_list":[{"point_id":"dp_aaaaaaaa-0000-4000-8000-000000000001","data_list":[["1","2026-11-13 23:00:00","7","available"]]})";
  assert(parse_latest(broken, *catalog, *readings, result) == ParseStatus::malformed);
  assert((*readings)[0].value == 1244820.0 && result.updated == 0U);
  // fields 순서가 바뀌어도 이름으로 칸을 찾는다.
  const char* const reordered =
      R"({"success":true,"data":{"fields":["value_status","value","received_at","data_id"],"point_list":[)"
      R"({"point_id":"dp_aaaaaaaa-0000-4000-8000-000000000001","data_list":[["available","7","2026-11-13 23:00:00","9"]]}]}})";
  assert(parse_latest(reordered, *catalog, *readings, result) == ParseStatus::ok);
  assert(result.updated == 1U && (*readings)[0].value == 7.0);
}

struct Collected {
  std::vector<HistoryRow> rows;
};

void collect(void* context, const HistoryRow& row) noexcept {
  static_cast<Collected*>(context)->rows.push_back(row);
}

void test_history_page() {
  const char* const page_body =
      R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[)"
      R"({"point_id":"dp_a","data_list":[)"
      R"(["3","2026-11-13 22:43:10","4.6","available"],)"
      R"(["2","2026-11-13 22:42:10","x","available"],)"
      R"(["1","bad-time","4.3","available"],)"
      R"(["0","2026-11-13 22:40:10","4.1","invalid"]]},)"
      R"({"point_id":"dp_other","data_list":[["9","2026-11-13 22:40:00","1","available"]]}]},)"
      R"("meta":{"mode":"history","from":"2026-11-12 22:44:26","to":"2026-11-13 22:44:26","next_cursor":"nY19qOgq4bw2GIMMWzrKMA8x_DSYxpYBc7NMilCkMBU"}})";
  Collected collected;
  HistoryPage page;
  assert(parse_history_page(page_body, "dp_a", &collect, &collected, page) == ParseStatus::ok);
  assert(page.rows == 3U && page.skipped == 3U);
  assert(collected.rows.size() == 3U);
  assert(collected.rows[0].available && collected.rows[0].value == 4.6);
  assert(!collected.rows[1].available && !collected.rows[2].available);
  assert(page.has_cursor && std::strcmp(page.cursor, "nY19qOgq4bw2GIMMWzrKMA8x_DSYxpYBc7NMilCkMBU") == 0);

  // 마지막 page는 next_cursor가 null이다.
  const char* const last =
      R"({"success":true,"data":{"point_list":[{"point_id":"dp_a","data_list":[]}]},"meta":{"next_cursor":null}})";
  assert(parse_history_page(last, "dp_a", nullptr, nullptr, page) == ParseStatus::ok);
  assert(page.rows == 0U && !page.has_cursor && page.cursor[0] == '\0');
  // 너무 긴 cursor는 따라갈 수 없으므로 잘렸다고 알린다.
  const std::string long_cursor =
      R"({"success":true,"data":{"point_list":[]},"meta":{"next_cursor":")" +
      std::string(kCursorCapacity + 4U, 'c') + R"("}})";
  assert(parse_history_page(long_cursor, "dp_a", nullptr, nullptr, page) == ParseStatus::ok);
  assert(!page.has_cursor && page.cursor_truncated);
  assert(parse_history_page(R"({"success":false,"code":"INVALID_QUERY"})", "dp_a", nullptr,
                            nullptr, page) == ParseStatus::api_error);
}

void test_request_bodies() {
  auto catalog = std::make_unique<Catalog>();
  char body[512]{};
  assert(build_latest_body(*catalog, body, sizeof(body)) == 0U && body[0] == '\0');
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  const std::size_t written = build_latest_body(*catalog, body, sizeof(body));
  assert(written == std::strlen(body));
  assert(std::string(body) ==
         R"({"mode":"latest","site_ids":["11111111-1111-4111-8111-111111111111","22222222-2222-4222-8222-222222222222"]})");
  char small[40]{};
  assert(build_latest_body(*catalog, small, sizeof(small)) == 0U && small[0] == '\0');

  KstSeconds from = 0;
  KstSeconds to = 0;
  assert(parse_kst("2026-11-12 08:00:00", from) && parse_kst("2026-11-12 10:00:00", to));
  assert(build_history_body("dp_a", from, to, 1000U, "", body, sizeof(body)) != 0U);
  assert(std::string(body) ==
         R"({"mode":"history","point_ids":["dp_a"],"from":"2026-11-12 08:00:00","to":"2026-11-12 10:00:00","page_size":1000})");
  assert(build_history_body("dp_a", from, to, 5U, "abc_D-1", body, sizeof(body)) != 0U);
  assert(std::string(body) ==
         R"({"mode":"history","point_ids":["dp_a"],"from":"2026-11-12 08:00:00","to":"2026-11-12 10:00:00","page_size":5,"cursor":"abc_D-1"})");
  // 문자열은 escape한다.
  assert(build_history_body("a\"b\\c", from, to, 1U, "", body, sizeof(body)) != 0U);
  assert(std::strstr(body, R"("point_ids":["a\"b\\c"])") != nullptr);
  // 거꾸로 된 기간, 빈 id, page 크기 0은 거부한다.
  assert(build_history_body("dp_a", to, from, 10U, "", body, sizeof(body)) == 0U);
  assert(build_history_body("", from, to, 10U, "", body, sizeof(body)) == 0U);
  assert(build_history_body("dp_a", from, to, 0U, "", body, sizeof(body)) == 0U);
}

// 2026-11-15 실제 `/data/value` 응답과 같은 구조의 가상 값이다.
const char* const kFlowId = "dp_aaaaaaaa-0000-4000-8000-000000000001";
const char* const kGasId = "dp_aaaaaaaa-0000-4000-8000-000000000002";
const char* const kSpeedId = "dp_bbbbbbbb-0000-4000-8000-000000000003";

KstSeconds time_of(const char* text) {
  KstSeconds value = 0;
  assert(parse_kst(text, value));
  return value;
}

void test_usage() {
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  auto values = std::make_unique<DailyValueTable>();
  ValueResult result;
  const std::string usage =
      std::string(R"({"success":true,"data":{"type":"usage","items":[{"point_id":")") + kFlowId +
      R"(","site_id":"s","name":"x","kind":"cumulative","unit":"L","scale_factor":"1.0000000000",)"
      R"("today":{"value":"1184.0000000000","quality":"complete","reasons":[],"from":"2026-11-15 00:00:00",)"
      R"("to":"2026-11-15 11:06:07","observed_from":"2026-11-15 00:00:00","received_at":"2026-11-15 11:02:05",)"
      R"("sample_count":134,"policy_version":"CP"},)"
      R"("yesterday":{"value":"4122.5","quality":"partial","reasons":["invalid_observations"],)"
      R"("received_at":"2026-11-14 23:58:57","sample_count":293}},)"
      R"({"yesterday":null,"today":{"value":null,"quality":"partial"},"point_id":")" + kSpeedId +
      R"("},{"point_id":"dp_unknown","today":{"value":"1"}}]},)"
      R"("meta":{"generated_at":"2026-11-15 11:06:07","timezone":"Asia/Seoul"}})";
  assert(parse_usage(usage, *catalog, *values, result) == ParseStatus::ok);
  assert(result.updated == 2U && result.unknown == 1U);
  const DailyValues& flow = (*values)[0];
  assert(flow.has_usage && !flow.has_extrema);
  assert(flow.today.valid && flow.today.value == 1184.0 && flow.today.samples == 134U);
  assert(flow.today.quality == ValueQuality::complete);
  assert(flow.today.received_at == time_of("2026-11-15 11:02:05"));
  assert(flow.yesterday.valid && flow.yesterday.value == 4122.5);
  assert(flow.yesterday.quality == ValueQuality::partial);
  // null 값과 null 객체는 값 없음이다. key 순서가 달라도 된다.
  const DailyValues& speed = (*values)[2];
  assert(speed.has_usage && !speed.today.valid && !speed.yesterday.valid);
  assert(speed.today.quality == ValueQuality::partial);
  assert(!(*values)[1].has_usage);

  // 깨진 응답·오류 응답은 이전 값을 그대로 둔다.
  const std::string broken = usage.substr(0U, usage.size() / 2U);
  assert(parse_usage(broken, *catalog, *values, result) == ParseStatus::malformed);
  assert(result.updated == 0U && (*values)[0].today.value == 1184.0);
  assert(parse_usage(R"({"success":false,"code":"INVALID_QUERY","message":"x"})", *catalog, *values,
                     result) == ParseStatus::api_error);
  assert((*values)[0].today.valid);
}

void test_extrema() {
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  auto values = std::make_unique<DailyValueTable>();
  ValueResult result;
  const std::string extrema =
      std::string(R"({"success":true,"data":{"type":"extrema","date":"2026-11-15","items":[)") +
      R"({"point_id":")" + kGasId +
      R"(","kind":"instant","unit":"ppm","min":"2.0000000000","max":"5.0000000000","sample_count":133,)"
      R"("received_at":"2026-11-15 11:01:42","quality":"complete","reasons":[]},)"
      R"({"point_id":")" + kSpeedId + R"(","min":null,"max":"1.5","sample_count":0,"quality":"partial"}]},)"
      R"("meta":{"generated_at":"2026-11-15 11:06:34"}})";
  assert(parse_extrema(extrema, *catalog, *values, result) == ParseStatus::ok);
  assert(result.updated == 2U && result.unknown == 0U);
  const DailyValues& gas = (*values)[1];
  assert(gas.has_extrema && gas.extrema_valid && gas.min == 2.0 && gas.max == 5.0);
  assert(gas.extrema_samples == 133U && gas.extrema_quality == ValueQuality::complete);
  assert(gas.extrema_received_at == time_of("2026-11-15 11:01:42"));
  // 최소·최대 중 하나라도 없으면 유효하지 않다.
  assert((*values)[2].has_extrema && !(*values)[2].extrema_valid);
  assert((*values)[2].extrema_quality == ValueQuality::partial);
}

std::string daily_day(const char* date, const std::string& values) {
  return std::string(R"({"date":")") + date + R"(","from":"x","to":"y","in_progress":false,"values":[)" +
         values + R"(],"total":{"value":"43383.0000000000","quality":"partial","reasons":["invalid_observations"]}})";
}

void test_daily_water() {
  const std::string flow = kFlowId;
  const std::string days =
      daily_day("2026-11-14", R"({"point_id":")" + flow +
                                  R"(","value":"4122.0000000000","quality":"complete","reasons":[]},{"point_id":"dp_other","value":"1"})") +
      "," + daily_day("2026-11-12", R"({"point_id":")" + flow + R"(","value":null,"quality":"insufficient","reasons":["daily_aggregate_unavailable"]})") +
      "," + daily_day("2026-11-13", R"({"point_id":")" + flow + R"(","value":"3000","quality":"partial"})") +
      "," + daily_day("bad", R"({"point_id":")" + flow + R"(","value":"1"})") +
      "," + daily_day("2026-11-11", R"({"point_id":"dp_other","value":"9"})");
  const std::string body =
      R"({"success":true,"data":{"type":"daily_water","start_date":"2026-11-11","end_date":"2026-11-14","items":[)"
      R"({"site_id":"s","name":"n","columns":[{"point_id":"x"}],"days":[)" + days +
      R"(]}]},"meta":{"generated_at":"2026-11-15 11:06:09"}})";
  auto series = std::make_unique<DailySeries>();
  assert(parse_daily_water(body, flow, *series) == ParseStatus::ok);
  // 날짜가 잘못되었거나 이 포인트 값이 없는 날은 뺀다. 날짜 오름차순이다.
  assert(series->count == 3U && !series->truncated);
  assert(series->days[0].date == time_of("2026-11-12 00:00:00") && !series->days[0].valid);
  assert(series->days[0].quality == ValueQuality::insufficient && !series->from_history);
  assert(series->days[1].value == 3000.0 && series->days[1].quality == ValueQuality::partial);
  assert(series->days[2].date == time_of("2026-11-14 00:00:00") && series->days[2].value == 4122.0);
  assert(!series->days[2].in_progress);
  // 깨진 응답은 이전 값을 둔다.
  assert(parse_daily_water(body.substr(0U, 200U), flow, *series) == ParseStatus::malformed);
  assert(series->count == 3U);

  // 31일을 넘으면 최근 31일만 남긴다.
  std::string many;
  for (int day = 1; day <= 33; ++day) {
    char date[16]{};
    std::snprintf(date, sizeof(date), day <= 31 ? "2026-10-%02d" : "2026-11-%02d",
                  day <= 31 ? day : day - 31);
    char value[96]{};
    std::snprintf(value, sizeof(value), R"({"point_id":"%s","value":"%d"})", kFlowId, day);
    many += (day == 1 ? "" : ",") + daily_day(date, value);
  }
  const std::string long_body =
      R"({"success":true,"data":{"items":[{"days":[)" + many + R"(]}]}})";
  assert(parse_daily_water(long_body, flow, *series) == ParseStatus::ok);
  assert(series->count == kMaxDailyDays && series->truncated);
  assert(series->days[0].date == time_of("2026-10-03 00:00:00") && series->days[0].value == 3.0);
  assert(series->days[kMaxDailyDays - 1U].date == time_of("2026-11-02 00:00:00"));
}

void test_value_bodies() {
  auto catalog = std::make_unique<Catalog>();
  assert(parse_sites(kSites, *catalog) == ParseStatus::ok);
  char body[512]{};
  const std::uint16_t points[] = {0U, 99U, 1U};
  assert(build_value_body("usage", *catalog, points, 3U, body, sizeof(body)) != 0U);
  assert(std::string(body) == std::string(R"({"type":"usage","point_ids":[")") + kFlowId +
                                  R"(",")" + kGasId + R"("]})");
  const std::uint16_t eleven[11]{};
  assert(build_value_body("usage", *catalog, eleven, 11U, body, sizeof(body)) == 0U);
  const std::uint16_t outside[] = {50U};
  assert(build_value_body("extrema", *catalog, outside, 1U, body, sizeof(body)) == 0U);
  assert(build_value_body("", *catalog, points, 1U, body, sizeof(body)) == 0U);
  char small[20]{};
  assert(build_value_body("usage", *catalog, points, 1U, small, sizeof(small)) == 0U);

  // 날짜는 그날 안의 아무 시각이어도 된다.
  assert(build_daily_body(kFlowId, time_of("2026-11-08 13:00:00"), time_of("2026-11-14 00:00:00"),
                          body, sizeof(body)) != 0U);
  assert(std::string(body) == std::string(R"({"type":"daily_water","point_ids":[")") + kFlowId +
                                  R"("],"start_date":"2026-11-08","end_date":"2026-11-14"})");
  assert(build_daily_body(kFlowId, time_of("2026-11-15 00:00:00"), time_of("2026-11-14 00:00:00"),
                          body, sizeof(body)) == 0U);
  assert(build_daily_body("", time_of("2026-11-14 00:00:00"), time_of("2026-11-14 00:00:00"), body,
                          sizeof(body)) == 0U);
}

}  // namespace

int main() {
  test_sites();
  test_site_limits();
  test_latest();
  test_history_page();
  test_request_bodies();
  test_usage();
  test_extrema();
  test_daily_water();
  test_value_bodies();
  return 0;
}
