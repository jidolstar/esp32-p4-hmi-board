#include "hmi/goapi/history_aggregator.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hmi::goapi {
namespace {

// 구간 폭 후보(초)다. 정시·정분에 맞도록 60의 약수·배수만 쓴다.
constexpr std::uint32_t kWidths[] = {
    60U,    90U,    120U,   180U,   240U,   300U,   360U,    450U,    600U,    900U,
    1200U,  1800U,  2700U,  3600U,  5400U,  7200U,  10800U,  14400U,  21600U,  43200U,
    86400U, 172800U, 259200U, 604800U, 1209600U, 2592000U};

KstSeconds floor_to(KstSeconds value, std::uint32_t width) noexcept {
  const KstSeconds step = static_cast<KstSeconds>(width);
  KstSeconds remainder = value % step;
  if (remainder < 0) {
    remainder += step;
  }
  return value - remainder;
}

}  // namespace

void HistoryAggregator::clear() noexcept {
  from_ = 0;
  to_ = 0;
  origin_ = 0;
  width_ = 0U;
  interval_ = 0U;
  added_ = 0U;
  outside_ = 0U;
  bucket_count_ = 0U;
  observed_ = 0U;
  planned_ = false;
  has_previous_ = false;
  previous_ = 0;
}

bool HistoryAggregator::begin(KstSeconds from, KstSeconds to) noexcept {
  clear();
  if (to <= from) {
    return false;
  }
  from_ = from;
  to_ = to;
  return true;
}

void HistoryAggregator::observe(KstSeconds time) noexcept {
  if (planned_ || to_ <= from_) {
    return;
  }
  if (has_previous_ && observed_ < gaps_.size()) {
    const KstSeconds gap = time > previous_ ? time - previous_ : previous_ - time;
    // 같은 시각 중복은 간격으로 보지 않는다.
    if (gap > 0) {
      gaps_[observed_++] = gap > 0xFFFFFFFF ? 0xFFFFFFFFU : static_cast<std::uint32_t>(gap);
    }
  }
  previous_ = time;
  has_previous_ = true;
}

void HistoryAggregator::plan_buckets(std::uint32_t minimum_width) noexcept {
  if (planned_ || to_ <= from_) {
    return;
  }
  interval_ = 0U;
  if (observed_ != 0U) {
    // 90번째 백분위 간격이다. 가끔 늦게 온 행보다 크게 잡아 정상 수신 중 빈 구간을 막는다.
    const std::size_t rank = (observed_ * 9U) / 10U;
    std::nth_element(gaps_.begin(), gaps_.begin() + static_cast<std::ptrdiff_t>(rank),
                     gaps_.begin() + static_cast<std::ptrdiff_t>(observed_));
    interval_ = gaps_[rank];
  }
  const KstSeconds span = to_ - from_;
  const KstSeconds by_span =
      (span + static_cast<KstSeconds>(kMaxBuckets) - 1) / static_cast<KstSeconds>(kMaxBuckets);
  const KstSeconds wanted = std::max<KstSeconds>(
      std::max<KstSeconds>(by_span, interval_), static_cast<KstSeconds>(minimum_width));
  width_ = kWidths[sizeof(kWidths) / sizeof(kWidths[0]) - 1U];
  for (const std::uint32_t candidate : kWidths) {
    if (static_cast<KstSeconds>(candidate) < wanted) {
      continue;
    }
    const KstSeconds origin = floor_to(from_, candidate);
    const KstSeconds count =
        (to_ - origin + static_cast<KstSeconds>(candidate) - 1) / static_cast<KstSeconds>(candidate);
    if (count <= static_cast<KstSeconds>(kMaxBuckets)) {
      width_ = candidate;
      break;
    }
  }
  origin_ = floor_to(from_, width_);
  const KstSeconds count =
      (to_ - origin_ + static_cast<KstSeconds>(width_) - 1) / static_cast<KstSeconds>(width_);
  bucket_count_ = static_cast<std::size_t>(
      std::min<KstSeconds>(count, static_cast<KstSeconds>(kMaxBuckets)));
  for (std::size_t index = 0U; index < bucket_count_; ++index) {
    buckets_[index] = HistoryBucket{};
  }
  planned_ = true;
}

void HistoryAggregator::add(KstSeconds time, double value) noexcept {
  if (!planned_ || time < from_ || time >= to_) {
    ++outside_;
    return;
  }
  const std::size_t index =
      static_cast<std::size_t>((time - origin_) / static_cast<KstSeconds>(width_));
  if (index >= bucket_count_) {
    ++outside_;
    return;
  }
  HistoryBucket& bucket = buckets_[index];
  const std::uint32_t offset = static_cast<std::uint32_t>(time - bucket_start(index));
  if (bucket.count == 0U) {
    bucket.first = value;
    bucket.last = value;
    bucket.min = value;
    bucket.max = value;
    bucket.first_offset = offset;
    bucket.last_offset = offset;
  } else {
    bucket.min = std::min(bucket.min, value);
    bucket.max = std::max(bucket.max, value);
    // 행은 최신부터 오지만 순서와 무관하게 시각으로 처음·마지막을 정한다. 같은 시각이면 뒤에 온 값을 쓴다.
    if (offset < bucket.first_offset) {
      bucket.first = value;
      bucket.first_offset = offset;
    }
    if (offset >= bucket.last_offset) {
      bucket.last = value;
      bucket.last_offset = offset;
    }
  }
  bucket.sum += value;
  ++bucket.count;
  ++added_;
}

const HistoryBucket& HistoryAggregator::bucket(std::size_t index) const noexcept {
  static const HistoryBucket kEmpty{};
  return index < bucket_count_ ? buckets_[index] : kEmpty;
}

bool HistoryAggregator::add_instant_summary(std::size_t index, std::uint32_t count, double minimum,
                                            double maximum, double average) noexcept {
  const double sum = average * count;
  if (index >= bucket_count_ || !count || buckets_[index].count ||
      count > std::numeric_limits<std::uint32_t>::max() - added_ ||
      !std::isfinite(minimum) || !std::isfinite(maximum) || !std::isfinite(sum) ||
      minimum > maximum) return false;
  auto& bucket = buckets_[index];
  bucket.count = count;
  bucket.min = minimum;
  bucket.max = maximum;
  bucket.sum = sum;
  added_ += count;
  return true;
}

KstSeconds HistoryAggregator::bucket_start(std::size_t index) const noexcept {
  return origin_ + static_cast<KstSeconds>(index) * static_cast<KstSeconds>(width_);
}

bool HistoryAggregator::usage(std::size_t index, double& value) const noexcept {
  if (index >= bucket_count_ || buckets_[index].count == 0U) {
    return false;
  }
  const HistoryBucket& current = buckets_[index];
  const double inside = current.last - current.first;
  double result = inside;
  for (std::size_t previous = index; previous > 0U; --previous) {
    const HistoryBucket& candidate = buckets_[previous - 1U];
    if (candidate.count != 0U) {
      result = current.last - candidate.last;
      if (result < 0.0) {
        result = inside;
      }
      break;
    }
  }
  value = result < 0.0 ? 0.0 : result;
  return true;
}

HistoryStats HistoryAggregator::stats(bool cumulative) const noexcept {
  HistoryStats result;
  double sum = 0.0;
  for (std::size_t index = 0U; index < bucket_count_; ++index) {
    const HistoryBucket& bucket = buckets_[index];
    if (bucket.count == 0U) {
      continue;
    }
    if (result.count == 0U) {
      result.min = bucket.min;
      result.max = bucket.max;
    } else {
      result.min = std::min(result.min, bucket.min);
      result.max = std::max(result.max, bucket.max);
    }
    sum += bucket.sum;
    result.count += bucket.count;
    double used = 0.0;
    if (cumulative && usage(index, used)) {
      result.usage += used;
    }
  }
  if (result.count != 0U) {
    result.average = sum / static_cast<double>(result.count);
  }
  return result;
}

}  // namespace hmi::goapi
