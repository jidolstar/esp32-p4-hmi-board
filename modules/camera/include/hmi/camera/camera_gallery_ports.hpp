#pragma once

#include "hmi/camera/camera_frame_lease.hpp"
#include "hmi/camera/gallery_index.hpp"

namespace hmi::camera {

enum class CameraError : std::uint8_t {
  none, unsupported, probe_failed, stream_failed, frame_timeout, out_of_memory, format_unsupported,
};
enum class GalleryError : std::uint8_t {
  none, not_ready, pc_owner, lease_busy, full, write_failed, invalid_file, delete_failed,
};

/** 갤러리가 보는 매체 상태다. 매체가 바뀌면 generation을 올려 기존 목록을 버린다. */
struct GalleryMediaState {
  bool ready = false;
  bool locked_for_pc = false;
  std::uint32_t generation = 0U;
};

struct CameraCompletion {
  std::uint32_t token = 0U;
  CameraError error = CameraError::none;
  CameraFrameLease frame{};
};

/**
 * 한 호출 태스크에서 사용한다. 토큰 0은 예약하지 않는다. 한 요청이 완료 조회나
 * stop까지 슬롯을 점유한다. false는 요청을 거절했으며 기존 요청을 유지한다는 뜻이다.
 * 시작은 정지 상태, 촬영은 시작 완료 수거 후의 실행 상태에서 접수한다.
 */
class CameraPort {
 public:
  virtual ~CameraPort() = default;
  virtual bool request_start(std::uint32_t token) noexcept = 0;
  virtual bool request_capture(std::uint32_t token) noexcept = 0;
  /** 완료를 한 번 전달한다. false이면 output을 유지한다. */
  virtual bool take_completion(CameraCompletion& output) noexcept = 0;
  /** 대여할 프레임이 없으면 빈 lease를 반환한다. */
  [[nodiscard]] virtual CameraFrameLease acquire_preview() noexcept = 0;

  /** 호출자가 자신의 lease를 반환한 뒤 호출한다. 작업과 포트 내부 프레임을 정리한다. */
  virtual void stop() noexcept = 0;
};

struct GalleryCompletion {
  std::uint32_t token = 0U;
  GalleryError error = GalleryError::none;
  PhotoId saved_id = 0U;
  CameraFrameLease image{};
  GalleryPage page{};
  std::size_t page_index = 0U;
  std::size_t total = 0U;
};

/**
 * 한 호출 태스크에서 사용한다. HMI가 파일을 사용할 수 있을 때만 요청을 받는다.
 * 토큰 0과 사진 ID 0은 거절한다. 한 요청이 완료 조회나 취소까지 슬롯을 점유한다.
 * 완료는 한 번 전달하며, 조회할 완료가 없으면 output을 유지한다.
 * 다른 사진을 열거나 삭제하기 전에 호출자가 뷰어 lease를 반환한다.
 */
class GalleryStoragePort {
 public:
  virtual ~GalleryStoragePort() = default;
  /** 요청 페이지가 사라졌으면 마지막 페이지를 반환한다. */
  virtual bool request_scan(std::uint32_t token, std::size_t page_index) noexcept = 0;
  /** 빈 프레임은 거절한다. 요청이 거절돼도 전달한 프레임은 포트가 반환한다. */
  virtual bool request_save(std::uint32_t token, CameraFrameLease frame) noexcept = 0;
  virtual bool request_open(std::uint32_t token, PhotoId id) noexcept = 0;
  virtual bool request_delete(std::uint32_t token, PhotoId id) noexcept = 0;
  virtual bool take_completion(GalleryCompletion& output) noexcept = 0;

  /** 호출자가 뷰어 lease를 반환한 뒤 호출한다. 진행 중 파일 작업과 핸들을 모두 정리한다. */
  virtual void cancel_and_drain() noexcept = 0;
};

static_assert(sizeof(GalleryCompletion) <= 320U, "gallery completion must remain bounded");

}  // namespace hmi::camera
