#pragma once

#include <optional>

#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** 앱이 소유하는 로케일과 테마를 편집한다. 선택지와 레이블은 페이지 영역이 소유한다. */
class AppearancePage final : public Page {
 public:
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;
  void theme_changed() noexcept override;

 private:
  struct Choice {
    ui::ActionButton action;
    lv_obj_t *mark = nullptr;
    void select(bool selected) const noexcept;
  };

  static void on_theme(lv_event_t *event);
  static void on_locale(lv_event_t *event);
  bool create_choice(lv_obj_t *row, Choice &choice, generated::TextId id, lv_event_cb_t handler);

  std::optional<PageContext> context_;
  go_text::Bindings<8> labels_;
  Choice light_;
  Choice dark_;
  Choice english_;
  Choice korean_;
};

}  // namespace hmi::apps::go
