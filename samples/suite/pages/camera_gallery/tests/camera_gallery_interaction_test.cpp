#include <cassert>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <string>

#include "app.hpp"
#include "camera/virtual_camera_port.hpp"
#include "camera/virtual_gallery_storage.hpp"
#include "hmi/camera/camera_gallery_controller.hpp"
#include "hmi/camera/gallery_media_sync.hpp"
#include "hmi/power/screen_power_controller.hpp"
#include "hmi/storage/storage_access_controller.hpp"
#include "power/memory_screen_power_settings.hpp"
#include "sdl_lvgl_port.hpp"
#include "tests/window_test_mode.hpp"
#include "storage/virtual_storage_access.hpp"

namespace {
/** V3에서 카드 확인이 여러 UI 틱을 넘기는 경우를 재현한다. */
class GalleryTestStorage final : public hmi::storage::StorageAccessPort {
 public:
  bool request(hmi::storage::StorageOperation operation) noexcept override {
    if (hold_inspect && operation == hmi::storage::StorageOperation::inspect) {
      inspection_pending = true;
      return true;
    }
    return card.request(operation);
  }
  hmi::storage::StorageSnapshot snapshot() const noexcept override {
    auto state = card.snapshot();
    if (inspection_pending) state.result = hmi::storage::StorageResult::busy;
    return state;
  }
  void finish_inspection() {
    assert(inspection_pending);
    inspection_pending = false;
    hold_inspect = false;
    assert(card.request(hmi::storage::StorageOperation::inspect));
  }

  hmi::platform::windows::VirtualStorageAccess card;
  bool hold_inspect = false;
  bool inspection_pending = false;
};

lv_obj_t* visible_label(lv_obj_t* widget, const char* text) {
  if (lv_obj_has_flag(widget, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(widget, &lv_label_class) && std::strcmp(lv_label_get_text(widget), text) == 0) {
    return widget;
  }
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(widget); ++index) {
    if (auto* found = visible_label(lv_obj_get_child(widget, index), text)) return found;
  }
  return nullptr;
}

unsigned visible_thumbnails(lv_obj_t* widget) {
  if (lv_obj_has_flag(widget, LV_OBJ_FLAG_HIDDEN)) return 0U;
  unsigned count = lv_obj_check_type(widget, &lv_img_class) && lv_obj_get_width(widget) == 72;
  for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(widget); ++index) {
    count += visible_thumbnails(lv_obj_get_child(widget, index));
  }
  return count;
}

void verify_confirmation_layout(const char* title, const char* cancel, const char* confirm) {
  auto* screen = lv_scr_act();
  lv_obj_update_layout(screen);
  auto* question = visible_label(screen, title);
  assert(question);
  auto* panel = lv_obj_get_parent(question);
  auto* scrim = lv_obj_get_parent(panel);
  assert(lv_obj_get_parent(scrim) == screen);
  assert(lv_obj_get_child(screen, -1) == scrim);
  assert(lv_obj_has_flag(scrim, LV_OBJ_FLAG_CLICKABLE));
  lv_area_t bounds{}, shaded{}, card{}, left{}, right{}, heading{};
  lv_obj_get_coords(screen, &bounds);
  lv_obj_get_coords(scrim, &shaded);
  lv_obj_get_coords(panel, &card);
  lv_obj_get_coords(question, &heading);
  assert(shaded.x1 == bounds.x1 && shaded.y1 == bounds.y1 &&
         shaded.x2 == bounds.x2 && shaded.y2 == bounds.y2);
  assert(std::abs(card.x1 + card.x2 - bounds.x1 - bounds.x2) <= 1);
  assert(std::abs(card.y1 + card.y2 - bounds.y1 - bounds.y2) <= 1);
  lv_point_t header{60, 40};
  assert(lv_indev_search_obj(screen, &header) == scrim);
  auto* cancel_label = visible_label(panel, cancel);
  auto* confirm_label = visible_label(panel, confirm);
  assert(cancel_label && confirm_label);
  lv_obj_get_coords(lv_obj_get_parent(cancel_label), &left);
  lv_obj_get_coords(lv_obj_get_parent(confirm_label), &right);
  assert(lv_obj_get_style_text_align(question, 0) == LV_TEXT_ALIGN_CENTER);
  assert(left.x2 < right.x1 && left.y1 == right.y1 && left.y2 == right.y2);
  assert(std::abs(lv_area_get_width(&left) - lv_area_get_width(&right)) <= 1);
  assert(lv_area_get_height(&left) >= 48 && heading.y2 < left.y1);
  assert(left.x1 > card.x1 && right.x2 < card.x2 && left.y2 < card.y2);
}

void press(const char* text, bool last = false, lv_event_code_t code = LV_EVENT_SHORT_CLICKED) {
  auto* label = visible_label(lv_scr_act(), text);
  assert(label);
  if (last) {
    // 확인창이 열리면 같은 문구를 가진 뒤쪽 화면 대신 scrim의 버튼을 누른다.
    auto* question = visible_label(lv_scr_act(), "Delete this photo?");
    assert(question);
    label = visible_label(lv_obj_get_parent(question), text);
    assert(label);
  }
  auto* button = lv_obj_get_parent(label);
  assert(!lv_obj_has_state(button, LV_STATE_DISABLED));
  lv_event_send(button, code, nullptr);
}
}  // namespace

int main(int argc, char** argv) {
  using hmi::camera::CameraSession;

  bool compact = false;
  const char* screenshot_prefix = nullptr;
  for (int index = 1; index < argc; ++index) {
    if (std::strcmp(argv[index], "--compact") == 0) {
      compact = true;
    } else if (std::strcmp(argv[index], "--screenshot") == 0 && index + 1 < argc) {
      screenshot_prefix = argv[++index];
    } else {
      return 2;
    }
  }
  const lv_coord_t width = compact ? 1024 : 1280;
  const lv_coord_t height = compact ? 600 : 800;
  const bool visible = hmi::samples::suite::test::show_window();
  lv_init();
  hmi::platform::windows::SdlLvglPort display;
  assert(display.begin("Camera gallery interaction test", visible, width, height));
  GalleryTestStorage storage;
  hmi::storage::StorageAccessController storage_access(storage);
  auto& sd_port = storage.card;
  assert(storage_access.request(hmi::storage::StorageOperation::inspect));
  hmi::platform::windows::camera::VirtualCameraPort camera;
  hmi::platform::windows::camera::VirtualGalleryStorage files(&sd_port);
  hmi::camera::CameraGalleryController gallery(camera, files);
  hmi::platform::windows::power::MemoryScreenPowerSettings power_store;
  hmi::power::ScreenPowerController power;
  bool radio_suspended = false;
  hmi::power::PowerSavingPorts power_ports{};
  power_ports.backlight = {nullptr, [](void*, hmi::power::BacklightMode) noexcept { return true; }};
  power_ports.store = power_store.store();
  power_ports.radio = {&radio_suspended, [](void* context, bool suspended) noexcept {
                         *static_cast<bool*>(context) = suspended;
                         return true;
                       }};
  assert(power.begin(power_ports));
  auto power_settings = power.snapshot().settings;
  power_settings.wifi_off_when_screen_off = true;
  assert(power.apply_settings(power_settings) == hmi::power::SettingsResult::saved);
  hmi::profiles::AppContext context;
  context.host_name = "windows-test";
  context.storage = &storage_access;
  context.camera_controller = &gallery;
  context.screen_power = &power;
  auto app = std::make_unique<hmi::samples::suite::SampleSuiteApp>();
  assert(app->begin(context));
  const auto advance = [&] {
    for (int step = 0; step < 6; ++step) {
      camera.advance();
      files.advance();
      hmi::camera::sync_gallery_media(gallery, storage_access.snapshot());
      lv_tick_inc(65);
      lv_timer_handler();
    }
    lv_obj_update_layout(lv_scr_act());
  };
  const auto screenshot = [&](const char* suffix) {
    if (screenshot_prefix) {
      lv_obj_invalidate(lv_scr_act());
      lv_refr_now(nullptr);
      assert(display.save_screenshot((std::string(screenshot_prefix) + suffix).c_str()));
      if (visible) SDL_Delay(250);
    }
  };

  press("한국어", false, LV_EVENT_CLICKED);
  press("카메라와 사진", false, LV_EVENT_CLICKED);
  advance();
  assert(gallery.snapshot().session == CameraSession::previewing);
  // 소등 시간이 지나도 호스트가 LVGL을 처리한 뒤에는 화면과 무선이 켜져 있어야 한다.
  const auto tick_past_screen_timeout = [&] {
    lv_tick_inc(181000);
    lv_timer_handler();
    power.tick(lv_disp_get_inactive_time(nullptr));
  };
  tick_past_screen_timeout();
  assert(power.snapshot().state == hmi::power::ScreenPowerState::awake && !radio_suspended);
  assert(visible_label(lv_scr_act(), "저장된 사진이 없습니다."));
  auto* capture_label = visible_label(lv_scr_act(), "촬영");
  assert(capture_label);
  lv_area_t bounds{};
  lv_obj_get_coords(lv_obj_get_parent(capture_label), &bounds);
  assert(bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 < width && bounds.y2 < height);
  screenshot(".ko-empty.bmp");

  press("촬영");
  press("촬영");
  advance();
  assert(gallery.snapshot().item_count == 1U);
  assert(gallery.snapshot().capture_revision == 1U);
  assert(files.exists("IMG_1.jpg"));
  auto* saved_name = visible_label(lv_scr_act(), "IMG_1.jpg");
  assert(saved_name && visible_thumbnails(lv_obj_get_parent(saved_name)) == 1U);
  assert(gallery.snapshot().session == CameraSession::previewing && !files.has_viewer_lease());
  press("IMG_1.jpg");
  advance();
  assert(gallery.snapshot().session == CameraSession::viewing);
  assert(gallery.snapshot().selected_id == 1U && files.has_viewer_lease());

  press("삭제");
  verify_confirmation_layout("이 사진을 삭제할까요?", "취소", "삭제");
  screenshot(".ko-confirm.bmp");
  press("취소");
  assert(files.exists("IMG_1.jpg"));

  press("English", false, LV_EVENT_CLICKED);
  press("Theme · Light", false, LV_EVENT_CLICKED);
  press("Dark", false, LV_EVENT_CLICKED);
  advance();
  assert(gallery.snapshot().selected_id == 1U && files.has_viewer_lease());
  assert(visible_label(lv_scr_act(), "Saved photos"));
  assert(visible_thumbnails(lv_scr_act()) == 1U);
  screenshot(".en-viewer.bmp");

  press("Delete");
  press("Cancel");
  assert(files.exists("IMG_1.jpg"));
  press("Delete");
  verify_confirmation_layout("Delete this photo?", "Cancel", "Delete");
  screenshot(".en-confirm.bmp");
  press("Delete", true);
  advance();
  assert(!files.exists("IMG_1.jpg") && gallery.snapshot().item_count == 0U);
  assert(gallery.snapshot().session == CameraSession::previewing);
  assert(camera.running() && visible_label(lv_scr_act(), "No saved photos."));
  assert(!visible_label(lv_scr_act(), "Photo saved."));
  files.fail_next(hmi::camera::GalleryError::full);
  press("Capture");
  advance();
  assert(visible_label(lv_scr_act(), "SD card is full."));
  assert(gallery.snapshot().item_count == 0U);
  assert(visible_thumbnails(lv_scr_act()) == 0U);
  press("Back to Dashboard", false, LV_EVENT_CLICKED);
  advance();
  assert(visible_label(lv_scr_act(), "Camera & Gallery"));
  assert(!camera.running() && camera.outstanding() == 0U && !files.has_viewer_lease());

  assert(files.seed("IMG_9.jpg", decltype(files)::FileKind::corrupt));
  assert(files.seed("IMG_8.jpg"));
  storage.hold_inspect = true;
  press("Camera & Gallery", false, LV_EVENT_CLICKED);
  advance();
  assert(storage.inspection_pending && gallery.snapshot().session == CameraSession::idle && !files.busy());
  storage.finish_inspection();
  advance();
  auto* existing = visible_label(lv_scr_act(), "IMG_8.jpg");
  assert(existing && visible_thumbnails(lv_obj_get_parent(existing)) == 1U);
  assert(camera.running() && !files.has_viewer_lease());
  press("IMG_9.jpg");
  advance();
  assert(visible_label(lv_scr_act(), "Could not open the photo."));
  assert(!files.has_viewer_lease());
  press("Back to Dashboard", false, LV_EVENT_CLICKED);
  advance();
  assert(gallery.snapshot().session == CameraSession::idle && !camera.running());
  tick_past_screen_timeout();
  assert(power.snapshot().state == hmi::power::ScreenPowerState::off && radio_suspended);
  lv_disp_trig_activity(lv_disp_get_default());
  power.tick(lv_disp_get_inactive_time(nullptr));
  assert(power.snapshot().state == hmi::power::ScreenPowerState::awake && !radio_suspended);
  press("Camera & Gallery", false, LV_EVENT_CLICKED);
  advance();
  assert(gallery.snapshot().session == CameraSession::previewing);
  for (const char* filename : {"IMG_10.jpg", "IMG_11.jpg", "IMG_12.jpg", "IMG_13.jpg", "IMG_14.jpg"}) {
    assert(files.seed(filename));
  }
  assert(gallery.refresh());
  advance();
  for (const char* filename : {"IMG_10.jpg", "IMG_11.jpg", "IMG_12.jpg", "IMG_13.jpg", "IMG_14.jpg"}) {
    press(filename);
    advance();
    assert(gallery.snapshot().session == CameraSession::viewing && files.has_viewer_lease());
    press("Preview");
    advance();
  }
  assert(visible_thumbnails(lv_scr_act()) == 6U);
  press("Capture");
  advance();
  const auto latest = hmi::camera::photo_filename(gallery.snapshot().last_saved_id);
  auto* latest_name = visible_label(lv_scr_act(), latest.data());
  assert(latest_name && visible_thumbnails(lv_obj_get_parent(latest_name)) == 1U);
  assert(visible_thumbnails(lv_scr_act()) == 7U && !files.has_viewer_lease());
  sd_port.set_inserted(false);
  press("Refresh photos");
  advance();
  assert(visible_label(lv_scr_act(), "Check the SD card."));
  assert(visible_thumbnails(lv_scr_act()) == 0U);
  auto* unavailable_capture = visible_label(lv_scr_act(), "Capture");
  assert(unavailable_capture && lv_obj_has_state(lv_obj_get_parent(unavailable_capture), LV_STATE_DISABLED));
  sd_port.set_inserted(true);
  press("Refresh photos");
  advance();
  assert(gallery.snapshot().storage_ready && visible_label(lv_scr_act(), latest.data()));
  assert(gallery.refresh());
  assert(!storage_access.request(hmi::storage::StorageOperation::expose_usb));
  advance();
  gallery.cancel_thumbnail();
  assert(storage_access.request(hmi::storage::StorageOperation::expose_usb));
  advance();
  assert(gallery.snapshot().storage_error == hmi::camera::GalleryError::pc_owner);
  assert(!camera.running() && camera.outstanding() == 0U);
  assert(storage_access.request(hmi::storage::StorageOperation::reclaim_usb));
  advance();
  assert(camera.running() && gallery.snapshot().storage_ready);
  press("Back to Dashboard", false, LV_EVENT_CLICKED);
  advance();
  assert(!camera.running());

  // 페이지가 닫힌 동안 카드를 바꿔도 다음 진입에서 이전 카드의 사진을 표시하지 않는다.
  sd_port.replace_media();
  advance();
  assert(!gallery.snapshot().storage_ready && gallery.snapshot().item_count == 0U);
  press("Camera & Gallery", false, LV_EVENT_CLICKED);
  advance();
  assert(gallery.snapshot().storage_ready && gallery.snapshot().item_count == 0U);
  assert(!visible_label(lv_scr_act(), latest.data()));
}
