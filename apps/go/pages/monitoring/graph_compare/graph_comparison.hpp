#pragma once

#include "pages/monitoring/monitoring_page.hpp"

namespace hmi::apps::go {

class GraphComparison final : public MonitoringPage::SiteTools {
 public:
  void attach(const PageContext &, ui::RepositoryFont &, lv_obj_t *) noexcept override;
  void detach() noexcept override;
  bool showing_content() const noexcept override { return scrim_ != nullptr; }
  void tick() noexcept override;
  void render_actions(lv_obj_t *, const char *site_id) override;
  void theme_changed() noexcept override { dirty_ = true; }

 private:
  enum class Stage { notice, kinds, items, recent, graph };
  static constexpr std::uintptr_t kBack = 1, kRefresh = 2, kClose = 3, kLaunch = 5, kCompareOpen = 6,
                                  kCompareMode = 7, kPrevious = 8, kNext = 9, kRecent = 10;
  static constexpr std::uintptr_t kReplay = 100, kCompareRange = 520, kItem = 1024, kGroup = 2048;
  static constexpr std::size_t kCompareSlots = goapi::kHistorySlots;
  static void on_action(lv_event_t *event);
  static void format_number(double value, char *out, std::size_t size) noexcept;

  using PointId = std::array<char, goapi::kIdCapacity>;
  /** 완료된 이력을 공통 시간 축에 맞춘다. 요청 버퍼는 GO 서비스가 보유한다. */
  struct Comparison {
    std::array<std::array<double, goapi::kMaxBuckets>, kCompareSlots> values{};
    std::array<goapi::HistoryStats, kCompareSlots> stats{};
    std::array<bool, kCompareSlots> pending{};
    std::array<std::uint32_t, kCompareSlots> revisions{};
    goapi::KstSeconds origin = 0;
    goapi::KstSeconds from = 0, to = 0;
    std::uint32_t width = 0;
    std::uint32_t requested_at = 0;
    std::size_t size = 0, cursor = goapi::kMaxBuckets;
    std::size_t loading = 0, failed = 0;
    bool total = false;
    bool truncated = false;
    lv_obj_t *plot = nullptr, *tooltip = nullptr;
    ui::PlotYAxis axis{};
  };
  struct Group { std::uint16_t point = 0, count = 0; };
  static constexpr std::size_t kRecentLimit = 10;
  // 카탈로그 갱신 때 저장된 ID를 다시 검증하므로 모달에는 인덱스만 유지한다.
  struct Recent {
    std::array<std::uint16_t, kCompareSlots> points{};
    std::size_t group = 0, count = 0;
  };
  struct Picker {
    std::array<Recent, kRecentLimit> recent{};
    std::size_t recent_count = 0, recent_page = 0;
    Stage previous = Stage::kinds;
    std::uint32_t values_revision = 0;
    bool values_requested = false;
    std::array<Group, goapi::kMaxPoints> groups{};
    std::array<std::uint16_t, goapi::kMaxPoints> items{};
    std::size_t group_count = 0, item_count = 0, valid_groups = 0;
    std::size_t group = goapi::kMaxPoints, page = 0, pages = 1, kind_page = 0;
    std::uint32_t catalog_revision = 0, latest_revision = 0;
    goapi::PointKind kind = goapi::PointKind::unknown;
    std::array<char, goapi::kUnitCapacity> unit{};
  };
  static void on_compare_plot(lv_event_t *event);
  [[nodiscard]] std::size_t selected_slot(const char *id) const noexcept;
  [[nodiscard]] bool item_matches(const goapi::Point &point) const noexcept;
  [[nodiscard]] bool visible(const goapi::Point &point) const noexcept;
  void launch();
  void close_modal() noexcept;
  void refresh_picker() noexcept;
  void choose_group(std::size_t group, bool restore = true) noexcept;
  void load_recent() noexcept;
  void apply_recent(const Recent &entry) noexcept;
  void remember() noexcept;
  void toggle_compare(std::size_t point) noexcept;
  void prune_compare() noexcept;
  void open_compare();
  void close_compare() noexcept;
  void request_compare(bool refresh = false) noexcept;
  void sync_compare() noexcept;
  void render();
  void render_picker();
  void render_content();
  void update_compare_tooltip() noexcept;
  std::unique_ptr<Comparison> comparison_;
  std::array<PointId, kCompareSlots> compare_ids_{};
  std::size_t compare_count_ = 0, compare_range_ = 2;
  PointId launch_site_{}, site_id_{};
  std::unique_ptr<Picker> picker_;
  Stage stage_ = Stage::notice;
  const PageContext *context_ = nullptr;
  ui::RepositoryFont *font_ = nullptr;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *scrim_ = nullptr, *panel_ = nullptr;
  bool dirty_ = false;
  bool wifi_online_ = false;
};

/** 레지스트리에서 페이지와 선택 기능을 조립한다. */
class MonitoringWithComparison final : public Page {
 public:
  bool mount(lv_obj_t *parent, const PageContext &context) override { return page_.mount(parent, context); }
  void set_locale(i18n::Locale locale) noexcept override { page_.set_locale(locale); }
  void theme_changed() noexcept override { page_.theme_changed(); }

 private:
  GraphComparison comparison_;
  MonitoringPage page_{&comparison_};
};

}  // namespace hmi::apps::go
