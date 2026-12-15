#pragma once

#include <cstddef>
#include <cstdint>

#include "touch_point.hpp"

class TwoWire;

namespace hmi::boards::jc1060p470c::internal {

/**
 * GT911 초기화와 단일 pointer 좌표 읽기를 소유한다.
 *
 * 공유 I2C의 lifetime은 Board가 소유한다. 이 객체는 Wire를 빌려 쓰며 LVGL이나
 * 화면 객체를 알지 않는다.
 */
class TouchController {
 public:
  explicit TouchController(TwoWire &wire);

  bool begin();
  TouchPoint read();
  TouchPoint last_touch() const;
  /** GT911 보고를 읽어 손가락이 닿아 있는지 반환한다. 읽은 보고는 지워 INT가 idle로 돌아간다. */
  bool touched_now();
  /**
   * 터치가 없을 때 INT pin level(0 또는 1)이다. GT911 INT 출력 방식(edge·level, 극성)과
   * 관계없이 이 반대 level이 새 터치 보고 신호다. `touched_now` 직후에 읽어야 한다.
   */
  int interrupt_idle_level() const;

 private:
  bool write(std::uint16_t reg, std::uint8_t value);
  bool read_reg(std::uint16_t reg, std::uint8_t *data, std::size_t length);
  bool probe(std::uint8_t address);
  void reset_for_primary_address();
  bool read_point(TouchPoint *point);

  TwoWire &wire_;
  TouchPoint last_touch_;
  std::uint8_t address_ = 0;
};

}  // namespace hmi::boards::jc1060p470c::internal
