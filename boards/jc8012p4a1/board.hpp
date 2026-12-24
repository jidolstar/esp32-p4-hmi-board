#pragma once

#include <memory>
#include <cstdint>
#include "hmi/audio/clip_playback_port.hpp"
#include "storage.hpp"

namespace hmi::time {
struct DateTimeValue;
enum class RtcStatus : std::uint8_t;
}

namespace hmi::boards::jc8012p4a1 {

class Camera;
enum class BacklightPowerMode : std::uint8_t { normal, dimmed, off };
enum class LightSleepResult : std::uint8_t { touch, not_ready, failed };

/**
 * LCD, 터치, LVGL 포트를 펌웨어 실행 동안 소유하는 보드 진입점이다.
 * 호스트는 같은 태스크에서 초기화하고 구동하며, 앱을 먼저 정리한다.
 */
class Board {
 public:
  Board();
  ~Board();
  Board(const Board &) = delete;
  Board &operator=(const Board &) = delete;

  bool begin();
  void tick();
  /** 같은 UI 태스크에서 LCD 갱신 완료를 비교할 프레임 번호를 반환한다. */
  [[nodiscard]] std::uint32_t display_frame_sequence() const noexcept;
  /** 기준 번호를 읽은 뒤 제출한 프레임이 LCD 갱신 경계를 지났는지 확인한다. */
  [[nodiscard]] bool display_frame_confirmed_after(std::uint32_t baseline) noexcept;
  /** Board 시작 뒤 사용할 수 있다. 보드가 카메라와 공유 버스의 수명을 관리한다. */
  [[nodiscard]] Camera *camera() noexcept;
  bool set_backlight_level(std::uint8_t level);
  bool set_backlight_power_mode(BacklightPowerMode mode);
  /** UI 태스크에서만 호출한다. 활성 하드웨어 작업 중 절전을 보류한다. */
  [[nodiscard]] bool light_sleep_ready() const noexcept;
  LightSleepResult light_sleep_until_touch() noexcept;
  bool set_output_volume(std::uint8_t level);
  bool play_audio_preview(hmi::audio::PreviewClip clip);
  bool stop_audio_preview();
  /** 재생 중인 정적 PCM의 전송을 일시정지하고 같은 클립을 이어 재생한다. */
  bool play_audio_stream(hmi::audio::PcmStream stream);
  bool pause_audio_clip();
  bool resume_audio_clip();
  [[nodiscard]] hmi::audio::ClipPlaybackSnapshot audio_clip_snapshot() const noexcept;
  /** 보드 시작 후 같은 태스크에서 RTC의 로컬 시각을 읽거나 기록한다. */
  hmi::time::RtcStatus read_rtc(hmi::time::DateTimeValue &value) noexcept;
  hmi::time::RtcStatus write_rtc(const hmi::time::DateTimeValue &value) noexcept;
  /** 저장소 작업 태스크가 보드 시작 후 TF 마운트와 해제를 직렬로 호출한다. */
  bool begin_storage() noexcept;
  bool end_storage() noexcept;
  [[nodiscard]] bool storage_ready() const noexcept { return storage_.ready(); }
  /** Board가 보유한 파일 서비스다. 파일 접근을 마친 뒤 마운트를 해제한다. */
  Storage &storage() noexcept { return storage_; }
  /** SD의 USB 노출과 회수는 마운트 작업과 같은 태스크에서 호출한다. */
  StorageUsbStart expose_storage_usb() noexcept;
  StorageUsbRelease reclaim_storage_usb() noexcept;
  [[nodiscard]] StorageUsbStatus storage_usb_status() const noexcept;

 private:
  struct Runtime;
  std::unique_ptr<Runtime> runtime_;
  Storage storage_;
};

}  // namespace hmi::boards::jc8012p4a1
