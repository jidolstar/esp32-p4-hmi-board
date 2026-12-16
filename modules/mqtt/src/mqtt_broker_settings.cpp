#include "hmi/mqtt/mqtt_broker_settings.hpp"

#include <algorithm>

namespace hmi::mqtt {
namespace {

bool valid_filter(std::string_view filter) noexcept {
  for (auto index = filter.find_first_of("+#"); index != std::string_view::npos;
       index = filter.find_first_of("+#", index + 1)) {
    const bool last = index + 1 == filter.size();
    if ((index != 0 && filter[index - 1] != '/') ||
        (!last && (filter[index] == '#' || filter[index + 1] != '/'))) return false;
  }
  return !filter.empty();
}

bool allowed_topic_bytes(std::string_view topic) noexcept {
  return std::none_of(topic.begin(), topic.end(), [](unsigned char byte) {
    return byte < 0x20 || byte == 0x7f;
  });
}

bool valid_values(std::string_view address, std::uint16_t port, std::string_view filter,
                  std::string_view publication) noexcept {
  constexpr std::string_view host_chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-_";
  return !address.empty() && address.size() < kMqttHostCapacity && port != 0 &&
         address.find_first_not_of(host_chars) == std::string_view::npos &&
         filter.size() < kMqttTopicCapacity && publication.size() < kMqttTopicCapacity &&
         allowed_topic_bytes(filter) && allowed_topic_bytes(publication) && valid_filter(filter) &&
         publication.find_first_of("+#") == std::string_view::npos;
}

}  // namespace

bool MqttBrokerSettings::assign(std::string_view address, std::uint16_t broker_port,
                                std::string_view filter, std::string_view publish_topic) noexcept {
  if (!valid_values(address, broker_port, filter, publish_topic)) return false;
  MqttBrokerSettings candidate;
  candidate.port_low = static_cast<std::uint8_t>(broker_port);
  candidate.port_high = static_cast<std::uint8_t>(broker_port >> 8U);
  std::copy(address.begin(), address.end(), candidate.host.begin());
  std::copy(filter.begin(), filter.end(), candidate.subscription.begin());
  std::copy(publish_topic.begin(), publish_topic.end(), candidate.publication.begin());
  *this = candidate;
  return true;
}

bool MqttBrokerSettings::valid() const noexcept {
  return schema == version && host.back() == '\0' && subscription.back() == '\0' &&
         publication.back() == '\0' && valid_values(host.data(), port(), subscription.data(), publication.data());
}

bool MqttBrokerSettings::equals(const MqttBrokerSettings& other) const noexcept {
  return schema == other.schema && port() == other.port() && host == other.host &&
         subscription == other.subscription && publication == other.publication;
}

}  // namespace hmi::mqtt
