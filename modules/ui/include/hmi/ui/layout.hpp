#pragma once

#include "hmi/ui/theme.hpp"

namespace hmi::ui {

enum class PanelRole { plain, screen, header, surface, card, status, list_item, tonal, input };

struct PanelLayout {
  lv_coord_t width = LV_PCT(100);
  lv_coord_t height = LV_SIZE_CONTENT;
  lv_coord_t padding = 0;
  lv_coord_t gap = 0;
  lv_flex_flow_t flow = LV_FLEX_FLOW_COLUMN;
  lv_flex_align_t main_align = LV_FLEX_ALIGN_START;
  lv_flex_align_t cross_align = LV_FLEX_ALIGN_START;
  std::uint8_t grow = 0;
  bool scroll = false;
  bool flex = true;
};

/** 테마와 flex 배치를 적용한다. 위젯은 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_panel(lv_obj_t *parent, UiTheme &theme, PanelRole role,
                                     const PanelLayout &layout = {}) noexcept;

/** 가용 폭을 기준으로 최대 3열까지 카드 폭을 갱신하는 세로 스크롤 영역이다. */
[[nodiscard]] lv_obj_t *create_card_grid(lv_obj_t *parent, UiTheme &theme) noexcept;

}  // namespace hmi::ui
