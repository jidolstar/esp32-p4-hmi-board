#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace hmi::boards::jc8012p4a1::internal {

// 입력 영역은 가로 좌표계의 연속 RGB565 픽셀이다. 타일 안에서 전치해 PSRAM에서는
// 입력과 출력 모두 연속 픽셀에 접근한다. 출력은 패널 영역의 왼쪽 위부터 쓴다.
inline void rotate_rgb565_to_panel(std::uint16_t* destination, const void* pixels,
                                  int width, int height, int panel_stride) {
  constexpr int kTileSize = 16;
  const auto* source = static_cast<const std::uint8_t*>(pixels);
  std::uint16_t tile[kTileSize][kTileSize];
  for (int top = 0; top < height; top += kTileSize) {
    const int rows = std::min(kTileSize, height - top);
    const int left = height - top - rows;
    for (int column = 0; column < width; column += kTileSize) {
      const int columns = std::min(kTileSize, width - column);
      for (int row = 0; row < rows; ++row) {
        const auto* line = source + ((top + row) * width + column) * sizeof(std::uint16_t);
        for (int x = 0; x < columns; ++x) {
          std::memcpy(&tile[x][rows - 1 - row], line + x * sizeof(std::uint16_t),
                      sizeof(std::uint16_t));
        }
      }
      for (int x = 0; x < columns; ++x) {
        std::memcpy(destination + (column + x) * panel_stride + left, tile[x],
                    rows * sizeof(std::uint16_t));
      }
    }
  }
}

}  // namespace hmi::boards::jc8012p4a1::internal
