#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace hmi::boards::jc8012p4a1 {

/** FAT 볼륨에서 읽은 용량이다. 4 GiB를 넘는 값도 유지한다. */
struct StorageStatus {
  bool mounted = false;
  std::uint64_t total_bytes = 0;
  std::uint64_t free_bytes = 0;
};

enum class CreateFileResult { created, exists, failed };
enum class FileVisitResult { success, missing, failed };
enum class StorageUsbStart { ready, card_failed, usb_failed };
enum class StorageUsbRelease { released, host_busy, draining, release_failed };

/** 저장소 작업 태스크용 스냅샷이다. 활성 상태에서는 파일 접근이 잠긴다. */
struct StorageUsbStatus {
  bool active = false;
  bool can_release = false;
  bool io_failed = false;
  bool host_detected = false;
};

/**
 * Board가 소유하는 TF 슬롯과 마운트의 수명을 관리한다.
 * 하나의 저장소 작업 태스크에서 마운트부터 파일 닫기·해제까지 직렬로 호출한다.
 * 경로는 카드 루트 기준이며 파일 핸들은 호출 범위 안에서 닫힌다.
 */
class Storage {
 public:
  Storage(const Storage &) = delete;
  Storage &operator=(const Storage &) = delete;
  [[nodiscard]] bool ready() const noexcept { return media_ != nullptr && !raw_; }
  /** 마지막 마운트 시도에서 카드가 응답하지 않았는지 저장소 작업 태스크가 확인한다. */
  [[nodiscard]] bool card_not_detected() const noexcept { return card_not_detected_; }
  /** 용량 조회가 실패하면 재마운트 후 한 번 복구한다. 열린 파일이 없어야 한다. */
  [[nodiscard]] StorageStatus check_capacity() noexcept;
  /** 파일을 배타적으로 생성하고 동기화한다. 이름 충돌 시 기존 파일을 보존한다. */
  CreateFileResult write_new_file(const char *path, const std::uint8_t *data,
                                  std::size_t size) noexcept;
  bool read_file_at(const char *path, std::uint64_t offset, std::uint8_t *buffer,
                    std::size_t capacity, std::size_t &bytes_read) const noexcept;
  /** 저장소 작업 태스크가 연 읽기 핸들이다. FAT를 해제하기 전에 호출자가 닫는다. */
  std::FILE *open_read_file(const char *path) const noexcept;
  bool remove_file(const char *path) noexcept;
  /** FAT 소유 태스크에서만 호출한다. 파일 방문 중 이름은 callback 범위에서만 유효하다. */
  using FileVisitor = void (*)(void *, std::string_view, std::uint64_t) noexcept;
  FileVisitResult visit_regular_files(const char *path, void *context, FileVisitor visitor) const noexcept;
  bool make_directory(const char *path) noexcept;
  bool file_size(const char *path, std::uint64_t &size) const noexcept;
  bool remove_regular_file(const char *path) noexcept;
  /** 단일 FAT 작업 태스크에서 대상 이름이 비어 있을 때만 이름을 확정한다. */
  bool rename_new_file(const char *from, const char *to) noexcept;
  /** 현재 마운트한 SD를 구별하는 CID 일련번호와 용량이다. FAT 소유 태스크에서 조회한다. */
  [[nodiscard]] std::uint64_t media_id() const noexcept;

 private:
  friend class Board;
  struct Media;
  Storage() = default;
  ~Storage();
  bool begin() noexcept;
  bool end() noexcept;
  [[nodiscard]] StorageStatus read_capacity() const noexcept;
  StorageUsbStart expose_usb() noexcept;
  StorageUsbRelease reclaim_usb() noexcept;
  [[nodiscard]] StorageUsbStatus usb_status() const noexcept;
  Media *media_ = nullptr;
  bool raw_ = false;
  bool card_not_detected_ = false;
};

}  // namespace hmi::boards::jc8012p4a1
