#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hmi::goapi {

// 모든 문자열 용량은 NUL 종료 문자를 포함한다. 넘는 이름은 UTF-8 문자 경계에서 자르고,
// 넘는 id는 그 항목을 버린다(잘린 id로는 조회할 수 없다).
inline constexpr std::size_t kMaxSites = 16U;
inline constexpr std::size_t kMaxPoints = 256U;
// site id는 UUID 36자, point id는 `dp_` + UUID 39자다.
inline constexpr std::size_t kIdCapacity = 48U;
// 2026-11-13 관찰 최대 39 byte(한글 13자)다. 화면 `UserTextLabel` 상한 192 byte보다 작다.
inline constexpr std::size_t kNameCapacity = 80U;
inline constexpr std::size_t kUnitCapacity = 12U;
inline constexpr std::size_t kFieldCapacity = 8U;
inline constexpr std::size_t kSerialCapacity = 16U;
// 2026-11-13 관찰 `next_cursor`는 43자 base64url이다.
inline constexpr std::size_t kCursorCapacity = 128U;
inline constexpr std::size_t kErrorCodeCapacity = 32U;

/**
 * 서버 시각 기준(KST, UTC+9)의 1970-01-01 00:00:00부터 지난 초다. API의
 * `YYYY-MM-DD HH:mm:ss` 문자열을 그대로 달력 계산한 값이며 UTC로 바꾸지 않는다.
 */
using KstSeconds = std::int64_t;

/**
 * 측정값의 의미다. 누적형은 계수기(유량 L·t), 순간형은 그 시각의 값(전류·암모니아 등),
 * 상태형은 켜짐(1)·꺼짐(0) 같은 스위치 값(예: 음수밸브)이다.
 */
enum class PointKind : std::uint8_t { unknown, cumulative, instant, state };

struct Site {
  char id[kIdCapacity]{};
  char name[kNameCapacity]{};
  // `Catalog::points`에서 이 사이트 포인트가 시작하는 위치와 개수다. 포인트는 사이트별로 이어져 있다.
  std::uint16_t first_point = 0U;
  std::uint16_t point_count = 0U;
};

struct Point {
  char id[kIdCapacity]{};
  char name[kNameCapacity]{};
  char unit[kUnitCapacity]{};
  // 기존 MQTT의 d1~d4다. 참고용이다.
  char source_field[kFieldCapacity]{};
  char device_sn[kSerialCapacity]{};
  // 원시값에 곱하는 배율이다. 응답에 없거나 읽을 수 없으면 1이다.
  double scale = 1.0;
  PointKind kind = PointKind::unknown;
  // 소속 사이트 index다.
  std::uint8_t site = 0U;
};

/** `GET /sites` 결과다. 고정 크기라 heap 소유자 한 곳에만 둔다. */
struct Catalog {
  std::array<Site, kMaxSites> sites{};
  std::array<Point, kMaxPoints> points{};
  std::uint16_t site_count = 0U;
  std::uint16_t point_count = 0U;
  // 상한을 넘거나 필수 값이 없어 버린 사이트·포인트가 있으면 true다.
  bool truncated = false;
  // `meta.generated_at`이다. 없으면 `has_generated_at`이 false다.
  bool has_generated_at = false;
  KstSeconds generated_at = 0;

  void clear() noexcept;
  // 같은 id의 포인트 index다. 없으면 `point_count`다.
  [[nodiscard]] std::size_t find_point(std::string_view id) const noexcept;
  [[nodiscard]] std::size_t find_site(std::string_view id) const noexcept;
};

/** 포인트 하나의 최신값이다. 값은 `scale`을 곱한 값이다. */
struct Reading {
  double value = 0.0;
  KstSeconds received_at = 0;
  // 값이 있고 `value_status`가 `available`이다.
  bool valid = false;
  // 응답에 이 포인트의 행이 있었다. 값이 무효여도 true다.
  bool present = false;
};

using Readings = std::array<Reading, kMaxPoints>;

// ---- 집계 API(`POST /data/value`) ----

/**
 * 집계 값의 품질이다. `partial`은 무효 관측 등으로 일부 자료가 빠진 계산, `insufficient`는 계산할 자료가
 * 없어 값이 null인 경우다(예: 서버 일별 집계 없음 `daily_aggregate_unavailable`).
 */
enum class ValueQuality : std::uint8_t { unknown, complete, partial, insufficient };

/** 하루 사용량 하나다. 서버가 null을 보내면 `valid`가 false다. 값은 배율을 곱한 값이다. */
struct UsageValue {
  double value = 0.0;
  // 계산에 쓴 마지막 수신 시각이다. 없으면 0이다.
  KstSeconds received_at = 0;
  std::uint32_t samples = 0U;
  ValueQuality quality = ValueQuality::unknown;
  bool valid = false;
};

/**
 * 포인트 하나의 하루 집계다. 누적형은 오늘·어제 사용량(`type: usage`), 순간형은 오늘 최소·최대
 * (`type: extrema`)를 쓴다. 응답에 포인트가 있었으면 각 `has_*`가 true다.
 */
struct DailyValues {
  UsageValue today{};
  UsageValue yesterday{};
  bool has_usage = false;
  double min = 0.0;
  double max = 0.0;
  KstSeconds extrema_received_at = 0;
  std::uint32_t extrema_samples = 0U;
  ValueQuality extrema_quality = ValueQuality::unknown;
  // 최소·최대가 둘 다 숫자다.
  bool extrema_valid = false;
  bool has_extrema = false;
};

using DailyValueTable = std::array<DailyValues, kMaxPoints>;

// 일별 사용량 그래프의 최대 일수다(30일 + 여유 1일).
inline constexpr std::size_t kMaxDailyDays = 31U;

/** 일별 사용량 하루다. `date`는 그날 00:00:00이다. */
struct DailyDay {
  KstSeconds date = 0;
  double value = 0.0;
  ValueQuality quality = ValueQuality::unknown;
  bool valid = false;
  // 서버가 아직 닫지 않은 날이다(정상 조회는 어제까지라 보통 false다).
  bool in_progress = false;
};

/** 한 포인트의 일별 사용량(`type: daily_water`)이다. 날짜 오름차순이다. */
struct DailySeries {
  std::array<DailyDay, kMaxDailyDays> days{};
  std::size_t count = 0U;
  // 응답 일수가 상한을 넘어 오래된 날을 버렸다.
  bool truncated = false;
  // 서버 일별 집계 대신 날마다 자정 직전 계수기 값의 차로 계산했다.
  bool from_history = false;
};

static_assert(sizeof(Point) <= 192U, "포인트 하나는 192 byte 안이어야 한다");
static_assert(sizeof(DailyValueTable) <= 24U * 1024U, "일 집계 표는 24 KiB 안이어야 한다");
static_assert(sizeof(Catalog) <= 52U * 1024U, "사이트 목록은 52 KiB 안이어야 한다");
static_assert(sizeof(Readings) <= 6U * 1024U, "최신값 표는 6 KiB 안이어야 한다");

}  // namespace hmi::goapi
