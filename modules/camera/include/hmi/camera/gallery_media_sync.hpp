#pragma once

#include "hmi/camera/camera_gallery_controller.hpp"
#include "hmi/storage/storage_access_port.hpp"

namespace hmi::camera {

/** 호스트가 페이지와 무관하게 갤러리에 현재 매체와 USB 소유권을 전달한다. */
inline void sync_gallery_media(CameraGalleryController& gallery,
                               const storage::StorageSnapshot& media) noexcept {
  gallery.update_storage({media.owner() == storage::StorageOwner::hmi,
                          media.owner() == storage::StorageOwner::usb_msc,
                          media.media_generation});
}

}  // namespace hmi::camera
