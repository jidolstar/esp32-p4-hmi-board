#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "hmi/goapi/go_api_parser.hpp"
#include "hmi/goapi/go_api_types.hpp"
#include "hmi/goapi/history_aggregator.hpp"
#include "hmi/http/https_client_port.hpp"

namespace hmi::goapi {

inline constexpr std::size_t kBaseUrlCapacity = 128U;
inline constexpr std::size_t kApiKeyCapacity = 96U;
// 1000행 history page는 약 52 KiB, 사이트 134개 목록은 약 33 KiB다(2026-11-13 관찰).
inline constexpr std::size_t kDefaultResponseCapacity = 128U * 1024U;
inline constexpr std::uint16_t kHistoryPageSize = 1000U;
// 한 이력 조회에서 따라가는 page 상한이다. 1분 간격 7일(약 11 page)을 담는다.
inline constexpr std::uint16_t kMaxHistoryPages = 16U;
// 동시에 보관하는 이력 결과(slot) 수다. 비교 그래프가 포인트 3개를 겹친다. slot 0은 상세 화면이 쓴다.
inline constexpr std::size_t kHistorySlots = 3U;
// 화면이 한 번에 요청하는 하루 집계 포인트 수 상한이다(포인트 카드 9개 + 비교·상세 여유).
inline constexpr std::size_t kMaxValueQueue = 32U;

/** page가 넘기는 접속 설정이다. 문자열은 `configure` 동안만 유효하면 된다. */
struct ServiceConfig {
  // 예: `https://go.polylink.co.kr/api/external/v1` (끝의 `/`는 무시한다)
  const char* base_url = nullptr;
  const char* api_key = nullptr;
};

enum class FetchState : std::uint8_t { idle, waiting_network, loading, ready, failed };

enum class FetchError : std::uint8_t {
  none,
  // 저장소 할당 실패나 port 없음
  unavailable,
  not_configured,
  network,
  tls,
  timeout,
  too_large,
  // HTTP 401·403
  unauthorized,
  // HTTP 404
  not_found,
  // HTTP 422
  invalid_query,
  // HTTP 5xx
  server,
  // 그 밖의 HTTP 상태
  http,
  malformed,
  api_error,
  // 서버 시각을 아직 모른다(사이트 목록에 `generated_at`이 없음).
  no_server_time,
  internal,
};

/** 한 종류 조회의 상태다. 비밀 값은 담지 않는다. */
struct FetchStatus {
  FetchState state = FetchState::idle;
  FetchError error = FetchError::none;
  std::uint16_t http_status = 0U;
  // 오류 응답의 `code`(예: `INVALID_QUERY`)다.
  char code[kErrorCodeCapacity]{};
  // 상태나 자료가 바뀔 때마다 1씩 늘어난다.
  std::uint32_t revision = 0U;
  // 성공한 적이 있으면 마지막 성공의 host 시각(ms)이다.
  bool has_data = false;
  std::uint32_t completed_ms = 0U;
};

/** 현재 이력 조회 대상과 진행이다. */
struct HistoryInfo {
  // catalog 포인트 index다. 대상이 없으면 `kMaxPoints`다.
  std::uint16_t point = static_cast<std::uint16_t>(kMaxPoints);
  std::uint32_t range_seconds = 0U;
  std::uint16_t pages = 0U;
  std::uint32_t rows = 0U;
  std::uint32_t skipped = 0U;
  // page 상한 때문에 오래된 행을 다 받지 못했다.
  bool truncated = false;
  // 요청한 최소 구간 폭(초)이다. 0이면 집계기가 기간과 수신 간격으로 정한다.
  std::uint32_t min_width = 0U;
};

enum class HistorySource { raw, prefer_series };

/** 현재 일별 사용량 조회 대상과 진행이다. */
struct DailyInfo {
  // catalog 포인트 index다. 대상이 없으면 `kMaxPoints`다.
  std::uint16_t point = static_cast<std::uint16_t>(kMaxPoints);
  std::uint16_t days = 0U;
  // 서버 일별 집계 대신 자정 계수기 값으로 계산하는 중이거나 계산했다.
  bool from_history = false;
  // 계수기 값 계산에서 받은 경계 수다. 전체는 `days + 1`이다.
  std::uint16_t readings = 0U;
};

/**
 * eWave GO 외부 데이터 API에서 사이트 목록, 최신값, 포인트 이력을 받아 보관하는 service다.
 *
 * host가 소유하고 UI loop에서 `tick`을 부른다. 화면은 `configure`와 `request_*`로 조회를 요청하고
 * 상태·자료를 읽기만 한다. HTTPS 요청은 한 번에 한 건이며 사이트 목록 → 최신값 → 이력 순서로
 * 처리한다. 집계 API(`/data/value`)의 하루 집계(오늘·어제 사용량, 오늘 최소·최대)와 일별 사용량은
 * 최신값 다음, 시간대 이력 앞에 받는다. 이력은 slot 3개에 따로 보관하며 대기 중인 slot을 번호 순서로 받는다. 최신값과 이력은
 * 사이트 목록이 있어야 하므로 없으면 먼저 목록을 받는다. 이력 기간은
 * 사이트 목록의 서버 시각(`generated_at`, KST)과 host 단조 시각으로 정한다.
 *
 * 큰 저장소(목록 약 51 KiB, 최신값 6 KiB, 이력 집계 slot당 13 KiB, 응답 buffer)는 `begin`에서 한 번
 * heap에 잡는다(HMI에서는 PSRAM). 자료는 화면을 떠나도 남는다. API 키는 내부 요청에만 쓰고
 * 상태로 내보내지 않는다. 동시 접근 보호는 하지 않는다.
 */
class GoDataService {
 public:
  GoDataService(const http::HttpsClientPort& client, const http::NetworkPort& network) noexcept;
  ~GoDataService();
  GoDataService(const GoDataService&) = delete;
  GoDataService& operator=(const GoDataService&) = delete;

  // 실패하면 false이고 이후 모든 조회는 `unavailable`이다. 두 번째 호출은 아무것도 하지 않는다.
  bool begin(std::size_t response_capacity = kDefaultResponseCapacity) noexcept;
  /**
   * 접속 설정을 적용한다. 같은 설정이면 자료를 유지한다. 바뀌면 진행 중 요청을 취소하고 자료를
   * 지운다. 주소나 키가 비었거나 너무 길면 false이고 설정 없음으로 둔다.
   */
  bool configure(const ServiceConfig& config) noexcept;
  void tick(std::uint32_t now_ms) noexcept;
  // 진행 중 요청을 취소한다. 앱 종료 전에 부른다.
  void shutdown() noexcept;

  void request_catalog() noexcept;
  /** 기기 등록 조회를 준비한다. 유효한 마지막 시리얼을 받으면 네트워크 오류가 나도 유지한다. */
  bool configure_registration(const char* url, const char* board, const char* hardware_id,
                              const char* cached_serial) noexcept;
  void request_registration() noexcept;
  [[nodiscard]] const char* device_serial() const noexcept;
  /** 등록에 사용한 기기 정보로 게시 버전을 확인한다. 데이터 API 키는 사용하지 않는다. */
  bool configure_firmware_check(const char* url, const char* version) noexcept;
  bool request_firmware_check() noexcept;
  [[nodiscard]] const FetchStatus& firmware_status() const noexcept { return firmware_status_; }
  [[nodiscard]] const FirmwareReleaseCheck& firmware_release() const noexcept { return firmware_release_; }
  bool firmware_install_request(OtaInstallRequest& request) const noexcept;
  /** 설치 전 현재 데이터 요청을 정리하고 공유 TLS 자원을 비울 때까지 기다린다. */
  void pause_for_ota(bool paused) noexcept;
  [[nodiscard]] bool ota_network_idle() const noexcept { return active_ == Job::none; }
  /** 키 없이 사이트 경로의 HTTPS 응답을 확인한다. 응답은 조회 자료에 반영하지 않는다. */
  void request_reachability(const char* base_url) noexcept;
  /** 새 네트워크에서 사이트와 최신값을 다시 확인하기 전까지 기존 조회 성공을 무효화한다. */
  void revalidate_connection() noexcept;
  /**
   * 최신값을 받는다. 사이트 목록이 없으면 목록부터 받는다. 목록이 이미 실패한 상태면 같은 이유로
   * 바로 실패하며, 다시 시도하려면 `request_catalog`를 함께 부른다.
   */
  void request_latest() noexcept;
  /**
   * `point`의 최근 `range_seconds` 이력을 slot 0에 받는다. `request_history_slot(0, ...)`과 같다.
   */
  bool request_history(std::size_t point, std::uint32_t range_seconds,
                       std::uint32_t min_width = 0U, HistorySource source = HistorySource::raw) noexcept {
    return request_history_slot(0U, point, range_seconds, min_width, source);
  }
  /**
   * `point`의 최근 `range_seconds` 이력을 `slot`에 받는다. 같은 slot의 진행 중 조회는 취소하고
   * 바꾸며 다른 slot은 그대로 둔다. `min_width`(초)보다 좁은 구간은 쓰지 않는다(0이면 자동).
   * slot·포인트 index가 범위 밖이거나 기간이 0이면 false다.
   */
  bool request_history_slot(std::size_t slot, std::size_t point, std::uint32_t range_seconds,
                            std::uint32_t min_width = 0U, HistorySource source = HistorySource::raw) noexcept;
  // 모든 slot의 진행 중·대기 이력 조회를 취소한다. 받은 결과는 남는다.
  void cancel_history() noexcept;
  /**
   * `points`(catalog index)의 하루 집계를 받는다. 누적형은 오늘·어제 사용량(`usage`), 순간형은 오늘
   * 최소·최대(`extrema`)이며 종류별로 10개씩 나눠 차례로 요청한다. 기다리던 이전 목록은 이것으로
   * 바꾸고 진행 중인 요청은 끝까지 받는다. 종류를 모르거나 범위 밖이거나 중복인 포인트는 건너뛰며
   * `kMaxValueQueue`개까지만 받는다. 받을 포인트가 없으면 false다.
   */
  bool request_values(const std::uint16_t* points, std::size_t count) noexcept;
  // 배경 요약 요청만 중단한다. 이미 받은 값과 다른 조회의 상태는 유지한다.
  void cancel_values() noexcept;
  /**
   * 누적형 `point`의 어제까지 `days`일(1~`kMaxDailyDays`) 일별 사용량을 받는다. L 단위는 서버 일별 집계
   * (`daily_water`)를 먼저 받고, 값 있는 날이 하나도 없으면(예: `insufficient`) 날마다 자정 직전 1시간의
   * 마지막 계수기 값 1행을 history로 받아 차로 계산한다. 그 밖 단위(t 등)는 처음부터 계수기 값으로
   * 계산한다(`days + 1`회 요청). 진행 중 일별 조회는 취소하고 바꾼다. 조건에 맞지 않으면 false다.
   */
  bool request_daily(std::size_t point, std::uint16_t days) noexcept;
  // 대기 중인 일별 조회와 실행 중인 요청을 취소한다.
  void cancel_daily() noexcept;

  [[nodiscard]] bool available() const noexcept { return storage_ != nullptr; }
  [[nodiscard]] bool configured() const noexcept { return configured_; }
  [[nodiscard]] bool connection_verified() const noexcept { return connection_verified_; }
  [[nodiscard]] const FetchStatus& reachability_status() const noexcept { return reachability_status_; }
  // 저장소가 없으면 nullptr이다.
  [[nodiscard]] const Catalog* catalog() const noexcept;
  [[nodiscard]] const Readings* readings() const noexcept;
  [[nodiscard]] const DailyValueTable* values() const noexcept;
  [[nodiscard]] const DailySeries* daily() const noexcept;
  // slot이 범위 밖이면 nullptr이다.
  [[nodiscard]] const HistoryAggregator* history(std::size_t slot = 0U) const noexcept;
  [[nodiscard]] const FetchStatus& catalog_status() const noexcept { return catalog_status_; }
  [[nodiscard]] const FetchStatus& latest_status() const noexcept { return latest_status_; }
  // 마지막 최신값 응답을 받은 서버 기준 시각. 시각을 알 수 없으면 0이다.
  [[nodiscard]] KstSeconds latest_completed_at() const noexcept { return latest_completed_at_; }
  // 사이트 목록 또는 최신값 요청이 대기 중이거나 실행 중이면 true다.
  [[nodiscard]] bool readings_pending() const noexcept {
    return pending_catalog_ || pending_latest_ || active_ == Job::catalog || active_ == Job::latest;
  }
  // 대기와 실행은 loading, 모든 묶음의 응답을 받은 뒤 ready다.
  [[nodiscard]] const FetchStatus& values_status() const noexcept { return values_status_; }
  [[nodiscard]] const FetchStatus& daily_status() const noexcept { return daily_status_; }
  [[nodiscard]] bool daily_pending() const noexcept { return pending_daily_ || (active_ == Job::daily && !discard_active_); }
  [[nodiscard]] const DailyInfo& daily_info() const noexcept { return daily_info_; }
  // slot이 범위 밖이면 비어 있는 상태·대상 없음이다.
  [[nodiscard]] const FetchStatus& history_status(std::size_t slot = 0U) const noexcept;
  [[nodiscard]] bool history_pending(std::size_t slot = 0U) const noexcept {
    return slot < kHistorySlots && (pending_history_[slot] ||
        (active_ == Job::history && active_slot_ == slot && !discard_active_));
  }
  [[nodiscard]] const HistoryInfo& history_info(std::size_t slot = 0U) const noexcept;
  // 마지막 `tick` 시각 기준으로 추정한 서버 시각이다. 모르면 false다.
  bool server_now(KstSeconds& value) const noexcept;
  // 마지막 `tick`의 host 단조 시각(ms)이다. 화면은 이 값으로 자기 요청 시각을 기록한다.
  [[nodiscard]] std::uint32_t now_ms() const noexcept { return current_ms_; }
  // `since_ms`(host 단조 시각)부터 마지막 `tick`까지 지난 ms다. wraparound에 안전하다.
  [[nodiscard]] std::uint32_t elapsed_ms(std::uint32_t since_ms) const noexcept {
    return current_ms_ - since_ms;
  }

 private:
  enum class Job : std::uint8_t { none, reachability, registration, firmware, catalog, latest, values, daily, history };
  struct Storage;

  void start_next() noexcept;
  bool start_job(Job job) noexcept;
  // 요청을 만들어 시작한다. 성공하면 `none`, 아니면 실패 이유다.
  FetchError prepare_and_start(Job job) noexcept;
  void finish(Job job, const http::Result& result) noexcept;
  void finish_catalog(std::size_t bytes) noexcept;
  void finish_latest(std::size_t bytes) noexcept;
  void finish_history(std::size_t bytes) noexcept;
  void finish_values(std::size_t bytes) noexcept;
  void finish_daily(std::size_t bytes) noexcept;
  // 대기 목록 앞 포인트와 같은 종류를 최대 10개 골라 `value_batch_`에 쓴다. 없으면 0이다.
  std::size_t select_value_batch() noexcept;
  void clear_values() noexcept;
  void set_state(FetchStatus& status, FetchState state, FetchError error) noexcept;
  void fail_pending(FetchError error) noexcept;
  void clear_data() noexcept;
  void reset_history(std::size_t slot) noexcept;
  // 대기 중인 첫 이력 slot이다. 없으면 `kHistorySlots`다.
  [[nodiscard]] std::size_t pending_history_slot() const noexcept;
  FetchStatus& status_for(Job job) noexcept;
  static void observe_row(void* context, const HistoryRow& row) noexcept;
  static void add_row(void* context, const HistoryRow& row) noexcept;
  static void first_reading(void* context, const HistoryRow& row) noexcept;

  http::HttpsClientPort client_{};
  http::NetworkPort network_{};
  std::unique_ptr<Storage> storage_;
  std::unique_ptr<std::uint8_t[]> response_;
  std::size_t response_capacity_ = 0U;
  std::uint32_t current_ms_ = 0U;
  bool configured_ = false;
  bool connection_verified_ = false;
  Job active_ = Job::none;
  // 취소했거나 대상이 바뀐 요청이다. 끝나면 결과를 버린다.
  bool discard_active_ = false;
  bool pending_reachability_ = false;
  bool pending_registration_ = false;
  bool pending_firmware_ = false;
  bool ota_paused_ = false;
  bool pending_catalog_ = false;
  bool pending_latest_ = false;
  std::array<bool, kHistorySlots> pending_history_{};
  bool pending_daily_ = false;
  // 일별 사용량을 자정 계수기 값으로 계산하는 단계다. 첫 날 00:00(첫 경계)과 다음 경계 번호다.
  bool daily_meter_ = false;
  KstSeconds daily_start_ = 0;
  std::uint16_t daily_meter_index_ = 0U;
  // 하루 집계 대기 목록(catalog index)과 진행 중 묶음이다.
  std::array<std::uint16_t, kMaxValueQueue> value_queue_{};
  std::size_t value_queue_count_ = 0U;
  std::array<std::uint16_t, kMaxValuePoints> value_batch_{};
  std::size_t value_batch_count_ = 0U;
  bool value_batch_usage_ = false;
  // `active_`가 history일 때 받는 slot이다.
  std::size_t active_slot_ = 0U;
  bool has_server_time_ = false;
  KstSeconds server_base_ = 0;
  std::uint32_t server_base_ms_ = 0U;
  FetchStatus catalog_status_{};
  FetchStatus reachability_status_{};
  FetchStatus registration_status_{};
  FetchStatus firmware_status_{};
  FirmwareReleaseCheck firmware_release_{};
  FetchStatus latest_status_{};
  KstSeconds latest_completed_at_ = 0;
  FetchStatus values_status_{};
  FetchStatus daily_status_{};
  DailyInfo daily_info_{};
  std::array<FetchStatus, kHistorySlots> history_status_{};
  std::array<HistoryInfo, kHistorySlots> history_info_{};
};

}  // namespace hmi::goapi
