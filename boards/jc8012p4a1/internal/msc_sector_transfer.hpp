#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>

namespace hmi::boards::jc8012p4a1::internal {

inline constexpr std::uint32_t kMscSectorSize = 512;

/** 7인치의 섹터 변환에 카드 끝 검사를 추가한다. scratch는 호출자가 가진 DMA 버퍼다. */
template <typename ReadSector, typename WriteSector>
std::int32_t transfer_msc_sectors(bool writing, std::uint32_t lba, std::uint32_t offset,
                                 void *buffer, std::uint32_t size, std::uint32_t sectors,
                                 std::uint8_t *scratch, ReadSector read, WriteSector write) {
  if (size == 0) {
    return 0;
  }
  const auto first = static_cast<std::uint64_t>(lba) * kMscSectorSize + offset;
  if (!buffer || !scratch || size > std::numeric_limits<std::int32_t>::max() ||
      first + size > static_cast<std::uint64_t>(sectors) * kMscSectorSize) {
    return -1;
  }
  auto *bytes = static_cast<std::uint8_t *>(buffer);
  for (std::uint32_t done = 0; done < size;) {
    const auto position = first + done;
    const auto sector = static_cast<std::uint32_t>(position / kMscSectorSize);
    const auto within = static_cast<std::uint32_t>(position % kMscSectorSize);
    const auto chunk = std::min(kMscSectorSize - within, size - done);
    if ((!writing || chunk != kMscSectorSize) && !read(scratch, sector)) {
      return -1;
    }
    if (writing) {
      std::memcpy(scratch + within, bytes + done, chunk);
      if (!write(scratch, sector)) {
        return -1;
      }
    } else {
      std::memcpy(bytes + done, scratch + within, chunk);
    }
    done += chunk;
  }
  return static_cast<std::int32_t>(size);
}

}  // namespace hmi::boards::jc8012p4a1::internal
