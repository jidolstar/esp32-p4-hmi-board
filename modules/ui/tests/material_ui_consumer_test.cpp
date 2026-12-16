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
  auto *field = create_input_field(form, theme, 32);
  auto *actions = create_panel(form, theme, PanelRole::plain,
                               {LV_PCT(100), LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW});
  assert(field && actions);
  constexpr std::array variants{ButtonVariant::kFilled, ButtonVariant::kTonal,
                                ButtonVariant::kOutlined, ButtonVariant::kText, ButtonVariant::kIcon};
  for (auto variant : variants) {
    const auto action = create_action(actions, theme, {kEnglish.apply}, variant, count_action, &activations);
    assert(action);
    lv_obj_update_layout(actions);
    assert(lv_obj_get_width(action.button) >= kTouchTarget && lv_obj_get_height(action.button) >= kTouchTarget);
    assert(lv_event_send(action.button, LV_EVENT_CLICKED, nullptr) == LV_RES_OK);
  }
  assert(activations == variants.size());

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
