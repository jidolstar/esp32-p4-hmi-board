#include "hmi/ui/theme.hpp"

#include <iterator>

namespace hmi::ui {
namespace {

constexpr ThemePalette kDarkPalette{
    0x07111FU, 0x0B1B30U, 0x10243CU, 0x17314FU, 0x2A4968U, 0x6D5EF8U,
    0x5748E5U, 0x22D3EEU, 0xF7FAFFU, 0x9FB0C8U, 0x0F8F7DU, 0x020617U};
// 라이트 모드는 흰 surface 사이에서 계층이 보이도록 background,
// elevated, border에 단계적인 명도 차를 둔다.
constexpr ThemePalette kLightPalette{
    0xE7EDF5U, 0xFFFFFFU, 0xFFFFFFU, 0xF1F5F9U, 0xC4D1DEU, 0x5B5CE2U,
    0x4748C9U, 0x0891B2U, 0x162033U, 0x5F6B7AU, 0x087F6DU, 0x162033U};

// 토큰을 주입하지 않은 profile(sample-suite 등)의 화면이 바뀌지 않도록 기존 값과 같게 둔다.
constexpr ThemeTokens kDefaultTokens{kDarkPalette, kLightPalette, ThemeShape{}};

// Material 3의 중립 surface 계층을 화면·앱바·카드·대화상자 역할에 매핑한다.
// 중립 표면은 RGB565 변환 뒤에도 채널 값이 같도록 8 단위 밝기를 사용한다.
constexpr ThemeShape kMaterialShape{14, 14, 12, 12, 10, 18, false};
constexpr ThemeDefinition kMaterialThemes[] = {
    {kLightTheme, ThemeMode::kLight,
     {0xF0F0F0U, 0xF8F8F8U, 0xF8F8F8U, 0xFFFFFFU, 0xD8D8D8U, 0x00665BU,
      0x004C44U, 0x006257U, 0x1C1C1CU, 0x505050U, 0x256349U, 0x000000U,
      0xFFFFFFU, 0xFFFFFFU, 0x707070U, 0xE8E8E8U, 0xB3261EU, 0xBCEDE1U, 0x073B33U}, kMaterialShape},
    {kDarkTheme, ThemeMode::kDark,
     {0x101010U, 0x181818U, 0x181818U, 0x202020U, 0x484848U, 0x87D7C7U,
      0x68BBA9U, 0x90DACAU, 0xF1F1F1U, 0xBDBDBDU, 0x24624AU, 0x000000U,
      0x062F29U, 0xFFFFFFU, 0x989898U, 0x303030U, 0xF2B8B5U, 0x1C4038U, 0xC2EDE2U}, kMaterialShape},
};

lv_color_t color(std::uint32_t value) noexcept { return lv_color_hex(value); }

void set_panel(lv_style_t &style, std::uint32_t background,
               std::uint32_t border, lv_coord_t radius) noexcept {
  lv_style_set_bg_color(&style, color(background));
  lv_style_set_bg_opa(&style, LV_OPA_COVER);
  lv_style_set_border_color(&style, color(border));
  lv_style_set_border_width(&style, 1);
  lv_style_set_radius(&style, radius);
}

void set_button(lv_style_t &style, std::uint32_t background,
                std::uint32_t border, lv_coord_t radius) noexcept {
  set_panel(style, background, border, radius);
  // 상태별 외곽 두께가 달라 보이지 않도록 공통 버튼은 그림자와 outline을 쓰지 않는다.
  lv_style_set_shadow_width(&style, 0);
  lv_style_set_shadow_opa(&style, LV_OPA_TRANSP);
  lv_style_set_outline_width(&style, 0);
}

void set_pressed_background(lv_style_t &style, std::uint32_t background) noexcept {
  lv_style_set_bg_color(&style, color(background));
  // LVGL 기본 테마가 눌린 버튼을 확대하면 행이나 패널 경계에서 잘릴 수 있다.
  // 기본 grow를 덮어써 배경색만 바꾸고 크기와 위치를 유지한다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/extra/themes/default/lv_theme_default.c#L750-L759
  lv_style_set_transform_width(&style, 0);
  lv_style_set_transform_height(&style, 0);
}

void set_text(lv_style_t &style, const lv_font_t *font,
              std::uint32_t value) noexcept {
  lv_style_set_text_font(&style, font);
  lv_style_set_text_color(&style, color(value));
}

}  // namespace

const ThemeTokens &default_theme_tokens() noexcept { return kDefaultTokens; }

ThemeDefinitions material_theme_definitions() noexcept {
  return {kMaterialThemes, std::size(kMaterialThemes)};
}

const ThemeDefinition *ThemeDefinitions::find(ThemeId id) const noexcept {
  if (!data || id.empty()) return nullptr;
  for (std::size_t index = 0; index < size; ++index) {
    if (data[index].id == id) return &data[index];
  }
  return nullptr;
}

lv_style_t &UiTheme::style(StyleId id) noexcept {
  return styles_[static_cast<std::size_t>(id)];
}

bool UiTheme::initialize(ThemeMode mode) noexcept {
  return initialize(mode, kDefaultTokens);
}

bool UiTheme::initialize(ThemeMode mode, const ThemeTokens &tokens) noexcept {
  if (initialized_) {
    return false;
  }
  tokens_ = tokens;
  mode_ = mode;
  initialize_styles();
  return true;
}

bool UiTheme::initialize(ThemeDefinitions definitions, ThemeId initial) noexcept {
  const auto *light = definitions.find(kLightTheme);
  if (initialized_ || !light) return false;
  definitions_ = definitions;
  definition_ = definitions_.find(initial);
  if (!definition_) definition_ = light;
  mode_ = definition_->appearance;
  initialize_styles();
  return true;
}

void UiTheme::initialize_styles() noexcept {
  for (lv_style_t &entry : styles_) {
    lv_style_init(&entry);
  }
  initialized_ = true;
  configure();
}

bool UiTheme::set_theme(ThemeId id) noexcept {
  const auto *next = definitions_.find(id);
  if (!next) return false;
  if (definition_ == next) return true;
  definition_ = next;
  mode_ = next->appearance;
  refresh_styles();
  return true;
}

bool UiTheme::set_mode(ThemeMode mode) noexcept {
  if (!initialized_) {
    return initialize(mode);
  }
  if (definition_) return set_theme(mode == ThemeMode::kDark ? kDarkTheme : kLightTheme);
  if (mode_ == mode) {
    return true;
  }
  mode_ = mode;
  refresh_styles();
  return true;
}

void UiTheme::refresh_styles() noexcept {
  configure();
  // LVGL이 보관한 스타일 주소는 그대로 두고 공유 스타일 변경을 한 번에 알린다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/core/lv_obj_style.c#L142-L154
  lv_obj_report_style_change(nullptr);
}

void UiTheme::configure() noexcept {
  const ThemePalette &palette = this->palette();
  const ThemeShape &shape = this->shape();
  const bool shadows = shape.soft_shadows;
  const auto control_outline = definition_ ? palette.outline : palette.border;

  lv_style_t &screen = style(StyleId::kScreen);
  lv_style_set_bg_color(&screen, color(palette.background));
  lv_style_set_bg_opa(&screen, LV_OPA_COVER);
  lv_style_set_border_width(&screen, 0);
  lv_style_set_radius(&screen, 0);

  lv_style_t &header = style(StyleId::kHeader);
  set_panel(header, palette.header, palette.border, shape.header_radius);
  lv_style_set_shadow_color(&header, color(palette.background));
  lv_style_set_shadow_width(&header, shadows ? 22 : 0);
  lv_style_set_shadow_opa(&header, mode_ == ThemeMode::kDark ? LV_OPA_30
                                                             : LV_OPA_20);
  lv_style_set_shadow_ofs_y(&header, 8);

  lv_style_t &surface = style(StyleId::kSurface);
  set_panel(surface, palette.surface, palette.border, shape.panel_radius);

  set_panel(style(StyleId::kInput), palette.elevated, control_outline, shape.button_radius);
  auto &input_focus = style(StyleId::kInputFocus);
  lv_style_set_border_color(&input_focus, color(palette.accent));
  lv_style_set_border_width(&input_focus, 2);
  auto &input_error = style(StyleId::kInputError);
  lv_style_set_border_color(&input_error, color(palette.error));
  lv_style_set_border_width(&input_error, 2);

  lv_style_t &card = style(StyleId::kCard);
  set_panel(card, palette.elevated, palette.border, shape.card_radius);
  lv_style_set_shadow_color(&card, color(palette.background));
  lv_style_set_shadow_width(&card, shadows ? 18 : 0);
  lv_style_set_shadow_opa(&card, mode_ == ThemeMode::kDark ? LV_OPA_30
                                                           : LV_OPA_20);
  lv_style_set_shadow_ofs_y(&card, 7);

  lv_style_t &card_pressed = style(StyleId::kCardPressed);
  set_pressed_background(card_pressed, palette.background);
  lv_style_set_border_color(&card_pressed, color(palette.accent));
  lv_style_set_border_color(&style(StyleId::kCardFocus), color(palette.accent));

  auto &tonal_surface = style(StyleId::kTonalSurface);
  set_panel(tonal_surface, palette.tonal_container, palette.tonal_container, shape.panel_radius);
  lv_style_set_border_width(&tonal_surface, 0);

  lv_style_t &primary = style(StyleId::kButtonPrimary);
  set_button(primary, palette.primary, definition_ ? control_outline : palette.primary,
             shape.button_radius);
  lv_style_set_border_width(&primary, definition_ ? 0 : 1);

  lv_style_t &primary_pressed = style(StyleId::kButtonPrimaryPressed);
  set_pressed_background(primary_pressed, palette.primary_pressed);

  lv_style_t &secondary = style(StyleId::kButtonSecondary);
  set_button(secondary, palette.elevated, control_outline, shape.button_radius);
  lv_style_set_bg_opa(&secondary, definition_ ? LV_OPA_TRANSP : LV_OPA_COVER);

  lv_style_t &secondary_pressed = style(StyleId::kButtonSecondaryPressed);
  set_pressed_background(secondary_pressed, definition_ ? palette.surface_container_high : palette.border);
  lv_style_set_bg_opa(&secondary_pressed, LV_OPA_COVER);

  lv_style_t &ghost = style(StyleId::kButtonGhost);
  lv_style_set_bg_opa(&ghost, LV_OPA_TRANSP);
  lv_style_set_border_color(&ghost, color(control_outline));
  lv_style_set_border_width(&ghost, 1);
  lv_style_set_radius(&ghost, shape.button_radius);
  lv_style_set_shadow_width(&ghost, 0);
  lv_style_set_shadow_opa(&ghost, LV_OPA_TRANSP);
  lv_style_set_outline_width(&ghost, 0);

  lv_style_t &ghost_pressed = style(StyleId::kButtonGhostPressed);
  set_pressed_background(ghost_pressed, palette.elevated);
  lv_style_set_bg_opa(&ghost_pressed, LV_OPA_COVER);

  auto &tonal = style(StyleId::kButtonTonal);
  set_button(tonal, palette.tonal_container, palette.tonal_container, shape.button_radius);
  lv_style_set_border_width(&tonal, 0);
  set_pressed_background(style(StyleId::kButtonTonalPressed),
                         definition_ ? palette.surface_container_high : palette.elevated);

  auto &text = style(StyleId::kButtonText);
  set_button(text, palette.background, palette.border, shape.button_radius);
  lv_style_set_border_width(&text, 0);
  lv_style_set_bg_opa(&text, LV_OPA_TRANSP);
  auto &text_pressed = style(StyleId::kButtonTextPressed);
  set_pressed_background(text_pressed, definition_ ? palette.surface_container_high : palette.elevated);
  lv_style_set_bg_opa(&text_pressed, LV_OPA_COVER);

  lv_style_t &focus = style(StyleId::kButtonFocus);
  lv_style_set_outline_width(&focus, 2);
  lv_style_set_outline_pad(&focus, 1);
  lv_style_set_outline_color(&focus, color(palette.accent));
  lv_style_set_outline_opa(&focus, LV_OPA_COVER);
  lv_style_set_opa(&style(StyleId::kButtonDisabled), LV_OPA_40);

  lv_style_t &track = style(StyleId::kSliderTrack);
  lv_style_t &indicator = style(StyleId::kSliderIndicator);
  lv_style_t &knob = style(StyleId::kSliderKnob);
  set_panel(track, control_outline, control_outline, LV_RADIUS_CIRCLE);
  set_panel(style(StyleId::kSliderRail), palette.surface_container_high, control_outline, LV_RADIUS_CIRCLE);
  set_panel(indicator, palette.primary, palette.primary, LV_RADIUS_CIRCLE);
  set_panel(knob, palette.accent, palette.accent, LV_RADIUS_CIRCLE);
  lv_style_set_pad_all(&knob, 9);
  lv_style_set_arc_color(&style(StyleId::kSpinner), color(palette.accent));
  lv_style_set_border_color(&style(StyleId::kErrorOutline), color(palette.error));
  lv_style_set_border_width(&style(StyleId::kErrorOutline), 2);
  auto &selected = style(StyleId::kSelection);
  lv_style_set_bg_color(&selected, color(definition_ ? palette.surface_container_high : palette.elevated));
  lv_style_set_bg_opa(&selected, LV_OPA_COVER);
  lv_style_set_border_color(&selected, color(palette.accent));
  lv_style_set_border_width(&selected, 2);

  set_text(style(StyleId::kTextDisplay), &lv_font_montserrat_32, palette.text);
  set_text(style(StyleId::kTextTitle), &lv_font_montserrat_24, palette.text);
  set_text(style(StyleId::kTextBody), &lv_font_montserrat_16, palette.text);
  set_text(style(StyleId::kTextMuted), &lv_font_montserrat_16, palette.muted);
  set_text(style(StyleId::kTextInverse), &lv_font_montserrat_16, palette.on_primary);
  set_text(style(StyleId::kTextAccent), &lv_font_montserrat_16, palette.accent);
  set_text(style(StyleId::kTextOnSuccess), &lv_font_montserrat_16, palette.on_success);
  set_text(style(StyleId::kTextError), &lv_font_montserrat_16, palette.error);
  set_text(style(StyleId::kTextOnTonal), &lv_font_montserrat_16, palette.on_tonal_container);
  set_text(style(StyleId::kTextOnSnackbar), &lv_font_montserrat_16, palette.background);

  lv_style_t &chip = style(StyleId::kChip);
  set_panel(chip, palette.elevated, palette.border, 999);

  lv_style_t &status = style(StyleId::kStatus);
  set_panel(status, palette.elevated, palette.border, shape.list_radius);
  lv_style_set_border_side(&status, LV_BORDER_SIDE_LEFT);
  lv_style_set_border_width(&status, 4);
  lv_style_set_border_color(&status, color(palette.accent));

  set_panel(style(StyleId::kListItem), palette.elevated, palette.border,
            shape.list_radius);

  lv_style_t &toast = style(StyleId::kToast);
  set_panel(toast, palette.text, palette.text, shape.button_radius);
  lv_style_set_shadow_color(&toast, color(palette.background));
  lv_style_set_shadow_width(&toast, 22);
  lv_style_set_shadow_opa(&toast, LV_OPA_50);
  lv_style_set_shadow_ofs_y(&toast, 8);

  lv_style_t &scrim = style(StyleId::kScrim);
  lv_style_set_bg_color(&scrim, color(palette.scrim));
  lv_style_set_bg_opa(&scrim, LV_OPA_70);
  lv_style_set_border_width(&scrim, 0);
  lv_style_set_radius(&scrim, 0);

  lv_style_t &dialog = style(StyleId::kDialog);
  set_panel(dialog, definition_ ? palette.surface_container_high : palette.surface,
            palette.border, shape.dialog_radius);
  lv_style_set_shadow_color(&dialog, color(palette.scrim));
  lv_style_set_shadow_width(&dialog, 30);
  lv_style_set_shadow_opa(&dialog, LV_OPA_50);

  // 어두운 입력창은 표면과 키의 밝기로 경계를 만든다. 모드 키에는 보조색을 쓴다.
  for (const auto id : {StyleId::kInputDialog, StyleId::kKeyboardSurface, StyleId::kKeyboardKey,
                       StyleId::kKeyboardFunction, StyleId::kKeyboardSelected,
                       StyleId::kKeyboardSelectedCaption, StyleId::kKeyboardPressed}) {
    lv_style_reset(&style(id));
  }
  if (mode_ == ThemeMode::kDark) {
    lv_style_set_bg_color(&style(StyleId::kInputDialog), color(palette.surface));
    auto &deck = style(StyleId::kKeyboardSurface);
    lv_style_set_bg_color(&deck, color(palette.background));
    lv_style_set_bg_opa(&deck, LV_OPA_COVER);
    lv_style_set_radius(&deck, shape.button_radius + 2);

    const auto fill_key = [&](StyleId id, lv_color_t fill) {
      auto &key = style(id);
      lv_style_set_bg_color(&key, fill);
      lv_style_set_bg_opa(&key, LV_OPA_COVER);
      lv_style_set_radius(&key, shape.button_radius + 2);
      lv_style_set_border_width(&key, 0);
    };
    const auto ink = color(palette.text);
    const auto tonal_ink = color(palette.on_tonal_container);
    fill_key(StyleId::kKeyboardKey, lv_color_mix(ink, color(palette.elevated), LV_OPA_10));
    fill_key(StyleId::kKeyboardFunction,
             lv_color_mix(tonal_ink, color(palette.tonal_container), LV_OPA_20));
    fill_key(StyleId::kKeyboardSelected, color(palette.tonal_container));
    auto &selected = style(StyleId::kKeyboardSelected);
    lv_style_set_border_color(&selected, color(palette.accent));
    lv_style_set_border_width(&selected, 1);
    lv_style_set_text_color(&style(StyleId::kKeyboardSelectedCaption), tonal_ink);
    lv_style_set_bg_color(&style(StyleId::kKeyboardPressed),
                          lv_color_mix(ink, color(palette.elevated), LV_OPA_30));
    lv_style_set_bg_opa(&style(StyleId::kKeyboardPressed), LV_OPA_COVER);
  }

  lv_style_t &transparent = style(StyleId::kTransparent);
  lv_style_set_bg_opa(&transparent, LV_OPA_TRANSP);
  lv_style_set_border_width(&transparent, 0);
  lv_style_set_radius(&transparent, 0);
  lv_style_set_shadow_width(&transparent, 0);
}

ThemeMode UiTheme::opposite_mode() const noexcept {
  return mode_ == ThemeMode::kDark ? ThemeMode::kLight : ThemeMode::kDark;
}

const ThemePalette &UiTheme::palette() const noexcept {
  if (definition_) return definition_->palette;
  return mode_ == ThemeMode::kDark ? tokens_.dark : tokens_.light;
}

const ThemeShape &UiTheme::shape() const noexcept {
  return definition_ ? definition_->shape : tokens_.shape;
}

ThemeId UiTheme::theme_id() const noexcept {
  if (definition_) return definition_->id;
  return mode_ == ThemeMode::kDark ? kDarkTheme : kLightTheme;
}

lv_color_t UiTheme::text_color() const noexcept { return color(palette().text); }

lv_color_t UiTheme::accent_color() const noexcept { return color(palette().accent); }

void UiTheme::apply_screen(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kScreen), 0);
}

void UiTheme::apply_header(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kHeader), 0);
}

void UiTheme::apply_surface(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kSurface), 0);
}

void UiTheme::apply_input(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kInput), LV_PART_MAIN);
  lv_obj_add_style(object, &style(StyleId::kInputFocus), LV_STATE_USER_1);
  lv_obj_add_style(object, &style(StyleId::kInputError), LV_STATE_USER_2);
  lv_obj_add_style(object, &style(StyleId::kButtonDisabled), LV_STATE_DISABLED);
  if (definition_) lv_obj_add_style(object, &style(StyleId::kButtonFocus), LV_STATE_FOCUS_KEY);
}

void UiTheme::apply_card(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kCard), 0);
  lv_obj_add_style(object, &style(StyleId::kCardFocus), LV_STATE_FOCUS_KEY);
  lv_obj_add_style(object, &style(StyleId::kCardPressed), LV_STATE_PRESSED);
  if (definition_) lv_obj_add_style(object, &style(StyleId::kButtonFocus), LV_STATE_FOCUS_KEY);
}

void UiTheme::apply_tonal_surface(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kTonalSurface), 0);
}

void UiTheme::apply_button(lv_obj_t *object, ButtonVariant variant) noexcept {
  StyleId normal = StyleId::kButtonPrimary;
  StyleId pressed = StyleId::kButtonPrimaryPressed;
  if (variant == ButtonVariant::kSecondary) {
    normal = StyleId::kButtonSecondary;
    pressed = StyleId::kButtonSecondaryPressed;
  } else if (variant == ButtonVariant::kGhost) {
    normal = StyleId::kButtonGhost;
    pressed = StyleId::kButtonGhostPressed;
  } else if (variant == ButtonVariant::kTonal) {
    normal = StyleId::kButtonTonal;
    pressed = StyleId::kButtonTonalPressed;
  } else if (variant == ButtonVariant::kText || variant == ButtonVariant::kIcon) {
    normal = StyleId::kButtonText;
    pressed = StyleId::kButtonTextPressed;
  }
  lv_obj_add_style(object, &style(normal), 0);
  lv_obj_add_style(object, &style(pressed), LV_STATE_PRESSED);
  if (definition_) {
    lv_obj_add_style(object, &style(StyleId::kButtonFocus), LV_STATE_FOCUS_KEY);
    lv_obj_add_style(object, &style(StyleId::kButtonDisabled), LV_STATE_DISABLED);
  }
}

void UiTheme::apply_slider(lv_obj_t *object) noexcept {
  apply_meter(object);
  if (definition_) lv_obj_add_style(object, &style(StyleId::kSliderRail), LV_PART_MAIN);
  lv_obj_add_style(object, &style(StyleId::kSliderKnob), LV_PART_KNOB);
  lv_obj_add_style(object, &style(StyleId::kButtonDisabled), LV_STATE_DISABLED);
  if (definition_) lv_obj_add_style(object, &style(StyleId::kButtonFocus), LV_STATE_FOCUS_KEY);
}

void UiTheme::apply_meter(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kSliderTrack), LV_PART_MAIN);
  lv_obj_add_style(object, &style(StyleId::kSliderIndicator), LV_PART_INDICATOR);
}

void UiTheme::apply_selection(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kSelection), LV_STATE_CHECKED);
}

void UiTheme::apply_spinner(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kSpinner), LV_PART_INDICATOR);
}

void UiTheme::apply_error_outline(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kErrorOutline), LV_PART_MAIN);
}

void UiTheme::apply_label(lv_obj_t *label, TextRole role) noexcept {
  StyleId id = StyleId::kTextBody;
  switch (role) {
    case TextRole::kDisplay: id = StyleId::kTextDisplay; break;
    case TextRole::kTitle: id = StyleId::kTextTitle; break;
    case TextRole::kBody: id = StyleId::kTextBody; break;
    case TextRole::kMuted: id = StyleId::kTextMuted; break;
    case TextRole::kInverse: id = StyleId::kTextInverse; break;
    case TextRole::kAccent: id = StyleId::kTextAccent; break;
    case TextRole::kOnSuccess: id = StyleId::kTextOnSuccess; break;
    case TextRole::kError: id = StyleId::kTextError; break;
    case TextRole::kOnTonal: id = StyleId::kTextOnTonal; break;
    case TextRole::kOnSnackbar: id = StyleId::kTextOnSnackbar; break;
  }
  lv_obj_add_style(label, &style(id), 0);
}

void UiTheme::apply_chip(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kChip), 0);
}

void UiTheme::apply_status(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kStatus), 0);
}

void UiTheme::apply_list_item(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kListItem), 0);
}

void UiTheme::apply_toast(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kToast), 0);
}

void UiTheme::apply_scrim(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kScrim), 0);
}

void UiTheme::apply_dialog(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kDialog), 0);
}

void UiTheme::apply_input_dialog(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kInputDialog), 0);
}

void UiTheme::apply_keyboard_surface(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kKeyboardSurface), 0);
}

void UiTheme::apply_keyboard_key(lv_obj_t *key, lv_obj_t *caption, bool function, bool selected) noexcept {
  const auto id = selected ? StyleId::kKeyboardSelected :
      function ? StyleId::kKeyboardFunction : StyleId::kKeyboardKey;
  lv_obj_add_style(key, &style(id), 0);
  lv_obj_add_style(key, &style(StyleId::kKeyboardPressed), LV_STATE_PRESSED);
  if (selected) lv_obj_add_style(caption, &style(StyleId::kKeyboardSelectedCaption), 0);
}

void UiTheme::apply_keyboard_matrix(lv_obj_t *object) noexcept {
  apply_keyboard_surface(object);
  lv_obj_add_style(object, &style(StyleId::kTextBody), LV_PART_ITEMS);
  lv_obj_add_style(object, &style(StyleId::kKeyboardKey), LV_PART_ITEMS);
  const auto items = static_cast<lv_style_selector_t>(LV_PART_ITEMS);
  // LVGL 키보드는 선택 상태 외에도 일반 기능 키 구분에 CHECKED를 쓴다.
  lv_obj_add_style(object, &style(StyleId::kKeyboardFunction), items | LV_STATE_CHECKED);
  lv_obj_add_style(object, &style(StyleId::kKeyboardSelectedCaption), items | LV_STATE_CHECKED);
  lv_obj_add_style(object, &style(StyleId::kKeyboardPressed), items | LV_STATE_PRESSED);
}

void UiTheme::apply_transparent(lv_obj_t *object) noexcept {
  lv_obj_add_style(object, &style(StyleId::kTransparent), 0);
}

void UiTheme::reset() noexcept {
  if (!initialized_) {
    return;
  }
  for (lv_style_t &entry : styles_) {
    lv_style_reset(&entry);
  }
  initialized_ = false;
  definitions_ = {};
  definition_ = nullptr;
  mode_ = ThemeMode::kDark;
}

UiTheme::~UiTheme() { reset(); }

}  // namespace hmi::ui
