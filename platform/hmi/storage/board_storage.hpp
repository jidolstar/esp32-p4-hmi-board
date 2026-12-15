#pragma once

#include "board.hpp"
#include "board_target.hpp"

namespace hmi::platform::embedded::board_storage {

enum class UsbRelease { released, host_busy, draining, release_failed, mount_failed };

#if HMI_BOARD_JC1060P470C
enum class CreateFileResult { created, exists, failed };
enum class UsbStart { ready, card_failed, usb_failed };
struct UsbStatus { bool host_detected; bool can_release; bool io_failed; };

// 일반 파일 작업 뒤에도 7인치의 VFS 마운트는 유지한다.
inline bool finish_files(board_target::Board&) noexcept { return true; }
inline auto capacity(board_target::Storage& card) noexcept {
  return card.check_capacity();
}
inline bool prepare_files(board_target::Board& board) noexcept {
  return board.begin_storage() && capacity(board.storage()).mounted;
}
inline std::uint64_t media_id(board_target::Storage& card) noexcept {
  return card.ready() ? static_cast<std::uint64_t>(card.generation()) + 1U : 0U;
}
inline CreateFileResult create_file(board_target::Storage& card, const char* path,
                                    const std::uint8_t* data, std::size_t size) noexcept {
  if (card.exists(path)) return CreateFileResult::exists;
  return card.write_new_file(path, data, size) ? CreateFileResult::created : CreateFileResult::failed;
}
inline bool mkdir(board_target::Storage& card, const char* path) noexcept { return card.mkdirs(path); }
inline bool rename_new(board_target::Storage& card, const char* from, const char* to) noexcept {
  return !card.exists(to) && card.rename_path(from, to);
}
inline UsbStart expose_usb(board_target::Board& board) noexcept {
  using R = board_target::UsbMscEnterResult;
  if (!board.usb_msc_status().active && !prepare_files(board)) {
    return UsbStart::card_failed;
  }
  const auto result = board.enter_usb_msc();
  return result == R::success || result == R::already_active ? UsbStart::ready : UsbStart::usb_failed;
}
inline UsbStatus usb_status(board_target::Board& board) noexcept {
  const auto status = board.usb_msc_status();
  const bool connected = status.host_active && !status.usb_stopped;
  return {connected, status.can_release, status.io_error};
}
inline UsbRelease reclaim_usb(board_target::Board& board) noexcept {
  using R = board_target::UsbMscExitResult;
  const auto result = board.exit_usb_msc(1000U);
  if (result == R::host_busy) return UsbRelease::host_busy;
  if (result == R::callback_drain_timeout) return UsbRelease::draining;
  return result == R::remount_failed ? UsbRelease::mount_failed : UsbRelease::released;
}
#else
using board_target::CreateFileResult;
using UsbStart = board_target::StorageUsbStart;
inline bool finish_files(board_target::Board& board) noexcept { return board.end_storage(); }
inline auto capacity(board_target::Storage& card) noexcept { return card.check_capacity(); }
inline bool prepare_files(board_target::Board& board) noexcept { return board.begin_storage(); }
inline std::uint64_t media_id(board_target::Storage& card) noexcept { return card.media_id(); }
inline CreateFileResult create_file(board_target::Storage& card, const char* path,
                                    const std::uint8_t* data, std::size_t size) noexcept {
  return card.write_new_file(path, data, size);
}
inline bool mkdir(board_target::Storage& card, const char* path) noexcept { return card.make_directory(path); }
inline bool rename_new(board_target::Storage& card, const char* from, const char* to) noexcept {
  return card.rename_new_file(from, to);
}
inline UsbStart expose_usb(board_target::Board& board) noexcept { return board.expose_storage_usb(); }
inline auto usb_status(board_target::Board& board) noexcept { return board.storage_usb_status(); }
inline UsbRelease reclaim_usb(board_target::Board& board) noexcept {
  using R = board_target::StorageUsbRelease;
  switch (board.reclaim_storage_usb()) {
    case R::released: return UsbRelease::released;
    case R::host_busy: return UsbRelease::host_busy;
    case R::draining: return UsbRelease::draining;
    case R::release_failed: return UsbRelease::release_failed;
  }
  return UsbRelease::release_failed;
}
#endif

}  // namespace hmi::platform::embedded::board_storage
