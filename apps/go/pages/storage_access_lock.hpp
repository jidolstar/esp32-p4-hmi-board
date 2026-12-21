#pragma once

#include "hmi/storage/storage_access_port.hpp"
#include "i18n/catalog.hpp"

namespace hmi::apps::go {

/** 원본과 같이 PC가 SD를 소유하는 동안 앱을 덮는다. 디스크 작업은 기존 호스트 포트가 맡는다. */
class StorageAccessLock {
 public:
  ~StorageAccessLock() { close(); }
  bool mount(lv_obj_t *screen, ui::UiTheme &theme, storage::StorageAccessPort &port);
  void close() noexcept;
  bool expose();
  void refresh(i18n::Locale locale);
  bool locked() const noexcept { return phase_ != Phase::idle; }
  bool returned() const noexcept { return returned_; }

 private:
  enum class Phase { idle, exposing, shared, returning, recovery };
  static void on_return(lv_event_t *event);
  bool request_return(storage::StorageOperation operation);

  storage::StorageAccessPort *port_ = nullptr;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *body_ = nullptr;
  lv_obj_t *status_ = nullptr;
  ui::ActionButton action_;
  i18n::Locale locale_ = i18n::Locale::ko_kr;
  Phase phase_ = Phase::idle;
  std::uint32_t released_at_ = 0;
  bool pc_seen_ = false;
  bool release_pending_ = false;
  bool confirming_ = false;
  bool returned_ = false;
};

}  // namespace hmi::apps::go
