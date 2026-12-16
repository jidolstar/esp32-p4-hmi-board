#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "generated/text_catalog.hpp"
#include "i18n/catalog.hpp"
#include "hmi/mqtt/mqtt_monitor.hpp"
#include "hmi/ui/components.hpp"
#include "hmi/ui/font_repository.hpp"
#include "hmi/ui/theme.hpp"
#include "hmi/ui/virtual_keyboard.hpp"
#include "page_contract.hpp"
#include "pages/mqtt_data/mqtt_data_settings.hpp"

namespace hmi::samples::suite {

/**
 * MQTT broker 한 topic의 연결 상태와 수신 payload 원문 기록을 보여주는 page다.
 *
 * `MqttMonitor`는 composition root가 소유하며 앱 수명 동안 연결과 최근 기록을 유지한다. page는
 * 생성할 때 sample 접속 설정으로 구독을 요청하고 timer에서 snapshot과 기록만 읽는다. 기록
 * 항목마다 label 하나를 만들어 받은 순서대로 아래에 쌓고, monitor가 오래된 항목을 버리면
 * 같은 label을 위에서 지운다. page를 떠나거나 locale·theme 때문에 다시 만들어져도 연결을
 * 끊지 않으며 다시 만들 때 기록 전체를 그린다. payload는 런타임 사용자 font의 ASCII 공통
 * block으로 그리고, font를 읽지 못하면 고정 font와 안내 문구로 대신한다.
 */
class MqttDataPage final : public SamplePage {
 public:
  MqttDataPage() = default;
  MqttDataPage(const MqttDataPage&) = delete;
  MqttDataPage& operator=(const MqttDataPage&) = delete;
  ~MqttDataPage() override;

  bool mount(lv_obj_t* parent, const PageContext& context) override;
  void set_locale(hmi::i18n::Locale locale) override;
  void theme_changed() override;
  bool handle_back() noexcept override;
  bool handle_key(profiles::AppKey key) noexcept override;
  bool handle_utf8_input(const char* text) noexcept override;

 private:
  static void handle_event(lv_event_t* event);
  static void handle_broker_event(lv_event_t* event);
  static void handle_broker_keyboard(void* context, const hmi::ui::VirtualKeyEvent& event) noexcept;
  static void handle_timer(lv_timer_t* timer) noexcept;
  static lv_font_t* load_font(void* context, const char* relative_path,
                              std::uint32_t size_bytes,
                              std::uint32_t crc32) noexcept;
  static void free_font(void* context, lv_font_t* font) noexcept;

  void load_data_font() noexcept;
  void request_subscription() noexcept;
  void refresh_endpoint() noexcept;
  bool create_broker_settings() noexcept;
  void open_broker_settings() noexcept;
  void close_broker_settings() noexcept;
  void apply_broker_settings() noexcept;
  void poll_broker_attempt() noexcept;
  void cancel_broker_attempt() noexcept;
  void show_broker_feedback(generated::TextId id) noexcept;
  void set_broker_input_enabled(bool enabled) noexcept;
  void focus_broker_field(lv_obj_t* field) noexcept;
  bool render_broker_keyboard() noexcept;
  void destroy() noexcept;
  void publish_sample() noexcept;
  bool create_body(lv_obj_t* parent) noexcept;
  bool create_footer(lv_obj_t* parent) noexcept;
  // 제목과 값 label을 담은 상태 구획을 만들고 값 label을 반환한다.
  lv_obj_t* create_group(lv_obj_t* parent, generated::TextId title) noexcept;
  lv_obj_t* create_text(lv_obj_t* parent, generated::TextId id,
                        hmi::ui::TextRole role) noexcept;
  void set_catalog_text(lv_obj_t* label, generated::TextId id) noexcept;
  void set_data_text(lv_obj_t* label, const char* text) noexcept;
  void refresh(bool force) noexcept;
  // 수신을 멈췄거나 monitor가 없으면 nullptr다. 표시용 상태·기록은 이 포인터로만 읽는다.
  [[nodiscard]] const hmi::mqtt::MqttMonitor* active_monitor() const noexcept;
  void refresh_status(const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept;
  void refresh_data(const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept;
  void refresh_note(const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept;
  void refresh_last(const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept;
  // monitor 기록과 목록 label을 sequence 기준으로 맞춘다.
  void sync_history(bool follow) noexcept;
  lv_obj_t* append_entry(const hmi::mqtt::MqttHistoryEntry& entry) noexcept;
  void remove_oldest_entry(bool keep_view) noexcept;
  void clear_entries() noexcept;

  PageContext context_{};
  suite_text::Bindings<16> captions_;
  suite_text::Bindings<8> broker_captions_;
  mqtt_data::Configuration config_{};
  // 설정 포인터가 페이지 수명 동안 참조하는 저장 값이다.
  hmi::mqtt::MqttBrokerSettings saved_broker_{};
  // 구독 확인 전까지 임시 설정으로만 유지한다.
  hmi::mqtt::MqttBrokerSettings pending_broker_{};
  enum class BrokerAttempt { idle, queued, connecting };
  BrokerAttempt broker_attempt_ = BrokerAttempt::idle;
  std::uint32_t broker_attempt_started_ = 0;
  bool broker_attempt_replaced_link_ = false;
  hmi::ui::FontRepository fonts_{};
  // fonts_가 소유한 ASCII block font다. root를 지운 뒤에 fonts_를 reset한다.
  const lv_font_t* data_font_ = nullptr;
  bool settings_rejected_ = false;
  bool rendered_ = false;
  std::uint32_t rendered_revision_ = 0U;
  std::uint32_t rendered_elapsed_seconds_ = 0U;
  lv_obj_t* root_ = nullptr;
  lv_obj_t* broker_settings_ = nullptr;
  lv_obj_t* broker_form_ = nullptr;
  hmi::ui::ProgressPanelWidgets broker_progress_{};
  lv_obj_t* broker_host_input_ = nullptr;
  lv_obj_t* broker_port_input_ = nullptr;
  lv_obj_t* subscribe_input_ = nullptr;
  lv_obj_t* publish_input_ = nullptr;
  lv_obj_t* cancel_button_ = nullptr;
  lv_obj_t* broker_feedback_ = nullptr;
  generated::TextId broker_feedback_id_ = generated::TextId::count;
  lv_obj_t* active_broker_field_ = nullptr;
  hmi::ui::VirtualKeyboard keyboard_{};
  bool broker_keyboard_symbols_ = false;
  bool broker_keyboard_shift_ = false;
  lv_obj_t* publish_button_ = nullptr;
  lv_obj_t* publish_status_ = nullptr;
  generated::TextId publish_status_id_ = generated::TextId::mqtt_data_publish_queued;
  lv_obj_t* publish_topic_label_ = nullptr;
  lv_obj_t* publish_actions_ = nullptr;
  std::uint32_t publish_sequence_ = 0;
  lv_obj_t* status_label_ = nullptr;
  lv_obj_t* error_label_ = nullptr;
  lv_obj_t* broker_label_ = nullptr;
  lv_obj_t* topic_label_ = nullptr;
  lv_obj_t* count_label_ = nullptr;
  lv_obj_t* last_label_ = nullptr;
  // 첫 child는 빈 기록 안내 label이고 그 뒤로 기록 항목 label이 받은 순서대로 이어진다.
  lv_obj_t* payload_list_ = nullptr;
  lv_obj_t* history_hint_ = nullptr;
  lv_obj_t* empty_label_ = nullptr;
  lv_obj_t* payload_note_ = nullptr;
  lv_timer_t* timer_ = nullptr;
  // 화면에 그리는 최근 항목 상한이다. 공유 기록이 더 커도 label 수와 안내 문구는 이 값을 따른다.
  static constexpr std::size_t kDisplayedEntries = 48U;
  // 목록 label의 sequence를 같은 순서로 보관한다. 앞쪽이 가장 오래된 항목이다.
  std::array<std::uint32_t, kDisplayedEntries> entry_sequences_{};
  std::uint16_t entry_count_ = 0U;
  // task stack 대신 page 객체에 두는 표시용 buffer다. 순번과 실제 수신 토픽도 포함한다.
  std::array<char, hmi::mqtt::kMqttPayloadCapacity + hmi::mqtt::kMqttTopicCapacity + 32U> payload_text_{};
};

static_assert(sizeof(MqttDataPage) <= 3840U,
              "MQTT page는 표시용 buffer 한 벌, 기록 sequence와 widget handle만 보관해야 한다");

}  // namespace hmi::samples::suite
