#include "../internal/msc_sector_transfer.hpp"

#include <array>
#include <cassert>

int main() {
  using namespace hmi::boards::jc8012p4a1::internal;
  std::array<std::array<std::uint8_t, kMscSectorSize>, 2> media{};
  std::array<std::uint8_t, kMscSectorSize> scratch{};
  media[0].fill(0x11);
  media[1].fill(0x22);
  const auto read = [&](std::uint8_t *sector, std::uint32_t lba) {
    std::memcpy(sector, media.at(lba).data(), kMscSectorSize);
    return true;
  };
  const auto write = [&](const std::uint8_t *sector, std::uint32_t lba) {
    std::memcpy(media.at(lba).data(), sector, kMscSectorSize);
    return true;
  };
  std::array<std::uint8_t, 4> payload{3, 4, 5, 6};
  assert(transfer_msc_sectors(true, 0, 510, payload.data(), payload.size(), 2,
                              scratch.data(), read, write) == 4);
  assert(media[0][509] == 0x11 && media[0][510] == 3);
  assert(media[1][1] == 6 && media[1][2] == 0x22);
  std::array<std::uint8_t, 4> readback{};
  assert(transfer_msc_sectors(false, 0, 510, readback.data(), readback.size(), 2,
                              scratch.data(), read, write) == 4);
  assert(readback == payload);
  const auto before = media;
  assert(transfer_msc_sectors(true, 1, 510, payload.data(), payload.size(), 2,
                              scratch.data(), read, write) == -1);
  assert(transfer_msc_sectors(true, UINT32_MAX, UINT32_MAX, payload.data(), payload.size(),
                              2, scratch.data(), read, write) == -1);
  assert(media == before);
}
