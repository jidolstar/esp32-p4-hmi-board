#pragma once

#include <Arduino.h>
#include <esp_heap_caps.h>

#include "diagnostics/qr_camera_probe/probe_screen.hpp"
#include "hmi/camera/camera_gallery_ports.hpp"
#include "hmi/goapi/api_key_store.hpp"
#include "hmi/qr/scanner.hpp"

namespace hmi::platform {

/** 진단 빌드에서 LCD 버튼과 시리얼 명령으로 카메라·QR 작업자를 검증한다. */
class QrCameraProbe {
 public:
  bool attach(camera::CameraPort* camera, qr::Scanner* scanner) noexcept {
    camera_ = camera;
    scanner_ = scanner;
    if (!screen_.mount(
        [](void* owner) noexcept { static_cast<QrCameraProbe*>(owner)->start(millis()); },
        [](void* owner) noexcept { static_cast<QrCameraProbe*>(owner)->cancel(millis()); },
        this, [](void* owner) noexcept { static_cast<QrCameraProbe*>(owner)->toggle_resolution(); })) return false;
    screen_.set_resolution(scan_width());
    if (!camera_ || !scanner_) {
      screen_.report("Camera unavailable", "Check the camera connection and reboot.", Tone::error);
    } else {
      screen_.report("Ready to scan", "Tap START SCAN to open the camera.");
    }
    Serial.println("[qr-probe] r=scan test QR, x=cancel");
    return true;
  }

  void poll() noexcept {
    const auto now = millis();
    const int command = Serial.available() ? Serial.read() : -1;
    if (command == 'r' && !active_) start(now);
    if (!active_) return;
    if (command == 'x') { cancel(now); return; }
    screen_.progress(frames_, (now - started_at_) / 1000U);
    if (now - started_at_ >= 20000) {
      timeout(now);
      return;
    }
    if (!preview_ready_) {
      camera::CameraCompletion completion;
      if (!camera_->take_completion(completion) || completion.token != token_) return;
      if (completion.error != camera::CameraError::none) {
        Serial.printf("[qr-probe] camera_error=%u\n", static_cast<unsigned>(completion.error));
        finish("camera_failed", now, "Camera failed", camera_error(completion.error), Tone::error);
        return;
      }
      preview_ready_ = true;
      screen_.report("Looking for a QR", "Place the test QR inside the blue frame.");
    }
    qr::ScanResult result;
    if (scanner_->take(result)) {
      if (result.used_local_threshold()) ++local_matches_;
      if (result.status() == qr::ScanStatus::text && goapi::valid_api_key(result.text())) {
        finish("GO_QR_PROBE_PASS", now, "QR recognized",
               "Valid 56-character GO key. Scan passed.", Tone::success);
        return;
      }
      if (result.status() == qr::ScanStatus::multiple) {
        ++multiple_;
        screen_.report("Multiple QR codes", "Show a single test QR inside the frame.", Tone::error);
      } else if (result.status() == qr::ScanStatus::text ||
                 result.status() == qr::ScanStatus::unsupported_payload) {
        ++invalid_;
        screen_.report("QR format invalid", "Show the GO test QR and try again.", Tone::error);
      } else if (result.status() == qr::ScanStatus::unreadable) {
        ++unreadable_;
        screen_.report("QR unreadable", "Hold the QR steady and reduce glare.", Tone::error);
      } else {
        ++no_code_;
      }
      screen_.detections(no_code_, unreadable_, invalid_, multiple_);
    }
    if (now - last_frame_at_ < 150) return;
    last_frame_at_ = now;
    auto frame = camera_->acquire_preview();
    if (!frame) return;
    if (!frames_) {
      const auto& view = frame.view();
      Serial.printf("[qr-probe] source=%ux%u stride=%zu scan=%u\n",
                    static_cast<unsigned>(view.width), static_cast<unsigned>(view.height),
                    view.stride_bytes, scan_width());
    }
    screen_.draw(frame.view());
    const auto submitted = scanner_->submit(std::move(frame), resolution_);
    if (submitted == qr::SubmitStatus::accepted) {
      if (!frames_) first_frame_at_ = now;
      ++frames_;
    }
    if (submitted == qr::SubmitStatus::unavailable) {
      finish("worker_unavailable", now, "Scanner unavailable", "Tap START SCAN to retry.", Tone::error);
    } else if (submitted == qr::SubmitStatus::invalid_frame) {
      finish("invalid_frame", now, "Invalid camera frame", "Check the camera connection and retry.", Tone::error);
    }
  }

 private:
  using Tone = hmi::diagnostics::QrProbeScreen::Tone;

  [[nodiscard]] unsigned scan_width() const noexcept { return static_cast<unsigned>(resolution_); }

  void toggle_resolution() noexcept {
    if (active_) return;
    resolution_ = resolution_ == qr::ScanResolution::standard
        ? qr::ScanResolution::high : qr::ScanResolution::standard;
    screen_.set_resolution(scan_width());
  }

  static const char* camera_error(camera::CameraError error) noexcept {
    switch (error) {
      case camera::CameraError::unsupported:
      case camera::CameraError::probe_failed: return "Camera not detected. Check the sensor and cable.";
      case camera::CameraError::stream_failed: return "The camera stream could not start.";
      case camera::CameraError::frame_timeout: return "The camera did not deliver its first frame.";
      case camera::CameraError::out_of_memory: return "Not enough memory to start the camera.";
      case camera::CameraError::format_unsupported: return "The camera output format is unsupported.";
      case camera::CameraError::none: return "";
    }
    return "Tap START SCAN to retry.";
  }

  void timeout(unsigned long now) noexcept {
    if (invalid_) {
      finish("timeout", now, "QR format invalid",
             "A QR was read. Use the GO test QR.", Tone::error);
    } else if (unreadable_) {
      finish("timeout", now, "QR unreadable",
             "A QR was found. Check sharpness and glare.", Tone::error);
    } else if (multiple_) {
      finish("timeout", now, "Multiple QR codes",
             "Show only one QR inside the blue frame.", Tone::error);
    } else if (no_code_) {
      finish("timeout", now, "No QR detected",
             "Fill the blue frame with a sharp test QR.", Tone::error);
    } else {
      finish("timeout", now, "No scan result",
             "Check the camera connection and retry.", Tone::error);
    }
  }

  void start(unsigned long now) noexcept {
    if (!camera_ || !scanner_) {
      screen_.report("Camera unavailable", "Check the camera connection and reboot.", Tone::error);
      return;
    }
    if (!screen_.has_preview_buffer()) {
      screen_.report("Preview unavailable", "Not enough memory for the camera preview.", Tone::error);
      return;
    }
    if (++token_ == 0) ++token_;
    if (!camera_->request_start(token_)) {
      screen_.report("Camera busy", "Tap START SCAN to retry.", Tone::error);
      return;
    }
    active_ = true;
    started_at_ = now;
    last_frame_at_ = now;
    frames_ = 0;
    no_code_ = unreadable_ = invalid_ = multiple_ = local_matches_ = 0;
    screen_.set_scanning(true);
    screen_.progress(0, 0);
    screen_.detections(0, 0, 0, 0);
    screen_.report("Starting camera", "Waiting for the first frame...");
    Serial.println("[qr-probe] started");
  }

  void cancel(unsigned long now) noexcept {
    if (active_) finish("cancelled", now, "Scan cancelled", "Tap START SCAN to retry.");
  }

  void finish(const char* reason, unsigned long now, const char* title, const char* detail,
              Tone tone = Tone::neutral) noexcept {
    scanner_->cancel();
    camera_->stop();
    active_ = preview_ready_ = false;
    screen_.set_scanning(false);
    screen_.progress(frames_, (now - started_at_) / 1000U);
    screen_.report(title, detail, tone);
    Serial.printf("[qr-probe] %s scan=%u ms=%lu scan_ms=%lu frames=%u no_qr=%u unreadable=%u invalid=%u multi=%u local=%u internal=%zu psram=%zu\n",
                  reason, scan_width(), now - started_at_, frames_ ? now - first_frame_at_ : 0UL,
                  frames_, no_code_, unreadable_, invalid_, multiple_,
                  local_matches_, heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  }

  camera::CameraPort* camera_ = nullptr;
  qr::Scanner* scanner_ = nullptr;
  hmi::diagnostics::QrProbeScreen screen_;
  unsigned long started_at_ = 0;
  unsigned long last_frame_at_ = 0;
  unsigned long first_frame_at_ = 0;
  std::uint32_t token_ = 0;
  unsigned frames_ = 0;
  unsigned no_code_ = 0;
  unsigned unreadable_ = 0;
  unsigned invalid_ = 0;
  unsigned multiple_ = 0;
  unsigned local_matches_ = 0;
  qr::ScanResolution resolution_ = qr::ScanResolution::standard;
  bool active_ = false;
  bool preview_ready_ = false;
};

}  // namespace hmi::platform
