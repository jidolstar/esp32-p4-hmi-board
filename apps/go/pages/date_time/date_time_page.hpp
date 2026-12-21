#pragma once

#include <optional>

#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** 앱의 시계와 자동 동기화 상태를 표시한다. 플랫폼 시계에는 직접 기록하지 않는다. */
class DateTimePage final : public Page {
 public:
  ~DateTimePage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;

 private:
  static void on_timer(lv_timer_t *timer);
  void refresh();
  std::optional<PageContext> context_;
  go_text::Bindings<4> labels_;
  lv_obj_t *date_ = nullptr;
  lv_obj_t *time_ = nullptr;
  lv_obj_t *source_ = nullptr;
  lv_obj_t *rtc_ = nullptr;
  lv_obj_t *network_ = nullptr;
  lv_timer_t *timer_ = nullptr;
};

}  // namespace hmi::apps::go
