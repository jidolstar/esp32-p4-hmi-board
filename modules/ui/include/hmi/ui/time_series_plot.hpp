#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <span>

#include <lvgl.h>

#include "hmi/ui/number_format.hpp"

namespace hmi::ui {

/** 같은 간격의 시계열 표본이다. 비어 있는 표본 사이에는 선을 잇지 않는다. */
struct PlotSample {
  double value = 0;
  double low = 0;
  double high = 0;
  bool valid = false;
};

struct PlotColors {
  lv_color_t grid, text, line, band;
};

/** 데이터 범위가 바뀔 때 눈금 문구와 너비를 계산해 그리기와 터치에서 같은 영역을 사용한다. */
struct PlotYAxis {
  double low = 0;
  double high = 1;
  std::array<std::array<char, 40>, 5> ticks{};
  lv_coord_t left_margin = 65;
};

inline PlotYAxis make_plot_y_axis(double low, double high, const lv_font_t *font) noexcept {
  PlotYAxis axis;
  const double step = (high - low) / (axis.ticks.size() - 1);
  if (!(step > 0) || !std::isfinite(step)) return axis;
  axis.low = low;
  axis.high = high;
  const int decimals = std::clamp(2 - static_cast<int>(std::floor(std::log10(step))), 0, 12);
  for (std::size_t i = 0; i < axis.ticks.size(); ++i) {
    auto &tick = axis.ticks[i];
    const auto value = i + 1 == axis.ticks.size() ? high : low + step * i;
    if (!format_grouped_decimal(value, decimals, tick.data(), tick.size())) std::strcpy(tick.data(), "-");
    const auto width = lv_txt_get_width(tick.data(), std::strlen(tick.data()), font, 0, LV_TEXT_FLAG_NONE);
    axis.left_margin = std::max(axis.left_margin, static_cast<lv_coord_t>(width + 16));
  }
  return axis;
}

inline lv_area_t plot_area(lv_obj_t *widget, const PlotYAxis &axis) noexcept {
  lv_area_t bounds{};
  lv_obj_get_coords(widget, &bounds);
  return {static_cast<lv_coord_t>(bounds.x1 + axis.left_margin), static_cast<lv_coord_t>(bounds.y1 + 35),
          static_cast<lv_coord_t>(bounds.x2 - 24), static_cast<lv_coord_t>(bounds.y2 - 32)};
}

inline lv_coord_t plot_x(const lv_area_t &area, std::size_t index, std::size_t size) noexcept {
  const auto width = area.x2 - area.x1;
  return static_cast<lv_coord_t>(size > 1 ? area.x1 + width * index / (size - 1) : area.x1 + width / 2);
}

inline std::size_t select_plot_sample(const lv_area_t &area, lv_coord_t x,
                                     std::span<const PlotSample> samples) noexcept {
  auto best = samples.size();
  int distance = 32767;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    if (!samples[i].valid) continue;
    const int delta = std::abs(x - plot_x(area, i, samples.size()));
    if (delta < distance) { best = i; distance = delta; }
  }
  return best;
}

/** 호출자가 축 문구와 표본을 소유한다. LVGL의 draw 이벤트에서만 호출한다. */
inline void draw_time_series(lv_draw_ctx_t *draw, const lv_area_t &plot,
                             std::span<const PlotSample> samples, const PlotYAxis &axis,
                             PlotColors colors, const lv_font_t *font,
                             std::span<const char *const> ticks, std::size_t cursor,
                             bool vertical_grid = false) noexcept {
  if (plot.x2 <= plot.x1 || plot.y2 <= plot.y1) return;
  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);
  const auto segment = [&](lv_point_t a, lv_point_t b, lv_color_t color, lv_coord_t width) {
    line.color = color;
    line.width = width;
    lv_draw_line(draw, &line, &a, &b);
  };
  lv_draw_label_dsc_t label;
  lv_draw_label_dsc_init(&label);
  label.font = font;
  label.color = colors.text;
  label.align = LV_TEXT_ALIGN_RIGHT;
  const auto y = [&](double value) {
    const auto ratio = std::clamp((value - axis.low) / (axis.high - axis.low), 0.0, 1.0);
    return static_cast<lv_coord_t>(plot.y2 - std::lround(ratio * (plot.y2 - plot.y1)));
  };
  for (std::size_t i = 0; i < axis.ticks.size(); ++i) {
    const auto row = static_cast<lv_coord_t>(plot.y2 - (plot.y2 - plot.y1) * static_cast<int>(i) /
                                                         static_cast<int>(axis.ticks.size() - 1));
    segment({plot.x1, row}, {plot.x2, row}, colors.grid, 1);
    const lv_area_t bounds{static_cast<lv_coord_t>(plot.x1 - axis.left_margin + 5), static_cast<lv_coord_t>(row - 8),
                           static_cast<lv_coord_t>(plot.x1 - 8), static_cast<lv_coord_t>(row + 10)};
    lv_draw_label(draw, &label, &bounds, axis.ticks[i].data(), nullptr);
  }
  for (std::size_t i = 0; i < ticks.size(); ++i) {
    const auto x = plot_x(plot, i, ticks.size());
    if (vertical_grid) segment({x, plot.y1}, {x, plot.y2}, colors.grid, 1);
    const auto left = static_cast<lv_coord_t>(i == 0 ? x : i + 1 == ticks.size() ? x - 102 : x - 51);
    const lv_area_t bounds{left, static_cast<lv_coord_t>(plot.y2 + 7),
                           static_cast<lv_coord_t>(left + 102), static_cast<lv_coord_t>(plot.y2 + 26)};
    label.align = i == 0 ? LV_TEXT_ALIGN_LEFT : i + 1 == ticks.size() ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER;
    lv_draw_label(draw, &label, &bounds, ticks[i], nullptr);
  }
  lv_draw_rect_dsc_t band;
  lv_draw_rect_dsc_init(&band);
  band.bg_color = colors.band;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const auto &sample = samples[i];
    if (!sample.valid || sample.low == sample.high) continue;
    const auto x = plot_x(plot, i, samples.size());
    const auto left = static_cast<lv_coord_t>(i ? (plot_x(plot, i - 1, samples.size()) + x) / 2 + 1 : plot.x1);
    const auto right = static_cast<lv_coord_t>(i + 1 < samples.size() ?
        (x + plot_x(plot, i + 1, samples.size())) / 2 : plot.x2);
    const lv_area_t area{left, y(sample.high), right, y(sample.low)};
    if (left <= right) lv_draw_rect(draw, &band, &area);
  }
  for (std::size_t i = 0; i < samples.size(); ++i) {
    if (!samples[i].valid) continue;
    const auto x = plot_x(plot, i, samples.size());
    const auto row = y(samples[i].value);
    if (i && samples[i - 1].valid)
      segment({plot_x(plot, i - 1, samples.size()), y(samples[i - 1].value)}, {x,row}, colors.line, 2);
    else if (i + 1 == samples.size() || !samples[i + 1].valid)
      segment({static_cast<lv_coord_t>(std::max<int>(plot.x1, x - 2)),row},
              {static_cast<lv_coord_t>(std::min<int>(plot.x2, x + 2)),row}, colors.line, 3);
  }
  if (cursor < samples.size() && samples[cursor].valid) {
    const auto x = plot_x(plot, cursor, samples.size());
    const auto row = y(samples[cursor].value);
    line.dash_width = 4;
    line.dash_gap = 3;
    segment({x,plot.y1},{x,plot.y2},colors.line,1);
    line.dash_width = 0;
    segment({static_cast<lv_coord_t>(x-3),row},{static_cast<lv_coord_t>(x+3),row},colors.line,5);
  }
}

}  // namespace hmi::ui
