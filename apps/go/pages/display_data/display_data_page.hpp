#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "generated/text_catalog.hpp"
#include "hmi/goapi/go_data_service.hpp"
#include "hmi/ui/font_repository.hpp"
#include "hmi/ui/repository_font.hpp"
#include "pages/device_settings_page.hpp"

namespace hmi::apps::go {

/**
 * 설정 `표시 데이터` page다(Material 3 list-detail 형식).
 *
 * 왼쪽은 eWave GO API catalog의 사이트 목록이다. 스위치로 모니터링 화면에 보일 사이트를 고르고,
 * 줄을 누르면 오른쪽에 그 사이트를 연다. 오른쪽은 연 사이트의 측정 항목을 스위치로 켜고 끈다.
 * 바꾸면 바로 앱 소유 선택(`VisibilitySet` 사이트·포인트)에 반영하고 문자열 설정 저장소에 저장한다.
 *
 * GO service와 선택 객체는 앱·host가 소유하며 page보다 오래 산다. page는 catalog를 읽고 없으면
 * 한 번 요청한다. 이름은 모니터링과 같은 내장 사용자 글꼴로 그리고, 읽지 못하면 id를 보인다.
 * 버튼 event 안에서 객체를 지우지 않도록 목록 다시 그리기는 page timer에서 한다.
 */
class DisplayDataPage final : public DeviceSettingsPage {
 public:
  // 오른쪽 측정 항목 카드는 2열 5행이다.
  static constexpr std::size_t kColumns = 2U;
  static constexpr std::size_t kRows = 5U;
  static constexpr std::size_t kPointsPerPage = kColumns * kRows;
  static constexpr std::size_t kMaxSiteRows = hmi::goapi::kMaxSites;

  DisplayDataPage() = default;
  DisplayDataPage(const DisplayDataPage &) = delete;
  DisplayDataPage &operator=(const DisplayDataPage &) = delete;
  ~DisplayDataPage() override;

  bool create(lv_obj_t *parent, const DevicePageContext &context) override;
  void destroy() noexcept override;

 private:
  enum class SaveState : std::uint8_t { kNone, kSaved, kFailed };
  using TextId = generated::TextId;

  void load_user_font() noexcept;
  lv_obj_t *create_text(lv_obj_t *parent, TextId id, hmi::ui::TextRole role) noexcept;
  lv_obj_t *create_button(lv_obj_t *parent, TextId id,
                          hmi::ui::ButtonVariant variant) noexcept;
  lv_obj_t *create_box(lv_obj_t *parent, lv_flex_flow_t flow) noexcept;
  lv_obj_t *create_switch(lv_obj_t *parent, bool checked, bool clickable) noexcept;
  bool create_name(lv_obj_t *parent, const char *name, const char *fallback,
                   bool wraps = false) noexcept;

  void render() noexcept;
  bool build_message(lv_obj_t *parent, TextId id) noexcept;
  bool build_sites(lv_obj_t *parent, const hmi::goapi::Catalog &catalog) noexcept;
  bool build_points(lv_obj_t *parent, const hmi::goapi::Catalog &catalog) noexcept;
  void refresh_counts() noexcept;
  void refresh_status() noexcept;
  void toggle_point(std::size_t slot) noexcept;
  void toggle_site(std::size_t row, bool shown) noexcept;
  void set_site_points_hidden(bool hidden) noexcept;
  void save_points() noexcept;
  void save_sites() noexcept;
  void style_card(std::size_t slot, bool shown) noexcept;
  [[nodiscard]] bool site_shown(std::size_t site) const noexcept;
  [[nodiscard]] std::uint32_t shown_points(std::size_t site) const noexcept;
  [[nodiscard]] const hmi::goapi::Catalog *catalog() const noexcept;

  static void handle_event(lv_event_t *event);
  static void handle_site_switch(lv_event_t *event);
  static void handle_timer(lv_timer_t *timer) noexcept;

  DevicePageContext context_{};
  lv_obj_t *root_ = nullptr;
  lv_obj_t *content_ = nullptr;
  lv_obj_t *show_all_ = nullptr;
  lv_obj_t *hide_all_ = nullptr;
  lv_obj_t *page_prev_ = nullptr;
  lv_obj_t *page_next_ = nullptr;
  lv_obj_t *summary_label_ = nullptr;
  lv_obj_t *status_label_ = nullptr;
  lv_obj_t *points_box_ = nullptr;
  std::array<lv_obj_t *, kMaxSiteRows> site_rows_{};
  std::array<lv_obj_t *, kMaxSiteRows> site_switches_{};
  std::array<lv_obj_t *, kMaxSiteRows> site_counts_{};
  std::array<lv_obj_t *, kPointsPerPage> cards_{};
  std::array<lv_obj_t *, kPointsPerPage> switches_{};
  std::array<std::uint16_t, kPointsPerPage> card_points_{};
  lv_timer_t *timer_ = nullptr;
  hmi::ui::FontRepository fonts_{};
  hmi::ui::RepositoryFont name_font_{fonts_, 20};
  bool fonts_ready_ = false;
  std::uint16_t site_ = 0U;
  std::uint16_t page_ = 0U;
  std::uint32_t rendered_catalog_revision_ = 0U;
  TextId connection_status_ = TextId::monitor_status_offline;
  bool render_pending_ = false;
  bool wifi_online_ = false;
  SaveState save_state_ = SaveState::kNone;
};

}  // namespace hmi::apps::go
