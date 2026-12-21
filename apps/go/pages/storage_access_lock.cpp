#include "storage_access_lock.hpp"

#include <cstring>

#include "hmi/ui/layout.hpp"

namespace hmi::apps::go {
namespace {
using namespace ui;
using namespace storage;
using generated::TextId;
}

bool StorageAccessLock::mount(lv_obj_t *screen, UiTheme &theme, StorageAccessPort &port) {
  port_ = &port;
  root_ = create_panel(screen, theme, PanelRole::screen, {LV_PCT(100), LV_PCT(100), 0, 0,
      LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER});
  if (!root_) return false;
  lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
  auto *card = create_panel(root_, theme, PanelRole::card,
      {680, 390, 32, 18, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER});
  title_ = create_label(card, "", theme, TextRole::kTitle);
  body_ = create_paragraph(card, theme, TextRole::kBody, 6);
  status_ = create_paragraph(card, theme, TextRole::kAccent);
  action_ = create_action(card, theme, {""}, ButtonVariant::kPrimary, on_return, this, 260, 56);
  if (!title_ || !body_ || !status_ || !action_) return false;
  lv_obj_set_style_text_align(body_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_CENTER, 0);
  return true;
}

void StorageAccessLock::close() noexcept {
  if (root_) lv_obj_del(root_);
  root_ = nullptr;
  port_ = nullptr;
  phase_ = Phase::idle;
}

bool StorageAccessLock::expose() {
  if (!root_ || locked() || !port_->request(StorageOperation::expose_usb)) return false;
  phase_ = Phase::exposing;
  pc_seen_ = release_pending_ = confirming_ = returned_ = false;
  refresh(locale_);
  return true;
}

bool StorageAccessLock::request_return(StorageOperation operation) {
  if (!port_->request(operation)) return false;
  phase_ = Phase::returning;
  confirming_ = release_pending_ = false;
  return true;
}

void StorageAccessLock::on_return(lv_event_t *event) {
  auto &lock = *static_cast<StorageAccessLock *>(lv_event_get_user_data(event));
  if (lock.phase_ == Phase::recovery) lock.request_return(StorageOperation::inspect);
  else if (lock.phase_ == Phase::shared) {
    if (lock.confirming_) lock.request_return(StorageOperation::reclaim_usb);
    else lock.confirming_ = true;
  }
  lock.refresh(lock.locale_);
}

void StorageAccessLock::refresh(i18n::Locale locale) {
  if (!root_ || !port_) return;
  locale_ = locale;
  const auto value = port_->snapshot();
  if (value.usb_active && value.result != StorageResult::busy) {
    phase_ = Phase::shared;
    pc_seen_ |= value.result == StorageResult::usb_shared;
    // 기존 포트가 PC 소유권 해제를 확인한 뒤에만 앱이 SD를 회수한다.
    if (pc_seen_ && value.usb_can_release) {
      if (!release_pending_) {
        release_pending_ = true;
        released_at_ = lv_tick_get();
      } else if (lv_tick_elaps(released_at_) >= 200) {
        request_return(StorageOperation::reclaim_usb);
      }
    } else {
      release_pending_ = false;
    }
  } else if (value.result != StorageResult::busy) {
    if (phase_ == Phase::exposing) phase_ = Phase::idle;
    else if (phase_ == Phase::returning) {
      returned_ = value.media_ready;
      phase_ = returned_ ? Phase::idle : Phase::recovery;
    }
  }
  if (!locked()) {
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(root_);
  auto title = TextId::storage_lock_exposing_title;
  auto body = TextId::storage_lock_exposing_body;
  auto status = TextId::storage_lock_status_working;
  auto action = TextId::storage_action_return;
  if (phase_ == Phase::shared) {
    const bool active = value.result == StorageResult::usb_shared;
    title = active ? TextId::storage_lock_active_title : TextId::storage_lock_waiting_title;
    body = active ? TextId::storage_lock_active_body : TextId::storage_lock_waiting_body;
    status = active ? TextId::storage_lock_status_active : TextId::storage_lock_status_waiting;
    if (confirming_) {
      title = TextId::storage_lock_confirm_title;
      body = TextId::storage_lock_confirm_body;
      action = TextId::storage_action_confirm_return;
      if (!value.usb_can_release) status = TextId::storage_lock_error_drain;
    }
    if (value.usb_io_failed) status = TextId::storage_lock_error_io;
  } else if (phase_ == Phase::returning) {
    title = TextId::storage_lock_reclaiming_title;
    body = TextId::storage_lock_reclaiming_body;
  } else if (phase_ == Phase::recovery) {
    title = TextId::storage_lock_failed_title;
    body = TextId::storage_lock_failed_body;
    status = TextId::storage_lock_status_failed;
    action = TextId::storage_action_retry;
  }
  const auto update = [&](lv_obj_t *label, TextId key) {
    const auto text = go_text::resolve(locale, key);
    if (std::strcmp(lv_label_get_text(label), text.text) != 0) set_fixed_label(label, text);
  };
  update(title_, title);
  update(body_, body);
  update(status_, status);
  update(action_.caption, action);
  if (phase_ == Phase::shared || phase_ == Phase::recovery)
    lv_obj_clear_flag(action_.button, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_add_flag(action_.button, LV_OBJ_FLAG_HIDDEN);
  if (phase_ == Phase::shared && confirming_ && !value.usb_can_release)
    lv_obj_add_state(action_.button, LV_STATE_DISABLED);
  else
    lv_obj_clear_state(action_.button, LV_STATE_DISABLED);
}

}  // namespace hmi::apps::go
