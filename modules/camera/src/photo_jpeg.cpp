#include "hmi/camera/photo_jpeg.hpp"

namespace hmi::camera {
namespace {

std::uint16_t read_be16(const std::uint8_t *data) noexcept {
  return static_cast<std::uint16_t>((data[0] << 8U) | data[1]);
}

constexpr std::uint32_t align_mcu(std::uint32_t size) noexcept {
  return (size + 15U) & ~15U;
}

}  // namespace

PhotoJpegLayout read_photo_jpeg(const std::uint8_t *data, std::size_t size) noexcept {
  if (!data || size < 4 || size > kPhotoJpegLimit || read_be16(data) != 0xffd8 ||
      read_be16(data + size - 2) != 0xffd9) return {};

  PhotoJpegLayout layout{};
  const auto eoi = size - 2;
  std::size_t cursor = 2;
  while (eoi - cursor >= 4 && data[cursor] == 0xff) {
    const auto marker = data[cursor + 1];
    const auto length = read_be16(data + cursor + 2);
    cursor += 2;
    if (length < 2 || length > eoi - cursor) return {};
    if (marker == 0xda) {
      return layout.width && length == 12 && data[cursor + 2] == 3 && cursor + length < eoi
                 ? layout : PhotoJpegLayout{};
    }
    if (marker == 0xc0) {
      if (layout.width || length != 17 || data[cursor + 2] != 8 || data[cursor + 7] != 3 ||
          data[cursor + 9] != 0x22 || data[cursor + 12] != 0x11 || data[cursor + 15] != 0x11) {
        return {};
      }
      const auto width = read_be16(data + cursor + 5);
      const auto height = read_be16(data + cursor + 3);
      if (!width || width > kPhotoWidthLimit || !height || height > kPhotoHeightLimit ||
          (static_cast<std::uint32_t>(width) * height) % 8U != 0) return {};
      const auto stride = align_mcu(width) * 2U;
      layout = {width, height, stride, stride * align_mcu(height)};
    } else if (marker != 0xc4 && marker != 0xdb && marker != 0xdd && marker != 0xfe &&
               (marker < 0xe0 || marker > 0xef)) {
      return {};
    }
    cursor += length;
  }
  return {};
}

}  // namespace hmi::camera
