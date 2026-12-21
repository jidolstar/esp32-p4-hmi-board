#pragma once

#include "hmi/goapi/go_data_service.hpp"
#include "i18n/catalog.hpp"

namespace hmi::apps::go {

inline generated::TextId connection_status(const goapi::GoDataService *data) noexcept {
  using generated::TextId;
  using goapi::FetchError;
  using goapi::FetchState;
  if (!data || !data->available()) return TextId::monitor_status_error;
  const auto &catalog = data->catalog_status();
  const auto &latest = data->latest_status();
  const auto &status = !data->configured() ? data->reachability_status() :
      catalog.state == FetchState::failed ? catalog : latest;
  switch (status.state) {
    case FetchState::waiting_network: return TextId::monitor_status_offline;
    case FetchState::failed:
      switch (status.error) {
        case FetchError::unauthorized:
          return status.http_status == 403 || !data->configured() ?
              TextId::monitor_status_forbidden : TextId::monitor_status_auth;
        case FetchError::network: return TextId::monitor_status_unreachable;
        case FetchError::tls: return TextId::monitor_status_tls;
        case FetchError::timeout: return TextId::monitor_status_timeout;
        case FetchError::server: return TextId::monitor_status_server;
        default: return TextId::monitor_status_error;
      }
    default: break;
  }
  if (!data->configured() && status.state == FetchState::ready) return TextId::monitor_status_setup;
  return data->connection_verified() ? TextId::monitor_status_ready : TextId::monitor_status_loading;
}

// 7인치 원본처럼 장치의 서버 시각을 기준으로 수신 시각의 경과를 판정한다.
inline bool delayed(goapi::KstSeconds received, goapi::KstSeconds now) noexcept {
  return now > 0 && received > 0 && now - received >= 10 * 60;
}

inline bool delayed(const goapi::Reading &reading, goapi::KstSeconds now) noexcept {
  return delayed(reading.received_at, now);
}

}  // namespace hmi::apps::go
