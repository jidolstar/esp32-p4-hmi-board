#include "camera.hpp"

#include <new>

#include "internal/mipi_csi_camera.hpp"

namespace hmi::boards::jc8012p4a1 {

Camera::Camera(i2c_master_bus_t* const& bus) noexcept : bus_(bus) {}
Camera::~Camera() = default;

CameraStartResult Camera::start() noexcept {
  if (!bus_) return CameraStartResult::probe_failed;
  if (!driver_) {
    driver_.reset(new (std::nothrow) internal::MipiCsiCamera(bus_));
  }
  if (!driver_) return CameraStartResult::out_of_memory;
  active_.store(true, std::memory_order_release);
  const auto result = driver_->start();
  active_.store(driver_->active(), std::memory_order_release);
  return result;
}

CameraFrame Camera::borrow_frame() noexcept {
  return driver_ ? driver_->borrow_frame() : CameraFrame{};
}

void Camera::return_frame(std::uint32_t id) noexcept {
  if (driver_) {
    driver_->return_frame(id);
  }
}

bool Camera::stop() noexcept {
  const bool stopped = !driver_ || driver_->stop();
  if (stopped) active_.store(false, std::memory_order_release);
  return stopped;
}

}  // namespace hmi::boards::jc8012p4a1
