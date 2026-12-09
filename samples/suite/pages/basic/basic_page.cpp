#include "basic_page.hpp"

#include "hmi/i18n/format.hpp"
#include "hmi/ui/theme.hpp"
#include "samples/suite/i18n/catalog.hpp"

namespace hmi::samples::suite {

BasicPage::~BasicPage() {
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
}

bool BasicPage::mount(lv_obj_t *parent, const PageContext &context) {
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
  context.theme->apply_surface(root_);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(root_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  auto *panel = lv_obj_create(root_);
  lv_obj_remove_style_all(panel);
  context.theme->apply_card(panel);
  lv_obj_set_size(panel, lv_pct(56), LV_SIZE_CONTENT);
  lv_obj_set_style_max_width(panel, 620, 0);
  lv_obj_set_style_pad_all(panel, 36, 0);
  lv_obj_set_style_pad_row(panel, 24, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  title_ = lv_label_create(panel);
  context.theme->apply_label(title_, hmi::ui::TextRole::kMuted);

  count_label_ = lv_label_create(panel);
  context.theme->apply_label(count_label_, hmi::ui::TextRole::kTitle);

  lv_obj_t *button = lv_btn_create(panel);
  lv_obj_remove_style_all(button);
  context.theme->apply_button(button, hmi::ui::ButtonVariant::kPrimary);
  lv_obj_set_size(button, 220, 64);
  lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, this);
  tap_label_ = lv_label_create(button);
  context.theme->apply_label(tap_label_, hmi::ui::TextRole::kInverse);
  lv_obj_center(tap_label_);
  set_locale(context.locale);
  return true;
}

void BasicPage::set_locale(hmi::i18n::Locale locale) {
  locale_ = locale;
  using generated::TextId;
  suite_text::label(title_, locale_, TextId::basic_heading);
  suite_text::label(tap_label_, locale_, TextId::basic_tap);
  lv_obj_set_style_text_font(count_label_,
      generated::fixed_font(generated::typography(TextId::basic_count)), 0);
  render_count();
}

void BasicPage::on_click(lv_event_t *event) {
  auto &page = *static_cast<BasicPage *>(lv_event_get_user_data(event));
  ++page.count_;
  page.render_count();
}

void BasicPage::render_count() {
  const auto argument = hmi::i18n::FormatArgument::number("count", count_);
  char value[64]{};
  const auto result = hmi::i18n::format_to(
      generated::text(locale_, generated::TextId::basic_count), &argument, 1, value, sizeof(value));
  if (result.status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(count_label_, value);
  }
}

}  // namespace hmi::samples::suite
