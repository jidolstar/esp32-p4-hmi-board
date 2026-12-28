#include "sd_storage_page.hpp"

#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"

namespace hmi::samples::suite {
namespace {
using generated::TextId;
using hmi::ui::ButtonVariant;
using hmi::ui::TextRole;
using storage::StorageOperation;
using storage::StorageResult;

TextId status_text(StorageResult result) {
  switch (result) {
    case StorageResult::idle: return TextId::sd_storage_status_idle;
    case StorageResult::busy: return TextId::sd_storage_status_busy;
    case StorageResult::ready: return TextId::sd_storage_status_ready;
    case StorageResult::verified: return TextId::sd_storage_status_verified;
    case StorageResult::no_media: return TextId::sd_storage_status_no_media;
    case StorageResult::mount_failed: return TextId::sd_storage_status_mount_failed;
    case StorageResult::io_failed: return TextId::sd_storage_status_io_failed;
    case StorageResult::unavailable: return TextId::sd_storage_status_unavailable;
    case StorageResult::usb_shared: return TextId::sd_storage_status_usb_shared;
    case StorageResult::usb_failed: return TextId::sd_storage_status_usb_failed;
    case StorageResult::usb_waiting: return TextId::sd_storage_status_usb_waiting;
    case StorageResult::usb_not_connected: return TextId::sd_storage_status_usb_not_connected;
  }
  return TextId::sd_storage_status_unavailable;
}

void set_enabled(lv_obj_t *button, bool enabled) {
  if (enabled) {
    lv_obj_clear_state(button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(button, LV_STATE_DISABLED);
  }
}

void set_capacity(lv_obj_t *label, hmi::i18n::Locale locale, TextId id, std::uint64_t bytes) {
  constexpr std::uint64_t gib = 1024ULL * 1024 * 1024;
  // SD 카드의 GiB 정수부는 u32 범위에 들어가며, 원본 바이트 값은 64비트로 유지한다.
  const hmi::i18n::FormatArgument arguments[] = {
      hmi::i18n::FormatArgument::number("whole", static_cast<std::uint32_t>(bytes / gib)),
      hmi::i18n::FormatArgument::number("decimal", static_cast<std::uint32_t>((bytes % gib) * 10 / gib)),
  };
  suite_text::format_label(label, locale, id, arguments, 2);
}
}  // namespace

SdStoragePage::~SdStoragePage() {
  if (timer_) {
    lv_timer_del(timer_);
  }
  if (root_) {
    lv_obj_del(root_);
  }
}

bool SdStoragePage::mount(lv_obj_t *parent, const PageContext &context) {
  storage_ = context.storage;
  auto &theme = *context.theme;
  using namespace hmi::ui;
  PanelLayout layout{lv_pct(100), lv_pct(100), 20, 14};
  layout.scroll = true;
  root_ = create_panel(parent, theme, PanelRole::surface, layout);

  description_ = create_paragraph(root_, theme, TextRole::kMuted);
  auto *card = create_panel(root_, theme, PanelRole::card, {lv_pct(100), LV_SIZE_CONTENT, 18, 10});
  status_ = create_paragraph(card, theme, TextRole::kTitle);
  total_ = create_paragraph(card, theme, TextRole::kBody);
  free_ = create_paragraph(card, theme, TextRole::kBody);
  auto *actions = create_panel(root_, theme, PanelRole::plain,
                               {lv_pct(100), LV_SIZE_CONTENT, 0, 12, LV_FLEX_FLOW_ROW_WRAP});
  inspect_ = create_action(actions, theme, {""}, ButtonVariant::kSecondary, [](lv_event_t *event) {
    static_cast<SdStoragePage *>(lv_event_get_user_data(event))->request(StorageOperation::inspect);
  }, this, 216).button;
  verify_ = create_action(actions, theme, {""}, ButtonVariant::kPrimary, [](lv_event_t *event) {
    static_cast<SdStoragePage *>(lv_event_get_user_data(event))->request(StorageOperation::verify_file);
  }, this, 216).button;
  usb_ = create_action(actions, theme, {""}, ButtonVariant::kSecondary, [](lv_event_t *event) {
    auto &page = *static_cast<SdStoragePage *>(lv_event_get_user_data(event));
    page.request(page.snapshot_.usb_active ? StorageOperation::reclaim_usb : StorageOperation::expose_usb);
  }, this, 216).button;
  if (!description_ || !status_ || !total_ || !free_ || !inspect_ || !verify_ || !usb_) return false;

  timer_ = lv_timer_create([](lv_timer_t *timer) {
    static_cast<SdStoragePage *>(timer->user_data)->refresh();
  }, 100, this);
  if (!timer_) {
    return false;
  }
  set_locale(context.locale);
  request(StorageOperation::inspect);
  return true;
}

void SdStoragePage::set_locale(hmi::i18n::Locale locale) {
  locale_ = locale;
  suite_text::label(description_, locale, TextId::page_sd_storage_description);
  suite_text::label(lv_obj_get_child(inspect_, 0), locale, TextId::sd_storage_action_inspect);
  suite_text::label(lv_obj_get_child(verify_, 0), locale, TextId::sd_storage_action_verify);
  render();
}

void SdStoragePage::request(StorageOperation operation) {
  if (storage_) {
    storage_->request(operation);
  }
  refresh();
}

void SdStoragePage::refresh() {
  const auto next = storage_ ? storage_->snapshot()
                             : storage::StorageSnapshot{0, 0, StorageResult::unavailable};
  if (next.result != snapshot_.result || next.total_bytes != snapshot_.total_bytes ||
      next.free_bytes != snapshot_.free_bytes || next.usb_active != snapshot_.usb_active ||
      next.usb_can_release != snapshot_.usb_can_release ||
      next.usb_io_failed != snapshot_.usb_io_failed) {
    snapshot_ = next;
    render();
  }
}

void SdStoragePage::render() {
  auto status = status_text(snapshot_.result);
  if (snapshot_.usb_active && snapshot_.result != StorageResult::busy) {
    if (snapshot_.usb_io_failed) {
      status = TextId::sd_storage_status_usb_io_failed;
    } else if (!snapshot_.usb_can_release) {
      status = TextId::sd_storage_status_usb_eject;
    }
  }
  suite_text::label(status_, locale_, status);
  suite_text::label(lv_obj_get_child(usb_, 0), locale_,
                    snapshot_.usb_active ? TextId::sd_storage_action_reclaim
                                         : TextId::sd_storage_action_expose);
  const bool has_capacity = snapshot_.total_bytes != 0;
  for (auto *label : {total_, free_}) {
    if (has_capacity) {
      lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (has_capacity) {
    set_capacity(total_, locale_, TextId::sd_storage_capacity_total, snapshot_.total_bytes);
    set_capacity(free_, locale_, TextId::sd_storage_capacity_free, snapshot_.free_bytes);
  }
  const bool available = storage_ && snapshot_.result != StorageResult::busy &&
                         snapshot_.result != StorageResult::unavailable;
  set_enabled(inspect_, available && !snapshot_.usb_active);
  set_enabled(verify_, available && !snapshot_.usb_active && has_capacity);
  set_enabled(usb_, available &&
                   (snapshot_.usb_active ? snapshot_.usb_can_release : has_capacity));
}

}  // namespace hmi::samples::suite
