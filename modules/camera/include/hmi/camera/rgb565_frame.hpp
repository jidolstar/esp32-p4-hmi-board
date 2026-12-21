#pragma once

#include <algorithm>

#include "hmi/camera/camera_frame_lease.hpp"

namespace hmi::camera {

/** stride와 마지막 줄의 끝이 대여한 버퍼 범위에 있는지 확인한다. */
[[nodiscard]] inline bool valid_rgb565(const CameraFrameView& frame) noexcept {
  const std::size_t row_bytes = frame.width * 2U;
  return frame.pixels && frame.width && frame.height &&
      frame.stride_bytes >= row_bytes && frame.bytes >= row_bytes &&
      frame.height - 1U <= (frame.bytes - row_bytes) / frame.stride_bytes;
}

/** 프레임 중앙 정사각형을 RGB565 LE 출력으로 복사한다. 호출자가 side² 픽셀을 할당한다. */
[[nodiscard]] inline bool copy_centered_rgb565(const CameraFrameView& frame, std::uint8_t* output,
                                               unsigned side) noexcept {
  if (!output || !side || !valid_rgb565(frame)) return false;
  const unsigned span = std::min(frame.width, frame.height);
  const unsigned top = (frame.height - span) / 2U;
  const unsigned left = (frame.width - span) / 2U;
  for (unsigned y = 0; y < side; ++y) {
    const auto* row = frame.pixels + (top + y * span / side) * frame.stride_bytes;
    for (unsigned x = 0; x < side; ++x) {
      const auto* source = row + 2U * (left + x * span / side);
      *output++ = source[0];
      *output++ = source[1];
    }
  }
  return true;
}

}  // namespace hmi::camera
