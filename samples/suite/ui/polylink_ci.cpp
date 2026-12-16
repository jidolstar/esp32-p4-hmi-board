#include "ui/polylink_ci.hpp"

#include <iterator>

#include "hmi/ui/layout.hpp"

namespace hmi::samples::suite {
namespace {

using namespace hmi::ui;

// _doc/polylink_ci/index.html의 CI 원색과 Samples 적용 기준을 따른다.
constexpr std::uint32_t kPeacock = 0x003F7DU;
constexpr std::uint32_t kPrussian = 0x17284FU;
constexpr std::uint32_t kCiGray = 0xE2E2E1U;
constexpr ThemeShape kShape{14, 14, 12, 12, 10, 18, false};

constexpr ThemeDefinition kThemes[] = {
    {kLightTheme, ThemeMode::kLight,
     {0xF2F4F6U, 0xFFFFFFU, 0xF8FAFCU, 0xFFFFFFU, 0xD6DEE8U,
      kPeacock, 0x002D59U, kPeacock, kPrussian, 0x4F4F4FU, 0x236F65U, 0x000000U,
      0xFFFFFFU, 0xFFFFFFU, 0x707882U, 0xE8EDF5U, 0xB82024U, 0xE1ECF8U, kPrussian}, kShape},
    {kDarkTheme, ThemeMode::kDark,
     {0x101010U, 0x181818U, 0x181818U, 0x202020U, 0x484848U,
      0x90C9F4U, 0x70B4E3U, 0x90C9F4U, 0xF1F1F1U, 0xBDBDBDU, 0x24624AU, 0x000000U,
      0x072440U, 0xFFFFFFU, 0x989898U, 0x303030U, 0xFFB4ACU, 0x243953U, 0xE3F1FFU}, kShape},
};

constexpr lv_coord_t kLogoWidth = 127;
constexpr lv_coord_t kLogoHeight = 24;
constexpr std::uint8_t kLogoPixels[] = {
#include "ui/polylink_logo_pixels.inc"
};
static_assert(sizeof(kLogoPixels) == kLogoWidth * kLogoHeight * LV_IMG_PX_SIZE_ALPHA_BYTE);
constexpr lv_img_dsc_t kLogo = [] {
  lv_img_dsc_t image{};
  image.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  image.header.w = kLogoWidth;
  image.header.h = kLogoHeight;
  image.data_size = sizeof(kLogoPixels);
  image.data = kLogoPixels;
  return image;
}();

}  // namespace

hmi::ui::ThemeDefinitions polylink_themes() noexcept {
  return {kThemes, std::size(kThemes)};
}

lv_obj_t *create_polylink_brand_tile(lv_obj_t *parent, hmi::ui::UiTheme &theme) noexcept {
  PanelLayout layout{151, 44};
  layout.flex = false;
  auto *tile = create_panel(parent, theme, PanelRole::plain, layout);
  if (!tile) return nullptr;
  auto *logo = lv_img_create(tile);
  if (!logo) {
    lv_obj_del(tile);
    return nullptr;
  }
  // 다크에서도 원본 컬러 로고의 밝은 보호 영역을 유지한다.
  lv_obj_set_style_bg_color(tile, lv_color_hex(kCiGray), 0);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(tile, 8, 0);
  lv_img_set_src(logo, &kLogo);
  lv_obj_center(logo);
  return tile;
}

}  // namespace hmi::samples::suite
