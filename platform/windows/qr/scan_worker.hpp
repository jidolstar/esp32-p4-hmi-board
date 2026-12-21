#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>

#include "hmi/qr/scanner.hpp"

namespace hmi::platform {

/** 호스트가 소유하는 QR 작업자다. 첫 요청에 시작하고 종료 시 scanner보다 먼저 join한다. */
class QrScanWorker {
 public:
  ~QrScanWorker() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      shutdown_ = true;
    }
    ready_.notify_one();
    if (worker_.joinable()) worker_.join();
  }
  [[nodiscard]] qr::Scanner& scanner() noexcept { return scanner_; }

 private:
  static bool dispatch(void* context) noexcept {
    auto& worker = *static_cast<QrScanWorker*>(context);
    if (!worker.worker_.joinable()) {
      try {
        worker.worker_ = std::thread(&QrScanWorker::run, &worker);
      } catch (const std::system_error&) {
        return false;
      }
    }
    {
      std::lock_guard<std::mutex> lock(worker.mutex_);
      worker.pending_ = true;
    }
    worker.ready_.notify_one();
    return true;
  }

  void run() noexcept {
    for (;;) {
      {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return pending_ || shutdown_; });
        if (shutdown_) return;
        pending_ = false;
      }
      scanner_.run_pending();
    }
  }

  qr::Scanner scanner_{this, dispatch};
  std::mutex mutex_;
  std::condition_variable ready_;
  std::thread worker_;
  bool pending_ = false;
  bool shutdown_ = false;
};

}  // namespace hmi::platform
