#pragma once

#include <lvgl.h>

namespace hmi::samples::suite {

/** 등록된 페이지는 전달받은 LVGL 부모 아래에 뷰를 만들고 자신의 뷰를 정리한다. */
class SamplePage {
 public:
  virtual ~SamplePage() = default;
  virtual void mount(lv_obj_t *parent) = 0;
};

enum class PageSection { kMonitor, kSettings };

struct PageDescriptor {
  const char *id;
  const char *dashboard_title_key;
  const char *title_key;
  const char *description_key;
  int order;
  const char *data_key;
  SamplePage *(*create)() noexcept;
  PageSection section = PageSection::kMonitor;
};

}  // namespace hmi::samples::suite
