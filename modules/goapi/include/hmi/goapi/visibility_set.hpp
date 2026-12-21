#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "hmi/goapi/go_api_types.hpp"
#include "hmi/settings/text_settings_port.hpp"

namespace hmi::goapi {

/**
 * 모니터링 화면에서 숨길 eWave GO 항목(포인트 또는 사이트) id 모음이다. 설정 `표시 데이터`가
 * 바꾸고 모니터링 화면이 읽는다.
 *
 * 앱이 수명 동안 포인트용·사이트용 하나씩 소유한다(heap 한 번 할당). 메모리에는 id의 32-bit
 * 해시만 두고, 저장할 때는 현재 catalog에서 숨긴 id를 줄바꿈으로 이어 쓴다. 그래서 현재
 * catalog에 없는 숨김 항목은 다음 저장 때 사라진다. 기본값은 모두 표시다.
 */
class VisibilitySet {
 public:
  static constexpr std::size_t kCapacity = hmi::goapi::kMaxPoints;
  // 문자열 설정 key다(NVS key 15자 이하).
  static constexpr char kPointSettingKey[] = "mon_hidden";
  static constexpr char kSiteSettingKey[] = "mon_hid_site";

  /** `setting_key`는 정적 문자열이어야 하며 이 객체보다 오래 살아야 한다. */
  explicit VisibilitySet(const char *setting_key) noexcept : setting_key_(setting_key) {}

  /** 저장값을 읽는다. 저장값이 없으면 모두 표시로 두고 true다. 읽기 실패면 false다. */
  bool load(const hmi::settings::TextSettingsPort &port) noexcept;
  /** 현재 catalog의 포인트 중 숨긴 id를 저장한다. 실패해도 메모리 선택은 유지한다. */
  bool save_points(const hmi::settings::TextSettingsPort &port,
                   const hmi::goapi::Catalog &catalog) const noexcept;
  /** 현재 catalog의 사이트 중 숨긴 id를 저장한다. 실패해도 메모리 선택은 유지한다. */
  bool save_sites(const hmi::settings::TextSettingsPort &port,
                  const hmi::goapi::Catalog &catalog) const noexcept;

  [[nodiscard]] bool hidden(const char *id) const noexcept;
  /** 숨김 상태를 바꾼다. 숨길 칸이 모자라면 false다. 바뀌면 revision이 늘어난다. */
  bool set_hidden(const char *id, bool hidden) noexcept;
  void clear() noexcept;
  [[nodiscard]] std::size_t hidden_count() const noexcept { return count_; }
  [[nodiscard]] std::uint32_t revision() const noexcept { return revision_; }
  [[nodiscard]] const char *setting_key() const noexcept { return setting_key_; }

  /** id 해시(FNV-1a 32-bit)다. 빈 id는 0이다. */
  [[nodiscard]] static std::uint32_t hash(const char *id) noexcept;

 private:
  using IdAt = const char *(*)(const hmi::goapi::Catalog &, std::size_t) noexcept;

  bool save(const hmi::settings::TextSettingsPort &port, const hmi::goapi::Catalog &catalog,
            std::size_t count, IdAt id_at) const noexcept;
  [[nodiscard]] std::size_t find(std::uint32_t value) const noexcept;
  bool insert(std::uint32_t value) noexcept;

  const char *setting_key_ = nullptr;
  std::array<std::uint32_t, kCapacity> hashes_{};
  std::size_t count_ = 0U;
  std::uint32_t revision_ = 0U;
};

}  // namespace hmi::goapi
