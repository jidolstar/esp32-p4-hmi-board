#include "storage.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <new>
#include <string_view>
#include <unistd.h>

#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "internal/sdmmc_bus.hpp"

namespace hmi::boards::jc8012p4a1 {
namespace {
constexpr char kMountPath[] = "/sdcard";
constexpr char kLogTag[] = "sd";
constexpr std::size_t kPathCapacity = 256;

bool resolve_path(const char *path, char (&full)[kPathCapacity]) noexcept {
  if (!path) {
    return false;
  }
  std::string_view remainder(path);
  if (remainder.size() >= sizeof(full) - sizeof(kMountPath) ||
      remainder.find_first_of("\\:") != std::string_view::npos) {
    return false;
  }
  for (;;) {
    const auto slash = remainder.find('/');
    const auto component = remainder.substr(0, slash);
    // FAT 드라이버가 점이나 공백을 정규화하기 전에 상위 경로를 차단한다.
    if (component.empty() || component.back() == '.' || component.back() == ' ' ||
        component.front() == ' ') {
      return false;
    }
    if (slash == std::string_view::npos) {
      break;
    }
    remainder.remove_prefix(slash + 1);
  }
  std::snprintf(full, sizeof(full), "%s/%s", kMountPath, path);
  return true;
}
}  // namespace

struct Storage::Media {
  sdmmc_card_t *card = nullptr;
  sd_pwr_ctrl_handle_t power = nullptr;
};

Storage::~Storage() { end(); }

bool Storage::begin() noexcept {
  if (media_) {
    return true;
  }
  auto *media = new (std::nothrow) Media;
  if (!media) {
    return false;
  }
  // ESP-IDF 5.5.4 예제의 LDO 및 FAT 수명을 따른다. 제조사 BSP와 같이 LDO4,
  // 슬롯 0의 고정 GPIO39~44, 외부 풀업과 4비트를 사용한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/storage/sd_card/sdmmc/main/sd_card_example_main.c
  sd_pwr_ctrl_ldo_config_t power_config{};
  power_config.ldo_chan_id = 4;
  auto error = sd_pwr_ctrl_new_on_chip_ldo(&power_config, &media->power);
  if (error == ESP_OK) {
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.pwr_ctrl_handle = media->power;
    // FAT 마운트 실패와 해제는 deinit_p(slot)로 슬롯 0만 내린다.
    // C6 Hosted가 사용 중인 슬롯 1과 공유 컨트롤러를 유지한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat_sdmmc.c
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    esp_vfs_fat_sdmmc_mount_config_t config{};
    config.max_files = 5;
    config.disk_status_check_enable = true;
    const internal::SdmmcBusGuard bus;
    error = esp_vfs_fat_sdmmc_mount(kMountPath, &host, &slot, &config, &media->card);
  }
  if (error != ESP_OK) {
    ESP_LOGW(kLogTag, "mount failed: %s", esp_err_to_name(error));
    if (media->power) {
      sd_pwr_ctrl_del_on_chip_ldo(media->power);
    }
    delete media;
    return false;
  }
  media_ = media;
  return true;
}

bool Storage::end() noexcept {
  if (!media_) {
    return true;
  }
  const internal::SdmmcBusGuard bus;
  const auto unmounted = esp_vfs_fat_sdcard_unmount(kMountPath, media_->card);
  const auto powered_down = sd_pwr_ctrl_del_on_chip_ldo(media_->power);
  delete media_;
  media_ = nullptr;
  if (unmounted != ESP_OK || powered_down != ESP_OK) {
    ESP_LOGW(kLogTag, "release: unmount=%s power=%s",
             esp_err_to_name(unmounted), esp_err_to_name(powered_down));
    return false;
  }
  return true;
}

StorageStatus Storage::status() const noexcept {
  StorageStatus status{};
  if (ready() &&
      esp_vfs_fat_info(kMountPath, &status.total_bytes, &status.free_bytes) == ESP_OK) {
    status.mounted = true;
    return status;
  }
  return {};
}

CreateFileResult Storage::write_new_file(const char *path, const std::uint8_t *data,
                                         std::size_t size) noexcept {
  char full[kPathCapacity];
  if (!ready() || !data || !resolve_path(path, full)) {
    return CreateFileResult::failed;
  }
  // O_EXCL은 FatFs의 FA_CREATE_NEW에 해당한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat.c
  const int fd = open(full, O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0) {
    return errno == EEXIST ? CreateFileResult::exists : CreateFileResult::failed;
  }
  const auto written = write(fd, data, size);
  const bool synced = written >= 0 && static_cast<std::size_t>(written) == size &&
                      fsync(fd) == 0;
  const bool closed = close(fd) == 0;
  if (synced && closed) {
    return CreateFileResult::created;
  }
  // 이 호출이 배타적으로 생성한 파일만 정리한다.
  unlink(full);
  return CreateFileResult::failed;
}

bool Storage::read_file_at(const char *path, std::uint64_t offset, std::uint8_t *buffer,
                           std::size_t capacity, std::size_t &bytes_read) const noexcept {
  bytes_read = 0;
  char full[kPathCapacity];
  if (!ready() || !buffer || offset > std::numeric_limits<off_t>::max() ||
      !resolve_path(path, full)) {
    return false;
  }
  const int fd = open(full, O_RDONLY);
  if (fd < 0) {
    return false;
  }
  const auto count = lseek(fd, static_cast<off_t>(offset), SEEK_SET) < 0
                         ? -1 : read(fd, buffer, capacity);
  const bool closed = close(fd) == 0;
  if (count < 0 || !closed) {
    return false;
  }
  bytes_read = static_cast<std::size_t>(count);
  return true;
}

bool Storage::remove_file(const char *path) noexcept {
  char full[kPathCapacity];
  return ready() && resolve_path(path, full) && unlink(full) == 0;
}

}  // namespace hmi::boards::jc8012p4a1
