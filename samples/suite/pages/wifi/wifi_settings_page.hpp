#pragma once

#include "hmi/ui/wifi_settings_view.hpp"
#include "page_contract.hpp"

namespace hmi::samples::suite {

/** 프로필의 문구와 글꼴을 공통 Wi-Fi 화면에 연결한다. */
class WifiSettingsPage final : public SamplePage {
 public:
  bool mount(lv_obj_t* parent, const PageContext& context) override;
  void set_locale(hmi::i18n::Locale locale) noexcept override { view_.set_locale(locale); }
  void theme_changed() override { view_.theme_changed(); }
  bool handle_utf8_input(const char* value) noexcept override { return view_.handle_utf8_input(value); }
  bool handle_key(hmi::profiles::AppKey key) noexcept override;

 private:
  hmi::ui::WifiSettingsView view_;
};

}  // namespace hmi::samples::suite
