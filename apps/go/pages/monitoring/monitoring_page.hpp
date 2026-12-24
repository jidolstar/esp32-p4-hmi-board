#pragma once

#include <optional>
#include <array>
#include <memory>

#include "hmi/goapi/go_data_service.hpp"
#include "hmi/ui/repository_font.hpp"
#include "hmi/ui/time_series_plot.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** 사이트와 포인트를 탐색한다. 서비스는 호스트가, 위젯과 동적 글꼴은 페이지가 관리한다. */
class MonitoringPage final : public Page {
 public:
  ~MonitoringPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;
  void theme_changed() noexcept override { dirty_ = true; }

 private:
  /** 화면에 마지막으로 완료된 결과 한 건만 저장한다. 이력 요청 버퍼는 서비스가 소유한다. */
  struct Detail {
    goapi::Point point{};
    std::array<char, goapi::kNameCapacity> site{};
    goapi::Reading reading{};
    goapi::DailyValues values{};
    std::array<ui::PlotSample, goapi::kMaxBuckets> samples{};
    goapi::HistoryStats stats{};
    goapi::KstSeconds origin = 0;
    goapi::KstSeconds updated = 0;
    std::uint32_t width = 0;
    std::uint32_t count = 0;
    std::size_t size = 0;
    std::size_t range = 0;
    std::size_t displayed_range = 0;
    std::size_t cursor = goapi::kMaxBuckets;
    lv_obj_t *plot = nullptr;
    lv_obj_t *tooltip = nullptr;
    ui::PlotYAxis y_axis{};
    bool active = false;
    bool failed = false;
    bool refreshing = false;
    bool extrema_pending = false;
    bool truncated = false;
  };
  static_assert(sizeof(Detail) < 7U * 1024U);
  enum class RefreshFeedback { idle, minimum, pending };
  static constexpr std::uintptr_t kDetailRange = 512;
  static constexpr std::uintptr_t kCompareSelect = 5, kCompareOpen = 6, kCompareMode = 7;
  static constexpr std::uintptr_t kCompareRange = 520;
  static constexpr std::size_t kCompareSlots = goapi::kHistorySlots;
  using PointId = std::array<char, goapi::kIdCapacity>;
  /** 완료된 이력을 공통 시간 축에 맞춘다. 요청 버퍼는 GO 서비스가 보유한다. */
  struct Comparison {
    std::array<std::array<double, goapi::kMaxBuckets>, kCompareSlots> values{};
    std::array<goapi::HistoryStats, kCompareSlots> stats{};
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
  static void on_timer(lv_timer_t *timer);
  static void on_action(lv_event_t *event);
  void apply_refresh_feedback(lv_obj_t *button) noexcept;
  void create_refresh_button(lv_obj_t *parent);
  void open_detail(const char *id);
  void close_detail() noexcept;
  void request_detail(bool refresh) noexcept;
  void sync_detail() noexcept;
  void render_detail();
  void update_detail_tooltip() noexcept;
  static void on_detail_plot(lv_event_t *event);
  static void on_compare_plot(lv_event_t *event);
  [[nodiscard]] bool compare_compatible(const goapi::Point &point) const noexcept;
  [[nodiscard]] std::size_t selected_slot(const char *id) const noexcept;
  void toggle_compare(const char *id) noexcept;
  void prune_compare() noexcept;
  void open_compare();
  void close_compare() noexcept;
  void request_compare(bool refresh = false) noexcept;
  void sync_compare() noexcept;
  void render_compare();
  void update_compare_tooltip() noexcept;
  void add_compare_controls(lv_obj_t *parent);
  static void format_number(double value, char *out, std::size_t size) noexcept;
  void render();
  std::optional<PageContext> context_;
  ui::FontRepository fonts_;
  ui::RepositoryFont font_{fonts_, 20};
  lv_obj_t *root_ = nullptr;
  lv_timer_t *timer_ = nullptr;
  std::array<char, 48> site_id_{};
  std::array<std::array<char, 48>, 9> visible_sites_{};
  std::array<std::array<char, goapi::kIdCapacity>, 9> visible_points_{};
  std::unique_ptr<Detail> detail_;
  std::unique_ptr<Comparison> comparison_;
  std::array<PointId, kCompareSlots> compare_ids_{};
  std::size_t compare_count_ = 0, compare_range_ = 2;
  bool selecting_compare_ = false;
  std::size_t page_ = 0;
  std::size_t site_page_ = 0;
  std::size_t page_count_ = 1;
  std::size_t filter_ = 0;
  std::uint32_t catalog_revision_ = 0;
  std::uint32_t latest_revision_ = 0;
  std::uint32_t values_revision_ = 0;
  std::uint32_t last_render_ = 0;
  std::uint32_t refresh_started_ = 0;
  RefreshFeedback refresh_feedback_ = RefreshFeedback::idle;
  bool dirty_ = true;
  bool values_requested_ = false;
  bool wifi_online_ = false;
};

}  // namespace hmi::apps::go
