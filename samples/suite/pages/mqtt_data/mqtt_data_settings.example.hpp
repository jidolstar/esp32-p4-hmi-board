#pragma once

#include <cstdint>

namespace hmi::samples::suite::mqtt_data::local {

// 실기기용 mqtt_data_settings.local.hpp에서 브로커의 LAN IP 또는 DNS 이름을 설정한다.
inline constexpr char kHost[] = "";
inline constexpr std::uint16_t kPort = 18883;
inline constexpr char kSubscribeTopic[] = "hmi-test/device-01/+";
inline constexpr char kPublishTopic[] = "hmi-test/device-01/command";
inline constexpr char kUsername[] = "";
inline constexpr char kPassword[] = "";

}  // namespace hmi::samples::suite::mqtt_data::local
