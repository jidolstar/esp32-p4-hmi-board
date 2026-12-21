#pragma once

#include <windows.h>
#include <wincred.h>
#include <cstdio>
#include <cstring>

#include "hmi/goapi/api_key_store.hpp"

namespace hmi::platform::windows::http {

inline bool api_key_target(const char *profile, char (&target)[96]) noexcept {
  if (!profile) return false;
  const int size = std::snprintf(target, sizeof(target), "HMI/%s/GO_API_KEY", profile);
  return size > 0 && static_cast<std::size_t>(size) < sizeof(target);
}

inline hmi::goapi::ApiKeyStore windows_api_key_store(const char *profile) noexcept {
  using namespace hmi::goapi;
  return {profile,
      [](const char *scope, ApiKey &key) noexcept {
        char target[96];
        PCREDENTIALA credential = nullptr;
        if (!api_key_target(scope, target) || !CredReadA(target, CRED_TYPE_GENERIC, 0, &credential))
          return false;
        const auto size = credential->CredentialBlobSize;
        const auto *data = reinterpret_cast<const char *>(credential->CredentialBlob);
        const bool valid = data && valid_api_key({data, size});
        if (valid) {
          std::memcpy(key.bytes.data(), data, size);
          key.bytes[size] = '\0';
        }
        if (data) SecureZeroMemory(credential->CredentialBlob, size);
        CredFree(credential);
        return valid;
      },
      [](const char *scope, std::string_view key) noexcept {
        char target[96];
        if (!api_key_target(scope, target) || !valid_api_key(key)) return false;
        CREDENTIALA credential{};
        credential.Type = CRED_TYPE_GENERIC;
        credential.TargetName = target;
        credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(key.data()));
        credential.CredentialBlobSize = static_cast<DWORD>(key.size());
        credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
        return CredWriteA(&credential, 0) != FALSE;
      }};
}

}  // namespace hmi::platform::windows::http
