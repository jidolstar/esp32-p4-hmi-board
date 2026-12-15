#pragma once

#include <cstddef>
#include <cstdint>

namespace hmi::camera {

inline constexpr std::uint16_t kPhotoWidthLimit = 1288;
inline constexpr std::uint16_t kPhotoHeightLimit = 728;
inline constexpr std::size_t kPhotoJpegLimit = 1024U * 1024U;

/** JPEG 하드웨어에 전달할 표시 크기와 MCU 경계까지 포함한 버퍼 크기다. */
struct PhotoJpegLayout {
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride_bytes = 0;
  std::uint32_t decoded_bytes = 0;
};

/** 갤러리가 저장하는 baseline 4:2:0 JPEG의 크기와 표본 형식을 먼저 확인한다. */
[[nodiscard]] PhotoJpegLayout read_photo_jpeg(const std::uint8_t *data, std::size_t size) noexcept;

}  // namespace hmi::camera
