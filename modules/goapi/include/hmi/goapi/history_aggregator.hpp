#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "hmi/goapi/go_api_types.hpp"

namespace hmi::goapi {

// 그래프 한 개의 최대 구간 수다. 1024 px 화면에서 구간당 약 5 px다.
inline constexpr std::size_t kMaxBuckets = 180U;
// 구간 폭을 정할 때 보는 첫 page의 시각 수다. API page 크기 상한(1000)과 같다.
inline constexpr std::size_t kMaxIntervalSamples = 1000U;

/** 한 구간에 들어온 값의 요약이다. 처음·마지막은 수신 시각 기준이다. */
struct HistoryBucket {
  double first = 0.0;
  double last = 0.0;
  double min = 0.0;
  double max = 0.0;
  double sum = 0.0;
  // 구간 시작부터 처음·마지막 값까지 지난 초다.
  std::uint32_t first_offset = 0U;
  std::uint32_t last_offset = 0U;
  std::uint32_t count = 0U;
};

/** 기간 전체 통계다. 값이 하나도 없으면 `count`가 0이다. */
struct HistoryStats {
  double min = 0.0;
  double max = 0.0;
  double average = 0.0;
  // 누적형 기간 사용량(구간 사용량 합)이다.
  double usage = 0.0;
  std::uint32_t count = 0U;
};

/**
 * history 행을 기간 `[from, to)`의 고정 폭 구간으로 집계한다. 원본 행은 보관하지 않으므로
 * 여러 page를 차례로 더해도 메모리가 늘지 않는다.
 *
 * 사용 순서: `begin` → 첫 page의 시각을 `observe` → `plan_buckets` → 모든 page의 값을 `add`.
 * 구간 폭은 기간/`kMaxBuckets`와 관찰한 수신 간격(90번째 백분위) 중 큰 값 이상인 보기 좋은 폭이다.
 * 그래서 장치가 정상일 때 빈 구간이 생기지 않고, 빈 구간은 실제 수신 공백을 뜻한다. 구간은 그 폭의
 * 배수 시각(예: 정시)에 맞춘다. 약 13 KiB이므로 heap 소유자 안에 둔다.
 */
class HistoryAggregator {
 public:
  // 기간이 비었거나 거꾸로면 false이고 이전 상태를 지운다.
  bool begin(KstSeconds from, KstSeconds to) noexcept;
  void observe(KstSeconds time) noexcept;
  // `minimum_width`(초)보다 좁은 폭은 고르지 않는다(예: 24시간을 1시간 구간으로 보기). 0이면 제한 없음이다.
  void plan_buckets(std::uint32_t minimum_width = 0U) noexcept;
  // 기간 밖이거나 `plan_buckets` 전이면 버리고 `outside`를 센다.
  void add(KstSeconds time, double value) noexcept;
  // 순간값 서버 집계를 같은 구간 저장소에 넣는다. 누적 사용량 계산에는 쓰지 않는다.
  bool add_instant_summary(std::size_t index, std::uint32_t count, double minimum,
                           double maximum, double average) noexcept;
  void clear() noexcept;

  [[nodiscard]] bool planned() const noexcept { return planned_; }
  [[nodiscard]] KstSeconds from() const noexcept { return from_; }
  [[nodiscard]] KstSeconds to() const noexcept { return to_; }
  // 첫 구간의 시작 시각이다. `from` 이하이며 폭의 배수다.
  [[nodiscard]] KstSeconds origin() const noexcept { return origin_; }
  [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
  [[nodiscard]] std::size_t bucket_count() const noexcept { return bucket_count_; }
  [[nodiscard]] const HistoryBucket& bucket(std::size_t index) const noexcept;
  [[nodiscard]] KstSeconds bucket_start(std::size_t index) const noexcept;
  // 관찰한 수신 간격(90번째 백분위, 초)이다. 관찰이 2개 미만이면 0이다.
  [[nodiscard]] std::uint32_t sample_interval() const noexcept { return interval_; }
  [[nodiscard]] std::uint32_t added() const noexcept { return added_; }
  [[nodiscard]] std::uint32_t outside() const noexcept { return outside_; }

  /**
   * 누적형 구간 사용량이다. 앞의 값 있는 구간 마지막 값과의 차이이며, 첫 구간은 구간 안 처음·마지막
   * 차이다. 계수기가 되돌아가 음수가 되면 그 구간 안 차이를, 그것도 음수면 0을 쓴다. 빈 구간은 false다.
   */
  bool usage(std::size_t index, double& value) const noexcept;
  [[nodiscard]] HistoryStats stats(bool cumulative) const noexcept;

 private:
  KstSeconds from_ = 0;
  KstSeconds to_ = 0;
  KstSeconds origin_ = 0;
  std::uint32_t width_ = 0U;
  std::uint32_t interval_ = 0U;
  std::uint32_t added_ = 0U;
  std::uint32_t outside_ = 0U;
  std::size_t bucket_count_ = 0U;
  std::size_t observed_ = 0U;
  bool planned_ = false;
  bool has_previous_ = false;
  KstSeconds previous_ = 0;
  std::array<HistoryBucket, kMaxBuckets> buckets_{};
  // 이웃한 관찰 시각의 간격이다. `plan_buckets`가 정렬에 쓴다.
  std::array<std::uint32_t, kMaxIntervalSamples> gaps_{};
};

static_assert(sizeof(HistoryAggregator) <= 14U * 1024U, "이력 집계기는 14 KiB 안이어야 한다");

}  // namespace hmi::goapi
