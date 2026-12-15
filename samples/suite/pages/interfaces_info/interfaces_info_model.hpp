#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "generated/text_catalog.hpp"

namespace hmi::samples::suite {

struct InterfaceTopic {
  generated::TextId title;
  generated::TextId summary;
  generated::TextId connection;
  generated::TextId usage;
};

inline constexpr std::size_t kInterfaceTopicCount = 10U;

/** 두 호스트가 공유하는 V3 안내 항목을 프로그램 수명의 읽기 전용 참조로 제공한다. */
const std::array<InterfaceTopic, kInterfaceTopicCount>& interface_topics() noexcept;

/** 목록과 상세 전환을 관리한다. 선택 인덱스만 보유하며 위젯과 카탈로그는 페이지가 참조한다. */
class InterfacesInfoModel {
 public:
  void set_board(const char* board_id) noexcept;
  [[nodiscard]] generated::TextId intro() const noexcept;
  [[nodiscard]] std::size_t topic_count() const noexcept;
  [[nodiscard]] const InterfaceTopic& topic(std::size_t index) const noexcept;
  bool open(std::size_t index) noexcept;
  bool back_to_list() noexcept;
  [[nodiscard]] const InterfaceTopic* selected() const noexcept;

 private:
  std::uint8_t selected_index_ = kInterfaceTopicCount;
  bool seven_inch_ = false;
};

static_assert(sizeof(InterfacesInfoModel) <= 2U);

}  // namespace hmi::samples::suite
