#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <lvgl.h>

namespace hmi::ui {

enum class ThemeMode : std::uint8_t { kDark, kLight };
enum class ButtonVariant : std::uint8_t { kPrimary, kSecondary, kGhost };
enum class TextRole : std::uint8_t {
  kDisplay,
  kTitle,
  kBody,
  kMuted,
  kInverse,
  kAccent,
};

/** 한 테마 모드의 색 토큰(0xRRGGBB)이다. */
struct ThemePalette {
  std::uint32_t background;
  std::uint32_t header;
  std::uint32_t surface;
  std::uint32_t elevated;
  std::uint32_t border;
  std::uint32_t primary;
  std::uint32_t primary_pressed;
  std::uint32_t accent;
  std::uint32_t text;
  std::uint32_t muted;
  std::uint32_t success;
  std::uint32_t scrim;
};

/** 모드와 무관한 모서리 반경과 그림자 사용 여부다. */
struct ThemeShape {
  lv_coord_t header_radius = 18;
  lv_coord_t panel_radius = 18;
  lv_coord_t card_radius = 16;
  lv_coord_t button_radius = 8;
  lv_coord_t list_radius = 12;
  lv_coord_t dialog_radius = 20;
  // false면 머리줄·카드에 그림자를 그리지 않는다(평면 콘솔 디자인).
  bool soft_shadows = true;
};

/**
 * 앱이 테마에 주입하는 디자인 토큰이다. 값은 initialize 때 복사되므로 호출자가 수명을
 * 유지할 필요가 없다.
 */
struct ThemeTokens {
  ThemePalette dark;
  ThemePalette light;
  ThemeShape shape{};
};

/** 토큰을 주입하지 않은 앱이 쓰는 기본 토큰이다. */
[[nodiscard]] const ThemeTokens &default_theme_tokens() noexcept;

/**
 * 앱 수명 동안 유지되는 공통 UI 테마다.
 *
 * 스타일 객체를 참조하는 LVGL 위젯보다 오래 살아야 한다. set_mode는 LVGL을
 * 실행하는 태스크에서 호출하며, 위젯을 유지한 채 참조 중인 스타일을 갱신한다.
 */
class UiTheme {
 public:
  UiTheme() = default;
  UiTheme(const UiTheme &) = delete;
  UiTheme &operator=(const UiTheme &) = delete;

  bool initialize(ThemeMode mode = ThemeMode::kDark) noexcept;
  /** 앱 디자인 토큰으로 초기화한다. 토큰은 복사되며 set_mode 뒤에도 유지된다. */
  bool initialize(ThemeMode mode, const ThemeTokens &tokens) noexcept;
  bool set_mode(ThemeMode mode) noexcept;
  void reset() noexcept;
  ~UiTheme();

  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  [[nodiscard]] ThemeMode mode() const noexcept { return mode_; }
  [[nodiscard]] ThemeMode opposite_mode() const noexcept;
  [[nodiscard]] lv_color_t text_color() const noexcept;
  [[nodiscard]] lv_color_t accent_color() const noexcept;
  /** 현재 모드의 색 토큰이다. 화면이 테마 밖 요소(레일 등)를 같은 색으로 그릴 때 쓴다. */
  [[nodiscard]] const ThemePalette &palette() const noexcept;
  [[nodiscard]] const ThemeShape &shape() const noexcept { return tokens_.shape; }

  void apply_screen(lv_obj_t *object) noexcept;
  void apply_header(lv_obj_t *object) noexcept;
  void apply_surface(lv_obj_t *object) noexcept;
  void apply_card(lv_obj_t *object) noexcept;
  void apply_button(lv_obj_t *object, ButtonVariant variant) noexcept;
  void apply_label(lv_obj_t *label, TextRole role) noexcept;
  void apply_chip(lv_obj_t *object) noexcept;
  void apply_status(lv_obj_t *object) noexcept;
  void apply_list_item(lv_obj_t *object) noexcept;
  void apply_toast(lv_obj_t *object) noexcept;
  void apply_scrim(lv_obj_t *object) noexcept;
  void apply_dialog(lv_obj_t *object) noexcept;
  void apply_transparent(lv_obj_t *object) noexcept;

 private:
  enum class StyleId : std::size_t {
    kScreen,
    kHeader,
    kSurface,
    kCard,
    kCardPressed,
    kCardFocus,
    kButtonPrimary,
    kButtonPrimaryPressed,
    kButtonSecondary,
    kButtonSecondaryPressed,
    kButtonGhost,
    kButtonGhostPressed,
    kTextDisplay,
    kTextTitle,
    kTextBody,
    kTextMuted,
    kTextInverse,
    kTextAccent,
    kChip,
    kStatus,
    kListItem,
    kToast,
    kScrim,
    kDialog,
    kTransparent,
    kCount,
  };

  static constexpr std::size_t kStyleCount =
      static_cast<std::size_t>(StyleId::kCount);

  lv_style_t &style(StyleId id) noexcept;
  void configure() noexcept;

  std::array<lv_style_t, kStyleCount> styles_{};
  ThemeTokens tokens_ = default_theme_tokens();
  ThemeMode mode_ = ThemeMode::kDark;
  bool initialized_ = false;
};

static_assert(sizeof(UiTheme) <= 2048U,
              "UiTheme must remain a bounded style owner");

}  // namespace hmi::ui
