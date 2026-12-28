#pragma once

#include <cassert>
#include <cstdio>
#include <string_view>
#include <vector>

#include "generated/text_catalog.hpp"
#include "hmi/goapi/go_data_service.hpp"
#include "hmi/ui/components.hpp"
#include "sdl_lvgl_port.hpp"

namespace hmi::apps::go::tests {
using generated::TextId;
using generated::text;
using i18n::Locale;
using hmi::platform::windows::SdlLvglPort;

inline void check_repository_font(lv_obj_t *label) {
  const auto *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
  for (const auto cp : {'\n', '\r'}) {
    lv_font_glyph_dsc_t glyph{};
    assert(lv_font_get_glyph_dsc(font, &glyph, cp, 'A'));
    assert(!glyph.adv_w && !glyph.box_w && !glyph.box_h && !glyph.is_placeholder);
    assert(!lv_font_get_glyph_bitmap(font, cp));
  }
  // 압축 글꼴은 다음 조회 때 같은 버퍼를 재사용하므로 픽셀을 먼저 복사한다.
  const auto bitmap = [font](std::uint32_t cp) {
    lv_font_glyph_dsc_t glyph{};
    assert(lv_font_get_glyph_dsc(font, &glyph, cp, 0));
    const auto *pixels = lv_font_get_glyph_bitmap(font, cp);
    assert(pixels && glyph.box_w && glyph.box_h && glyph.bpp == 2);
    const auto bytes = (glyph.box_w * glyph.box_h * glyph.bpp + 7) / 8;
    return std::vector<std::uint8_t>(pixels, pixels + bytes);
  };
  const auto missing = bitmap(U'□');
  assert(bitmap(0x10FFFF) == missing);
  for (const auto cp : {U'·', U'°', U'℃', U'L', U'량'}) assert(bitmap(cp) != missing);
}

inline lv_obj_t *find_label(lv_obj_t *node, std::string_view caption, const lv_font_t *font = nullptr) {
  if (lv_obj_has_flag(node, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(node, &lv_label_class) && (caption.empty() || caption == lv_label_get_text(node)) &&
      (!font || lv_obj_get_style_text_font(node, LV_PART_MAIN) == font)) return node;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(node); ++index) {
    if (auto *label = find_label(lv_obj_get_child(node, index), caption, font)) return label;
  }
  return nullptr;
}

inline lv_obj_t *require_label(TextId id, Locale locale) {
  lv_obj_update_layout(lv_scr_act());
  lv_obj_update_layout(lv_layer_top());
  auto *label = find_label(lv_scr_act(), text(locale, id));
  if (!label) label = find_label(lv_layer_top(), text(locale, id));
  if (!label) std::fprintf(stderr, "Missing label: %s\n", text(locale, id).data());
  assert(label);
  lv_area_t area{};
  lv_obj_get_coords(label, &area);
  assert(area.x1 >= 0 && area.y1 >= 0);
  assert(area.x2 < lv_disp_get_hor_res(nullptr) && area.y2 < lv_disp_get_ver_res(nullptr));
  return label;
}

inline lv_obj_t *button_for(TextId id, Locale locale) {
  auto *button = lv_obj_get_parent(require_label(id, locale));
  assert(lv_obj_check_type(button, &lv_btn_class));
  assert(lv_obj_get_width(button) >= hmi::ui::kTouchTarget);
  assert(lv_obj_get_height(button) >= hmi::ui::kTouchTarget);
  return button;
}

inline void pointer_at(SdlLvglPort &port, Uint32 type, int x, int y) {
  SDL_Event event{};
  event.type = type;
  if (type == SDL_MOUSEMOTION) {
    event.motion.x = x;
    event.motion.y = y;
  } else {
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
  }
  assert(SDL_PushEvent(&event) == 1 && port.process_events());
  SDL_Delay(LV_INDEV_DEF_READ_PERIOD + 5);
  port.tick();
}

inline void click_at(SdlLvglPort &port, lv_obj_t *object) {
  lv_area_t bounds{};
  lv_obj_get_coords(object, &bounds);
  const auto x = (bounds.x1 + bounds.x2) / 2;
  const auto y = (bounds.y1 + bounds.y2) / 2;
  pointer_at(port, SDL_MOUSEBUTTONDOWN, x, y);
  pointer_at(port, SDL_MOUSEBUTTONUP, x, y);
  SDL_Delay(8);
  port.tick();
}

inline void click(SdlLvglPort &port, TextId id, Locale locale) { click_at(port, button_for(id, locale)); }

inline void pump_data(SdlLvglPort &port, hmi::goapi::GoDataService &service) {
  for (unsigned i = 0; i < 9; ++i) {
    SDL_Delay(30);
    port.tick();
    service.tick(lv_tick_get());
  }
  lv_obj_update_layout(lv_scr_act());
}

inline void capture(SdlLvglPort &port, const char *scene) {
  const auto *prefix = SDL_getenv("HMI_TEST_SCREENSHOT_PREFIX");
  if (!prefix) return;
  char path[512]{};
  const int length = std::snprintf(path, sizeof(path), "%s-%s-%d.bmp", prefix, scene,
                                   static_cast<int>(lv_disp_get_hor_res(nullptr)));
  assert(length > 0 && static_cast<std::size_t>(length) < sizeof(path));
  lv_refr_now(nullptr);
  assert(port.save_screenshot(path));
}

}  // namespace hmi::apps::go::tests
