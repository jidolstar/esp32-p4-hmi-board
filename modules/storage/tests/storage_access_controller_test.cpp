#include <cassert>

#include "hmi/storage/storage_access_controller.hpp"
#include "storage/virtual_storage_access.hpp"

namespace {
using namespace hmi::storage;

/** FAT 읽기가 끝난 뒤에도 PCM 소비자가 남아 있는 어댑터 상태를 재현한다. */
class BufferedWavPort final : public StorageAccessPort {
 public:
  bool request(StorageOperation operation) noexcept override { return card.request(operation); }
  StorageSnapshot snapshot() const noexcept override { return card.snapshot(); }
  WavStatus request_wav(const char*) noexcept override { return WavStatus::ready; }
  bool cancelled = false;
  void cancel_wav() noexcept override { cancelled = true; }

 private:
  hmi::platform::windows::VirtualStorageAccess card;
};

void verify_wav_consumer_blocks_usb() {
  BufferedWavPort port;
  StorageAccessController storage(port);
  assert(storage.request(StorageOperation::inspect));
  assert(storage.request_wav("sample.wav") == WavStatus::ready);
  assert(storage.snapshot().result == StorageResult::busy);
  assert(!storage.request(StorageOperation::expose_usb));
  assert(storage.request_wav("another.wav") == WavStatus::busy);
  storage.cancel_wav();
  assert(port.cancelled && storage.request(StorageOperation::expose_usb));
  assert(storage.snapshot().owner() == StorageOwner::usb_msc);
}

void verify_file_work_and_failed_return() {
  hmi::platform::windows::VirtualStorageAccess port;
  StorageAccessController storage(port);
  assert(!storage.request(StorageOperation::expose_usb));
  assert(!port.request(StorageOperation::expose_usb));
  assert(!port.request(StorageOperation::reclaim_usb));
  assert(storage.request(StorageOperation::inspect));
  const auto first = storage.snapshot();
  assert(first.owner() == StorageOwner::hmi);
  assert(port.begin_file_work());
  assert(storage.snapshot().media_generation == first.media_generation);
  assert(!storage.request(StorageOperation::expose_usb));
  assert(!port.request(StorageOperation::inspect));
  port.end_file_work();
  assert(storage.request(StorageOperation::expose_usb));
  port.set_usb_host_connected(true);
  assert(!storage.request(StorageOperation::reclaim_usb));
  assert(!storage.request(StorageOperation::verify_file));
  assert(!port.request(StorageOperation::reclaim_usb));
  assert(!port.request(StorageOperation::verify_file));
  assert(port.snapshot().owner() == StorageOwner::usb_msc);
  assert(!port.begin_file_work());
  assert(storage.request_wav("sample.wav") == WavStatus::busy);

  port.set_inserted(false);
  port.set_usb_host_connected(false);
  assert(port.request(StorageOperation::reclaim_usb));
  assert(storage.snapshot().result == StorageResult::no_media);
  assert(storage.snapshot().owner() == StorageOwner::none);
  port.set_inserted(true);
  port.set_mount_failure(true);
  assert(storage.request(StorageOperation::inspect));
  assert(storage.snapshot().result == StorageResult::mount_failed);
  assert(storage.snapshot().owner() == StorageOwner::none);
  port.set_mount_failure(false);
  assert(storage.request(StorageOperation::inspect));
  assert(storage.snapshot().owner() == StorageOwner::hmi);
  assert(storage.snapshot().media_generation != first.media_generation);
}

void verify_first_file_check_discovers_media() {
  hmi::platform::windows::VirtualStorageAccess port;
  const auto initial = port.snapshot();
  assert(port.request(StorageOperation::verify_file));
  const auto discovered = port.snapshot();
  assert(discovered.owner() == StorageOwner::hmi && discovered.result == StorageResult::verified);
  assert(discovered.media_generation != initial.media_generation);
  assert(port.request(StorageOperation::verify_file));
  assert(port.snapshot().media_generation == discovered.media_generation);
}

}  // namespace

int main() {
  verify_wav_consumer_blocks_usb();
  verify_file_work_and_failed_return();
  verify_first_file_check_discovers_media();
}
