#include "hmi/goapi/visibility_set.hpp"

#include <cstring>
#include <memory>
#include <new>

namespace hmi::goapi {
namespace {

// 저장 문자열 버퍼다. UI task stack을 아끼려고 load·save 동안만 heap에 둔다.
constexpr std::size_t kBufferSize = hmi::settings::kTextSettingValueMaxLength + 1U;

}  // namespace

std::uint32_t VisibilitySet::hash(const char *point_id) noexcept {
  if (point_id == nullptr || point_id[0] == '\0') {
    return 0U;
  }
  std::uint32_t value = 2166136261U;
  for (const char *cursor = point_id; *cursor != '\0'; ++cursor) {
    value ^= static_cast<std::uint8_t>(*cursor);
    value *= 16777619U;
  }
  // 0은 빈 id 표시로 쓰므로 실제 해시가 0이면 1로 옮긴다.
  return value == 0U ? 1U : value;
}

std::size_t VisibilitySet::find(std::uint32_t value) const noexcept {
  for (std::size_t index = 0U; index < count_; ++index) {
    if (hashes_[index] == value) {
      return index;
    }
  }
  return count_;
}

bool VisibilitySet::insert(std::uint32_t value) noexcept {
  if (value == 0U || find(value) < count_) {
    return true;
  }
  if (count_ == hashes_.size()) {
    return false;
  }
  hashes_[count_++] = value;
  return true;
}

bool VisibilitySet::hidden(const char *point_id) const noexcept {
  const std::uint32_t value = hash(point_id);
  return value != 0U && find(value) < count_;
}

bool VisibilitySet::set_hidden(const char *point_id, bool hidden) noexcept {
  const std::uint32_t value = hash(point_id);
  if (value == 0U) {
    return false;
  }
  const std::size_t index = find(value);
  if (hidden) {
    if (index < count_) {
      return true;
    }
    if (!insert(value)) {
      return false;
    }
  } else {
    if (index == count_) {
      return true;
    }
    // 순서는 의미가 없으므로 마지막 값을 빈자리로 옮긴다.
    hashes_[index] = hashes_[count_ - 1U];
    hashes_[--count_] = 0U;
  }
  ++revision_;
  return true;
}

void VisibilitySet::clear() noexcept {
  if (count_ == 0U) {
    return;
  }
  hashes_.fill(0U);
  count_ = 0U;
  ++revision_;
}

bool VisibilitySet::load(const hmi::settings::TextSettingsPort &port) noexcept {
  if (!port.valid()) {
    return false;
  }
  std::unique_ptr<char[]> buffer(new (std::nothrow) char[kBufferSize]);
  if (!buffer) {
    return false;
  }
  if (setting_key_ == nullptr ||
      !port.load(port.context, setting_key_, buffer.get(), kBufferSize)) {
    // 저장값이 없으면 기본값(모두 표시)이다.
    return true;
  }
  hashes_.fill(0U);
  count_ = 0U;
  char *line = buffer.get();
  while (line != nullptr && *line != '\0') {
    char *next = std::strchr(line, '\n');
    if (next != nullptr) {
      *next++ = '\0';
    }
    if (!insert(hash(line))) {
      break;
    }
    line = next;
  }
  ++revision_;
  return true;
}

bool VisibilitySet::save(const hmi::settings::TextSettingsPort &port,
                         const hmi::goapi::Catalog &catalog, std::size_t count,
                         IdAt id_at) const noexcept {
  if (!port.valid() || setting_key_ == nullptr) {
    return false;
  }
  std::unique_ptr<char[]> buffer(new (std::nothrow) char[kBufferSize]);
  if (!buffer) {
    return false;
  }
  std::size_t used = 0U;
  buffer[0] = '\0';
  for (std::size_t index = 0U; index < count; ++index) {
    const char *id = id_at(catalog, index);
    if (!hidden(id)) {
      continue;
    }
    const std::size_t length = std::strlen(id);
    // id + 줄바꿈 + 종료 문자가 들어가야 한다.
    if (used + length + 2U > kBufferSize) {
      return false;
    }
    std::memcpy(buffer.get() + used, id, length);
    used += length;
    buffer[used++] = '\n';
    buffer[used] = '\0';
  }
  return port.save(port.context, setting_key_, buffer.get());
}

bool VisibilitySet::save_points(const hmi::settings::TextSettingsPort &port,
                                const hmi::goapi::Catalog &catalog) const noexcept {
  return save(port, catalog, catalog.point_count,
              [](const hmi::goapi::Catalog &data, std::size_t index) noexcept -> const char * {
                return data.points[index].id;
              });
}

bool VisibilitySet::save_sites(const hmi::settings::TextSettingsPort &port,
                               const hmi::goapi::Catalog &catalog) const noexcept {
  return save(port, catalog, catalog.site_count,
              [](const hmi::goapi::Catalog &data, std::size_t index) noexcept -> const char * {
                return data.sites[index].id;
              });
}

}  // namespace hmi::goapi
