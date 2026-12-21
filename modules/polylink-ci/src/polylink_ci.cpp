#include "hmi/brand/polylink_ci.hpp"

#include <iterator>

#include "hmi/ui/layout.hpp"

namespace hmi::brand {
namespace {

using namespace hmi::ui;

// _doc/polylink_ci/index.html의 CI 원색을 사용한다.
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
#include "polylink_logo_pixels.inc"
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

constexpr std::uint8_t kMarkPixels[] = {
#include "polylink_mark_pixels.inc"
};
static_assert(sizeof(kMarkPixels) == 29 * 29 * LV_IMG_PX_SIZE_ALPHA_BYTE);
constexpr lv_img_dsc_t kMark = [] {
  lv_img_dsc_t image{};
  image.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  image.header.w = 29;
  image.header.h = 29;
  image.data_size = sizeof(kMarkPixels);
  image.data = kMarkPixels;
  return image;
}();

constexpr lv_coord_t kGoWidth = 220;
constexpr lv_coord_t kGoHeight = 28;
constexpr std::uint8_t kGoPixels[] = {
#include "polylink_go_pixels.inc"
};
static_assert(sizeof(kGoPixels) == kGoWidth * kGoHeight * LV_IMG_PX_SIZE_ALPHA_BYTE);
constexpr lv_img_dsc_t kGo = [] {
  lv_img_dsc_t image{};
  image.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  image.header.w = kGoWidth;
  image.header.h = kGoHeight;
  image.data_size = sizeof(kGoPixels);
  image.data = kGoPixels;
  return image;
}();

lv_obj_t *create_tile(lv_obj_t *parent, UiTheme &theme, PanelLayout layout,
                      const lv_img_dsc_t &image, std::uint32_t background, lv_coord_t radius) noexcept {
  layout.flex = false;
  auto *tile = create_panel(parent, theme, PanelRole::plain, layout);
  if (!tile) return nullptr;
  auto *logo = lv_img_create(tile);
  if (!logo) {
    lv_obj_del(tile);
    return nullptr;
  }
  // 다크에서도 원본 컬러 로고의 밝은 보호 영역을 유지한다.
  lv_obj_set_style_bg_color(tile, lv_color_hex(background), 0);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(tile, radius, 0);
  lv_img_set_src(logo, &image);
  lv_obj_center(logo);
  return tile;
}

}  // namespace

hmi::ui::ThemeDefinitions polylink_themes() noexcept {
  return {kThemes, std::size(kThemes)};
}

lv_obj_t *create_polylink_brand_tile(lv_obj_t *parent, hmi::ui::UiTheme &theme) noexcept {
  return create_tile(parent, theme, {151, 44}, kLogo, kCiGray, 8);
}

lv_obj_t *create_polylink_go_wordmark(lv_obj_t *parent) noexcept {
  if (!parent) return nullptr;
  auto *image = lv_img_create(parent);
  if (image) lv_img_set_src(image, &kGo);
  return image;
}

lv_obj_t *create_polylink_mark(lv_obj_t *parent, hmi::ui::UiTheme &theme) noexcept {
  return create_tile(parent, theme, {48, 48}, kMark, 0xFFFFFFU, 11);
}

}  // namespace hmi::brand
