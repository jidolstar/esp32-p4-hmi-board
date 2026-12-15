#include <cassert>
#include <cstdint>

#include "boards/jc1060p470c/internal/storage_capacity_retry.hpp"

int main() {
  using hmi::boards::jc1060p470c::internal::read_capacity_with_retry;

  unsigned reads = 0;
  unsigned remounts = 0;
  std::uint64_t free_bytes = 100;
  const auto full_card = [&] { ++reads; free_bytes = 0; return true; };
  const auto remount = [&] { ++remounts; return true; };
  assert(read_capacity_with_retry(full_card, remount));
  assert(reads == 1 && remounts == 0 && free_bytes == 0);

  const auto read_after_mount = [&] { return ++reads == 3; };
  assert(read_capacity_with_retry(read_after_mount, remount));
  assert(reads == 3 && remounts == 1);

  const auto missing_card = [&] { ++remounts; return false; };
  const auto failed_read = [&] { ++reads; return false; };
  assert(!read_capacity_with_retry(failed_read, missing_card));
  assert(reads == 4 && remounts == 2);
  assert(!read_capacity_with_retry(failed_read, remount));
  assert(reads == 6 && remounts == 3);
}
