#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

#include <lvgl.h>

#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/text/input_model.hpp"
#include "hmi/ui/font_repository.hpp"
#include "hmi/ui/user_text_input_line.hpp"
#include "hmi/ui/user_text_label.hpp"
#include "hmi/ui/virtual_keyboard.hpp"
#include "hmi/i18n/locale.hpp"
#include "hmi/ui/components.hpp"

namespace hmi::ui {

enum class WifiInputField : std::uint8_t { ssid, password };
enum class WifiPageView : std::uint8_t { list, editor };

struct WifiPageSnapshot {
  hmi::i18n::Locale locale = hmi::i18n::Locale::ko_kr;
  hmi::text::KeyboardMode keyboard_mode = hmi::text::KeyboardMode::latin;
  WifiPageView view = WifiPageView::list;
  WifiInputField active_field = WifiInputField::ssid;
  hmi::connectivity::WifiRegistrationState registration_state =
      hmi::connectivity::WifiRegistrationState::idle;
  hmi::connectivity::WifiRegistrationError registration_error =
      hmi::connectivity::WifiRegistrationError::none;
  std::uint32_t scan_generation = 0U;
  std::uint8_t scan_count = 0U;
  std::uint8_t signal_level = 0U;
  std::uint8_t selected_index = 0U;
  bool has_selection = false;
  bool has_ip = false;
  bool operation_owned = false;
  bool scan_pending = false;
};

/**
 * 검색 목록과 자격 증명 입력을 단계별 화면으로 분리하는 Wi-Fi 설정 page다.
 *
 * registration은 host가 소유한다. page는 검색 작업과 입력·진행 모달의 수명을 관리한다.
 * 비밀번호는 사용자가 표시를 선택한 동안 편집기에만 나타난다. 연결 요청 직후와
 * destroy에서 입력 모델을 비우고, 페이지 snapshot에는 비밀번호를 담지 않는다.
 */
class WifiSettingsView final {
 public:
  WifiSettingsView() = default;
  WifiSettingsView(const WifiSettingsView&) = delete;
  WifiSettingsView& operator=(const WifiSettingsView&) = delete;
  ~WifiSettingsView();

  enum class Key { backspace, enter, cursor_left, cursor_right };
  /** 문구·내장 글꼴은 프로필이, 무선 등록은 호스트가 제공한다. */
  struct Context {
    i18n::Locale locale = i18n::Locale::ko_kr;
    UiTheme* theme = nullptr;
    connectivity::WifiStaRegistration* wifi_registration = nullptr;
    OverlayText (*resolve)(i18n::Locale, std::string_view) = nullptr;
    FontManifestView font_manifest{};
    EmbeddedFileTable embedded_fonts{};
    void (*wifi_input_trace)(std::string_view, std::string_view) = nullptr;
  };
  bool mount(lv_obj_t* parent, const Context& context);
  void set_locale(hmi::i18n::Locale locale) noexcept;
  void theme_changed();
  bool handle_utf8_input(const char* utf8) noexcept;
  bool handle_key(Key key) noexcept;

  bool request_scan() noexcept;
  bool select_network(std::size_t index) noexcept;
  bool show_manual_entry() noexcept;
  bool cancel_edit() noexcept;
  bool select_field(WifiInputField field) noexcept;
  bool connect() noexcept;
  bool disconnect() noexcept;
  bool retry_save() noexcept;
  bool refresh() noexcept;
  bool set_keyboard_mode(hmi::text::KeyboardMode mode) noexcept;
  bool press_character(std::size_t index) noexcept;
  bool backspace() noexcept;
  [[nodiscard]] WifiPageSnapshot wifi_snapshot() const noexcept;
  [[nodiscard]] std::string_view field_text(WifiInputField field) const noexcept;

 private:

  struct NetworkRow {
    lv_obj_t* button = nullptr;
    lv_obj_t* meta_label = nullptr;
    lv_obj_t* badge = nullptr;
    hmi::ui::UserTextLabel ssid_label{};
  };

  static constexpr std::size_t kFieldCount = 2U;
  static constexpr std::size_t kMaxFixedBindings = 16U;

  static void handle_event(lv_event_t* event);
  static void handle_timer(lv_timer_t* timer) noexcept;
  static void handle_keyboard_event(
      void* context, const hmi::ui::VirtualKeyEvent& event) noexcept;
  static lv_font_t* load_font(void* context, const char* relative_path,
                              std::uint32_t size_bytes,
                              std::uint32_t crc32) noexcept;
  static void free_font(void* context, lv_font_t* font) noexcept;

  void destroy() noexcept;
  bool create_layout(lv_obj_t* parent) noexcept;
  bool create_editor(lv_obj_t* layer) noexcept;
  bool create_connection_overlay(lv_obj_t* layer) noexcept;
  bool create_fields(lv_obj_t* parent) noexcept;
  bool create_keyboard(lv_obj_t* parent) noexcept;
  bool create_status_panel(lv_obj_t* parent) noexcept;
  bool rebuild_network_rows(std::size_t count) noexcept;
  lv_obj_t* create_fixed_label(lv_obj_t* parent, std::string_view key,
                               hmi::ui::TextRole role) noexcept;
  lv_obj_t* create_fixed_button(lv_obj_t* parent, std::string_view key,
                                hmi::ui::ButtonVariant variant) noexcept;
  bool render_keyboard() noexcept;
  bool advance_or_connect() noexcept;
  [[nodiscard]] OverlayText localized(std::string_view key) const noexcept;
  void set_label(lv_obj_t* label, std::string_view key) const noexcept;
  bool bind_label(lv_obj_t* label, std::string_view key) noexcept;
  void refresh_locale() noexcept;
  void refresh_field(std::size_t index) noexcept;
  void refresh_fields() noexcept;
  void refresh_field_focus() noexcept;
  void refresh_networks() noexcept;
  void refresh_status() noexcept;
  void refresh_view() noexcept;
  void try_remembered() noexcept;
  void service_pending_scan() noexcept;
  void clear_password() noexcept;
  [[nodiscard]] std::size_t active_index() const noexcept;
  [[nodiscard]] bool is_open_selection() const noexcept;
  [[nodiscard]] bool connection_in_progress() const noexcept;
  [[nodiscard]] bool can_type() const noexcept;
  [[nodiscard]] hmi::text::InputModel& active_model() noexcept;
  [[nodiscard]] const hmi::text::InputModel& active_model() const noexcept;

  Context context_{};
  hmi::ui::FontRepository fonts_{};
  std::array<hmi::text::InputModel, kFieldCount> models_{};
  std::array<hmi::ui::UserTextInputLine, kFieldCount> input_lines_{};
  hmi::ui::VirtualKeyboard keyboard_{};
  std::unique_ptr<NetworkRow[]> network_rows_{};
  std::size_t network_row_count_ = 0U;
  hmi::ui::UserTextLabel editor_ssid_label_{};
  hmi::ui::UserTextLabel detail_label_{};
  std::array<std::pair<lv_obj_t*, std::string_view>, kMaxFixedBindings> fixed_bindings_{};
  std::size_t fixed_count_ = 0;
  WifiInputField active_field_ = WifiInputField::ssid;
  WifiPageView view_ = WifiPageView::list;
  hmi::connectivity::WifiRegistrationSnapshot rendered_registration_{};
  hmi::connectivity::WifiScanSnapshot rendered_scan_{};
  bool rendered_busy_ = false;
  hmi::text::KeyboardMode last_letter_mode_ = hmi::text::KeyboardMode::latin;
  std::uint32_t visible_generation_ = 0U;
  std::uint8_t visible_count_ = 0U;
  std::uint8_t selected_index_ = 0U;
  bool has_selection_ = false;
  bool selected_open_ = false;
  bool connection_attempted_ = false;
  bool remembered_pending_ = false;
  bool connection_pending_ = false;
  bool password_visible_ = false;
  bool operation_owned_ = false;
  bool scan_pending_ = false;
  bool input_initialized_ = false;
  lv_obj_t* root_ = nullptr;
  lv_obj_t* refresh_button_ = nullptr;
  lv_obj_t* manual_button_ = nullptr;
  lv_obj_t* editor_cancel_button_ = nullptr;
  lv_obj_t* list_view_ = nullptr;
  lv_obj_t* editor_scrim_ = nullptr;
  lv_obj_t* editor_view_ = nullptr;
  lv_obj_t* fields_row_ = nullptr;
  lv_obj_t* editor_heading_label_ = nullptr;
  lv_obj_t* editor_status_label_ = nullptr;
  lv_obj_t* connection_scrim_ = nullptr;
  lv_obj_t* connection_message_label_ = nullptr;
  lv_obj_t* scan_state_panel_ = nullptr;
  lv_obj_t* scan_spinner_ = nullptr;
  lv_obj_t* scan_message_label_ = nullptr;
  lv_obj_t* network_rows_container_ = nullptr;
  lv_obj_t* ssid_field_ = nullptr;
  lv_obj_t* password_field_ = nullptr;
  lv_obj_t* password_visibility_button_ = nullptr;
  lv_obj_t* connect_button_ = nullptr;
  lv_obj_t* forget_button_ = nullptr;
  lv_obj_t* disconnect_button_ = nullptr;
  lv_obj_t* retry_button_ = nullptr;
  lv_obj_t* status_label_ = nullptr;
  lv_obj_t* ipv4_label_ = nullptr;
  lv_timer_t* timer_ = nullptr;
};

static_assert(sizeof(WifiSettingsView) <= 4096U,
              "Wi-Fi page must keep bounded state outside callback stacks");

}  // namespace hmi::ui
