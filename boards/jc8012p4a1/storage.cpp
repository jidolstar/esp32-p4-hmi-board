#include "storage.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <new>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "internal/sdmmc_bus.hpp"
#if HMI_SD_WIFI_PROBE
#include <Arduino.h>
#include "diagnostics/sd_wifi/probe.hpp"
#endif
#if HMI_PROFILE_HAS_STORAGE
#include "internal/usb_msc_driver.hpp"
#endif

namespace hmi::boards::jc8012p4a1 {
namespace {
constexpr char kMountPath[] = "/sdcard";
constexpr char kLogTag[] = "sd";
constexpr std::size_t kPathCapacity = 256;

esp_err_t enable_card_power(sd_pwr_ctrl_handle_t &power) {
  sd_pwr_ctrl_ldo_config_t config{};
  config.ldo_chan_id = 4;
  return sd_pwr_ctrl_new_on_chip_ldo(&config, &power);
}

sdmmc_host_t card_host(sd_pwr_ctrl_handle_t power) {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_0;
  host.pwr_ctrl_handle = power;
#if HMI_SD_WIFI_PROBE
  if (hmi::diagnostics::sd_wifi::card_options.tracing) {
    host.max_freq_khz = hmi::diagnostics::sd_wifi::card_options.max_khz;
    if (hmi::diagnostics::sd_wifi::card_options.width == 1) {
      host.flags &= ~(SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_4BIT);
    }
  }
#endif
  return host;
}

sdmmc_slot_config_t card_slot() {
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = 4;
#if HMI_SD_WIFI_PROBE
  if (hmi::diagnostics::sd_wifi::card_options.tracing) {
    slot.width = hmi::diagnostics::sd_wifi::card_options.width;
  }
#endif
  return slot;
}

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
  card_not_detected_ = false;
  if (media_) {
    return ready();
  }
  auto *media = new (std::nothrow) Media;
  if (!media) {
    return false;
  }
  // ESP-IDF 5.5.4 예제의 LDO 및 FAT 수명을 따른다. 제조사 BSP와 같이 LDO4,
  // 슬롯 0의 고정 GPIO39~44, 외부 풀업과 4비트를 사용한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/examples/storage/sd_card/sdmmc/main/sd_card_example_main.c
  auto error = enable_card_power(media->power);
  if (error == ESP_OK) {
    const auto host = card_host(media->power);
    // FAT 마운트 실패와 해제는 deinit_p(slot)로 슬롯 0만 내린다.
    // C6 Hosted가 사용 중인 슬롯 1과 공유 컨트롤러를 유지한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat_sdmmc.c
    const auto slot = card_slot();
    esp_vfs_fat_sdmmc_mount_config_t config{};
    config.max_files = 5;
    config.disk_status_check_enable = true;
    const internal::SdmmcBusGuard bus;
    error = esp_vfs_fat_sdmmc_mount(kMountPath, &host, &slot, &config, &media->card);
    // 슬롯에 감지 핀이 없어 카드 초기화 시간 초과를 미감지로 표시한다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat_sdmmc.c
    card_not_detected_ = error == ESP_ERR_TIMEOUT;
  }
#if HMI_SD_WIFI_PROBE
  if (hmi::diagnostics::sd_wifi::card_options.tracing) {
    Serial.printf("[sd-probe] mount=%s real_khz=%d\n", esp_err_to_name(error),
                  error == ESP_OK ? media->card->real_freq_khz : 0);
  }
#endif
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
  if (raw_) {
    return false;
  }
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

#if HMI_PROFILE_HAS_STORAGE
StorageUsbStart Storage::expose_usb() noexcept {
  if (raw_) {
    return StorageUsbStart::ready;
  }
  if (!end()) {
    return StorageUsbStart::card_failed;
  }
  auto *media = new (std::nothrow) Media;
  auto *card = new (std::nothrow) sdmmc_card_t{};
  if (!media || !card) {
    delete media;
    delete card;
    return StorageUsbStart::card_failed;
  }
  auto error = enable_card_power(media->power);
  if (error == ESP_OK) {
    const auto host = card_host(media->power);
    const auto slot = card_slot();
    const internal::SdmmcBusGuard bus;
    // ESP-IDF FAT 마운트와 같은 host → slot → card 순서를 사용하며 VFS는 등록하지 않는다.
    // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat_sdmmc.c
    error = host.init();
    if (error == ESP_OK) {
      error = sdmmc_host_init_slot(host.slot, &slot);
      if (error == ESP_OK) {
        error = sdmmc_card_init(&host, card);
      }
      if (error != ESP_OK) {
        host.deinit_p(host.slot);
      }
    }
  }
  if (error != ESP_OK) {
    if (media->power) {
      sd_pwr_ctrl_del_on_chip_ldo(media->power);
    }
    delete media;
    delete card;
    ESP_LOGW(kLogTag, "raw open failed: %s", esp_err_to_name(error));
    return StorageUsbStart::card_failed;
  }
  media->card = card;
  media_ = media;
  raw_ = true;
  if (!internal::start_usb_msc(*card)) {
    reclaim_usb();
    return StorageUsbStart::usb_failed;
  }
  return StorageUsbStart::ready;
}

StorageUsbRelease Storage::reclaim_usb() noexcept {
  if (!raw_) {
    return StorageUsbRelease::released;
  }
  switch (internal::stop_usb_msc()) {
    case internal::UsbMscStop::host_busy: return StorageUsbRelease::host_busy;
    case internal::UsbMscStop::draining: return StorageUsbRelease::draining;
    case internal::UsbMscStop::released: break;
  }
  const internal::SdmmcBusGuard bus;
  const auto slot_result = sdmmc_host_deinit_slot(SDMMC_HOST_SLOT_0);
  const auto power_result = sd_pwr_ctrl_del_on_chip_ldo(media_->power);
  delete media_->card;
  delete media_;
  media_ = nullptr;
  raw_ = false;
  return slot_result == ESP_OK && power_result == ESP_OK ? StorageUsbRelease::released
                                                        : StorageUsbRelease::release_failed;
}

StorageUsbStatus Storage::usb_status() const noexcept {
  if (!raw_) return {};
  const auto usb = internal::usb_msc_status();
  return {true, usb.can_release, usb.io_failed, usb.host_detected};
}
#else
StorageUsbStart Storage::expose_usb() noexcept { return StorageUsbStart::usb_failed; }
StorageUsbRelease Storage::reclaim_usb() noexcept { return StorageUsbRelease::released; }
StorageUsbStatus Storage::usb_status() const noexcept { return {}; }
#endif

StorageStatus Storage::read_capacity() const noexcept {
  StorageStatus status{};
  if (ready() &&
      esp_vfs_fat_info(kMountPath, &status.total_bytes, &status.free_bytes) == ESP_OK) {
    status.mounted = true;
    return status;
  }
  return {};
}

StorageStatus Storage::check_capacity() noexcept {
#if HMI_SD_WIFI_PROBE
  using namespace hmi::diagnostics::sd_wifi;
  if (card_options.tracing) {
    if (card_options.guard_capacity) {
      const internal::BoundedSdmmcSession session;
      return read_capacity();
    }
    return read_capacity();
  }
#endif
  auto status = read_capacity();
  if (status.mounted || !ready()) {
    return status;
  }
  // 첫 읽기가 전송 중에 실패하면 마운트를 다시 열어 카드 상태를 초기화한다.
  std::printf("[sd] capacity read failed; remounting once\n");
  if (!end() || !begin()) {
    std::printf("[sd] capacity remount failed\n");
    return {};
  }
  bool timed_out;
  {
    const internal::BoundedSdmmcSession session;
    status = read_capacity();
    timed_out = session.timed_out();
  }
  if (!timed_out || status.mounted) {
    std::printf("[sd] guarded capacity retry: %s\n", status.mounted ? "ok" : "failed");
    return status;
  }
  // 전체 FAT 스캔이 필요한 카드에서는 슬롯 1을 더 오래 막지 않고 조회한다.
  status = read_capacity();
  std::printf("[sd] capacity retry after releasing bus lock: %s\n",
              status.mounted ? "ok" : "failed");
  return status;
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

std::FILE *Storage::open_read_file(const char *path) const noexcept {
  char full[kPathCapacity];
  return ready() && resolve_path(path, full) ? std::fopen(full, "rb") : nullptr;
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

FileVisitResult Storage::visit_regular_files(const char *path, void *context,
                                           FileVisitor visitor) const noexcept {
  char full[kPathCapacity];
  if (!ready() || !visitor || !resolve_path(path, full)) return FileVisitResult::failed;
  auto *directory = opendir(full);
  if (!directory) return errno == ENOENT ? FileVisitResult::missing : FileVisitResult::failed;
  const auto prefix_length = std::strlen(full);
  FileVisitResult result = FileVisitResult::success;
  for (;;) {
    errno = 0;
    const auto *entry = readdir(directory);
    if (!entry) {
      if (errno != 0) result = FileVisitResult::failed;
      break;
    }
    if (entry->d_type == DT_DIR) continue;
    const auto length = std::strlen(entry->d_name);
    if (prefix_length + 1 + length >= sizeof(full)) continue;
    full[prefix_length] = '/';
    std::memcpy(full + prefix_length + 1, entry->d_name, length + 1);
    struct stat info{};
    if (stat(full, &info) != 0) {
      result = FileVisitResult::failed;
      break;
    }
    if (S_ISREG(info.st_mode) && info.st_size >= 0) {
      visitor(context, entry->d_name, static_cast<std::uint64_t>(info.st_size));
    }
  }
  return closedir(directory) == 0 ? result : FileVisitResult::failed;
}

bool Storage::make_directory(const char *path) noexcept {
  char full[kPathCapacity];
  if (!ready() || !resolve_path(path, full)) return false;
  if (mkdir(full, 0755) == 0) return true;
  struct stat info{};
  return errno == EEXIST && stat(full, &info) == 0 && S_ISDIR(info.st_mode);
}

bool Storage::file_size(const char *path, std::uint64_t &size) const noexcept {
  char full[kPathCapacity];
  struct stat info{};
  if (!ready() || !resolve_path(path, full) || stat(full, &info) != 0 ||
      !S_ISREG(info.st_mode) || info.st_size < 0) return false;
  size = static_cast<std::uint64_t>(info.st_size);
  return true;
}

bool Storage::remove_regular_file(const char *path) noexcept {
  std::uint64_t size = 0;
  return file_size(path, size) && remove_file(path);
}

bool Storage::rename_new_file(const char *from, const char *to) noexcept {
  char source[kPathCapacity];
  char target[kPathCapacity];
  std::uint64_t size = 0;
  struct stat existing{};
  return file_size(from, size) && resolve_path(from, source) && resolve_path(to, target) &&
         stat(target, &existing) != 0 && errno == ENOENT && rename(source, target) == 0;
}

std::uint64_t Storage::media_id() const noexcept {
  if (!ready()) return 0;
  return (static_cast<std::uint64_t>(media_->card->cid.serial) << 32) |
         static_cast<std::uint32_t>(media_->card->csd.capacity);
}

}  // namespace hmi::boards::jc8012p4a1
