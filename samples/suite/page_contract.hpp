#pragma once

#include <lvgl.h>

#include "hmi/i18n/locale.hpp"
#include "profiles/runtime/app_contract.hpp"

namespace hmi::ui { class UiTheme; }
namespace hmi::settings { class LevelSettings; }
namespace hmi::time { struct TimeRuntime; }

namespace hmi::samples::suite {

/** 앱이 소유한 언어와 테마를 페이지에 전달한다. 테마는 페이지보다 오래 유지된다. */
struct PageContext {
  hmi::i18n::Locale locale = hmi::i18n::Locale::en_us;
  hmi::ui::UiTheme *theme = nullptr;
  hmi::settings::LevelSettings *levels = nullptr;
  hmi::connectivity::WifiStaRegistration *wifi_registration = nullptr;
  profiles::WifiInputTrace wifi_input_trace = nullptr;
  hmi::storage::StorageAccessPort *storage = nullptr;
  const hmi::time::TimeRuntime *time_runtime = nullptr;
  hmi::audio::ClipPlaybackPort clip_playback{};
  hmi::connectivity::WifiApWebController *ap_control = nullptr;
  // 화면 종료를 다음 LVGL 순회에 예약한다. 페이지는 콜백 안에서 파괴되지 않는다.
  void (*request_dashboard)(void *) = nullptr;
  void *navigation_context = nullptr;
  hmi::camera::CameraGalleryController *camera_controller = nullptr;
  hmi::power::ScreenPowerController *screen_power = nullptr;
  const char *board_id = nullptr;
  hmi::mqtt::MqttMonitor *mqtt_monitor = nullptr;
  const hmi::mqtt::MqttSettingsStore *mqtt_settings_store = nullptr;
};

/**
 * 페이지는 앱이 제공한 내용 영역에 뷰를 한 번 생성한다.
 * 소멸 시 위젯·타이머·콜백을 정리하며 앱은 그 뒤에 부모 영역을 제거한다.
 */
class SamplePage {
 public:
  virtual ~SamplePage() = default;
  virtual bool mount(lv_obj_t *parent, const PageContext &context) = 0;
  virtual void set_locale(hmi::i18n::Locale) {}
  // 공유 스타일을 갱신한 뒤, 자체 렌더링 색을 가진 위젯만 다시 칠한다.
  virtual void theme_changed() {}
  /** 공통 상단바에서 사용할 뒤로 버튼의 카탈로그 키를 반환한다. */
  virtual const char* back_label_key() const noexcept { return "common.back"; }
  /** 종료 확인처럼 비동기 정리가 필요한 페이지는 복귀 요청을 직접 처리한다. */
  virtual bool handle_back() noexcept { return false; }
  virtual bool handle_utf8_input(const char *) noexcept { return false; }
  virtual bool handle_key(profiles::AppKey) noexcept { return false; }
};

enum class PageSection { kMonitor, kSettings };

struct PageDescriptor {
  const char *id;
  const char *dashboard_title_key;
  const char *title_key;
  const char *description_key;
  int order;
  const char *data_key;
  SamplePage *(*create)() noexcept;
  PageSection section = PageSection::kMonitor;
  const char *dashboard_symbol = LV_SYMBOL_FILE;
};

}  // namespace hmi::samples::suite
