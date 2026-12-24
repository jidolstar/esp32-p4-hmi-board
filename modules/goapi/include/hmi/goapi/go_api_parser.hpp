#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "hmi/goapi/go_api_types.hpp"
#include "hmi/goapi/ota_install.hpp"

namespace hmi::goapi {

inline constexpr std::size_t kDeviceSerialCapacity = 19U;
bool valid_device_serial(std::string_view serial) noexcept;

class HistoryAggregator;

enum class ParseStatus : std::uint8_t {
  ok,
  // JSON 문법 오류이거나 필수 구조(`success`, `data`)가 없다.
  malformed,
  // 서버가 `success: false`를 보냈다. code는 `ApiErrorBody`로 읽는다.
  api_error,
};

/** 정상 응답의 등록 시리얼을 쓴다. 미등록·관리 제외는 빈 값으로 반환한다. */
ParseStatus parse_device_registration(std::string_view body, char (&serial)[kDeviceSerialCapacity]) noexcept;

// 세 구성요소 각각 최대 다섯 자리인 GO 제품 버전이다.
inline constexpr std::size_t kFirmwareVersionCapacity = 18U;
enum class FirmwareAvailability : std::uint8_t { up_to_date, update_available, unregistered, excluded };
struct FirmwareReleaseCheck {
  FirmwareAvailability availability = FirmwareAvailability::up_to_date;
  char version[kFirmwareVersionCapacity]{};
  char path[64]{};
  std::uint32_t size = 0;
  OtaDigest sha256{};
};
bool valid_firmware_version(std::string_view version) noexcept;
/** 응답의 보드와 제품 버전을 대조하고, 현재보다 새 버전만 업데이트로 받아들인다. */
ParseStatus parse_firmware_release(std::string_view body, std::string_view board,
                                  std::string_view current, FirmwareReleaseCheck& result) noexcept;

/** 오류 응답 `{"success":false,"code":...,"message":...}`의 code다. message는 보관하지 않는다. */
struct ApiErrorBody {
  bool present = false;
  char code[kErrorCodeCapacity]{};
};

// 본문이 오류 응답이면 code를 읽는다. 오류 응답이 아니면 `present`가 false다.
[[nodiscard]] ApiErrorBody parse_error_body(std::string_view body) noexcept;

/**
 * `GET /sites` 응답을 `catalog`에 쓴다. 먼저 `catalog`를 비운다. 상한을 넘거나 id가 없는
 * 사이트·포인트는 버리고 `truncated`를 세운다. 알 수 없는 key는 무시한다.
 */
ParseStatus parse_sites(std::string_view body, Catalog& catalog) noexcept;

struct LatestResult {
  // 값을 갱신한 포인트 수다.
  std::uint16_t updated = 0U;
  // 사이트 목록에 없는 포인트 행 수다(목록을 다시 받아야 할 수 있다).
  std::uint16_t unknown = 0U;
};

/**
 * `mode: latest` 응답에서 포인트마다 첫 행을 `readings`(catalog index 순서)에 쓴다. 응답에 없는
 * 포인트는 바꾸지 않는다. 응답 `value`는 서버가 이미 `raw_value × scale_factor`로 계산한 값이다.
 */
ParseStatus parse_latest(std::string_view body, const Catalog& catalog, Readings& readings,
                         LatestResult& result) noexcept;

/** history 한 행이다. `available`이 false면 값을 쓰지 않는다. */
struct HistoryRow {
  KstSeconds received_at = 0;
  double value = 0.0;
  bool available = false;
};

struct HistoryPage {
  // 받은 행 수(시각을 읽을 수 없는 행 제외)다.
  std::uint32_t rows = 0U;
  // 시각·값을 읽을 수 없거나 `available`이 아닌 행 수다.
  std::uint32_t skipped = 0U;
  bool has_cursor = false;
  // 다음 page 요청 본문의 `cursor` 값이다. 용량을 넘으면 `has_cursor`가 false이고 `cursor_truncated`다.
  char cursor[kCursorCapacity]{};
  bool cursor_truncated = false;
};

using HistoryRowSink = void (*)(void* context, const HistoryRow& row) noexcept;

/**
 * `mode: history` 응답 한 page에서 `point_id`의 행을 순서대로 `sink`에 넘긴다. 값은 서버가 배율을
 * 곱한 값 그대로다. 응답의 다른 포인트 행은 무시한다. `sink`가 nullptr이면 개수와 cursor만 읽는다.
 */
ParseStatus parse_history_page(std::string_view body, std::string_view point_id,
                               HistoryRowSink sink, void* context, HistoryPage& page) noexcept;

// 기간과 구간을 준비한 임시 집계기에 서버 응답을 읽는다. 성공한 뒤에만 호출자가 결과를 공개한다.
ParseStatus parse_instant_series(std::string_view body, std::string_view point_id,
                                 HistoryAggregator& history) noexcept;

// ---- 집계 API(`POST /data/value`) ----

struct ValueResult {
  // 갱신한 포인트 수다.
  std::uint16_t updated = 0U;
  // 사이트 목록에 없는 포인트 항목 수다.
  std::uint16_t unknown = 0U;
};

/**
 * `type: usage` 응답의 포인트별 `today`·`yesterday`를 `values`(catalog index 순서)에 쓴다. 응답에
 * 없는 포인트는 바꾸지 않는다. 응답 전체를 검사한 뒤에만 반영하므로 깨진 응답은 이전 값을 둔다.
 */
ParseStatus parse_usage(std::string_view body, const Catalog& catalog, DailyValueTable& values,
                        ValueResult& result) noexcept;

// `type: extrema` 응답의 포인트별 `min`·`max`를 쓴다. 반영 규칙은 `parse_usage`와 같다.
ParseStatus parse_extrema(std::string_view body, const Catalog& catalog, DailyValueTable& values,
                          ValueResult& result) noexcept;

/**
 * `type: daily_water` 응답에서 `point_id`의 날짜별 값을 날짜 오름차순으로 `series`에 쓴다. 상한
 * (`kMaxDailyDays`)을 넘으면 최근 날짜를 남긴다. 실패하면 `series`를 바꾸지 않는다.
 */
ParseStatus parse_daily_water(std::string_view body, std::string_view point_id,
                              DailySeries& series) noexcept;

// ---- 요청 본문 ----

// `{"mode":"latest","site_ids":[...]}`를 쓴다. 쓴 길이, 용량이 모자라면 0이다.
std::size_t build_latest_body(const Catalog& catalog, char* output, std::size_t capacity) noexcept;

/**
 * `{"mode":"history","point_ids":[id],"from":...,"to":...,"page_size":n[,"cursor":c]}`를 쓴다.
 * `cursor`가 비어 있으면 넣지 않는다. 쓴 길이, 용량이 모자라거나 시각을 쓸 수 없으면 0이다.
 */
std::size_t build_history_body(std::string_view point_id, KstSeconds from, KstSeconds to,
                               std::uint16_t page_size, std::string_view cursor, char* output,
                               std::size_t capacity) noexcept;

std::size_t build_instant_series_body(std::string_view point_id, const HistoryAggregator& history,
                                     char* output, std::size_t capacity) noexcept;

// 집계 API가 한 요청에 받는 포인트 수 상한이다.
inline constexpr std::size_t kMaxValuePoints = 10U;

/**
 * `{"type":type,"point_ids":[...]}`를 쓴다. `points`는 catalog index이며 범위 밖은 건너뛴다.
 * 포인트가 없거나 `kMaxValuePoints`를 넘거나 용량이 모자라면 0이다.
 */
std::size_t build_value_body(std::string_view type, const Catalog& catalog,
                             const std::uint16_t* points, std::size_t count, char* output,
                             std::size_t capacity) noexcept;

// `{"type":"daily_water","point_ids":[id],"start_date":"YYYY-MM-DD","end_date":...}`를 쓴다.
// 날짜는 그날 안의 아무 시각이어도 된다. 시작이 끝보다 늦거나 용량이 모자라면 0이다.
std::size_t build_daily_body(std::string_view point_id, KstSeconds start_date,
                             KstSeconds end_date, char* output, std::size_t capacity) noexcept;

}  // namespace hmi::goapi
