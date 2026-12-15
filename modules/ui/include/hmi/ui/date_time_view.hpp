#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "hmi/i18n/locale.hpp"
#include "hmi/time/time_sync_controller.hpp"
#include "hmi/ui/theme.hpp"

namespace hmi::ui {

/** 호출 프로필이 문구, 시각 형식과 글꼴을 조회하는 항목이다. */
enum class DateTimeText : std::uint8_t {
  current_title,
  source_title,
  rtc_title,
  network_title,
  editor_title,
  editor_note,
  field_year,
  field_month,
  field_day,
  field_hour,
  field_minute,
  field_second,
  source_manual,
  source_rtc,
  source_network,
  source_unset,
  rtc_ready,
  rtc_invalid,
  rtc_unsupported,
  rtc_read_error,
  rtc_write_error,
  network_wifi_unconfigured,
  network_wifi_off,
  network_waiting,
  network_wifi_connecting,
  network_wifi_disconnected,
  network_idle,
  network_syncing,
  network_synced,
  network_retry,
  apply_ready,
  apply_success,
  apply_partial,
  apply_invalid,
  apply_system_error,
  action_reset,
  action_apply,
  value_unset,
  action_decrease,
  action_increase,
  current_date_format,
  current_time_format,
  count,
};

enum class DateTimeNetworkWait : std::uint8_t {
  no_network,
  radio_off,
  connecting,
  awaiting_ip,
  disconnected,
};

struct DateTimeCaption {
  const char* text = nullptr;
  const lv_font_t* font = nullptr;
};

/** 테마, 시간 서비스, 콜백 컨텍스트와 반환되는 글꼴은 뷰가 닫힐 때까지 유효해야 한다. */
struct DateTimeViewContext {
  UiTheme* theme = nullptr;
  const hmi::time::TimeRuntime* time_runtime = nullptr;
  hmi::i18n::Locale locale = hmi::i18n::Locale::en_us;
  // 반환 문구는 null로 끝나야 한다. 뷰는 표시 문자열을 LVGL에 복사한다.
  DateTimeCaption (*caption)(hmi::i18n::Locale, DateTimeText) noexcept = nullptr;
  DateTimeNetworkWait (*network_wait)(const void*) noexcept = nullptr;
  const void* network_context = nullptr;
};

enum class DateTimeField : std::uint8_t {
  year,
  month,
  day,
  hour,
  minute,
  second,
};

struct DateTimeViewSnapshot {
  hmi::time::DateTimeValue current{};
  hmi::time::DateTimeValue draft{};
  hmi::time::TimeSyncSnapshot sync{};
  hmi::time::ManualApplyResult last_apply =
      hmi::time::ManualApplyResult::invalid_value;
  hmi::time::TimeSource source = hmi::time::TimeSource::unset;
  bool has_current = false;
  bool has_apply_result = false;
  bool draft_modified = false;
};

/**
 * 현재 시각과 동기화 진단을 표시하고 수동 날짜·시각 초안을 적용하는 뷰다.
 *
 * 시간 model과 controller는 composition root가 소유한다. 뷰는 두 객체를 빌려 읽고
 * 사용자 초안만 소유하며 RTC, SNTP 또는 system clock API를 직접 호출하지 않는다.
 */
class DateTimeView final {
 public:
  DateTimeView() = default;
  DateTimeView(const DateTimeView&) = delete;
  DateTimeView& operator=(const DateTimeView&) = delete;
  ~DateTimeView();

  /** 부모의 내용 영역에 뷰를 만든다. 부모와 컨텍스트 서비스는 뷰보다 오래 유지한다. */
  bool mount(lv_obj_t* parent, const DateTimeViewContext& context);
  void set_locale(hmi::i18n::Locale locale) noexcept;
  /** 타이머와 위젯을 제거한다. 같은 인스턴스를 다시 mount할 수 있다. */
  void destroy() noexcept;

  bool adjust(DateTimeField field, int delta) noexcept;
  bool set_draft(const hmi::time::DateTimeValue& value) noexcept;
  hmi::time::ManualApplyResult apply_draft() noexcept;
  [[nodiscard]] DateTimeViewSnapshot snapshot() const noexcept;

 private:
  static void handle_event(lv_event_t* event);
  static void handle_timer(lv_timer_t* timer) noexcept;

  void advance_draft_seconds(std::uint32_t seconds) noexcept;
  void reset_draft() noexcept;
  DateTimeCaption caption(DateTimeText id) const noexcept;
  void update_caption(lv_obj_t* label, DateTimeText id) const noexcept;
  bool create_body(lv_obj_t* parent) noexcept;
  bool create_footer(lv_obj_t* parent) noexcept;
  lv_obj_t* create_label(lv_obj_t* parent, DateTimeText id,
                         TextRole role) noexcept;
  lv_obj_t* create_button(lv_obj_t* parent, DateTimeText id,
                          ButtonVariant variant) noexcept;
  bool create_field(lv_obj_t* parent, std::size_t index,
                    DateTimeText title) noexcept;
  void refresh() noexcept;
  void refresh_current() noexcept;
  void refresh_draft() noexcept;
  void refresh_status() noexcept;
  void clamp_day() noexcept;

  DateTimeViewContext context_{};
  DateTimeViewSnapshot state_{};
  lv_obj_t* root_ = nullptr;
  std::array<lv_obj_t*, 12U> captions_{};
  lv_obj_t* current_date_label_ = nullptr;
  lv_obj_t* current_time_label_ = nullptr;
  lv_obj_t* source_value_label_ = nullptr;
  lv_obj_t* rtc_value_label_ = nullptr;
  lv_obj_t* network_value_label_ = nullptr;
  std::array<lv_obj_t*, 6U> draft_value_labels_{};
  std::array<lv_obj_t*, 6U> decrement_buttons_{};
  std::array<lv_obj_t*, 6U> increment_buttons_{};
  lv_obj_t* reset_button_ = nullptr;
  lv_obj_t* apply_button_ = nullptr;
  lv_obj_t* result_label_ = nullptr;
  lv_timer_t* timer_ = nullptr;
  std::uint32_t editor_tick_ms_ = 0U;
  std::uint32_t editor_remainder_ms_ = 0U;
};

static_assert(sizeof(DateTimeView) <= 560U,
              "DateTimeView must keep only bounded draft state and handles");

}  // namespace hmi::ui
