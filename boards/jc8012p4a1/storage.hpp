#pragma once

#include <cstddef>
#include <cstdint>

namespace hmi::boards::jc8012p4a1 {

/** FAT 볼륨에서 읽은 용량이다. 4 GiB를 넘는 값도 유지한다. */
struct StorageStatus {
  bool mounted = false;
  std::uint64_t total_bytes = 0;
  std::uint64_t free_bytes = 0;
};

enum class CreateFileResult { created, exists, failed };

/**
 * Board가 소유하는 TF 슬롯과 마운트의 수명을 관리한다.
 * 하나의 저장소 작업 태스크에서 마운트부터 파일 닫기·해제까지 직렬로 호출한다.
 * 경로는 카드 루트 기준이며 파일 핸들은 호출 범위 안에서 닫힌다.
 */
class Storage {
 public:
  Storage(const Storage &) = delete;
  Storage &operator=(const Storage &) = delete;
  [[nodiscard]] bool ready() const noexcept { return media_ != nullptr; }
  [[nodiscard]] StorageStatus status() const noexcept;
  /** 파일을 배타적으로 생성하고 동기화한다. 이름 충돌 시 기존 파일을 보존한다. */
  CreateFileResult write_new_file(const char *path, const std::uint8_t *data,
                                  std::size_t size) noexcept;
  bool read_file_at(const char *path, std::uint64_t offset, std::uint8_t *buffer,
                    std::size_t capacity, std::size_t &bytes_read) const noexcept;
  bool remove_file(const char *path) noexcept;

 private:
  friend class Board;
  struct Media;
  Storage() = default;
  ~Storage();
  bool begin() noexcept;
  bool end() noexcept;
  Media *media_ = nullptr;
};

}  // namespace hmi::boards::jc8012p4a1
