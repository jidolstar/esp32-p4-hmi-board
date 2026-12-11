#pragma once

#include <cstdint>

namespace hmi::boards::jc8012p4a1::internal {

/** 드래그 중 같은 방향의 갱신을 합치고, 방향이 바뀌면 바로 그리도록 한다. */
class DragRefreshPacer {
 public:
  static constexpr std::uint32_t kFrameIntervalMs = 84;

  void reset() noexcept {
    has_drag_frame_ = false;
    direction_ = 0;
    urgent_ = false;
  }

  // 이번 샘플에서 방향이 바뀌었는지 반환해 같은 기준으로 계측할 수 있게 한다.
  bool note_motion(int delta) noexcept {
    // 1픽셀만 움직인 샘플의 역방향은 센서 흔들림과 구별하기 어렵다.
    if (delta >= -1 && delta <= 1) {
      return false;
    }
    const auto direction = static_cast<std::int8_t>(delta > 0 ? 1 : -1);
    const bool reversed = direction_ != 0 && direction_ != direction;
    urgent_ = urgent_ || reversed;
    direction_ = direction;
    return reversed;
  }

  /** 0을 반환하면 현재 갱신을 허용한다. 변경 영역이 있을 때만 프레임 시각을 기록한다. */
  [[nodiscard]] std::uint32_t delay_ms(std::uint32_t now, bool dragging, bool dirty) noexcept {
    if (!dragging) {
      has_drag_frame_ = false;
      urgent_ = false;
      return 0;
    }
    if (!dirty) {
      return 0;
    }

    const std::uint32_t elapsed = now - last_frame_ms_;
    if (has_drag_frame_ && !urgent_ && elapsed < kFrameIntervalMs) {
      return kFrameIntervalMs - elapsed;
    }
    last_frame_ms_ = now;
    has_drag_frame_ = true;
    urgent_ = false;
    return 0;
  }

 private:
  std::uint32_t last_frame_ms_ = 0;
  std::int8_t direction_ = 0;
  bool has_drag_frame_ = false;
  bool urgent_ = false;
};

}  // namespace hmi::boards::jc8012p4a1::internal
