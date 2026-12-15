#include "camera/gallery_jpeg.hpp"

#include <memory>

#include <driver/jpeg_decode.h>
#include <driver/jpeg_encode.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "hmi/camera/photo_jpeg.hpp"

namespace hmi::platform::embedded {
namespace {
using namespace ::hmi::camera;

constexpr char kTag[] = "camera-jpeg";
constexpr int kCodecTimeoutMs = 800;
// ESP-IDF 5.5.4는 헤더 뒤부터 전달한 길이만큼을 출력 DMA에 예약한다.
// 고정 baseline 마커·양자화 및 허프만 표·캐시 정렬에 필요한 여유를 별도로 둔다.
// https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_jpeg/jpeg_encode.c#L239-L244
constexpr std::size_t kDmaHeaderReserve = 1024;

struct PsrDeleter {
  void operator()(std::uint8_t* memory) const noexcept { heap_caps_free(memory); }
};
using PsrBuffer = std::unique_ptr<std::uint8_t, PsrDeleter>;

void free_decoded(void* context, std::uint32_t) noexcept { heap_caps_free(context); }
}  // namespace

using namespace ::hmi::camera;

GalleryError GalleryJpeg::save(CameraFrameLease frame, PhotoId& saved_id,
                               const std::atomic<bool>& cancelled) noexcept {
  saved_id = 0U;
  const auto& view = frame.view();
  const auto bytes = static_cast<std::uint32_t>(view.width) * view.height * 2U;
  if (!frame || !view.pixels || view.width == 0U || view.width > kPhotoWidthLimit ||
      view.height == 0U || view.height > kPhotoHeightLimit ||
      view.stride_bytes != view.width * 2U || view.bytes < bytes) {
    return GalleryError::write_failed;
  }

  const jpeg_encode_memory_alloc_cfg_t memory{JPEG_ENC_ALLOC_OUTPUT_BUFFER};
  std::size_t capacity = 0U;
  constexpr auto allocation_bytes = kPhotoJpegLimit + kDmaHeaderReserve;
  const PsrBuffer compressed(static_cast<std::uint8_t*>(
      jpeg_alloc_encoder_mem(allocation_bytes, &memory, &capacity)));
  jpeg_encoder_handle_t encoder = nullptr;
  const jpeg_encode_engine_cfg_t engine{0, kCodecTimeoutMs};
  if (!compressed || capacity < allocation_bytes || jpeg_new_encoder_engine(&engine, &encoder) != ESP_OK) {
    return GalleryError::write_failed;
  }
  const jpeg_encode_cfg_t encode{view.height, view.width, JPEG_ENCODE_IN_FORMAT_RGB565,
                                 JPEG_DOWN_SAMPLING_YUV420, 80U};
  const auto encode_start = esp_timer_get_time();
  std::uint32_t written = 0U;
  const auto result = jpeg_encoder_process(encoder, &encode, view.pixels, bytes,
                                           compressed.get(), kPhotoJpegLimit, &written);
  jpeg_del_encoder_engine(encoder);
  // JPEG 출력이 완성되면 SD 작업 전에 CSI 프레임을 반환한다.
  frame.reset();
  if (result != ESP_OK || written > kPhotoJpegLimit) return GalleryError::write_failed;
  if (cancelled.load(std::memory_order_acquire)) return GalleryError::lease_busy;
  const auto sd_start = esp_timer_get_time();
  const auto status = files_.save_jpeg(compressed.get(), written, saved_id);
  ESP_LOGI(kTag, "save bytes=%u encode_us=%u sd_us=%u status=%u",
               static_cast<unsigned>(written), static_cast<unsigned>(sd_start - encode_start),
               static_cast<unsigned>(esp_timer_get_time() - sd_start), static_cast<unsigned>(status));
  return status;
}

GalleryError GalleryJpeg::open(PhotoId id, CameraFrameLease& image) noexcept {
  image.reset();
  const jpeg_decode_memory_alloc_cfg_t input{JPEG_DEC_ALLOC_INPUT_BUFFER};
  std::size_t input_capacity = 0U;
  const PsrBuffer compressed(static_cast<std::uint8_t*>(
      jpeg_alloc_decoder_mem(GallerySdFiles::kMaxJpegBytes, &input, &input_capacity)));
  if (!compressed) {
    return GalleryError::lease_busy;
  }
  std::size_t bytes = 0U;
  const auto file_result = files_.read_jpeg(id, compressed.get(), input_capacity, bytes);
  if (file_result != GalleryError::none) {
    return file_result;
  }
  const auto dimensions = read_photo_jpeg(compressed.get(), bytes);
  if (dimensions.width == 0U) {
    return GalleryError::invalid_file;
  }

  const auto stride = dimensions.stride_bytes;
  const auto decoded_bytes = dimensions.decoded_bytes;
  const jpeg_decode_memory_alloc_cfg_t output{JPEG_DEC_ALLOC_OUTPUT_BUFFER};
  std::size_t output_capacity = 0U;
  PsrBuffer decoded(static_cast<std::uint8_t*>(
      jpeg_alloc_decoder_mem(decoded_bytes, &output, &output_capacity)));
  jpeg_decoder_handle_t decoder = nullptr;
  const jpeg_decode_engine_cfg_t engine{0, kCodecTimeoutMs};
  if (!decoded || jpeg_new_decoder_engine(&engine, &decoder) != ESP_OK) {
    return GalleryError::lease_busy;
  }
  // ESP-IDF 5.5.4 JPEG RGB565 출력은 MCU(16×16) 경계에 맞춘 stride로 받는다.
  // https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_driver_jpeg/jpeg_decode.c
  const jpeg_decode_cfg_t decode{JPEG_DECODE_OUT_FORMAT_RGB565,
                                 JPEG_DEC_RGB_ELEMENT_ORDER_BGR, JPEG_YUV_RGB_CONV_STD_BT601};
  std::uint32_t actual = 0U;
  const auto decode_start = esp_timer_get_time();
  const auto result = jpeg_decoder_process(decoder, &decode, compressed.get(), bytes,
                                           decoded.get(), output_capacity, &actual);
  jpeg_del_decoder_engine(decoder);
  if (result != ESP_OK || actual != decoded_bytes) {
    return GalleryError::invalid_file;
  }
  ESP_LOGI(kTag, "open bytes=%zu decode_us=%u", bytes,
           static_cast<unsigned>(esp_timer_get_time() - decode_start));
  auto* pixels = decoded.release();
  image = CameraFrameLease({pixels, actual, 0U, dimensions.width, dimensions.height, stride}, pixels, free_decoded);
  return GalleryError::none;
}

}  // namespace hmi::platform::embedded
