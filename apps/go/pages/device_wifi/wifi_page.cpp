#include "wifi_page.hpp"

#include "generated/fonts/embedded_user_fonts.h"
#include "generated/user_font_manifest.hpp"
#include "i18n/catalog.hpp"

namespace hmi::apps::go {

bool WifiSettingsPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (!context.wifi) {
    auto* notice = hmi::ui::create_paragraph(parent, context.theme, hmi::ui::TextRole::kBody);
    if (!notice) return false;
    hmi::ui::set_fixed_label(notice, go_text::resolve(context.locale, generated::TextId::setup_wifi_unavailable));
    return true;
  }
  return view_.mount(parent, {context.locale, &context.theme, context.wifi,
      [](hmi::i18n::Locale locale, std::string_view key) {
        return go_text::resolve(locale, generated::text_id(key));
      }, generated::kUserFontManifest,
      {hmi_go_embedded_user_fonts, HMI_GO_EMBEDDED_USER_FONTS_COUNT}});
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

}  // namespace hmi::apps::go
