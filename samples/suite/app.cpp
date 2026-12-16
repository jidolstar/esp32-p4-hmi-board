#include "app.hpp"

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "i18n/catalog.hpp"
#include "page_registry.hpp"
#include "ui/theme_tokens.hpp"

namespace hmi::samples::suite {
namespace {

// 7인치 sample-suite의 원본 WAV를 두 호스트가 사용하는 모노 PCM으로 변환했다.
constexpr std::int16_t kVolumePreview[] = {
#include "generated/volume_preview.inc"
};
constexpr hmi::audio::PreviewClip kPreview{kVolumePreview,
    sizeof(kVolumePreview) / sizeof(kVolumePreview[0])};

}  // namespace

SampleSuiteApp::~SampleSuiteApp() {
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
      !theme_.initialize(hmi::ui::ThemeMode::kLight, suite_theme_tokens())) {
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
  root_ = lv_obj_create(lv_scr_act());
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  theme_.apply_screen(root_);
  lv_obj_set_style_pad_all(root_, 20, 0);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(root_, 14, 0);

  // 7인치 components/page_header.cpp의 제목·복귀·언어 버튼을 하나의 상단바로 모았다.
  auto *header = lv_obj_create(root_);
  lv_obj_remove_style_all(header);
  theme_.apply_header(header);
  lv_obj_set_size(header, lv_pct(100), 66);
  lv_obj_set_style_pad_hor(header, 16, 0);
  lv_obj_set_style_pad_column(header, 16, 0);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

  back_button_ = lv_btn_create(header);
  lv_obj_remove_style_all(back_button_);
  theme_.apply_button(back_button_, hmi::ui::ButtonVariant::kSecondary);
  lv_obj_set_size(back_button_, LV_SIZE_CONTENT, 44);
  lv_obj_set_style_pad_hor(back_button_, 14, 0);
  lv_obj_add_event_cb(back_button_, on_back, LV_EVENT_CLICKED, this);
  back_label_ = lv_label_create(back_button_);
  theme_.apply_label(back_label_, hmi::ui::TextRole::kTitle);
  lv_obj_center(back_label_);

  title_ = lv_label_create(header);
  theme_.apply_label(title_, hmi::ui::TextRole::kDisplay);
  // 카탈로그 문자열은 읽기 전용이다. DOT 모드는 문자열에 말줄임표를 직접 쓴다.
  // https://github.com/lvgl/lvgl/blob/v8.4.0/src/widgets/lv_label.c
  lv_label_set_long_mode(title_, LV_LABEL_LONG_CLIP);
  lv_obj_set_flex_grow(title_, 1);

  auto *theme_button = lv_btn_create(header);
  lv_obj_remove_style_all(theme_button);
  theme_.apply_button(theme_button, hmi::ui::ButtonVariant::kSecondary);
  lv_obj_set_size(theme_button, LV_SIZE_CONTENT, 44);
  lv_obj_set_style_pad_hor(theme_button, 16, 0);
  lv_obj_add_event_cb(theme_button, on_theme, LV_EVENT_CLICKED, this);
  theme_label_ = lv_label_create(theme_button);
  theme_.apply_label(theme_label_, hmi::ui::TextRole::kBody);
  lv_obj_center(theme_label_);
  refresh_theme_button();

  auto *locale_button = lv_btn_create(header);
  lv_obj_remove_style_all(locale_button);
  theme_.apply_button(locale_button, hmi::ui::ButtonVariant::kSecondary);
  lv_obj_set_size(locale_button, LV_SIZE_CONTENT, 44);
  lv_obj_set_style_pad_hor(locale_button, 16, 0);
  lv_obj_add_event_cb(locale_button, on_locale, LV_EVENT_CLICKED, this);
  locale_label_ = lv_label_create(locale_button);
  theme_.apply_label(locale_label_, hmi::ui::TextRole::kAccent);
  lv_obj_center(locale_label_);
  suite_text::label(locale_label_, hmi::i18n::Locale::ko_kr, generated::TextId::locale_ko);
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
  return page_ && page_->handle_utf8_input(text);
}

bool SampleSuiteApp::handle_key(profiles::AppKey key) noexcept {
  return page_ && page_->handle_key(key);
}

void SampleSuiteApp::on_locale(lv_event_t *event) {
  auto &app = *static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  app.locale_ = app.locale_ == hmi::i18n::Locale::en_us
                    ? hmi::i18n::Locale::ko_kr : hmi::i18n::Locale::en_us;
  app.refresh_locale();
}

void SampleSuiteApp::on_theme(lv_event_t *event) {
  auto &app = *static_cast<SampleSuiteApp *>(lv_event_get_user_data(event));
  if (app.theme_.set_mode(app.theme_.opposite_mode())) {
    if (app.page_) {
      app.page_->theme_changed();
    }
    app.refresh_theme_button();
  }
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
  const auto id = theme_.opposite_mode() == hmi::ui::ThemeMode::kDark
                      ? generated::TextId::theme_dark : generated::TextId::theme_light;
  suite_text::label(theme_label_, locale_, id);
}

void SampleSuiteApp::refresh_header() {
  if (active_page_) {
    lv_obj_clear_flag(back_button_, LV_OBJ_FLAG_HIDDEN);
    suite_text::label(back_label_, locale_, generated::text_id(page_->back_label_key()));
    suite_text::label(title_, locale_, generated::text_id(active_page_->title_key));
  } else {
    lv_obj_add_flag(back_button_, LV_OBJ_FLAG_HIDDEN);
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
