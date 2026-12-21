#include "hmi/ui/virtual_keyboard.hpp"

#include <algorithm>
#include <array>

#include "hmi/text/utf8.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::ui {
namespace {

constexpr lv_coord_t kGap = 6;

void configure_row(lv_obj_t* row, UiTheme& theme, lv_coord_t width,
                   lv_coord_t height) noexcept {
  theme.apply_transparent(row);
  lv_obj_set_size(row, width, height);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_column(row, kGap, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
}

}  // namespace

VirtualKeyboard::~VirtualKeyboard() { destroy(); }

bool VirtualKeyboard::create(lv_obj_t* parent, FontRepository& fonts,
                             UiTheme& theme, const lv_font_t* action_font,
                             lv_coord_t width, lv_coord_t height) noexcept {
  if (parent == nullptr || root_ != nullptr || !fonts.initialized() ||
      !theme.initialized() || action_font == nullptr || width <= 0 || height <= 0) {
    return false;
  }
  const lv_coord_t row_height =
      static_cast<lv_coord_t>((height - kGap * (kRowCount - 1U)) / kRowCount);
  const auto key_width = static_cast<lv_coord_t>((width - (9 * kGap)) / 10);
  if (row_height < kMinimumKeyHeight || key_width < kMinimumKeyHeight) {
    return false;
  }

  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    return false;
  }
  fonts_ = &fonts;
  theme_ = &theme;
  action_font_ = action_font;
  width_ = width;
  height_ = height;
  row_height_ = row_height;
  key_width_ = key_width;
  theme_->apply_transparent(root_);
  theme_->apply_keyboard_surface(root_);
  lv_obj_set_size(root_, width_, height_);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(root_, 0, 0);
  lv_obj_set_style_pad_row(root_, kGap, 0);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_event_cb(root_, &VirtualKeyboard::handle_event, LV_EVENT_DELETE, this);
  return true;
}

void VirtualKeyboard::destroy() noexcept {
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  root_ = nullptr;
  rows_.fill(nullptr);
  keys_.fill({});
  fonts_ = nullptr;
  theme_ = nullptr;
  action_font_ = nullptr;
  handler_ = nullptr;
  handler_context_ = nullptr;
  key_count_ = 0U;
  row_count_ = kRowCount;
  width_ = 0;
  height_ = 0;
  row_height_ = 0;
  key_width_ = 0;
}

void VirtualKeyboard::handle_event(lv_event_t* event) noexcept {
  auto* self = static_cast<VirtualKeyboard*>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  const lv_event_code_t code = lv_event_get_code(event);
  if (code == LV_EVENT_DELETE && lv_event_get_target(event) == self->root_) {
    self->root_ = nullptr;
    self->rows_.fill(nullptr);
    self->keys_.fill({});
    self->fonts_ = nullptr;
    self->theme_ = nullptr;
    self->action_font_ = nullptr;
    self->handler_ = nullptr;
    self->handler_context_ = nullptr;
    self->key_count_ = 0U;
    return;
  }
  if (code != LV_EVENT_CLICKED || self->handler_ == nullptr) {
    return;
  }
  lv_obj_t* const target = lv_event_get_target(event);
  for (std::size_t index = 0U; index < self->key_count_; ++index) {
    const KeySlot& slot = self->keys_[index];
    if (slot.button == target) {
      const VirtualKeyEvent value{slot.action, slot.codepoint, slot.layout_index};
      const auto handler = self->handler_;
      void* const context = self->handler_context_;
      handler(context, value);
      return;
    }
  }
}

bool VirtualKeyboard::create_rows() noexcept {
  for (std::size_t index = 0U; index < row_count_; ++index) {
    rows_[index] = lv_obj_create(root_);
    if (rows_[index] == nullptr) {
      return false;
    }
    configure_row(rows_[index], *theme_, width_, row_height_);
  }
  return true;
}

bool VirtualKeyboard::set_leading_inset(lv_obj_t* row,
                                        lv_coord_t width) noexcept {
  if (row == nullptr || width <= 0) {
    return width == 0;
  }
  // 빈 flex child는 첫 key 앞에 column gap을 하나 더 만들어 행을 오른쪽으로
  // 밀어낸다. row inset으로 시작점을 옮겨 계산된 폭 안에 마지막 key를 둔다.
  lv_obj_set_style_pad_left(row, width, 0);
  return true;
}

bool VirtualKeyboard::add_dynamic_key(lv_obj_t* row, std::uint8_t row_index,
                                      lv_coord_t width, VirtualKeyAction action,
                                      std::uint32_t codepoint,
                                      std::size_t layout_index,
                                      ButtonVariant variant) noexcept {
  if (key_count_ >= keys_.size() || layout_index > 255U) {
    return false;
  }
  const FontResolution resolution = fonts_->resolve(codepoint);
  if (resolution.font == nullptr) {
    return false;
  }
  const auto encoded = hmi::text::utf8::encode(resolution.rendered_codepoint);
  if (encoded.size == 0U) {
    return false;
  }
  std::array<char, 5U> glyph{};
  for (std::size_t index = 0U; index < encoded.size; ++index) {
    glyph[index] = encoded.bytes[index];
  }

  const auto key = create_action(row, *theme_, {glyph.data(), resolution.font}, variant,
                                 handle_event, this, width, row_height_);
  if (!key) return false;
  theme_->apply_keyboard_key(key.button, key.caption, false, false);
  lv_obj_set_style_pad_all(key.button, 0, 0);
  keys_[key_count_++] = {key.button, codepoint, static_cast<std::uint8_t>(layout_index),
                         row_index, action};
  return true;
}

bool VirtualKeyboard::add_action_key(lv_obj_t* row, std::uint8_t row_index,
                                     lv_coord_t width, VirtualKeyAction action,
                                     const char* caption,
                                     ButtonVariant variant) noexcept {
  if (key_count_ >= keys_.size() || caption == nullptr) {
    return false;
  }
  const auto key = create_action(row, *theme_, {caption, action_font_}, variant,
                                 handle_event, this, width, row_height_);
  if (!key) return false;
  if (action != VirtualKeyAction::submit) {
    theme_->apply_keyboard_key(key.button, key.caption, action != VirtualKeyAction::space,
                               variant == ButtonVariant::kPrimary);
  }
  lv_obj_set_style_pad_all(key.button, 2, 0);
  keys_[key_count_++] = {key.button, 0U, 0U, row_index, action};
  return true;
}

bool VirtualKeyboard::add_layout_row(
    std::uint8_t visual_row, const hmi::text::KeyboardLayoutView& layout,
    std::size_t descriptor_index, bool include_shift, bool include_trailing,
    const VirtualKeyboardCaptions& captions, bool shift_active) noexcept {
  if (visual_row >= rows_.size() || descriptor_index >= layout.row_count) {
    return false;
  }
  const hmi::text::KeyboardRowDescriptor descriptor = layout.rows[descriptor_index];
  if (descriptor.key_offset + descriptor.key_count > layout.size) {
    return false;
  }
  lv_obj_t* const row = rows_[visual_row];
  lv_coord_t shift_width =
      include_shift ? static_cast<lv_coord_t>(key_width_ * 3 / 2) : 0;
  lv_coord_t trailing_width =
      include_trailing ? static_cast<lv_coord_t>(key_width_ * 17 / 10) : 0;
  if (include_shift && include_trailing) {
    // Shift·문자·오른쪽 기능 키를 고정 배율로 더하면 행 폭을 넘을 수
    // 있으므로, 문자 key와 gap을 먼저 빼고 남은 폭을 나눈다.
    const lv_coord_t action_width = static_cast<lv_coord_t>(
        width_ - descriptor.key_count * key_width_ -
        (descriptor.key_count + 1U) * kGap);
    if (action_width < 2 * kMinimumKeyHeight) {
      return false;
    }
    shift_width = std::clamp<lv_coord_t>(action_width * 15 / 32, kMinimumKeyHeight,
                                        action_width - kMinimumKeyHeight);
    trailing_width = static_cast<lv_coord_t>(action_width - shift_width);
  }
  if (include_shift) {
    if (!include_trailing) {
      const auto content_width = static_cast<lv_coord_t>(
          shift_width + descriptor.key_count * (key_width_ + kGap));
      if (!set_leading_inset(row, std::max<lv_coord_t>(0, (width_ - content_width) / 2))) {
        return false;
      }
    }
    if (!add_action_key(row, visual_row, shift_width, VirtualKeyAction::shift,
                        captions.shift,
                        shift_active ? ButtonVariant::kPrimary
                                     : ButtonVariant::kGhost)) {
      return false;
    }
  } else {
    const lv_coord_t content_width = static_cast<lv_coord_t>(
        descriptor.key_count * key_width_ +
        (descriptor.key_count > 0U ? (descriptor.key_count - 1U) * kGap : 0U) +
        (include_trailing ? trailing_width + kGap : 0));
    const lv_coord_t leading = std::max<lv_coord_t>(
        static_cast<lv_coord_t>((key_width_ + kGap) * descriptor.leading_half_units / 2),
        static_cast<lv_coord_t>((width_ - content_width) / 2));
    if (!set_leading_inset(row, std::max<lv_coord_t>(0, leading))) {
      return false;
    }
  }

  for (std::size_t local = 0U; local < descriptor.key_count; ++local) {
    const std::size_t layout_index = descriptor.key_offset + local;
    if (!add_dynamic_key(row, visual_row, key_width_,
                         VirtualKeyAction::layout_character,
                         layout.keys[layout_index].codepoint, layout_index)) {
      return false;
    }
  }
  if (!include_trailing) return true;
  return captions.symbol
      ? add_action_key(row, visual_row, trailing_width, VirtualKeyAction::submit,
                       captions.submit, ButtonVariant::kPrimary)
      : add_action_key(row, visual_row, trailing_width, VirtualKeyAction::backspace,
                       captions.backspace, ButtonVariant::kGhost);
}

bool VirtualKeyboard::render(hmi::text::KeyboardMode mode, bool shift,
                             const VirtualKeyboardCaptions& captions) noexcept {
  using hmi::text::KeyboardMode;
  const bool alphanumeric_only = captions.symbol == nullptr;
  if (root_ == nullptr || fonts_ == nullptr || theme_ == nullptr ||
      captions.shift == nullptr || captions.backspace == nullptr ||
      (alphanumeric_only && mode != KeyboardMode::latin)) {
    return false;
  }
  lv_obj_clean(root_);
  rows_.fill(nullptr);
  keys_.fill({});
  key_count_ = 0U;
  row_count_ = alphanumeric_only ? kRowCount - 1U : kRowCount;
  row_height_ = static_cast<lv_coord_t>((height_ - kGap * (row_count_ - 1U)) / row_count_);
  if (!create_rows()) {
    return false;
  }

  const auto numbers = hmi::text::keyboard_layout(hmi::text::KeyboardMode::number, false);
  const lv_coord_t number_row_width = static_cast<lv_coord_t>(
      numbers.size * key_width_ + (numbers.size - 1U) * kGap);
  if (!set_leading_inset(
          rows_[0],
          std::max<lv_coord_t>(0, static_cast<lv_coord_t>(
                                     (width_ - number_row_width) / 2)))) {
    return false;
  }
  for (std::size_t index = 0U; index < numbers.size; ++index) {
    if (!add_dynamic_key(rows_[0], 0U, key_width_,
                         VirtualKeyAction::literal_character,
                         numbers.keys[index].codepoint, index)) {
      return false;
    }
  }

  const bool symbol_active = mode == KeyboardMode::symbol;
  const bool has_submit = captions.submit != nullptr;
  if (mode != KeyboardMode::number) {
    const auto layout = hmi::text::keyboard_layout(mode, shift);
    if (layout.row_count != 3U ||
        !add_layout_row(1U, layout, 0U, false, false, captions, shift) ||
        !add_layout_row(2U, layout, 1U, false, false, captions, shift) ||
        !add_layout_row(3U, layout, 2U, !symbol_active, has_submit || alphanumeric_only, captions, shift)) {
      return false;
    }
  } else if (has_submit) {
    if (!set_leading_inset(
            rows_[3], static_cast<lv_coord_t>(width_ - key_width_ * 2)) ||
        !add_action_key(rows_[3], 3U, static_cast<lv_coord_t>(key_width_ * 2),
                        VirtualKeyAction::submit, captions.submit,
                        ButtonVariant::kPrimary)) {
      return false;
    }
  }
  if (alphanumeric_only) return true;

  const bool has_language = captions.language != nullptr;
  const bool has_space = captions.space != nullptr;
  const std::array<int, 6U> weights = {has_space ? 13 : 31, has_language ? 13 : 0,
                                      8, has_space ? 36 : 0, 8, has_space ? 18 : 36};
  const lv_coord_t available = static_cast<lv_coord_t>(width_ -
      (3 + static_cast<int>(has_language) + static_cast<int>(has_space)) * kGap);
  std::array<lv_coord_t, weights.size()> widths{};
  lv_coord_t allocated = 0;
  for (std::size_t index = 0U; index + 1U < weights.size(); ++index) {
    widths[index] = static_cast<lv_coord_t>(available * weights[index] / (has_language ? 96 : 83));
    allocated = static_cast<lv_coord_t>(allocated + widths[index]);
  }
  widths.back() = static_cast<lv_coord_t>(available - allocated);
  // 좁은 화면에서 쉼표와 마침표의 부족한 폭을 공백 키에서 확보한다.
  for (const auto index : {2U, 4U}) {
    const auto extra = std::max<lv_coord_t>(0, kMinimumKeyHeight - widths[index]);
    widths[index] += extra;
    widths[has_space ? 3 : 5] -= extra;
  }
  return add_action_key(rows_[4], 4U, widths[0], VirtualKeyAction::symbol,
                        captions.symbol,
                        symbol_active ? ButtonVariant::kPrimary
                                      : ButtonVariant::kGhost) &&
         (!has_language || add_action_key(rows_[4], 4U, widths[1], VirtualKeyAction::language,
                                          captions.language, ButtonVariant::kGhost)) &&
         add_dynamic_key(rows_[4], 4U, widths[2],
                         VirtualKeyAction::literal_character, ',', 0U,
                         ButtonVariant::kGhost) &&
         (!has_space || add_action_key(rows_[4], 4U, widths[3], VirtualKeyAction::space,
                                        captions.space, ButtonVariant::kSecondary)) &&
         add_dynamic_key(rows_[4], 4U, widths[4],
                         VirtualKeyAction::literal_character, '.', 0U,
                         ButtonVariant::kGhost) &&
         add_action_key(rows_[4], 4U, widths[5], VirtualKeyAction::backspace,
                        captions.backspace, ButtonVariant::kGhost);
}

void VirtualKeyboard::set_event_handler(EventHandler handler,
                                        void* context) noexcept {
  handler_ = handler;
  handler_context_ = context;
}

VirtualKeyEvent VirtualKeyboard::key_event(std::size_t index) const noexcept {
  if (index >= key_count_) {
    return {};
  }
  const KeySlot& slot = keys_[index];
  return {slot.action, slot.codepoint, slot.layout_index};
}

std::uint8_t VirtualKeyboard::key_row(std::size_t index) const noexcept {
  return index < key_count_ ? keys_[index].row : 0xFFU;
}

lv_obj_t* VirtualKeyboard::key_object(std::size_t index) const noexcept {
  return index < key_count_ ? keys_[index].button : nullptr;
}

}  // namespace hmi::ui
