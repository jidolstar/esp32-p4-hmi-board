#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "hmi/ui/embedded_file.h"

namespace hmi::ui {

struct FontAsset {
  const char* relative_path = nullptr;
  std::uint32_t size_bytes = 0U;
  std::uint32_t crc32 = 0U;
};

struct FontRange {
  std::uint32_t first = 0U;
  std::uint32_t last = 0U;
  std::uint8_t asset_index = 0U;
};

struct FontManifestView {
  const FontAsset* assets = nullptr;
  std::size_t asset_count = 0U;
  const FontRange* ranges = nullptr;
  std::size_t range_count = 0U;
  std::uint32_t replacement_codepoint = 0U;
};

struct FontAssetLoader {
  using Load = lv_font_t* (*)(void* context, const char* relative_path,
                              std::uint32_t size_bytes,
                              std::uint32_t crc32) noexcept;
  using Free = void (*)(void* context, lv_font_t* font) noexcept;

  void* context = nullptr;
  Load load = nullptr;
  Free free = nullptr;
};

enum class FontResolveStatus : std::uint8_t {
  ok,
  missing_glyph,
  invalid_manifest,
  load_failed,
  cache_full,
};

struct FontResolution {
  FontResolveStatus status = FontResolveStatus::invalid_manifest;
  const lv_font_t* font = nullptr;
  std::uint32_t rendered_codepoint = 0U;
  std::uint8_t asset_index = 0U;
};

/**
 * 분할 사용자 글꼴을 필요할 때만 읽고 page 수명 동안 보관하는 bounded repository다.
 *
 * manifest와 loader context는 repository보다 오래 살아야 한다. 로드된 font와 backing
 * data는 reset 또는 소멸 때까지 유지되므로 이를 참조하는 LVGL widget을 먼저 삭제해야
 * 한다. 전체 한글 글꼴을 시작 시 올리지 않고 실제 조회된 block만 page 수명 동안 보관한다.
 */
class FontRepository {
 public:
  static constexpr std::size_t kMaxCachedFonts = 176U;

  FontRepository() = default;
  FontRepository(const FontRepository&) = delete;
  FontRepository& operator=(const FontRepository&) = delete;
  ~FontRepository();

  bool initialize(FontManifestView manifest, FontAssetLoader loader) noexcept;
  /**
   * 분할 글꼴 자산을 읽지 못했을 때 대신 쓸 내장 글꼴을 정한다(예: SD 자산이 없는 첫 부팅).
   * 대체 글꼴에 있는 글자만 대신 그리며 상태는 ok다. 없는 글자는 원래 실패 상태를 돌려준다.
   * initialize 다음에 호출하며 reset이 지운다. 글꼴은 repository보다 오래 살아야 한다.
   */
  void set_fallback(const lv_font_t* font) noexcept { fallback_ = font; }
  [[nodiscard]] const lv_font_t* fallback() const noexcept { return fallback_; }
  void reset() noexcept;
  [[nodiscard]] FontResolution resolve(std::uint32_t codepoint) noexcept;
  [[nodiscard]] std::size_t loaded_count() const noexcept { return loaded_count_; }
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }

 private:
  struct CacheEntry {
    std::uint8_t asset_index = 0U;
    lv_font_t* font = nullptr;
  };

  [[nodiscard]] const FontRange* find_range(std::uint32_t codepoint) const noexcept;
  [[nodiscard]] lv_font_t* load_asset(std::uint8_t asset_index,
                                      FontResolveStatus& status) noexcept;

  FontManifestView manifest_{};
  FontAssetLoader loader_{};
  CacheEntry* cache_ = nullptr;
  const lv_font_t* fallback_ = nullptr;
  // 읽기에 실패한 자산 index다. 같은 수명 동안 SD를 반복해서 열지 않는다.
  std::array<std::uint8_t, (kMaxCachedFonts + 7U) / 8U> failed_{};
  std::size_t cache_capacity_ = 0U;
  std::size_t loaded_count_ = 0U;
  bool initialized_ = false;
};

static_assert(sizeof(FontRepository) <= 176U,
              "FontRepository must keep its bounded cache index off the page object");

/**
 * LVGL file 경로의 작은 font BIN을 한 번에 읽고 CRC를 확인한 뒤 memory FS에서 파싱한다.
 *
 * 입력 callback stack에는 파일 buffer를 두지 않으며 최대 32KiB만 checked heap에
 * 할당한다. LVGL thread에서만 동기 호출해야 한다.
 */
[[nodiscard]] lv_font_t* load_binary_font_file(const char* path,
                                                std::uint32_t size_bytes,
                                                std::uint32_t expected_crc32) noexcept;

/**
 * 메모리(예: 펌웨어 Flash의 상수 배열)에 있는 font BIN의 CRC를 확인하고 파싱한다.
 *
 * bitmap과 descriptor는 LVGL heap으로 복사되므로 반환 뒤 `bytes`를 계속 둘 필요는 없다.
 * 반환한 font는 lv_font_free로 해제한다. LVGL thread에서만 동기 호출해야 한다.
 */
[[nodiscard]] lv_font_t* load_binary_font_memory(const std::uint8_t* bytes,
                                                  std::uint32_t size_bytes,
                                                  std::uint32_t expected_crc32) noexcept;

/**
 * manifest 순서대로 각 자산의 (크기, CRC32)를 FNV-1a 32-bit로 요약한다.
 *
 * tools/assets/embed/embed_manifest_files.py가 내장 표 header의 `*_DIGEST`를 같은 식으로
 * 만든다. 앱은 두 값을 static_assert로 대조해 글꼴만 다시 생성하고 내장 표를 갱신하지
 * 않은 build를 막는다.
 */
[[nodiscard]] constexpr std::uint32_t font_manifest_digest(const FontAsset* assets,
                                                         std::size_t count) noexcept {
  std::uint32_t value = 2166136261U;
  for (std::size_t index = 0U; index < count; ++index) {
    value = static_cast<std::uint32_t>((value ^ assets[index].size_bytes) * 16777619U);
    value = static_cast<std::uint32_t>((value ^ assets[index].crc32) * 16777619U);
  }
  return value;
}

/** firmware에 들어간 파일 표다. 표와 항목은 정적 저장 기간이어야 한다. */
struct EmbeddedFileTable {
  const hmi_ui_embedded_file_t* files = nullptr;
  std::size_t count = 0U;
};

/** 상대 경로가 정확히 같은 항목을 찾는다. 없거나 표가 비었으면 nullptr다. */
[[nodiscard]] const hmi_ui_embedded_file_t* find_embedded_file(
    EmbeddedFileTable table, const char* relative_path) noexcept;

/**
 * firmware 표에서 font BIN을 찾아 크기·CRC를 확인하고 파싱한다(SD를 쓰지 않는다).
 *
 * 경로가 없거나 manifest 크기·CRC와 다르면 nullptr다. 반환한 font는 lv_font_free로
 * 해제하며 LVGL thread에서만 호출한다.
 */
[[nodiscard]] lv_font_t* load_embedded_font(EmbeddedFileTable table,
                                            const char* relative_path,
                                            std::uint32_t size_bytes,
                                            std::uint32_t expected_crc32) noexcept;

}  // namespace hmi::ui
