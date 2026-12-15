#pragma once

#include "hmi/ui/date_time_view.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 샘플의 문구와 서비스를 공통 날짜·시각 뷰에 연결하고 뷰의 수명을 소유한다. */
class DateTimePage final : public SamplePage {
 public:
  bool mount(lv_obj_t* parent, const PageContext& context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  hmi::ui::DateTimeView view_;
};

}  // namespace hmi::samples::suite
