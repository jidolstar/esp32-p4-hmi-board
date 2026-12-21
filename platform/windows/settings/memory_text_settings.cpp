#include "settings/memory_text_settings.hpp"

#include <cstring>

namespace hmi::platform::settings {
namespace {

bool valid_key(const char* key) noexcept {
  return key != nullptr && key[0] != '\0' &&
         std::strlen(key) <= hmi::settings::kTextSettingKeyMaxLength;
}

}  // namespace

hmi::settings::TextSettingsPort MemoryTextSettings::port() noexcept {
  return {this, &MemoryTextSettings::load, &MemoryTextSettings::save};
}

bool MemoryTextSettings::load(void* context, const char* key, char* output,
                              std::size_t capacity) noexcept {
  auto* self = static_cast<MemoryTextSettings*>(context);
  if (self == nullptr || output == nullptr || capacity == 0U || !valid_key(key)) {
    return false;
  }
  output[0] = '\0';
  for (const Entry& entry : self->entries_) {
    if (entry.used && entry.key == key) {
      if (entry.value.size() + 1U > capacity) {
        return false;
      }
      std::memcpy(output, entry.value.c_str(), entry.value.size() + 1U);
      return true;
    }
  }
  return false;
}

bool MemoryTextSettings::save(void* context, const char* key,
                              const char* value) noexcept {
  auto* self = static_cast<MemoryTextSettings*>(context);
  if (self == nullptr || value == nullptr || !valid_key(key) ||
      std::strlen(value) > hmi::settings::kTextSettingValueMaxLength) {
    return false;
  }
  Entry* free_entry = nullptr;
  try {
    for (Entry& entry : self->entries_) {
      if (entry.used && entry.key == key) {
        entry.value = value;
        return true;
      }
      if (!entry.used && free_entry == nullptr) {
        free_entry = &entry;
      }
    }
    if (free_entry == nullptr) {
      return false;
    }
    free_entry->key = key;
    free_entry->value = value;
    free_entry->used = true;
  } catch (...) {
    // 메모리 부족은 저장 실패로 알린다. 시뮬레이터 상태는 이전 값을 유지한다.
    return false;
  }
  return true;
}

}  // namespace hmi::platform::settings
