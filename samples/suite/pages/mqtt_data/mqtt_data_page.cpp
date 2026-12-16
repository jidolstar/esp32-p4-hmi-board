#include "pages/mqtt_data/mqtt_data_page.hpp"

#include <array>
#include <cstdio>
#include <cstring>

#include "generated/fonts/embedded_user_fonts.h"
#include "generated/fixed_fonts.hpp"
#include "generated/text_catalog.hpp"
#include "generated/user_font_manifest.hpp"
#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"
#include "pages/mqtt_data/mqtt_data_settings.hpp"
#include "pages/mqtt_data/mqtt_data_view.hpp"

namespace hmi::samples::suite {
namespace {

using TextId = generated::TextId;

constexpr std::uint32_t kRefreshPeriodMs = 250U;
// ASCII 공통 block을 고르는 대표 문자다. JSON의 중괄호도 같은 block에 있다.
constexpr std::uint32_t kAsciiProbe = static_cast<std::uint32_t>('{');
constexpr lv_coord_t kSummaryWidth = 380;
// 목록의 첫 child는 빈 기록 안내 label이고 기록 항목은 그 다음부터 시작한다.
constexpr std::uint32_t kFirstEntryChild = 1U;
// 맨 아래에서 이 거리 안에 있으면 사용자가 최신 항목을 보고 있다고 판단한다.
constexpr lv_coord_t kFollowThreshold = 8;

void apply_fixed_font(lv_obj_t* label, const TextId id) noexcept {
  if (label != nullptr) {
    lv_obj_set_style_text_font(
        label, generated::fixed_font(generated::typography(id)), 0);
  }
}

void configure_container(lv_obj_t* object, hmi::ui::UiTheme& theme,
                         const bool card) noexcept {
  if (card) {
    theme.apply_card(object);
  } else {
    theme.apply_transparent(object);
  }
  lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

// 고정 font에 없는 문자를 피하려고 숫자만 쓰는 값은 control role font로 대신 그린다.
const lv_font_t* fallback_data_font() noexcept {
  return generated::fixed_font(generated::typography(TextId::mqtt_data_broker_title));
}

}  // namespace

MqttDataPage::~MqttDataPage() { destroy(); }

bool MqttDataPage::mount(lv_obj_t* parent, const PageContext& context) {
  if (parent == nullptr || root_ != nullptr || context.theme == nullptr ||
      !context.theme->initialized()) {
    return false;
  }
  context_ = context;
  config_ = mqtt_data::configuration();
  saved_broker_ = {};
  if (const auto* store = context_.mqtt_settings_store;
      store && store->load && store->load(store->context, saved_broker_) &&
      saved_broker_.valid() && mqtt_data::topics_are_utf8(saved_broker_)) {
    config_ = mqtt_data::with_broker(config_, saved_broker_);
  } else {
    saved_broker_ = {};
  }
  load_data_font();
  request_subscription();

  root_ = lv_obj_create(parent);
  if (root_ == nullptr) {
    destroy();
    return false;
  }
  configure_container(root_, *context_.theme, false);
  lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_pad_all(root_, 0, 0);
  lv_obj_set_style_pad_row(root_, 6, 0);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_COLUMN);
  if (!create_body(root_) || !create_footer(root_)) {
    destroy();
    return false;
  }
  timer_ = lv_timer_create(&MqttDataPage::handle_timer, kRefreshPeriodMs, this);
  if (timer_ == nullptr) {
    destroy();
    return false;
  }
  refresh(true);
  return true;
}

void MqttDataPage::load_data_font() noexcept {
  data_font_ = nullptr;
  if (!fonts_.initialize(generated::kUserFontManifest,
                         {this, &MqttDataPage::load_font,
                          &MqttDataPage::free_font})) {
    fonts_.reset();
    return;
  }
  const hmi::ui::FontResolution resolution = fonts_.resolve(kAsciiProbe);
  if (resolution.status == hmi::ui::FontResolveStatus::ok) {
    data_font_ = resolution.font;
  }
}

void MqttDataPage::request_subscription() noexcept {
  settings_rejected_ = false;
  if (context_.mqtt_monitor == nullptr || !config_.configured()) return;
  const auto& request = config_.subscription;
  // 같은 설정의 재요청은 기존 연결을 유지하므로 locale·theme 재구성에도 안전하다.
  const hmi::mqtt::MqttRequestResult result =
      context_.mqtt_monitor->request(request);
  settings_rejected_ = result == hmi::mqtt::MqttRequestResult::invalid_settings ||
                       result == hmi::mqtt::MqttRequestResult::unavailable;
}

lv_obj_t* MqttDataPage::create_text(lv_obj_t* parent, const TextId id,
                                    const hmi::ui::TextRole role) noexcept {
  lv_obj_t* label = hmi::ui::create_label(
      parent, generated::text(context_.locale, id).data(), *context_.theme, role);
  apply_fixed_font(label, id);
  return label;
}

lv_obj_t* MqttDataPage::create_group(lv_obj_t* parent, const TextId title) noexcept {
  lv_obj_t* group = lv_obj_create(parent);
  if (group == nullptr) {
    return nullptr;
  }
  // 제목과 값만 한 구획에 담아 상태 항목의 경계를 분명하게 보인다.
  context_.theme->apply_surface(group);
  lv_obj_set_size(group, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_clear_flag(group, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(group, 10, 0);
  lv_obj_set_style_pad_all(group, 8, 0);
  lv_obj_set_style_pad_row(group, 3, 0);
  lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
  if (create_text(group, title, hmi::ui::TextRole::kMuted) == nullptr) {
    return nullptr;
  }
  lv_obj_t* value = create_text(group, TextId::mqtt_data_last_none,
                                hmi::ui::TextRole::kBody);
  if (value != nullptr) {
    lv_obj_set_width(value, LV_PCT(100));
    lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
  }
  return value;
}

bool MqttDataPage::create_body(lv_obj_t* parent) noexcept {
  auto& theme = *context_.theme;
  lv_obj_t* body = lv_obj_create(parent);
  if (body == nullptr) {
    return false;
  }
  configure_container(body, theme, false);
  lv_obj_set_width(body, LV_PCT(100));
  lv_obj_set_flex_grow(body, 1);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_pad_column(body, 12, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);

  lv_obj_t* summary = lv_obj_create(body);
  lv_obj_t* payload_card = lv_obj_create(body);
  if (summary == nullptr || payload_card == nullptr) {
    return false;
  }
  configure_container(summary, theme, true);
  configure_container(payload_card, theme, true);
  lv_obj_set_size(summary, kSummaryWidth, LV_PCT(100));
  lv_obj_set_style_pad_all(summary, 10, 0);
  lv_obj_set_style_pad_row(summary, 8, 0);
  lv_obj_set_flex_flow(summary, LV_FLEX_FLOW_COLUMN);
  // 오류 문구가 길어져도 상태 항목이 잘리지 않도록 세로 scroll을 허용한다.
  lv_obj_add_flag(summary, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(summary, LV_DIR_VER);
  lv_obj_set_size(payload_card, 0, LV_PCT(100));
  lv_obj_set_flex_grow(payload_card, 1);
  lv_obj_set_style_pad_all(payload_card, 16, 0);
  lv_obj_set_style_pad_row(payload_card, 10, 0);
  lv_obj_set_flex_flow(payload_card, LV_FLEX_FLOW_COLUMN);

  status_label_ = create_group(summary, TextId::mqtt_data_status_title);
  if (status_label_ == nullptr) {
    return false;
  }
  error_label_ = create_text(lv_obj_get_parent(status_label_),
                             TextId::mqtt_data_error_connection_lost,
                             hmi::ui::TextRole::kMuted);
  broker_label_ = create_group(summary, TextId::mqtt_data_broker_title);
  topic_label_ = create_group(summary, TextId::mqtt_data_topic_title);
  count_label_ = create_group(summary, TextId::mqtt_data_count_title);
  last_label_ = create_group(summary, TextId::mqtt_data_last_title);
  publish_topic_label_ = create_group(summary, TextId::mqtt_data_publish_topic);
  if (error_label_ == nullptr || broker_label_ == nullptr ||
      topic_label_ == nullptr || count_label_ == nullptr ||
      last_label_ == nullptr || publish_topic_label_ == nullptr) {
    return false;
  }
  lv_obj_set_width(error_label_, LV_PCT(100));
  lv_label_set_long_mode(error_label_, LV_LABEL_LONG_WRAP);

  auto* broker_button = hmi::ui::create_button(lv_obj_get_parent(broker_label_),
      generated::text(context_.locale, TextId::mqtt_data_broker_settings).data(),
      theme, hmi::ui::ButtonVariant::kSecondary, &MqttDataPage::handle_event, this);
  if (broker_button == nullptr) return false;
  apply_fixed_font(lv_obj_get_child(broker_button, 0), TextId::mqtt_data_broker_settings);

  if (create_text(payload_card, TextId::mqtt_data_payload_title,
                  hmi::ui::TextRole::kTitle) == nullptr) {
    return false;
  }
  lv_obj_t* history_hint = create_text(payload_card, TextId::mqtt_data_payload_history,
                                       hmi::ui::TextRole::kMuted);
  if (history_hint == nullptr) {
    return false;
  }
  const hmi::i18n::FormatArgument capacity = hmi::i18n::FormatArgument::number(
      "count", static_cast<std::uint32_t>(kDisplayedEntries));
  std::array<char, 128U> hint{};
  if (hmi::i18n::format_to(
          generated::text(context_.locale, TextId::mqtt_data_payload_history),
          &capacity, 1U, hint.data(), hint.size())
          .status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(history_hint, hint.data());
  }
  lv_obj_set_width(history_hint, LV_PCT(100));
  lv_label_set_long_mode(history_hint, LV_LABEL_LONG_WRAP);

  payload_list_ = lv_obj_create(payload_card);
  if (payload_list_ == nullptr) {
    return false;
  }
  theme.apply_surface(payload_list_);
  lv_obj_set_width(payload_list_, LV_PCT(100));
  lv_obj_set_flex_grow(payload_list_, 1);
  lv_obj_set_style_radius(payload_list_, 10, 0);
  lv_obj_set_style_pad_all(payload_list_, 12, 0);
  lv_obj_set_style_pad_row(payload_list_, 8, 0);
  lv_obj_set_flex_flow(payload_list_, LV_FLEX_FLOW_COLUMN);
  // 기록이 영역보다 길어지면 목록 안에서만 세로 scroll한다.
  lv_obj_add_flag(payload_list_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(payload_list_, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(payload_list_, LV_SCROLLBAR_MODE_AUTO);
  empty_label_ = create_text(payload_list_, TextId::mqtt_data_payload_empty,
                             hmi::ui::TextRole::kBody);
  payload_note_ = create_text(payload_card, TextId::mqtt_data_payload_truncated,
                              hmi::ui::TextRole::kMuted);
  if (empty_label_ == nullptr || payload_note_ == nullptr) {
    return false;
  }
  lv_obj_set_width(empty_label_, LV_PCT(100));
  lv_label_set_long_mode(empty_label_, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(payload_note_, LV_PCT(100));
  lv_label_set_long_mode(payload_note_, LV_LABEL_LONG_WRAP);

  {
    publish_actions_ = lv_obj_create(payload_card);
    auto* actions = publish_actions_;
    if (actions == nullptr) return false;
    configure_container(actions, theme, false);
    lv_obj_set_size(actions, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(actions, 0, 0);
    lv_obj_set_style_pad_column(actions, 12, 0);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    publish_button_ = hmi::ui::create_button(actions,
        generated::text(context_.locale, TextId::mqtt_data_publish_send).data(),
        theme, hmi::ui::ButtonVariant::kPrimary, &MqttDataPage::handle_event, this);
    if (publish_button_ == nullptr) return false;
    apply_fixed_font(lv_obj_get_child(publish_button_, 0), TextId::mqtt_data_publish_send);
    publish_status_ = create_text(actions, TextId::mqtt_data_publish_queued, hmi::ui::TextRole::kMuted);
    if (publish_status_ == nullptr) return false;
    lv_obj_set_flex_grow(publish_status_, 1);
    lv_obj_add_flag(publish_status_, LV_OBJ_FLAG_HIDDEN);
  }

  refresh_endpoint();
  return true;
}

void MqttDataPage::refresh_endpoint() noexcept {
  auto* publish_group = lv_obj_get_parent(publish_topic_label_);
  if (config_.publish_topic[0]) {
    set_data_text(publish_topic_label_, config_.publish_topic);
    lv_obj_clear_flag(publish_group, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(publish_actions_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(publish_group, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(publish_actions_, LV_OBJ_FLAG_HIDDEN);
  }
  if (!config_.configured()) return;
  std::array<char, hmi::mqtt::kMqttHostCapacity + 8U> broker{};
  std::snprintf(broker.data(), broker.size(), "%s:%u", config_.subscription.host,
                static_cast<unsigned>(config_.subscription.port));
  set_data_text(broker_label_, broker.data());
  set_data_text(topic_label_, config_.subscription.topic);
}

bool MqttDataPage::create_footer(lv_obj_t* parent) noexcept {
  lv_obj_t* footer = create_text(parent, TextId::mqtt_data_footer,
                                 hmi::ui::TextRole::kMuted);
  if (footer == nullptr) {
    return false;
  }
  lv_obj_set_width(footer, LV_PCT(100));
  lv_label_set_long_mode(footer, LV_LABEL_LONG_WRAP);
  return true;
}

void MqttDataPage::set_catalog_text(lv_obj_t* label, const TextId id) noexcept {
  if (label == nullptr) {
    return;
  }
  lv_label_set_text(label, generated::text(context_.locale, id).data());
  apply_fixed_font(label, id);
}

void MqttDataPage::set_data_text(lv_obj_t* label, const char* text) noexcept {
  if (label == nullptr) {
    return;
  }
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(
      label, data_font_ != nullptr ? data_font_ : fallback_data_font(), 0);
}

const hmi::mqtt::MqttMonitor* MqttDataPage::active_monitor() const noexcept {
  return config_.configured() && !settings_rejected_ ? context_.mqtt_monitor : nullptr;
}

void MqttDataPage::refresh(const bool force) noexcept {
  const hmi::mqtt::MqttMonitor* monitor = active_monitor();
  const hmi::mqtt::MqttMonitorSnapshot snapshot =
      monitor != nullptr ? monitor->snapshot() : hmi::mqtt::MqttMonitorSnapshot{};
  const std::uint32_t elapsed_seconds = snapshot.last_message_elapsed_ms / 1000U;
  const bool changed = force || !rendered_ ||
                       snapshot.revision != rendered_revision_;
  if (changed) {
    refresh_status(snapshot);
    refresh_data(snapshot);
  }
  if (changed || elapsed_seconds != rendered_elapsed_seconds_) {
    refresh_last(snapshot);
  }
  rendered_ = true;
  rendered_revision_ = snapshot.revision;
  rendered_elapsed_seconds_ = elapsed_seconds;
}

void MqttDataPage::refresh_status(
    const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept {
  mqtt_data::StatusInput input;
  input.monitor_available = context_.mqtt_monitor != nullptr;
  input.configured = config_.configured();
  input.settings_rejected = settings_rejected_;
  const mqtt_data::StatusKind kind = mqtt_data::status_kind(input, snapshot);
  set_catalog_text(status_label_, mqtt_data::status_text(kind));
  if (publish_button_ != nullptr) {
    if (snapshot.state == hmi::mqtt::MqttMonitorState::receiving) {
      lv_obj_clear_state(publish_button_, LV_STATE_DISABLED);
    } else {
      lv_obj_add_state(publish_button_, LV_STATE_DISABLED);
    }
  }

  if (!mqtt_data::shows_error(kind, snapshot.last_error)) {
    lv_obj_add_flag(error_label_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  const std::string_view reason =
      generated::text(context_.locale, mqtt_data::error_text(snapshot.last_error));
  const hmi::i18n::FormatArgument argument =
      hmi::i18n::FormatArgument::text("reason", reason);
  std::array<char, 160U> buffer{};
  if (hmi::i18n::format_to(
          generated::text(context_.locale, TextId::mqtt_data_error_recent),
          &argument, 1U, buffer.data(), buffer.size())
          .status != hmi::i18n::FormatStatus::ok) {
    lv_obj_add_flag(error_label_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_label_set_text(error_label_, buffer.data());
  apply_fixed_font(error_label_, TextId::mqtt_data_error_recent);
  lv_obj_clear_flag(error_label_, LV_OBJ_FLAG_HIDDEN);
}

void MqttDataPage::refresh_data(
    const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept {
  std::array<char, 16U> count{};
  std::snprintf(count.data(), count.size(), "%lu",
                static_cast<unsigned long>(snapshot.message_count));
  set_data_text(count_label_, count.data());

  // 잘림 안내가 목록의 높이를 바꾸기 전에 사용자가 맨 아래를 읽는지 확인한다.
  lv_obj_update_layout(payload_list_);
  const bool follow = entry_count_ == 0U || lv_obj_get_scroll_bottom(payload_list_) <= kFollowThreshold;
  refresh_note(snapshot);
  if (!config_.configured()) {
    set_catalog_text(empty_label_, TextId::mqtt_data_payload_not_configured);
    clear_entries();
    lv_obj_clear_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
  } else {
    set_catalog_text(empty_label_, TextId::mqtt_data_payload_empty);
    sync_history(follow);
  }
}

void MqttDataPage::refresh_note(
    const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept {
  // 잘림 안내가 font 안내보다 payload 해석에 중요하므로 먼저 보인다.
  if (snapshot.has_message && snapshot.payload_truncated) {
    const std::array<hmi::i18n::FormatArgument, 2U> arguments = {
        hmi::i18n::FormatArgument::number("shown", snapshot.payload_bytes),
        hmi::i18n::FormatArgument::number("total", snapshot.payload_total_bytes)};
    std::array<char, 96U> buffer{};
    if (hmi::i18n::format_to(
            generated::text(context_.locale, TextId::mqtt_data_payload_truncated),
            arguments.data(), arguments.size(), buffer.data(), buffer.size())
            .status == hmi::i18n::FormatStatus::ok) {
      lv_label_set_text(payload_note_, buffer.data());
      apply_fixed_font(payload_note_, TextId::mqtt_data_payload_truncated);
      lv_obj_clear_flag(payload_note_, LV_OBJ_FLAG_HIDDEN);
      return;
    }
  }
  if (data_font_ == nullptr) {
    set_catalog_text(payload_note_, TextId::mqtt_data_payload_font_unavailable);
    lv_obj_clear_flag(payload_note_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_add_flag(payload_note_, LV_OBJ_FLAG_HIDDEN);
}

void MqttDataPage::refresh_last(
    const hmi::mqtt::MqttMonitorSnapshot& snapshot) noexcept {
  if (!snapshot.has_message) {
    set_catalog_text(last_label_, TextId::mqtt_data_last_none);
    return;
  }
  const hmi::i18n::FormatArgument argument = hmi::i18n::FormatArgument::number(
      "seconds", snapshot.last_message_elapsed_ms / 1000U);
  std::array<char, 48U> buffer{};
  if (hmi::i18n::format_to(
          generated::text(context_.locale, TextId::mqtt_data_last_seconds),
          &argument, 1U, buffer.data(), buffer.size())
          .status == hmi::i18n::FormatStatus::ok) {
    lv_label_set_text(last_label_, buffer.data());
    apply_fixed_font(last_label_, TextId::mqtt_data_last_seconds);
  }
}

void MqttDataPage::sync_history(bool follow) noexcept {
  if (payload_list_ == nullptr) {
    return;
  }
  const hmi::mqtt::MqttMonitor* monitor = active_monitor();
  const hmi::mqtt::MqttMessageHistory* history =
      monitor != nullptr ? &monitor->history() : nullptr;
  const std::size_t size = history != nullptr ? history->size() : 0U;
  // 구독이 다시 시작되면 sequence가 1부터 다시 시작하므로 목록을 새로 만든다.
  if (size == 0U ||
      (entry_count_ != 0U &&
       history->at(size - 1U).sequence < entry_sequences_[entry_count_ - 1U])) {
    clear_entries();
  }
  if (size == 0U) {
    lv_obj_clear_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    return;
  }

  follow = follow || entry_count_ == 0U;
  const std::uint32_t oldest = history->at(0U).sequence;
  while (entry_count_ != 0U && entry_sequences_[0] < oldest) {
    remove_oldest_entry(!follow);
  }
  const std::uint32_t last_rendered =
      entry_count_ != 0U ? entry_sequences_[entry_count_ - 1U] : 0U;
  lv_obj_t* newest = nullptr;
  // 표시 상한보다 오래된 기록은 만들자마자 지울 label이므로 건너뛴다.
  const std::size_t first = size > kDisplayedEntries ? size - kDisplayedEntries : 0U;
  for (std::size_t index = first; index < size; ++index) {
    const hmi::mqtt::MqttHistoryEntry entry = history->at(index);
    if (entry.sequence <= last_rendered) {
      continue;
    }
    if (entry_count_ == entry_sequences_.size()) {
      remove_oldest_entry(!follow);
    }
    if (lv_obj_t* label = append_entry(entry)) {
      newest = label;
    }
  }
  // 빈 기록 안내도 목록 높이에 영향을 주므로 scroll 전에 표시 여부를 정한다.
  if (entry_count_ == 0U) {
    lv_obj_clear_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
  }
  if (newest != nullptr && follow) {
    // 목록 높이보다 긴 항목도 끝까지 보이도록 항목 위치가 아니라 목록 맨 아래로 이동한다.
    lv_obj_update_layout(payload_list_);
    lv_obj_scroll_to_y(payload_list_,
                       lv_obj_get_scroll_y(payload_list_) +
                           lv_obj_get_scroll_bottom(payload_list_),
                       LV_ANIM_OFF);
  }
}

lv_obj_t* MqttDataPage::append_entry(
    const hmi::mqtt::MqttHistoryEntry& entry) noexcept {
  const int prefix = std::snprintf(payload_text_.data(), payload_text_.size(),
                                   "#%lu  ",
                                   static_cast<unsigned long>(entry.sequence));
  if (prefix <= 0 || static_cast<std::size_t>(prefix) >= payload_text_.size()) {
    return nullptr;
  }
  std::size_t length = static_cast<std::size_t>(prefix);
  length += mqtt_data::to_display_text(reinterpret_cast<const std::uint8_t*>(entry.topic),
                                      entry.topic_length, payload_text_.data() + length,
                                      hmi::mqtt::kMqttTopicCapacity);
  payload_text_[length++] = '\n';
  // 잘림 표시 `...`과 NUL 자리를 남기고 payload를 ASCII 표시 문자열로 바꾼다.
  constexpr std::size_t kEllipsisBytes = 4U;
  const std::size_t room = payload_text_.size() - length - kEllipsisBytes;
  length += mqtt_data::to_display_text(entry.data, entry.length, payload_text_.data() + length, room);
  if (entry.total_bytes > entry.length) {
    std::memcpy(payload_text_.data() + length, "...", kEllipsisBytes);
  }

  lv_obj_t* label = hmi::ui::create_label(payload_list_, payload_text_.data(),
                                          *context_.theme, hmi::ui::TextRole::kBody);
  if (label == nullptr) {
    return nullptr;
  }
  lv_obj_set_width(label, LV_PCT(100));
  lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(
      label, data_font_ != nullptr ? data_font_ : fallback_data_font(), 0);
  // 항목 사이에 글자색 기반의 옅은 구분선을 둬 light·dark theme에서 모두 경계가 보이게 한다.
  lv_obj_set_style_pad_bottom(label, 6, 0);
  lv_obj_set_style_border_side(label, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(label, 1, 0);
  lv_obj_set_style_border_color(
      label, lv_obj_get_style_text_color(label, LV_PART_MAIN), 0);
  lv_obj_set_style_border_opa(label, LV_OPA_20, 0);
  entry_sequences_[entry_count_++] = entry.sequence;
  return label;
}

void MqttDataPage::remove_oldest_entry(const bool keep_view) noexcept {
  if (entry_count_ == 0U) {
    return;
  }
  lv_obj_t* oldest = lv_obj_get_child(payload_list_, kFirstEntryChild);
  if (oldest != nullptr) {
    // 위쪽 항목이 사라져도 사용자가 읽던 항목이 같은 자리에 남도록 그 높이만큼 되돌린다.
    const lv_coord_t removed =
        lv_obj_get_height(oldest) +
        lv_obj_get_style_pad_row(payload_list_, LV_PART_MAIN);
    const lv_coord_t scroll_y = lv_obj_get_scroll_y(payload_list_);
    lv_obj_del(oldest);
    if (keep_view) {
      lv_obj_update_layout(payload_list_);
      lv_obj_scroll_to_y(payload_list_, scroll_y > removed ? scroll_y - removed : 0,
                         LV_ANIM_OFF);
    }
  }
  for (std::size_t index = 1U; index < entry_count_; ++index) {
    entry_sequences_[index - 1U] = entry_sequences_[index];
  }
  --entry_count_;
}

void MqttDataPage::clear_entries() noexcept {
  while (entry_count_ != 0U) {
    remove_oldest_entry(false);
  }
}

void MqttDataPage::handle_event(lv_event_t* event) {
  if (event == nullptr || lv_event_get_code(event) != LV_EVENT_SHORT_CLICKED) {
    return;
  }
  auto* self = static_cast<MqttDataPage*>(lv_event_get_user_data(event));
  if (self == nullptr) {
    return;
  }
  if (lv_event_get_target(event) != self->publish_button_) {
    self->open_broker_settings();
  } else if (!lv_obj_has_state(self->publish_button_, LV_STATE_DISABLED)) {
    self->publish_sample();
  }
}

void MqttDataPage::publish_sample() noexcept {
  if (context_.mqtt_monitor == nullptr || publish_status_ == nullptr) return;
  std::array<char, 32> data{};
  const int size = std::snprintf(data.data(), data.size(), "mqtt-data-%lu",
                                 static_cast<unsigned long>(++publish_sequence_));
  const auto result = context_.mqtt_monitor->publish(config_.publish_topic,
      reinterpret_cast<const std::uint8_t*>(data.data()), static_cast<std::size_t>(size));
  using hmi::mqtt::MqttPublishResult;
  set_catalog_text(publish_status_, result == MqttPublishResult::queued
      ? TextId::mqtt_data_publish_queued : result == MqttPublishResult::queue_full
      ? TextId::mqtt_data_publish_full : TextId::mqtt_data_publish_failed);
  lv_obj_clear_flag(publish_status_, LV_OBJ_FLAG_HIDDEN);
}

void MqttDataPage::set_locale(hmi::i18n::Locale locale) {
  if (root_ == nullptr || locale == context_.locale) return;
  lv_obj_update_layout(payload_list_);
  const bool follow = lv_obj_get_scroll_bottom(payload_list_) <= kFollowThreshold;
  const auto offset = lv_obj_get_scroll_y(payload_list_);
  lv_obj_t* parent = lv_obj_get_parent(root_);
  auto context = context_;
  context.locale = locale;
  destroy();
  if (mount(parent, context) && !follow) {
    lv_obj_update_layout(payload_list_);
    lv_obj_scroll_to_y(payload_list_, offset, LV_ANIM_OFF);
  }
}

void MqttDataPage::theme_changed() {
  if (broker_progress_.spinner) {
    lv_obj_set_style_arc_color(broker_progress_.spinner, context_.theme->accent_color(), LV_PART_INDICATOR);
  }
  for (std::size_t index = 0; index < entry_count_; ++index) {
    lv_obj_t* label = lv_obj_get_child(payload_list_, kFirstEntryChild + index);
    if (label != nullptr) lv_obj_set_style_border_color(label, lv_obj_get_style_text_color(label, 0), 0);
  }
}

void MqttDataPage::handle_timer(lv_timer_t* timer) noexcept {
  auto* self =
      timer == nullptr ? nullptr : static_cast<MqttDataPage*>(timer->user_data);
  if (self != nullptr) {
    self->poll_broker_attempt();
    if (self->broker_attempt_ == BrokerAttempt::idle) self->refresh(false);
  }
}

lv_font_t* MqttDataPage::load_font(void*, const char* relative_path,
                                   const std::uint32_t size_bytes,
                                   const std::uint32_t crc32) noexcept {
  return hmi::ui::load_embedded_font(
      {hmi_sample_suite_embedded_user_fonts, HMI_SAMPLE_SUITE_EMBEDDED_USER_FONTS_COUNT},
      relative_path, size_bytes, crc32);
}

void MqttDataPage::free_font(void*, lv_font_t* font) noexcept { lv_font_free(font); }

void MqttDataPage::destroy() noexcept {
  if (timer_ != nullptr) {
    lv_timer_del(timer_);
    timer_ = nullptr;
  }
  cancel_broker_attempt();
  // 공통 모달은 화면 소유 위젯이므로 페이지보다 먼저 정리한다.
  if (broker_settings_ != nullptr) lv_obj_del(broker_settings_);
  if (root_ != nullptr) {
    lv_obj_del(root_);
  }
  // font를 참조하는 widget을 모두 지운 뒤에 font를 해제한다. 연결은 앱 수명 동안 유지한다.
  fonts_.reset();
  data_font_ = nullptr;
  root_ = nullptr;
  broker_settings_ = nullptr;
  broker_form_ = nullptr;
  broker_progress_ = {};
  broker_host_input_ = nullptr;
  broker_port_input_ = nullptr;
  subscribe_input_ = nullptr;
  publish_input_ = nullptr;
  cancel_button_ = nullptr;
  broker_feedback_ = nullptr;
  active_broker_field_ = nullptr;
  publish_button_ = nullptr;
  publish_status_ = nullptr;
  publish_topic_label_ = nullptr;
  publish_actions_ = nullptr;
  status_label_ = nullptr;
  error_label_ = nullptr;
  broker_label_ = nullptr;
  topic_label_ = nullptr;
  count_label_ = nullptr;
  last_label_ = nullptr;
  payload_list_ = nullptr;
  empty_label_ = nullptr;
  payload_note_ = nullptr;
  entry_sequences_.fill(0U);
  entry_count_ = 0U;
  settings_rejected_ = false;
  rendered_ = false;
  rendered_revision_ = 0U;
  rendered_elapsed_seconds_ = 0U;
  payload_text_.fill('\0');
  context_ = {};
}

}  // namespace hmi::samples::suite
