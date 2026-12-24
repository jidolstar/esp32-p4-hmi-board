#pragma once

#include <algorithm>
#include <optional>
#include <span>

#include "hmi/goapi/history_aggregator.hpp"

namespace hmi::goapi {

enum class HistoryMeasure { average, usage, total };

struct HistoryAxis {
  KstSeconds origin = 0;
  std::uint32_t width = 0;
  std::size_t size = 0;
};

/** 가장 넓은 원본 구간을 공통 시간 축으로 사용한다. */
inline HistoryAxis history_axis(std::span<const HistoryAggregator *const> histories) noexcept {
  HistoryAxis axis;
  KstSeconds start = 0, end = 0;
  for (const auto *history : histories) {
    if (!history || !history->planned()) continue;
    start = axis.width ? std::min(start, history->from()) : history->from();
    end = axis.width ? std::max(end, history->to()) : history->to();
    axis.width = std::max(axis.width, history->width());
  }
  if (!axis.width || start >= end) return {};
  const auto width = static_cast<KstSeconds>(axis.width);
  axis.origin = start - ((start % width) + width) % width;
  axis.size = static_cast<std::size_t>(std::min<KstSeconds>(
      (end - axis.origin + width - 1) / width, kMaxBuckets));
  return axis;
}

/** 원본 구간의 시작 시각을 기준으로 평균·사용량·마지막 누적값을 다시 집계한다. */
inline std::optional<double> history_value(const HistoryAggregator &history, const HistoryAxis &axis,
                                           std::size_t index, HistoryMeasure measure) noexcept {
  if (!history.planned() || index >= axis.size) return {};
  const auto start = axis.origin + static_cast<KstSeconds>(index) * axis.width;
  const auto source_width = static_cast<KstSeconds>(history.width());
  const auto first_at = [&](KstSeconds time) {
    const auto offset = time - history.origin();
    return static_cast<std::size_t>(std::clamp<KstSeconds>((offset + source_width - 1) / source_width,
                                                         0, history.bucket_count()));
  };
  const auto first = first_at(start), end = first_at(start + axis.width);
  double value = 0;
  std::uint32_t count = 0;
  for (auto i = first; i < end; ++i) {
    const auto &bucket = history.bucket(i);
    if (!bucket.count) continue;
    if (measure == HistoryMeasure::average) value += bucket.sum;
    else if (measure == HistoryMeasure::total) value = bucket.last;
    else {
      double usage = 0;
      if (!history.usage(i, usage)) continue;
      value += usage;
    }
    count += bucket.count;
  }
  if (!count) return {};
  return measure == HistoryMeasure::average ? value / count : value;
}

}  // namespace hmi::goapi
