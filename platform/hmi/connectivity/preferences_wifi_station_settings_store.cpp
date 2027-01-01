#include "connectivity/preferences_wifi_station_settings_store.hpp"

#include <Preferences.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

#include "hmi/connectivity/wifi_station_settings.hpp"
#include <esp_log.h>

namespace hmi::platform::connectivity {
namespace {

constexpr char kTag[] = "wifi-settings";
constexpr char kCredentialKey[] = "wifi_cred";
constexpr std::uint32_t kRecordMagic = 0x41545357U;  // "WSTA"
constexpr std::uint16_t kRecordSchema = 1U;

/** padding까지 zero-init한 뒤 checksum하는 단일 NVS blob이다. */
struct WifiStationSettingsRecord {
  std::uint32_t magic = kRecordMagic;
  std::uint16_t schema = kRecordSchema;
  std::uint16_t reserved = 0U;
  hmi::connectivity::WifiStationCredential credential{};
  std::uint32_t checksum = 0U;
};

static_assert(sizeof(WifiStationSettingsRecord) <= 128U,
              "Wi-Fi NVS record must remain bounded");

void clear_record(WifiStationSettingsRecord& record) noexcept {
  auto* bytes = reinterpret_cast<volatile unsigned char*>(&record);
  for (std::size_t index = 0U; index < sizeof(record); ++index) {
    bytes[index] = 0U;
  }
}

std::uint32_t record_checksum(
    const WifiStationSettingsRecord& record) noexcept {
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(&record);
  constexpr std::size_t checked_size =
      offsetof(WifiStationSettingsRecord, checksum);
  std::uint32_t hash = 2166136261U;
  for (std::size_t index = 0U; index < checked_size; ++index) {
    hash = (hash ^ bytes[index]) * 16777619U;
  }
  return hash;
}

bool valid_record(const WifiStationSettingsRecord& record) noexcept {
  return record.magic == kRecordMagic && record.schema == kRecordSchema &&
         record.checksum == record_checksum(record) &&
         hmi::connectivity::validate_wifi_station_credential(
             record.credential,
             hmi::connectivity::CredentialInputSource::service_tool) ==
             hmi::connectivity::CredentialValidationError::none;
}

}  // namespace

PreferencesWifiStationSettingsStore::PreferencesWifiStationSettingsStore(
    const char* nvs_namespace) noexcept
    : nvs_namespace_(nvs_namespace),
      valid_(nvs_namespace != nullptr && nvs_namespace[0] != '\0' &&
             std::strlen(nvs_namespace) <= 15U) {}

hmi::connectivity::WifiStationSettingsLoadStatus
PreferencesWifiStationSettingsStore::read_history(History& history) {
  if (!valid_) {
    return hmi::connectivity::WifiStationSettingsLoadStatus::storage_error;
  }
  Preferences preferences;
  if (!preferences.begin(nvs_namespace_, false)) {
    ESP_LOGE(kTag, "credential NVS open failed");
    return hmi::connectivity::WifiStationSettingsLoadStatus::storage_error;
  }
  const std::size_t stored_size = preferences.getBytesLength(kCredentialKey);
  if (stored_size == 0U) {
    preferences.end();
    return hmi::connectivity::WifiStationSettingsLoadStatus::not_found;
  }
  if (stored_size == sizeof(History)) {
    const auto bytes = preferences.getBytes(kCredentialKey, &history, sizeof(history));
    preferences.end();
    return bytes == sizeof(history) ? hmi::connectivity::WifiStationSettingsLoadStatus::loaded
                                    : hmi::connectivity::WifiStationSettingsLoadStatus::storage_error;
  }
  // 기존 단일 기록은 읽기만 하고 다음 연결 성공 시 같은 키에 이력으로 저장한다.
  if (stored_size != sizeof(WifiStationSettingsRecord)) {
    preferences.end();
    ESP_LOGE(kTag, "credential record size invalid bytes=%u",
                  static_cast<unsigned>(stored_size));
    return hmi::connectivity::WifiStationSettingsLoadStatus::invalid;
  }

  WifiStationSettingsRecord record{};
  const bool read = preferences.getBytes(kCredentialKey, &record,
                                         sizeof(record)) == sizeof(record);
  preferences.end();
  if (!read) {
    clear_record(record);
    return hmi::connectivity::WifiStationSettingsLoadStatus::storage_error;
  }
  if (!valid_record(record)) {
    clear_record(record);
    ESP_LOGE(kTag, "credential record validation failed");
    return hmi::connectivity::WifiStationSettingsLoadStatus::invalid;
  }
  history.entries[0] = record.credential;
  history.count = 1;
  seal(history);
  clear_record(record);
  return hmi::connectivity::WifiStationSettingsLoadStatus::loaded;
}

bool PreferencesWifiStationSettingsStore::write_history(const History& history) {
  if (!valid_) return false;
  std::unique_ptr<History> readback(new (std::nothrow) History{});
  if (!readback) return false;
  Preferences preferences;
  if (!preferences.begin(nvs_namespace_, false)) return false;
  const bool verified =
      preferences.putBytes(kCredentialKey, &history, sizeof(history)) == sizeof(history) &&
      preferences.getBytes(kCredentialKey, readback.get(), sizeof(history)) == sizeof(history) &&
      std::memcmp(readback.get(), &history, sizeof(history)) == 0;
  preferences.end();
  for (auto& entry : readback->entries) hmi::connectivity::clear_wifi_station_credential(entry);
  if (!verified) {
    ESP_LOGE(kTag, "credential NVS write/readback failed");
  }
  return verified;
}

bool PreferencesWifiStationSettingsStore::erase() {
  if (!valid_) {
    return false;
  }
  Preferences preferences;
  if (!preferences.begin(nvs_namespace_, false)) {
    ESP_LOGE(kTag, "credential NVS open failed while erasing");
    return false;
  }
  const bool erased =
      !preferences.isKey(kCredentialKey) || preferences.remove(kCredentialKey);
  preferences.end();
  if (!erased) {
    ESP_LOGE(kTag, "credential NVS erase failed");
  }
  return erased;
}

}  // namespace hmi::platform::connectivity
