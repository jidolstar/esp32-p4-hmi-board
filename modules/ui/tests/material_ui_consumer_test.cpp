#include <array>
#include <cassert>
#include <cstring>

#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"

namespace {

using namespace hmi::ui;

struct Captions {
  const char *title;
  const char *description;
  const char *apply;
};

constexpr Captions kEnglish{"Service panel", "Check the selected device", "Apply"};
constexpr Captions kFrench{"Panneau de service", "Verifier le dispositif choisi", "Valider"};

void count_action(lv_event_t *event) {
  ++*static_cast<unsigned *>(lv_event_get_user_data(event));
}

void verify_consumer(lv_obj_t *screen, lv_coord_t width) {
  const auto defaults = material_theme_definitions();
  auto custom = *defaults.find(kDarkTheme);
  custom.id = "service.contrast";
  custom.palette.background = 0x000000U;
  const std::array themes{*defaults.find(kLightTheme), *defaults.find(kDarkTheme), custom};
  UiTheme theme;
  assert(theme.initialize({themes.data(), themes.size()}));
  assert(theme.theme_id() == kLightTheme);

  auto *root = create_panel(screen, theme, PanelRole::screen, {LV_PCT(100), LV_PCT(100), 16, 12});
  assert(root);
  auto *grid = create_card_grid(root, theme);
  assert(grid);
  lv_obj_update_layout(root);
  unsigned activations = 0;
  std::array<lv_obj_t *, 3> cards{};
  for (auto &card : cards) {
    card = create_navigation_card(grid, theme, count_action, &activations);
    assert(card);
    set_navigation_card_text(card, {kEnglish.title}, {kEnglish.description});
  }
  lv_obj_update_layout(grid);
  assert((lv_obj_get_y(cards[2]) == lv_obj_get_y(cards[0])) == (width == 1280));

  auto *form = create_panel(root, theme, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 8, 8});
  auto *navigation = create_navigation_row(form, theme, LV_SYMBOL_SETTINGS, count_action, &activations);
  assert(navigation);
  lv_obj_set_width(navigation, 280);
  set_navigation_row_text(navigation, {"Short title"}, {"Short detail"});
  lv_obj_update_layout(navigation);
  const auto compact_height = lv_obj_get_height(navigation);
  set_navigation_row_text(navigation, {"A title that must wrap when the translation is long"},
      {"Additional information goes on several lines when only a narrow column is available."});
  lv_obj_update_layout(navigation);
  assert(lv_obj_get_height(navigation) > compact_height);
  lv_area_t navigation_bounds{}, detail_bounds{};
  lv_obj_get_coords(navigation, &navigation_bounds);
  lv_obj_get_coords(lv_obj_get_child(navigation, 1), &detail_bounds);
  assert(detail_bounds.y2 < navigation_bounds.y2);
  auto *field = create_input_field(form, theme, 32);
  auto *actions = create_panel(form, theme, PanelRole::plain,
                               {LV_PCT(100), LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW});
  assert(field && actions);
  style_input_focus(field, theme, true);
  assert(lv_obj_get_style_border_color(field, LV_PART_MAIN).full == theme.accent_color().full);
  set_input_invalid(field, true);
  assert(lv_obj_get_style_border_color(field, LV_PART_MAIN).full ==
         lv_color_hex(theme.palette().error).full);
  assert(theme.set_theme(kDarkTheme));
  assert(lv_obj_get_style_border_color(field, LV_PART_MAIN).full ==
         lv_color_hex(theme.palette().error).full);
  set_input_invalid(field, false);
  style_input_focus(field, theme, false);
  assert(lv_obj_get_style_border_color(field, LV_PART_MAIN).full ==
         lv_color_hex(theme.palette().outline).full);
  assert(theme.set_theme(kLightTheme));
  constexpr std::array variants{ButtonVariant::kFilled, ButtonVariant::kTonal,
                                ButtonVariant::kOutlined, ButtonVariant::kText, ButtonVariant::kIcon};
  std::array<lv_obj_t *, variants.size()> buttons{};
  for (std::size_t index = 0; index < variants.size(); ++index) {
    const auto variant = variants[index];
    const auto action = create_action(actions, theme, {kEnglish.apply}, variant, count_action, &activations);
    assert(action);
    buttons[index] = action.button;
    lv_obj_update_layout(actions);
    assert(lv_obj_get_width(action.button) >= kTouchTarget && lv_obj_get_height(action.button) >= kTouchTarget);
    assert(lv_event_send(action.button, LV_EVENT_CLICKED, nullptr) == LV_RES_OK);
  }
  assert(activations == variants.size());

  auto *existing_api = create_button(actions, "+", theme, ButtonVariant::kOutlined,
                                      count_action, &activations, LV_EVENT_CLICKED);
  assert(existing_api);
  lv_obj_set_size(existing_api, 36, 40);
  lv_obj_update_layout(actions);
  assert(lv_obj_get_width(existing_api) == kTouchTarget && lv_obj_get_height(existing_api) == kTouchTarget);
  theme.apply_selection(existing_api);

  for (const auto &definition : themes) {
    assert(theme.set_theme(definition.id));
    for (std::size_t index = 0; index < variants.size(); ++index) {
      auto *button = buttons[index];
      const auto variant = variants[index];
      const bool filled = variant == ButtonVariant::kFilled || variant == ButtonVariant::kTonal;
      assert(lv_obj_get_style_bg_opa(button, LV_PART_MAIN) == (filled ? LV_OPA_COVER : LV_OPA_TRANSP));
      assert(lv_obj_get_style_border_width(button, LV_PART_MAIN) ==
             (variant == ButtonVariant::kOutlined ? 1 : 0));
      lv_obj_add_state(button, LV_STATE_PRESSED | LV_STATE_FOCUS_KEY);
      assert(lv_obj_get_style_bg_opa(button, LV_PART_MAIN) == LV_OPA_COVER);
      assert(lv_obj_get_style_outline_width(button, LV_PART_MAIN) == 2);
      lv_obj_clear_state(button, LV_STATE_PRESSED | LV_STATE_FOCUS_KEY);
      lv_obj_add_state(button, LV_STATE_DISABLED);
      assert(lv_obj_get_style_opa(button, LV_PART_MAIN) < LV_OPA_COVER);
      lv_obj_clear_state(button, LV_STATE_DISABLED);
    }
    lv_obj_add_state(existing_api, LV_STATE_CHECKED);
    assert(lv_obj_get_style_bg_opa(existing_api, LV_PART_MAIN) == LV_OPA_COVER);
    assert(lv_obj_get_style_bg_color(existing_api, LV_PART_MAIN).full ==
           lv_color_hex(definition.palette.surface_container_high).full);
    lv_obj_clear_state(existing_api, LV_STATE_CHECKED);
  }

  lv_textarea_set_text(field, "sensor-07");
  lv_textarea_set_cursor_pos(field, 3);
  for (int iteration = 0; iteration < 100; ++iteration) {
    auto dialog = show_confirmation(field, theme, {{kEnglish.title}, {kEnglish.description},
        {"Cancel"}, {kEnglish.apply}, count_action, count_action, &activations});
    assert(dialog);
    assert(theme.set_theme(custom.id));
    assert(lv_obj_get_style_bg_color(root, LV_PART_MAIN).full == lv_color_hex(custom.palette.background).full);
    set_navigation_card_text(cards[0], {kFrench.title}, {kFrench.description});
    dialog.set_text({kFrench.title}, {kFrench.description}, {"Annuler"}, {kFrench.apply});
    assert(std::strcmp(lv_label_get_text(dialog.title), kFrench.title) == 0);
    assert(std::strcmp(lv_textarea_get_text(field), "sensor-07") == 0);
    assert(lv_textarea_get_cursor_pos(field) == 3);
    dialog.close();
    assert(lv_obj_get_child_cnt(screen) == 1);
    assert(theme.set_theme(kLightTheme));
  }
  lv_obj_del(root);
  assert(lv_obj_get_child_cnt(screen) == 0);
}

}  // namespace

int main() {
  lv_init();
  std::array<lv_color_t, 1280> pixels{};
  lv_disp_draw_buf_t buffer{};
  lv_disp_draw_buf_init(&buffer, pixels.data(), nullptr, pixels.size());
  for (const auto width : {1024, 1280}) {
    lv_disp_drv_t driver{};
    lv_disp_drv_init(&driver);
    driver.hor_res = width;
    driver.ver_res = width == 1024 ? 600 : 800;
    driver.draw_buf = &buffer;
    driver.flush_cb = [](lv_disp_drv_t *display, const lv_area_t *, lv_color_t *) {
      lv_disp_flush_ready(display);
    };
    auto *display = lv_disp_drv_register(&driver);
    assert(display);
    verify_consumer(lv_disp_get_scr_act(display), width);
    lv_disp_remove(display);
  }
}
