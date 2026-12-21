#pragma once

#include "hmi/ui/font_repository.hpp"

namespace hmi::ui {

/** 분할 글꼴을 한 LVGL 글꼴로 연결한다. 저장소와 이 객체는 표시 레이블보다 오래 유지한다. */
class RepositoryFont {
 public:
  explicit RepositoryFont(FontRepository &repository, lv_coord_t height) noexcept {
    font_.dsc = &repository;
    font_.line_height = height;
    font_.base_line = height / 5;
    font_.get_glyph_dsc = [](const lv_font_t *font, lv_font_glyph_dsc_t *glyph,
                             std::uint32_t cp, std::uint32_t) {
      const auto resolved = repository_for(font).resolve(cp);
      return resolved.font &&
             resolved.font->get_glyph_dsc(resolved.font, glyph, resolved.rendered_codepoint, 0);
    };
    font_.get_glyph_bitmap = [](const lv_font_t *font, std::uint32_t cp) -> const std::uint8_t * {
      const auto resolved = repository_for(font).resolve(cp);
      return resolved.font ? resolved.font->get_glyph_bitmap(resolved.font, resolved.rendered_codepoint) : nullptr;
    };
  }

  const lv_font_t *get() const noexcept { return &font_; }

 private:
  static FontRepository &repository_for(const lv_font_t *font) noexcept {
    return *const_cast<FontRepository *>(static_cast<const FontRepository *>(font->dsc));
  }
  lv_font_t font_{};
};

}  // namespace hmi::ui
