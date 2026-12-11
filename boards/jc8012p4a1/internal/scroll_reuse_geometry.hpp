#pragma once

#include <algorithm>
#include <array>
#include <lvgl.h>

namespace hmi::boards::jc8012p4a1::internal {

/** 이전 프레임의 복사 영역과 LVGL이 다시 그릴 네 띠를 논리 좌표로 보관한다. */
struct ScrollReusePlan {
  static constexpr int kMaxDelta = 48;
  static constexpr int kSide = 32;
  static constexpr int kEdge = 2;

  lv_area_t source{};
  lv_area_t destination{};
  std::array<lv_area_t, 4> redraw{};
  bool valid = false;
};

inline ScrollReusePlan plan_scroll_reuse(const lv_area_t &view, const lv_area_t &damage, int shift) {
  if (shift == 0 || shift < -ScrollReusePlan::kMaxDelta || shift > ScrollReusePlan::kMaxDelta ||
      lv_area_get_width(&view) <= 2 * ScrollReusePlan::kSide ||
      lv_area_get_height(&view) <= 2 * ScrollReusePlan::kEdge + std::max(shift, -shift)) {
    return {};
  }

  // 모서리와 스크롤바는 화면에 고정된다. 이전·현재 프레임 모두에서
  // 고정 장식과 겹치지 않는 중앙만 옮기고 나머지는 LVGL에 맡긴다.
  const auto left = static_cast<lv_coord_t>(view.x1 + ScrollReusePlan::kSide);
  const auto right = static_cast<lv_coord_t>(view.x2 - ScrollReusePlan::kSide);
  const auto top = static_cast<lv_coord_t>(view.y1 + ScrollReusePlan::kEdge + std::max(shift, 0));
  const auto bottom = static_cast<lv_coord_t>(view.y2 - ScrollReusePlan::kEdge + std::min(shift, 0));
  ScrollReusePlan plan;
  plan.source = {left, static_cast<lv_coord_t>(top - shift),
                 right, static_cast<lv_coord_t>(bottom - shift)};
  plan.destination = {left, top, right, bottom};
  plan.redraw = {{
      {damage.x1, damage.y1, damage.x2, static_cast<lv_coord_t>(top - 1)},
      {damage.x1, static_cast<lv_coord_t>(bottom + 1), damage.x2, damage.y2},
      {damage.x1, top, static_cast<lv_coord_t>(left - 1), bottom},
      {static_cast<lv_coord_t>(right + 1), top, damage.x2, bottom},
  }};
  plan.valid = true;
  return plan;
}

}  // namespace hmi::boards::jc8012p4a1::internal
