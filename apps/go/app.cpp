#include "app.hpp"

#include <utility>
#include <cstdio>
#include <cstring>
#include <new>

#include "hmi/brand/polylink_ci.hpp"
#include "hmi/connectivity/wifi_sta_registration.hpp"
#include "hmi/goapi/api_key_store.hpp"
#include "hmi/goapi/ota_install.hpp"
#include "hmi/settings/level_settings.hpp"
#include "hmi/settings/volume_preview.hpp"
#include "hmi/power/screen_power_controller.hpp"
#include "hmi/goapi/go_api_time.hpp"
#include "hmi/ui/layout.hpp"
#include "i18n/catalog.hpp"
#include "firmware_update_text.hpp"
#include "page_registry.hpp"
#include "profile_release.hpp"
#include "monitor_status.hpp"
#include "pages/settings_hub.hpp"

#if !defined(HMI_PROFILE_RELEASE_PACKAGE) && __has_include("go_api_credentials.local.hpp")
#include "go_api_credentials.local.hpp"
#else
#include "go_api_credentials.example.hpp"
#endif

namespace hmi::apps::go {
namespace {

using namespace hmi::ui;
using generated::TextId;

constexpr char kThemeSetting[] = "go_theme";
constexpr char kLocaleSetting[] = "go_locale";
constexpr char kSerialSetting[] = "go_hmi_serial";
constexpr std::uint32_t kSerialRetryMs = 60000U;
constexpr std::uint32_t kSerialRecheckMs = 300000U;
constexpr std::uint32_t kFirmwareRecheckMs = 6U * 60U * 60U * 1000U;
constexpr std::uint32_t kOtaRestartDisplayMs = 900U;

ThemeDefinitions go_themes() noexcept {
  static const auto definitions = [] {
    const auto brand = hmi::brand::polylink_themes();
    std::array<ThemeDefinition, 2> result{*brand.find(kLightTheme), *brand.find(kDarkTheme)};
    auto &light = result[0].palette;
    light.background = 0xEDF2F6;
    light.elevated = 0xFFFFFF;
    light.border = 0xBDCBD8;
    light.outline = 0xBDCBD8;
    light.text = 0x132740;
    light.muted = 0x465B70;
    auto &dark = result[1].palette;
    dark.background = 0x101A25;
    dark.header = dark.surface = dark.elevated = 0x192837;
    dark.border = dark.outline = 0x526779;
    dark.text = 0xF4F8FB;
    dark.muted = 0xAFC1D2;
    for (auto &definition : result) definition.shape.button_radius = 10;
    return result;
  }();
  return {definitions.data(), definitions.size()};
}

const PageDescriptor *first_page(PageSection section) noexcept {
  const auto *pages = generated::page_descriptors();
  for (std::size_t index = 0; index < generated::page_descriptor_count(); ++index) {
    if (pages[index].section == section) return &pages[index];
  }
  return nullptr;
}

const PageDescriptor *setting_for(TextId title) noexcept {
  const auto *pages = generated::page_descriptors();
  for (std::size_t index = 0; index < generated::page_descriptor_count(); ++index) {
    const auto &page = pages[index];
    if (page.section == PageSection::kSettings && generated::text_id(page.title_key) == title)
      return &page;
  }
  return nullptr;
}

lv_obj_t *home_shape(lv_obj_t *parent, UiTheme &theme, lv_coord_t width, lv_coord_t height,
                     lv_coord_t radius, std::uint32_t color) {
  PanelLayout layout{width, height};
  layout.flex = false;
  auto *shape = create_panel(parent, theme, PanelRole::plain, layout);
  if (!shape) return nullptr;
  lv_obj_set_style_radius(shape, radius, 0);
  lv_obj_set_style_bg_color(shape, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
  return shape;
}

constexpr int kHomeOverviewPercent = 57;
constexpr int kCompactOverviewWidth = 1024 * kHomeOverviewPercent / 100;
constexpr int kWideOverviewWidth = 1280 * kHomeOverviewPercent / 100;
constexpr int kGradientRows = 4;
constexpr std::uint32_t kOverviewShade = 0x101D34;
constexpr std::uint32_t kOverviewLight = 0x1B395E;
static_assert(LV_COLOR_DEPTH == 16 && LV_COLOR_16_SWAP == 0);

template <int Width>
constexpr auto home_gradient_pixels() {
  // 4줄짜리 Bayer 패턴을 반복해 RGB565의 색 띠를 줄이고 전체 화면 비트맵을 피한다.
  constexpr int thresholds[kGradientRows][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                                {3, 11, 1, 9}, {15, 7, 13, 5}};
  std::array<std::uint8_t, Width * kGradientRows * 2> pixels{};
  for (int y = 0; y < kGradientRows; ++y) {
    for (int x = 0; x < Width; ++x) {
      const auto channel = [&](int shift, int levels) {
        const int start = (kOverviewShade >> shift) & 255;
        const int end = (kOverviewLight >> shift) & 255;
        constexpr int scale = 1024;
        const int t = x * scale / (Width - 1);
        const int blend = t * t / scale * (3 * scale - 2 * t) / scale;
        const int intensity = start * (scale - blend) + end * blend;
        return (intensity * levels * 16 + thresholds[y][x % 4] * 255 * scale) / (255 * scale * 16);
      };
      const auto color = (channel(16, 31) << 11) | (channel(8, 63) << 5) | channel(0, 31);
      const auto offset = (y * Width + x) * 2;
      pixels[offset] = static_cast<std::uint8_t>(color);
      pixels[offset + 1] = static_cast<std::uint8_t>(color >> 8);
    }
  }
  return pixels;
}

template <int Width>
const lv_img_dsc_t &home_gradient() {
  static constexpr auto pixels = home_gradient_pixels<Width>();
  static constexpr lv_img_dsc_t image = [] {
    lv_img_dsc_t descriptor{};
    descriptor.header.cf = LV_IMG_CF_TRUE_COLOR;
    descriptor.header.w = Width;
    descriptor.header.h = kGradientRows;
    descriptor.data_size = pixels.size();
    descriptor.data = pixels.data();
    return descriptor;
  }();
  return image;
}

void style_home_background(lv_obj_t *overview, lv_coord_t width) {
  const lv_img_dsc_t *gradient = nullptr;
  if (width == kCompactOverviewWidth) gradient = &home_gradient<kCompactOverviewWidth>();
  if (width == kWideOverviewWidth) gradient = &home_gradient<kWideOverviewWidth>();
  if (gradient) {
    lv_obj_set_style_bg_img_src(overview, gradient, 0);
    lv_obj_set_style_bg_img_tiled(overview, true, 0);
    lv_obj_set_style_bg_img_opa(overview, LV_OPA_COVER, 0);
  } else {
    lv_obj_set_style_bg_color(overview, lv_color_hex(kOverviewShade), 0);
    lv_obj_set_style_bg_opa(overview, LV_OPA_COVER, 0);
  }
}

}  // namespace

GoApp::~GoApp() { reset(); }

bool GoApp::begin(const profiles::AppContext &context) {
  if (root_ || !lv_scr_act()) return false;
  char saved_theme[8]{}, saved_locale[8]{};
  const auto &store = context.text_settings;
  if (store.valid()) {
    store.load(store.context, kThemeSetting, saved_theme, sizeof(saved_theme));
    store.load(store.context, kLocaleSetting, saved_locale, sizeof(saved_locale));
  }
  if (!theme_.initialize(go_themes(), saved_theme == kDarkTheme ? kDarkTheme : kLightTheme)) return false;
  locale_ = std::strcmp(saved_locale, "en-US") == 0 ? i18n::Locale::en_us : i18n::Locale::ko_kr;

  context_ = context;
  firmware_requested_ = false;
  saved_serial_[0] = '\0';
  if (context_.go_data && context_.hardware_id) {
    if (store.valid()) store.load(store.context, kSerialSetting, saved_serial_, sizeof(saved_serial_));
    context_.go_data->configure_registration(kGoRegistrationUrl, context_.board_id, context_.hardware_id, saved_serial_);
    context_.go_data->configure_firmware_check(kGoFirmwareLatestUrl, profiles::generated::kProductVersion);
  }
  last_serial_save_ = lv_tick_get() - kSerialRetryMs;
  std::printf("[go] %s\n", profiles::generated::kReleaseIdentity);
  point_visibility_.reset(new (std::nothrow) goapi::VisibilitySet(goapi::VisibilitySet::kPointSettingKey));
  site_visibility_.reset(new (std::nothrow) goapi::VisibilitySet(goapi::VisibilitySet::kSiteSettingKey));
  if (!point_visibility_ || !site_visibility_) return false;
  point_visibility_->load(context_.text_settings);
  site_visibility_->load(context_.text_settings);
  device_settings_ = {context.level_settings, context.screen_power, &device_time_, context.text_settings,
      point_visibility_.get(), site_visibility_.get(), context.storage, &storage_lock_};
  if (context.level_settings.set_preview_clip)
    context.level_settings.set_preview_clip(context.level_settings.context, settings::kVolumePreview);
  {
    settings::LevelSettings startup_levels;
    startup_levels.begin(context.level_settings);
  }
  if (auto *power = context_.screen_power; power && !power->snapshot().has_saved_settings) {
    auto saved = power->snapshot().settings;
    saved.enabled = false;
    // 기존 장치의 저장값이 없을 때만 제품 기본값을 기록한다.
    static_cast<void>(power->apply_settings(saved));
  }
  root_ = create_panel(lv_scr_act(), theme_, PanelRole::screen, {LV_PCT(100), LV_PCT(100)});
  body_ = create_panel(root_, theme_, PanelRole::plain,
      {LV_PCT(100), LV_PCT(100), 0, 0, LV_FLEX_FLOW_ROW});
  auto *rail = create_panel(body_, theme_, PanelRole::plain,
      {88, LV_PCT(100), 7, 8, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  viewport_ = create_panel(body_, theme_, PanelRole::plain,
      {0, LV_PCT(100), 12, 10, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  header_ = create_panel(viewport_, theme_, PanelRole::header,
      {LV_PCT(100), 64, 7, 10, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  back_ = create_action(header_, theme_, go_text::resolve(locale_, TextId::common_back),
                        ButtonVariant::kOutlined, on_back, this);
  title_ = create_label(header_, "", theme_, TextRole::kTitle);
  auto *mark = hmi::brand::create_polylink_mark(rail, theme_);
  if (!root_ || !title_ || !back_ || !rail || !viewport_ || !mark) {
    reset();
    return false;
  }
  lv_obj_set_style_bg_color(rail, lv_color_hex(0x0B233A), 0);
  lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_top(rail, 16, 0);
  lv_obj_set_style_pad_bottom(rail, 14, 0);

  navigation_ = {{{this, Destination::kHome, nullptr, {}},
                  {this, Destination::kMonitor, first_page(PageSection::kMonitor), {}},
                  {this, Destination::kPreferences, nullptr, {}}}};
  for (auto &item : navigation_) {
    if (item.destination == Destination::kMonitor && !item.page) {
      reset();
      return false;
    }
    item.action = create_action(rail, theme_, {""}, ButtonVariant::kText,
                                on_navigation, &item, LV_PCT(100), 66);
    if (!item.action) {
      reset();
      return false;
    }
    const char *symbol = item.destination == Destination::kHome ? LV_SYMBOL_HOME :
        item.destination == Destination::kMonitor ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_SETTINGS;
    auto *icon = create_label(item.action.button, symbol, theme_, TextRole::kBody);
    if (!icon) { reset(); return false; }
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_align(item.action.caption, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_style_pad_all(item.action.button, 0, 0);
  }
  auto *spacer = create_panel(rail, theme_, PanelRole::plain, {1, 0, 0, 0, LV_FLEX_FLOW_COLUMN,
      LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 1});
  rail_status_ = create_label(rail, LV_SYMBOL_WIFI, theme_, TextRole::kBody);
  rail_clock_ = create_label(rail, "--:--", theme_, TextRole::kBody);
  if (!spacer || !rail_status_ || !rail_clock_) { reset(); return false; }
  lv_obj_set_style_text_color(rail_clock_, lv_color_white(), 0);
  navigation_timer_ = lv_timer_create(apply_navigation, 1, this);
  if (!navigation_timer_ || !show(Destination::kHome)) {
    reset();
    return false;
  }
  lv_timer_pause(navigation_timer_);
  if (context_.go_data && !context_.go_data->configured()) {
    goapi::ApiKey stored;
    const auto *store = context_.go_api_key_store;
    if (store && store->load && store->load(store->scope, stored) &&
        stored.bytes[goapi::kApiKeyLength] == '\0' &&
        goapi::valid_api_key({stored.bytes.data(), goapi::kApiKeyLength})) {
      context_.go_data->configure({kGoApiBaseUrl, stored.bytes.data()});
    } else if (goapi::valid_api_key(credentials::kApiKey)) {
      context_.go_data->configure({kGoApiBaseUrl, credentials::kApiKey});
    }
  }
  if (context_.time_ports) {
    auto ports = *context_.time_ports;
    ports.update = time::date_time_model_sink(clock_);
    clock_.begin(lv_tick_get());
    time::TimeSyncPolicy policy{};
    policy.update_rtc_from_network = ports.rtc.write != nullptr;
    time_started_ = time_sync_.begin(ports, lv_tick_get(), policy);
  }
  if (!time_started_) device_settings_.time_runtime = nullptr;
  services_timer_ = lv_timer_create(tick_services, 100, this);
  if (!services_timer_) { reset(); return false; }
  if (context_.storage && !storage_lock_.mount(lv_scr_act(), theme_, *context_.storage)) {
    reset();
    return false;
  }
  refresh_status();
  return true;
}

bool GoApp::mount_home(lv_obj_t *parent) {
  decltype(home_counts_) counts_labels{};
  decltype(home_status_) status_labels{};
  decltype(home_connection_icons_) connection_icons{};
  const auto w = lv_disp_get_hor_res(lv_obj_get_disp(parent));
  const bool wide = w >= 1200;
  const bool dark = theme_.theme_id() == kDarkTheme;
  const lv_coord_t hero_padding = wide ? 52 : 40;
  const lv_coord_t access_padding = wide ? 55 : 34;
  const lv_coord_t metric_height = wide ? 142 : 124;
  const lv_coord_t status_height = wide ? 68 : 59;
  const lv_coord_t start_height = wide ? 64 : 58;
  const auto hero_width = static_cast<lv_coord_t>(w * kHomeOverviewPercent / 100);
  auto *hero = create_panel(parent, theme_, PanelRole::plain,
      {hero_width, LV_PCT(100), hero_padding, 14, LV_FLEX_FLOW_COLUMN,
       LV_FLEX_ALIGN_SPACE_BETWEEN});
  auto *access = create_panel(parent, theme_, PanelRole::plain,
      {0, LV_PCT(100), access_padding, 20, LV_FLEX_FLOW_COLUMN,
       LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 1});
  if (!hero || !access) return false;
  style_home_background(hero, hero_width);
  lv_obj_set_style_bg_color(access, lv_color_hex(dark ? 0x101A25 : 0xF6F7F9), 0);
  lv_obj_set_style_bg_opa(access, LV_OPA_COVER, 0);

  const auto hero_label = [&](lv_obj_t *owner, TextId id, TextRole role, std::uint32_t color) {
    auto *label = create_label(owner, theme_, go_text::resolve(locale_, id), role);
    if (label) lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
  };
  constexpr std::uint32_t hero_white = 0xF5FAFF;
  constexpr std::uint32_t hero_muted = 0xC3D6E8;
  if (!hmi::brand::create_polylink_go_wordmark(hero)) return false;

  auto *overview = create_panel(hero, theme_, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 25});
  auto *intro = create_panel(overview, theme_, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 9});
  if (!intro || !home_shape(intro, theme_, 32, 4, LV_RADIUS_CIRCLE, 0x69C4FF)) return false;
  auto *title = hero_label(intro, TextId::home_title, TextRole::kDisplay, hero_white);
  auto *description = hero_label(intro, TextId::home_description, TextRole::kBody, hero_muted);
  if (!title || !description) return false;
  configure_multiline(title, LV_PCT(100), LV_SIZE_CONTENT, 8);
  configure_multiline(description, LV_PCT(100), LV_SIZE_CONTENT, 5);

  auto *counts = create_panel(overview, theme_, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 12, LV_FLEX_FLOW_ROW});
  constexpr TextId metrics[] = {TextId::home_sites, TextId::home_normal, TextId::home_attention};
  constexpr std::uint32_t accents[] = {0x90D0FF, 0x99E5C8, 0xFFCF89};
  for (std::size_t i = 0; i < counts_labels.size(); ++i) {
    auto *card = create_panel(counts, theme_, PanelRole::card,
        {0, metric_height, 13, 6, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 1});
    if (!card) return false;
    lv_obj_set_style_bg_color(card, lv_color_hex(0x19365C), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x365981), 0);
    auto *dot = home_shape(card, theme_, 8, 8, LV_RADIUS_CIRCLE, accents[i]);
    if (!dot) return false;
    lv_obj_add_flag(dot, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(dot, LV_ALIGN_TOP_RIGHT, 0, 0);
    counts_labels[i] = create_label(card, "--", theme_, TextRole::kDisplay);
    auto *label = hero_label(card, metrics[i], TextRole::kBody, hero_muted);
    if (!counts_labels[i] || !label) return false;
    configure_multiline(label, LV_PCT(100), LV_SIZE_CONTENT, 5);
    lv_obj_set_style_text_font(counts_labels[i], &hmi_go_title_42_bold, 0);
    lv_obj_set_style_text_color(counts_labels[i], lv_color_hex(accents[i]), 0);
  }
  auto *footer = create_panel(hero, theme_, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 13});
  if (!footer) return false;
  const auto update_link = create_action(footer, theme_, go_text::resolve(locale_, TextId::updates_title),
      ButtonVariant::kTonal, on_settings, this, LV_PCT(100), 48);
  if (!update_link || !home_shape(footer, theme_, LV_PCT(100), 1, 0, 0x376080)) return false;
  lv_obj_add_flag(update_link.button, LV_OBJ_FLAG_HIDDEN);
  auto *footer_info = create_panel(footer, theme_, PanelRole::plain,
      {LV_PCT(100), LV_SIZE_CONTENT, 0, 12, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER});
  if (!footer_info) return false;
  auto *updated = create_panel(footer_info, theme_, PanelRole::plain,
      {LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  auto *refresh = create_label(updated, LV_SYMBOL_REFRESH, theme_, TextRole::kMuted);
  if (!refresh || !hero_label(updated, TextId::monitor_updated, TextRole::kMuted, hero_muted)) return false;
  lv_obj_set_style_text_color(refresh, lv_color_hex(hero_muted), 0);
  auto *updated_time = create_label(updated, "--:--:--", theme_, TextRole::kMuted);
  if (!updated_time) return false;
  lv_obj_set_style_text_color(updated_time, lv_color_hex(hero_white), 0);
  auto *identity = create_panel(footer_info, theme_, PanelRole::plain,
      {LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0, 8, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
  if (!identity) return false;
  auto *version = create_label(identity, profiles::generated::kProductVersion, theme_, TextRole::kMuted);
  auto *registration = hero_label(identity, TextId::home_unregistered_device, TextRole::kMuted, hero_muted);
  if (!version || !registration) return false;
  lv_obj_set_style_text_color(version, lv_color_hex(hero_white), 0);

  if (!create_label(access, theme_, go_text::resolve(locale_, TextId::home_access), TextRole::kTitle)) return false;
  auto *device = create_panel(access, theme_, PanelRole::card, {LV_PCT(100), LV_SIZE_CONTENT, 15, 0});
  if (!device) return false;
  lv_obj_set_style_radius(device, 16, 0);
  lv_obj_set_style_bg_color(device, lv_color_hex(theme_.palette().elevated), 0);
  lv_obj_set_style_pad_ver(device, 8, 0);
  const auto divider = dark ? 0x344A5D : 0xDFE8F0;
  const auto tile_color = dark ? 0x253F56 : 0xE5F1FA;
  const auto ink = dark ? 0xA5D7FF : 0x145780;
  constexpr TextId fields[] = {TextId::home_wifi, TextId::home_account, TextId::home_clock};
  for (std::size_t i = 0; i < status_labels.size(); ++i) {
    if (i && !home_shape(device, theme_, LV_PCT(100), 1, 0, divider)) return false;
    auto *line = create_panel(device, theme_, PanelRole::plain,
        {LV_PCT(100), status_height, 0, 10, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER});
    auto *tile = home_shape(line, theme_, 34, 34, 9, tile_color);
    if (!tile) return false;
    if (i == 2) {
      auto *clock = home_shape(tile, theme_, 16, 16, LV_RADIUS_CIRCLE, tile_color);
      if (!clock) return false;
      lv_obj_set_style_border_width(clock, 2, 0);
      lv_obj_set_style_border_color(clock, lv_color_hex(ink), 0);
      lv_obj_center(clock);
      auto *minute = home_shape(clock, theme_, 2, 6, 1, ink);
      auto *hour = home_shape(clock, theme_, 5, 2, 1, ink);
      if (!minute || !hour) return false;
      lv_obj_align(minute, LV_ALIGN_CENTER, 0, -2);
      lv_obj_align(hour, LV_ALIGN_CENTER, 1, 0);
    } else {
      auto *icon = create_label(tile, i == 0 ? LV_SYMBOL_WIFI : LV_SYMBOL_ENVELOPE, theme_, TextRole::kBody);
      if (!icon) return false;
      lv_obj_set_style_text_color(icon, lv_color_hex(ink), 0);
      lv_obj_center(icon);
      connection_icons[i] = icon;
    }
    auto *field = create_label(line, theme_, go_text::resolve(locale_, fields[i]), TextRole::kBody);
    if (!field) return false;
    lv_obj_set_width(field, 0);
    lv_obj_set_flex_grow(field, 1);
    auto *status = status_labels[i] = create_label(line, "--", theme_, TextRole::kBody);
    if (!status) return false;
    if (i < 2) {
      lv_obj_set_style_bg_opa(status, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(status, 8, 0);
      lv_obj_set_style_pad_hor(status, 9, 0);
      lv_obj_set_style_pad_ver(status, 5, 0);
    }
  }
  auto *actions = create_panel(access, theme_, PanelRole::plain, {LV_PCT(100), LV_SIZE_CONTENT, 0, 10});
  const auto start = create_action(actions, theme_, go_text::resolve(locale_, TextId::home_start),
      ButtonVariant::kFilled, on_start, this, LV_PCT(100), start_height);
  const auto settings = create_action(actions, theme_, go_text::resolve(locale_, TextId::nav_settings),
      ButtonVariant::kOutlined, on_settings, this, LV_PCT(100), 48);
  const auto recovery = create_action(actions, theme_, go_text::resolve(locale_, TextId::home_recovery_wifi),
      ButtonVariant::kTonal, on_home_recovery, this, LV_PCT(100), 48);
  if (!start || !settings || !recovery) return false;
  lv_obj_move_to_index(recovery.button, 1);
  lv_obj_add_flag(recovery.button, LV_OBJ_FLAG_HIDDEN);
  auto *arrow = create_label(start.button, LV_SYMBOL_RIGHT, theme_, TextRole::kInverse);
  if (!arrow) return false;
  lv_obj_set_style_bg_color(start.button, lv_color_hex(dark ? 0x263748 : 0xDCE4ED), LV_STATE_DISABLED);
  lv_obj_set_style_opa(start.button, LV_OPA_COVER, LV_STATE_DISABLED);
  const auto disabled_ink = lv_color_hex(theme_.palette().muted);
  lv_obj_set_style_text_color(start.caption, disabled_ink, LV_STATE_DISABLED);
  lv_obj_set_style_text_color(arrow, disabled_ink, LV_STATE_DISABLED);
  lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -7, 0);
  home_counts_ = counts_labels;
  home_status_ = status_labels;
  home_connection_icons_ = connection_icons;
  home_updated_ = updated_time;
  home_registration_ = registration;
  home_update_ = update_link;
  home_start_ = start.button;
  home_recovery_ = recovery;
  return true;
}

bool GoApp::show(Destination destination, const PageDescriptor *setting) {
  const auto &item = navigation_[static_cast<std::size_t>(destination)];
  const bool home = destination == Destination::kHome;
  const bool preferences = destination == Destination::kPreferences;
  PanelLayout layout{LV_PCT(100), static_cast<lv_coord_t>(home ? LV_PCT(100) : 0), 0, 0,
      home ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN};
  if (!home) layout.grow = 1;
  layout.scroll = preferences && setting;
  auto *next = create_panel(home ? root_ : viewport_, theme_, PanelRole::plain, layout);
  if (!next) return false;

  std::unique_ptr<Page> candidate;
  const auto *descriptor = preferences ? setting : item.page;
  if (descriptor) candidate.reset(descriptor->create());
  else if (preferences) {
    candidate.reset(new (std::nothrow) SettingsHub([](void *object, const PageDescriptor &page) noexcept {
      static_cast<GoApp *>(object)->request(Destination::kPreferences, &page);
    }, context_.ota_install && context_.ota_install->valid() ?
       +[](void *object) noexcept { static_cast<GoApp *>(object)->prompt_ota(); } : nullptr));
  }
  const bool mounted = home ? mount_home(next) :
      candidate && candidate->mount(next, {theme_, locale_, this, change_locale, change_theme,
        [](void *object) noexcept {
          auto &app = *static_cast<GoApp *>(object);
          app.request(app.active_setting_ ? Destination::kPreferences : Destination::kHome);
        },
        context_.go_data, context_.wifi_registration, context_.go_api_key_store, &device_settings_,
        [](void *object) noexcept {
          auto &app = *static_cast<GoApp *>(object);
          app.request(Destination::kPreferences, setting_for(TextId::page_wifi_title));
        }, context_.camera_preview, context_.qr_scanner});
  if (!mounted) {
    candidate.reset();
    lv_obj_del(next);
    return false;
  }

  // 준비가 끝난 뒤에만 기존 화면을 해제해 생성 실패 시 현재 화면을 유지한다.
  setup_prompt_.close();
  ota_prompt_.close();
  page_.reset();
  if (content_) lv_obj_del(content_);
  home_progress_ = nullptr;
  page_ = std::move(candidate);
  content_ = next;
  active_setting_ = preferences ? setting : nullptr;
  current_ = destination;
  if (home) {
    prompted_setup_ = 0;
    lv_obj_add_flag(body_, LV_OBJ_FLAG_HIDDEN);
  } else {
    home_start_ = nullptr;
    home_update_ = {};
    lv_obj_clear_flag(body_, LV_OBJ_FLAG_HIDDEN);
  }
  refresh_shell();
  refresh_status();
  return true;
}

void GoApp::refresh_shell() noexcept {
  for (auto &item : navigation_) {
    const auto id = item.page ? generated::text_id(item.page->dashboard_title_key) :
        item.destination == Destination::kPreferences ? TextId::nav_settings : TextId::nav_home;
    set_fixed_label(item.action.caption, go_text::resolve(locale_, id));
    if (locale_ == i18n::Locale::en_us)
      lv_obj_set_style_text_font(item.action.caption, &lv_font_montserrat_16, 0);
    const bool selected = item.destination == current_;
    const auto foreground = lv_color_hex(selected ? 0x102F4C : 0xD4E5F4);
    lv_obj_set_style_bg_color(item.action.button, lv_color_hex(selected ? 0xD8EBFA : 0x0B233A), 0);
    lv_obj_set_style_bg_opa(item.action.button, LV_OPA_COVER, 0);
    for (std::uint32_t i = 0; i < lv_obj_get_child_cnt(item.action.button); ++i)
      lv_obj_set_style_text_color(lv_obj_get_child(item.action.button, i), foreground, 0);
    if (selected) lv_obj_add_state(item.action.button, LV_STATE_CHECKED);
    else lv_obj_clear_state(item.action.button, LV_STATE_CHECKED);
  }
  const auto *page = current_ == Destination::kPreferences ? active_setting_ :
      navigation_[static_cast<std::size_t>(current_)].page;
  const auto id = page ? generated::text_id(page->title_key) :
      current_ == Destination::kPreferences ? TextId::settings_title : TextId::nav_home;
  set_fixed_label(title_, go_text::resolve(locale_, id));
  set_fixed_label(back_.caption, go_text::resolve(locale_, TextId::common_back));
  if (active_setting_) lv_obj_clear_flag(back_.button, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(back_.button, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_pad_left(header_, active_setting_ ? 7 : 16, 0);
  if (current_ == Destination::kPreferences) lv_obj_clear_flag(header_, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(header_, LV_OBJ_FLAG_HIDDEN);
}

void GoApp::on_navigation(lv_event_t *event) {
  const auto &item = *static_cast<NavigationItem *>(lv_event_get_user_data(event));
  item.app->request(item.destination);
}

void GoApp::on_start(lv_event_t *event) {
  static_cast<GoApp *>(lv_event_get_user_data(event))->request(Destination::kMonitor);
}

void GoApp::on_settings(lv_event_t *event) {
  static_cast<GoApp *>(lv_event_get_user_data(event))->request(Destination::kPreferences);
}

void GoApp::on_home_recovery(lv_event_t *event) {
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  if (!wifi_connected(app.context_.wifi_registration)) {
    app.request(Destination::kPreferences, setting_for(TextId::page_wifi_title));
    return;
  }
  if (app.missing_setup() == kAccountRequired) {
    app.request(Destination::kPreferences, setting_for(TextId::page_account_title));
    return;
  }
  if (auto *data = app.context_.go_data) {
    if (data->configured()) data->revalidate_connection();
    else data->request_reachability(kGoApiBaseUrl);
    app.refresh_status();
  }
}

void GoApp::on_back(lv_event_t *event) {
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  if (app.active_setting_) app.request(Destination::kPreferences);
}

void GoApp::on_setup_later(lv_event_t *event) {
  if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    static_cast<GoApp *>(lv_event_get_user_data(event))->setup_prompt_.close();
}

void GoApp::on_setup_open(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  const auto missing = app.missing_setup();
  if (!missing) {
    app.setup_prompt_.close();
    return;
  }
  const auto title = missing & kWifiRequired ? TextId::page_wifi_title : TextId::page_account_title;
  app.request(Destination::kPreferences, setting_for(title));
}

void GoApp::request(Destination destination, const PageDescriptor *setting) noexcept {
  if (storage_lock_.locked()) return;
  if (destination == Destination::kMonitor && !monitoring_ready()) return;
  // LVGL 입력 콜백이 반환된 뒤에 기존 페이지의 위젯과 콜백 문맥을 해제한다.
  pending_ = destination;
  pending_setting_ = setting;
  lv_timer_resume(navigation_timer_);
  lv_timer_ready(navigation_timer_);
}

void GoApp::apply_navigation(lv_timer_t *timer) {
  auto &app = *static_cast<GoApp *>(timer->user_data);
  lv_timer_pause(timer);
  if (app.storage_lock_.locked()) return;
  if (app.pending_ == Destination::kMonitor && !app.monitoring_ready()) return;
  if (app.pending_ != app.current_ || app.pending_setting_ != app.active_setting_)
    app.show(app.pending_, app.pending_setting_);
}

void GoApp::change_locale(void *context, i18n::Locale locale) noexcept {
  auto &app = *static_cast<GoApp *>(context);
  if (app.locale_ == locale) return;
  app.locale_ = locale;
  const auto &store = app.context_.text_settings;
  if (store.valid()) store.save(store.context, kLocaleSetting, locale == i18n::Locale::en_us ? "en-US" : "ko-KR");
  app.refresh_shell();
  if (app.page_) app.page_->set_locale(locale);
}

void GoApp::change_theme(void *context, ui::ThemeId id) noexcept {
  auto &app = *static_cast<GoApp *>(context);
  if (app.theme_.theme_id() == id || !app.theme_.set_theme(id)) return;
  const auto &store = app.context_.text_settings;
  if (store.valid()) store.save(store.context, kThemeSetting, id == ui::kDarkTheme ? "dark" : "light");
  if (app.page_) app.page_->theme_changed();
}

void GoApp::reset() noexcept {
  if (services_timer_) lv_timer_del(services_timer_);
  services_timer_ = nullptr;
  if (navigation_timer_) lv_timer_del(navigation_timer_);
  navigation_timer_ = nullptr;
  setup_prompt_.close();
  ota_prompt_.close();
  close_ota();
  storage_lock_.close();
  page_.reset();
  if (root_) lv_obj_del(root_);
  root_ = nullptr;
  content_ = nullptr;
  home_progress_ = nullptr;
}

void GoApp::prompt_ota() noexcept {
  if (ota_view_ || ota_prompt_ || !context_.ota_install || !context_.ota_install->valid() ||
      !wifi_connected(context_.wifi_registration) || !context_.go_data ||
      !context_.go_data->firmware_install_request(ota_request_)) return;
  ota_prompt_ = show_confirmation(content_, theme_,
      {go_text::resolve(locale_, TextId::updates_install_prompt),
       go_text::resolve(locale_, TextId::updates_install_description),
       go_text::resolve(locale_, TextId::updates_cancel), go_text::resolve(locale_, TextId::updates_install),
       on_ota_cancel, on_ota_confirm, this});
}

void GoApp::on_ota_confirm(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  app.ota_prompt_.close();
  app.start_ota();
}

void GoApp::on_ota_cancel(lv_event_t *event) {
  if (lv_event_get_code(event) == LV_EVENT_CLICKED)
    static_cast<GoApp *>(lv_event_get_user_data(event))->ota_prompt_.close();
}

void GoApp::on_ota_exit(lv_event_t *event) {
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  if (app.ota_failed_) app.close_ota();
}

void GoApp::on_ota_retry(lv_event_t *event) {
  auto &app = *static_cast<GoApp *>(lv_event_get_user_data(event));
  if (app.ota_failed_) app.start_ota();
}

void GoApp::start_ota() noexcept {
  if (!context_.ota_install || !context_.go_data || !ota_request_.size ||
      (!ota_failed_ && ota_view_)) return;
  if (!ota_view_) {
    ota_view_ = create_panel(lv_layer_top(), theme_, PanelRole::screen,
        {LV_PCT(100), LV_PCT(100), 16, 0, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER});
    if (!ota_view_) return;
    lv_obj_add_flag(ota_view_, LV_OBJ_FLAG_CLICKABLE);
    const auto width = std::min<lv_coord_t>(540, lv_disp_get_hor_res(nullptr) - 32);
    auto *card = create_panel(ota_view_, theme_, PanelRole::card,
        {width, LV_SIZE_CONTENT, 26, 14, LV_FLEX_FLOW_COLUMN});
    if (!card) { close_ota(); return; }
    auto *title = create_label(card, theme_, go_text::resolve(locale_, TextId::updates_install), TextRole::kTitle);
    ota_status_ = create_label(card, theme_, go_text::resolve(locale_, TextId::updates_preparing), TextRole::kBody);
    ota_bar_ = lv_bar_create(card);
    ota_percent_ = create_label(card, "0%", theme_, TextRole::kBody);
    auto *actions = create_panel(card, theme_, PanelRole::plain,
        {LV_PCT(100), LV_SIZE_CONTENT, 0, 12, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_END});
    if (!title || !ota_status_ || !ota_bar_ || !ota_percent_ || !actions) { close_ota(); return; }
    configure_multiline(ota_status_, LV_PCT(100), LV_SIZE_CONTENT, 5);
    lv_obj_set_size(ota_bar_, LV_PCT(100), 12);
    lv_bar_set_range(ota_bar_, 0, 100);
    ota_exit_ = create_action(actions, theme_, go_text::resolve(locale_, TextId::updates_close),
        ButtonVariant::kOutlined, on_ota_exit, this);
    ota_retry_ = create_action(actions, theme_, go_text::resolve(locale_, TextId::updates_retry),
        ButtonVariant::kFilled, on_ota_retry, this);
    if (!ota_exit_ || !ota_retry_) { close_ota(); return; }
  }
  ota_worker_started_ = ota_failed_ = ota_restart_shown_ = false;
  set_fixed_label(ota_status_, go_text::resolve(locale_, TextId::updates_preparing));
  lv_label_set_text(ota_percent_, "0%");
  lv_bar_set_value(ota_bar_, 0, LV_ANIM_OFF);
  lv_obj_add_flag(lv_obj_get_parent(ota_exit_.button), LV_OBJ_FLAG_HIDDEN);
  context_.go_data->pause_for_ota(true);
  lv_disp_trig_activity(nullptr);
}

void GoApp::tick_ota(std::uint32_t now) noexcept {
  using goapi::OtaError;
  using goapi::OtaPhase;
  lv_disp_trig_activity(nullptr);
  if (!ota_worker_started_ && !context_.go_data->ota_network_idle()) return;
  goapi::OtaProgress state{};
  if (!ota_worker_started_) {
    if (!wifi_connected(context_.wifi_registration)) state = {OtaPhase::failed, OtaError::download};
    else if (!(ota_worker_started_ = context_.ota_install->start(context_.ota_install->context, ota_request_)))
      state = {OtaPhase::failed, OtaError::unavailable};
  }
  if (ota_worker_started_) state = context_.ota_install->poll(context_.ota_install->context);
  auto key = TextId::updates_preparing;
  switch (state.phase) {
    case OtaPhase::downloading: key = TextId::updates_downloading; break;
    case OtaPhase::verifying: key = TextId::updates_verifying; break;
    case OtaPhase::restarting:
      key = TextId::updates_restarting;
      if (!ota_restart_shown_) {
        ota_restart_shown_ = true;
        ota_restart_since_ = now;
      } else if (now - ota_restart_since_ >= kOtaRestartDisplayMs) {
        ota_restart_since_ = now;
        context_.ota_install->restart(context_.ota_install->context);
      }
      break;
    case OtaPhase::failed:
      switch (state.error) {
        case OtaError::download: key = TextId::updates_download_failed; break;
        case OtaError::flash: key = TextId::updates_write_failed; break;
        case OtaError::image: key = TextId::updates_verify_failed; break;
        case OtaError::boot: key = TextId::updates_boot_failed; break;
        default: key = TextId::updates_start_failed; break;
      }
      ota_failed_ = true;
      lv_obj_clear_flag(lv_obj_get_parent(ota_exit_.button), LV_OBJ_FLAG_HIDDEN);
      context_.go_data->pause_for_ota(false);
      break;
    default: break;
  }
  const auto label = go_text::resolve(locale_, key);
  if (std::strcmp(lv_label_get_text(ota_status_), label.text) != 0) set_fixed_label(ota_status_, label);
  if (ota_failed_) return;
  const auto percent = static_cast<int>(100ULL * state.written / ota_request_.size);
  if (lv_bar_get_value(ota_bar_) != percent) {
    lv_bar_set_value(ota_bar_, percent, LV_ANIM_OFF);
    lv_label_set_text_fmt(ota_percent_, "%d%%", percent);
  }
}

void GoApp::close_ota() noexcept {
  if (!ota_view_) return;
  lv_obj_del(ota_view_);
  ota_view_ = nullptr;
  if (context_.go_data) context_.go_data->pause_for_ota(false);
  ota_worker_started_ = ota_failed_ = ota_restart_shown_ = false;
}

std::uint8_t GoApp::missing_setup() const noexcept {
  if (!wifi_connected(context_.wifi_registration)) return kWifiRequired;
  const auto status = connection_status(context_.go_data);
  return status == TextId::monitor_status_setup || status == TextId::monitor_status_auth
      ? kAccountRequired : 0;
}

bool GoApp::monitoring_ready() const noexcept {
  return wifi_connected(context_.wifi_registration) &&
      connection_status(context_.go_data) == TextId::monitor_status_ready;
}

void GoApp::refresh_setup_gate(bool wifi_connecting) noexcept {
  const auto set_disabled = [ready = monitoring_ready()](lv_obj_t *button) {
    if (!button) return;
    if (!ready) lv_obj_add_state(button, LV_STATE_DISABLED);
    else lv_obj_clear_state(button, LV_STATE_DISABLED);
  };
  set_disabled(home_start_);
  if (home_start_) {
    for (std::uint32_t index = 0; index < lv_obj_get_child_cnt(home_start_); ++index)
      set_disabled(lv_obj_get_child(home_start_, index));
  }
  set_disabled(navigation_[static_cast<std::size_t>(Destination::kMonitor)].action.button);

  // 재연결이 시작되면 이전 안내를 닫고, 같은 오류라도 이번 시도가 끝난 뒤 다시 안내한다.
  if (current_ != Destination::kHome || !services_timer_ ||
      (context_.wifi_registration && !wifi_started_)) return;
  const auto missing = wifi_connecting ? std::uint8_t{0} : missing_setup();
  if (missing == prompted_setup_) return;
  setup_prompt_.close();
  if (!missing) {
    prompted_setup_ = 0;
    return;
  }
  auto message = TextId::home_setup_account;
  if (missing & kWifiRequired)
    message = TextId::home_setup_wifi;
  else if (connection_status(context_.go_data) == TextId::monitor_status_auth)
    message = TextId::home_setup_auth;
  const auto action = missing & kWifiRequired ? TextId::home_setup_open_wifi : TextId::home_setup_open_account;
  setup_prompt_ = show_confirmation(content_, theme_,
      {go_text::resolve(locale_, TextId::home_setup_required), go_text::resolve(locale_, message),
       go_text::resolve(locale_, TextId::home_setup_later), go_text::resolve(locale_, action),
       on_setup_later, on_setup_open, this});
  if (setup_prompt_) prompted_setup_ = missing;
}

void GoApp::refresh_home_progress(lv_obj_t *icon) noexcept {
  auto *tile = icon ? lv_obj_get_parent(icon) : nullptr;
  if ((home_progress_ ? lv_obj_get_parent(home_progress_) : nullptr) == tile) return;
  // 현재 연결 단계에만 애니메이션을 두고, 단계가 끝나면 다시 기본 아이콘을 표시한다.
  if (home_progress_) {
    lv_obj_del(home_progress_);
    home_progress_ = nullptr;
  }
  if (tile) {
    home_progress_ = create_spinner(tile, theme_, 21);
    if (home_progress_) {
      lv_obj_set_style_arc_width(home_progress_, 3, LV_PART_MAIN);
      lv_obj_set_style_arc_width(home_progress_, 3, LV_PART_INDICATOR);
      lv_obj_set_style_arc_color(home_progress_, lv_color_hex(theme_.palette().border), LV_PART_MAIN);
      lv_obj_center(home_progress_);
    }
  }
  for (auto *item : home_connection_icons_) {
    if (item == icon && home_progress_) lv_obj_add_flag(item, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(item, LV_OBJ_FLAG_HIDDEN);
  }
}

void GoApp::tick_services(lv_timer_t *timer) {
  auto &app = *static_cast<GoApp *>(timer->user_data);
  const auto now = lv_tick_get();
  if (auto *wifi = app.context_.wifi_registration) {
    if (!app.wifi_started_) {
      wifi->begin(now, true);
      app.wifi_started_ = true;
    }
    wifi->tick(now);
  }
  if (app.ota_view_ && !app.ota_failed_) {
    app.tick_ota(now);
    return;
  }
  if (app.time_started_) {
    app.time_sync_.tick(now);
    app.clock_.tick(now);
  }
  const bool online = wifi_connected(app.context_.wifi_registration);
  if (auto *data = app.context_.go_data; data && app.context_.hardware_id) {
    const char* serial = data->device_serial();
    const auto interval = *serial ? kSerialRecheckMs : kSerialRetryMs;
    if (online && (!app.wifi_was_connected_ || now - app.last_registration_ >= interval)) {
      app.last_registration_ = now;
      data->request_registration();
    }
    if (online && *serial && (!app.firmware_requested_ || !app.wifi_was_connected_ ||
                              now - app.last_firmware_check_ >= kFirmwareRecheckMs)) {
      if (data->request_firmware_check()) {
        app.last_firmware_check_ = now;
        app.firmware_requested_ = true;
      }
    } else if (!*serial) {
      app.firmware_requested_ = false;
    }
    const auto& store = app.context_.text_settings;
    if (store.valid() && std::strcmp(serial, app.saved_serial_) != 0 &&
        now - app.last_serial_save_ >= kSerialRetryMs) {
      app.last_serial_save_ = now;
      if (store.save(store.context, kSerialSetting, serial)) {
        std::snprintf(app.saved_serial_, sizeof(app.saved_serial_), "%s", serial);
      }
    }
  }
  if (auto *data = app.context_.go_data; online && data &&
      (!app.wifi_was_connected_ || now - app.last_refresh_ >= 60000U)) {
    app.last_refresh_ = now;
    if (!data->configured()) {
      if (!app.wifi_was_connected_ || data->reachability_status().state != goapi::FetchState::ready)
        data->request_reachability(kGoApiBaseUrl);
    } else if (!app.wifi_was_connected_) {
      data->revalidate_connection();
    } else {
      if (data->catalog_status().state == goapi::FetchState::failed) data->request_catalog();
      data->request_latest();
    }
  }
  app.wifi_was_connected_ = online;
  app.refresh_status();
  app.storage_lock_.refresh(app.locale_);
}

void GoApp::refresh_status() noexcept {
  using connectivity::WifiRegistrationState;
  const auto wifi = context_.wifi_registration ? context_.wifi_registration->snapshot()
                                               : connectivity::WifiRegistrationSnapshot{};
  const bool online = wifi.has_ip;
  const bool wifi_connecting = !online && (wifi.state == WifiRegistrationState::restoring ||
                                          wifi.state == WifiRegistrationState::connecting);
  refresh_setup_gate(wifi_connecting);
  auto *data = context_.go_data;
  char time_text[12] = "--:--";
  goapi::KstSeconds server_now = 0;
  if (clock_.has_value()) {
    const auto &value = clock_.value();
    std::snprintf(time_text, sizeof(time_text), "%02u:%02u", unsigned(value.hour), unsigned(value.minute));
  } else if (data && data->server_now(server_now)) {
    const auto now = goapi::civil_from_seconds(server_now);
    std::snprintf(time_text, sizeof(time_text), "%02u:%02u", unsigned(now.hour), unsigned(now.minute));
  }
  const auto update = [](lv_obj_t *label, const char *value) {
    if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
  };
  update(rail_clock_, time_text);
  const auto wifi_color = lv_color_hex(online ? 0x93E4C8 : 0xBACADA);
  if (lv_obj_get_style_text_color(rail_status_, 0).full != wifi_color.full)
    lv_obj_set_style_text_color(rail_status_, wifi_color, 0);
  if (current_ != Destination::kHome || !home_status_[0]) return;
  const auto fixed = [&](lv_obj_t *label, TextId id) {
    const auto value = go_text::resolve(locale_, id);
    if (std::strcmp(lv_label_get_text(label), value.text) != 0) set_fixed_label(label, value);
  };
  if (home_registration_) {
    const char* serial = data ? data->device_serial() : "";
    if (*serial) update(home_registration_, serial);
    else fixed(home_registration_, TextId::home_unregistered_device);
  }
  if (home_update_) {
    if (data && *data->device_serial() && data->firmware_status().state == goapi::FetchState::ready &&
        data->firmware_release().availability == goapi::FirmwareAvailability::update_available) {
      char label[72]{};
      const auto text = firmware_version_text(locale_, data->firmware_release().version, label, sizeof(label));
      if (std::strcmp(lv_label_get_text(home_update_.caption), text.text) != 0) {
        lv_obj_set_style_text_font(home_update_.caption, text.font, 0);
        lv_label_set_text(home_update_.caption, text.text);
      }
      lv_obj_clear_flag(home_update_.button, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(home_update_.button, LV_OBJ_FLAG_HIDDEN);
    }
  }
  const auto account = online ? connection_status(data) : TextId::monitor_status_offline;
  const bool verified = account == TextId::monitor_status_ready;
  const bool go_connecting = account == TextId::monitor_status_loading;
  const auto recovery = !online ? TextId::home_recovery_wifi :
      missing_setup() == kAccountRequired ? TextId::home_recovery_account : TextId::home_recovery_retry;
  if (wifi_connecting || go_connecting || verified || (online && !data) ||
      (context_.wifi_registration && !wifi_started_)) {
    lv_obj_add_flag(home_recovery_.button, LV_OBJ_FLAG_HIDDEN);
  } else {
    fixed(home_recovery_.caption, recovery);
    lv_obj_clear_flag(home_recovery_.button, LV_OBJ_FLAG_HIDDEN);
  }
  fixed(home_status_[0], online ? TextId::home_connected :
      wifi_connecting ? TextId::home_wifi_connecting : TextId::home_disconnected);
  fixed(home_status_[1], account);
  style_status_badge(home_status_[0], theme_, online ? StatusTone::success :
      wifi_connecting ? StatusTone::neutral : StatusTone::attention);
  style_status_badge(home_status_[1], theme_, verified ? StatusTone::success :
      (go_connecting || !online) ? StatusTone::neutral : StatusTone::error);
  refresh_home_progress(wifi_connecting ? home_connection_icons_[0] :
      go_connecting ? home_connection_icons_[1] : nullptr);
  update(home_status_[2], time_text);
  if (home_updated_) {
    char stamp[12] = "--:--:--";
    const auto received = verified ? data->latest_completed_at() : 0;
    const auto civil = goapi::civil_from_seconds(received);
    if (received > 0)
      std::snprintf(stamp, sizeof(stamp), "%02u:%02u:%02u",
                    unsigned(civil.hour), unsigned(civil.minute), unsigned(civil.second));
    update(home_updated_, stamp);
  }
  if (!verified) {
    for (auto *label : home_counts_) update(label, "--");
    return;
  }
  if (!data || !data->catalog_status().has_data) return;
  const auto *catalog = data->catalog();
  const auto *readings = data->readings();
  std::size_t fresh = 0;
  data->server_now(server_now);
  if (readings) for (std::size_t i = 0; i < catalog->point_count; ++i)
    if ((*readings)[i].valid && !delayed((*readings)[i], server_now)) ++fresh;
  const unsigned counts[] = {catalog->site_count, static_cast<unsigned>(fresh), catalog->point_count - static_cast<unsigned>(fresh)};
  for (std::size_t i = 0; i < home_counts_.size(); ++i) {
    if (i && !data->latest_status().has_data) continue;
    char value[12];
    std::snprintf(value, sizeof(value), "%u", counts[i]);
    update(home_counts_[i], value);
  }
}

}  // namespace hmi::apps::go
