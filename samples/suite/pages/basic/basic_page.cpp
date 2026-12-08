#include "basic_page.hpp"

#include "i18n/catalog.hpp"

namespace hmi::samples::suite {

BasicPage::~BasicPage() {
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
}

void BasicPage::mount(lv_obj_t *parent) {
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_color(root_, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(root_, lv_color_hex(0x1c2a38), 0);
  lv_obj_set_style_pad_row(root_, 24, 0);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(root_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  lv_obj_t *title = lv_label_create(root_);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_32, 0);
  lv_label_set_text_static(title, basic_text::kTitle);

  count_label_ = lv_label_create(root_);
  lv_obj_set_style_text_font(count_label_, &lv_font_montserrat_24, 0);
  render_count();

  lv_obj_t *button = lv_btn_create(root_);
  lv_obj_set_size(button, 180, 72);
  lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, this);
  lv_obj_t *button_label = lv_label_create(button);
  lv_label_set_text_static(button_label, basic_text::kTap);
  lv_obj_center(button_label);
}

void BasicPage::on_click(lv_event_t *event) {
  auto &page = *static_cast<BasicPage *>(lv_event_get_user_data(event));
  ++page.count_;
  page.render_count();
}

void BasicPage::render_count() {
  lv_label_set_text_fmt(count_label_, basic_text::kCountFormat,
                        static_cast<unsigned long>(count_));
}

}  // namespace hmi::samples::suite
