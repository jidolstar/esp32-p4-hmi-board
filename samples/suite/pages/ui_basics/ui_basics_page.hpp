#pragma once

#include "hmi/ui/components.hpp"
#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 버튼, 스크롤, 토스트, 확인 대화상자 사례를 구성하며 위젯과 타이머를 함께 정리한다. */
class UiBasicsPage final : public SamplePage {
 public:
  ~UiBasicsPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  bool mount_controls(lv_obj_t *parent);
  bool mount_list(lv_obj_t *parent);
  void render_counts();
  void show_toast();
  void open_dialog();
  static void on_press(lv_event_t *event);
  static void on_hold(lv_event_t *event);
  static void on_toast(lv_event_t *event);
  static void on_toast_timeout(void *context) noexcept;
  static void on_dialog(lv_event_t *event);
  static void on_dialog_choice(lv_event_t *event);

  lv_obj_t *root_ = nullptr;
  lv_obj_t *counts_ = nullptr;
  lv_obj_t *feedback_ = nullptr;
  hmi::ui::UiTheme *theme_ = nullptr;
  hmi::ui::Toast toast_;
  hmi::ui::ConfirmationWidgets dialog_;
  suite_text::Bindings<16> captions_;
  generated::TextId feedback_id_ = generated::TextId::count;
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  unsigned press_count_ = 0;
  unsigned long_press_count_ = 0;
};

}  // namespace hmi::samples::suite
