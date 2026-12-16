#include <cassert>
#include <cstring>
#include <string>

#include "app.hpp"
#include "hmi/power/screen_power_controller.hpp"
#include "hmi/ui/screen_wake_guard.hpp"
#include "power/memory_screen_power_settings.hpp"
#include "sdl_lvgl_port.hpp"
#include "tests/window_test_mode.hpp"

namespace {

lv_obj_t* find_label(lv_obj_t* root, const char* text) {
  if (lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), text) == 0) return root;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(root); ++index) {
    if (auto* label = find_label(lv_obj_get_child(root, index), text)) return label;
  }
  return nullptr;
}

void click_label(const char* text, lv_event_code_t event, bool closes_menu = false) {
  auto* label = find_label(lv_scr_act(), text);
  assert(label);
  assert(lv_event_send(lv_obj_get_parent(label), event, nullptr) ==
         (closes_menu ? LV_RES_INV : LV_RES_OK));
  lv_tick_inc(260);
  lv_timer_handler();
}

void click_toggle(const char* title, const char* option) {
  auto* label = find_label(lv_scr_act(), title);
  assert(label);
  auto* caption = find_label(lv_obj_get_parent(label), option);
  assert(caption);
  assert(lv_event_send(lv_obj_get_parent(caption), LV_EVENT_SHORT_CLICKED, nullptr) == LV_RES_OK);
  lv_tick_inc(260);
  lv_timer_handler();
}

void verify_notice_layout(const char* text, const char* time_row) {
  auto* notice = find_label(lv_scr_act(), text);
  auto* time_label = find_label(lv_scr_act(), time_row);
  assert(notice && time_label);
  lv_obj_update_layout(lv_scr_act());
  lv_area_t card{}, notice_area{}, time_area{};
  lv_obj_get_content_coords(lv_obj_get_parent(notice), &card);
  lv_obj_get_coords(notice, &notice_area);
  lv_obj_get_coords(lv_obj_get_parent(time_label), &time_area);
  assert(notice_area.x1 >= card.x1 && notice_area.x2 <= card.x2);
  assert(notice_area.y1 >= card.y1 && notice_area.y2 < time_area.y1 && time_area.y2 <= card.y2);
}

void mouse(bool pressed, lv_point_t point) {
  SDL_Event event{};
  event.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.x = point.x;
  event.button.y = point.y;
  assert(SDL_PushEvent(&event) == 1);
}

void key(bool pressed, bool repeat = false) {
  SDL_Event event{};
  event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
  event.key.keysym.sym = SDLK_RETURN;
  event.key.keysym.scancode = SDL_SCANCODE_RETURN;
  event.key.repeat = repeat;
  assert(SDL_PushEvent(&event) == 1);
}

}  // namespace

int main(int argc, char** argv) {
  using namespace hmi::power;
  const bool compact = argc == 2 && std::strcmp(argv[1], "--compact") == 0;
  hmi::platform::windows::SdlLvglPort port;
  const bool visible = hmi::samples::suite::test::show_window();
  assert(port.begin("Power saving", visible, compact ? 1024 : 1280, compact ? 600 : 800));
  const auto capture = [&](const char* state) {
    if (const char* prefix = SDL_getenv("HMI_TEST_SCREENSHOT_PREFIX")) {
      const auto path = std::string(prefix) + state + (compact ? "-1024.bmp" : "-1280.bmp");
      lv_refr_now(nullptr);
      assert(port.save_screenshot(path.c_str()));
      if (visible) SDL_Delay(300);
    }
  };
  hmi::ui::ScreenWakeGuard guard;
  assert(guard.create());
  hmi::platform::windows::power::MemoryScreenPowerSettings settings;
  ScreenPowerController power;
  const BacklightModePort backlight{&port, [](void* context, BacklightMode mode) noexcept {
    return static_cast<hmi::platform::windows::SdlLvglPort*>(context)->set_backlight_override(
        mode == BacklightMode::off ? 0 : mode == BacklightMode::dimmed ? 1 : -1);
  }};
  PowerSavingPorts ports{};
  ports.backlight = backlight;
  ports.store = settings.store();
  ports.radio = {nullptr, [](void*, bool) noexcept { return true; }};
  ports.mcu_sleep = {nullptr, [](void*) noexcept { return true; },
                     [](void*) noexcept { return true; }};
  assert(power.begin(ports));
  hmi::profiles::AppContext context{};
  context.screen_power = &power;
  hmi::samples::suite::SampleSuiteApp app;
  assert(app.begin(context));
  click_label("Power Saving", LV_EVENT_CLICKED);
  auto* screen_title = find_label(lv_scr_act(), "Screen");
  assert(screen_title);
  constexpr const char* en_notice =
      "Wi-Fi turns off just before MCU sleep even if “Wi-Fi off with screen” is off.";
  constexpr const char* ko_notice =
      "‘화면 꺼지면 Wi-Fi 끄기’를 사용하지 않아도 MCU가 잠들기 직전에 Wi-Fi가 꺼집니다.";
  assert(!find_label(lv_scr_act(), en_notice));
  click_toggle("Use MCU sleep", "On");
  verify_notice_layout(en_notice, "MCU sleep after screen off");
  capture("-power-en-light");
  click_toggle("Wi-Fi off with screen", "On");
  assert(!find_label(lv_scr_act(), en_notice));
  click_toggle("Wi-Fi off with screen", "Off");
  click_label("한국어", LV_EVENT_CLICKED);
  assert(find_label(lv_scr_act(), "현재 화면") == screen_title);
  verify_notice_layout(ko_notice, "화면 꺼진 뒤 MCU 절전까지");
  click_label("테마 · 라이트", LV_EVENT_CLICKED);
  click_label("다크", LV_EVENT_CLICKED, true);
  assert(find_label(lv_scr_act(), "테마 · 다크"));
  verify_notice_layout(ko_notice, "화면 꺼진 뒤 MCU 절전까지");
  capture("-power-ko-dark");
  click_toggle("MCU 절전 사용", "사용 안 함");
  assert(!find_label(lv_scr_act(), ko_notice));
  if (compact) return 0;
  click_label("대시보드로 돌아가기", LV_EVENT_CLICKED);
  click_label("English", LV_EVENT_CLICKED);

  auto* basic = find_label(lv_scr_act(), "Basic");
  assert(basic);
  lv_obj_update_layout(lv_scr_act());
  lv_area_t bounds{};
  lv_obj_get_coords(basic, &bounds);
  const lv_point_t target{static_cast<lv_coord_t>((bounds.x1 + bounds.x2) / 2),
                         static_cast<lv_coord_t>((bounds.y1 + bounds.y2) / 2)};
  power.tick(61000);
  assert(power.snapshot().state == ScreenPowerState::dimmed);
  guard.set_active(true);
  mouse(true, target);
  assert(port.process_events());
  lv_tick_inc(50);
  lv_timer_handler();
  power.tick(lv_disp_get_inactive_time(nullptr));
  assert(power.snapshot().state == ScreenPowerState::awake);
  guard.set_active(false);
  mouse(false, target);
  assert(port.process_events());
  lv_tick_inc(50);
  lv_timer_handler();
  assert(find_label(lv_scr_act(), "Sample Dashboard"));
  mouse(true, target);
  mouse(false, target);
  assert(port.process_events());
  for (int i = 0; i < 3; ++i) {
    lv_tick_inc(50);
    lv_timer_handler();
  }
  assert(find_label(lv_scr_act(), "Count: 0"));

  unsigned delivered_keys = 0;
  port.set_text_input({&delivered_keys, nullptr, [](void* context, hmi::profiles::AppKey) {
                         ++*static_cast<unsigned*>(context);
                       }});
  power.sleep_now();
  assert(power.snapshot().state == ScreenPowerState::off);
  power.tick(5000);
  key(true);
  assert(port.process_events() && delivered_keys == 0);
  power.tick(lv_disp_get_inactive_time(nullptr));
  assert(power.snapshot().state == ScreenPowerState::awake);
  key(true, true);
  assert(port.process_events() && delivered_keys == 0);
  key(false);
  assert(port.process_events() && delivered_keys == 0);
  key(true);
  assert(port.process_events() && delivered_keys == 1);
  key(false);
  assert(port.process_events());

  mouse(true, target);
  mouse(false, target);
  assert(port.wait_for_wake() && port.process_events());

  SDL_Event quit{};
  quit.type = SDL_QUIT;
  assert(SDL_PushEvent(&quit) == 1);
  assert(!port.wait_for_wake() && !port.process_events());
}
