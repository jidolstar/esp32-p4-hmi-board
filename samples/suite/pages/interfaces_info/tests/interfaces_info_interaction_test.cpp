#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#include "app.hpp"
#include "pages/interfaces_info/interfaces_info_model.hpp"
#include "sdl_lvgl_port.hpp"
#include "tests/window_test_mode.hpp"

namespace {

using hmi::i18n::Locale;
using hmi::samples::suite::generated::TextId;
using hmi::samples::suite::generated::text;

lv_obj_t* find_label(lv_obj_t* object, std::string_view caption) {
  if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) {
    return nullptr;
  }
  if (lv_obj_check_type(object, &lv_label_class) &&
      caption == lv_label_get_text(object)) {
    return object;
  }
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(object); ++index) {
    if (auto* label = find_label(lv_obj_get_child(object, index), caption)) {
      return label;
    }
  }
  return nullptr;
}

lv_obj_t* visible_label(TextId id, Locale locale) {
  auto* label = find_label(lv_scr_act(), text(locale, id));
  if (!label) {
    std::fprintf(stderr, "Missing visible label: %s\n", text(locale, id).data());
  }
  assert(label != nullptr);
  return label;
}

void click_caption(std::string_view caption, bool closes_menu = false) {
  auto* label = find_label(lv_scr_act(), caption);
  assert(label);
  auto* button = lv_obj_get_parent(label);
  assert(lv_obj_check_type(button, &lv_btn_class));
  lv_obj_update_layout(lv_scr_act());
  lv_obj_scroll_to_view_recursive(button, LV_ANIM_OFF);
  assert(lv_event_send(button, LV_EVENT_CLICKED, nullptr) == (closes_menu ? LV_RES_INV : LV_RES_OK));
  lv_tick_inc(20U);
  lv_timer_handler();
  lv_obj_update_layout(lv_scr_act());
}

void click(TextId id, Locale locale, bool closes_menu = false) {
  click_caption(text(locale, id), closes_menu);
}

void verify_body(TextId id, Locale locale) {
  auto* label = visible_label(id, locale);
  auto* card = lv_obj_get_parent(label);
  auto* view = lv_obj_get_parent(card);
  lv_obj_scroll_to_view_recursive(label, LV_ANIM_OFF);
  lv_area_t label_bounds{};
  lv_area_t view_bounds{};
  lv_obj_get_coords(label, &label_bounds);
  lv_obj_get_content_coords(view, &view_bounds);
  assert(lv_label_get_long_mode(label) == LV_LABEL_LONG_WRAP);
  assert(lv_obj_get_style_text_line_space(label, 0) >= 5);
  assert(label_bounds.x1 >= view_bounds.x1 && label_bounds.x2 <= view_bounds.x2);
  assert(label_bounds.y2 >= view_bounds.y1 && label_bounds.y2 <= view_bounds.y2);
}

void verify_drag_reversal(lv_obj_t* list, lv_point_t start) {
  lv_indev_data_t sample{};
  sample.point = start;
  sample.state = LV_INDEV_STATE_PRESSED;
  lv_indev_drv_t driver;
  lv_indev_drv_init(&driver);
  driver.type = LV_INDEV_TYPE_POINTER;
  driver.user_data = &sample;
  driver.read_cb = [](lv_indev_drv_t* input, lv_indev_data_t* output) {
    *output = *static_cast<lv_indev_data_t*>(input->user_data);
  };
  auto* input = lv_indev_drv_register(&driver);
  assert(input != nullptr);
  lv_indev_read_timer_cb(driver.read_timer);
  sample.point.y -= 42;
  lv_indev_read_timer_cb(driver.read_timer);
  const auto displaced = lv_obj_get_scroll_y(list);
  assert(displaced > 0);
  sample.point.y += 24;
  lv_indev_read_timer_cb(driver.read_timer);
  assert(lv_obj_get_scroll_y(list) < displaced);
  sample.state = LV_INDEV_STATE_RELEASED;
  lv_indev_read_timer_cb(driver.read_timer);
  lv_indev_delete(input);
  lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
}

}  // namespace

int main(int argc, char** argv) {
  using hmi::samples::suite::InterfacesInfoModel;
  const bool compact = argc > 1 && std::strcmp(argv[1], "--compact") == 0;
  const int prefix_index = compact ? 2 : 1;
  const char* capture_prefix = argc > prefix_index ? argv[prefix_index] : nullptr;

  lv_init();
  auto lvgl = std::make_unique<hmi::platform::windows::SdlLvglPort>();
  const bool visible = hmi::samples::suite::test::show_window();
  assert(lvgl->begin("interfaces-info interaction", visible,
                     compact ? 1024 : 1280, compact ? 600 : 800));
  auto app = std::make_unique<hmi::samples::suite::SampleSuiteApp>();
  hmi::profiles::AppContext context{};
  context.host_name = "windows";
  context.board_id = compact ? "jc1060p470c" : "jc8012p4a1";
  InterfacesInfoModel model;
  model.set_board(context.board_id);
  const auto intro_id = model.intro();
  assert(app->begin(context));

  const auto capture = [&](const char* name) {
    if (capture_prefix) {
      lv_obj_invalidate(lv_scr_act());
      lv_refr_now(nullptr);
      const auto path = std::string(capture_prefix) + name + ".bmp";
      assert(lvgl->save_screenshot(path.c_str()));
    }
  };

  constexpr auto en = Locale::en_us;
  constexpr auto ko = Locale::ko_kr;
  click(TextId::dashboard_card_interfaces_info_title, en);
  auto* list_view = lv_obj_get_parent(visible_label(intro_id, en));
  auto* page_root = lv_obj_get_parent(list_view);
  lv_area_t root_bounds{};
  lv_area_t list_bounds{};
  lv_obj_get_coords(page_root, &root_bounds);
  lv_obj_get_coords(list_view, &list_bounds);
  assert(list_bounds.x1 == root_bounds.x1 && list_bounds.x2 == root_bounds.x2);
  auto* intro = visible_label(intro_id, en);
  lv_area_t intro_bounds{};
  lv_obj_get_coords(intro, &intro_bounds);
  verify_drag_reversal(list_view, {intro_bounds.x1, intro_bounds.y2});
  capture("-list-en-light");

  for (std::size_t index = 0; index < model.topic_count(); ++index) {
    const auto& topic = model.topic(index);
    auto* row = lv_obj_get_parent(visible_label(topic.title, en));
    auto* list = lv_obj_get_parent(lv_obj_get_parent(row));
    lv_obj_scroll_to_view_recursive(row, LV_ANIM_OFF);
    lv_area_t row_bounds{};
    lv_area_t list_bounds{};
    lv_obj_get_coords(row, &row_bounds);
    lv_obj_get_content_coords(list, &list_bounds);
    assert(row_bounds.y1 >= list_bounds.y1 && row_bounds.y2 <= list_bounds.y2);
    const auto list_scroll = lv_obj_get_scroll_y(list);
    click(topic.title, en);
    assert(find_label(lv_scr_act(), text(en, intro_id)) == nullptr);
    verify_body(topic.connection, en);
    verify_body(topic.usage, en);
    click(TextId::interfaces_back, en);
    visible_label(intro_id, en);
    assert(lv_obj_get_scroll_y(list) == list_scroll);
  }

  const auto& detail = model.topic(compact ? 4U : 5U);
  click(detail.title, en);
  capture("-detail-en-light");
  click_caption("Theme · Light");
  click(TextId::theme_dark, en, true);
  verify_body(detail.usage, en);
  capture("-detail-en-dark");
  click(TextId::locale_ko, ko);
  visible_label(detail.title, ko);
  verify_body(detail.connection, ko);
  verify_body(detail.usage, ko);
  capture("-detail-ko-dark");
  click_caption("테마 · 다크");
  click(TextId::theme_light, ko, true);
  verify_body(detail.usage, ko);
  capture("-detail-ko-light");

  click(TextId::interfaces_back, ko);
  visible_label(intro_id, ko);
  for (std::size_t index = 0; index < model.topic_count(); ++index) {
    const auto& topic = model.topic(index);
    click(topic.title, ko);
    verify_body(topic.connection, ko);
    verify_body(topic.usage, ko);
    click(TextId::interfaces_back, ko);
  }
  click(TextId::interfaces_back, ko);
  visible_label(TextId::dashboard_title, ko);
  click(TextId::dashboard_card_interfaces_info_title, ko);
  auto* reopened_intro = visible_label(intro_id, ko);
  assert(lv_obj_get_scroll_y(lv_obj_get_parent(reopened_intro)) == 0);
  capture("-list-ko-light");
  click(TextId::interfaces_back, ko);
  visible_label(TextId::dashboard_title, ko);
}
