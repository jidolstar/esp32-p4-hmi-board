#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "hmi/goapi/go_api_time.hpp"
#include "hmi/goapi/go_data_service.hpp"

namespace {

using namespace hmi::goapi;
namespace http = hmi::http;

// 응답을 직접 넣는 가짜 HTTPS client다.
struct FakeClient {
  std::vector<http::Request> requests;
  std::uint8_t* buffer = nullptr;
  std::size_t capacity = 0U;
  http::Result result{};
  unsigned cancels = 0U;
  bool refuse = false;
  bool has_ip = true;

  void complete(std::uint16_t status, const std::string& body) {
    assert(result.state == http::State::running);
    const std::size_t length = body.size() < capacity ? body.size() : capacity;
    std::memcpy(buffer, body.data(), length);
    result.state = http::State::completed;
    result.status_code = status;
    result.body_bytes = length;
  }

  void fail(http::Error error) {
    assert(result.state == http::State::running);
    result.state = http::State::failed;
    result.error = error;
  }

  [[nodiscard]] const http::Request& last() const { return requests.back(); }
};

bool fake_start(void* context, const http::Request& request, std::uint8_t* response,
                std::size_t capacity) noexcept {
  auto& fake = *static_cast<FakeClient*>(context);
  if (fake.refuse || fake.result.state == http::State::running) {
    return false;
  }
  fake.requests.push_back(request);
  fake.buffer = response;
  fake.capacity = capacity;
  fake.result = http::Result{};
  fake.result.state = http::State::running;
  return true;
}

http::Result fake_poll(void* context) noexcept { return static_cast<FakeClient*>(context)->result; }

void fake_cancel(void* context) noexcept {
  auto& fake = *static_cast<FakeClient*>(context);
  ++fake.cancels;
  if (fake.result.state == http::State::running) {
    fake.result.state = http::State::failed;
    fake.result.error = http::Error::cancelled;
  }
}

bool fake_has_ip(void* context) noexcept { return static_cast<FakeClient*>(context)->has_ip; }

http::HttpsClientPort port(FakeClient& fake) {
  return {&fake, &fake_start, &fake_poll, &fake_cancel};
}

http::NetworkPort network(FakeClient& fake) { return {&fake, &fake_has_ip}; }

std::string header(const http::Request& request, const char* name) {
  for (std::size_t index = 0U; index < request.header_count; ++index) {
    if (std::strcmp(request.headers[index].name, name) == 0) {
      return request.headers[index].value;
    }
  }
  return {};
}

const ServiceConfig kConfig{"https://api.example.test/v1/", "test-key-1234"};

const std::string kSites =
    R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"가상","point_list":[)"
    R"({"id":"dp_1","name":"유량","kind":"cumulative","unit":"L","scale_factor":"1.0000000000"},)"
    R"({"id":"dp_2","name":"전류","kind":"instant","unit":"A","scale_factor":"1.0000000000"}]}]},)"
    R"("meta":{"generated_at":"2026-11-14 10:00:00"}})";

const std::string kLatest =
    R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[)"
    R"({"point_id":"dp_1","data_list":[["9","2026-11-14 09:58:00","1500","available"]]},)"
    R"({"point_id":"dp_2","data_list":[["8","2026-11-14 09:59:30","4.6","available"]]}]},)"
    R"("meta":{"mode":"latest","next_cursor":null}})";

std::string history_page(const std::vector<std::string>& times, double first_value,
                         const char* cursor) {
  std::string body =
      R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[{"point_id":"dp_2","data_list":[)";
  for (std::size_t index = 0U; index < times.size(); ++index) {
    if (index != 0U) {
      body += ",";
    }
    body += R"(["1",")" + times[index] + R"(",")" +
            std::to_string(first_value + static_cast<double>(index)) + R"(","available"])";
  }
  body += R"(]}]},"meta":{"mode":"history","next_cursor":)";
  body += cursor == nullptr ? std::string("null") : "\"" + std::string(cursor) + "\"";
  body += "}}";
  return body;
}

KstSeconds at(const char* text) {
  KstSeconds value = 0;
  assert(parse_kst(text, value));
  return value;
}

void test_begin_and_configure() {
  FakeClient fake;
  GoDataService missing({}, {});
  assert(!missing.begin());
  missing.request_catalog();
  assert(missing.catalog_status().error == FetchError::unavailable);
  assert(missing.catalog() == nullptr && missing.readings() == nullptr && missing.history() == nullptr);

  // 저장소를 잡지 못하면 unavailable이다.
  GoDataService huge(port(fake), network(fake));
  assert(!huge.begin(std::numeric_limits<std::size_t>::max() / 2U));
  assert(!huge.available());

  GoDataService service(port(fake), network(fake));
  assert(service.begin(64U * 1024U) && service.begin());
  // 설정 전 요청은 not_configured로 끝난다.
  service.request_catalog();
  service.tick(10U);
  assert(service.catalog_status().state == FetchState::failed);
  assert(service.catalog_status().error == FetchError::not_configured);
  assert(fake.requests.empty());
  assert(!service.configure({"", "key"}) && !service.configure({"https://x", nullptr}));
  const std::string long_key(kApiKeyCapacity, 'k');
  assert(!service.configure({"https://x", long_key.c_str()}));
  assert(service.configure(kConfig) && service.configured());
  assert(service.configure(kConfig));
}

void test_device_registration_before_api_key() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  assert(service.begin());
  constexpr auto endpoint = "https://api.example.test/api/hmi/v1/registration";
  assert(service.configure_registration(endpoint, "jc1060p470c", "02aabbccddee", "go-hmi-202612-0001"));
  assert(std::strcmp(service.device_serial(), "go-hmi-202612-0001") == 0);
  fake.has_ip = false;
  service.request_registration();
  service.tick(1);
  assert(fake.requests.empty());
  fake.has_ip = true;
  service.tick(2);
  assert(fake.last().method == http::Method::post && std::string(fake.last().url) == endpoint);
  assert(header(fake.last(), "X-API-Key").empty() && header(fake.last(), "X-HMI-Serial").empty());
  assert(std::string(fake.last().body) == R"({"board":"jc1060p470c","hardware_id":"02aabbccddee"})");
  fake.fail(http::Error::network);
  service.tick(3);
  assert(std::strcmp(service.device_serial(), "go-hmi-202612-0001") == 0);
  service.request_registration();
  service.tick(4);
  fake.complete(200, R"({"success":true,"data":{"status":"registered","serial":"go-hmi-202612-0002"}})");
  service.tick(5);
  assert(service.configure(kConfig));
  service.request_catalog();
  service.tick(6);
  assert(header(fake.last(), "X-HMI-Serial") == "go-hmi-202612-0002");
  fake.complete(200, kSites);
  service.tick(7);
  service.request_registration();
  fake.complete(200, kLatest);
  service.tick(8);
  assert(std::string(fake.last().url) == endpoint);
  fake.complete(200, R"({"success":true,"data":{"status":"excluded"}})");
  service.tick(9);
  assert(service.device_serial()[0] == '\0');
}

void test_firmware_check_for_both_boards() {
  constexpr auto endpoint = "https://api.example.test/api/hmi/v1/releases/latest";
  for (const char* board : {"jc1060p470c", "jc8012p4a1"}) {
    FakeClient fake;
    GoDataService service(port(fake), network(fake));
    assert(service.begin());
    assert(service.configure_registration("https://api.example.test/registration", board, "02aabbccddee", nullptr));
    assert(!service.configure_firmware_check(endpoint, "1.00.6"));
    assert(service.configure_firmware_check(endpoint, "1.0.5"));
    assert(!service.request_firmware_check());
    service.request_registration();
    service.tick(1);
    fake.complete(200, R"({"success":true,"data":{"status":"registered","serial":"go-hmi-202612-0001"}})");
    service.tick(2);
    fake.has_ip = false;
    assert(service.request_firmware_check());
    service.tick(3);
    assert(fake.requests.size() == 1);
    fake.has_ip = true;
    service.tick(4);
    assert(service.firmware_status().state == FetchState::loading);
    assert(fake.last().method == http::Method::post && std::string(fake.last().url) == endpoint);
    assert(header(fake.last(), "X-API-Key").empty() && header(fake.last(), "X-HMI-Serial").empty());
    assert(std::string(fake.last().body) == std::string("{\"board\":\"") + board +
        R"(","hardware_id":"02aabbccddee","serial":"go-hmi-202612-0001","version":"1.0.5"})");
    const auto fixture_home = std::strcmp(board, "jc1060p470c") == 0 ?
        "GO_TEST_DOCKER_FIRMWARE_7" : "GO_TEST_DOCKER_FIRMWARE_10";
    const char* docker_response = std::getenv(fixture_home);
    const std::string reply = std::string(R"({"success":true,"data":{"status":"update_available","release":{"board":")") +
        board + R"(","version":"1.0.6","ota":{"size":3000000,"sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","path":"/api/hmi/v1/releases/13/ota"}}}})";
    fake.complete(200, docker_response ? std::string(docker_response) : reply);
    service.tick(5);
    assert(service.firmware_status().state == FetchState::ready);
    assert(service.firmware_release().availability == FirmwareAvailability::update_available);
    assert(std::strcmp(service.firmware_release().version, "1.0.6") == 0);
    OtaInstallRequest install{};
    assert(service.firmware_install_request(install));
    assert(std::string(install.url).starts_with("https://api.example.test/api/hmi/v1/releases/"));
    assert(std::string(install.url).ends_with("/ota"));
    assert(std::string(install.image_marker) == std::string("HMI_RELEASE|go|1.0.6|") + board + "|");
    assert(install.size > 0 && std::strstr(install.body, "go-hmi-202612-0001"));

    assert(service.request_firmware_check());
    service.tick(6);
    fake.complete(200, R"({"success":true,"data":{"status":"update_available","release":{"board":"other","version":"1.0.7"}}})");
    service.tick(7);
    assert(service.firmware_status().state == FetchState::failed);
    assert(service.firmware_status().error == FetchError::malformed);

    assert(service.request_firmware_check());
    service.tick(8);
    fake.complete(200, R"({"success":true,"data":{"status":"up_to_date"}})");
    service.tick(9);
    assert(service.firmware_status().state == FetchState::ready);
    assert(service.firmware_release().availability == FirmwareAvailability::up_to_date);
    assert(service.firmware_release().version[0] == '\0');

    assert(service.request_firmware_check());
    service.tick(10);
    fake.fail(http::Error::network);
    service.tick(11);
    assert(service.firmware_status().state == FetchState::failed);
    assert(service.firmware_status().error == FetchError::network);
  }
}

void test_ota_install_order() {
  enum class Failure { none, disconnect, write, image, digest, boot };
  struct SlotFixture {
    explicit SlotFixture(int active, Failure failure) : boot(active), running(active), error(failure) {}
    int boot, running, target = -1;
    Failure error;
    bool finished = false;
    bool verified = false;
    unsigned bytes_out = 0;
    std::vector<std::uint8_t> source, stored;
    bool select_inactive_slot(std::uint32_t bytes) {
      target = 1 - running;
      return bytes == (source.empty() ? 9 : source.size());
    }
    bool open_download(const OtaInstallRequest&) { return true; }
    bool begin_write(std::uint32_t) { return target != running && boot == running; }
    int read_download(std::span<std::uint8_t> bytes) {
      if (!source.empty()) std::copy_n(source.begin() + bytes_out, bytes.size(), bytes.begin());
      return error == Failure::disconnect && bytes_out ? -1 : static_cast<int>(bytes.size());
    }
    bool write(std::span<std::uint8_t> bytes) {
      assert(boot == running);
      if (!source.empty()) stored.insert(stored.end(), bytes.begin(), bytes.end());
      bytes_out += static_cast<unsigned>(bytes.size());
      return error != Failure::write;
    }
    bool download_complete() { return bytes_out == (source.empty() ? 9 : source.size()); }
    bool finish_write() {
      assert(boot == running);
      return finished = error != Failure::image;
    }
    bool verify_written(const OtaInstallRequest& request, std::span<std::uint8_t>) {
      assert(finished && boot == running);
      if (!source.empty()) {
        auto image = std::string_view(reinterpret_cast<const char*>(stored.data()), stored.size());
        if (stored != source || image.find(request.image_marker) == std::string_view::npos) return false;
      }
      return verified = error != Failure::digest;
    }
    bool select_boot_slot() {
      assert(verified && boot == running);
      if (error == Failure::boot) return false;
      boot = target;
      return true;
    }
    void report(OtaProgress progress) {
      assert(boot == running && progress.written == bytes_out);
    }
  };
  OtaInstallRequest request{};
  request.size = 9;
  std::array<std::uint8_t, 4> chunk{};
  for (int active : {0, 1}) {
    for (auto [failure, expected] : {std::pair{Failure::none, OtaError::none},
        {Failure::disconnect, OtaError::download}, {Failure::write, OtaError::flash},
        {Failure::image, OtaError::image}, {Failure::digest, OtaError::image}, {Failure::boot, OtaError::boot}}) {
      SlotFixture fixture(active, failure);
      assert(install_ota(fixture, request, chunk) == expected);
      assert(fixture.boot == (expected == OtaError::none ? 1 - active : active));
    }
  }
  for (int active : {0, 1}) {
    const auto *path = std::getenv(active == 0 ? "GO_TEST_DOCKER_IMAGE_7" : "GO_TEST_DOCKER_IMAGE_10");
    if (!path) continue;
    std::ifstream image(path, std::ios::binary);
    assert(image.is_open());
    SlotFixture fixture(active, Failure::none);
    fixture.source.assign(std::istreambuf_iterator<char>(image), {});
    assert(!fixture.source.empty());
    request.size = static_cast<std::uint32_t>(fixture.source.size());
    std::snprintf(request.image_marker, sizeof(request.image_marker), "HMI_RELEASE|go|1.0.6|%s|",
        active == 0 ? "jc1060p470c" : "jc8012p4a1");
    std::array<std::uint8_t, 4096> buffer{};
    assert(install_ota(fixture, request, buffer) == OtaError::none);
    assert(fixture.boot == 1 - active);
  }
}

void test_sequence() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  assert(service.begin(64U * 1024U));
  assert(service.configure(kConfig));
  KstSeconds now = 0;
  assert(!service.server_now(now));

  // 네트워크가 없으면 기다린다. 최신값을 원하면 목록부터 받는다.
  fake.has_ip = false;
  service.request_latest();
  service.tick(1000U);
  assert(service.catalog_status().state == FetchState::waiting_network && fake.requests.empty());
  fake.has_ip = true;
  service.tick(1100U);
  assert(fake.requests.size() == 1U);
  const http::Request& sites = fake.last();
  assert(sites.method == http::Method::get);
  assert(std::string(sites.url) == "https://api.example.test/v1/sites");
  assert(header(sites, "X-API-Key") == "test-key-1234");
  assert(header(sites, "Accept") == "application/json");
  assert(header(sites, "Content-Type").empty() && sites.body_length == 0U);
  assert(service.catalog_status().state == FetchState::loading);
  // 진행 중에는 새 요청을 시작하지 않는다.
  service.tick(1200U);
  assert(fake.requests.size() == 1U);

  fake.complete(200U, kSites);
  const std::uint32_t revision = service.catalog_status().revision;
  service.tick(2000U);
  assert(service.catalog_status().state == FetchState::ready);
  assert(service.catalog_status().revision > revision && service.catalog_status().has_data);
  assert(service.catalog()->point_count == 2U);
  assert(service.server_now(now) && now == at("2026-11-14 10:00:00"));
  // 목록을 받으면 같은 tick에 최신값을 요청한다.
  assert(fake.requests.size() == 2U);
  const http::Request& latest = fake.last();
  assert(latest.method == http::Method::post);
  assert(std::string(latest.url) == "https://api.example.test/v1/data/query");
  assert(header(latest, "Content-Type") == "application/json");
  assert(std::string(latest.body, latest.body_length) ==
         R"({"mode":"latest","site_ids":["site-1"]})");
  fake.complete(200U, kLatest);
  service.tick(2500U);
  assert(service.latest_status().state == FetchState::ready);
  assert(service.latest_status().completed_ms == 2500U);
  assert(service.elapsed_ms(service.latest_status().completed_ms) == 0U);
  assert((*service.readings())[0].valid && (*service.readings())[0].value == 1500.0);
  assert((*service.readings())[1].value == 4.6);

  // 61.5초 뒤 서버 시각은 61초 늘어난다.
  service.tick(63500U);
  assert(service.server_now(now) && now == at("2026-11-14 10:01:01"));
  assert(service.elapsed_ms(2500U) == 61000U);

  // 이력: 요청을 시작한 tick(64초)의 서버 시각 기준 최근 1시간, 첫 page에 cursor가 있으면 이어서 받는다.
  assert(!service.request_history(5U, 3600U));
  assert(!service.request_history(1U, 0U));
  assert(service.request_history(1U, 3600U));
  service.tick(64000U);
  assert(fake.requests.size() == 3U);
  assert(std::string(fake.last().body) ==
         R"({"mode":"history","point_ids":["dp_2"],"from":"2026-11-14 09:01:02","to":"2026-11-14 10:01:02","page_size":1000})");
  assert(service.history_status().state == FetchState::loading);
  fake.complete(200U, history_page({"2026-11-14 10:00:30", "2026-11-14 09:59:30",
                                    "2026-11-14 09:58:30"},
                                   10.0, "next_page_1"));
  service.tick(64500U);
  assert(service.history_info().pages == 1U && service.history_info().rows == 3U);
  assert(service.history_status().state == FetchState::loading);
  assert(fake.requests.size() == 4U);
  assert(std::strstr(fake.last().body, R"("cursor":"next_page_1")") != nullptr);
  // 다음 page는 같은 기간을 쓴다.
  assert(std::strstr(fake.last().body, R"("from":"2026-11-14 09:01:02")") != nullptr);
  fake.complete(200U, history_page({"2026-11-14 09:57:30", "2026-11-14 09:56:30"}, 20.0, nullptr));
  service.tick(65000U);
  assert(service.history_status().state == FetchState::ready && service.history_status().has_data);
  assert(service.history_info().pages == 2U && service.history_info().rows == 5U);
  assert(!service.history_info().truncated);
  assert(service.history_info().min_width == 0U);
  const HistoryAggregator& history = *service.history();
  assert(history.planned() && history.added() == 5U);
  assert(history.width() == 60U);
  assert(history.stats(false).max == 21.0 && history.stats(false).min == 10.0);
  assert(fake.requests.size() == 4U);
}

// 공통 준비: 목록과 최신값까지 받은 service
void prepare(GoDataService& service, FakeClient& fake) {
  assert(service.begin(64U * 1024U) && service.configure(kConfig));
  service.request_catalog();
  service.tick(100U);
  fake.complete(200U, kSites);
  service.tick(200U);
  fake.complete(200U, kLatest);
  service.tick(300U);
  assert(service.latest_status().state == FetchState::ready);
}

void test_errors() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);

  // HTTP 422와 오류 code
  assert(service.request_history(0U, 3600U));
  service.tick(400U);
  fake.complete(422U, R"({"success":false,"code":"INVALID_QUERY","message":"x","errors":null})");
  service.tick(500U);
  const FetchStatus& history = service.history_status();
  assert(history.state == FetchState::failed && history.error == FetchError::invalid_query);
  assert(history.http_status == 422U && std::string(history.code) == "INVALID_QUERY");
  // 다시 시작하면 오류 정보를 지운다.
  service.request_latest();
  service.tick(600U);
  fake.complete(401U, "<html>no</html>");
  service.tick(700U);
  assert(service.latest_status().error == FetchError::unauthorized);
  assert(service.latest_status().code[0] == '\0');
  // 이전 최신값은 남는다.
  assert((*service.readings())[0].valid);
  service.request_latest();
  service.tick(800U);
  assert(service.latest_status().state == FetchState::loading);
  assert(service.latest_status().http_status == 0U);
  fake.fail(http::Error::tls);
  service.tick(900U);
  assert(service.latest_status().error == FetchError::tls);
  service.request_latest();
  service.tick(1000U);
  fake.complete(503U, "");
  service.tick(1100U);
  assert(service.latest_status().error == FetchError::server);
  service.request_latest();
  service.tick(1200U);
  fake.complete(200U, R"({"success":true,"data":)");
  service.tick(1300U);
  assert(service.latest_status().error == FetchError::malformed);
  service.request_latest();
  service.tick(1400U);
  fake.fail(http::Error::too_large);
  service.tick(1500U);
  assert(service.latest_status().error == FetchError::too_large);
  // adapter가 시작을 거부하면 internal이다.
  fake.refuse = true;
  service.request_latest();
  service.tick(1600U);
  assert(service.latest_status().error == FetchError::internal);
  fake.refuse = false;

  // 목록에 없는 포인트가 오면 다음에 목록을 다시 받는다.
  service.request_latest();
  service.tick(1700U);
  fake.complete(200U, R"({"success":true,"data":{"point_list":[{"point_id":"dp_new","data_list":[["1","2026-11-14 10:00:00","1","available"]]}]}})");
  service.tick(1800U);
  assert(service.latest_status().state == FetchState::ready);
  assert(std::string(fake.last().url).find("/sites") != std::string::npos);

  // 목록 실패 뒤 기다리던 최신값 요청도 같은 이유로 끝난다.
  FakeClient other;
  GoDataService fresh(port(other), network(other));
  assert(fresh.begin(64U * 1024U) && fresh.configure(kConfig));
  fresh.request_latest();
  fresh.tick(10U);
  other.complete(403U, R"({"success":false,"code":"FORBIDDEN"})");
  fresh.tick(20U);
  assert(fresh.catalog_status().error == FetchError::unauthorized);
  assert(fresh.latest_status().error == FetchError::unauthorized);
  assert(other.requests.size() == 1U);
  // 서버 시각이 없는 목록이면 이력을 요청하지 않는다.
  fresh.request_catalog();
  fresh.tick(30U);
  other.complete(200U, R"({"success":true,"data":{"site_list":[{"id":"s","name":"n","point_list":[{"id":"p","name":"x"}]}]}})");
  fresh.tick(40U);
  assert(fresh.catalog_status().state == FetchState::ready);
  other.complete(200U, R"({"success":true,"data":{"point_list":[]}})");
  fresh.tick(50U);
  assert(fresh.request_history(0U, 600U));
  fresh.tick(60U);
  assert(fresh.history_status().error == FetchError::no_server_time);
}

void test_cancel_and_reconfigure() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);
  assert(service.request_history(0U, 3600U));
  service.tick(400U);
  const std::size_t sent = fake.requests.size();
  // 진행 중 다른 이력을 요청하면 취소하고 결과를 버린 뒤 새로 시작한다.
  assert(service.request_history(1U, 600U));
  assert(fake.cancels == 1U);
  service.tick(500U);
  assert(fake.requests.size() == sent + 1U);
  assert(std::strstr(fake.last().body, R"("point_ids":["dp_2"])") != nullptr);
  assert(service.history_info().point == 1U && service.history_info().range_seconds == 600U);
  // 취소: 진행 중 요청을 멈추고 idle로 둔다.
  service.cancel_history();
  assert(fake.cancels == 2U && service.history_status().state == FetchState::idle);
  service.tick(600U);
  assert(fake.requests.size() == sent + 1U);

  // 목록을 다시 받아도 이력 대상은 id로 다시 찾는다.
  assert(service.request_history(1U, 600U));
  service.tick(700U);
  fake.complete(200U, history_page({"2026-11-14 09:59:30"}, 1.0, nullptr));
  service.tick(800U);
  assert(service.history_status().state == FetchState::ready);
  const auto latest_at = service.latest_completed_at();
  assert(latest_at > 0);
  service.request_catalog();
  service.tick(900U);
  const std::string reordered =
      R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"a","point_list":[)"
      R"({"id":"dp_2","name":"b","kind":"instant","unit":"A"},{"id":"dp_1","name":"c"}]}]},"meta":{"generated_at":"2026-11-14 10:05:00"}})";
  fake.complete(200U, reordered);
  service.tick(1000U);
  assert(service.history_info().point == 0U);
  // 순서가 바뀌어도 같은 측정 항목의 값은 보존하고, 종류가 바뀐 값은 버린다.
  assert((*service.readings())[0].valid && (*service.readings())[0].value == 4.6);
  assert(!(*service.readings())[1].present && service.latest_status().has_data);
  assert(service.latest_completed_at() == latest_at);
  assert(std::string(fake.last().url).find("/data/query") != std::string::npos);
  fake.complete(200U, kLatest);
  service.tick(1100U);
  // 대상이 사라지면 이력을 지운다.
  service.request_catalog();
  service.tick(1200U);
  fake.complete(200U, R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"a","point_list":[{"id":"dp_1","name":"c"}]}]},"meta":{"generated_at":"2026-11-14 10:06:00"}})");
  service.tick(1300U);
  assert(service.history_info().point == kMaxPoints);
  assert(!service.history_status().has_data && service.history_status().state == FetchState::idle);
  fake.complete(200U, kLatest);
  service.tick(1400U);

  // 설정이 바뀌면 진행 중 요청을 취소하고 자료를 지운다.
  service.request_latest();
  service.tick(1500U);
  const unsigned cancels = fake.cancels;
  assert(service.configure({"https://other.test/v1", "other-key"}));
  assert(fake.cancels == cancels + 1U);
  assert(service.catalog()->point_count == 0U && !service.catalog_status().has_data);
  KstSeconds now = 0;
  assert(!service.server_now(now));
  service.tick(1600U);
  service.request_catalog();
  service.tick(1700U);
  assert(std::string(fake.last().url) == "https://other.test/v1/sites");
  assert(header(fake.last(), "X-API-Key") == "other-key");
  // 종료 때 진행 중 요청을 취소한다.
  service.shutdown();
  assert(fake.cancels == cancels + 2U);
}

// page 상한에 닿으면 남은 page를 받지 않고 잘림을 표시한다.
void test_page_limit() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);
  assert(service.request_history(1U, 86400U));
  std::uint32_t now = 400U;
  for (std::uint16_t page = 0U; page < kMaxHistoryPages; ++page) {
    service.tick(now += 10U);
    fake.complete(200U, history_page({"2026-11-14 09:00:00", "2026-11-14 08:59:00"}, 1.0, "more"));
  }
  service.tick(now += 10U);
  assert(service.history_status().state == FetchState::ready);
  assert(service.history_info().pages == kMaxHistoryPages && service.history_info().truncated);
}

bool body_has(const FakeClient& fake, const char* text) {
  return std::strstr(fake.last().body, text) != nullptr;
}

// 이력 slot: 비교 그래프처럼 여러 포인트 이력을 따로 보관한다.
void test_slots() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);
  // 범위 밖 slot은 요청을 거부하고 빈 상태를 보인다.
  assert(!service.request_history_slot(kHistorySlots, 0U, 3600U));
  assert(service.history(kHistorySlots) == nullptr);
  assert(service.history_info(kHistorySlots).point == kMaxPoints);
  assert(service.history_status(kHistorySlots).state == FetchState::idle);

  // 대기 중인 slot은 번호 순서로 한 건씩 받는다.
  assert(service.request_history_slot(2U, 0U, 3600U));
  assert(service.request_history_slot(1U, 1U, 3600U));
  service.tick(400U);
  assert(body_has(fake, R"("point_ids":["dp_2"])"));
  assert(service.history_status(1U).state == FetchState::loading);
  assert(service.history_status(2U).state == FetchState::idle);
  // 진행 중이 아닌 slot을 바꿔도 진행 중 요청은 취소하지 않는다.
  assert(service.request_history_slot(2U, 0U, 600U));
  assert(fake.cancels == 0U);
  fake.complete(200U, history_page({"2026-11-14 09:59:30"}, 4.0, nullptr));
  service.tick(500U);
  assert(service.history_status(1U).state == FetchState::ready);
  assert(service.history(1U)->added() == 1U);
  assert(body_has(fake, R"("point_ids":["dp_1"])"));
  assert(service.history_status(2U).state == FetchState::loading);
  assert(service.history_info(2U).range_seconds == 600U);
  std::string flow = history_page({"2026-11-14 09:59:00", "2026-11-14 09:58:00"}, 100.0, nullptr);
  flow.replace(flow.find("dp_2"), 4U, "dp_1");
  fake.complete(200U, flow);
  service.tick(600U);
  assert(service.history_status(2U).state == FetchState::ready);
  assert(service.history(2U)->added() == 2U && service.history(1U)->added() == 1U);
  assert(service.history_status(0U).state == FetchState::idle && !service.history_status(0U).has_data);

  // 같은 slot이 진행 중일 때만 그 요청을 취소하고 바꾼다.
  assert(service.request_history_slot(0U, 1U, 3600U));
  service.tick(700U);
  assert(service.history_status(0U).state == FetchState::loading);
  assert(service.request_history_slot(0U, 0U, 3600U));
  assert(fake.cancels == 1U);
  service.tick(800U);
  assert(body_has(fake, R"("point_ids":["dp_1"])"));
  // 전체 취소는 진행 중 slot만 idle로 두고 받은 slot 결과는 남긴다.
  service.cancel_history();
  assert(fake.cancels == 2U && service.history_status(0U).state == FetchState::idle);
  assert(service.history_status(1U).has_data && service.history_status(2U).has_data);
  service.tick(900U);

  // 목록을 다시 받으면 slot마다 id로 다시 찾는다.
  service.request_catalog();
  service.tick(1000U);
  fake.complete(200U,
                R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"a","point_list":[)"
                R"({"id":"dp_2","name":"b"},{"id":"dp_1","name":"c"}]}]},"meta":{"generated_at":"2026-11-14 10:05:00"}})");
  service.tick(1100U);
  assert(service.history_info(1U).point == 0U && service.history_info(2U).point == 1U);
  assert(service.history_status(1U).has_data && service.history_status(2U).has_data);
}

std::size_t count_of(const std::string& text, const std::string& part) {
  std::size_t count = 0U;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1U)) {
    ++count;
  }
  return count;
}

// 누적 L 12개(dp_c1~c12), 순간 A 1개(dp_i1), 누적 t 1개(dp_t1)인 목록으로 준비한다.
void prepare_values(GoDataService& service, FakeClient& fake) {
  std::string sites = R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"a","point_list":[)";
  for (int index = 1; index <= 12; ++index) {
    sites += R"({"id":"dp_c)" + std::to_string(index) + R"(","name":"n","kind":"cumulative","unit":"L"},)";
  }
  sites += R"({"id":"dp_i1","name":"n","kind":"instant","unit":"A"},)";
  sites += R"({"id":"dp_t1","name":"n","kind":"cumulative","unit":"t"},{"id":"dp_x","name":"n","kind":"other"}]}]},)";
  sites += R"("meta":{"generated_at":"2026-11-14 10:00:00"}})";
  assert(service.begin(64U * 1024U) && service.configure(kConfig));
  service.request_catalog();
  service.tick(100U);
  fake.complete(200U, sites);
  service.tick(200U);
  fake.complete(200U, R"({"success":true,"data":{"point_list":[]}})");
  service.tick(300U);
  assert(service.catalog()->point_count == 15U);
}

void test_values() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare_values(service, fake);
  // 종류를 모르거나 범위 밖인 포인트만이면 받지 않는다.
  const std::uint16_t nothing[] = {14U, 99U};
  assert(!service.request_values(nothing, 2U) && !service.request_values(nullptr, 3U));

  // 앞 포인트(순간형)부터: extrema 1개 → usage 10개 → usage 3개(c11, c12, t1). 중복은 뺀다.
  std::uint16_t points[16]{};
  std::size_t count = 0U;
  points[count++] = 12U;
  for (std::uint16_t index = 0U; index < 12U; ++index) {
    points[count++] = index;
  }
  points[count++] = 13U;
  points[count++] = 0U;
  assert(service.request_values(points, count));
  assert(service.values_status().state == FetchState::loading);
  assert(!service.request_values(nothing, 2U));
  // 최신값 요청이 함께 있으면 최신값이 먼저다.
  service.request_latest();
  assert(service.readings_pending());
  service.tick(400U);
  assert(body_has(fake, R"("mode":"latest")"));
  fake.complete(200U, R"({"success":true,"data":{"point_list":[]}})");
  service.tick(500U);
  assert(!service.readings_pending());
  assert(std::string(fake.last().url) == "https://api.example.test/v1/data/value");
  assert(std::string(fake.last().body) == R"({"type":"extrema","point_ids":["dp_i1"]})");
  assert(service.values_status().state == FetchState::loading);
  fake.complete(200U, R"({"success":true,"data":{"type":"extrema","items":[{"point_id":"dp_i1","min":"3.5","max":"5","sample_count":10,"quality":"complete"}]}})");
  service.tick(600U);
  const DailyValueTable& values = *service.values();
  assert(values[12].has_extrema && values[12].min == 3.5 && values[12].max == 5.0);
  // 묶음마다 revision이 늘고 자료가 있으나 남은 묶음이 있어 아직 loading이다.
  assert(service.values_status().has_data && service.values_status().state == FetchState::loading);
  std::string body = fake.last().body;
  assert(body.rfind(R"({"type":"usage","point_ids":["dp_c1",)", 0U) == 0U);
  assert(count_of(body, "\"dp_") == 10U && body.find("dp_c11") == std::string::npos);
  fake.complete(200U, R"({"success":true,"data":{"type":"usage","items":[{"point_id":"dp_c1","today":{"value":"10"},"yesterday":{"value":"20"}}]}})");
  service.tick(700U);
  body = fake.last().body;
  assert(body == R"({"type":"usage","point_ids":["dp_c11","dp_c12","dp_t1"]})");
  fake.complete(200U, R"({"success":true,"data":{"type":"usage","items":[{"point_id":"dp_t1","today":{"value":"1.5"}}]}})");
  service.tick(800U);
  assert(service.values_status().state == FetchState::ready);
  assert(values[0].today.value == 10.0 && values[0].yesterday.value == 20.0);
  assert(values[13].today.value == 1.5 && !values[13].yesterday.valid);
  const std::size_t sent = fake.requests.size();
  service.tick(900U);
  assert(fake.requests.size() == sent);

  // 실패하면 남은 묶음을 버리고 오류를 보인다.
  assert(service.request_values(points, count));
  service.tick(1000U);
  fake.complete(422U, R"({"success":false,"code":"INVALID_QUERY"})");
  service.tick(1100U);
  assert(service.values_status().state == FetchState::failed);
  assert(service.values_status().error == FetchError::invalid_query);
  assert(fake.requests.size() == sent + 1U);
  // 이전에 받은 값은 남는다.
  assert(values[0].today.value == 10.0);
}

void test_daily() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare_values(service, fake);
  // 누적형만, 1~31일만 받는다.
  assert(!service.request_daily(12U, 7U) && !service.request_daily(14U, 7U));
  assert(!service.request_daily(0U, 0U) && !service.request_daily(0U, 32U));
  assert(!service.request_daily(99U, 7U));
  assert(service.request_daily(1U, 7U));
  assert(service.daily_info().point == 1U && service.daily_info().days == 7U);
  service.tick(400U);
  // 서버 시각 2026-11-14 10:00 기준 어제(11-13)까지 7일이다.
  assert(std::string(fake.last().url) == "https://api.example.test/v1/data/value");
  assert(std::string(fake.last().body) ==
         R"({"type":"daily_water","point_ids":["dp_c2"],"start_date":"2026-11-07","end_date":"2026-11-13"})");
  assert(service.daily_status().state == FetchState::loading);
  // 진행 중 다른 일별 조회는 취소하고 바꾼다.
  assert(service.request_daily(0U, 30U));
  assert(fake.cancels == 1U);
  service.tick(500U);
  assert(body_has(fake, R"("start_date":"2026-10-15","end_date":"2026-11-13")"));
  fake.complete(200U,
                R"({"success":true,"data":{"type":"daily_water","items":[{"days":[)"
                R"({"date":"2026-11-13","in_progress":false,"values":[{"point_id":"dp_c1","value":"4122","quality":"complete"}]},)"
                R"({"date":"2026-11-12","values":[{"point_id":"dp_c1","value":"3000","quality":"partial"}]}]}]}})");
  service.tick(600U);
  assert(service.daily_status().state == FetchState::ready && service.daily_status().has_data);
  const DailySeries& series = *service.daily();
  assert(series.count == 2U && series.days[0].value == 3000.0 && series.days[1].value == 4122.0);

  // 오류 응답은 code를 보인다.
  assert(service.request_daily(0U, 7U));
  service.tick(700U);
  fake.complete(422U, R"({"success":false,"code":"INVALID_QUERY"})");
  service.tick(800U);
  assert(service.daily_status().state == FetchState::failed);
  assert(service.daily_status().http_status == 422U);
  assert(std::string(service.daily_status().code) == "INVALID_QUERY");

  // 목록 순서가 바뀌면 하루 집계와 일별 대상은 같은 항목으로 옮긴다.
  const std::uint16_t first[] = {0U};
  assert(service.request_values(first, 1U));
  service.tick(900U);
  fake.complete(200U, R"({"success":true,"data":{"type":"usage","items":[{"point_id":"dp_c1","today":{"value":"10"}}]}})");
  service.tick(1000U);
  assert((*service.values())[0].has_usage);
  assert(service.request_daily(0U, 7U));
  service.request_catalog();
  service.tick(1100U);
  fake.complete(200U,
                R"({"success":true,"data":{"site_list":[{"id":"site-1","name":"a","point_list":[)"
                R"({"id":"dp_i1","name":"n","kind":"instant","unit":"A"},{"id":"dp_c1","name":"n","kind":"cumulative","unit":"L"}]}]},)"
                R"("meta":{"generated_at":"2026-11-14 10:05:00"}})");
  service.tick(1200U);
  assert(!(*service.values())[0].has_usage && (*service.values())[1].today.value == 10.0);
  assert(!service.values_status().has_data);
  assert(service.daily_info().point == 1U);
}

std::string meter_row(const char* point, const char* time, const char* value) {
  return std::string(R"({"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[{"point_id":")") +
         point + R"(","data_list":[["1",")" + time + R"(",)" + value +
         R"(,"available"]]}]},"meta":{"mode":"history","next_cursor":null}})";
}

// 서버 일별 집계가 없으면(insufficient) 날마다 자정 직전 계수기 값의 차로 계산한다.
void test_daily_from_meter() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare_values(service, fake);
  assert(service.request_daily(0U, 3U));
  assert(!service.daily_info().from_history);
  service.tick(400U);
  assert(body_has(fake, R"("type":"daily_water")") && body_has(fake, R"("start_date":"2026-11-11","end_date":"2026-11-13")"));
  fake.complete(200U,
                R"({"success":true,"data":{"type":"daily_water","items":[{"days":[)"
                R"({"date":"2026-11-13","values":[{"point_id":"dp_c1","value":null,"quality":"insufficient","reasons":["daily_aggregate_unavailable","missing_period_baseline"]}]},)"
                R"({"date":"2026-11-12","values":[{"point_id":"dp_c1","value":null,"quality":"insufficient"}]}]}]}})");
  service.tick(500U);
  // 값 있는 날이 없어 계수기 값 계산으로 넘어간다. 경계 4개(11-11·12·13·14 00:00) 직전 1시간, 1행씩이다.
  assert(service.daily_status().state == FetchState::loading);
  assert(service.daily_info().from_history && service.daily_info().readings == 0U);
  assert(std::string(fake.last().url) == "https://api.example.test/v1/data/query");
  assert(std::string(fake.last().body) ==
         R"({"mode":"history","point_ids":["dp_c1"],"from":"2026-11-10 23:00:00","to":"2026-11-11 00:00:00","page_size":1})");
  fake.complete(200U, meter_row("dp_c1", "2026-11-10 23:59:10", R"("1000")"));
  service.tick(600U);
  assert(service.daily_info().readings == 1U && service.daily_status().state == FetchState::loading);
  assert(body_has(fake, R"("from":"2026-11-11 23:00:00","to":"2026-11-12 00:00:00")"));
  fake.complete(200U, meter_row("dp_c1", "2026-11-11 23:59:50", R"("1500")"));
  service.tick(700U);
  // 셋째 경계는 값이 없다(장치 끊김).
  fake.complete(200U, R"({"success":true,"data":{"point_list":[{"point_id":"dp_c1","data_list":[]}]},"meta":{"next_cursor":null}})");
  service.tick(800U);
  assert(body_has(fake, R"("from":"2026-11-13 23:00:00","to":"2026-11-14 00:00:00")"));
  fake.complete(200U, meter_row("dp_c1", "2026-11-13 23:58:00", R"("2600")"));
  service.tick(900U);
  assert(service.daily_status().state == FetchState::ready && service.daily_info().readings == 4U);
  const DailySeries& series = *service.daily();
  assert(series.from_history && series.count == 3U);
  KstSeconds day = 0;
  assert(parse_kst("2026-11-11 00:00:00", day) && series.days[0].date == day);
  assert(series.days[0].valid && series.days[0].value == 500.0);
  // 앞뒤 경계 중 하나라도 없으면 그날은 비운다.
  assert(!series.days[1].valid && !series.days[2].valid);
  assert(series.days[1].quality == ValueQuality::insufficient);

  // t 단위 누적형은 서버 일별 집계 대상이 아니라 처음부터 계수기 값으로 계산한다. 계수기 되돌림은 비운다.
  assert(service.request_daily(13U, 1U) && service.daily_info().from_history);
  service.tick(1000U);
  assert(std::string(fake.last().body) ==
         R"({"mode":"history","point_ids":["dp_t1"],"from":"2026-11-12 23:00:00","to":"2026-11-13 00:00:00","page_size":1})");
  fake.complete(200U, meter_row("dp_t1", "2026-11-12 23:59:00", R"("90")"));
  service.tick(1100U);
  fake.complete(200U, meter_row("dp_t1", "2026-11-13 23:59:00", R"("10")"));
  service.tick(1200U);
  assert(service.daily_status().state == FetchState::ready);
  assert(service.daily()->count == 1U && !service.daily()->days[0].valid);
  // 계산 중 오류는 일별 실패다.
  assert(service.request_daily(13U, 2U));
  service.tick(1300U);
  fake.complete(500U, R"({"success":false,"code":"INTERNAL_ERROR"})");
  service.tick(1400U);
  assert(service.daily_status().state == FetchState::failed);
  assert(service.daily_status().error == FetchError::server);
}

// 최소 구간 폭은 요청 정보에 남고 첫 page로 구간을 정할 때 쓴다.
void test_history_min_width() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);
  assert(service.request_history(0U, 86400U, 3600U));
  assert(service.history_info().min_width == 3600U);
  service.tick(400U);
  fake.complete(200U, history_page({"2026-11-14 09:59:00", "2026-11-14 09:58:00", "2026-11-14 09:57:00"},
                                   1.0, nullptr));
  service.tick(500U);
  assert(service.history_status().state == FetchState::ready);
  // 서버 시각이 정확히 10:00:00이라 11-13 10시부터 24구간이다.
  assert(service.history()->width() == 3600U && service.history()->bucket_count() == 24U);
  // 다른 slot 요청은 기본(자동 폭)이다.
  assert(service.request_history_slot(1U, 0U, 3600U));
  assert(service.history_info(1U).min_width == 0U);
}

void test_instant_series_and_raw_fallback() {
  FakeClient fake;
  GoDataService service(port(fake), network(fake));
  prepare(service, fake);
  assert(service.request_history(1U, 120U, 0U, HistorySource::prefer_series));
  service.tick(400U);
  assert(std::string_view(fake.last().url).ends_with("/data/series"));
  assert(std::string_view(fake.last().body).find(R"("bucket_seconds":60)") != std::string_view::npos);
  fake.complete(200U, R"({"success":true,"data":{"point_id":"dp_2","from":"2026-11-14 09:58:00",
    "to":"2026-11-14 10:00:00","origin":"2026-11-14 09:58:00","bucket_seconds":60,
    "buckets":[[2,"2","4","3"],null]}})");
  service.tick(500U);
  assert(service.history_status().state == FetchState::ready);
  assert(service.history_info().pages == 1U && service.history_info().rows == 2U);
  const auto& history = *service.history();
  assert(history.bucket(1U).count == 0U);
  assert(history.stats(false).min == 2.0 && history.stats(false).max == 4.0 &&
         history.stats(false).average == 3.0);

  assert(service.request_history(1U, 120U, 0U, HistorySource::prefer_series));
  service.tick(600U);
  fake.complete(503U, R"({"success":false,"code":"SERIES_UNAVAILABLE"})");
  service.tick(700U);
  assert(std::string_view(fake.last().url).ends_with("/data/query"));
  assert(std::strstr(fake.last().body, R"("from":"2026-11-14 09:58:00")") != nullptr);
  fake.complete(200U, history_page({"2026-11-14 09:58:30", "2026-11-14 09:58:10"}, 2.0, nullptr));
  service.tick(800U);
  assert(service.history_status().state == FetchState::ready && history.width() == 60U);
  assert(history.bucket(0U).count == 2U && history.bucket(1U).count == 0U);

  assert(service.request_history(1U, 120U, 0U, HistorySource::prefer_series));
  service.tick(900U);
  fake.complete(200U, R"({"success":true,"data":{"point_id":"wrong","from":"2026-11-14 09:58:00",
    "to":"2026-11-14 10:00:00","origin":"2026-11-14 09:58:00","bucket_seconds":60,
    "buckets":[null,null]}})");
  service.tick(950U);
  assert(service.history_status().state == FetchState::failed && !service.history_status().has_data);
}

}  // namespace

int main() {
  test_instant_series_and_raw_fallback();
  test_begin_and_configure();
  test_device_registration_before_api_key();
  test_firmware_check_for_both_boards();
  test_ota_install_order();
  test_sequence();
  test_errors();
  test_cancel_and_reconfigure();
  test_page_limit();
  test_slots();
  test_values();
  test_daily();
  test_daily_from_meter();
  test_history_min_width();
  return 0;
}
