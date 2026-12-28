#pragma once

#include <optional>
#include <array>
#include <bitset>
#include <memory>

#include "hmi/goapi/go_data_service.hpp"
#include "hmi/ui/repository_font.hpp"
#include "hmi/ui/time_series_plot.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** 사이트와 포인트를 탐색한다. 서비스는 호스트가, 위젯과 동적 글꼴은 페이지가 관리한다. */
class MonitoringPage final : public Page {
 public:
  /** 목록에 선택적으로 붙는 도구다. 페이지보다 오래 살아야 한다. */
  class SiteTools {
   public:
    virtual ~SiteTools() = default;
    virtual void attach(const PageContext &, ui::RepositoryFont &, lv_obj_t *) noexcept = 0;
    virtual void detach() noexcept = 0;
    virtual bool showing_content() const noexcept = 0;
    virtual void tick() noexcept = 0;
    virtual void render_actions(lv_obj_t *, const char *site_id) = 0;
    virtual void theme_changed() noexcept = 0;
  };

  explicit MonitoringPage(SiteTools *tools = nullptr) noexcept : site_tools_(tools) {}
  ~MonitoringPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;
  void theme_changed() noexcept override {
    dirty_ = true;
    if (site_tools_) site_tools_->theme_changed();
  }

 private:
  /** 화면에 마지막으로 완료된 결과 한 건만 저장한다. 이력 요청 버퍼는 서비스가 소유한다. */
  struct Detail {
    goapi::Point point{};
    std::array<char, goapi::kNameCapacity> site{};
    goapi::Reading reading{};
    goapi::DailyValues values{};
    std::array<ui::PlotSample, goapi::kMaxBuckets> samples{};
    std::bitset<goapi::kMaxDailyDays + 1U> partial_days{};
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
  SiteTools *site_tools_ = nullptr;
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
