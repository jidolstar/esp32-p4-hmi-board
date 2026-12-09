#pragma once

#include "samples/suite/page_contract.hpp"
#include "samples/suite/i18n/catalog.hpp"
#include "hmi/settings/level_settings.hpp"

namespace hmi::samples::suite {

/** 공통 설정 모델의 값과 결과를 밝기·음량 카드에 표시한다. */
class DisplayAudioPage final : public SamplePage {
 public:
  ~DisplayAudioPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(hmi::i18n::Locale locale) override;
  void theme_changed() override;

 private:
  struct Control {
    DisplayAudioPage *page;
    bool volume;
    lv_obj_t *title = nullptr;
    lv_obj_t *description = nullptr;
    lv_obj_t *value = nullptr;
    lv_obj_t *slider = nullptr;
    lv_obj_t *minus = nullptr;
    lv_obj_t *plus = nullptr;
  };

  void mount_control(Control &control);
  void render(Control &control, int level);
  void update_status(hmi::settings::LevelSettingsResult result);
  static void on_adjust(lv_event_t *event);
  static void on_preview(lv_event_t *event);

  hmi::settings::LevelSettings *levels_ = nullptr;
  hmi::ui::UiTheme *theme_ = nullptr;
  hmi::i18n::Locale locale_{};
  generated::TextId status_id_ = generated::TextId::display_audio_status_ready;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *description_ = nullptr;
  lv_obj_t *preview_ = nullptr;
  lv_obj_t *status_ = nullptr;
  Control brightness_{this, false};
  Control volume_{this, true};
};

}  // namespace hmi::samples::suite
