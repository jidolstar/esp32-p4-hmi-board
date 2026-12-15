#pragma once

#include <atomic>

#include "camera/gallery_jpeg.hpp"
#include "hmi/camera/camera_gallery_ports.hpp"

namespace hmi::platform::embedded {

class BoardStorageAccess;

/** UI 요청을 기존 SD 작업자에 예약한다. JPEG 완료와 프레임 대여는 UI가 가져간다. */
class BoardGalleryStorage final : public hmi::camera::GalleryStoragePort {
 public:
  BoardGalleryStorage(BoardStorageAccess &worker, boards::jc8012p4a1::Storage &storage,
                      const char *profile_root) noexcept;
  ~BoardGalleryStorage() override;

  bool request_scan(std::uint32_t token, std::size_t page_index) noexcept override;
  bool request_save(std::uint32_t token, hmi::camera::CameraFrameLease frame) noexcept override;
  bool request_open(std::uint32_t token, hmi::camera::PhotoId id) noexcept override;
  bool request_delete(std::uint32_t token, hmi::camera::PhotoId id) noexcept override;
  bool take_completion(hmi::camera::GalleryCompletion &output) noexcept override;
  void cancel_and_drain() noexcept override;

 private:
  enum class Operation : std::uint8_t { scan, save, open, erase };
  struct Request {
    Operation operation = Operation::scan;
    std::uint32_t token = 0;
    std::size_t page = 0;
    hmi::camera::PhotoId id = 0;
    hmi::camera::CameraFrameLease frame{};
  };

  bool post(Request request) noexcept;
  static void run(void *context, boards::jc8012p4a1::Storage *card) noexcept;
  hmi::camera::GalleryError run_request(boards::jc8012p4a1::Storage &card) noexcept;

  BoardStorageAccess &worker_;
  GallerySdFiles files_;
  GalleryJpeg jpeg_{files_};
  Request request_{};
  hmi::camera::GalleryCompletion completion_{};
  std::uint64_t scanned_media_ = 0;
  std::atomic<bool> working_{false};
  std::atomic<bool> done_{false};
  std::atomic<bool> cancelled_{false};
};

}  // namespace hmi::platform::embedded
