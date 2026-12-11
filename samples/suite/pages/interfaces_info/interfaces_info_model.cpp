#include "pages/interfaces_info/interfaces_info_model.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;

// 단자와 지원 범위의 근거는 _plan/2026-12/20261210_004_InterfacesInfoPort.md에 정리한다.
constexpr std::array<InterfaceTopic, kInterfaceTopicCount> kTopics{{
    {TextId::interfaces_usb_hs_title, TextId::interfaces_usb_hs_summary,
     TextId::interfaces_usb_hs_connection, TextId::interfaces_usb_hs_usage},
    {TextId::interfaces_usb_fs_title, TextId::interfaces_usb_fs_summary,
     TextId::interfaces_usb_fs_connection, TextId::interfaces_usb_fs_usage},
    {TextId::interfaces_uart_title, TextId::interfaces_uart_summary,
     TextId::interfaces_uart_connection, TextId::interfaces_uart_usage},
    {TextId::interfaces_sd_title, TextId::interfaces_sd_summary,
     TextId::interfaces_sd_connection, TextId::interfaces_sd_usage},
    {TextId::interfaces_wifi_title, TextId::interfaces_wifi_summary,
     TextId::interfaces_wifi_connection, TextId::interfaces_wifi_usage},
    {TextId::interfaces_expansion_title, TextId::interfaces_expansion_summary,
     TextId::interfaces_expansion_connection, TextId::interfaces_expansion_usage},
    {TextId::interfaces_display_title, TextId::interfaces_display_summary,
     TextId::interfaces_display_connection, TextId::interfaces_display_usage},
    {TextId::interfaces_audio_title, TextId::interfaces_audio_summary,
     TextId::interfaces_audio_connection, TextId::interfaces_audio_usage},
    {TextId::interfaces_rtc_title, TextId::interfaces_rtc_summary,
     TextId::interfaces_rtc_connection, TextId::interfaces_rtc_usage},
    {TextId::interfaces_camera_title, TextId::interfaces_camera_summary,
     TextId::interfaces_camera_connection, TextId::interfaces_camera_usage},
}};

}  // namespace

const std::array<InterfaceTopic, kInterfaceTopicCount>& interface_topics() noexcept {
  return kTopics;
}

bool InterfacesInfoModel::open(const std::size_t index) noexcept {
  if (index >= kTopics.size()) {
    return false;
  }
  selected_index_ = static_cast<std::uint8_t>(index);
  return true;
}

bool InterfacesInfoModel::back_to_list() noexcept {
  if (selected_index_ == kTopics.size()) {
    return false;
  }
  selected_index_ = kTopics.size();
  return true;
}

const InterfaceTopic* InterfacesInfoModel::selected() const noexcept {
  return selected_index_ < kTopics.size() ? &kTopics[selected_index_] : nullptr;
}

}  // namespace hmi::samples::suite
