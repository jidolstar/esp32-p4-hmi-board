#include "hmi/storage/storage_access_controller.hpp"

namespace hmi::storage {

bool StorageAccessController::request(StorageOperation operation) noexcept {
  const auto current = snapshot();
  if (current.result == StorageResult::busy) return false;
  if (operation == StorageOperation::reclaim_usb) {
    return current.owner() == StorageOwner::usb_msc && current.usb_can_release &&
           port_.request(operation);
  }
  if (current.owner() == StorageOwner::usb_msc ||
      (operation == StorageOperation::expose_usb && current.owner() != StorageOwner::hmi)) {
    return false;
  }
  return port_.request(operation);
}

StorageSnapshot StorageAccessController::snapshot() const noexcept {
  auto current = port_.snapshot();
  if (wav_owned_) current.result = StorageResult::busy;
  return current;
}

WavStatus StorageAccessController::request_wav(const char* path) noexcept {
  const auto current = snapshot();
  if (current.result == StorageResult::busy || current.owner() == StorageOwner::usb_msc) {
    return WavStatus::busy;
  }
  const auto status = port_.request_wav(path);
  wav_owned_ = status == WavStatus::loading || status == WavStatus::ready;
  return status;
}

void StorageAccessController::cancel_wav() noexcept {
  if (!wav_owned_) return;
  port_.cancel_wav();
  wav_owned_ = false;
}

WavStatus StorageAccessController::wav_status() noexcept {
  return wav_owned_ ? port_.wav_status() : WavStatus::idle;
}

hmi::audio::PcmStream StorageAccessController::wav_stream() noexcept {
  return wav_owned_ ? port_.wav_stream() : hmi::audio::PcmStream{};
}

}  // namespace hmi::storage
