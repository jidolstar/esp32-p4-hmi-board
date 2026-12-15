#include <cassert>

#include "boards/jc1060p470c/internal/lvgl_pointer_timing.hpp"

namespace {
using hmi::boards::jc1060p470c::internal::LvglPointerTiming;
constexpr lv_coord_t kWidth = 120;
constexpr lv_coord_t kHeight = 80;
lv_color_t pixels[kWidth * kHeight];
unsigned flushes = 0;
unsigned clicks = 0;
LvglPointerTiming timing;
lv_timer_t* refresh = nullptr;
lv_indev_state_t state = LV_INDEV_STATE_RELEASED;

void flush(lv_disp_drv_t* driver, const lv_area_t*, lv_color_t*) {
  ++flushes;
  lv_disp_flush_ready(driver);
}

void read(lv_indev_drv_t*, lv_indev_data_t* data) {
  data->point = {38, 30};
  data->state = state;
  timing.submit(*data, refresh);
}

void sample(lv_indev_state_t next) {
  state = next;
  lv_tick_inc(10);
  lv_timer_handler();
}
}  // namespace

int main() {
  lv_init();
  lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer, pixels, nullptr, kWidth * kHeight);
  lv_disp_drv_t display_driver;
  lv_disp_drv_init(&display_driver);
  display_driver.hor_res = kWidth;
  display_driver.ver_res = kHeight;
  display_driver.draw_buf = &buffer;
  display_driver.flush_cb = flush;
  auto* display = lv_disp_drv_register(&display_driver);
  refresh = _lv_disp_get_refr_timer(display);
  lv_timer_set_period(refresh, 30);

  lv_indev_drv_t pointer_driver;
  lv_indev_drv_init(&pointer_driver);
  pointer_driver.type = LV_INDEV_TYPE_POINTER;
  pointer_driver.read_cb = read;
  auto* pointer = lv_indev_drv_register(&pointer_driver);
  lv_timer_set_period(pointer_driver.read_timer, 10);

  auto* button = lv_btn_create(lv_scr_act());
  lv_obj_set_pos(button, 20, 20);
  lv_obj_set_size(button, 40, 30);
  lv_obj_add_event_cb(button, [](lv_event_t*) { ++clicks; }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(button, [](lv_event_t* event) {
    lv_obj_invalidate(lv_event_get_target(event));
  }, LV_EVENT_PRESSED, nullptr);

  lv_refr_now(display);
  timing.resume(pointer, true);
  sample(LV_INDEV_STATE_PRESSED);
  sample(LV_INDEV_STATE_RELEASED);
  assert(clicks == 0);

  lv_timer_reset(refresh);
  const auto before = flushes;
  sample(LV_INDEV_STATE_PRESSED);
  assert(flushes > before);
  sample(LV_INDEV_STATE_RELEASED);
  assert(clicks == 1);
  const auto settled = flushes;
  sample(LV_INDEV_STATE_RELEASED);
  assert(flushes == settled);
  lv_indev_delete(pointer);
  lv_disp_remove(display);
}
