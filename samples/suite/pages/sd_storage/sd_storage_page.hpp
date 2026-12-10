#pragma once

#include "hmi/storage/storage_access_port.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** SD 상태와 검사 버튼을 표시한다. 작업과 결과는 페이지보다 오래 사는 호스트가 소유한다. */
class SdStoragePage final : public SamplePage {
 public:
  ~SdStoragePage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  void request(storage::StorageOperation operation);
  void refresh();
  void render();

  storage::StorageAccessPort *storage_ = nullptr;
  storage::StorageSnapshot snapshot_{};
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *description_ = nullptr;
  lv_obj_t *status_ = nullptr;
  lv_obj_t *total_ = nullptr;
  lv_obj_t *free_ = nullptr;
  lv_obj_t *inspect_ = nullptr;
  lv_obj_t *verify_ = nullptr;
  lv_obj_t *usb_ = nullptr;
  lv_timer_t *timer_ = nullptr;
};

}  // namespace hmi::samples::suite
