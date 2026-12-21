#pragma once

#include "hmi/audio/preview_clip.hpp"

namespace hmi::settings {

// 두 프로필이 7인치 원본과 동일한 16 kHz 모노 미리 듣기 데이터를 쓴다.
inline constexpr std::int16_t kVolumePreviewPcm[] = {
#include "hmi/settings/volume_preview.inc"
};
inline constexpr hmi::audio::PreviewClip kVolumePreview{
    kVolumePreviewPcm, sizeof(kVolumePreviewPcm) / sizeof(kVolumePreviewPcm[0])};

}  // namespace hmi::settings
