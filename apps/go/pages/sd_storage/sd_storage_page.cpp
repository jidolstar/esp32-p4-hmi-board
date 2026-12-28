#include "sd_storage_page.hpp"

#include <algorithm>
#include <cstring>

#include "hmi/i18n/format.hpp"
#include "hmi/storage/storage_access_port.hpp"
#include "hmi/ui/layout.hpp"
#include "pages/device_settings_page.hpp"
#include "pages/storage_access_lock.hpp"

namespace hmi::apps::go {
namespace {

using namespace ui;
using namespace storage;
using generated::TextId;

void set_text(lv_obj_t *label, i18n::Locale locale, TextId id) {
  const auto text = go_text::resolve(locale, id);
  if (std::strcmp(lv_label_get_text(label), text.text) != 0) set_fixed_label(label, text);
}

void capacity_text(lv_obj_t *label, i18n::Locale locale, std::uint64_t bytes) {
  constexpr std::uint64_t gib = 1024ULL * 1024 * 1024;
  const auto tenths = (bytes % gib * 10 + gib / 2) / gib;
  const i18n::FormatArgument arguments[] = {
      i18n::FormatArgument::number("whole", static_cast<std::uint32_t>(bytes / gib + tenths / 10)),
      i18n::FormatArgument::number("decimal", static_cast<std::uint32_t>(tenths % 10)),
  };
  char value[32];
  const auto format = go_text::resolve(locale, TextId::storage_value_capacity);
  if (i18n::format_to(format.text, arguments, 2, value, sizeof(value)).status != i18n::FormatStatus::ok) return;
  if (lv_obj_get_style_text_font(label, 0) != format.font) lv_obj_set_style_text_font(label, format.font, 0);
  if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

}  // namespace

SdStoragePage::~SdStoragePage() {
  if (timer_) lv_timer_del(timer_);
}

bool SdStoragePage::mount(lv_obj_t *parent, const PageContext &context) {
  context_.emplace(context);
  auto &theme = context.theme;
  auto *body = create_panel(parent, theme, PanelRole::plain,
      {LV_PCT(100), LV_PCT(100), 0, 14, LV_FLEX_FLOW_ROW});
  auto *status = create_panel(body, theme, PanelRole::card, {370, LV_SIZE_CONTENT, 18, 12});
  auto *space = create_panel(body, theme, PanelRole::card,
      {0, LV_SIZE_CONTENT, 18, 12, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  if (!status || !space) return false;
  const auto row = [&](lv_obj_t *card, TextId id, lv_obj_t *&value) {
    auto *line = create_panel(card, theme, PanelRole::plain,
        {LV_PCT(100), 42, 0, 8, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER});
    auto *caption = create_label(line, "", theme, TextRole::kMuted);
    value = create_label(line, "", theme, TextRole::kBody);
    return value && labels_.add(caption, id);
  };
  if (!labels_.add(create_label(status, "", theme, TextRole::kTitle), TextId::storage_card_status) ||
      !row(status, TextId::storage_label_status, state_) ||
      !row(status, TextId::storage_label_owner, owner_) ||
      !row(status, TextId::storage_label_filesystem, filesystem_)) return false;
  message_ = create_paragraph(status, theme, TextRole::kMuted, 6);
  action_ = create_action(status, theme, {""}, ButtonVariant::kPrimary, on_action, this, LV_PCT(100));
  auto *diagnostics = create_panel(status, theme, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW});
  inspect_ = create_action(diagnostics, theme, {""}, ButtonVariant::kOutlined, on_action, this, 0);
  verify_ = create_action(diagnostics, theme, {""}, ButtonVariant::kOutlined, on_action, this, 0);
  if (!message_ || !action_ || !inspect_ || !verify_ ||
      !labels_.add(inspect_.caption, TextId::storage_action_refresh) ||
      !labels_.add(verify_.caption, TextId::storage_action_verify) ||
      !labels_.add(create_label(space, "", theme, TextRole::kTitle), TextId::storage_card_capacity) ||
      !row(space, TextId::storage_label_total, capacity_[0]) ||
      !row(space, TextId::storage_label_used, capacity_[1]) ||
      !row(space, TextId::storage_label_free, capacity_[2])) return false;
  lv_obj_set_flex_grow(inspect_.button, 1);
  lv_obj_set_flex_grow(verify_.button, 1);
  usage_ = lv_bar_create(space);
  auto *note = create_paragraph(space, theme, TextRole::kMuted, 6);
  if (!usage_ || !labels_.add(note, TextId::storage_usb_note)) return false;
  lv_bar_set_range(usage_, 0, 100);
  lv_obj_set_size(usage_, LV_PCT(100), 24);
  lv_obj_set_style_radius(usage_, 12, LV_PART_MAIN);
  lv_obj_set_style_radius(usage_, 12, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(usage_, theme.accent_color(), LV_PART_INDICATOR);
  if (context.device && context.device->storage)
    context.device->storage->request(StorageOperation::inspect);
  set_locale(context.locale);
  timer_ = lv_timer_create(on_timer, 150, this);
  return timer_ != nullptr;
}

void SdStoragePage::set_locale(i18n::Locale locale) noexcept {
  context_->locale = locale;
  labels_.refresh(locale);
  refresh();
}

void SdStoragePage::on_timer(lv_timer_t *timer) {
  static_cast<SdStoragePage *>(timer->user_data)->refresh();
}

void SdStoragePage::on_action(lv_event_t *event) {
  auto &page = *static_cast<SdStoragePage *>(lv_event_get_user_data(event));
  const auto *device = page.context_->device;
  if (!device || !device->storage) return;
  const auto snapshot = device->storage->snapshot();
  const auto *button = lv_event_get_current_target(event);
  if (button == page.action_.button) {
    if (snapshot.accepts(StorageOperation::expose_usb) && device->storage_lock)
      device->storage_lock->expose();
  } else {
    const auto operation = button == page.verify_.button ? StorageOperation::verify_file : StorageOperation::inspect;
    if (snapshot.accepts(operation) && (operation == StorageOperation::inspect || snapshot.media_ready))
      device->storage->request(operation);
  }
  page.refresh();
}

void SdStoragePage::refresh() {
  using Result = StorageResult;
  const auto locale = context_->locale;
  auto *port = context_->device ? context_->device->storage : nullptr;
  const auto value = port ? port->snapshot() : StorageSnapshot{0, 0, Result::unavailable};
  auto state = TextId::storage_status_unavailable;
  auto message = TextId::storage_message_error;
  if (value.usb_active) {
    state = value.result == Result::usb_shared ? TextId::storage_status_pc_active : TextId::storage_status_waiting;
    message = TextId::storage_message_locked;
  } else if (value.result == Result::busy) {
    state = TextId::storage_status_connecting;
    message = TextId::storage_message_busy;
  } else if (value.result == Result::no_media || value.result == Result::idle) {
    state = TextId::storage_status_no_media;
    message = TextId::storage_message_no_media;
  } else if (value.result == Result::mount_failed) {
    state = TextId::storage_status_mount_failed;
    message = TextId::storage_message_mount_failed;
  } else if (value.result == Result::usb_failed || value.result == Result::io_failed) {
    state = TextId::storage_status_failed;
    message = TextId::storage_message_error;
  } else if (value.media_ready) {
    state = TextId::storage_status_ready;
    message = value.result == Result::verified ? TextId::storage_message_verified :
        context_->device->storage_lock && context_->device->storage_lock->returned()
        ? TextId::storage_message_returned : TextId::storage_message_ready;
  }
  set_text(state_, locale, state);
  set_text(message_, locale, message);
  set_text(owner_, locale, value.usb_active ? TextId::storage_owner_pc :
      value.media_ready ? TextId::storage_owner_hmi : TextId::storage_value_unknown);
  set_text(filesystem_, locale, value.media_ready ? TextId::storage_filesystem_fat : TextId::storage_value_unknown);
  if (value.media_ready && value.total_bytes > 0) {
    const auto free = std::min(value.free_bytes, value.total_bytes);
    const auto used = value.total_bytes - free;
    capacity_text(capacity_[0], locale, value.total_bytes);
    capacity_text(capacity_[1], locale, used);
    capacity_text(capacity_[2], locale, free);
    lv_bar_set_value(usage_, static_cast<int>(used * 100 / value.total_bytes), LV_ANIM_OFF);
  } else {
    for (auto *label : capacity_) set_text(label, locale, TextId::storage_value_unknown);
    lv_bar_set_value(usage_, 0, LV_ANIM_OFF);
  }
  set_text(action_.caption, locale, TextId::storage_action_connect);
  const auto enable = [](lv_obj_t *button, bool enabled) {
    if (enabled) lv_obj_clear_state(button, LV_STATE_DISABLED);
    else lv_obj_add_state(button, LV_STATE_DISABLED);
  };
  enable(action_.button, port && value.accepts(StorageOperation::expose_usb));
  enable(inspect_.button, port && value.result != Result::unavailable && value.accepts(StorageOperation::inspect));
  enable(verify_.button, port && value.media_ready && value.accepts(StorageOperation::verify_file));
}

}  // namespace hmi::apps::go
