#pragma once

#include <cstdint>

#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 기본 화면과 입력 횟수를 소유한다. LVGL 콜백을 연결한 뷰는 페이지 소멸 시 제거한다. */
class BasicPage final : public SamplePage {
 public:
  BasicPage() = default;
  BasicPage(const BasicPage &) = delete;
  BasicPage &operator=(const BasicPage &) = delete;
  ~BasicPage() override;

  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  static void on_click(lv_event_t *event);
  void render_count();

  lv_obj_t *root_ = nullptr;
  lv_obj_t *count_label_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *tap_label_ = nullptr;
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  std::uint32_t count_ = 0;
};

}  // namespace hmi::samples::suite
