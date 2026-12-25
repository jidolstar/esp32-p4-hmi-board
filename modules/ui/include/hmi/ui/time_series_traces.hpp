#pragma once

#include "hmi/ui/time_series_plot.hpp"

namespace hmi::ui {

struct PlotTrace {
  // NaN은 수신 공백이다.
  std::span<const double> values;
  lv_color_t color;
  lv_coord_t dash = 0;
};

/** 축을 공유하는 여러 시계열을 선으로 그린다. 수신 공백에서는 선을 끊는다. */
inline void draw_plot_traces(lv_draw_ctx_t *draw, const lv_area_t &area, const PlotYAxis &axis,
                             std::span<const PlotTrace> traces, std::size_t cursor,
                             lv_color_t cursor_color) noexcept {
  if (area.x2 <= area.x1 || area.y2 <= area.y1 || traces.empty() || axis.high <= axis.low) return;
  const auto y = [&](double value) {
    return static_cast<lv_coord_t>(area.y2 - std::lround(
        std::clamp((value - axis.low) / (axis.high - axis.low), 0.0, 1.0) * (area.y2 - area.y1)));
  };
  const auto size = traces.front().values.size();
  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);
  for (std::size_t series = 0; series < traces.size(); ++series) {
    const auto &trace = traces[series];
    line.color = trace.color;
    line.width = 3;
    line.dash_width = trace.dash;
    line.dash_gap = trace.dash ? 3 : 0;
    for (std::size_t i = 0; i < trace.values.size(); ++i) {
      if (!std::isfinite(trace.values[i])) continue;
      const auto row = y(trace.values[i]);
      const lv_point_t current{plot_x(area, i, size), row};
      if (i && std::isfinite(trace.values[i - 1])) {
        const lv_point_t previous{plot_x(area, i - 1, size), y(trace.values[i - 1])};
        lv_draw_line(draw, &line, &previous, &current);
      } else if (i + 1 == size || !std::isfinite(trace.values[i + 1])) {
        const lv_point_t begin{static_cast<lv_coord_t>(std::max<int>(area.x1, current.x - 2)), row};
        const lv_point_t end{static_cast<lv_coord_t>(std::min<int>(area.x2, current.x + 2)), row};
        lv_draw_line(draw, &line, &begin, &end);
      }
    }
  }
  if (cursor < size) {
    const auto x = plot_x(area, cursor, size);
    const lv_point_t a{x, area.y1}, b{x, area.y2};
    line.color = cursor_color;
    line.width = 1;
    line.dash_width = 4;
    line.dash_gap = 3;
    lv_draw_line(draw, &line, &a, &b);
  }
}

}  // namespace hmi::ui
