#include "pages/text_input/text_input_page.hpp"

// 7인치판의 같은 페이지에서 입력 모델·검토 흐름을 가져오고 헤더는 공통 앱 셸에 맡긴다.

#include <algorithm>
#include <array>

#include "generated/fonts/embedded_user_fonts.h"
#include "hmi/i18n/format.hpp"
#include "hmi/text/utf8.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"
#include "generated/fixed_fonts.hpp"
#include "generated/user_font_manifest.hpp"

namespace hmi::samples::suite {
namespace {

static_assert(HMI_SAMPLE_SUITE_EMBEDDED_USER_FONTS_COUNT ==
              generated::kUserFontManifest.asset_count);
static_assert(HMI_SAMPLE_SUITE_EMBEDDED_USER_FONTS_DIGEST ==
              hmi::ui::font_manifest_digest(generated::kUserFontManifest.assets,
                                            generated::kUserFontManifest.asset_count),
              "Regenerate embedded user fonts after changing the manifest");

constexpr std::array<generated::TextId, 3U> kFieldLabels = {
    generated::TextId::text_input_field_name,
    generated::TextId::text_input_field_memo,
    generated::TextId::text_input_field_value};
constexpr std::array<generated::TextId, 3U> kFieldPlaceholders = {
    generated::TextId::text_input_field_name_placeholder,
    generated::TextId::text_input_field_memo_placeholder,
    generated::TextId::text_input_field_value_placeholder};

std::size_t field_index(TextFieldId field) noexcept {
  return static_cast<std::size_t>(field);
}

}  // namespace

TextInputPage::~TextInputPage() { destroy(); }

bool TextInputPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (parent == nullptr || context.theme == nullptr || root_ != nullptr) {
    return false;
  }
  context_ = context;
  if (!fonts_.initialize(generated::kUserFontManifest,
                         {this, &TextInputPage::load_font,
                          &TextInputPage::free_font})) {
    LV_LOG_ERROR("Text input font manifest initialization failed");
    context_ = {};
    return false;
  }
  if (fonts_.resolve(static_cast<std::uint32_t>('A')).font == nullptr) {
    LV_LOG_ERROR("Text input common font loading failed");
    destroy();
    return false;
  }
  font_assets_ready_ = true;
  if (!create_layout(parent)) {
    destroy();
    return false;
  }
  refresh_locale();
  refresh_fields();
  refresh_status();
  if (flow_state_ == TextInputFlowState::review) {
    lv_obj_clear_flag(review_scrim_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(review_scrim_);
  }
  return true;
}

// 7인치 공통 FontRepository의 메모리 로더에 내장 글꼴을 전달해 SD 없이도 편집한다.
lv_font_t* TextInputPage::load_font(void*, const char* path,
                                   std::uint32_t size, std::uint32_t crc) noexcept {
  return hmi::ui::load_embedded_font(
      {hmi_sample_suite_embedded_user_fonts, HMI_SAMPLE_SUITE_EMBEDDED_USER_FONTS_COUNT},
      path, size, crc);
}

void TextInputPage::free_font(void*, lv_font_t* font) noexcept { lv_font_free(font); }

lv_obj_t* TextInputPage::create_fixed_label(lv_obj_t* parent, TextId id,
                                            hmi::ui::TextRole role) noexcept {
  auto* label = hmi::ui::create_label(parent, *context_.theme, suite_text::resolve(context_.locale, id), role);
  if (fixed_bindings_.add(label, id)) return label;
  if (label) lv_obj_del(label);
  return nullptr;
}

lv_obj_t* TextInputPage::create_fixed_button(
    lv_obj_t* parent, TextId id, hmi::ui::ButtonVariant variant) noexcept {
  const auto action = hmi::ui::create_action(parent, *context_.theme, suite_text::resolve(context_.locale, id),
      variant, &TextInputPage::handle_event, this, LV_SIZE_CONTENT, hmi::ui::kTouchTarget, LV_EVENT_ALL);
  if (!action) return nullptr;
  if (fixed_bindings_.add(action.caption, id)) return action.button;
  lv_obj_del(action.button);
  return nullptr;
}

bool TextInputPage::create_layout(lv_obj_t* parent) noexcept {
  using namespace hmi::ui;
  auto &theme = *context_.theme;
  root_ = create_panel(parent, theme, PanelRole::plain, {lv_pct(100), lv_pct(100)});
  PanelLayout body_layout{lv_pct(100), 0, 0, 12, LV_FLEX_FLOW_ROW};
  body_layout.grow = 1;
  auto *body = create_panel(root_, theme, PanelRole::plain, body_layout);
  PanelLayout form_layout{lv_pct(35), lv_pct(100), 14, 10};
  form_layout.scroll = true;
  auto *fields_panel = create_panel(body, theme, PanelRole::card, form_layout);
  PanelLayout keyboard_layout{0, lv_pct(100), 12, 8};
  keyboard_layout.grow = 1;
  auto *keyboard_panel = create_panel(body, theme, PanelRole::card, keyboard_layout);
  if (!fields_panel || !keyboard_panel) return false;

  lv_obj_t* description = create_fixed_label(
      fields_panel, TextId::page_text_input_description, hmi::ui::TextRole::kAccent);
  if (description == nullptr) {
    return false;
  }
  hmi::ui::configure_multiline(description, LV_PCT(100), 48, 5);
  if (!create_fields(fields_panel)) {
    LV_LOG_ERROR("Text input field creation failed");
    return false;
  }
  clear_button_ = create_fixed_button(
      fields_panel, TextId::text_input_action_clear,
      hmi::ui::ButtonVariant::kGhost);
  if (clear_button_ == nullptr) {
    return false;
  }
  lv_obj_set_size(clear_button_, LV_PCT(100), hmi::ui::kTouchTarget);

  // 확인 overlay는 page root의 flex/padding 영향을 받지 않도록 화면 content의
  // 직계 자식으로 둔다. 그래야 dim 영역과 dialog 중앙이 실제 화면 기준이 된다.
  if (!create_keyboard(keyboard_panel)) {
    LV_LOG_ERROR("Text input keyboard creation failed");
    return false;
  }
  return create_review_dialog(parent);
}

bool TextInputPage::create_fields(lv_obj_t* parent) noexcept {
  for (std::size_t index = 0U; index < kFieldCount; ++index) {
    auto *field = hmi::ui::create_panel(parent, *context_.theme, hmi::ui::PanelRole::input,
                                       {LV_PCT(100), 92, 10, 5});
    if (!field) return false;
    lv_obj_add_flag(field, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(field, &TextInputPage::handle_event, LV_EVENT_ALL, this);
    field_buttons_[index] = field;

    if (create_fixed_label(field, kFieldLabels[index],
                           hmi::ui::TextRole::kMuted) == nullptr) {
      return false;
    }
    hmi::ui::PanelLayout value_layout{LV_PCT(100), 38};
    value_layout.flex = false;
    // 안내 문구 위의 터치는 부모의 필드 카드가 받는다.
    auto *value_host = hmi::ui::create_panel(field, *context_.theme, hmi::ui::PanelRole::plain, value_layout);
    if (!value_host) return false;

    placeholder_labels_[index] = create_fixed_label(
        value_host, kFieldPlaceholders[index], hmi::ui::TextRole::kMuted);
    cursor_bindings_[index] = {this, static_cast<std::uint8_t>(index)};
    lv_obj_update_layout(value_host);
    const lv_coord_t field_width = lv_obj_get_content_width(value_host);
    if (placeholder_labels_[index] == nullptr ||
        !input_lines_[index].create(value_host, fonts_, field_width, 38)) {
      LV_LOG_ERROR("Text input field width: %d", (int)field_width);
      return false;
    }
    input_lines_[index].set_selection_handler(
        &TextInputPage::handle_cursor_selection, &cursor_bindings_[index]);
    input_lines_[index].set_colors(context_.theme->text_color(),
                                   context_.theme->accent_color());
    lv_obj_align(placeholder_labels_[index], LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(input_lines_[index].object(), LV_ALIGN_LEFT_MID, 0, 0);
  }
  return true;
}

bool TextInputPage::create_keyboard(lv_obj_t* parent) noexcept {
  hmi::ui::PanelLayout status_layout{LV_PCT(100), 64, 10};
  status_layout.flex = false;
  auto *status_panel = hmi::ui::create_panel(parent, *context_.theme, hmi::ui::PanelRole::status,
                                             status_layout);
  if (!status_panel) return false;

  status_label_ = hmi::ui::create_label(
      status_panel, "", *context_.theme, hmi::ui::TextRole::kBody);
  composing_label_ = create_fixed_label(
      status_panel, TextId::text_input_status_composing,
      hmi::ui::TextRole::kAccent);
  error_label_ = hmi::ui::create_label(
      status_panel, "", *context_.theme, hmi::ui::TextRole::kError);
  confirmed_label_ = create_fixed_label(
      status_panel, TextId::text_input_status_confirmed,
      hmi::ui::TextRole::kAccent);
  if (status_label_ == nullptr || composing_label_ == nullptr ||
      error_label_ == nullptr || confirmed_label_ == nullptr) {
    return false;
  }
  lv_obj_align(status_label_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_align(composing_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_align(error_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_align(confirmed_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_flag(confirmed_label_, LV_OBJ_FLAG_HIDDEN);

  lv_obj_update_layout(parent);
  const lv_coord_t keyboard_width = lv_obj_get_content_width(parent);
  const lv_coord_t keyboard_height = static_cast<lv_coord_t>(
      lv_obj_get_content_height(parent) - lv_obj_get_height(status_panel) - 8);
  if (!keyboard_.create(
          parent, fonts_, *context_.theme,
          generated::fixed_font(
              generated::typography(TextId::text_input_keyboard_shift)),
          keyboard_width, keyboard_height)) {
    LV_LOG_ERROR("Text input keyboard size: %d x %d", (int)keyboard_width, (int)keyboard_height);
    return false;
  }
  keyboard_.set_event_handler(&TextInputPage::handle_keyboard_event, this);
  return refresh_keyboard();
}

bool TextInputPage::create_review_dialog(lv_obj_t* parent) noexcept {
  review_scrim_ = hmi::ui::create_modal_scrim(parent, *context_.theme);
  if (review_scrim_ == nullptr) {
    return false;
  }
  lv_obj_add_flag(review_scrim_, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* dialog = hmi::ui::create_modal_panel(review_scrim_, *context_.theme, 620, 410);
  if (dialog == nullptr) {
    return false;
  }
  lv_obj_set_style_pad_all(dialog, 24, 0);
  lv_obj_set_style_pad_row(dialog, 12, 0);
  lv_obj_set_flex_flow(dialog, LV_FLEX_FLOW_COLUMN);

  if (create_fixed_label(dialog, TextId::text_input_review_title,
                         hmi::ui::TextRole::kTitle) == nullptr) {
    return false;
  }
  hmi::ui::PanelLayout review_body_layout{LV_PCT(100), 0, 0, 8};
  review_body_layout.grow = 1;
  review_body_layout.scroll = true;
  auto *review_body = hmi::ui::create_panel(dialog, *context_.theme, hmi::ui::PanelRole::plain,
                                            review_body_layout);
  if (!review_body) return false;
  for (std::size_t index = 0U; index < kFieldCount; ++index) {
    const hmi::ui::PanelLayout row_layout{LV_PCT(100), 68, 10, 12, LV_FLEX_FLOW_ROW,
                                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER};
    auto *row = hmi::ui::create_panel(review_body, *context_.theme, hmi::ui::PanelRole::card, row_layout);
    if (!row) return false;
    auto *field_label = create_fixed_label(row, kFieldLabels[index], hmi::ui::TextRole::kMuted);
    hmi::ui::PanelLayout value_layout{0, 38};
    value_layout.grow = 1;
    value_layout.scroll = true;
    value_layout.flex = false;
    auto *value_host = hmi::ui::create_panel(row, *context_.theme, hmi::ui::PanelRole::plain, value_layout);
    if (!field_label || !value_host) return false;
    // 동적 글꼴의 조각이 가로로 길어져도 검토 값 끝까지 볼 수 있게 한다.
    lv_obj_set_scroll_dir(value_host, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(value_host, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_width(field_label, 100);

    review_empty_labels_[index] = create_fixed_label(
        value_host, TextId::text_input_review_empty,
        hmi::ui::TextRole::kMuted);
    if (review_empty_labels_[index] == nullptr ||
        !review_value_labels_[index].create(value_host, fonts_)) {
      return false;
    }
    context_.theme->apply_label(review_value_labels_[index].object(),
                                hmi::ui::TextRole::kAccent);
    lv_obj_align(review_empty_labels_[index], LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(review_value_labels_[index].object(), LV_ALIGN_LEFT_MID, 0, 0);
  }

  auto *actions = hmi::ui::create_panel(dialog, *context_.theme, hmi::ui::PanelRole::plain,
      {LV_PCT(100), 52, 0, 8, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER});
  if (!actions) return false;
  review_edit_button_ = create_fixed_button(
      actions, TextId::text_input_review_edit,
      hmi::ui::ButtonVariant::kGhost);
  review_confirm_button_ = create_fixed_button(
      actions, TextId::text_input_review_confirm,
      hmi::ui::ButtonVariant::kPrimary);
  if (review_edit_button_ == nullptr || review_confirm_button_ == nullptr) {
    return false;
  }
  lv_obj_set_size(review_edit_button_, 140, 48);
  lv_obj_set_size(review_confirm_button_, 160, 48);
  return true;
}

bool TextInputPage::refresh_keyboard() noexcept {
  if (keyboard_.object() == nullptr) {
    return false;
  }
  const TextId submit_id = active_index() + 1U < kFieldCount
                               ? TextId::text_input_keyboard_next
                               : TextId::text_input_keyboard_done;
  const hmi::ui::VirtualKeyboardCaptions captions{
      generated::text(context_.locale, TextId::text_input_keyboard_shift).data(),
      generated::text(context_.locale, TextId::text_input_keyboard_symbol).data(),
      generated::text(context_.locale,
                      TextId::text_input_keyboard_language_toggle)
          .data(),
      generated::text(context_.locale, TextId::text_input_keyboard_space).data(),
      generated::text(context_.locale,
                      TextId::text_input_keyboard_backspace)
          .data(),
      generated::text(context_.locale, submit_id).data(),
  };
  return keyboard_.render(active_model().mode(), active_model().shift(), captions);
}

void TextInputPage::refresh_review() noexcept {
  for (std::size_t index = 0U; index < kFieldCount; ++index) {
    const auto value = models_[index].editor().text();
    auto* value_widget = review_value_labels_[index].object();
    if (value.empty()) {
      lv_obj_clear_flag(review_empty_labels_[index], LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(value_widget, LV_OBJ_FLAG_HIDDEN);
    } else {
      (void)review_value_labels_[index].set_text(value);
      lv_obj_add_flag(review_empty_labels_[index], LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(value_widget, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_scroll_to_x(lv_obj_get_parent(value_widget), 0, LV_ANIM_OFF);
  }
}

void TextInputPage::handle_event(lv_event_t* event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto* self = static_cast<TextInputPage*>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  lv_obj_t* target = lv_event_get_target(event);
  if (target == self->clear_button_) {
    self->clear_all();
  } else if (target == self->review_edit_button_) {
    self->edit_review();
  } else if (target == self->review_confirm_button_) {
    self->confirm_review();
  } else {
    for (std::size_t index = 0U; index < kFieldCount; ++index) {
      if (target == self->field_buttons_[index]) {
        self->select_field(static_cast<TextFieldId>(index));
        return;
      }
    }
  }
}

void TextInputPage::handle_keyboard_event(
    void* context, const hmi::ui::VirtualKeyEvent& event) noexcept {
  auto* self = static_cast<TextInputPage*>(context);
  if (self == nullptr) {
    return;
  }
  switch (event.action) {
    case hmi::ui::VirtualKeyAction::layout_character:
      self->press_character(event.layout_index);
      break;
    case hmi::ui::VirtualKeyAction::literal_character: {
      self->begin_editing();
      const auto status = self->active_model().insert_codepoint(event.codepoint);
      self->set_edit_status(status);
      break;
    }
    case hmi::ui::VirtualKeyAction::shift:
      self->toggle_shift();
      break;
    case hmi::ui::VirtualKeyAction::symbol:
      self->set_keyboard_mode(
          self->active_model().mode() == hmi::text::KeyboardMode::symbol
              ? self->last_letter_mode_
              : hmi::text::KeyboardMode::symbol);
      break;
    case hmi::ui::VirtualKeyAction::language:
      self->toggle_keyboard_language();
      break;
    case hmi::ui::VirtualKeyAction::space:
      self->insert_space();
      break;
    case hmi::ui::VirtualKeyAction::backspace:
      self->backspace();
      break;
    case hmi::ui::VirtualKeyAction::submit:
      self->complete();
      break;
  }
}

void TextInputPage::handle_cursor_selection(void* context,
                                            std::size_t display_index) noexcept {
  auto* binding = static_cast<CursorBinding*>(context);
  if (binding != nullptr && binding->page != nullptr) {
    binding->page->move_cursor_from_touch(binding->field_index, display_index);
  }
}

void TextInputPage::refresh_locale() noexcept {
  fixed_bindings_.refresh(context_.locale);
  (void)refresh_keyboard();
  refresh_review();
  refresh_status();
}

std::size_t TextInputPage::active_index() const noexcept {
  return field_index(active_field_);
}

hmi::text::InputModel& TextInputPage::active_model() noexcept {
  return models_[active_index()];
}

const hmi::text::InputModel& TextInputPage::active_model() const noexcept {
  return models_[active_index()];
}

void TextInputPage::refresh_field(std::size_t index) noexcept {
  const auto& model = models_[index];
  const auto text = model.editor().text();
  const bool active = index == active_index();
  const bool placeholder = text.empty() && !model.is_composing() && !active;
  refresh_field_colors(index);
  const std::uint32_t preview = active && model.is_composing()
                                    ? model.preview_codepoint()
                                    : 0U;
  (void)input_lines_[index].render(
      text, model.editor().cursor_codepoint_index(), preview);
  input_lines_[index].set_active(active && flow_state_ == TextInputFlowState::editing);
  if (placeholder) {
    lv_obj_clear_flag(placeholder_labels_[index], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(input_lines_[index].object(), LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_add_flag(placeholder_labels_[index], LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(input_lines_[index].object(), LV_OBJ_FLAG_HIDDEN);
}

void TextInputPage::refresh_field_colors(std::size_t index) noexcept {
  auto &theme = *context_.theme;
  input_lines_[index].set_colors(theme.text_color(), theme.accent_color());
  hmi::ui::style_input_focus(field_buttons_[index], theme, index == active_index());
}

void TextInputPage::theme_changed() {
  for (std::size_t index = 0; index < kFieldCount; ++index) {
    refresh_field_colors(index);
  }
}

void TextInputPage::refresh_fields() noexcept {
  for (std::size_t index = 0U; index < kFieldCount; ++index) {
    refresh_field(index);
  }
}

void TextInputPage::refresh_status() noexcept {
  if (status_label_ == nullptr) {
    return;
  }
  for (std::size_t index = 0; index < kFieldCount; ++index) {
    hmi::ui::set_input_invalid(field_buttons_[index], has_error_ && index == active_index());
  }
  const auto& editor = active_model().editor();
  const std::array arguments = {
      hmi::i18n::FormatArgument::number(
          "count", static_cast<std::uint32_t>(editor.codepoint_count())),
      hmi::i18n::FormatArgument::number(
          "max", static_cast<std::uint32_t>(hmi::text::Editor::kMaxCodepoints)),
      hmi::i18n::FormatArgument::number(
          "bytes", static_cast<std::uint32_t>(editor.byte_size())),
  };
  if (!suite_text::format_label<128>(status_label_, context_.locale, TextId::text_input_status_length,
                                    arguments.data(), arguments.size())) lv_label_set_text(status_label_, "");

  if (flow_state_ == TextInputFlowState::confirmed) {
    lv_obj_clear_flag(confirmed_label_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(confirmed_label_, LV_OBJ_FLAG_HIDDEN);
  }

  if (flow_state_ == TextInputFlowState::editing && active_model().is_composing() &&
      !has_error_) {
    lv_obj_clear_flag(composing_label_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(composing_label_, LV_OBJ_FLAG_HIDDEN);
  }
  if (!has_error_) {
    lv_obj_add_flag(error_label_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  const auto limit = error_text_ == TextId::text_input_error_byte_limit
      ? hmi::text::Editor::kMaxBytes : hmi::text::Editor::kMaxCodepoints;
  if (!suite_text::format_label<128>(error_label_, context_.locale, error_text_,
      hmi::i18n::FormatArgument::number("max", static_cast<std::uint32_t>(limit)))) lv_label_set_text(error_label_, "");
  lv_obj_clear_flag(error_label_, LV_OBJ_FLAG_HIDDEN);
}

void TextInputPage::set_edit_status(hmi::text::EditStatus status) noexcept {
  if (status == hmi::text::EditStatus::ok) {
    begin_editing();
  }
  has_error_ = status != hmi::text::EditStatus::ok;
  if (status == hmi::text::EditStatus::byte_limit ||
      status == hmi::text::EditStatus::invalid_utf8 ||
      status == hmi::text::EditStatus::invalid_codepoint) {
    error_text_ = TextId::text_input_error_byte_limit;
  } else {
    error_text_ = TextId::text_input_error_character_limit;
  }
  // 일반 key 입력은 활성 line만 바뀐다. 비활성 field까지 다시 만들면 글자마다
  // 불필요한 LVGL object churn이 생기므로 field 전환 경로에서만 전체를 갱신한다.
  refresh_field(active_index());
  refresh_status();
}

void TextInputPage::begin_editing() noexcept {
  flow_state_ = TextInputFlowState::editing;
  if (review_scrim_ != nullptr) {
    lv_obj_add_flag(review_scrim_, LV_OBJ_FLAG_HIDDEN);
  }
}

bool TextInputPage::show_review() noexcept {
  for (auto& model : models_) {
    const auto status = model.complete();
    if (status != hmi::text::EditStatus::ok) {
      set_edit_status(status);
      return false;
    }
  }
  has_error_ = false;
  flow_state_ = TextInputFlowState::review;
  refresh_review();
  lv_obj_clear_flag(review_scrim_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(review_scrim_);
  refresh_fields();
  refresh_status();
  return true;
}

bool TextInputPage::move_cursor_from_touch(std::size_t field_index,
                                           std::size_t display_index) noexcept {
  if (!font_assets_ready_ || field_index >= kFieldCount ||
      flow_state_ == TextInputFlowState::review) {
    return false;
  }
  if (field_index != active_index() &&
      !select_field(static_cast<TextFieldId>(field_index))) {
    return false;
  }
  begin_editing();
  const auto status = models_[field_index].move_cursor_to(display_index);
  set_edit_status(status);
  return status == hmi::text::EditStatus::ok;
}

bool TextInputPage::select_field(TextFieldId field) noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  const std::size_t index = field_index(field);
  if (index >= models_.size()) {
    return false;
  }
  const auto committed = active_model().complete();
  if (committed != hmi::text::EditStatus::ok) {
    set_edit_status(committed);
    return false;
  }
  active_field_ = field;
  (void)active_model().move_cursor_to(active_model().editor().codepoint_count());
  begin_editing();
  has_error_ = false;
  (void)refresh_keyboard();
  refresh_fields();
  refresh_status();
  return true;
}

void TextInputPage::set_locale(hmi::i18n::Locale locale) {
  context_.locale = locale;
  refresh_locale();
  refresh_fields();
  refresh_status();
  if (flow_state_ == TextInputFlowState::review) {
    refresh_review();
  }
}

bool TextInputPage::press_character(std::size_t key_index) noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  begin_editing();
  const bool consume_shift = active_model().shift();
  const auto status = active_model().press_key(key_index);
  if (status == hmi::text::EditStatus::ok && consume_shift) {
    active_model().toggle_shift();
  }
  set_edit_status(status);
  // 문자 입력 중에는 기존 키 위젯을 유지하고, 한 글자용
  // Shift가 실제 소비돼 key caption이 바뀔 때만 keyboard를 다시 구성한다.
  if (status == hmi::text::EditStatus::ok && consume_shift) {
    (void)refresh_keyboard();
  }
  return status == hmi::text::EditStatus::ok;
}

bool TextInputPage::set_keyboard_mode(hmi::text::KeyboardMode mode) noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  const auto status = active_model().set_mode(mode);
  if (status != hmi::text::EditStatus::ok) {
    set_edit_status(status);
    return false;
  }
  if (mode == hmi::text::KeyboardMode::hangul ||
      mode == hmi::text::KeyboardMode::latin) {
    last_letter_mode_ = mode;
  }
  begin_editing();
  has_error_ = false;
  const bool rebuilt = refresh_keyboard();
  refresh_fields();
  refresh_status();
  return rebuilt;
}

bool TextInputPage::toggle_keyboard_language() noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  const auto mode = active_model().mode();
  hmi::text::KeyboardMode next = last_letter_mode_;
  if (mode == hmi::text::KeyboardMode::hangul) {
    next = hmi::text::KeyboardMode::latin;
  } else if (mode == hmi::text::KeyboardMode::latin) {
    next = hmi::text::KeyboardMode::hangul;
  }
  return set_keyboard_mode(next);
}

bool TextInputPage::toggle_shift() noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  active_model().toggle_shift();
  return refresh_keyboard();
}

bool TextInputPage::backspace() noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  begin_editing();
  const auto status = active_model().backspace();
  set_edit_status(status);
  return status == hmi::text::EditStatus::ok;
}

bool TextInputPage::insert_space() noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  begin_editing();
  const auto status = active_model().insert_space();
  set_edit_status(status);
  return status == hmi::text::EditStatus::ok;
}

bool TextInputPage::complete() noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  const auto status = active_model().complete();
  if (status != hmi::text::EditStatus::ok) {
    set_edit_status(status);
    return false;
  }
  if (active_index() + 1U < kFieldCount) {
    active_field_ = static_cast<TextFieldId>(active_index() + 1U);
    (void)active_model().move_cursor_to(active_model().editor().codepoint_count());
    begin_editing();
    has_error_ = false;
    (void)refresh_keyboard();
    refresh_fields();
    refresh_status();
    return true;
  }
  return show_review();
}

bool TextInputPage::edit_review() noexcept {
  if (!font_assets_ready_ || flow_state_ != TextInputFlowState::review) {
    return false;
  }
  begin_editing();
  (void)active_model().move_cursor_to(active_model().editor().codepoint_count());
  refresh_fields();
  refresh_status();
  return true;
}

bool TextInputPage::confirm_review() noexcept {
  if (!font_assets_ready_ || flow_state_ != TextInputFlowState::review) {
    return false;
  }
  lv_obj_add_flag(review_scrim_, LV_OBJ_FLAG_HIDDEN);
  flow_state_ = TextInputFlowState::confirmed;
  has_error_ = false;
  refresh_fields();
  refresh_status();
  return true;
}

void TextInputPage::clear_all() noexcept {
  if (!font_assets_ready_) {
    return;
  }
  for (auto& model : models_) {
    model.clear();
  }
  active_field_ = TextFieldId::name;
  begin_editing();
  has_error_ = false;
  (void)refresh_keyboard();
  refresh_fields();
  refresh_status();
}

bool TextInputPage::handle_utf8_input(const char* utf8) noexcept {
  if (!font_assets_ready_ || utf8 == nullptr) {
    return false;
  }
  const std::string_view text{utf8};
  begin_editing();
  const auto validation = hmi::text::utf8::validate(text);
  if (validation.status != hmi::text::utf8::DecodeStatus::ok) {
    set_edit_status(hmi::text::EditStatus::invalid_utf8);
    return false;
  }
  const auto committed = active_model().complete();
  if (committed != hmi::text::EditStatus::ok) {
    set_edit_status(committed);
    return false;
  }
  const auto& editor = active_model().editor();
  if (editor.byte_size() + validation.bytes > hmi::text::Editor::kMaxBytes) {
    set_edit_status(hmi::text::EditStatus::byte_limit);
    return false;
  }
  if (editor.codepoint_count() + validation.codepoints >
      hmi::text::Editor::kMaxCodepoints) {
    set_edit_status(hmi::text::EditStatus::codepoint_limit);
    return false;
  }
  std::size_t offset = 0U;
  while (offset < text.size()) {
    const auto decoded = hmi::text::utf8::decode_next(text, offset);
    const auto status = active_model().insert_codepoint(decoded.codepoint);
    if (status != hmi::text::EditStatus::ok) {
      set_edit_status(status);
      return false;
    }
    offset = decoded.next_offset;
  }
  set_edit_status(hmi::text::EditStatus::ok);
  return true;
}

bool TextInputPage::handle_key(hmi::profiles::AppKey key) noexcept {
  if (!font_assets_ready_) {
    return false;
  }
  if (key == hmi::profiles::AppKey::enter) {
    return complete();
  }
  begin_editing();
  hmi::text::EditStatus status = hmi::text::EditStatus::ok;
  switch (key) {
    case hmi::profiles::AppKey::backspace:
      status = active_model().backspace();
      break;
    case hmi::profiles::AppKey::enter:
      break;
    case hmi::profiles::AppKey::cursor_left:
      status = active_model().move_cursor(-1);
      break;
    case hmi::profiles::AppKey::cursor_right:
      status = active_model().move_cursor(1);
      break;
  }
  set_edit_status(status);
  return status == hmi::text::EditStatus::ok;
}

TextInputSnapshot TextInputPage::text_snapshot() const noexcept {
  const auto& model = active_model();
  return {context_.locale,
          model.mode(),
          active_field_,
          model.editor().codepoint_count(),
          model.editor().byte_size(),
          model.editor().cursor_codepoint_index(),
          model.is_composing(),
          flow_state_};
}

std::string_view TextInputPage::field_text(TextFieldId field) const noexcept {
  const std::size_t index = field_index(field);
  return index < models_.size() ? models_[index].editor().text()
                                : std::string_view{};
}

void TextInputPage::destroy() noexcept {
  // 공통 모달은 화면 소유 위젯이므로 페이지보다 먼저 정리한다.
  if (review_scrim_ != nullptr) {
    lv_obj_del(review_scrim_);
  }
  review_scrim_ = nullptr;
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  root_ = nullptr;
  keyboard_.destroy();
  for (auto& line : input_lines_) {
    line.destroy();
  }
  for (auto& label : review_value_labels_) {
    label.destroy();
  }
  // 모든 label이 삭제된 뒤에만 binary font backing data를 해제한다.
  fonts_.reset();
  field_buttons_.fill(nullptr);
  placeholder_labels_.fill(nullptr);
  review_empty_labels_.fill(nullptr);
  cursor_bindings_.fill({});
  fixed_bindings_.clear();
  context_ = {};
  clear_button_ = nullptr;
  status_label_ = nullptr;
  composing_label_ = nullptr;
  error_label_ = nullptr;
  confirmed_label_ = nullptr;
  review_edit_button_ = nullptr;
  review_confirm_button_ = nullptr;
  has_error_ = false;
  font_assets_ready_ = false;
}

}  // namespace hmi::samples::suite
