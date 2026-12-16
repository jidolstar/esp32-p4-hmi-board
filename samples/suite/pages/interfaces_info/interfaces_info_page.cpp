#include "pages/interfaces_info/interfaces_info_page.hpp"

#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::ui::TextRole;
using hmi::ui::UiTheme;

using namespace hmi::ui;

lv_obj_t* make_scroll_view(lv_obj_t* parent, UiTheme& theme, lv_coord_t gap) {
  PanelLayout layout{lv_pct(100), lv_pct(100), 0, gap};
  layout.scroll = true;
  auto* view = create_panel(parent, theme, PanelRole::plain, layout);
  if (view) lv_obj_set_style_pad_right(view, 8, 0);
  return view;
}

}  // namespace

InterfacesInfoPage::~InterfacesInfoPage() {
  if (root_) {
    lv_obj_del(root_);
  }
}

bool InterfacesInfoPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (root_ || !parent || !context.theme) {
    return false;
  }
  auto& theme = *context.theme;
  model_.set_board(context.board_id);
  PanelLayout stack{lv_pct(100), lv_pct(100)};
  stack.flex = false;
  root_ = create_panel(parent, theme, PanelRole::plain, stack);

  list_ = make_scroll_view(root_, theme, 10);
  introduction_ = create_paragraph(list_, theme, TextRole::kMuted, 6);
  auto* buttons = create_panel(list_, theme, PanelRole::plain, {lv_pct(100), LV_SIZE_CONTENT, 0, 8});
  if (!introduction_ || !buttons) return false;
  for (std::size_t index = 0; index < model_.topic_count(); ++index) {
    const auto row = create_topic_row(buttons, theme, on_topic, this);
    if (!row.title || !row.summary) return false;
    rows_[index] = {row.title, row.summary};
  }

  detail_ = make_scroll_view(root_, theme, 14);
  detail_title_ = create_paragraph(detail_, theme, TextRole::kTitle, 6);
  const PanelLayout card{lv_pct(100), LV_SIZE_CONTENT, 20, 10};
  auto* connection_card = create_panel(detail_, theme, PanelRole::card, card);
  connection_ = {create_paragraph(connection_card, theme, TextRole::kTitle, 6),
                 create_paragraph(connection_card, theme, TextRole::kBody, 6)};
  auto* usage_card = create_panel(detail_, theme, PanelRole::card, card);
  usage_ = {create_paragraph(usage_card, theme, TextRole::kTitle, 6),
            create_paragraph(usage_card, theme, TextRole::kBody, 6)};
  if (!detail_title_ || !connection_.title || !connection_.body || !usage_.title || !usage_.body) return false;
  lv_obj_add_flag(detail_, LV_OBJ_FLAG_HIDDEN);
  set_locale(context.locale);
  return true;
}

void InterfacesInfoPage::set_locale(const hmi::i18n::Locale locale) {
  locale_ = locale;
  suite_text::label(introduction_, locale_, model_.intro());
  suite_text::label(connection_.title, locale_, TextId::interfaces_connection);
  suite_text::label(usage_.title, locale_, TextId::interfaces_usage);
  for (std::size_t index = 0; index < model_.topic_count(); ++index) {
    const auto& topic = model_.topic(index);
    suite_text::label(rows_[index].title, locale_, topic.title);
    suite_text::label(rows_[index].body, locale_, topic.summary);
  }
  if (const auto* topic = model_.selected()) {
    refresh_detail(*topic);
  }
}

bool InterfacesInfoPage::handle_back() noexcept {
  if (!model_.back_to_list()) {
    return false;
  }
  lv_obj_add_flag(detail_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(list_, LV_OBJ_FLAG_HIDDEN);
  return true;
}

void InterfacesInfoPage::refresh_detail(const InterfaceTopic& topic) {
  suite_text::label(detail_title_, locale_, topic.title);
  suite_text::label(connection_.body, locale_, topic.connection);
  suite_text::label(usage_.body, locale_, topic.usage);
}

void InterfacesInfoPage::on_topic(lv_event_t* event) {
  auto& page = *static_cast<InterfacesInfoPage*>(lv_event_get_user_data(event));
  // 버튼 컨테이너의 자식 순서는 정적 항목과 같다. 목록을 보존해 뒤로 갈 때 스크롤을 복원한다.
  const auto index = lv_obj_get_index(lv_event_get_current_target(event));
  if (page.model_.open(index)) {
    page.refresh_detail(*page.model_.selected());
    lv_obj_add_flag(page.list_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(page.detail_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_scroll_to_y(page.detail_, 0, LV_ANIM_OFF);
  }
}

}  // namespace hmi::samples::suite
