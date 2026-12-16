#pragma once

#include <array>

#include "hmi/storage/storage_access_port.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 내장 음원과 SD WAV 재생 화면을 관리한다. 페이지가 닫히면 타이머와 출력도 정리한다. */
class WavSoundsPage final : public SamplePage {
 public:
  ~WavSoundsPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  static void on_click(lv_event_t *event);
  void refresh();
  void play_selected();
  void stop_selected();
  void poll_sd();

  static constexpr std::size_t kClipCount = 5;
  hmi::i18n::Locale locale_ = hmi::i18n::Locale::en_us;
  hmi::storage::StorageAccessPort *storage_ = nullptr;
  hmi::audio::ClipPlaybackPort playback_{};
  static constexpr std::size_t kSdIndex = kClipCount;
  static constexpr std::size_t kNoSelection = kClipCount + 1;
  std::size_t selected_ = kNoSelection;
  std::size_t sd_frames_ = 0;
  hmi::storage::WavStatus sd_status_ = hmi::storage::WavStatus::idle;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *list_title_ = nullptr;
  std::array<lv_obj_t *, kClipCount> clip_buttons_{};
  lv_obj_t *sd_button_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *status_ = nullptr;
  lv_obj_t *progress_ = nullptr;
  lv_obj_t *time_ = nullptr;
  lv_obj_t *primary_ = nullptr;
  lv_obj_t *stop_ = nullptr;
  lv_timer_t *timer_ = nullptr;
};

// WAV 화면이 사용하는 서비스와 위젯 참조만 보관한다.
static_assert(sizeof(WavSoundsPage) <= 304, "WAV page stores only widget handles and scalar state");

}  // namespace hmi::samples::suite
