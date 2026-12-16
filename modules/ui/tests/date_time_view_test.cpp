#include <array>
#include <cassert>
#include <cstddef>
#include <cstring>

#include "hmi/ui/components.hpp"
#include "hmi/ui/date_time_view.hpp"

namespace {

using hmi::i18n::Locale;
using hmi::time::DateTimeValue;
using hmi::ui::DateTimeCaption;
using hmi::ui::DateTimeField;
using hmi::ui::DateTimeText;

DateTimeCaption caption(Locale locale, DateTimeText id) noexcept {
  switch (id) {
    case DateTimeText::current_title:
      return {locale == Locale::en_us ? "Device clock" : "Clock (KO)"};
    case DateTimeText::current_date_format:
      return {"%d/%m/%Y"};
    case DateTimeText::current_time_format:
      return {"%H:%M:%S"};
    case DateTimeText::rtc_unsupported:
      return {"No RTC"};
    case DateTimeText::action_apply:
      return {"Set device clock"};
    case DateTimeText::apply_partial:
      return {"Saved to system only"};
    default:
      return {""};
  }
}

lv_obj_t* find_label(lv_obj_t* root, const char* text) {
  if (lv_obj_check_type(root, &lv_label_class) &&
      std::strcmp(lv_label_get_text(root), text) == 0) {
    return root;
  }
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(root); ++index) {
    if (auto* found = find_label(lv_obj_get_child(root, index), text)) {
      return found;
    }
  }
  return nullptr;
}

std::size_t timer_count() {
  std::size_t count = 0;
  for (auto* timer = lv_timer_get_next(nullptr); timer; timer = lv_timer_get_next(timer)) {
    ++count;
  }
  return count;
}

unsigned verify_touch_targets(lv_obj_t* root) {
  unsigned buttons = 0;
  const auto children = lv_obj_get_child_cnt(root);
  for (std::uint32_t index = 0; index < children; ++index) {
    auto* child = lv_obj_get_child(root, index);
    if (!lv_obj_check_type(child, &lv_btn_class)) {
      buttons += verify_touch_targets(child);
      continue;
    }
    lv_area_t bounds{};
    lv_obj_get_coords(child, &bounds);
    assert(lv_area_get_width(&bounds) >= hmi::ui::kTouchTarget);
    assert(lv_area_get_height(&bounds) >= hmi::ui::kTouchTarget);
    for (std::uint32_t next = index + 1; next < children; ++next) {
      auto* sibling = lv_obj_get_child(root, next);
      if (!lv_obj_check_type(sibling, &lv_btn_class)) continue;
      lv_area_t other{};
      lv_obj_get_coords(sibling, &other);
      assert(bounds.x2 < other.x1 || other.x2 < bounds.x1 ||
             bounds.y2 < other.y1 || other.y2 < bounds.y1);
    }
    ++buttons;
  }
  return buttons;
}

void verify_view(lv_obj_t* parent) {
  hmi::time::DateTimeModel model;
  hmi::time::TimeSyncController controller;
  auto written = DateTimeValue{};
  hmi::time::TimeSyncPorts ports{};
  ports.system = {&written, [](void* context, const DateTimeValue& value) {
                    *static_cast<DateTimeValue*>(context) = value;
                    return true;
                  }, [](void*, DateTimeValue&) { return false; }};
  ports.network = {nullptr, [](void*) { return false; },
                   [](void*) -> std::uint32_t { return 0; }};
  ports.connectivity = {nullptr, [](void*) { return false; }};
  ports.update = hmi::time::date_time_model_sink(model);
  assert(controller.begin(ports, lv_tick_get()));
  const hmi::time::TimeRuntime time{&model, &controller};

  hmi::ui::UiTheme theme;
  assert(theme.initialize());
  hmi::ui::DateTimeView view;
  const hmi::ui::DateTimeViewContext context{&theme, &time, Locale::en_us, caption};
  const auto base_timers = timer_count();
  assert(view.mount(parent, context));
  lv_obj_update_layout(parent);
  assert(verify_touch_targets(parent) == 14U);
  assert(timer_count() == base_timers + 1);
  assert(find_label(parent, "Device clock"));
  assert(find_label(parent, "No RTC"));
  assert(view.set_draft({2028U, 2U, 29U, 23U, 59U, 59U}));
  assert(view.adjust(DateTimeField::year, 1));
  const DateTimeValue expected{2029U, 2U, 28U, 23U, 59U, 59U};
  assert(view.snapshot().draft == expected);
  view.set_locale(Locale::ko_kr);
  assert(find_label(parent, "Clock (KO)"));
  assert(view.snapshot().draft == expected);

  auto* apply_label = find_label(parent, "Set device clock");
  assert(apply_label);
  lv_event_send(lv_obj_get_parent(apply_label), LV_EVENT_SHORT_CLICKED, nullptr);
  assert(written == expected);
  assert(view.snapshot().last_apply == hmi::time::ManualApplyResult::applied_rtc_write_failed);
  assert(find_label(parent, "Saved to system only"));
  assert(find_label(parent, "28/02/2029"));

  view.destroy();
  assert(timer_count() == base_timers);
  assert(lv_obj_get_child_cnt(parent) == 0);
  assert(view.mount(parent, context));
  assert(timer_count() == base_timers + 1);
  assert(view.snapshot().draft == expected);
  assert(!view.snapshot().has_apply_result);
  view.destroy();
  assert(timer_count() == base_timers);
}

}  // namespace

int main() {
  lv_init();
  static std::array<lv_color_t, 1024> pixels{};
  lv_disp_draw_buf_t buffer{};
  lv_disp_draw_buf_init(&buffer, pixels.data(), nullptr, pixels.size());
  lv_disp_drv_t driver{};
  lv_disp_drv_init(&driver);
  driver.hor_res = 1024;
  driver.ver_res = 600;
  driver.draw_buf = &buffer;
  driver.flush_cb = [](lv_disp_drv_t* display, const lv_area_t*, lv_color_t*) {
    lv_disp_flush_ready(display);
  };
  auto* display = lv_disp_drv_register(&driver);
  assert(display);
  auto* parent = lv_obj_create(lv_scr_act());
  lv_obj_set_size(parent, LV_PCT(100), LV_PCT(100));
  verify_view(parent);
  lv_disp_remove(display);
}
