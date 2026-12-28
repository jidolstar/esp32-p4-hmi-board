#include "internal/sd_storage.hpp"

#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_vfs_fat.h>

#include <cstdio>
#include <cstring>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.hpp"
#include "internal/storage_capacity_retry.hpp"
#include "log.hpp"

namespace hmi::boards::jc1060p470c::internal {
namespace {

constexpr std::uint8_t kMaxOpenFiles = 5U;
thread_local esp_err_t mount_error = ESP_FAIL;
constexpr std::uint32_t kMountRetryDelayMs = 80U;
constexpr std::uint32_t kMountFrequenciesKhz[] = {
    SDMMC_FREQ_DEFAULT,
    20U * 1000U,
    10U * 1000U,
    4U * 1000U,
};  // 카드 초기 응답이 불안정하면 clock을 낮춰 호환성을 우선한다.

}  // namespace

// Arduino SD_MMC.begin()이 bool로 반환하기 전의 ESP-IDF 오류를 같은 태스크에서 읽는다.
// 기존 Arduino의 마운트, raw USB 접근, LDO 정리 흐름은 그대로 사용한다.
// https://github.com/espressif/arduino-esp32/blob/3.3.9/libraries/SD_MMC/src/SD_MMC.cpp
extern "C" esp_err_t __real_esp_vfs_fat_sdmmc_mount(
    const char*, const sdmmc_host_t*, const void*, const esp_vfs_fat_sdmmc_mount_config_t*, sdmmc_card_t**);
extern "C" esp_err_t __wrap_esp_vfs_fat_sdmmc_mount(
    const char* path, const sdmmc_host_t* host, const void* slot,
    const esp_vfs_fat_sdmmc_mount_config_t* config, sdmmc_card_t** card) {
  mount_error = __real_esp_vfs_fat_sdmmc_mount(path, host, slot, config, card);
  return mount_error;
}

SdStorage::~SdStorage() { end(); }

bool SdStorage::begin() {
  if (ready()) return true;
  if (!access_.try_begin_raw_access()) return false;
  const bool mounted = mount();
  end_raw_access();
  return mounted;
}

bool SdStorage::mount() {
  card_not_detected_.store(false, std::memory_order_relaxed);
  if (!SD_MMC.setPins(config::kSdClock, config::kSdCommand, config::kSdData0,
                      config::kSdData1, config::kSdData2, config::kSdData3)) {
    HMI_LOG_ERROR("[storage] SDMMC pin setup failed\r\n");
    return false;
  }

  bool no_response = true;
  for (const std::uint32_t frequency_khz : kMountFrequenciesKhz) {
    HMI_LOG_INFO("[storage] SDMMC mount try freq=%ukHz\r\n",
                 static_cast<unsigned>(frequency_khz));
    mount_error = ESP_FAIL;
    if (!SD_MMC.begin(config::kSdMountPath, false, false, frequency_khz,
                      kMaxOpenFiles)) {
      no_response = no_response && mount_error == ESP_ERR_TIMEOUT;
      SD_MMC.end();
      delay(kMountRetryDelayMs);
      continue;
    }
    if (SD_MMC.cardType() == CARD_NONE) {
      HMI_LOG_INFO("[storage] no SD card freq=%ukHz\r\n",
                   static_cast<unsigned>(frequency_khz));
      SD_MMC.end();
      delay(kMountRetryDelayMs);
      continue;
    }

    if (!read_capacity(false)) {
      no_response = false;
      SD_MMC.end();
      delay(kMountRetryDelayMs);
      continue;
    }
    mounted_.store(true, std::memory_order_release);
    generation_.fetch_add(1U, std::memory_order_acq_rel);
    HMI_LOG_INFO("[storage] SD ready bytes=%llu freq=%ukHz\r\n",
                 static_cast<unsigned long long>(total_bytes_),
                 static_cast<unsigned>(frequency_khz));
    return true;
  }

  card_not_detected_.store(no_response, std::memory_order_relaxed);
  HMI_LOG_ERROR("[storage] SDMMC mount failed at all frequencies\r\n");
  return false;
}

void SdStorage::end() noexcept {
  unmount();
  end_raw_access();
}

void SdStorage::unmount() noexcept {
  if (mounted_.exchange(false, std::memory_order_acq_rel)) {
    SD_MMC.end();
    generation_.fetch_add(1U, std::memory_order_acq_rel);
  }
  portENTER_CRITICAL(&capacity_mux_);
  total_bytes_ = 0U;
  last_free_bytes_ = 0U;
  portEXIT_CRITICAL(&capacity_mux_);
}

bool SdStorage::remount_after_raw() noexcept {
  unmount();
  const bool mounted = mount();
  end_raw_access();
  return mounted;
}

bool SdStorage::read_capacity(bool verify_media) noexcept {
  // FAT의 용량 캐시만으로는 빠진 카드를 발견하지 못할 수 있어 실제 섹터도 읽는다.
  alignas(4) std::uint8_t boot_sector[512];
  if (SD_MMC.sectorSize() != sizeof(boot_sector) || !SD_MMC.readRAW(boot_sector, 0U)) return false;
  std::uint32_t signature = 2166136261U;
  for (const auto value : boot_sector) signature = (signature ^ value) * 16777619U;
  if (verify_media && signature != boot_sector_signature_) return false;

  // ESP-IDF FAT VFS의 결과 코드로 오류와 여유 공간 0을 구별한다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/fatfs/vfs/vfs_fat.c
  std::uint64_t total = 0;
  std::uint64_t free = 0;
  if (esp_vfs_fat_info(config::kSdMountPath, &total, &free) != ESP_OK ||
      total == 0 || free > total) return false;
  boot_sector_signature_ = signature;
  portENTER_CRITICAL(&capacity_mux_);
  total_bytes_ = total;
  last_free_bytes_ = free;
  portEXIT_CRITICAL(&capacity_mux_);
  return true;
}

StorageStatus SdStorage::check_capacity() noexcept {
  // 같은 예약이 USB 공유와 파일·스트림의 lease를 막는다. 재마운트가 끝날 때까지 유지한다.
  if (!ready() || !access_.try_begin_raw_access()) return {};
  const bool checked = read_capacity_with_retry(
      [this] { return read_capacity(true); },
      [this] {
        HMI_LOG_INFO("[storage] capacity check failed; remounting once\r\n");
        unmount();
        return mount();
      });
  if (!checked) unmount();
  end_raw_access();
  return checked ? status() : StorageStatus{};
}

bool SdStorage::ready() const noexcept {
  return mounted_.load(std::memory_order_acquire) &&
         !access_.raw_access_active();
}

StorageStatus SdStorage::status() const noexcept {
  StorageStatus result{};
  const bool physical_mount = mounted_.load(std::memory_order_acquire);
  const bool raw_access = access_.raw_access_active();
  result.mounted = physical_mount && !raw_access;
  portENTER_CRITICAL(&capacity_mux_);
  result.total_bytes = total_bytes_;
  result.free_bytes = last_free_bytes_;
  portEXIT_CRITICAL(&capacity_mux_);
  result.generation = generation_.load(std::memory_order_acquire);
  result.owner = raw_access
                     ? StorageOwner::usb_msc
                     : (physical_mount ? StorageOwner::hmi
                                       : StorageOwner::none);
  return result;
}

bool SdStorage::acquire_file_lease() noexcept {
  if (!mounted_.load(std::memory_order_acquire) || !access_.try_acquire_file_lease()) return false;
  if (mounted_.load(std::memory_order_acquire)) return true;
  release_file_lease();
  return false;
}

void SdStorage::release_file_lease() noexcept {
  access_.release_file_lease();
}

bool SdStorage::try_begin_raw_access() noexcept {
  return mounted_.load(std::memory_order_acquire) &&
         access_.try_begin_raw_access();
}

void SdStorage::end_raw_access() noexcept { access_.end_raw_access(); }

bool SdStorage::resolve_path(const char* path, char* output,
                             std::size_t capacity) const noexcept {
  if (!ready() || path == nullptr || output == nullptr || capacity == 0U ||
      !path[0] || std::strstr(path, "..") != nullptr) {
    return false;
  }
  // 기존 7인치 호출은 '/'를 붙이고, 공통 샘플은 카드 루트 기준 상대 경로를 넘긴다.
  const int written = std::snprintf(output, capacity, "%s%s%s",
                                    config::kSdMountPath, path[0] == '/' ? "" : "/", path);
  return written > 0 && static_cast<std::size_t>(written) < capacity;
}

bool SdStorage::exists(const char* path) const noexcept {
  char full_path[256]{};
  struct stat info {};
  return resolve_path(path, full_path, sizeof(full_path)) &&
         ::stat(full_path, &info) == 0;
}

std::uint64_t SdStorage::free_bytes() const noexcept {
  if (!ready()) {
    return 0U;
  }
  const std::uint64_t used = SD_MMC.usedBytes();
  portENTER_CRITICAL(&capacity_mux_);
  const std::uint64_t free = used <= total_bytes_ ? total_bytes_ - used : 0U;
  last_free_bytes_ = free;
  portEXIT_CRITICAL(&capacity_mux_);
  return free;
}

bool SdStorage::file_size(const char* path, std::uint64_t& size) const noexcept {
  size = 0U;
  char full_path[256]{};
  struct stat info {};
  if (!resolve_path(path, full_path, sizeof(full_path)) ||
      ::stat(full_path, &info) != 0 || (info.st_mode & S_IFDIR) != 0) {
    return false;
  }
  size = static_cast<std::uint64_t>(info.st_size);
  return true;
}

bool SdStorage::read_file_at(const char* path, std::uint64_t offset,
                             std::uint8_t* buffer, std::size_t capacity,
                             std::size_t& bytes_read) const noexcept {
  bytes_read = 0U;
  char full_path[256]{};
  if (buffer == nullptr || capacity == 0U ||
      !resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  std::FILE* file = std::fopen(full_path, "rb");
  if (file == nullptr) {
    return false;
  }
  const bool positioned =
      offset <= static_cast<std::uint64_t>(INT64_MAX) &&
      ::fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
  if (positioned) {
    bytes_read = std::fread(buffer, 1U, capacity, file);
  }
  const bool result = positioned && std::ferror(file) == 0;
  std::fclose(file);
  return result;
}

std::FILE* SdStorage::open_read_stream(const char* path) const noexcept {
  char full_path[256]{};
  return resolve_path(path, full_path, sizeof(full_path))
             ? std::fopen(full_path, "rb")
             : nullptr;
}

bool SdStorage::write_with_mode(const char* path, const std::uint8_t* data,
                                std::size_t size, const char* mode) noexcept {
  char full_path[256]{};
  if ((size > 0U && data == nullptr) || mode == nullptr ||
      !resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  std::FILE* file = std::fopen(full_path, mode);
  if (file == nullptr) {
    return false;
  }
  const bool written = size == 0U || std::fwrite(data, 1U, size, file) == size;
  const bool synced = written && std::fflush(file) == 0 &&
                      ::fsync(::fileno(file)) == 0;
  std::fclose(file);
  return synced;
}

bool SdStorage::write_file(const char* path, const std::uint8_t* data,
                           std::size_t size) noexcept {
  return write_with_mode(path, data, size, "wb");
}

bool SdStorage::write_new_file(const char* path, const std::uint8_t* data,
                               std::size_t size) noexcept {
  char full_path[256]{};
  if ((size != 0U && data == nullptr) || !resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  const int fd = ::open(full_path, O_CREAT | O_EXCL | O_WRONLY, 0644);
  if (fd < 0) {
    return false;
  }
  std::size_t written = 0U;
  while (written < size) {
    const auto chunk = ::write(fd, data + written, size - written);
    if (chunk <= 0) {
      break;
    }
    written += static_cast<std::size_t>(chunk);
  }
  const bool synced = written == size && ::fsync(fd) == 0;
  const bool closed = ::close(fd) == 0;
  return synced && closed;
}

FileVisitResult SdStorage::visit_regular_files(const char* path, void* context,
                                               Storage::FileVisitor visitor) const noexcept {
  char full_path[256]{};
  if (!visitor || !resolve_path(path, full_path, sizeof(full_path))) {
    return FileVisitResult::failed;
  }
  DIR* directory = ::opendir(full_path);
  if (!directory) {
    return errno == ENOENT ? FileVisitResult::missing : FileVisitResult::failed;
  }
  bool read_ok = false;
  for (;;) {
    errno = 0;
    const dirent* entry = ::readdir(directory);
    if (!entry) {
      read_ok = errno == 0;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    char child[256]{};
    const int count = std::snprintf(child, sizeof(child), "%s/%s", full_path, entry->d_name);
    struct stat info {};
    if (count <= 0 || static_cast<std::size_t>(count) >= sizeof(child)) {
      continue;
    }
    if (::stat(child, &info) != 0) {
      if (errno == ENOENT) {
        continue;
      }
      break;
    }
    if (S_ISREG(info.st_mode) && info.st_size >= 0) {
      visitor(context, entry->d_name, static_cast<std::uint64_t>(info.st_size));
    }
  }
  const bool closed = ::closedir(directory) == 0;
  return read_ok && closed ? FileVisitResult::success : FileVisitResult::failed;
}

bool SdStorage::append_file(const char* path, const std::uint8_t* data,
                            std::size_t size) noexcept {
  return write_with_mode(path, data, size, "ab");
}

bool SdStorage::truncate_file(const char* path, std::uint64_t size) noexcept {
  char full_path[256]{};
  if (size > static_cast<std::uint64_t>(INT64_MAX) ||
      !resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  std::FILE* file = std::fopen(full_path, "rb+");
  if (file == nullptr) {
    return false;
  }
  const bool result = ::ftruncate(::fileno(file), static_cast<off_t>(size)) == 0 &&
                      std::fflush(file) == 0 && ::fsync(::fileno(file)) == 0;
  std::fclose(file);
  return result;
}

bool SdStorage::mkdirs(const char* path) noexcept {
  char full_path[256]{};
  if (!resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  const std::size_t mount_length = std::strlen(config::kSdMountPath);
  for (char* cursor = full_path + mount_length + 1; *cursor != '\0'; ++cursor) {
    if (*cursor != '/') {
      continue;
    }
    *cursor = '\0';
    struct stat info {};
    const bool ready = ::stat(full_path, &info) == 0
                           ? (info.st_mode & S_IFDIR) != 0
                           : ::mkdir(full_path, 0755) == 0;
    *cursor = '/';
    if (!ready) {
      return false;
    }
  }
  struct stat info {};
  return ::stat(full_path, &info) == 0
             ? (info.st_mode & S_IFDIR) != 0
             : ::mkdir(full_path, 0755) == 0;
}

bool SdStorage::remove_file(const char* path) noexcept {
  char full_path[256]{};
  if (!resolve_path(path, full_path, sizeof(full_path))) {
    return false;
  }
  struct stat info {};
  return ::stat(full_path, &info) != 0 || std::remove(full_path) == 0;
}

bool SdStorage::remove_regular_file(const char* path) noexcept {
  char full_path[256]{};
  struct stat info {};
  return resolve_path(path, full_path, sizeof(full_path)) &&
         ::stat(full_path, &info) == 0 && S_ISREG(info.st_mode) && ::unlink(full_path) == 0;
}

bool SdStorage::remove_tree_impl(const char* full_path, unsigned depth) noexcept {
  constexpr unsigned kMaxDepth = 12U;
  if (full_path == nullptr || depth > kMaxDepth) {
    return false;
  }
  struct stat info {};
  if (::stat(full_path, &info) != 0) {
    return true;
  }
  if ((info.st_mode & S_IFDIR) == 0) {
    return std::remove(full_path) == 0;
  }
  DIR* directory = ::opendir(full_path);
  if (directory == nullptr) {
    return false;
  }
  bool result = true;
  while (result) {
    dirent* entry = ::readdir(directory);
    if (entry == nullptr) {
      break;
    }
    if (std::strcmp(entry->d_name, ".") == 0 ||
        std::strcmp(entry->d_name, "..") == 0) {
      continue;
    }
    char child[320]{};
    const int written = std::snprintf(child, sizeof(child), "%s/%s", full_path,
                                      entry->d_name);
    result = written > 0 && static_cast<std::size_t>(written) < sizeof(child) &&
             remove_tree_impl(child, depth + 1U);
  }
  ::closedir(directory);
  return result && ::rmdir(full_path) == 0;
}

bool SdStorage::remove_tree(const char* path) noexcept {
  char full_path[256]{};
  if (!resolve_path(path, full_path, sizeof(full_path)) ||
      std::strcmp(full_path, config::kSdMountPath) == 0) {
    return false;
  }
  return remove_tree_impl(full_path, 0U);
}

bool SdStorage::rename_path(const char* from, const char* to) noexcept {
  char full_from[256]{};
  char full_to[256]{};
  return resolve_path(from, full_from, sizeof(full_from)) &&
         resolve_path(to, full_to, sizeof(full_to)) &&
         std::rename(full_from, full_to) == 0;
}

}  // namespace hmi::boards::jc1060p470c::internal
