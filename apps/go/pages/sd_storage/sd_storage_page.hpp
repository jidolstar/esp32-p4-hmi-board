#pragma once

#include <array>
#include <optional>

#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** SD 상태와 용량을 읽고, PC 연결은 앱의 전역 USB 화면으로 넘긴다. */
class SdStoragePage final : public Page {
 public:
  ~SdStoragePage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;

 private:
  static void on_action(lv_event_t *event);
  static void on_timer(lv_timer_t *timer);
  void refresh();

  std::optional<PageContext> context_;
  go_text::Bindings<11> labels_;
  lv_obj_t *state_ = nullptr;
  lv_obj_t *owner_ = nullptr;
  lv_obj_t *filesystem_ = nullptr;
  std::array<lv_obj_t *, 3> capacity_{};
  lv_obj_t *usage_ = nullptr;
  lv_obj_t *message_ = nullptr;
  ui::ActionButton action_;
  ui::ActionButton inspect_;
  ui::ActionButton verify_;
  lv_timer_t *timer_ = nullptr;
};

}  // namespace hmi::apps::go
