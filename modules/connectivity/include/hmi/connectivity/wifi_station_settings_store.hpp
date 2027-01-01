#pragma once

#include <cstdint>

#include "hmi/connectivity/connectivity_types.hpp"

namespace hmi::connectivity {

enum class WifiStationSettingsLoadStatus : std::uint8_t {
  loaded = 0,
  not_found,
  invalid,
  storage_error,
};

/** 최근 성공 순으로 정렬한 단일 저장 단위다. 수동 해제 시 첫 항목도 자동 연결하지 않는다. */
struct WifiStationHistory {
  static constexpr std::size_t capacity = 5;
  std::uint16_t schema = 2;
  std::uint8_t count = 0;
  std::uint8_t automatic = 1;
  WifiStationCredential entries[capacity]{};
  std::uint32_t checksum = 0;
};
static_assert(sizeof(WifiStationHistory) == 508U);

/** 저장 정책은 공통으로 유지하고 호스트는 기존 단일 기록의 변환과 일괄 I/O만 담당한다. */
class WifiStationSettingsStore {
 public:
  virtual ~WifiStationSettingsStore() = default;
  WifiStationSettingsLoadStatus load(WifiStationCredential& output, bool* automatic = nullptr);
  bool lookup(const char* ssid, std::size_t length, WifiStationCredential& output);
  bool save(const WifiStationCredential& credential);
  bool disable_auto_connect();
  virtual bool erase() = 0;

 protected:
  virtual WifiStationSettingsLoadStatus read_history(WifiStationHistory& history) = 0;
  virtual bool write_history(const WifiStationHistory& history) = 0;
  static void seal(WifiStationHistory& history) noexcept;

 private:
  WifiStationSettingsLoadStatus read_valid(WifiStationHistory& history);
};

}  // namespace hmi::connectivity
