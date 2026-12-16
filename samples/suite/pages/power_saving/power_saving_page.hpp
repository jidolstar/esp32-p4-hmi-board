#pragma once

#include <cstdint>

#include <lvgl.h>

#include "generated/text_catalog.hpp"
#include "hmi/power/screen_power_controller.hpp"
#include "hmi/ui/components.hpp"
#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/**
 * 화면 절전, 화면이 꺼진 동안 Wi-Fi 끄기, MCU 절전을 설정하고 현재 상태를 보여주는 page다.
 *
 * `ScreenPowerController`는 host가 소유하고 tick하며 page는 설정 변경, 즉시 끄기 요청과
 * snapshot 읽기만 한다. 설정은 controller가 저장하므로 page를 다시 만들어도 유지된다.
 * 사용/사용 안 함 버튼은 선택 상태가 바뀔 때 다시 만들며, 버튼 자신의 event 안에서 지우지
 * 않도록 다시 만드는 일은 page timer에서만 한다. host가 무선·MCU sleep port를 주지 않으면
 * 해당 행을 비활성화한다.
 */
class PowerSavingPage final : public SamplePage {
 public:
  PowerSavingPage() = default;
  PowerSavingPage(const PowerSavingPage&) = delete;
  PowerSavingPage& operator=(const PowerSavingPage&) = delete;
  ~PowerSavingPage() override;

  bool mount(lv_obj_t* parent, const PageContext& context) override;
  void set_locale(hmi::i18n::Locale locale) override;

 private:
  /** 제목과 사용/사용 안 함 두 버튼으로 된 설정 행이다. 버튼은 선택이 바뀔 때 다시 만든다. */
  struct ToggleRow {
    lv_obj_t* row = nullptr;
    lv_obj_t* on = nullptr;
    lv_obj_t* off = nullptr;
    bool rendered_value = false;
    bool rendered_supported = true;
  };

  /** 제목, 감소, 값, 증가로 된 시간 설정 행이다. */
  struct StepRow {
    lv_obj_t* decrease = nullptr;
    lv_obj_t* value = nullptr;
    lv_obj_t* increase = nullptr;
  };

  static void handle_event(lv_event_t* event);
  static void handle_timer(lv_timer_t* timer) noexcept;

  void destroy() noexcept;
  bool create_body(lv_obj_t* parent) noexcept;
  bool create_summary(lv_obj_t* parent) noexcept;
  bool create_settings(lv_obj_t* parent) noexcept;
  bool create_footer(lv_obj_t* parent) noexcept;
  lv_obj_t* create_group(lv_obj_t* parent, generated::TextId title) noexcept;
  lv_obj_t* create_row(lv_obj_t* parent, generated::TextId title) noexcept;
  bool create_step_row(lv_obj_t* parent, generated::TextId title,
                       StepRow& row) noexcept;
  lv_obj_t* create_text(lv_obj_t* parent, generated::TextId id,
                        hmi::ui::TextRole role) noexcept;
  lv_obj_t* create_button(lv_obj_t* parent, generated::TextId id,
                          hmi::ui::ButtonVariant variant, bool persistent = true) noexcept;
  bool rebuild_toggle(ToggleRow& toggle, bool value, bool supported) noexcept;
  void set_catalog_text(lv_obj_t* label, generated::TextId id) noexcept;
  void set_duration(lv_obj_t* label, std::uint16_t seconds) noexcept;
  void set_remaining(lv_obj_t* label, bool enabled,
                     std::uint32_t seconds) noexcept;
  void set_mcu_state(const hmi::power::ScreenPowerSnapshot& snapshot,
                     bool available) noexcept;
  void apply(const hmi::power::ScreenPowerSettings& settings) noexcept;
  // `allow_rebuild`가 false이면 버튼 event 안이므로 선택 버튼을 다시 만들지 않는다.
  void refresh(bool force, bool allow_rebuild) noexcept;

  PageContext context_{};
  suite_text::Bindings<26> captions_;
  lv_obj_t* root_ = nullptr;
  lv_obj_t* state_label_ = nullptr;
  lv_obj_t* until_dim_label_ = nullptr;
  lv_obj_t* until_off_label_ = nullptr;
  lv_obj_t* wifi_label_ = nullptr;
  lv_obj_t* mcu_label_ = nullptr;
  lv_obj_t* mcu_wifi_notice_ = nullptr;
  ToggleRow enable_{};
  ToggleRow wifi_off_{};
  ToggleRow mcu_sleep_{};
  StepRow dim_{};
  StepRow off_{};
  StepRow mcu_after_{};
  lv_obj_t* sleep_button_ = nullptr;
  lv_obj_t* result_label_ = nullptr;
  lv_timer_t* timer_ = nullptr;
  hmi::power::SettingsResult last_result_ = hmi::power::SettingsResult::unchanged;
  bool has_result_ = false;
  bool rendered_ = false;
  std::uint32_t rendered_revision_ = 0U;
  std::uint32_t rendered_until_dim_ = 0U;
  std::uint32_t rendered_until_off_ = 0U;
  std::uint32_t rendered_until_mcu_ = 0U;
};

// 화면을 재생성하지 않는 고정 문구 바인딩을 포함한 힙 소유 객체의 상한이다.
static_assert(sizeof(PowerSavingPage) <= 800U,
              "절전 page는 widget handle과 작은 표시 상태만 보관해야 한다");

}  // namespace hmi::samples::suite
