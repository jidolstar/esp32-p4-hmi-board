#pragma once

#include "appearance/appearance_page.hpp"

namespace hmi::apps::go {

/** 등록된 설정의 진입점과 빠른 표시 설정을 배치한다. 상세 페이지 전환은 앱이 관리한다. */
class SettingsHub final : public Page {
 public:
  using OpenSetting = void (*)(void *, const PageDescriptor &) noexcept;
  explicit SettingsHub(OpenSetting open) noexcept : open_(open) {}
  ~SettingsHub() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;
  void theme_changed() noexcept override;

 private:
  static void on_tile(lv_event_t *event);
  static void poll(lv_timer_t *timer);
  void refresh_tiles();
  void refresh_status();

  OpenSetting open_;
  AppearancePage appearance_;
  std::optional<PageContext> context_;
  go_text::Bindings<3> labels_;
  lv_obj_t *tiles_ = nullptr;
  lv_obj_t *wifi_ = nullptr;
  lv_obj_t *account_ = nullptr;
  lv_timer_t *timer_ = nullptr;
  bool wifi_online_ = false;
};

}  // namespace hmi::apps::go
