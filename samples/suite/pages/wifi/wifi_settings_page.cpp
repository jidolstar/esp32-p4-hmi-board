#include "wifi_settings_page.hpp"

#include "generated/fonts/embedded_user_fonts.h"
#include "generated/user_font_manifest.hpp"
#include "i18n/catalog.hpp"

namespace hmi::samples::suite {

bool WifiSettingsPage::mount(lv_obj_t* parent, const PageContext& context) {
  return view_.mount(parent, {context.locale, context.theme, context.wifi_registration,
      [](hmi::i18n::Locale locale, std::string_view key) {
        return suite_text::resolve(locale, generated::text_id(key));
      }, generated::kUserFontManifest,
      {hmi_sample_suite_embedded_user_fonts, HMI_SAMPLE_SUITE_EMBEDDED_USER_FONTS_COUNT}, context.wifi_input_trace});
}

bool WifiSettingsPage::handle_key(hmi::profiles::AppKey key) noexcept {
  using AppKey = hmi::profiles::AppKey;
  using Key = hmi::ui::WifiSettingsView::Key;
  switch (key) {
    case AppKey::backspace: return view_.handle_key(Key::backspace);
    case AppKey::enter: return view_.handle_key(Key::enter);
    case AppKey::cursor_left: return view_.handle_key(Key::cursor_left);
    case AppKey::cursor_right: return view_.handle_key(Key::cursor_right);
  }
  return false;
}

}  // namespace hmi::samples::suite
