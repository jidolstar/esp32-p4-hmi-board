#pragma once

#include <memory>

namespace hmi::boards::jc8012p4a1 {

/**
 * LCD, 터치, LVGL 포트를 펌웨어 실행 동안 소유하는 보드 진입점이다.
 * 호스트는 같은 태스크에서 초기화하고 구동하며, 앱을 먼저 정리한다.
 */
class Board {
 public:
  Board();
  ~Board();
  Board(const Board &) = delete;
  Board &operator=(const Board &) = delete;

  bool begin();
  void tick();

 private:
  struct Runtime;
  std::unique_ptr<Runtime> runtime_;
};

}  // namespace hmi::boards::jc8012p4a1
