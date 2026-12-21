#include <cassert>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#include "hmi/goapi/go_api_time.hpp"
#include "hmi/goapi/history_aggregator.hpp"

namespace {

using namespace hmi::goapi;

KstSeconds at(const char* text) {
  KstSeconds value = 0;
  assert(parse_kst(text, value));
  return value;
}

std::string text_of(KstSeconds value) {
  char buffer[24]{};
  assert(format_kst(value, buffer, sizeof(buffer)) == 19U);
  return buffer;
}

void test_time() {
  assert(at("1970-01-01 00:00:00") == 0);
  assert(at("1970-01-02 00:00:01") == 86401);
  assert(at("2000-03-01 00:00:00") - at("2000-02-28 00:00:00") == 2 * 86400);
  assert(at("2026-03-01 00:00:00") - at("2026-02-28 00:00:00") == 86400);
  assert(at("2026-11-13 22:43:33") - at("2026-11-12 22:43:33") == 86400);
  for (const char* text : {"2024-02-29 23:59:59", "1999-12-31 23:59:59", "2026-11-13 22:43:33",
                           "0001-01-01 00:00:00", "9999-12-31 23:59:59", "1969-07-20 20:17:40"}) {
    assert(text_of(at(text)) == text);
  }
  KstSeconds ignored = 0;
  for (const char* invalid : {"2026-02-29 00:00:00", "2026-13-01 00:00:00", "2026-00-10 00:00:00",
                              "2026-11-31 00:00:00", "2026-11-13 24:00:00", "2026-11-13 23:60:00",
                              "2026-11-13 23:00:60", "2026-11-13T23:00:00", "2026-11-13 23:00",
                              "2026-1-13 23:00:00 ", "abcd-11-13 23:00:00", "0000-01-01 00:00:00"}) {
    assert(!parse_kst(invalid, ignored));
  }
  char small[19]{};
  assert(format_kst(0, small, sizeof(small)) == 0U && small[0] == '\0');
}

// 1분 간격(±1초 흔들림) 전류 24시간을 최신부터 넣는다. 첫 page 1000행으로 간격을 본다.
void test_one_minute_day() {
  auto aggregator = std::make_unique<HistoryAggregator>();
  const KstSeconds to = at("2026-11-13 22:44:26");
  const KstSeconds from = to - 86400;
  assert(aggregator->begin(from, to));
  const KstSeconds newest = at("2026-11-13 22:43:10");
  std::size_t rows = 0U;
  for (KstSeconds time = newest; time >= from; time -= 60) {
    const KstSeconds jitter = (rows % 3U == 0U) ? 1 : 0;
    if (rows < kMaxIntervalSamples) {
      aggregator->observe(time - jitter);
    }
    ++rows;
  }
  aggregator->plan_buckets();
  assert(aggregator->planned());
  // 90번째 백분위 간격 61초, 기간/180 = 480초 → 600초(10분) 폭, 정분에 맞춘다.
  assert(aggregator->sample_interval() == 61U);
  assert(aggregator->width() == 600U);
  assert(aggregator->origin() == at("2026-11-12 22:40:00"));
  assert(aggregator->bucket_count() == 145U);
  rows = 0U;
  for (KstSeconds time = newest; time >= from; time -= 60) {
    aggregator->add(time, 4.0 + static_cast<double>(rows % 5U) * 0.1);
    ++rows;
  }
  aggregator->add(from - 1, 9.0);
  aggregator->add(to, 9.0);
  assert(aggregator->added() == rows && aggregator->outside() == 2U);
  // 정상 수신 중에는 빈 구간이 없다(첫 구간은 기간 시작 이후만 들어간다).
  for (std::size_t index = 0U; index < aggregator->bucket_count(); ++index) {
    assert(aggregator->bucket(index).count != 0U);
  }
  assert(aggregator->bucket_start(1U) == at("2026-11-12 22:50:00"));
  const HistoryStats stats = aggregator->stats(false);
  assert(stats.count == rows && std::fabs(stats.min - 4.0) < 1e-9 &&
         std::fabs(stats.max - 4.4) < 1e-9);
  assert(stats.average > 4.0 && stats.average < 4.4);
  assert(&aggregator->bucket(999U) != &aggregator->bucket(0U));
  assert(aggregator->bucket(999U).count == 0U);
}

// 약 5분 간격 유량(누적) 1시간과 계수기 되돌림, 수신 공백
void test_cumulative_hour() {
  auto aggregator = std::make_unique<HistoryAggregator>();
  const KstSeconds to = at("2026-11-13 12:00:00");
  const KstSeconds from = to - 3600;
  assert(aggregator->begin(from, to));
  const KstSeconds gaps[] = {292, 291, 322, 263, 300, 295, 294, 303, 293, 290, 291};
  KstSeconds time = to - 10;
  for (const KstSeconds gap : gaps) {
    aggregator->observe(time);
    time -= gap;
  }
  aggregator->plan_buckets();
  // 관찰 간격 10개의 90번째 백분위(가장 긴 322초) → 360초 폭(6분), 1시간은 10구간이다.
  assert(aggregator->sample_interval() == 322U);
  assert(aggregator->width() == 360U && aggregator->bucket_count() == 10U);

  // 구간 0: 1000→1010, 구간 1: 비어 있음, 구간 2: 1030, 구간 3: 1050→1060,
  // 구간 4: 계수기 되돌림 5→8, 구간 5: 20(되돌림 뒤 증가)
  const double width = 360.0;
  const auto add = [&](std::size_t bucket, KstSeconds offset, double value) {
    aggregator->add(from + static_cast<KstSeconds>(bucket * static_cast<std::size_t>(width)) + offset, value);
  };
  // 최신부터 넣어도 시각으로 처음·마지막을 정한다.
  add(5U, 100, 20.0);
  add(4U, 300, 8.0);
  add(4U, 10, 5.0);
  add(3U, 200, 1060.0);
  add(3U, 20, 1050.0);
  add(2U, 50, 1030.0);
  add(0U, 300, 1010.0);
  add(0U, 30, 1000.0);
  double usage = 0.0;
  assert(aggregator->usage(0U, usage) && usage == 10.0);
  assert(!aggregator->usage(1U, usage));
  assert(aggregator->usage(2U, usage) && usage == 20.0);
  assert(aggregator->usage(3U, usage) && usage == 30.0);
  assert(aggregator->usage(4U, usage) && usage == 3.0);
  assert(aggregator->usage(5U, usage) && usage == 12.0);
  assert(!aggregator->usage(99U, usage));
  const HistoryBucket& bucket = aggregator->bucket(3U);
  assert(bucket.first == 1050.0 && bucket.last == 1060.0 && bucket.count == 2U);
  assert(bucket.first_offset == 20U && bucket.last_offset == 200U);
  const HistoryStats stats = aggregator->stats(true);
  assert(stats.usage == 75.0 && stats.count == 8U && stats.min == 5.0 && stats.max == 1060.0);
}

void test_edges() {
  auto aggregator = std::make_unique<HistoryAggregator>();
  assert(!aggregator->begin(10, 10));
  aggregator->add(5, 1.0);
  assert(aggregator->outside() == 1U && aggregator->bucket_count() == 0U);
  // 관찰이 없으면 기간으로만 폭을 정한다. 7일 → 3600초 폭 168구간.
  const KstSeconds to = at("2026-11-13 22:44:26");
  assert(aggregator->begin(to - 7 * 86400, to));
  aggregator->add(to - 10, 1.0);
  assert(aggregator->outside() == 1U);
  aggregator->plan_buckets();
  assert(aggregator->sample_interval() == 0U && aggregator->width() == 3600U);
  assert(aggregator->bucket_count() == 169U);
  // 관찰 뒤 다시 plan해도 바뀌지 않는다.
  aggregator->observe(1);
  aggregator->plan_buckets();
  assert(aggregator->width() == 3600U);
  // 간격이 아주 길면 구간 수가 상한 안에 들도록 더 넓은 폭을 고른다.
  assert(aggregator->begin(to - 3600, to));
  aggregator->observe(to - 1);
  aggregator->observe(to - 1 - 7200);
  aggregator->plan_buckets();
  assert(aggregator->width() == 7200U && aggregator->bucket_count() == 2U);
  const HistoryStats empty = aggregator->stats(true);
  assert(empty.count == 0U && empty.usage == 0.0);
}

// 최소 폭: 1분 간격 24시간도 1시간 구간(정시 정렬)으로 묶는다.
void test_minimum_width() {
  auto aggregator = std::make_unique<HistoryAggregator>();
  const KstSeconds to = at("2026-11-14 10:00:30");
  assert(aggregator->begin(to - 86400, to));
  for (KstSeconds time = to - 60; time > to - 3600; time -= 60) {
    aggregator->observe(time);
  }
  aggregator->plan_buckets(3600U);
  assert(aggregator->width() == 3600U && aggregator->bucket_count() == 25U);
  assert(aggregator->origin() == at("2026-11-13 10:00:00"));
  // 후보에 없는 폭은 그보다 넓은 첫 후보다(1000초 → 1200초).
  assert(aggregator->begin(to - 3600, to));
  aggregator->plan_buckets(1000U);
  assert(aggregator->width() == 1200U);
}

}  // namespace

int main() {
  test_time();
  test_one_minute_day();
  test_cumulative_hour();
  test_edges();
  test_minimum_width();
  return 0;
}
