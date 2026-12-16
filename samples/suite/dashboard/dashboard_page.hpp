#pragma once

#include <array>
#include <cstddef>

#include "hmi/display/scroll_reuse_source.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 레지스트리의 항목을 표시하고 선택을 앱에 전달한다. 부모와 디스크립터는 앱이 보장한다. */
class DashboardPage {
 public:
  using Select = void (*)(void *, const PageDescriptor &);

  DashboardPage() = default;
  DashboardPage(const DashboardPage &) = delete;
  DashboardPage &operator=(const DashboardPage &) = delete;
  ~DashboardPage();

  bool mount(lv_obj_t *parent, hmi::i18n::Locale locale,
             hmi::ui::UiTheme &theme,
             const PageDescriptor *pages, std::size_t count,
             Select select, void *context);
  void set_locale(hmi::i18n::Locale locale);
  void unmount();
  void set_visible(bool visible);

 private:
  struct SectionWidgets {
    lv_obj_t *column = nullptr;
    lv_obj_t *heading = nullptr;
  };

  static void on_select(lv_event_t *event);

  hmi::display::ScrollReuseSource scroll_reuse_{};
  lv_obj_t *root_ = nullptr;
  std::array<SectionWidgets, 2> sections_{};
  Select select_ = nullptr;
  void *context_ = nullptr;
};

}  // namespace hmi::samples::suite
