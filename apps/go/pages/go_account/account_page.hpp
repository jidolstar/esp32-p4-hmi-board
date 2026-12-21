#pragma once

#include <optional>

#include "hmi/ui/virtual_keyboard.hpp"
#include "i18n/catalog.hpp"
#include "page_contract.hpp"

namespace hmi::apps::go {

/** GO 서비스 연결 상태와 API 키 입력을 관리한다. */
class AccountSettingsPage final : public Page {
 public:
  ~AccountSettingsPage() override;
  bool mount(lv_obj_t *parent, const PageContext &context) override;
  void set_locale(i18n::Locale locale) noexcept override;
  void theme_changed() noexcept override { close(); }
  bool handle_utf8_input(const char *text) noexcept override;
  bool handle_key(profiles::AppKey key) noexcept override;

 private:
  using TextId = generated::TextId;
  static void action(lv_event_t *event);
  static void modal_action(lv_event_t *event);
  static void tick(lv_timer_t *timer);
  static void keyboard_action(void *context, const ui::VirtualKeyEvent &event) noexcept;
  bool mount_account(lv_obj_t *summary, lv_obj_t *detail);
  void refresh();
  void open();
  void close() noexcept;
  void submit();
  bool render_keyboard() noexcept;
  bool mount_qr_view(lv_obj_t *panel, lv_coord_t height);
  void start_scan();
  void poll_scan();
  void stop_scan() noexcept;
  void scan_status(TextId id);
  void show_input_error(TextId id);
  void clear_input_error();
  void set_message(lv_obj_t *label, TextId id);
  ui::OverlayText text(TextId id) const;

  std::optional<PageContext> context_;
  go_text::Bindings<6> labels_;
  lv_timer_t *timer_ = nullptr;
  lv_obj_t *root_ = nullptr;
  lv_obj_t *account_status_ = nullptr;
  ui::ActionButton edit_key_;
  ui::ActionButton verify_;
  ui::ActionButton open_wifi_;
  lv_obj_t *scrim_ = nullptr;
  lv_obj_t *secret_ = nullptr;
  lv_obj_t *feedback_ = nullptr;
  ui::FontRepository keyboard_fonts_;
  ui::VirtualKeyboard keyboard_;
  bool shift_ = false;
  ui::ActionButton qr_action_;
  ui::ActionButton submit_;
  lv_obj_t *scan_view_ = nullptr;
  lv_obj_t *scan_image_ = nullptr;
  lv_obj_t *scan_guide_ = nullptr;
  lv_obj_t *scan_message_ = nullptr;
  lv_img_dsc_t scan_descriptor_{};
  std::uint8_t *scan_pixels_ = nullptr;
  std::uint32_t scan_token_ = 0;
  std::uint32_t scan_started_ = 0;
  std::uint32_t last_frame_at_ = 0;
  bool scan_active_ = false;
  bool camera_ready_ = false;
  TextId shown_scan_status_ = TextId::count;
};

}  // namespace hmi::apps::go
