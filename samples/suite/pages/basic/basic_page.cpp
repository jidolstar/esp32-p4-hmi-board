#include "basic_page.hpp"

#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
#include "samples/suite/i18n/catalog.hpp"

namespace hmi::samples::suite {

BasicPage::~BasicPage() {
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
}

bool BasicPage::mount(lv_obj_t *parent, const PageContext &context) {
  using namespace hmi::ui;
  auto &theme = *context.theme;
  const PanelLayout centered{lv_pct(100), lv_pct(100), 0, 0, LV_FLEX_FLOW_COLUMN,
                             LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER};
  root_ = create_panel(parent, theme, PanelRole::plain, centered);
  auto *workspace = create_panel(root_, theme, PanelRole::card,
      {lv_pct(86), LV_SIZE_CONTENT, 16, 24, LV_FLEX_FLOW_ROW,
       LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  if (!workspace) return false;
  lv_obj_set_style_max_width(workspace, 890, 0);
  auto *readout = create_panel(workspace, theme, PanelRole::tonal,
      {lv_pct(55), 196, 28, 12, LV_FLEX_FLOW_COLUMN,
       LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START});
  PanelLayout action_layout{0, LV_SIZE_CONTENT, 8, 0, LV_FLEX_FLOW_COLUMN,
                            LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER};
  action_layout.grow = 1;
  auto *actions = create_panel(workspace, theme, PanelRole::plain, action_layout);
  title_ = create_label(readout, "", theme, TextRole::kOnTonal);
  count_label_ = create_label(readout, "", theme, TextRole::kOnTonal);
  const auto tap = create_action(actions, theme, {""}, ButtonVariant::kFilled, on_click, this,
                                 lv_pct(85), 72);
  if (!title_ || !count_label_ || !tap) return false;
  tap_label_ = tap.caption;
  set_locale(context.locale);
  return true;
}

void BasicPage::set_locale(hmi::i18n::Locale locale) {
  locale_ = locale;
  using generated::TextId;
  suite_text::label(title_, locale_, TextId::basic_heading);
  suite_text::label(tap_label_, locale_, TextId::basic_tap);
  render_count();
}

void BasicPage::on_click(lv_event_t *event) {
  auto &page = *static_cast<BasicPage *>(lv_event_get_user_data(event));
  ++page.count_;
  page.render_count();
}

void BasicPage::render_count() {
  suite_text::format_label(count_label_, locale_, generated::TextId::basic_count,
                           hmi::i18n::FormatArgument::number("count", count_));
}

}  // namespace hmi::samples::suite
