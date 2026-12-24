#include "hmi/goapi/go_data_service.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <new>
#include <string_view>

namespace hmi::goapi {
namespace {

// 외부 그래프 API의 한 요청 최대 기간이다.
constexpr std::uint32_t kMaxInstantSeriesRangeSeconds = 7U * 86400U;
constexpr std::uint32_t kRegistrationTimeoutMs = 5000U;
constexpr std::size_t kHardwareIdLength = 12U;

bool copy_text(char* output, std::size_t capacity, const char* text) noexcept {
  const std::size_t length = text == nullptr ? 0U : std::strlen(text);
  if (length == 0U || length + 1U > capacity) {
    return false;
  }
  std::memcpy(output, text, length + 1U);
  return true;
}

void add_header(http::Request& request, const char* name, const char* value) noexcept {
  if (request.header_count >= http::kMaxHeaders) {
    return;
  }
  http::Header& header = request.headers[request.header_count++];
  std::snprintf(header.name, sizeof(header.name), "%s", name);
  std::snprintf(header.value, sizeof(header.value), "%s", value);
}

FetchError error_for_http(std::uint16_t status) noexcept {
  if (status == 401U || status == 403U) {
    return FetchError::unauthorized;
  }
  if (status == 404U) {
    return FetchError::not_found;
  }
  if (status == 422U) {
    return FetchError::invalid_query;
  }
  if (status >= 500U) {
    return FetchError::server;
  }
  return FetchError::http;
}

FetchError error_for_transport(http::Error error) noexcept {
  switch (error) {
    case http::Error::network:
      return FetchError::network;
    case http::Error::tls:
      return FetchError::tls;
    case http::Error::timeout:
      return FetchError::timeout;
    case http::Error::too_large:
      return FetchError::too_large;
    default:
      return FetchError::internal;
  }
}

}  // namespace

/** 이력 slot 하나의 큰 저장소다. */
struct HistorySlotStorage {
  HistoryAggregator aggregator{};
  // 이력 대상 포인트 id다. 사이트 목록을 다시 받아 index가 바뀌어도 이것으로 다시 찾는다.
  char point_id[kIdCapacity]{};
  char cursor[kCursorCapacity]{};
  bool request_series = false;
};

/** heap에 한 번 잡는 큰 저장소다. */
struct GoDataService::Storage {
  Catalog catalog{};
  Readings readings{};
  std::array<HistorySlotStorage, kHistorySlots> slots{};
  DailyValueTable values{};
  DailySeries daily{};
  // 일별 사용량 대상 포인트 id다. 목록을 다시 받으면 이것으로 다시 찾는다.
  char daily_point_id[kIdCapacity]{};
  // 자정 경계마다의 마지막 계수기 값이다(`days + 1`개).
  std::array<double, kMaxDailyDays + 1U> meter{};
  std::array<bool, kMaxDailyDays + 1U> meter_valid{};
  http::Request request{};
  char base_url[kBaseUrlCapacity]{};
  char reachability_url[kBaseUrlCapacity]{};
  char api_key[kApiKeyCapacity]{};
  char registration_url[kBaseUrlCapacity]{};
  char firmware_url[kBaseUrlCapacity]{};
  char firmware_version[kFirmwareVersionCapacity]{};
  char registration_board[16]{};
  char hardware_id[kHardwareIdLength + 1U]{};
  char device_serial[kDeviceSerialCapacity]{};
};

GoDataService::GoDataService(const http::HttpsClientPort& client,
                             const http::NetworkPort& network) noexcept
    : client_(client), network_(network) {}

GoDataService::~GoDataService() { shutdown(); }

bool GoDataService::begin(std::size_t response_capacity) noexcept {
  if (storage_ != nullptr) {
    return true;
  }
  if (!client_.valid() || response_capacity == 0U) {
    return false;
  }
  std::unique_ptr<Storage> storage(new (std::nothrow) Storage());
  std::unique_ptr<std::uint8_t[]> response(new (std::nothrow) std::uint8_t[response_capacity]);
  if (storage == nullptr || response == nullptr) {
    return false;
  }
  storage_ = std::move(storage);
  response_ = std::move(response);
  response_capacity_ = response_capacity;
  return true;
}

bool GoDataService::configure(const ServiceConfig& config) noexcept {
  if (storage_ == nullptr) {
    return false;
  }
  char base_url[kBaseUrlCapacity]{};
  char api_key[kApiKeyCapacity]{};
  const bool valid = copy_text(base_url, sizeof(base_url), config.base_url) &&
                     copy_text(api_key, sizeof(api_key), config.api_key);
  if (valid) {
    // 끝의 `/`는 경로를 붙일 때 겹치지 않게 지운다.
    std::size_t length = std::strlen(base_url);
    while (length > 0U && base_url[length - 1U] == '/') {
      base_url[--length] = '\0';
    }
  }
  if (valid && configured_ && std::strcmp(base_url, storage_->base_url) == 0 &&
      std::strcmp(api_key, storage_->api_key) == 0) {
    return true;
  }
  if (active_ != Job::none && active_ != Job::registration && active_ != Job::firmware) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  clear_data();
  std::memcpy(storage_->base_url, base_url, sizeof(base_url));
  std::memcpy(storage_->api_key, api_key, sizeof(api_key));
  configured_ = valid && base_url[0] != '\0';
  return configured_;
}

bool GoDataService::configure_registration(const char* url, const char* board, const char* hardware_id,
                                           const char* cached_serial) noexcept {
  if (!storage_ || !url || !board || !hardware_id || std::strlen(hardware_id) != kHardwareIdLength ||
      std::strncmp(url, "https://", 8U) != 0) return false;
  for (char ch : std::string_view(hardware_id)) {
    if (!(ch >= '0' && ch <= '9') && !(ch >= 'a' && ch <= 'f')) return false;
  }
  for (char ch : std::string_view(board)) {
    if (!(ch >= '0' && ch <= '9') && !(ch >= 'a' && ch <= 'z') && ch != '-') return false;
  }
  if (!copy_text(storage_->registration_board, sizeof(storage_->registration_board), board) ||
      !copy_text(storage_->registration_url, sizeof(storage_->registration_url), url)) return false;
  copy_text(storage_->hardware_id, sizeof(storage_->hardware_id), hardware_id);
  if (cached_serial && valid_device_serial(cached_serial)) {
    copy_text(storage_->device_serial, sizeof(storage_->device_serial), cached_serial);
  }
  return true;
}

void GoDataService::request_registration() noexcept {
  if (storage_ && storage_->registration_url[0] && active_ != Job::registration) pending_registration_ = true;
}

const char* GoDataService::device_serial() const noexcept {
  return storage_ ? storage_->device_serial : "";
}

bool GoDataService::configure_firmware_check(const char* url, const char* version) noexcept {
  return storage_ && storage_->registration_url[0] && url && version &&
      std::strncmp(url, "https://", 8U) == 0 && valid_firmware_version(version) &&
      copy_text(storage_->firmware_url, sizeof(storage_->firmware_url), url) &&
      copy_text(storage_->firmware_version, sizeof(storage_->firmware_version), version);
}

bool GoDataService::request_firmware_check() noexcept {
  if (!storage_ || !storage_->firmware_url[0] || !storage_->device_serial[0]) return false;
  if (active_ == Job::firmware || pending_firmware_) return true;
  pending_firmware_ = true;
  set_state(firmware_status_, FetchState::loading, FetchError::none);
  return true;
}

bool GoDataService::firmware_install_request(OtaInstallRequest& request) const noexcept {
  if (!storage_ || !storage_->device_serial[0] || firmware_status_.state != FetchState::ready ||
      firmware_release_.availability != FirmwareAvailability::update_available) return false;
  const std::string_view endpoint(storage_->firmware_url);
  const auto slash = endpoint.find('/', sizeof("https://") - 1);
  if (slash == std::string_view::npos || slash == sizeof("https://") - 1) return false;
  const auto url = std::snprintf(request.url, sizeof(request.url), "%.*s%s",
      static_cast<int>(slash), endpoint.data(), firmware_release_.path);
  const auto body = std::snprintf(request.body, sizeof(request.body),
      "{\"board\":\"%s\",\"hardware_id\":\"%s\",\"serial\":\"%s\"}",
      storage_->registration_board, storage_->hardware_id, storage_->device_serial);
  const auto marker = std::snprintf(request.image_marker, sizeof(request.image_marker), "HMI_RELEASE|go|%s|%s|",
      firmware_release_.version, storage_->registration_board);
  request.size = firmware_release_.size;
  request.sha256 = firmware_release_.sha256;
  return url > 0 && static_cast<std::size_t>(url) < sizeof(request.url) &&
      body > 0 && static_cast<std::size_t>(body) < sizeof(request.body) &&
      marker > 0 && static_cast<std::size_t>(marker) < sizeof(request.image_marker);
}

void GoDataService::pause_for_ota(bool paused) noexcept {
  ota_paused_ = paused;
  if (!paused || active_ == Job::none) return;
  auto& status = status_for(active_);
  set_state(status, FetchState::idle, FetchError::none);
  shutdown();
}

void GoDataService::clear_data() noexcept {
  connection_verified_ = false;
  pending_reachability_ = false;
  reachability_status_ = FetchStatus{};
  storage_->catalog.clear();
  storage_->readings = Readings{};
  for (HistorySlotStorage& slot : storage_->slots) {
    slot.aggregator.clear();
    slot.cursor[0] = '\0';
    slot.point_id[0] = '\0';
  }
  pending_catalog_ = false;
  pending_latest_ = false;
  pending_history_.fill(false);
  clear_values();
  pending_daily_ = false;
  storage_->daily = DailySeries{};
  storage_->daily_point_id[0] = '\0';
  daily_info_ = DailyInfo{};
  const std::uint32_t daily_revision = daily_status_.revision + 1U;
  daily_status_ = FetchStatus{};
  daily_status_.revision = daily_revision;
  has_server_time_ = false;
  const std::uint32_t catalog_revision = catalog_status_.revision + 1U;
  const std::uint32_t latest_revision = latest_status_.revision + 1U;
  catalog_status_ = FetchStatus{};
  latest_status_ = FetchStatus{};
  latest_completed_at_ = 0;
  catalog_status_.revision = catalog_revision;
  latest_status_.revision = latest_revision;
  for (std::size_t slot = 0U; slot < kHistorySlots; ++slot) {
    const std::uint32_t history_revision = history_status_[slot].revision + 1U;
    history_status_[slot] = FetchStatus{};
    history_status_[slot].revision = history_revision;
    history_info_[slot] = HistoryInfo{};
  }
}

void GoDataService::shutdown() noexcept {
  if (active_ != Job::none && client_.cancel != nullptr) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
}

const Catalog* GoDataService::catalog() const noexcept {
  return storage_ == nullptr ? nullptr : &storage_->catalog;
}

const Readings* GoDataService::readings() const noexcept {
  return storage_ == nullptr ? nullptr : &storage_->readings;
}

const HistoryAggregator* GoDataService::history(std::size_t slot) const noexcept {
  return storage_ == nullptr || slot >= kHistorySlots ? nullptr
                                                       : &storage_->slots[slot].aggregator;
}

const DailyValueTable* GoDataService::values() const noexcept {
  return storage_ == nullptr ? nullptr : &storage_->values;
}

const DailySeries* GoDataService::daily() const noexcept {
  return storage_ == nullptr ? nullptr : &storage_->daily;
}

void GoDataService::clear_values() noexcept {
  storage_->values = DailyValueTable{};
  value_queue_count_ = 0U;
  value_batch_count_ = 0U;
  const std::uint32_t revision = values_status_.revision + 1U;
  values_status_ = FetchStatus{};
  values_status_.revision = revision;
}

bool GoDataService::request_values(const std::uint16_t* points, std::size_t count) noexcept {
  if (storage_ == nullptr) {
    set_state(values_status_, FetchState::failed, FetchError::unavailable);
    return false;
  }
  const Catalog& catalog = storage_->catalog;
  decltype(value_queue_) queue{};
  std::size_t queued_count = 0U;
  for (std::size_t index = 0U; points != nullptr && index < count; ++index) {
    const std::uint16_t point = points[index];
    if (point >= catalog.point_count || catalog.points[point].kind == PointKind::unknown) {
      continue;
    }
    bool duplicate = false;
    for (std::size_t queued = 0U; queued < queued_count; ++queued) {
      duplicate = duplicate || queue[queued] == point;
    }
    if (!duplicate && queued_count < queue.size()) {
      queue[queued_count++] = point;
    }
  }
  if (queued_count == 0U) return false;
  value_queue_ = queue;
  value_queue_count_ = queued_count;
  set_state(values_status_, FetchState::loading, FetchError::none);
  return true;
}

void GoDataService::cancel_values() noexcept {
  value_queue_count_ = 0U;
  if (active_ == Job::values && !discard_active_) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  if (values_status_.state == FetchState::loading || values_status_.state == FetchState::waiting_network) {
    set_state(values_status_, values_status_.has_data ? FetchState::ready : FetchState::idle, FetchError::none);
  }
}

std::size_t GoDataService::select_value_batch() noexcept {
  value_batch_count_ = 0U;
  if (value_queue_count_ == 0U) {
    return 0U;
  }
  const Catalog& catalog = storage_->catalog;
  value_batch_usage_ = catalog.points[value_queue_[0]].kind == PointKind::cumulative;
  for (std::size_t index = 0U;
       index < value_queue_count_ && value_batch_count_ < value_batch_.size(); ++index) {
    const bool cumulative = catalog.points[value_queue_[index]].kind == PointKind::cumulative;
    if (cumulative == value_batch_usage_) {
      value_batch_[value_batch_count_++] = value_queue_[index];
    }
  }
  return value_batch_count_;
}

bool GoDataService::request_daily(std::size_t point, std::uint16_t days) noexcept {
  if (storage_ == nullptr) {
    set_state(daily_status_, FetchState::failed, FetchError::unavailable);
    return false;
  }
  const Catalog& catalog = storage_->catalog;
  if (point >= catalog.point_count || days == 0U || days > kMaxDailyDays ||
      catalog.points[point].kind != PointKind::cumulative) {
    return false;
  }
  if (active_ == Job::daily) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  std::memcpy(storage_->daily_point_id, catalog.points[point].id,
              sizeof(storage_->daily_point_id));
  daily_info_.point = static_cast<std::uint16_t>(point);
  daily_info_.days = days;
  // 서버는 일별 집계를 L 단위 누적형만 계산한다(그 밖은 422). 그 밖은 계수기 값으로 계산한다.
  daily_meter_ = std::strcmp(catalog.points[point].unit, "L") != 0;
  daily_meter_index_ = 0U;
  daily_info_.from_history = daily_meter_;
  daily_info_.readings = 0U;
  storage_->meter_valid.fill(false);
  storage_->daily = DailySeries{};
  daily_status_.has_data = false;
  ++daily_status_.revision;
  pending_daily_ = true;
  return true;
}

void GoDataService::cancel_daily() noexcept {
  if (active_ == Job::daily) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  pending_daily_ = false;
  if (daily_status_.state == FetchState::loading || daily_status_.state == FetchState::waiting_network)
    set_state(daily_status_, FetchState::idle, FetchError::none);
}

const FetchStatus& GoDataService::history_status(std::size_t slot) const noexcept {
  static const FetchStatus kNone{};
  return slot < kHistorySlots ? history_status_[slot] : kNone;
}

const HistoryInfo& GoDataService::history_info(std::size_t slot) const noexcept {
  static const HistoryInfo kNone{};
  return slot < kHistorySlots ? history_info_[slot] : kNone;
}

bool GoDataService::server_now(KstSeconds& value) const noexcept {
  if (!has_server_time_) {
    return false;
  }
  value = server_base_ + static_cast<KstSeconds>((current_ms_ - server_base_ms_) / 1000U);
  return true;
}

FetchStatus& GoDataService::status_for(Job job) noexcept {
  if (job == Job::registration) return registration_status_;
  if (job == Job::firmware) return firmware_status_;
  if (job == Job::reachability) return reachability_status_;
  if (job == Job::latest) {
    return latest_status_;
  }
  if (job == Job::history) {
    return history_status_[active_slot_];
  }
  if (job == Job::values) {
    return values_status_;
  }
  if (job == Job::daily) {
    return daily_status_;
  }
  return catalog_status_;
}

void GoDataService::set_state(FetchStatus& status, FetchState state, FetchError error) noexcept {
  if (state == FetchState::failed && (&status == &catalog_status_ || &status == &latest_status_))
    connection_verified_ = false;
  if (status.state == state && status.error == error) {
    return;
  }
  status.state = state;
  status.error = error;
  if (error == FetchError::none) {
    status.http_status = 0U;
    status.code[0] = '\0';
  }
  ++status.revision;
}

void GoDataService::request_reachability(const char* base_url) noexcept {
  if (configured_ || pending_reachability_ || active_ == Job::reachability) return;
  if (!storage_ || !copy_text(storage_->reachability_url, sizeof(storage_->reachability_url), base_url)) {
    set_state(reachability_status_, FetchState::failed, FetchError::unavailable);
    return;
  }
  pending_reachability_ = true;
  set_state(reachability_status_, FetchState::loading, FetchError::none);
}

void GoDataService::revalidate_connection() noexcept {
  if (!configured_) return;
  connection_verified_ = false;
  set_state(catalog_status_, FetchState::idle, FetchError::none);
  set_state(latest_status_, FetchState::idle, FetchError::none);
  if (active_ == Job::catalog || active_ == Job::latest) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  request_catalog();
  request_latest();
}

void GoDataService::request_catalog() noexcept {
  if (storage_ == nullptr) {
    set_state(catalog_status_, FetchState::failed, FetchError::unavailable);
    return;
  }
  pending_catalog_ = true;
}

void GoDataService::request_latest() noexcept {
  if (storage_ == nullptr) {
    set_state(latest_status_, FetchState::failed, FetchError::unavailable);
    return;
  }
  pending_latest_ = true;
}

void GoDataService::reset_history(std::size_t slot) noexcept {
  storage_->slots[slot].aggregator.clear();
  storage_->slots[slot].cursor[0] = '\0';
  HistoryInfo& info = history_info_[slot];
  info.pages = 0U;
  info.rows = 0U;
  info.skipped = 0U;
  info.truncated = false;
}

std::size_t GoDataService::pending_history_slot() const noexcept {
  for (std::size_t slot = 0U; slot < kHistorySlots; ++slot) {
    if (pending_history_[slot]) {
      return slot;
    }
  }
  return kHistorySlots;
}

bool GoDataService::request_history_slot(std::size_t slot, std::size_t point,
                                         std::uint32_t range_seconds,
                                         std::uint32_t min_width, HistorySource source) noexcept {
  if (slot >= kHistorySlots) {
    return false;
  }
  if (storage_ == nullptr) {
    set_state(history_status_[slot], FetchState::failed, FetchError::unavailable);
    return false;
  }
  if (point >= storage_->catalog.point_count || range_seconds == 0U) {
    return false;
  }
  if (active_ == Job::history && active_slot_ == slot) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  std::memcpy(storage_->slots[slot].point_id, storage_->catalog.points[point].id,
              sizeof(storage_->slots[slot].point_id));
  history_info_[slot] = HistoryInfo{};
  history_info_[slot].point = static_cast<std::uint16_t>(point);
  history_info_[slot].range_seconds = range_seconds;
  history_info_[slot].min_width = min_width;
  reset_history(slot);
  storage_->slots[slot].request_series = source == HistorySource::prefer_series &&
      storage_->catalog.points[point].kind == PointKind::instant && range_seconds <= kMaxInstantSeriesRangeSeconds;
  history_status_[slot].has_data = false;
  ++history_status_[slot].revision;
  pending_history_[slot] = true;
  return true;
}

void GoDataService::cancel_history() noexcept {
  if (storage_ == nullptr) {
    return;
  }
  if (active_ == Job::history) {
    client_.cancel(client_.context);
    discard_active_ = true;
  }
  pending_history_.fill(false);
  for (FetchStatus& status : history_status_) {
    if (status.state == FetchState::loading || status.state == FetchState::waiting_network) {
      set_state(status, FetchState::idle, FetchError::none);
    }
  }
}

void GoDataService::tick(std::uint32_t now_ms) noexcept {
  current_ms_ = now_ms;
  if (storage_ == nullptr) {
    return;
  }
  if (active_ != Job::none) {
    const http::Result result = client_.poll(client_.context);
    if (result.state == http::State::running) {
      return;
    }
    const Job job = active_;
    active_ = Job::none;
    if (discard_active_) {
      discard_active_ = false;
    } else {
      finish(job, result);
    }
  }
  if (!ota_paused_) start_next();
}

void GoDataService::fail_pending(FetchError error) noexcept {
  if (pending_catalog_) {
    set_state(catalog_status_, FetchState::failed, error);
  }
  if (pending_latest_) {
    set_state(latest_status_, FetchState::failed, error);
  }
  for (std::size_t slot = 0U; slot < kHistorySlots; ++slot) {
    if (pending_history_[slot]) {
      set_state(history_status_[slot], FetchState::failed, error);
    }
  }
  if (value_queue_count_ != 0U) {
    set_state(values_status_, FetchState::failed, error);
  }
  if (pending_daily_) {
    set_state(daily_status_, FetchState::failed, error);
  }
  pending_catalog_ = false;
  pending_latest_ = false;
  pending_history_.fill(false);
  value_queue_count_ = 0U;
  pending_daily_ = false;
}

void GoDataService::start_next() noexcept {
  if (pending_reachability_) {
    if (network_.has_ip && !network_.has_ip(network_.context)) {
      set_state(reachability_status_, FetchState::waiting_network, FetchError::none);
      return;
    }
    pending_reachability_ = false;
    start_job(Job::reachability);
    return;
  }
  if (pending_registration_ && (!network_.has_ip || network_.has_ip(network_.context))) {
    pending_registration_ = false;
    start_job(Job::registration);
    return;
  }
  if (pending_firmware_ && (!network_.has_ip || network_.has_ip(network_.context))) {
    pending_firmware_ = false;
    if (storage_->device_serial[0]) start_job(Job::firmware);
    else set_state(firmware_status_, FetchState::idle, FetchError::none);
    return;
  }
  const std::size_t history_slot = pending_history_slot();
  const bool pending_history = history_slot < kHistorySlots;
  const bool pending_values = value_queue_count_ != 0U;
  const bool pending_data = pending_latest_ || pending_values || pending_daily_ || pending_history;
  if (!pending_catalog_ && !pending_data) {
    return;
  }
  if (!configured_) {
    fail_pending(FetchError::not_configured);
    return;
  }
  const bool has_catalog = catalog_status_.has_data;
  // 사이트가 없는 계정은 목록 조회로 연결이 확인되며 최신값 조회 대상이 없다.
  if (has_catalog && storage_->catalog.site_count == 0U) pending_latest_ = false;
  if (!pending_catalog_ && !pending_latest_ && !pending_values && !pending_daily_ && !pending_history) return;
  Job job = Job::none;
  if (pending_catalog_ || (pending_data && !has_catalog)) {
    job = Job::catalog;
  } else if (pending_latest_) {
    job = Job::latest;
  } else if (pending_values) {
    job = Job::values;
  } else if (pending_daily_) {
    job = Job::daily;
  } else {
    job = Job::history;
    // 진행 중인 job이 없을 때만 여기 오므로 상태 대상 slot을 미리 정해도 된다.
    active_slot_ = history_slot;
  }
  if (job == Job::catalog && !pending_catalog_ &&
      catalog_status_.state == FetchState::failed) {
    // 목록을 받지 못했으면 기다리던 조회도 같은 이유로 실패시킨다(다음 요청 때 다시 시도).
    const FetchError error = catalog_status_.error;
    fail_pending(error);
    return;
  }
  if (network_.has_ip != nullptr && !network_.has_ip(network_.context)) {
    set_state(status_for(job), FetchState::waiting_network, FetchError::none);
    return;
  }
  if (!start_job(job)) {
    // 시작하지 못한 요청은 버린다. 상태는 `start_job`이 정했다.
    if (job == Job::catalog) {
      pending_catalog_ = false;
    } else if (job == Job::latest) {
      pending_latest_ = false;
    } else if (job == Job::values) {
      value_queue_count_ = 0U;
    } else if (job == Job::daily) {
      pending_daily_ = false;
    } else {
      pending_history_[history_slot] = false;
    }
  }
}

bool GoDataService::start_job(Job job) noexcept {
  const FetchError error = prepare_and_start(job);
  if (error != FetchError::none) {
    set_state(status_for(job), FetchState::failed, error);
    return false;
  }
  return true;
}

FetchError GoDataService::prepare_and_start(Job job) noexcept {
  http::Request& request = storage_->request;
  request = http::Request{};
  const bool value_api = job == Job::values || (job == Job::daily && !daily_meter_);
  const bool probe = job == Job::reachability;
  const bool registration = job == Job::registration;
  const bool firmware = job == Job::firmware;
  const bool series = job == Job::history && storage_->slots[active_slot_].request_series;
  const char* path = registration || firmware ? "" : job == Job::catalog || probe ? "/sites" :
      value_api ? "/data/value" : series ? "/data/series" : "/data/query";
  const int written =
      std::snprintf(request.url, sizeof(request.url), "%s%s",
                    registration ? storage_->registration_url :
                    firmware ? storage_->firmware_url :
                    probe ? storage_->reachability_url : storage_->base_url, path);
  if (written <= 0 || static_cast<std::size_t>(written) >= sizeof(request.url)) {
    return FetchError::internal;
  }
  if (!probe && !registration && !firmware) {
    add_header(request, "X-API-Key", storage_->api_key);
    if (storage_->device_serial[0]) add_header(request, "X-HMI-Serial", storage_->device_serial);
  }
  add_header(request, "Accept", "application/json");
  std::size_t body = 0U;
  if (registration || firmware) {
    request.timeout_ms = kRegistrationTimeoutMs;
    request.interruptible = true;
    const int length = firmware ?
        std::snprintf(request.body, sizeof(request.body),
            "{\"board\":\"%s\",\"hardware_id\":\"%s\",\"serial\":\"%s\",\"version\":\"%s\"}",
            storage_->registration_board, storage_->hardware_id, storage_->device_serial, storage_->firmware_version) :
        std::snprintf(request.body, sizeof(request.body), "{\"board\":\"%s\",\"hardware_id\":\"%s\"}",
            storage_->registration_board, storage_->hardware_id);
    if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(request.body)) return FetchError::internal;
    body = static_cast<std::size_t>(length);
  } else if (job == Job::latest) {
    body = build_latest_body(storage_->catalog, request.body, sizeof(request.body));
    if (body == 0U) {
      return FetchError::internal;
    }
  } else if (job == Job::values) {
    request.interruptible = true;
    if (select_value_batch() == 0U) {
      return FetchError::internal;
    }
    body = build_value_body(value_batch_usage_ ? "usage" : "extrema", storage_->catalog,
                            value_batch_.data(), value_batch_count_, request.body,
                            sizeof(request.body));
    if (body == 0U) {
      return FetchError::internal;
    }
  } else if (job == Job::daily) {
    KstSeconds now = 0;
    if (!server_now(now)) {
      return FetchError::no_server_time;
    }
    // 어제까지 `days`일이다. KST 초는 달력 그대로라 86400의 배수가 자정이다.
    const KstSeconds today = now - (now % 86400);
    if (!daily_meter_ || daily_meter_index_ == 0U) {
      daily_start_ = today - static_cast<KstSeconds>(daily_info_.days) * 86400;
    }
    if (daily_meter_) {
      // 경계(그날 00:00) 직전 1시간에서 가장 최근 1행이다. history는 최신순이다.
      const KstSeconds boundary =
          daily_start_ + static_cast<KstSeconds>(daily_meter_index_) * 86400;
      body = build_history_body(storage_->daily_point_id, boundary - 3600, boundary, 1U, "",
                                request.body, sizeof(request.body));
    } else {
      body = build_daily_body(storage_->daily_point_id, daily_start_, today - 86400,
                              request.body, sizeof(request.body));
    }
    if (body == 0U) {
      return FetchError::internal;
    }
  } else if (job == Job::history) {
    HistorySlotStorage& slot = storage_->slots[active_slot_];
    const HistoryInfo& info = history_info_[active_slot_];
    if (slot.aggregator.to() <= slot.aggregator.from()) {
      KstSeconds now = 0;
      if (!server_now(now)) {
        return FetchError::no_server_time;
      }
      slot.aggregator.begin(now - static_cast<KstSeconds>(info.range_seconds), now);
      if (series) slot.aggregator.plan_buckets(info.min_width);
    }
    body = series ? build_instant_series_body(slot.point_id, slot.aggregator, request.body, sizeof(request.body)) :
        build_history_body(slot.point_id, slot.aggregator.from(), slot.aggregator.to(),
                           kHistoryPageSize, slot.cursor, request.body, sizeof(request.body));
    if (body == 0U) {
      return FetchError::internal;
    }
  }
  if (job != Job::catalog && !probe) {
    request.method = http::Method::post;
    request.body_length = static_cast<std::uint16_t>(body);
    add_header(request, "Content-Type", "application/json");
  }
  if (!client_.start(client_.context, request, response_.get(), response_capacity_)) {
    return FetchError::internal;
  }
  active_ = job;
  discard_active_ = false;
  if (job == Job::catalog) {
    pending_catalog_ = false;
  } else if (job == Job::latest) {
    pending_latest_ = false;
  } else if (job == Job::values) {
    // 보낸 묶음을 대기 목록에서 뺀다.
    std::size_t kept = 0U;
    for (std::size_t index = 0U; index < value_queue_count_; ++index) {
      bool sent = false;
      for (std::size_t item = 0U; item < value_batch_count_; ++item) {
        sent = sent || value_batch_[item] == value_queue_[index];
      }
      if (!sent) {
        value_queue_[kept++] = value_queue_[index];
      }
    }
    value_queue_count_ = kept;
  } else if (job == Job::daily) {
    pending_daily_ = false;
  } else if (job == Job::history) {
    pending_history_[active_slot_] = false;
  }
  set_state(status_for(job), FetchState::loading, FetchError::none);
  return FetchError::none;
}

void GoDataService::finish(Job job, const http::Result& result) noexcept {
  FetchStatus& status = status_for(job);
  if (job == Job::values &&
      (result.state != http::State::completed || result.status_code != 200U)) {
    // 남은 묶음도 같은 이유로 실패할 가능성이 커서 버리고 다음 요청을 기다린다.
    value_queue_count_ = 0U;
  }
  if (result.state != http::State::completed) {
    set_state(status, FetchState::failed, error_for_transport(result.error));
    return;
  }
  if (job == Job::reachability && (result.status_code == 200U || result.status_code == 401U)) {
    // 키 없는 GET에 대한 인증 요구는 GO HTTPS 경로까지 도달했다는 뜻이다.
    set_state(status, FetchState::ready, FetchError::none);
    return;
  }
  if (result.status_code != 200U) {
    const ApiErrorBody body = parse_error_body(std::string_view(
        reinterpret_cast<const char*>(response_.get()), result.body_bytes));
    if (job == Job::history && storage_->slots[active_slot_].request_series &&
        (result.status_code == 404U ||
         (result.status_code == 503U && std::strcmp(body.code, "SERIES_UNAVAILABLE") == 0))) {
      // 구버전 서버나 보관 기간은 같은 범위와 구간을 원본 이력으로 채운다.
      storage_->slots[active_slot_].request_series = false;
      pending_history_[active_slot_] = true;
      return;
    }
    status.http_status = result.status_code;
    std::memcpy(status.code, body.code, sizeof(status.code));
    set_state(status, FetchState::failed, error_for_http(result.status_code));
    return;
  }
  if (job == Job::catalog) {
    finish_catalog(result.body_bytes);
  } else if (job == Job::registration) {
    const auto parsed = parse_device_registration(
        {reinterpret_cast<const char*>(response_.get()), result.body_bytes}, storage_->device_serial);
    set_state(status, parsed == ParseStatus::ok ? FetchState::ready : FetchState::failed,
        parsed == ParseStatus::ok ? FetchError::none : FetchError::malformed);
  } else if (job == Job::firmware) {
    const auto parsed = parse_firmware_release(
        {reinterpret_cast<const char*>(response_.get()), result.body_bytes}, storage_->registration_board,
        storage_->firmware_version, firmware_release_);
    set_state(status, parsed == ParseStatus::ok ? FetchState::ready : FetchState::failed,
        parsed == ParseStatus::ok ? FetchError::none :
        parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
  } else if (job == Job::latest) {
    finish_latest(result.body_bytes);
  } else if (job == Job::values) {
    finish_values(result.body_bytes);
  } else if (job == Job::daily) {
    finish_daily(result.body_bytes);
  } else {
    finish_history(result.body_bytes);
  }
}

void GoDataService::finish_values(std::size_t bytes) noexcept {
  const std::string_view body(reinterpret_cast<const char*>(response_.get()), bytes);
  ValueResult result;
  const ParseStatus parsed =
      value_batch_usage_ ? parse_usage(body, storage_->catalog, storage_->values, result)
                         : parse_extrema(body, storage_->catalog, storage_->values, result);
  if (parsed != ParseStatus::ok) {
    // 남은 묶음도 같은 이유로 실패할 가능성이 커서 버리고 다음 요청을 기다린다.
    value_queue_count_ = 0U;
    set_state(values_status_, FetchState::failed,
              parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
    return;
  }
  if (result.unknown != 0U) {
    pending_catalog_ = true;
  }
  values_status_.has_data = true;
  values_status_.completed_ms = current_ms_;
  ++values_status_.revision;
  if (value_queue_count_ == 0U) {
    values_status_.state = FetchState::ready;
    values_status_.error = FetchError::none;
  }
}

namespace {

struct FirstReading {
  double value = 0.0;
  bool found = false;
};

}  // namespace

void GoDataService::first_reading(void* context, const HistoryRow& row) noexcept {
  auto* reading = static_cast<FirstReading*>(context);
  if (!reading->found && row.available) {
    reading->value = row.value;
    reading->found = true;
  }
}

void GoDataService::finish_daily(std::size_t bytes) noexcept {
  const std::string_view body(reinterpret_cast<const char*>(response_.get()), bytes);
  if (daily_meter_) {
    FirstReading reading;
    HistoryPage page;
    const ParseStatus parsed =
        parse_history_page(body, storage_->daily_point_id, &first_reading, &reading, page);
    if (parsed != ParseStatus::ok) {
      set_state(daily_status_, FetchState::failed,
                parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
      return;
    }
    storage_->meter[daily_meter_index_] = reading.value;
    storage_->meter_valid[daily_meter_index_] = reading.found;
    ++daily_meter_index_;
    daily_info_.readings = daily_meter_index_;
    if (daily_meter_index_ <= daily_info_.days) {
      // 다음 경계를 받는다. 진행을 화면에 알린다.
      pending_daily_ = true;
      ++daily_status_.revision;
      return;
    }
    // 하루 사용량 = 그날 끝 계수기 값 - 전날 끝 계수기 값. 계수기가 되돌아갔거나 값이 없으면 비운다.
    DailySeries& series = storage_->daily;
    series = DailySeries{};
    series.from_history = true;
    series.count = daily_info_.days;
    for (std::size_t day = 0U; day < series.count; ++day) {
      DailyDay& item = series.days[day];
      item.date = daily_start_ + static_cast<KstSeconds>(day) * 86400;
      const bool both = storage_->meter_valid[day] && storage_->meter_valid[day + 1U];
      const double used = both ? storage_->meter[day + 1U] - storage_->meter[day] : 0.0;
      item.valid = both && used >= 0.0;
      item.value = item.valid ? used : 0.0;
      item.quality = item.valid ? ValueQuality::complete : ValueQuality::insufficient;
    }
  } else {
    const ParseStatus parsed =
        parse_daily_water(body, storage_->daily_point_id, storage_->daily);
    if (parsed != ParseStatus::ok) {
      set_state(daily_status_, FetchState::failed,
                parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
      return;
    }
    bool any = false;
    for (std::size_t day = 0U; day < storage_->daily.count; ++day) {
      any = any || storage_->daily.days[day].valid;
    }
    if (!any) {
      // 서버 일별 집계가 없다(예: `daily_aggregate_unavailable`). 자정 계수기 값으로 계산한다.
      daily_meter_ = true;
      daily_meter_index_ = 0U;
      daily_info_.from_history = true;
      daily_info_.readings = 0U;
      storage_->meter_valid.fill(false);
      pending_daily_ = true;
      ++daily_status_.revision;
      return;
    }
  }
  daily_status_.has_data = true;
  daily_status_.completed_ms = current_ms_;
  daily_status_.state = FetchState::ready;
  daily_status_.error = FetchError::none;
  ++daily_status_.revision;
}

void GoDataService::finish_catalog(std::size_t bytes) noexcept {
  // 이전 인덱스의 관측값은 새 목록을 검증한 뒤에만 같은 측정 항목으로 옮긴다.
  struct Snapshot {
    Catalog catalog;
    Readings readings;
    DailyValueTable values;
  };
  static_assert(sizeof(Snapshot) <= 96U * 1024U, "Catalog refresh scratch exceeds the heap budget");
  const std::unique_ptr<Snapshot> next(new (std::nothrow) Snapshot{});
  if (!next) {
    set_state(catalog_status_, FetchState::failed, FetchError::internal);
    return;
  }
  const std::string_view body(reinterpret_cast<const char*>(response_.get()), bytes);
  const ParseStatus parsed = parse_sites(body, next->catalog);
  if (parsed != ParseStatus::ok) {
    set_state(catalog_status_, FetchState::failed,
              parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
    return;
  }
  bool has_readings = false;
  for (std::size_t index = 0; index < next->catalog.point_count; ++index) {
    const auto &point = next->catalog.points[index];
    const auto prior_index = storage_->catalog.find_point(point.id);
    if (prior_index == storage_->catalog.point_count) continue;
    const auto &prior = storage_->catalog.points[prior_index];
    if (point.kind != prior.kind || point.scale != prior.scale ||
        std::strcmp(point.unit, prior.unit) != 0 ||
        std::strcmp(next->catalog.sites[point.site].id, storage_->catalog.sites[prior.site].id) != 0) continue;
    next->readings[index] = storage_->readings[prior_index];
    next->values[index] = storage_->values[prior_index];
    has_readings |= next->readings[index].present;
  }
  storage_->catalog = next->catalog;
  storage_->readings = next->readings;
  latest_status_.has_data = has_readings;
  ++latest_status_.revision;
  const Catalog& catalog = storage_->catalog;
  has_server_time_ = catalog.has_generated_at;
  server_base_ = catalog.generated_at;
  server_base_ms_ = current_ms_;
  catalog_status_.has_data = true;
  catalog_status_.completed_ms = current_ms_;
  catalog_status_.state = FetchState::ready;
  catalog_status_.error = FetchError::none;
  ++catalog_status_.revision;
  pending_latest_ = catalog.site_count != 0U;
  if (!pending_latest_) {
    set_state(latest_status_, FetchState::idle, FetchError::none);
    connection_verified_ = true;
  }
  // 이전 인덱스로 대기하던 집계는 취소하고 화면에서 다시 요청한다.
  clear_values();
  storage_->values = next->values;
  // 일별 사용량 대상은 id로 다시 찾는다. 없어졌으면 지운다.
  if (storage_->daily_point_id[0] != '\0') {
    const std::size_t index = catalog.find_point(storage_->daily_point_id);
    if (index < catalog.point_count) {
      daily_info_.point = static_cast<std::uint16_t>(index);
    } else {
      storage_->daily_point_id[0] = '\0';
      storage_->daily = DailySeries{};
      pending_daily_ = false;
      daily_info_ = DailyInfo{};
      daily_status_.has_data = false;
      set_state(daily_status_, FetchState::idle, FetchError::none);
      ++daily_status_.revision;
    }
  }
  // 이력 대상은 slot마다 id로 다시 찾는다. 없어졌으면 그 slot 이력을 지운다.
  for (std::size_t slot = 0U; slot < kHistorySlots; ++slot) {
    char* point_id = storage_->slots[slot].point_id;
    if (point_id[0] == '\0') {
      continue;
    }
    const std::size_t index = catalog.find_point(point_id);
    if (index < catalog.point_count) {
      history_info_[slot].point = static_cast<std::uint16_t>(index);
      continue;
    }
    point_id[0] = '\0';
    pending_history_[slot] = false;
    history_info_[slot] = HistoryInfo{};
    reset_history(slot);
    history_status_[slot].has_data = false;
    set_state(history_status_[slot], FetchState::idle, FetchError::none);
    ++history_status_[slot].revision;
  }
}

void GoDataService::finish_latest(std::size_t bytes) noexcept {
  const std::string_view body(reinterpret_cast<const char*>(response_.get()), bytes);
  LatestResult result;
  const ParseStatus parsed = parse_latest(body, storage_->catalog, storage_->readings, result);
  if (parsed != ParseStatus::ok) {
    set_state(latest_status_, FetchState::failed,
              parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
    return;
  }
  // 목록에 없는 포인트가 오면 목록이 바뀐 것이므로 다음에 목록을 다시 받는다.
  if (result.unknown != 0U) {
    pending_catalog_ = true;
  }
  latest_status_.has_data = true;
  latest_status_.completed_ms = current_ms_;
  latest_completed_at_ = 0;
  (void)server_now(latest_completed_at_);
  latest_status_.state = FetchState::ready;
  latest_status_.error = FetchError::none;
  connection_verified_ = catalog_status_.state == FetchState::ready;
  ++latest_status_.revision;
}

void GoDataService::observe_row(void* context, const HistoryRow& row) noexcept {
  static_cast<HistoryAggregator*>(context)->observe(row.received_at);
}

void GoDataService::add_row(void* context, const HistoryRow& row) noexcept {
  if (row.available) {
    static_cast<HistoryAggregator*>(context)->add(row.received_at, row.value);
  }
}

void GoDataService::finish_history(std::size_t bytes) noexcept {
  const std::string_view body(reinterpret_cast<const char*>(response_.get()), bytes);
  HistorySlotStorage& slot = storage_->slots[active_slot_];
  HistoryInfo& info = history_info_[active_slot_];
  FetchStatus& status = history_status_[active_slot_];
  HistoryAggregator& aggregator = slot.aggregator;
  HistoryPage page;
  ParseStatus parsed = ParseStatus::ok;
  if (slot.request_series) {
    parsed = parse_instant_series(body, slot.point_id, aggregator);
    page.rows = aggregator.added();
  } else if (!aggregator.planned()) {
    // 첫 page로 수신 간격을 보고 구간 폭을 정한 뒤 같은 page를 다시 읽어 값을 더한다.
    parsed = parse_history_page(body, slot.point_id, &observe_row,
                                &aggregator, page);
    if (parsed == ParseStatus::ok) {
      aggregator.plan_buckets(info.min_width);
    }
  }
  if (parsed == ParseStatus::ok && !slot.request_series) {
    parsed = parse_history_page(body, slot.point_id, &add_row, &aggregator,
                                page);
  }
  if (parsed != ParseStatus::ok) {
    set_state(status, FetchState::failed,
              parsed == ParseStatus::api_error ? FetchError::api_error : FetchError::malformed);
    return;
  }
  ++info.pages;
  info.rows += page.rows;
  info.skipped += page.skipped;
  if (page.has_cursor && info.pages < kMaxHistoryPages) {
    std::memcpy(slot.cursor, page.cursor, sizeof(slot.cursor));
    pending_history_[active_slot_] = true;
    // 진행 중 page 수가 바뀌었음을 화면에 알린다.
    ++status.revision;
    return;
  }
  info.truncated = page.has_cursor || page.cursor_truncated;
  slot.cursor[0] = '\0';
  status.has_data = true;
  status.completed_ms = current_ms_;
  status.state = FetchState::ready;
  status.error = FetchError::none;
  ++status.revision;
}

}  // namespace hmi::goapi
