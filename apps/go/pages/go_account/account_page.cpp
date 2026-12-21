#include "account_page.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "generated/fonts/embedded_user_fonts.h"
#include "generated/user_font_manifest.hpp"
#include "hmi/camera/camera_gallery_ports.hpp"
#include "hmi/camera/rgb565_frame.hpp"
#include "hmi/goapi/api_key_store.hpp"
#include "hmi/qr/scanner.hpp"
#include "hmi/ui/layout.hpp"
#include "monitor_status.hpp"

namespace hmi::apps::go {

namespace {

using namespace ui;
using generated::TextId;
using hmi::text::KeyboardMode;

constexpr unsigned kPreviewPixels = 240;
constexpr std::uint32_t kScanTimeoutMs = 20000;
constexpr std::uint32_t kScanIntervalMs = 150;

void visible(lv_obj_t *object, bool show) {
  if (!object) return;
  if (show) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

void available(lv_obj_t *object, bool enabled) {
  if (!object) return;
  if (enabled) lv_obj_clear_state(object, LV_STATE_DISABLED);
  else lv_obj_add_state(object, LV_STATE_DISABLED);
}

void clear_field(lv_obj_t *field) {
  if (field) lv_textarea_set_text(field, "");
}

}  // namespace

AccountSettingsPage::~AccountSettingsPage() {
  if (timer_) lv_timer_del(timer_);
  close();
  if (root_) lv_obj_del(root_);
}

OverlayText AccountSettingsPage::text(TextId id) const {
  return go_text::resolve(context_->locale, id);
}

bool AccountSettingsPage::mount(lv_obj_t *parent, const PageContext &context) {
  context_.emplace(context);
  auto &theme = context.theme;
  const PanelLayout columns{LV_PCT(100), LV_SIZE_CONTENT, 0, 16, LV_FLEX_FLOW_ROW};
  root_ = create_panel(parent, theme, PanelRole::plain, columns);
  const auto left_width = lv_disp_get_hor_res(lv_obj_get_disp(parent)) < 1200 ? 282 : 340;
  const PanelLayout sidebar{static_cast<lv_coord_t>(left_width), LV_SIZE_CONTENT, 20, 12};
  const PanelLayout main{0, LV_SIZE_CONTENT, 20, 12, LV_FLEX_FLOW_COLUMN,
      LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1};
  auto *summary = create_panel(root_, theme, PanelRole::card, sidebar);
  auto *detail = create_panel(root_, theme, PanelRole::card, main);
  if (!summary || !detail ||
      !mount_account(summary, detail)) return false;
  set_locale(context.locale);
  timer_ = lv_timer_create(tick, 150, this);
  return timer_ != nullptr;
}

bool AccountSettingsPage::mount_account(lv_obj_t *summary, lv_obj_t *detail) {
  auto &theme = context_->theme;
  auto *heading = create_label(summary, "", theme, TextRole::kTitle);
  account_status_ = create_paragraph(summary, theme, TextRole::kBody);
  verify_ = create_action(summary, theme, {""}, ButtonVariant::kOutlined, action, this);
  open_wifi_ = create_action(summary, theme, {""}, ButtonVariant::kFilled, action, this);
  auto *title = create_label(detail, "", theme, TextRole::kTitle);
  auto *help = create_paragraph(detail, theme, TextRole::kMuted);
  edit_key_ = create_action(detail, theme, {""}, ButtonVariant::kFilled, action, this);
  return account_status_ &&
      labels_.add(heading, TextId::setup_connection) &&
      labels_.add(title, TextId::setup_key_title) &&
      labels_.add(help, TextId::setup_key_help) &&
      labels_.add(edit_key_.caption, TextId::setup_key_edit) &&
      labels_.add(verify_.caption, TextId::setup_key_retry) &&
      labels_.add(open_wifi_.caption, TextId::home_setup_open_wifi);
}

void AccountSettingsPage::set_locale(i18n::Locale locale) noexcept {
  if (context_->locale != locale) close();
  context_->locale = locale;
  labels_.refresh(locale);
  refresh();
}

void AccountSettingsPage::set_message(lv_obj_t *label, TextId id) {
  const auto value = text(id);
  if (std::strcmp(lv_label_get_text(label), value.text) != 0 ||
      lv_obj_get_style_text_font(label, 0) != value.font) set_fixed_label(label, value);
}

void AccountSettingsPage::tick(lv_timer_t *timer) {
  auto &self = *static_cast<AccountSettingsPage *>(timer->user_data);
  self.refresh();
  if (self.scan_active_) self.poll_scan();
}

void AccountSettingsPage::refresh() {
  auto *data = context_->data;
  const auto *store = context_->key_store;
  const bool online = wifi_connected(context_->wifi);
  const auto status = connection_status(data);
  const bool can_edit = online && store && store->save;
  if (!can_edit && scrim_) close();
  available(edit_key_.button, can_edit);
  available(verify_.button, online && data && status != TextId::monitor_status_loading);
  visible(open_wifi_.button, !online && context_->open_wifi);
  set_message(account_status_, !online ? TextId::setup_wifi_required :
      data && store ? status : TextId::setup_key_unavailable);
}

void AccountSettingsPage::action(lv_event_t *event) {
  auto &self = *static_cast<AccountSettingsPage *>(lv_event_get_user_data(event));
  auto *target = lv_event_get_target(event);
  auto *wifi = self.context_->wifi;
  if (target == self.open_wifi_.button && self.context_->open_wifi)
    self.context_->open_wifi(self.context_->app);
  else if (target == self.edit_key_.button && wifi_connected(wifi) &&
           self.context_->key_store && self.context_->key_store->save) self.open();
  else if (target == self.verify_.button && wifi_connected(wifi) &&
           self.context_->data) {
    auto *data = self.context_->data;
    if (data->configured()) data->revalidate_connection();
    else data->request_reachability(kGoApiBaseUrl);
  }
}

void AccountSettingsPage::open() {
  close();
  auto &theme = context_->theme;
  if (!keyboard_fonts_.initialize(generated::kUserFontManifest, {nullptr,
      [](void *, const char *path, std::uint32_t bytes, std::uint32_t crc) noexcept {
        return load_embedded_font({hmi_go_embedded_user_fonts, HMI_GO_EMBEDDED_USER_FONTS_COUNT}, path, bytes, crc);
      }, [](void *, lv_font_t *font) noexcept { lv_font_free(font); }})) return;

  scrim_ = create_modal_scrim(lv_disp_get_layer_top(lv_obj_get_disp(root_)), theme);
  auto *panel = create_input_modal_panel(scrim_, theme);
  auto *header = create_panel(panel, theme, PanelRole::plain,
      {LV_PCT(100), kInputModalHeaderHeight, 0, 12, LV_FLEX_FLOW_ROW,
       LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  const auto cancel = create_action(header, theme, text(TextId::setup_cancel),
      ButtonVariant::kSecondary, modal_action, this, 140);
  auto *title = create_label(header, theme, text(TextId::setup_key_title), TextRole::kTitle);
  auto *spacer = create_panel(header, theme, PanelRole::plain,
      {0, 1, 0, 0, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  qr_action_ = create_action(header, theme, text(TextId::setup_qr_start),
      ButtonVariant::kSecondary, modal_action, this, 148);
  auto *body = create_panel(panel, theme, PanelRole::plain,
      {LV_PCT(100), kInputModalBodyHeight - kTouchTarget - kInputModalRowGap, 0, 8});
  auto *field = create_panel(body, theme, PanelRole::input, {LV_PCT(100), 92, 12, 4});
  auto *heading = create_panel(field, theme, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 8,
      LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER});
  auto *label = create_label(heading, theme, text(TextId::setup_key), TextRole::kMuted);
  auto *counter = create_label(heading, theme, {"", &hmi_go_settings_status_16_regular}, TextRole::kMuted);
  auto *row = create_panel(field, theme, PanelRole::plain, {LV_PCT(100), kTouchTarget, 0, 8,
      LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  auto *prefix = create_label(row, theme, {goapi::kApiKeyPrefix.data(), &lv_font_montserrat_16},
                              TextRole::kAccent);
  secret_ = create_input_field(row, theme, goapi::kApiKeySuffixLength, goapi::kApiKeySuffixCharacters);
  feedback_ = create_label(body, "", theme, TextRole::kError);
  if (!panel || !cancel || !title || !spacer || !qr_action_ || !label || !counter || !prefix || !secret_ || !feedback_) {
    close();
    return;
  }
  lv_obj_set_width(secret_, 0);
  lv_obj_set_flex_grow(secret_, 1);
  lv_textarea_set_text_selection(secret_, false);
  lv_obj_add_event_cb(secret_, [](lv_event_t *event) {
    auto *field = lv_event_get_target(event);
    auto *count = static_cast<lv_obj_t *>(lv_event_get_user_data(event));
    char caption[24];
    std::snprintf(caption, sizeof(caption), "%zu/%zu", std::strlen(lv_textarea_get_text(field)),
                  goapi::kApiKeySuffixLength);
    lv_label_set_text(count, caption);
  }, LV_EVENT_VALUE_CHANGED, counter);
  lv_event_send(secret_, LV_EVENT_VALUE_CHANGED, nullptr);
  const auto placeholder = text(TextId::setup_key_placeholder);
  lv_textarea_set_placeholder_text(secret_, placeholder.text);
  lv_obj_set_style_text_font(secret_, placeholder.font, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_set_style_text_font(secret_, &lv_font_montserrat_16, LV_PART_MAIN);
  lv_obj_set_style_text_color(secret_, lv_color_hex(theme.palette().muted), LV_PART_TEXTAREA_PLACEHOLDER);
  configure_multiline(feedback_, LV_PCT(100), 40, 5, LV_TEXT_ALIGN_LEFT);
  style_input_focus(secret_, theme, true);
  clear_input_error();

  const auto keyboard_height = input_modal_keyboard_height(panel);
  if (!keyboard_.create(panel, keyboard_fonts_, theme, text(TextId::text_input_keyboard_shift).font,
                        lv_obj_get_content_width(panel), keyboard_height) || !render_keyboard()) {
    close();
    return;
  }
  keyboard_.set_event_handler(keyboard_action, this);
  submit_ = create_action(panel, theme, text(TextId::setup_key_save),
      ButtonVariant::kPrimary, modal_action, this);
  if (!submit_) { close(); return; }
  lv_obj_set_size(submit_.button, LV_PCT(100), kTouchTarget);
}

void AccountSettingsPage::modal_action(lv_event_t *event) {
  auto &self = *static_cast<AccountSettingsPage *>(lv_event_get_user_data(event));
  auto *target = lv_event_get_target(event);
  if (target == self.qr_action_.button) {
    if (self.scan_active_) self.stop_scan();
    else self.start_scan();
  } else if (target == self.submit_.button) {
    if (!self.scan_active_) self.submit();
  } else {
    self.close();
  }
}

bool AccountSettingsPage::mount_qr_view(lv_obj_t *panel, lv_coord_t height) {
  auto &theme = context_->theme;
  scan_view_ = create_panel(panel, theme, PanelRole::plain,
      {LV_PCT(100), height, 0, 12, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  if (!scan_view_) return false;
  lv_obj_move_to_index(scan_view_, lv_obj_get_index(keyboard_.object()));
  const auto side = std::min<lv_coord_t>(height, 300);
  auto *viewport = create_panel(scan_view_, theme, PanelRole::status, {side, side, 0, 0,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 0, false, false});
  scan_image_ = viewport ? lv_img_create(viewport) : nullptr;
  scan_guide_ = viewport ? lv_obj_create(viewport) : nullptr;
  auto *copy = create_panel(scan_view_, theme, PanelRole::card, {0, side, 22, 12,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 1});
  auto *heading = create_label(copy, theme, text(TextId::setup_qr_title), TextRole::kTitle);
  auto *hint = create_label(copy, theme, text(TextId::setup_qr_hint), TextRole::kBody);
  scan_message_ = create_label(copy, "", theme, TextRole::kAccent);
  if (!scan_image_ || !scan_guide_ || !heading || !hint || !scan_message_) return false;
  configure_multiline(hint, LV_PCT(100), LV_SIZE_CONTENT, 5, LV_TEXT_ALIGN_LEFT);
  configure_multiline(scan_message_, LV_PCT(100), LV_SIZE_CONTENT, 5, LV_TEXT_ALIGN_LEFT);
  lv_obj_remove_style_all(scan_guide_);
  lv_obj_clear_flag(scan_guide_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(scan_guide_, side * 3 / 4, side * 3 / 4);
  lv_obj_set_style_border_width(scan_guide_, 2, 0);
  lv_obj_set_style_border_color(scan_guide_, lv_color_hex(theme.palette().accent), 0);
  lv_obj_set_style_radius(scan_guide_, 10, 0);
  lv_obj_center(scan_guide_);
  // 카메라 lease 밖에서도 LVGL이 그릴 수 있도록 작은 독립 RGB565 버퍼를 둔다.
  scan_descriptor_.header.cf = LV_IMG_CF_TRUE_COLOR;
  scan_descriptor_.header.w = kPreviewPixels;
  scan_descriptor_.header.h = kPreviewPixels;
  scan_descriptor_.data_size = kPreviewPixels * kPreviewPixels * 2;
  scan_pixels_ = static_cast<std::uint8_t *>(lv_mem_alloc(scan_descriptor_.data_size));
  if (!scan_pixels_) return false;
  scan_descriptor_.data = scan_pixels_;
  lv_img_set_src(scan_image_, &scan_descriptor_);
  lv_img_set_zoom(scan_image_, static_cast<std::uint16_t>((side - 4) * LV_IMG_ZOOM_NONE / kPreviewPixels));
  lv_obj_center(scan_image_);
  visible(scan_image_, false);
  return true;
}

void AccountSettingsPage::start_scan() {
  if (!context_->camera_preview || !context_->qr_scanner ||
      !mount_qr_view(lv_obj_get_parent(keyboard_.object()), lv_obj_get_height(keyboard_.object()))) {
    stop_scan();
    set_message(feedback_, TextId::setup_qr_unavailable);
    visible(feedback_, true);
    return;
  }
  if (++scan_token_ == 0U) ++scan_token_;
  if (!context_->camera_preview->request_start(scan_token_)) {
    stop_scan();
    set_message(feedback_, TextId::setup_qr_unavailable);
    visible(feedback_, true);
    return;
  }
  scan_active_ = true;
  scan_started_ = last_frame_at_ = lv_tick_get();
  clear_input_error();
  available(secret_, false);
  visible(keyboard_.object(), false);
  visible(submit_.button, false);
  set_message(qr_action_.caption, TextId::setup_qr_manual);
  scan_status(TextId::setup_qr_starting);
}

void AccountSettingsPage::poll_scan() {
  if (lv_tick_elaps(scan_started_) >= kScanTimeoutMs) {
    stop_scan();
    set_message(feedback_, TextId::setup_qr_timeout);
    visible(feedback_, true);
    return;
  }
  auto &preview = *context_->camera_preview;
  auto &scanner = *context_->qr_scanner;
  if (!camera_ready_) {
    hmi::camera::CameraCompletion completion;
    if (!preview.take_completion(completion) || completion.token != scan_token_) return;
    if (completion.error != hmi::camera::CameraError::none) {
      stop_scan();
      set_message(feedback_, TextId::setup_qr_unavailable);
      visible(feedback_, true);
      return;
    }
    camera_ready_ = true;
    scan_status(TextId::setup_qr_waiting);
  }

  qr::ScanResult result;
  if (scanner.take(result)) {
    const auto value = result.text();
    if (result.status() == qr::ScanStatus::text && goapi::valid_api_key(value)) {
      goapi::ApiKey key;
      std::memcpy(key.bytes.data(), value.data(), value.size());
      stop_scan();
      lv_textarea_set_text(secret_, key.bytes.data() + goapi::kApiKeyPrefix.size());
      lv_textarea_set_cursor_pos(secret_, LV_TEXTAREA_CURSOR_LAST);
      clear_input_error();
      set_message(feedback_, TextId::setup_qr_complete);
      style_status_badge(feedback_, context_->theme, StatusTone::success);
      visible(feedback_, true);
      return;
    }
    switch (result.status()) {
      case qr::ScanStatus::multiple: scan_status(TextId::setup_qr_multiple); break;
      case qr::ScanStatus::unreadable: scan_status(TextId::setup_qr_unreadable); break;
      case qr::ScanStatus::text:
      case qr::ScanStatus::unsupported_payload: scan_status(TextId::setup_qr_invalid); break;
      case qr::ScanStatus::no_code: break;
    }
  }

  if (lv_tick_elaps(last_frame_at_) < kScanIntervalMs) return;
  last_frame_at_ = lv_tick_get();
  auto frame = preview.acquire_preview();
  if (!frame) return;
  if (camera::copy_centered_rgb565(frame.view(), scan_pixels_, kPreviewPixels)) {
    visible(scan_image_, true);
    lv_obj_invalidate(scan_image_);
  }
  const auto submitted = scanner.submit(std::move(frame), qr::ScanResolution::standard);
  if (submitted == qr::SubmitStatus::unavailable || submitted == qr::SubmitStatus::invalid_frame) {
    stop_scan();
    set_message(feedback_, TextId::setup_qr_unavailable);
    visible(feedback_, true);
  }
}

void AccountSettingsPage::scan_status(TextId id) {
  if (shown_scan_status_ == id) return;
  shown_scan_status_ = id;
  set_message(scan_message_, id);
}

void AccountSettingsPage::stop_scan() noexcept {
  if (!scan_active_ && !scan_view_) return;
  if (scan_active_) {
    context_->qr_scanner->cancel();
    context_->camera_preview->stop();
  }
  scan_active_ = camera_ready_ = false;
  shown_scan_status_ = TextId::count;
  if (scan_view_) lv_obj_del(scan_view_);
  scan_view_ = scan_image_ = scan_guide_ = scan_message_ = nullptr;
  if (scan_pixels_) {
    lv_img_cache_invalidate_src(&scan_descriptor_);
    std::memset(scan_pixels_, 0, scan_descriptor_.data_size);
    lv_mem_free(scan_pixels_);
    scan_pixels_ = nullptr;
  }
  scan_descriptor_ = {};
  available(secret_, true);
  visible(keyboard_.object(), true);
  visible(submit_.button, true);
  if (qr_action_) set_message(qr_action_.caption, TextId::setup_qr_start);
}

bool AccountSettingsPage::render_keyboard() noexcept {
  return keyboard_.render(KeyboardMode::latin, shift_, {text(TextId::text_input_keyboard_shift).text,
      nullptr, nullptr, nullptr, text(TextId::text_input_keyboard_backspace).text, nullptr});
}

void AccountSettingsPage::keyboard_action(void *context, const VirtualKeyEvent &event) noexcept {
  auto &self = *static_cast<AccountSettingsPage *>(context);
  switch (event.action) {
    case VirtualKeyAction::literal_character:
    case VirtualKeyAction::layout_character: {
      const char character[] = {static_cast<char>(event.codepoint), '\0'};
      self.handle_utf8_input(character);
      break;
    }
    case VirtualKeyAction::shift:
      self.shift_ = !self.shift_;
      if (!self.render_keyboard()) self.close();
      break;
    case VirtualKeyAction::backspace:
      self.handle_key(profiles::AppKey::backspace);
      break;
    case VirtualKeyAction::submit:
    case VirtualKeyAction::symbol:
    case VirtualKeyAction::space:
    case VirtualKeyAction::language:
      break;
  }
}

void AccountSettingsPage::close() noexcept {
  stop_scan();
  clear_field(secret_);
  keyboard_.destroy();
  if (scrim_) lv_obj_del(scrim_);
  keyboard_fonts_.reset();
  scrim_ = secret_ = feedback_ = nullptr;
  shift_ = false;
  qr_action_ = {};
  submit_ = {};
}

void AccountSettingsPage::show_input_error(TextId id) {
  set_message(feedback_, id);
  style_status_badge(feedback_, context_->theme, StatusTone::error);
  visible(feedback_, true);
  set_input_invalid(secret_, true);
}

void AccountSettingsPage::clear_input_error() {
  visible(feedback_, false);
  set_input_invalid(secret_, false);
}

void AccountSettingsPage::submit() {
  const std::string_view suffix(secret_ ? lv_textarea_get_text(secret_) : "");
  if (!wifi_connected(context_->wifi)) {
    close();
    refresh();
    return;
  }
  auto *data = context_->data;
  const auto *store = context_->key_store;
  if (!data || !store || !store->save) { show_input_error(TextId::setup_key_unavailable); return; }
  if (suffix.size() != goapi::kApiKeySuffixLength || !goapi::valid_api_key_suffix_characters(suffix)) {
    show_input_error(TextId::setup_key_invalid);
    return;
  }
  goapi::ApiKey key;
  std::memcpy(key.bytes.data(), goapi::kApiKeyPrefix.data(), goapi::kApiKeyPrefix.size());
  std::memcpy(key.bytes.data() + goapi::kApiKeyPrefix.size(), suffix.data(), suffix.size());
  if (!store->save(store->scope, {key.bytes.data(), goapi::kApiKeyLength}) ||
      !data->configure({kGoApiBaseUrl, key.bytes.data()})) {
    show_input_error(TextId::setup_key_store_failed);
    return;
  }
  data->revalidate_connection();
  close();
  refresh();
}

bool AccountSettingsPage::handle_utf8_input(const char *value) noexcept {
  if (!secret_ || !value) return false;
  if (scan_active_) return true;
  const std::string_view input(value);
  if (input.substr(0, goapi::kApiKeyPrefix.size()) == goapi::kApiKeyPrefix) {
    if (!goapi::valid_api_key(input)) {
      show_input_error(TextId::setup_key_invalid);
      return true;
    }
    lv_textarea_set_text(secret_, value + goapi::kApiKeyPrefix.size());
    lv_textarea_set_cursor_pos(secret_, LV_TEXTAREA_CURSOR_LAST);
    clear_input_error();
    return true;
  }
  if (input.empty() || !goapi::valid_api_key_suffix_characters(input)) {
    show_input_error(TextId::setup_key_invalid);
    return true;
  }
  if (input.size() > goapi::kApiKeySuffixLength - std::strlen(lv_textarea_get_text(secret_))) {
    show_input_error(TextId::setup_key_too_long);
    return true;
  }
  lv_textarea_add_text(secret_, value);
  clear_input_error();
  return true;
}

bool AccountSettingsPage::handle_key(profiles::AppKey key) noexcept {
  if (!secret_) return false;
  if (scan_active_) return true;
  switch (key) {
    case profiles::AppKey::backspace:
      lv_textarea_del_char(secret_);
      clear_input_error();
      break;
    case profiles::AppKey::cursor_left: lv_textarea_cursor_left(secret_); break;
    case profiles::AppKey::cursor_right: lv_textarea_cursor_right(secret_); break;
    case profiles::AppKey::enter: break;
  }
  return true;
}

}  // namespace hmi::apps::go
