#include "connectivity/windows_wifi_station_settings_store.hpp"

#include <windows.h>
#include <wincred.h>

#include <array>
#include <cstdio>
#include <cstring>

#include "hmi/connectivity/wifi_station_settings.hpp"

namespace hmi::platform::connectivity {
namespace {

using namespace hmi::connectivity;
constexpr std::uint8_t kSchema = 1;
// 버전·두 길이 다음에 SSID와 비밀번호를 이어서 저장한다. 구조체의 padding은 저장하지 않는다.
constexpr std::size_t kHeaderSize = 3U;
constexpr std::size_t kPayloadCapacity = kHeaderSize + kMaximumSsidBytes + kMaximumPasswordBytes;
static_assert(kPayloadCapacity <= CRED_MAX_CREDENTIAL_BLOB_SIZE);

bool decode(const std::uint8_t* data, std::size_t size, WifiStationCredential& output) noexcept {
  if (!data || size < kHeaderSize || data[0] != kSchema) return false;
  const std::size_t ssid_length = data[1];
  const std::size_t password_length = data[2];
  if (kHeaderSize + ssid_length + password_length != size) return false;
  return make_wifi_station_credential(data + kHeaderSize, ssid_length,
      data + kHeaderSize + ssid_length, password_length, CredentialInputSource::service_tool,
      output) == CredentialValidationError::none;
}

}  // namespace

WindowsWifiStationSettingsStore::WindowsWifiStationSettingsStore(const char* profile_id) noexcept {
  if (!profile_id || !*profile_id) return;
  const int length = std::snprintf(target_, sizeof(target_), "HMI/%s/WIFI_STATION", profile_id);
  if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(target_)) target_[0] = '\0';
}

WifiStationSettingsLoadStatus WindowsWifiStationSettingsStore::load(WifiStationCredential& output) {
  if (!target_[0]) return WifiStationSettingsLoadStatus::storage_error;
  PCREDENTIALA entry = nullptr;
  if (!CredReadA(target_, CRED_TYPE_GENERIC, 0, &entry)) {
    return GetLastError() == ERROR_NOT_FOUND ? WifiStationSettingsLoadStatus::not_found :
        WifiStationSettingsLoadStatus::storage_error;
  }

  const bool valid = decode(entry->CredentialBlob, entry->CredentialBlobSize, output);
  if (entry->CredentialBlob) SecureZeroMemory(entry->CredentialBlob, entry->CredentialBlobSize);
  CredFree(entry);
  return valid ? WifiStationSettingsLoadStatus::loaded : WifiStationSettingsLoadStatus::invalid;
}

bool WindowsWifiStationSettingsStore::save(const WifiStationCredential& credential) {
  if (!target_[0] || validate_wifi_station_credential(credential, CredentialInputSource::service_tool) !=
      CredentialValidationError::none) return false;

  std::array<std::uint8_t, kPayloadCapacity> payload{kSchema, credential.ssid_length, credential.password_length};
  std::memcpy(payload.data() + kHeaderSize, credential.ssid, credential.ssid_length);
  std::memcpy(payload.data() + kHeaderSize + credential.ssid_length, credential.password, credential.password_length);

  CREDENTIALA entry{};
  entry.Type = CRED_TYPE_GENERIC;
  entry.TargetName = target_;
  entry.CredentialBlob = payload.data();
  entry.CredentialBlobSize = static_cast<DWORD>(kHeaderSize + credential.ssid_length + credential.password_length);
  entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
  const bool saved = CredWriteA(&entry, 0) != FALSE;
  SecureZeroMemory(payload.data(), payload.size());
  return saved;
}

bool WindowsWifiStationSettingsStore::erase() {
  return target_[0] && (CredDeleteA(target_, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND);
}

}  // namespace hmi::platform::connectivity
