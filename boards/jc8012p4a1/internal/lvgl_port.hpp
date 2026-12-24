#pragma once

#include <cstdint>
#include <lvgl.h>

#include "drag_refresh_pacer.hpp"
#include "geometry.hpp"
#if HMI_LCD_SCROLL_REUSE
#include "scroll_reuse_geometry.hpp"
#endif

namespace hmi::boards::jc8012p4a1::internal {

class MipiDsiDisplay;
class TouchController;

/** LCD와 터치를 빌려 LVGL 드라이버에 연결하고 draw buffer와 tick을 관리한다. */
class LvglPort {
 public:
  LvglPort(MipiDsiDisplay &display, TouchController &touch);
  LvglPort(const LvglPort &) = delete;
  LvglPort &operator=(const LvglPort &) = delete;
  ~LvglPort();

  bool begin();
  void tick();
  [[nodiscard]] std::uint32_t display_frame_sequence() const noexcept { return display_frame_sequence_; }
  [[nodiscard]] bool display_frame_confirmed_after(std::uint32_t baseline) noexcept;
  /** DSI 복귀 뒤 이전 드래그 상태를 버리고 화면 전체를 다시 제출한다. */
  void resume_after_sleep(bool touch_wake);

 private:
  static void flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels);
  static void wait_for_flush(lv_disp_drv_t *driver);
  void finish_rotation();
  static void read_pointer(lv_indev_drv_t *driver, lv_indev_data_t *data);
  static void refresh_display(lv_timer_t *timer);
  static void begin_frame(lv_disp_drv_t *driver);
#if HMI_LCD_SCROLL_REUSE || HMI_LCD_SCROLL_PROBE
  enum class ReuseReason : std::uint8_t {
    kDisabled,
    kDirectRefresh,
    kNoActiveScroll,
    kNotOptedIn,
    kNoPreviousFrame,
    kOtherDamage,
    kLayoutPending,
    kOverlay,
    kViewportChanged,
    kViewportDamage,
    kPreviousDamageOutside,
    kStyle,
    kScrollbar,
    kNoVerticalMotion,
    kDeltaLimit,
    kNoOverlap,
    kApplied,
  };
  struct ReuseDecision {
#if HMI_LCD_SCROLL_REUSE
    ReuseReason reason = ReuseReason::kDirectRefresh;
#else
    ReuseReason reason = ReuseReason::kDisabled;
#endif
    std::int32_t delta_y = 0;
    bool delta_valid = false;
  };
#endif
#if HMI_LCD_SCROLL_REUSE
  static void record_invalidation(lv_disp_drv_t *driver, lv_area_t *area);
  ReuseDecision prepare_scroll_reuse(lv_disp_t &display, lv_obj_t *view);
  void remember_scroll_frame(lv_obj_t *view);

  // 같은 드래그에서 실제 제출된 스크롤 위치와 이후 LVGL 무효화 기록이다.
  struct ScrollFrame {
    const lv_obj_t *view = nullptr;
    lv_area_t bounds{};
    std::uint32_t sequence = 0;
    lv_coord_t scroll_y = 0;
  } previous_scroll_{};
  ScrollReusePlan reuse_plan_{};
  lv_area_t invalidated_bounds_{};
  std::uint32_t invalidations_ = 0;
  bool uniform_invalidations_ = true;
#endif
#if HMI_LCD_SCROLL_PROBE
  struct DrawTiming {
    std::uint64_t rect_us = 0;
    std::uint64_t glyph_us = 0;
    std::uint64_t graphics_us = 0;
  };

  template <auto Callback, auto Bucket, typename... Args>
  static void time_draw(lv_draw_ctx_t *ctx, Args... args);
  void install_draw_probe();
  static void finish_frame(lv_disp_drv_t *driver, std::uint32_t, std::uint32_t pixels);
  void sample_gesture(bool pressed, Point previous);
  void check_reversal_motion();
  void report_gesture();
  static const char *reuse_reason_name(ReuseReason reason);

  // 최대 터치→제출 지연을 만든 한 프레임의 값만 보관해 손을 뗀 뒤 일괄 출력한다.
  struct SlowFrameTiming {
    std::uint32_t index = 0;
    std::uint32_t touch_to_submit_us = 0;
    std::uint32_t touch_to_draw_us = 0;
    std::uint32_t prepare_us = 0;
    std::uint32_t draw_us = 0;
    std::uint32_t wait_us = 0;
    std::uint32_t copy_us = 0;
    std::uint32_t scroll_copy_us = 0;
    std::uint32_t rotate_us = 0;
    std::uint32_t rotation_wait_us = 0;
    std::uint32_t present_us = 0;
    std::uint32_t defers = 0;
    std::uint32_t pixels = 0;
    ReuseDecision reuse{};
    bool reused = false;
    bool reversal = false;
  };

  // LVGL 순회에서만 갱신한다. 한 번의 드래그에 대해 합계와 가장 긴 입력 간격을 기록한다.
  struct GestureTiming {
    std::int64_t started_us = 0;
    std::int64_t last_touch_us = 0;
    std::uint64_t pixels = 0;
    std::uint64_t render_us = 0;
    std::uint64_t wait_us = 0;
    std::uint64_t copy_us = 0;
    std::uint64_t scroll_copy_us = 0;
    std::uint64_t reuse_draw_us = 0;
    std::uint64_t rotate_us = 0;
    std::uint64_t present_us = 0;
    std::uint64_t touch_read_us = 0;
    std::uint64_t touch_to_draw_us = 0;
    std::uint64_t touch_to_submit_us = 0;
    DrawTiming draw{};
    std::uint64_t prepare_us = 0;
    std::uint64_t other_draw_us = 0;
    std::uint64_t reversal_to_draw_us = 0;
    std::uint64_t reversal_to_submit_us = 0;
    std::uint32_t frames = 0;
    std::uint32_t moves = 0;
    std::uint32_t max_touch_gap_us = 0;
    std::uint32_t ppa_ops = 0;
    std::uint32_t async_ops = 0;
    std::uint32_t copies_skipped = 0;
    std::uint32_t touch_reads = 0;
    std::uint32_t motion_frames = 0;
    std::uint32_t refresh_defers = 0;
    std::uint32_t pieces = 0;
    std::uint32_t reuse_frames = 0;
    std::uint32_t reversals = 0;
    std::uint32_t reversal_frames = 0;
    std::uint32_t reuse_reversal_frames = 0;
    std::uint32_t max_reversal_to_submit_us = 0;
    SlowFrameTiming slowest{};
    bool ended = false;
  } gesture_{};
  lv_draw_ctx_t original_draw_{};
  ReuseDecision frame_reuse_{};
  DrawTiming frame_draw_{};
  std::int64_t refresh_started_us_ = 0;
  std::int64_t prepare_us_ = 0;
  std::int64_t frame_started_us_ = 0;
  std::int64_t frame_submitted_us_ = 0;
  std::int64_t motion_read_started_us_ = 0;
  std::int64_t reversal_read_started_us_ = 0;
  lv_obj_t *reversal_scroll_obj_ = nullptr;
  lv_coord_t reversal_scroll_offset_ = 0;
  lv_dir_t reversal_axis_ = LV_DIR_NONE;
  std::uint32_t frame_pieces_ = 0;
  std::uint32_t refresh_defers_since_frame_ = 0;
  std::uint32_t present_us_ = 0;
  bool measure_draw_ = false;
#endif

  MipiDsiDisplay &display_;
  TouchController &touch_;
  lv_color_t *pixels_ = nullptr;
  lv_color_t *alternate_pixels_ = nullptr;
  lv_disp_draw_buf_t buffer_{};
  lv_disp_drv_t display_driver_{};
  lv_indev_drv_t pointer_driver_{};
  lv_disp_t *lv_display_ = nullptr;
  lv_timer_t *refresh_timer_ = nullptr;
  lv_indev_t *lv_pointer_ = nullptr;
  std::uint32_t previous_ms_ = 0;
  Point last_point_{};
  DragRefreshPacer drag_refresh_{};
  bool last_pressed_ = false;
  bool frame_failed_ = false;
#if HMI_LCD_CACHE_SAFE
  std::int64_t rotation_started_us_ = 0;
#endif
  std::uint32_t display_frame_sequence_ = 0;
};

}  // namespace hmi::boards::jc8012p4a1::internal
