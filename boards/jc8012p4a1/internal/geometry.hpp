#pragma once

#include <algorithm>

#include "hmi/display/geometry.hpp"

namespace hmi::boards::jc8012p4a1::internal {

inline constexpr int kPanelWidth = 800;
inline constexpr int kPanelHeight = 1280;
static_assert(kPanelWidth == display::kHeight && kPanelHeight == display::kWidth);

struct Point {
  int x;
  int y;
};

/** 패널 좌표의 사각형이다. 오른쪽과 아래 끝 좌표는 포함하지 않는다. */
struct PanelRegion {
  int x1 = kPanelWidth;
  int y1 = kPanelHeight;
  int x_end = 0;
  int y_end = 0;

  constexpr void include(const PanelRegion &other) {
    x1 = std::min(x1, other.x1);
    y1 = std::min(y1, other.y1);
    x_end = std::max(x_end, other.x_end);
    y_end = std::max(y_end, other.y_end);
  }

  [[nodiscard]] constexpr bool covers(const PanelRegion &other) const {
    return x1 <= other.x1 && y1 <= other.y1 &&
           x_end >= other.x_end && y_end >= other.y_end;
  }
};

constexpr PanelRegion landscape_to_panel(int x1, int y1, int x_end, int y_end) {
  return {kPanelWidth - y_end, x1, kPanelWidth - y1, x_end};
}

// V3 패널의 네이티브 좌표계에 맞춰 GSL3680의 X축을 반전한다.
constexpr Point panel_touch(int raw_x, int raw_y) {
  return {kPanelWidth - 1 - std::clamp(raw_x, 0, kPanelWidth - 1),
          std::clamp(raw_y, 0, kPanelHeight - 1)};
}

// LVGL 8의 270도 입력 변환과 동일하다. 진단 로그와 경계 검증에 쓴다.
constexpr Point landscape_touch(Point panel) {
  return {panel.y, kPanelWidth - 1 - panel.x};
}

constexpr bool matches(int raw_x, int raw_y, int expected_x, int expected_y) {
  const Point point = landscape_touch(panel_touch(raw_x, raw_y));
  return point.x == expected_x && point.y == expected_y;
}

static_assert(matches(0, 0, 0, 0));
static_assert(matches(799, 0, 0, 799));
static_assert(matches(0, 1279, 1279, 0));
static_assert(matches(799, 1279, 1279, 799));
static_assert(matches(400, 640, 640, 400));
static_assert(matches(-1, 1280, 1279, 0));

}  // namespace hmi::boards::jc8012p4a1::internal
