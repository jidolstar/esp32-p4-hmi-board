#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "app.hpp"
#include "connectivity/virtual_wifi_ap.hpp"
#include "connectivity/virtual_wifi_sta.hpp"
#include "generated/text_catalog.hpp"
#include "hmi/connectivity/wifi_ap_web_controller.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/storage/storage_access_controller.hpp"
#include "hmi/ui/components.hpp"
#include "level_settings_adapter.hpp"
#include "page_registry.hpp"
#include "sdl_lvgl_port.hpp"
#include "tests/window_test_mode.hpp"
#include "hmi/brand/polylink_ci.hpp"
#include "storage/virtual_storage_access.hpp"
#include "time/virtual_time_sync_ports.hpp"

namespace {

using hmi::platform::windows::SdlLvglPort;

lv_obj_t *find_label(lv_obj_t *root, const char *text) {
  if (lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) {
    return nullptr;
  }
  if (lv_obj_check_type(root, &lv_label_class) &&
      std::strcmp(lv_label_get_text(root), text) == 0) {
    return root;
  }
  const auto children = lv_obj_get_child_cnt(root);
  for (std::uint32_t index = 0; index < children; ++index) {
    if (auto *label = find_label(lv_obj_get_child(root, index), text)) {
      return label;
    }
  }
  return nullptr;
}

void pump(SdlLvglPort &port, unsigned ms = 35) {
  SDL_Delay(ms);
  port.tick();
}

bool pointer(SdlLvglPort &port, Uint32 type, int x, int y) {
  SDL_Event event{};
  event.type = type;
  if (type == SDL_MOUSEMOTION) {
    event.motion.x = x;
    event.motion.y = y;
  } else {
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
  }
  if (SDL_PushEvent(&event) != 1 || !port.process_events()) {
    return false;
  }
  pump(port);
  return true;
}

bool click(SdlLvglPort &port, int x, int y, unsigned hold_ms = 0) {
  if (!pointer(port, SDL_MOUSEBUTTONDOWN, x, y)) {
    return false;
  }
  if (hold_ms) {
    pump(port, hold_ms);
  }
  if (!pointer(port, SDL_MOUSEBUTTONUP, x, y)) {
    return false;
  }
  pump(port, 5);
  return true;
}

bool click_label_on(SdlLvglPort &port, lv_obj_t *root, const char *text,
                    unsigned hold_ms = 0) {
  lv_obj_update_layout(root);
  auto *label = find_label(root, text);
  if (label == nullptr) {
    return false;
  }
  lv_area_t bounds{};
  lv_obj_get_coords(label, &bounds);
  return bounds.x1 >= 0 && bounds.y1 >= 0 &&
         bounds.x2 < lv_disp_get_hor_res(nullptr) &&
         bounds.y2 < lv_disp_get_ver_res(nullptr) &&
         click(port, (bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2, hold_ms);
}

bool click_label(SdlLvglPort &port, const char *text, unsigned hold_ms = 0) {
  return click_label_on(port, lv_scr_act(), text, hold_ms);
}

bool select_theme(SdlLvglPort &port, const char *current, const char *choice) {
  return click_label(port, current) && click_label(port, choice);
}

bool capture_scene(SdlLvglPort &port, const char *scene) {
  const char *prefix = SDL_getenv("HMI_TEST_SCREENSHOT_PREFIX");
  if (prefix == nullptr) {
    return true;
  }
  char path[512]{};
  std::snprintf(path, sizeof(path), "%s-%s-%d.bmp", prefix, scene,
                static_cast<int>(lv_disp_get_hor_res(nullptr)));
  lv_refr_now(nullptr);
  return port.save_screenshot(path);
}

bool click_with_stable_press(SdlLvglPort &port, lv_obj_t *screen, const char *caption,
                             const char *scene) {
  lv_obj_update_layout(screen);
  auto *label = find_label(screen, caption);
  if (!label) {
    return false;
  }
  auto *button = lv_obj_get_parent(label);
  lv_area_t before{};
  lv_obj_get_coords(button, &before);
  const auto resting_color = lv_obj_get_style_bg_color(button, LV_PART_MAIN);
  const int x = (before.x1 + before.x2) / 2;
  const int y = (before.y1 + before.y2) / 2;
  if (!pointer(port, SDL_MOUSEBUTTONDOWN, x, y)) {
    return false;
  }
  pump(port, 150);
  lv_area_t pressed{};
  lv_obj_get_coords(button, &pressed);
  const bool captured = capture_scene(port, scene);
  const bool stable = lv_obj_has_state(button, LV_STATE_PRESSED) &&
                      lv_obj_get_style_bg_color(button, LV_PART_MAIN).full != resting_color.full &&
                      lv_obj_get_style_transform_width(button, LV_PART_MAIN) == 0 &&
                      lv_obj_get_style_transform_height(button, LV_PART_MAIN) == 0 &&
                      pressed.x1 == before.x1 && pressed.y1 == before.y1 &&
                      pressed.x2 == before.x2 && pressed.y2 == before.y2;
  if (!stable) {
    std::fprintf(stderr, "Pressed button geometry or feedback changed unexpectedly for %s.\n",
                 caption);
  }
  const bool released = pointer(port, SDL_MOUSEBUTTONUP, x, y);
  pump(port, 5);
  return released && captured && stable;
}

bool verify_dashboard_layout(lv_obj_t *screen) {
  lv_obj_update_layout(screen);
  constexpr const char *demos[] = {
      "Basic", "UI Basics", "Text Input", "MQTT Data", "WAV Sounds", "Camera & Gallery"};
  constexpr const char *settings[] = {
      "Wi-Fi Settings", "Wi-Fi AP Web Control", "Display & Audio", "Power Saving",
      "SD Storage", "Date & Time", "Interface Information"};
  auto *demo_heading = find_label(screen, "Feature demos");
  auto *settings_heading = find_label(screen, "Device settings");
  if (!demo_heading || !settings_heading) return false;
  auto *demo_band = lv_obj_get_parent(demo_heading);
  auto *settings_band = lv_obj_get_parent(settings_heading);
  lv_area_t demo_bounds{}, settings_bounds{};
  lv_obj_get_coords(demo_band, &demo_bounds);
  lv_obj_get_coords(settings_band, &settings_bounds);
  if (demo_bounds.y1 != settings_bounds.y1 || demo_bounds.x2 >= settings_bounds.x1) return false;

  const auto verify_rows = [&](lv_obj_t *band, const auto &titles) {
    auto *section = lv_obj_get_parent(band);
    lv_area_t previous{};
    lv_obj_get_coords(band, &previous);
    for (const auto *caption : titles) {
      auto *title = find_label(screen, caption);
      if (!title) return false;
      auto *row = lv_obj_get_parent(title);
      lv_area_t bounds{}, title_bounds{}, description{}, arrow{};
      lv_obj_get_coords(row, &bounds);
      lv_obj_get_coords(title, &title_bounds);
      lv_obj_get_coords(lv_obj_get_child(row, 1), &description);
      lv_obj_get_coords(lv_obj_get_child(row, 2), &arrow);
      if (lv_obj_get_parent(row) != section || bounds.y1 <= previous.y2 ||
          bounds.x1 != previous.x1 || bounds.x2 != previous.x2 ||
          bounds.x2 >= lv_disp_get_hor_res(nullptr) ||
          lv_area_get_height(&bounds) < hmi::ui::kTouchTarget ||
          title_bounds.y2 >= description.y1 || description.y2 > bounds.y2 ||
          description.x2 >= arrow.x1) {
        std::fprintf(stderr, "Invalid navigation row layout for %s.\n", caption);
        return false;
      }
      previous = bounds;
    }
    return true;
  };
  auto *viewport = lv_obj_get_parent(lv_obj_get_parent(demo_band));
  const bool has_overflow = lv_obj_get_scroll_bottom(viewport) > 0;
  return has_overflow == (lv_disp_get_ver_res(nullptr) == 600) &&
         verify_rows(demo_band, demos) && verify_rows(settings_band, settings);
}

bool verify_dashboard_drag(SdlLvglPort &port, lv_obj_t *screen) {
  auto *label = find_label(screen, "Wi-Fi Settings");
  if (!label) return false;
  auto *card = lv_obj_get_parent(label);
  auto *viewport = lv_obj_get_parent(lv_obj_get_parent(card));
  lv_area_t bounds{};
  lv_obj_get_coords(card, &bounds);
  const int x = (bounds.x1 + bounds.x2) / 2;
  const int y = bounds.y1 + 40;
  const bool has_overflow = lv_obj_get_scroll_bottom(viewport) > 0;
  const bool dragged = pointer(port, SDL_MOUSEBUTTONDOWN, x, y) &&
      pointer(port, SDL_MOUSEMOTION, x, y - 35) &&
      pointer(port, SDL_MOUSEMOTION, x, y - 100) &&
      pointer(port, SDL_MOUSEBUTTONUP, x, y - 100);
  pump(port, 5);
  const bool scrolled = dragged && find_label(screen, "Sample Dashboard") &&
      (!has_overflow || lv_obj_get_scroll_y(viewport) > 0);
  lv_obj_scroll_to_y(viewport, 0, LV_ANIM_OFF);
  lv_obj_update_layout(viewport);
  return scrolled;
}

bool verify_keyboard_targets(lv_obj_t *screen) {
  auto *key_label = find_label(screen, "1");
  if (!key_label) return false;
  auto *keyboard = lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(key_label)));
  if (lv_obj_get_child_cnt(keyboard) != 5) return false;
  for (std::uint32_t row_index = 0; row_index < 5; ++row_index) {
    auto *row = lv_obj_get_child(keyboard, row_index);
    lv_coord_t previous_right = -1;
    for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(row); ++index) {
      auto *key = lv_obj_get_child(row, index);
      lv_area_t bounds{};
      lv_obj_get_coords(key, &bounds);
      if (lv_area_get_width(&bounds) < hmi::ui::kTouchTarget ||
          lv_area_get_height(&bounds) < hmi::ui::kTouchTarget ||
          bounds.x1 <= previous_right || bounds.x2 >= lv_disp_get_hor_res(nullptr) ||
          bounds.y2 >= lv_disp_get_ver_res(nullptr)) return false;
      previous_right = bounds.x2;
    }
  }
  return true;
}

bool verify_basic(SdlLvglPort &port, lv_obj_t *screen) {
  if (!click_with_stable_press(port, screen, "Basic", "dashboard-card-pressed") ||
      !find_label(screen, "HMI Sample") ||
      !find_label(screen, "Count: 0") ||
      !click_with_stable_press(port, screen, "Tap", "primary-button-pressed") ||
      !find_label(screen, "Count: 1") ||
      !click_label(port, "Tap") || !find_label(screen, "Count: 2") ||
      !click_label(port, "Tap") || !capture_scene(port, "basic")) {
    return false;
  }
  auto *count = find_label(screen, "Count: 3");
  return count && select_theme(port, "Theme · Light", "Dark") && find_label(screen, "Count: 3") == count &&
         capture_scene(port, "basic-dark") && select_theme(port, "Theme · Dark", "Light") &&
         click(port, 4, 4) && find_label(screen, "Count: 3") == count &&
         click_label(port, "Back to Dashboard") && !find_label(screen, "HMI Sample");
}

bool scroll_list(SdlLvglPort &port, lv_obj_t *screen) {
  lv_obj_update_layout(screen);
  auto *heading = find_label(screen, "Scrollable list");
  if (!heading) {
    return false;
  }
  auto *panel = lv_obj_get_parent(heading);
  lv_area_t area{};
  lv_obj_get_coords(panel, &area);
  const int x = (area.x1 + area.x2) / 2;
  const int y = area.y2 - 28;
  return pointer(port, SDL_MOUSEBUTTONDOWN, x, y) &&
         pointer(port, SDL_MOUSEMOTION, x, y - 70) &&
         pointer(port, SDL_MOUSEMOTION, x, y - 145) &&
         pointer(port, SDL_MOUSEBUTTONUP, x, y - 145) &&
         lv_obj_get_scroll_y(panel) > 0;
}

bool choose_dialog(SdlLvglPort &port, lv_obj_t *screen, bool confirm) {
  return find_label(screen, "Confirm action") &&
         click_label(port, confirm ? "Confirm" : "Cancel") &&
         !find_label(screen, "Confirm action") &&
         find_label(screen, confirm ? "Action confirmed" : "Action cancelled");
}

bool verify_ui_basics(SdlLvglPort &port, lv_obj_t *screen) {
  if (!click_label(port, "UI Basics") || !find_label(screen, "Controls") ||
      !click_label(port, "Press") || !click_label(port, "Press and hold", 500) ||
      !find_label(screen, "Presses: 1   Long presses: 1") || !capture_scene(port, "ui-basics") ||
      !scroll_list(port, screen)) {
    return false;
  }
  auto *heading = find_label(screen, "Scrollable list");
  auto *list = lv_obj_get_parent(heading);
  // 드래그 끝의 탄성 영역을 벗어난 위치에서 정지한 뒤 전환 전후를 비교한다.
  lv_anim_del(list, nullptr);
  const auto end = lv_obj_get_scroll_y(list) + lv_obj_get_scroll_bottom(list);
  lv_obj_scroll_to_y(list, end / 2, LV_ANIM_OFF);
  const auto offset = lv_obj_get_scroll_y(list);
  if (offset <= 0 || !select_theme(port, "Theme · Light", "Dark") || find_label(screen, "Scrollable list") != heading ||
      lv_obj_get_scroll_y(list) != offset) {
    std::fprintf(stderr, "UI Basics theme switch changed the scroll position (%d to %d).\n",
                 static_cast<int>(offset), static_cast<int>(lv_obj_get_scroll_y(list)));
    return false;
  }
  if (!capture_scene(port, "ui-basics-dark") ||
      !click_label(port, "Open dialog") || !capture_scene(port, "dialog-dark") ||
      !choose_dialog(port, screen, false) ||
      !click_label(port, "Open dialog") || !choose_dialog(port, screen, true) ||
      !click_label(port, "Show toast") || !find_label(screen, "Toast shown")) {
    return false;
  }
  pump(port, 1250);
  if (find_label(screen, "Toast shown") || !find_label(screen, "Toast dismissed") ||
      !click_label(port, "Show toast") || !click_label(port, "Back to Dashboard")) {
    return false;
  }

  // 이전 페이지 토스트의 만료 시간이 지나도 새 페이지는 초기 상태를 유지한다.
  if (!click_label(port, "UI Basics") || !find_label(screen, "Controls")) {
    return false;
  }
  pump(port, 1250);
  return !find_label(screen, "Toast dismissed") &&
         find_label(screen, "Presses: 0   Long presses: 0") &&
         click_label(port, "Back to Dashboard") && !find_label(screen, "Controls") &&
         find_label(screen, "Theme · Dark") && select_theme(port, "Theme · Dark", "Light");
}

bool send_text(SdlLvglPort &port, const char *text) {
  SDL_Event event{};
  event.type = SDL_TEXTINPUT;
  SDL_strlcpy(event.text.text, text, sizeof(event.text.text));
  return SDL_PushEvent(&event) == 1 && port.process_events();
}

bool send_key(SdlLvglPort &port, SDL_Keycode key) {
  SDL_Event event{};
  event.type = SDL_KEYDOWN;
  event.key.keysym.sym = key;
  return SDL_PushEvent(&event) == 1 && port.process_events();
}

bool verify_text_input(SdlLvglPort &port, lv_obj_t *screen) {
  const auto check = [](bool ok, const char *step) {
    if (!ok) {
      std::fprintf(stderr, "Text Input failed at %s.\n", step);
    }
    return ok;
  };
  if (!check(click_label(port, "Text Input") && find_label(screen, "Name") &&
             find_label(screen, "Enter a memo") && verify_keyboard_targets(screen) && capture_scene(port, "text-input-en-light"),
             "open") ||
      !check(click_with_stable_press(port, screen, "ㅎ", "keyboard-key-pressed") &&
             click_label(port, "ㅏ") && click_label(port, "ㄴ") &&
             find_label(screen, "한"), "touch Hangul composition")) {
    return false;
  }
  auto *syllable = find_label(screen, "한");
  const auto initial_ink = lv_obj_get_style_text_color(syllable, LV_PART_MAIN);
  if (!check(select_theme(port, "Theme · Light", "Dark") && find_label(screen, "한") == syllable &&
             lv_obj_get_style_text_color(syllable, LV_PART_MAIN).full != initial_ink.full &&
             find_label(screen, "Composing Hangul"), "theme preserves active composition") ||
      !check(send_text(port, "A") && find_label(screen, "A") &&
             send_key(port, SDLK_LEFT) && send_key(port, SDLK_BACKSPACE), "SDL insert and cursor")) {
    return false;
  }
  if (!check(!find_label(screen, "한") && find_label(screen, "A") &&
             send_text(port, "한") && find_label(screen, "한"), "SDL UTF-8 edit") ||
      !check(click_label(port, "한국어") && find_label(screen, "이름") &&
             find_label(screen, "한"), "locale preserves text")) {
    return false;
  }
  if (!capture_scene(port, "text-input")) {
    return false;
  }
  constexpr char review_part[] = "ABCDEFGHIJKLMNOPQRSTUVW";
  constexpr char review_long_value[] = "ABCDEFGHIJKLMNOPQRSTUVWABCDEFGHIJKLMNOPQRSTUVW";
  if (!check(click_label(port, "다음") && click_label(port, "한/영") &&
             click_label(port, "a") && send_key(port, SDLK_RETURN) &&
             send_text(port, review_part) && send_text(port, review_part) &&
             send_key(port, SDLK_RETURN), "English touch keyboard and open review")) {
    return false;
  }
  auto *review_title = find_label(screen, "입력 확인");
  if (!check(review_title != nullptr, "review visible")) {
    return false;
  }
  auto *review = lv_obj_get_parent(review_title);
  auto *long_value = find_label(review, review_long_value);
  if (!check(long_value != nullptr, "long review value present")) return false;
  auto *value_viewport = lv_obj_get_parent(lv_obj_get_parent(long_value));
  lv_obj_update_layout(value_viewport);
  const auto remaining = lv_obj_get_scroll_right(value_viewport);
  if (!check(remaining > 0 && lv_obj_get_scroll_dir(value_viewport) == LV_DIR_HOR,
             "long review value scrolls horizontally")) return false;
  lv_obj_scroll_to_x(value_viewport, remaining, LV_ANIM_OFF);
  if (!capture_scene(port, "text-input-review")) return false;
  return check(find_label(review, "한") && find_label(review, "A") && find_label(review, "a") &&
         click_label(port, "확인") &&
         find_label(screen, "입력 내용을 확인했습니다") &&
         click_label(port, "대시보드로 돌아가기") && find_label(screen, "샘플 대시보드") &&
         click_label(port, "English") && find_label(screen, "Sample Dashboard") &&
         click_label(port, "Text Input") && find_label(screen, "Name") &&
         !find_label(screen, "입력 내용을 확인했습니다") &&
         click_label(port, "Back to Dashboard") && select_theme(port, "Theme · Dark", "Light"),
         "review content, confirmation and Dashboard");
}

bool verify_dashboard_theme(SdlLvglPort &port, lv_obj_t *screen) {
  const auto themes = hmi::brand::polylink_themes();
  const auto &light = themes.find(hmi::ui::kLightTheme)->palette;
  const auto &dark = themes.find(hmi::ui::kDarkTheme)->palette;
  auto *card_title = find_label(screen, "Basic");
  auto *card = lv_obj_get_parent(card_title);
  if (!click_label(port, "한국어")) {
    std::fputs("Dashboard locale control could not be clicked.\n", stderr);
    return false;
  }
  if (!capture_scene(port, "dashboard-ko") || !find_label(screen, "기능 데모") ||
      !find_label(screen, "장치 설정") || !click_label(port, "English") ||
      find_label(screen, "Basic") != card_title) {
    std::fputs("Dashboard headings or navigation rows did not update in place across locales.\n", stderr);
    return false;
  }
  return lv_obj_get_style_bg_color(card, LV_PART_MAIN).full == lv_color_hex(light.elevated).full &&
         click_label(port, "Theme · Light") && find_label(screen, "Theme") &&
         find_label(screen, LV_SYMBOL_OK) &&
         capture_scene(port, "theme-menu-light") && click_label(port, "Close") &&
         !find_label(screen, "Theme") && find_label(screen, "Theme · Light") &&
         select_theme(port, "Theme · Light", "Dark") && find_label(screen, "Theme · Dark") &&
         find_label(screen, "Basic") == card_title &&
         lv_obj_get_style_bg_color(card, LV_PART_MAIN).full == lv_color_hex(dark.elevated).full &&
         capture_scene(port, "dashboard-dark") && select_theme(port, "Theme · Dark", "Light") &&
         lv_obj_get_style_bg_color(card, LV_PART_MAIN).full == lv_color_hex(light.elevated).full;
}

double contrast(std::uint32_t first, std::uint32_t second) {
  const auto luminance = [](std::uint32_t rgb) {
    const auto channel = [rgb](int shift) {
      const auto value = static_cast<double>((rgb >> shift) & 0xFFU) / 255.0;
      return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(16) + 0.7152 * channel(8) + 0.0722 * channel(0);
  };
  const auto a = luminance(first);
  const auto b = luminance(second);
  return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

bool verify_theme_definitions(lv_obj_t *screen) {
  using namespace hmi::ui;
  const auto built_in = hmi::brand::polylink_themes();
  const auto light = *built_in.find(kLightTheme);
  const auto dark = *built_in.find(kDarkTheme);
  for (const auto *preset : {&light, &dark}) {
    const auto &colors = preset->palette;
    for (auto surface : {colors.background, colors.header, colors.surface, colors.elevated,
                         colors.surface_container_high}) {
      if (contrast(colors.text, surface) < 4.5 || contrast(colors.muted, surface) < 4.5 ||
          contrast(colors.accent, surface) < 4.5 || contrast(colors.outline, surface) < 3.0) {
        std::fputs("Material surface contrast is below the acceptance threshold.\n", stderr);
        return false;
      }
    }
    if (contrast(colors.on_primary, colors.primary) < 4.5 ||
        contrast(colors.on_primary, colors.primary_pressed) < 4.5 ||
        contrast(colors.on_success, colors.success) < 4.5 ||
        contrast(colors.on_tonal_container, colors.tonal_container) < 4.5 ||
        contrast(colors.error, colors.surface) < 4.5) return false;
  }

  auto custom = dark;
  custom.id = "test.high-contrast";
  custom.palette.background = 0x000000U;
  const ThemeDefinition consumer_themes[] = {light, dark, custom};
  UiTheme theme;
  if (!theme.initialize({consumer_themes, 3}, "unregistered") ||
      theme.theme_id() != kLightTheme || theme.definitions().size != 3) return false;
  auto *surface = lv_obj_create(screen);
  if (!surface) return false;
  theme.apply_screen(surface);
  const bool valid = theme.set_theme(custom.id) && theme.theme_id() == custom.id &&
                     lv_obj_get_style_bg_color(surface, LV_PART_MAIN).full ==
                         lv_color_hex(custom.palette.background).full &&
                     !theme.set_theme("unregistered") && theme.theme_id() == custom.id &&
                     theme.set_mode(ThemeMode::kLight) && theme.theme_id() == kLightTheme;
  lv_obj_del(surface);
  return valid;
}

bool verify_display_audio(SdlLvglPort &port, lv_obj_t *screen) {
  if (!click_label(port, "Display & Audio") || !find_label(screen, "Saved settings loaded.") ||
      !capture_scene(port, "display-audio") || !click_label(port, "-") ||
      !find_label(screen, "9 / 10") || !find_label(screen, "Change applied and saved.") ||
      !click_label(port, "Play Preview") || !find_label(screen, "Playing preview.")) {
    return false;
  }

  auto *brightness_heading = find_label(screen, "Display brightness");
  auto *volume_heading = find_label(screen, "System volume");
  auto *preview = find_label(screen, "Play Preview");
  if (!brightness_heading || !volume_heading || !preview) {
    return false;
  }
  auto *row = lv_obj_get_child(lv_obj_get_parent(brightness_heading), 2);
  auto *brightness_slider = lv_obj_get_child(row, 1);
  row = lv_obj_get_child(lv_obj_get_parent(volume_heading), 2);
  auto *slider = lv_obj_get_child(row, 1);
  lv_obj_update_layout(screen);
  lv_area_t brightness_area{};
  lv_obj_get_coords(brightness_slider, &brightness_area);
  if (!click(port, brightness_area.x1 + lv_area_get_width(&brightness_area) / 3,
             brightness_area.y1 - 8) ||
      lv_slider_get_value(brightness_slider) != 4 || !find_label(screen, "4 / 10")) {
    return false;
  }

  lv_area_t area{};
  lv_obj_get_coords(slider, &area);
  const int y = (area.y1 + area.y2) / 2;
  const int middle = (area.x1 + area.x2) / 2;
  if (!click(port, middle, y) || lv_slider_get_value(slider) != 5 || !find_label(screen, "5 / 10") ||
      !pointer(port, SDL_MOUSEBUTTONDOWN, area.x2 - 2, y) ||
      lv_slider_get_value(slider) != 10 ||
      !pointer(port, SDL_MOUSEMOTION, area.x1 + 2, y) || lv_slider_get_value(slider) != 0 ||
      !pointer(port, SDL_MOUSEBUTTONUP, area.x1 + 2, y) ||
      !find_label(screen, "0 / 10") ||
      !lv_obj_has_state(lv_obj_get_parent(preview), LV_STATE_DISABLED)) {
    return false;
  }
  return select_theme(port, "Theme · Light", "Dark") && capture_scene(port, "display-audio-dark") &&
         click_label(port, "한국어") && find_label(screen, "화면 밝기") &&
         click_label(port, "대시보드로 돌아가기") && click_label(port, "화면과 음량") &&
         find_label(screen, "4 / 10") && find_label(screen, "0 / 10") &&
         click_label(port, "English") && click_label(port, "Back to Dashboard") && select_theme(port, "Theme · Dark", "Light");
}

bool wait_for_wifi_label(SdlLvglPort &port, lv_obj_t *screen, const char *label) {
  for (unsigned attempt = 0; attempt < 20; ++attempt) {
    if (find_label(screen, label)) {
      return true;
    }
    pump(port, 100);
  }
  std::fprintf(stderr, "Wi-Fi label did not appear: %s\n", label);
  capture_scene(port, "wifi-failure");
  return false;
}

unsigned wifi_submission_count = 0;
bool wifi_submission_matches = true;

void verify_wifi_submission(std::string_view ssid, std::string_view password) {
  constexpr std::string_view expected_ssids[] = {
      "HMI-LAB", "HMI-LAB", "Guest-Network", "Guest-Network", "HMI-LAB"};
  constexpr std::string_view expected_passwords[] = {
      "incorrect", "starter123", "", "", "starter123"};
  wifi_submission_matches &= wifi_submission_count < 5 &&
      ssid == expected_ssids[wifi_submission_count] &&
      password == expected_passwords[wifi_submission_count];
  ++wifi_submission_count;
}

bool verify_wifi(SdlLvglPort &port, lv_obj_t *screen,
                 hmi::platform::connectivity::VirtualWifiSta &wifi_port) {
  using hmi::platform::connectivity::VirtualWifiScenario;
  auto *modal_layer = lv_layer_top();
  wifi_submission_count = 0;
  wifi_submission_matches = true;
  if (!click_label(port, "Wi-Fi Settings") ||
      !wait_for_wifi_label(port, screen, "HMI-LAB") || !capture_scene(port, "wifi-list") ||
      !click_label(port, "HMI-LAB") || !find_label(modal_layer, "Selected network") ||
      find_label(modal_layer, "SSID") || !click_label_on(port, modal_layer, "Back to list") ||
      !click_label(port, "HMI-LAB") || !capture_scene(port, "wifi-editor") ||
      !click_label_on(port, modal_layer, "i") || !send_text(port, "ncorrect")) {
    std::fputs("Wi-Fi secured network editor did not open or accept input.\n", stderr);
    return false;
  }

  auto* show_password = find_label(modal_layer, LV_SYMBOL_EYE_OPEN);
  auto* password_field = show_password ? lv_obj_get_parent(lv_obj_get_parent(show_password))
                                      : nullptr;
  if (!password_field || !find_label(password_field, "*") || find_label(password_field, "n") ||
      !click_label_on(port, modal_layer, LV_SYMBOL_EYE_OPEN) ||
      !find_label(password_field, LV_SYMBOL_EYE_CLOSE) || !find_label(password_field, "n") ||
      find_label(password_field, "*") || !capture_scene(port, "wifi-password-visible") ||
      !click_label_on(port, modal_layer, LV_SYMBOL_EYE_CLOSE) ||
      !find_label(password_field, "*") || find_label(password_field, "n") ||
      !click_label_on(port, modal_layer, LV_SYMBOL_EYE_OPEN)) {
    std::fputs("Wi-Fi password visibility did not toggle.\n", stderr);
    return false;
  }

  // 가상 드라이버의 완료를 미뤄 진행 모달이 터치와 물리 키를 모두 막는 시간을 확보한다.
  wifi_port.set_scenario(VirtualWifiScenario::connection_timeout);
  if (!click_label_on(port, modal_layer, "Connect") || wifi_submission_count != 1 ||
      !find_label(modal_layer, "Connecting to the network.") ||
      !capture_scene(port, "wifi-connecting")) {
    std::fputs("Wi-Fi progress overlay did not open.\n", stderr);
    return false;
  }
  if (!click_label_on(port, modal_layer, "Back to list") ||
      !click_label(port, "Back to Dashboard") || !click_label(port, "Theme · Light") ||
      !find_label(screen, "Theme · Light") || !click_label_on(port, modal_layer, "i") ||
      !send_key(port, SDLK_RETURN) || !send_text(port, "blocked") ||
      wifi_submission_count != 1 || !find_label(modal_layer, "Connecting to the network.")) {
    std::fputs("Wi-Fi progress overlay did not block input.\n", stderr);
    return false;
  }
  wifi_port.set_scenario(VirtualWifiScenario::normal);
  if (!wait_for_wifi_label(port, modal_layer, "The password is incorrect.") ||
      !lv_obj_has_state(password_field, LV_STATE_USER_2) ||
      !find_label(password_field, LV_SYMBOL_EYE_OPEN) || find_label(password_field, "n") ||
      !send_text(port, "starter123") || !click_label_on(port, modal_layer, "Connect") ||
      wifi_submission_count != 2 ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      !find_label(screen, "IPv4: 192.168.40.42") || !capture_scene(port, "wifi-connected")) {
    std::fprintf(stderr, "Wi-Fi authentication retry failed after %u submissions.\n",
                 wifi_submission_count);
    return false;
  }

  if (!click_label(port, "Enter network manually") ||
      !find_label(modal_layer, "Next") || find_label(modal_layer, "Connect") ||
      !capture_scene(port, "wifi-manual-ssid") ||
      !send_key(port, SDLK_RETURN) || !find_label(modal_layer, "Next") ||
      !send_text(port, "Guest-Network") || !click_label_on(port, modal_layer, "Next") ||
      wifi_submission_count != 2 || find_label(modal_layer, "Next") ||
      !find_label(modal_layer, "For an open network, leave the password blank.") ||
      !find_label(modal_layer, LV_SYMBOL_EYE_OPEN) ||
      !capture_scene(port, "wifi-manual-password") || !send_key(port, SDLK_RETURN) ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      wifi_submission_count != 3) {
    std::fprintf(stderr, "Wi-Fi manual connection failed after %u submissions.\n",
                 wifi_submission_count);
    return false;
  }
  auto *networks_heading = find_label(screen, "Nearby networks");
  if (!networks_heading) {
    return false;
  }
  // 이미 연결된 SSID는 왼쪽 상태 카드에도 표시되므로 검색 목록에서 행을 찾는다.
  auto *networks = lv_obj_get_parent(lv_obj_get_parent(networks_heading));
  if (!click_label_on(port, networks, "Guest-Network") ||
      !find_label(modal_layer, "This network does not require a password.") ||
      find_label(modal_layer, "Password") || find_label(modal_layer, LV_SYMBOL_EYE_OPEN) ||
      find_label(modal_layer, "Next") ||
      !capture_scene(port, "wifi-open-network")) {
    std::fputs("Wi-Fi open network editor did not open without a password field.\n", stderr);
    return false;
  }
  if (!click_label_on(port, modal_layer, "Connect") ||
      !wait_for_wifi_label(port, modal_layer, "Connecting to the network.") ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      wifi_submission_count != 4 || !wifi_submission_matches ||
      !find_label(screen, "IPv4: 192.168.40.42")) {
    std::fprintf(stderr, "Wi-Fi open network selection failed after %u submissions.\n",
                 wifi_submission_count);
    return false;
  }
  // 저장 정보는 화면의 입력 추적기로 전달하지 않고, 실패하면 빈 암호 입력창을 연다.
  if (!click_label(port, "Disconnect") || !wait_for_wifi_label(port, screen, "Forget all networks") ||
      !capture_scene(port, "wifi-disconnected")) return false;
  wifi_port.set_scenario(VirtualWifiScenario::authentication_failure);
  if (!click_label_on(port, networks, "HMI-LAB") ||
      !wait_for_wifi_label(port, modal_layer, "The password is incorrect.") ||
      !find_label(modal_layer, "Password") || find_label(modal_layer, "starter123") ||
      wifi_submission_count != 4 || !capture_scene(port, "wifi-remembered-failure")) return false;
  wifi_port.set_scenario(VirtualWifiScenario::normal);
  if (!send_text(port, "starter123") || !send_key(port, SDLK_RETURN) ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      wifi_submission_count != 5 || !wifi_submission_matches ||
      !click_label(port, "Disconnect") || !click_label_on(port, networks, "HMI-LAB") ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      wifi_submission_count != 5 || !click_label(port, "Disconnect") ||
      !click_label(port, "Enter network manually") || !send_text(port, "HMI-LAB") ||
      !click_label_on(port, modal_layer, "Next") ||
      !wait_for_wifi_label(port, screen, "Network connected and settings saved.") ||
      wifi_submission_count != 5) return false;
  return click_label(port, "한국어") &&
         click_label(port, "네트워크 직접 입력") && send_text(port, "Guest-Network") &&
         click_label_on(port, modal_layer, "다음") &&
         find_label(modal_layer, "개방형 네트워크라면 비밀번호를 비워 두세요.") &&
         capture_scene(port, "wifi-manual-ko") &&
         click_label_on(port, modal_layer, "목록으로") && click_label(port, "English") &&
         click_label(port, "Back to Dashboard");
}

bool reveal_dashboard_card(lv_obj_t *screen, const char *title) {
  auto *label = find_label(screen, title);
  if (!label) {
    return false;
  }
  lv_obj_scroll_to_view_recursive(lv_obj_get_parent(label), LV_ANIM_OFF);
  return true;
}

bool verify_page_matrix(SdlLvglPort &port, lv_obj_t *screen) {
  using hmi::i18n::Locale;
  namespace generated = hmi::samples::suite::generated;
  constexpr Locale locales[] = {Locale::en_us, Locale::ko_kr};
  for (const auto locale : locales) {
    const bool english = locale == Locale::en_us;
    for (bool dark : {false, true}) {
      if (dark && !select_theme(port, english ? "Theme · Light" : "테마 · 라이트",
                                english ? "Dark" : "다크")) return false;
      const auto *dashboard = generated::text(locale, generated::TextId::dashboard_title).data();
      for (std::size_t index = 0; index < generated::page_descriptor_count(); ++index) {
        const auto &page = generated::page_descriptors()[index];
        const auto *card = generated::text(locale, page.dashboard_title_key).data();
        const auto *title = generated::text(locale, page.title_key).data();
        const auto *back_id = std::strcmp(page.id, "interfaces-info") == 0 ? "interfaces.back" : "common.back";
        const auto *back = generated::text(locale, back_id).data();
        if (!reveal_dashboard_card(screen, card) || !click_label(port, card) ||
            find_label(screen, dashboard) || !find_label(screen, title) ||
            !click_label(port, back) || !find_label(screen, dashboard)) {
          std::fprintf(stderr, "Page matrix failed: %s, %s, %s\n", page.id,
                       english ? "en" : "ko", dark ? "dark" : "light");
          return false;
        }
      }
    }
    if (!select_theme(port, english ? "Theme · Dark" : "테마 · 다크", english ? "Light" : "라이트") ||
        !click_label(port, english ? "한국어" : "English")) return false;
  }
  return true;
}

bool verify_storage(SdlLvglPort &port, lv_obj_t *screen,
                    hmi::platform::windows::VirtualStorageAccess &card) {
  card.set_inserted(false);
  if (!reveal_dashboard_card(screen, "SD Storage") || !click_label(port, "SD Storage") ||
      !find_label(screen, "No SD card detected. Insert a card, then check again.") ||
      find_label(screen, "Total: 32.0 GiB") || !capture_scene(port, "sd-storage-missing")) {
    return false;
  }
  auto *verify = find_label(screen, "Test read and write");
  if (!verify || !lv_obj_has_state(lv_obj_get_parent(verify), LV_STATE_DISABLED)) {
    return false;
  }
  card.set_inserted(true);
  card.set_mount_failure(true);
  if (!click_label(port, "Check card") ||
      !find_label(screen, "Could not mount the card. Insert a FAT-formatted card and check again.") ||
      find_label(screen, "Total: 32.0 GiB") || !capture_scene(port, "sd-storage-mount-failed")) {
    return false;
  }
  card.set_mount_failure(false);
  if (!click_label(port, "Check card") || !find_label(screen, "SD card recognized.") ||
      !find_label(screen, "Total: 32.0 GiB") || !find_label(screen, "Free: 24.0 GiB")) {
    return false;
  }
  const auto *font = lv_obj_get_style_text_font(find_label(screen, "Total: 32.0 GiB"), 0);
  for (std::uint32_t digit = '0'; digit <= '9'; ++digit) {
    lv_font_glyph_dsc_t glyph{};
    if (!lv_font_get_glyph_dsc(font, &glyph, digit, 0) || glyph.is_placeholder) {
      return false;
    }
  }
  if (!click_label(port, "Test read and write") ||
      !find_label(screen, "File read and write verified.") ||
      !capture_scene(port, "sd-storage-verified") || !click_label(port, "한국어") ||
      !find_label(screen, "파일 읽기와 쓰기를 확인했습니다.") ||
      !find_label(screen, "남은 용량: 24.0 GiB") || !capture_scene(port, "sd-storage-ko") ||
      !click_label(port, "English")) {
    return false;
  }
  if (!click_label(port, "Share SD with PC") ||
      !find_label(screen, "Waiting for the PC. Connect a data cable to the high-speed USB P4 port.")) {
    return false;
  }
  pump(port, hmi::storage::kUsbHostWaitMs + 100);
  if (!find_label(screen, "PC connection not detected. Check the high-speed USB P4 port and data cable.")) {
    return false;
  }
  auto *reclaim = find_label(screen, "Return SD to HMI");
  if (!reclaim || lv_obj_has_state(lv_obj_get_parent(reclaim), LV_STATE_DISABLED)) {
    return false;
  }
  card.set_usb_host_connected(true);
  pump(port, 150);
  if (!find_label(screen, "SD is shared with the PC. Safely eject it on the PC before returning it to HMI.") ||
      !capture_scene(port, "sd-storage-usb")) {
    return false;
  }
  for (const auto *caption : {"Return SD to HMI", "Test read and write", "Check card"}) {
    auto *label = find_label(screen, caption);
    if (!label || !lv_obj_has_state(lv_obj_get_parent(label), LV_STATE_DISABLED)) {
      return false;
    }
  }
  if (!click_label(port, "Back to Dashboard") || !click_label(port, "SD Storage") ||
      !find_label(screen, "Return SD to HMI")) {
    return false;
  }
  card.set_usb_host_connected(false);
  pump(port, 150);
  if (!click_label(port, "Return SD to HMI") || !find_label(screen, "Total: 32.0 GiB") ||
      !click_label(port, "Test read and write") ||
      !find_label(screen, "File read and write verified.")) {
    return false;
  }
  card.set_inserted(false);
  return click_label(port, "Check card") &&
         find_label(screen, "No SD card detected. Insert a card, then check again.") &&
         !find_label(screen, "Free: 24.0 GiB") && click_label(port, "Back to Dashboard") &&
         find_label(screen, "Sample Dashboard");
}

bool verify_date_time(SdlLvglPort &port, lv_obj_t *screen,
                      hmi::platform::windows::time::VirtualTimeSyncPorts &time,
                      hmi::connectivity::WifiStaRegistration &wifi) {
  if (!wifi.suspend_for_power() || !reveal_dashboard_card(screen, "Date & Time") ||
      !click_label(port, "Date & Time") ||
      !find_label(screen, "Wi-Fi is off") || !capture_scene(port, "date-time-wifi-off") ||
      !click_with_stable_press(port, screen, "+", "date-time-step-pressed") ||
      !click_label(port, "-") ||
      !wifi.resume_after_power(lv_tick_get())) {
    return false;
  }
  for (unsigned attempt = 0; attempt < 10 && wifi.busy(); ++attempt) {
    pump(port, 105);
  }
  if (!wifi.forget()) {
    return false;
  }
  pump(port, 220);
  if (!find_label(screen, "No Wi-Fi network configured") ||
      !click_label(port, "+") || !find_label(screen, "2027") ||
      !click_label(port, "한국어") || !find_label(screen, "2027") ||
      !find_label(screen, "설정된 Wi-Fi 네트워크 없음") ||
      !select_theme(port, "테마 · 라이트", "다크") || !find_label(screen, "2027") ||
      !capture_scene(port, "date-time-ko-dark") || !click_label(port, "English") ||
      !select_theme(port, "Theme · Dark", "Light")) {
    std::fputs("Time settings navigation or translation failed.\n", stderr);
    return false;
  }
  if (!click_label(port, "Apply Date & Time") ||
      !find_label(screen, "2027-01-01") ||
      !find_label(screen, "System time updated. Could not save to RTC.")) {
    capture_scene(port, "date-time-apply-failure");
    std::fputs("Manual time did not apply.\n", stderr);
    return false;
  }
  time.set_network_time({2028U, 2U, 29U, 13U, 14U, 15U});
  time.set_has_ip(true);
  for (unsigned attempt = 0; attempt < 20 &&
       !find_label(screen, "Network time synchronized"); ++attempt) {
    time.tick();
    pump(port, 35);
  }
  if (!find_label(screen, "2028-02-29") ||
      !find_label(screen, "Network time synchronized") || !capture_scene(port, "date-time")) {
    capture_scene(port, "date-time-network-failure");
    std::fputs("The virtual NTP result did not reach the page.\n", stderr);
    return false;
  }
  return click_label(port, "Back to Dashboard") && click_label(port, "Date & Time") &&
         find_label(screen, "2028-02-29") && click_label(port, "Back to Dashboard");
}

bool verify_wav_sounds(SdlLvglPort &port, lv_obj_t *screen, hmi::audio::ClipPlaybackPort audio) {
  using hmi::audio::ClipState;
  const auto snapshot = [&] { return audio.snapshot(audio.context); };
  if (!reveal_dashboard_card(screen, "WAV Sounds") || !click_label(port, "WAV Sounds") ||
      !find_label(screen, "Registered sounds") || !capture_scene(port, "wav-sounds") ||
      !click_label(port, "Key stage started") || snapshot().state != ClipState::playing ||
      !click_label(port, "Pause") || snapshot().state != ClipState::paused) {
    return false;
  }
  const auto paused = snapshot().position_frames;
  pump(port, 200);
  if (paused == 0 || snapshot().position_frames != paused ||
      !click_label(port, "한국어") || !select_theme(port, "테마 · 라이트", "다크") ||
      !find_label(screen, "계속 재생") || !capture_scene(port, "wav-sounds-ko-dark") ||
      snapshot().position_frames != paused || !click_label(port, "계속 재생")) {
    return false;
  }
  pump(port, 150);
  if (snapshot().position_frames <= paused || !click_label(port, "중지") ||
      snapshot().state != ClipState::stopped || snapshot().position_frames != 0 ||
      !click_label(port, "English") || !select_theme(port, "Theme · Dark", "Light") ||
      !click_label(port, "Lid opened")) {
    return false;
  }
  const auto deadline = SDL_GetTicks64() + 4000U;
  while (snapshot().state == ClipState::playing && SDL_GetTicks64() < deadline) {
    pump(port, 40);
  }
  pump(port, 60);
  return snapshot().state == ClipState::completed && find_label(screen, "Playback complete") &&
         click_label(port, "Play again") && snapshot().state == ClipState::playing &&
         click_label(port, "Back to Dashboard") && snapshot().state == ClipState::stopped &&
         reveal_dashboard_card(screen, "Display & Audio");
}

// 이 테스트가 새로 만든 모의 카드 폴더만 정리한다.
struct WavTestCard {
  explicit WavTestCard(int width) : path("wav-test-card-" + std::to_string(width)) {
    std::error_code error;
    owned = std::filesystem::create_directory(path, error);
  }
  ~WavTestCard() {
    if (owned) {
      std::error_code error;
      std::filesystem::remove(std::filesystem::path(path) / "HMI.WAV", error);
      std::filesystem::remove(path, error);
    }
  }
  bool write(bool valid) const {
    auto file = std::ofstream(std::filesystem::path(path) / "HMI.WAV", std::ios::binary);
    if (!valid) {
      file << "RIFF";
    } else {
      // 4초 PCM 16 kHz, 16-bit mono. SD 큐보다 길어서 소비 중에 데이터를 다시 읽는다.
      constexpr unsigned char header[] = {
          'R','I','F','F', 0x24,0xF4,0x01,0, 'W','A','V','E', 'f','m','t',' ',
          16,0,0,0, 1,0, 1,0, 0x80,0x3E,0,0, 0,0x7D,0,0, 2,0, 16,0,
          'd','a','t','a', 0,0xF4,0x01,0};
      file.write(reinterpret_cast<const char *>(header), sizeof(header));
      char waveform[1024]{};
      for (int i = 0; i < 125; ++i) {
        file.write(waveform, sizeof(waveform));
      }
    }
    file.close();
    return static_cast<bool>(file);
  }
  std::string path;
  bool owned = false;
};

bool verify_sd_wav(SdlLvglPort &port, lv_obj_t *screen, hmi::audio::ClipPlaybackPort audio,
                   hmi::platform::windows::VirtualStorageAccess &card, const WavTestCard &fixture) {
  using hmi::audio::ClipState;
  using hmi::storage::StorageOperation;
  const auto snapshot = [&] { return audio.snapshot(audio.context); };
  const auto wait_playing = [&] {
    for (int tries = 0; tries < 10 && snapshot().state != ClipState::playing; ++tries) {
      pump(port, 60);
    }
    return snapshot().state == ClipState::playing;
  };
  if (!reveal_dashboard_card(screen, "WAV Sounds") || !click_label(port, "WAV Sounds") ||
      !click_label(port, "SD: HMI.WAV") || !find_label(screen, "Place HMI.WAV in the root of the SD card.") ||
      !fixture.write(false) || !click_label(port, "Play") ||
      !find_label(screen, "The WAV file is damaged or incomplete.") ||
      !fixture.write(true) || !card.request(StorageOperation::expose_usb) ||
      !click_label(port, "Play") || !find_label(screen, "The SD card is busy. End USB sharing or try again shortly.") ||
      !card.request(StorageOperation::reclaim_usb) || !click_label(port, "Play") ||
      !wait_playing() || card.request(StorageOperation::expose_usb) ||
      !click_label(port, "Pause") || snapshot().state != ClipState::paused) {
    return false;
  }
  const auto paused = snapshot().position_frames;
  pump(port, 120);
  if (snapshot().position_frames != paused || !click_label(port, "Resume")) {
    return false;
  }
  pump(port, 400);
  if (snapshot().position_frames <= paused || !capture_scene(port, "wav-sd-playing")) {
    return false;
  }
  card.set_inserted(false);
  pump(port, 70);
  if (!find_label(screen, "Could not read the WAV file from the SD card.") ||
      snapshot().state != ClipState::stopped) {
    return false;
  }
  card.set_inserted(true);
  return click_label(port, "Play") && wait_playing() && click_label(port, "Back to Dashboard") &&
         snapshot().state == ClipState::stopped && card.request(StorageOperation::inspect) &&
         reveal_dashboard_card(screen, "Display & Audio");
}

bool verify(lv_coord_t width, lv_coord_t height) {
  SdlLvglPort port;
  if (!port.begin("Sample suite interaction test", hmi::samples::suite::test::show_window(),
                  width, height)) {
    return false;
  }
  auto *screen = lv_scr_act();
  if (!verify_theme_definitions(screen)) return false;
  {
    hmi::platform::windows::LevelSettingsAdapter settings(port);
    hmi::platform::connectivity::VirtualWifiSta wifi_port;
    hmi::platform::connectivity::MemoryWifiStationSettingsStore wifi_store;
    hmi::connectivity::WifiStaRegistration wifi(wifi_port, wifi_store);
    hmi::platform::connectivity::VirtualWifiAp ap_port;
    hmi::connectivity::WifiApRuntime ap_runtime(wifi, ap_port);
    hmi::connectivity::WifiApWebController ap_control(ap_runtime);
    WavTestCard fixture(width);
    if (!fixture.owned) {
      return false;
    }
    hmi::platform::windows::VirtualStorageAccess card(fixture.path);
    if (!card.request(hmi::storage::StorageOperation::inspect)) {
      return false;
    }
    hmi::storage::StorageAccessController storage_access(card);
    hmi::platform::windows::time::VirtualTimeSyncPorts time;
    auto time_ports = time.ports();
    time_ports.rtc = {};
    hmi::samples::suite::SampleSuiteApp app;
    hmi::profiles::AppContext context{"windows", settings.port(), &wifi, verify_wifi_submission,
                                      &storage_access, &time_ports, settings.clip_playback_port()};
    context.ap_control = &ap_control;
    if (!app.begin(context) ||
        !find_label(screen, "Sample Dashboard") ||
        lv_disp_get_hor_res(nullptr) != width || lv_disp_get_ver_res(nullptr) != height ||
        !verify_dashboard_layout(screen) || !capture_scene(port, "dashboard") ||
        !verify_dashboard_drag(port, screen) ||
        !verify_dashboard_theme(port, screen)) {
      return false;
    }
    using App = hmi::samples::suite::SampleSuiteApp;
    port.set_text_input({
        &app,
        [](void *ctx, const char *text) { static_cast<App *>(ctx)->handle_utf8_input(text); },
        [](void *ctx, hmi::profiles::AppKey key) { static_cast<App *>(ctx)->handle_key(key); },
    });
    if (!verify_basic(port, screen)) {
      std::fputs("Basic navigation or counter failed.\n", stderr);
      return false;
    }
    if (!verify_ui_basics(port, screen)) {
      std::fputs("UI Basics navigation or widget interaction failed.\n", stderr);
      return false;
    }
    if (!verify_text_input(port, screen)) {
      std::fputs("Text Input composition, cursor, locale, or review failed.\n", stderr);
      return false;
    }
    if (!verify_wifi(port, screen, wifi_port) || !wifi.snapshot().has_ip) {
      std::fputs("Wi-Fi navigation, authentication retry or connection failed.\n", stderr);
      return false;
    }
    if (!verify_wav_sounds(port, screen, settings.clip_playback_port())) {
      std::fputs("WAV Sounds playback, progress, locale, theme or cleanup failed.\n", stderr);
      return false;
    }
    if (!verify_sd_wav(port, screen, settings.clip_playback_port(), card, fixture)) {
      std::fputs("SD WAV playback, errors or storage cleanup failed.\n", stderr);
      return false;
    }
    if (!verify_display_audio(port, screen)) {
      std::fputs("Display & Audio navigation, level adjustment or preview failed.\n", stderr);
      return false;
    }
    if (!verify_storage(port, screen, card)) {
      std::fputs("SD Storage mount, file verification, locale or recovery failed.\n", stderr);
      return false;
    }
    if (!verify_date_time(port, screen, time, wifi)) {
      std::fputs("Date & Time editing, locale, theme or network synchronization failed.\n", stderr);
      return false;
    }
    if (!reveal_dashboard_card(screen, "Basic") || !click_label(port, "Basic") ||
        !find_label(screen, "Count: 0")) {
      std::fputs("Basic navigation after returning to Dashboard failed.\n", stderr);
      return false;
    }
    if (!click_label(port, "Back to Dashboard") || !verify_page_matrix(port, screen)) return false;
  }
  return lv_obj_get_child_cnt(screen) == 0;
}

}  // namespace

int main() {
  if (!verify(1280, 800) || !verify(1024, 600)) {
    std::fputs("Sample suite interaction failed.\n", stderr);
    return 1;
  }
  return 0;
}
