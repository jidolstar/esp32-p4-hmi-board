#pragma once

#include <lvgl.h>

namespace hmi::profiles {

enum class PageSection { kMonitor, kSettings };

/** 레지스트리가 생성하는 정적 페이지 메타데이터다. 생성한 페이지의 소유권은 앱에 넘긴다. */
template <typename Page>
struct PageDescriptor {
  using PageType = Page;

  const char *id;
  const char *dashboard_title_key;
  const char *title_key;
  const char *description_key;
  int order;
  const char *data_key;
  Page *(*create)() noexcept;
  PageSection section = PageSection::kMonitor;
  const char *dashboard_symbol = LV_SYMBOL_FILE;
};

}  // namespace hmi::profiles
