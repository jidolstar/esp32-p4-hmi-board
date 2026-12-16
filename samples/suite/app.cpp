#include "app.hpp"

#include <iterator>
#include <utility>

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"
#include "page_registry.hpp"
#include "ui/polylink_ci.hpp"

namespace hmi::samples::suite {
namespace {

// 7인치 sample-suite의 원본 WAV를 두 호스트가 사용하는 모노 PCM으로 변환했다.
constexpr std::int16_t kVolumePreview[] = {
#include "generated/volume_preview.inc"
};
constexpr hmi::audio::PreviewClip kPreview{kVolumePreview,
    sizeof(kVolumePreview) / sizeof(kVolumePreview[0])};

struct ThemeChoice {
  hmi::ui::ThemeId id;
  generated::TextId caption;
};

constexpr ThemeChoice kThemeChoices[] = {
    {hmi::ui::kLightTheme, generated::TextId::theme_light},
    {hmi::ui::kDarkTheme, generated::TextId::theme_dark},
};

}  // namespace

SampleSuiteApp::~SampleSuiteApp() {
  close_theme_menu();
  if (time_timer_) {
    lv_timer_del(time_timer_);
  }
  if (wifi_timer_) {
    lv_timer_del(wifi_timer_);
  }
  if (navigation_timer_) {
    lv_timer_del(navigation_timer_);
  }
  close_page();
  dashboard_.unmount();
  if (root_) {
    lv_obj_del(root_);
  }
}

bool SampleSuiteApp::begin(const profiles::AppContext &context) {
  if (root_ || generated::page_descriptor_count() == 0U ||
      !theme_.initialize(polylink_themes())) {
    return false;
  }

  if (context.level_settings.set_preview_clip) {
    context.level_settings.set_preview_clip(context.level_settings.context, kPreview);
  }
  // 복원 실패 시에도 Dashboard와 다른 샘플은 사용할 수 있다.
  levels_.begin(context.level_settings);
  clip_playback_ = context.clip_playback;
  ap_control_ = context.ap_control;
  camera_controller_ = context.camera_controller;
  screen_power_ = context.screen_power;
  mqtt_monitor_ = context.mqtt_monitor;
  mqtt_settings_store_ = context.mqtt_settings_store;
  board_id_ = context.board_id;
  using namespace hmi::ui;
  root_ = create_panel(lv_scr_act(), theme_, PanelRole::screen, {lv_pct(100), lv_pct(100), 20, 12});
  auto *header = create_panel(root_, theme_, PanelRole::plain,
      {lv_pct(100), 58, 0, 10, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  if (!header) return false;

  const auto back = create_action(header, theme_, {""}, ButtonVariant::kTonal, on_back, this);
  brand_tile_ = create_polylink_brand_tile(header, theme_);
  title_ = create_label(header, "", theme_, TextRole::kDisplay);
  const auto appearance = create_action(header, theme_, {""}, ButtonVariant::kOutlined, on_theme, this);
  const auto language = create_action(header, theme_, suite_text::resolve(
      hmi::i18n::Locale::ko_kr, generated::TextId::locale_ko), ButtonVariant::kTonal, on_locale, this);
  if (!back || !brand_tile_ || !title_ || !appearance || !language) return false;

  back_button_ = back.button;
  back_label_ = back.caption;
  theme_label_ = appearance.caption;
  locale_label_ = language.caption;
  configure_multiline(title_, 0, LV_SIZE_CONTENT, 5);
  lv_obj_set_flex_grow(title_, 1);
  refresh_theme_button();
  refresh_header();

  navigation_timer_ = lv_timer_create(apply_navigation, 1, this);
  if (!navigation_timer_) {
    return false;
  }
  lv_timer_pause(navigation_timer_);
  storage_ = context.storage;
  if (context.wifi_registration) {
    wifi_registration_ = context.wifi_registration;
    wifi_input_trace_ = context.wifi_input_trace;
    // 첫 LVGL 순회 이후 저장된 연결을 복원하고 페이지 밖에서도 STA를 진행한다.
    wifi_timer_ = lv_timer_create([](lv_timer_t *timer) {
      auto &app = *static_cast<SampleSuiteApp *>(timer->user_data);
      const auto now = lv_tick_get();
      if (!app.wifi_started_) {
        app.wifi_registration_->begin(now, true);
        app.wifi_started_ = true;
      }
      app.wifi_registration_->tick(now);
    }, 100, this);
    if (!wifi_timer_) {
      return false;
    }
  }
  if (context.time_ports) {
    auto time_ports = *context.time_ports;
    time_ports.update = hmi::time::date_time_model_sink(time_model_);
    const auto now = lv_tick_get();
    time_model_.begin(now);
    hmi::time::TimeSyncPolicy policy;
    policy.update_rtc_from_network = time_ports.rtc.write != nullptr;
    if (!time_controller_.begin(time_ports, now, policy)) {
      return false;
    }
    time_timer_ = lv_timer_create([](lv_timer_t *timer) {
      auto &app = *static_cast<SampleSuiteApp *>(timer->user_data);
      const auto tick = lv_tick_get();
      app.time_controller_.tick(tick);
      app.time_model_.tick(tick);
    }, 100, this);
    if (!time_timer_) {
      return false;
    }
  }
  return dashboard_.mount(root_, locale_, theme_, generated::page_descriptors(),
                          generated::page_descriptor_count(), on_select, this);
}

bool SampleSuiteApp::handle_utf8_input(const char *text) noexcept {
  return !theme_scrim_ && page_ && page_->handle_utf8_input(text);
}

bool SampleSuiteApp::handle_key(profiles::AppKey key) noexcept {
  return !theme_scrim_ && page_ && page_->handle_key(key);
}

void SampleSuiteApp::on_locale(lv_event_t *event) {
  auto &app = *static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  app.locale_ = app.locale_ == hmi::i18n::Locale::en_us
                    ? hmi::i18n::Locale::ko_kr : hmi::i18n::Locale::en_us;
  app.refresh_locale();
}

void SampleSuiteApp::on_theme(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto &app = *static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  if (app.theme_scrim_) app.close_theme_menu();
  else app.open_theme_menu();
}

void SampleSuiteApp::on_theme_choice(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto &app = *static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  // 패널의 첫 자식은 제목이다. 그 뒤에 프로필 순서대로 선택 버튼을 둔다.
  const auto index = lv_obj_get_index(lv_event_get_target(event));
  if (index == 0 || index > std::size(kThemeChoices)) return;

  const auto id = kThemeChoices[index - 1].id;
  app.close_theme_menu();
  if (id != app.theme_.theme_id() && app.theme_.set_theme(id)) {
    if (app.page_) {
      app.page_->theme_changed();
    }
    app.refresh_theme_button();
  }
}

void SampleSuiteApp::open_theme_menu() {
  using hmi::ui::ButtonVariant;
  theme_scrim_ = hmi::ui::create_modal_scrim(root_, theme_);
  auto *panel = hmi::ui::create_modal_panel(theme_scrim_, theme_, 360, LV_SIZE_CONTENT);
  if (!panel) {
    close_theme_menu();
    return;
  }
  lv_obj_set_style_pad_all(panel, 16, 0);
  lv_obj_set_style_pad_row(panel, 8, 0);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_bg_opa(theme_scrim_, LV_OPA_TRANSP, 0);
  lv_obj_add_event_cb(theme_scrim_, on_theme, LV_EVENT_CLICKED, this);

  auto *title = hmi::ui::create_label(panel, "", theme_, hmi::ui::TextRole::kTitle);
  if (!title) {
    close_theme_menu();
    return;
  }
  suite_text::label(title, locale_, generated::TextId::theme_title);
  for (const auto &choice : kThemeChoices) {
    const bool selected = choice.id == theme_.theme_id();
    const auto variant = selected ? ButtonVariant::kTonal : ButtonVariant::kText;
    auto *button = hmi::ui::create_button(panel, "", theme_, variant, on_theme_choice, this);
    if (!button) {
      close_theme_menu();
      return;
    }
    lv_obj_set_size(button, lv_pct(100), 48);
    suite_text::label(lv_obj_get_child(button, 0), locale_, choice.caption);
    if (auto *mark = hmi::ui::create_selection_mark(button, theme_)) {
      lv_obj_align(mark, LV_ALIGN_RIGHT_MID, 0, 0);
      hmi::ui::set_selection_mark(mark, selected);
    }
  }
  const auto close = hmi::ui::create_action(panel, theme_,
      suite_text::resolve(locale_, generated::TextId::theme_close), ButtonVariant::kText,
      on_theme, this, lv_pct(100));
  if (!close) {
    close_theme_menu();
    return;
  }
  lv_obj_align_to(panel, lv_obj_get_parent(theme_label_), LV_ALIGN_OUT_BOTTOM_RIGHT, 0, 8);
}

void SampleSuiteApp::close_theme_menu() {
  if (auto *scrim = std::exchange(theme_scrim_, nullptr)) lv_obj_del(scrim);
}

void SampleSuiteApp::refresh_locale() {
  // 언어 전환 버튼은 항상 전환 대상 언어로 표시한다.
  const bool english = locale_ == hmi::i18n::Locale::en_us;
  suite_text::label(locale_label_, english ? hmi::i18n::Locale::ko_kr : hmi::i18n::Locale::en_us,
                    english ? generated::TextId::locale_ko : generated::TextId::locale_en);
  refresh_theme_button();
  refresh_header();
  dashboard_.set_locale(locale_);
  if (page_) {
    page_->set_locale(locale_);
  }
}

void SampleSuiteApp::refresh_theme_button() {
  for (const auto &choice : kThemeChoices) {
    if (choice.id == theme_.theme_id()) {
      suite_text::format_label(theme_label_, locale_, generated::TextId::theme_current,
                              hmi::i18n::FormatArgument::text(
                                  "mode", generated::text(locale_, choice.caption)));
      return;
    }
  }
}

void SampleSuiteApp::refresh_header() {
  if (active_page_) {
    lv_obj_clear_flag(back_button_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(brand_tile_, LV_OBJ_FLAG_HIDDEN);
    suite_text::label(back_label_, locale_, generated::text_id(page_->back_label_key()));
    suite_text::label(title_, locale_, generated::text_id(active_page_->title_key));
  } else {
    lv_obj_add_flag(back_button_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(brand_tile_, LV_OBJ_FLAG_HIDDEN);
    suite_text::label(title_, locale_, generated::TextId::dashboard_title);
  }
}

void SampleSuiteApp::on_select(void *context, const PageDescriptor &page) {
  auto &app = *static_cast<SampleSuiteApp *>(context);
  app.pending_page_ = &page;
  lv_timer_resume(app.navigation_timer_);
}

void SampleSuiteApp::on_back(lv_event_t *event) {
  auto *app = static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  if (!app->page_ || !app->page_->handle_back()) {
    request_dashboard(app);
  }
}

void SampleSuiteApp::request_dashboard(void *context) {
  auto &app = *static_cast<SampleSuiteApp *>(context);
  app.pending_page_ = nullptr;
  lv_timer_resume(app.navigation_timer_);
}

void SampleSuiteApp::apply_navigation(lv_timer_t *timer) {
  // LVGL의 입력 이벤트가 반환된 다음 화면을 제거한다.
  auto &app = *static_cast<SampleSuiteApp *>(timer->user_data);
  lv_timer_pause(timer);
  const auto *page = app.pending_page_;
  app.pending_page_ = nullptr;
  if (page) {
    app.open_page(*page);
  } else {
    app.close_page();
    app.dashboard_.set_visible(true);
  }
  app.refresh_header();
}

void SampleSuiteApp::open_page(const PageDescriptor &descriptor) {
  if (page_) {
    return;
  }
  page_.reset(descriptor.create());
  if (!page_) {
    return;
  }

  // 입력 페이지가 실제 가용 영역을 계산할 수 있도록 기존 화면을 먼저 레이아웃에서 뺀다.
  dashboard_.set_visible(false);
  page_shell_ = lv_obj_create(root_);
  lv_obj_remove_style_all(page_shell_);
  lv_obj_set_width(page_shell_, lv_pct(100));
  lv_obj_set_flex_grow(page_shell_, 1);
  lv_obj_clear_flag(page_shell_, LV_OBJ_FLAG_SCROLLABLE);

  if (!page_->mount(page_shell_,
                    {locale_, &theme_, &levels_, wifi_registration_, wifi_input_trace_, storage_,
                     time_timer_ ? &time_runtime_ : nullptr, clip_playback_,
                     ap_control_, request_dashboard, this, camera_controller_, screen_power_, board_id_,
                     mqtt_monitor_, mqtt_settings_store_})) {
    close_page();
    dashboard_.set_visible(true);
    return;
  }
  active_page_ = &descriptor;
}

void SampleSuiteApp::close_page() {
  page_.reset();
  active_page_ = nullptr;
  if (page_shell_) {
    lv_obj_del(page_shell_);
    page_shell_ = nullptr;
  }
}

}  // namespace hmi::samples::suite
