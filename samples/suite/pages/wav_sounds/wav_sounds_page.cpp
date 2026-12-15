#include "pages/wav_sounds/wav_sounds_page.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "hmi/i18n/format.hpp"
#include "hmi/ui/components.hpp"
#include "i18n/catalog.hpp"

namespace hmi::samples::suite {
namespace {

using generated::TextId;
using hmi::audio::ClipState;
using hmi::audio::PreviewClip;
using hmi::storage::WavStatus;
constexpr char kSdWavFile[] = "HMI.WAV";
using hmi::ui::ButtonVariant;
using hmi::ui::TextRole;

// 7인치 sample-suite의 음원 5개를 16 kHz 모노 PCM으로 변환했다. 위치와 길이는 프레임 기준이다.
constexpr std::int16_t kStart[] = {
#include "generated/cook_start.inc"
};
constexpr std::int16_t kComplete[] = {
#include "generated/cook_end.inc"
};
constexpr std::int16_t kOpen[] = {
#include "generated/lid_open.inc"
};
constexpr std::int16_t kClose[] = {
#include "generated/lid_close.inc"
};
constexpr std::int16_t kHighlight[] = {
#include "generated/cooktech_start.inc"
};

struct Sound {
  TextId title;
  PreviewClip clip;
};

constexpr Sound kSounds[] = {
    {TextId::wav_sounds_item_start_title, {kStart, std::size(kStart)}},
    {TextId::wav_sounds_item_complete_title, {kComplete, std::size(kComplete)}},
    {TextId::wav_sounds_item_open_title, {kOpen, std::size(kOpen)}},
    {TextId::wav_sounds_item_close_title, {kClose, std::size(kClose)}},
    {TextId::wav_sounds_item_highlight_title, {kHighlight, std::size(kHighlight)}},
};

TextId status_text(ClipState state) {
  switch (state) {
    case ClipState::starting: return TextId::wav_sounds_status_starting;
    case ClipState::playing: return TextId::wav_sounds_status_playing;
    case ClipState::pausing: return TextId::wav_sounds_status_pausing;
    case ClipState::paused: return TextId::wav_sounds_status_paused;
    case ClipState::completed: return TextId::wav_sounds_status_completed;
    case ClipState::stopped: return TextId::wav_sounds_status_stopped;
    case ClipState::error: return TextId::wav_sounds_status_output;
    case ClipState::idle: return TextId::wav_sounds_status_ready;
  }
  return TextId::wav_sounds_status_ready;
}

TextId sd_status_text(WavStatus status) {
  switch (status) {
    case WavStatus::busy: return TextId::wav_sounds_sd_busy;
    case WavStatus::no_card: return TextId::wav_sounds_sd_no_card;
    case WavStatus::missing: return TextId::wav_sounds_sd_missing;
    case WavStatus::invalid: return TextId::wav_sounds_sd_invalid;
    case WavStatus::unsupported: return TextId::wav_sounds_sd_unsupported;
    case WavStatus::read_failed: return TextId::wav_sounds_sd_io_failed;
    case WavStatus::loading: return TextId::wav_sounds_status_starting;
    case WavStatus::idle:
    case WavStatus::ready: return TextId::wav_sounds_status_ready;
  }
  return TextId::wav_sounds_status_ready;
}

void update_caption(lv_obj_t *label, hmi::i18n::Locale locale, TextId id) {
  if (lv_label_get_text(label) != generated::text(locale, id).data()) {
    suite_text::label(label, locale, id);
  }
}

void set_enabled(lv_obj_t *button, bool enabled) {
  if (enabled) {
    lv_obj_clear_state(button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(button, LV_STATE_DISABLED);
  }
}

void format_frames(char (&buffer)[20], std::size_t frames) {
  const auto tenths = static_cast<unsigned long>(frames / (PreviewClip::kSampleRate / 10));
  std::snprintf(buffer, sizeof(buffer), "%lu:%02lu.%lu", tenths / 600, tenths / 10 % 60, tenths % 10);
}

lv_obj_t *panel(lv_obj_t *parent, hmi::ui::UiTheme &theme, int grow) {
  auto *result = lv_obj_create(parent);
  theme.apply_card(result);
  lv_obj_set_size(result, 0, LV_PCT(100));
  lv_obj_set_flex_grow(result, grow);
  lv_obj_set_flex_flow(result, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(result, 16, 0);
  lv_obj_set_style_pad_row(result, 10, 0);
  lv_obj_set_scroll_dir(result, LV_DIR_VER);
  return result;
}

}  // namespace

WavSoundsPage::~WavSoundsPage() {
  if (timer_) {
    lv_timer_del(timer_);
  }
  if (selected_ != kNoSelection) {
    stop_selected();
  }
  if (root_) {
    lv_obj_del(root_);
  }
}

bool WavSoundsPage::mount(lv_obj_t *parent, const PageContext &context) {
  static_assert(std::size(kSounds) == kClipCount);
  if (!parent || !context.theme || root_) {
    return false;
  }
  context_ = context;
  auto &theme = *context.theme;
  root_ = lv_obj_create(parent);
  lv_obj_remove_style_all(root_);
  theme.apply_surface(root_);
  lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_pad_all(root_, 16, 0);
  lv_obj_set_style_pad_column(root_, 16, 0);
  lv_obj_set_flex_flow(root_, LV_FLEX_FLOW_ROW);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

  auto *list = panel(root_, theme, 2);
  list_title_ = hmi::ui::create_label(list, "", theme, TextRole::kTitle);
  for (auto &button : clip_buttons_) {
    button = hmi::ui::create_button(list, "", theme, ButtonVariant::kSecondary, on_click, this);
    lv_obj_set_size(button, LV_PCT(100), 48);
    lv_obj_set_style_border_width(button, 2, LV_STATE_CHECKED);
    lv_obj_set_style_opa(button, LV_OPA_50, LV_STATE_DISABLED);
    hmi::ui::configure_multiline(lv_obj_get_child(button, 0), LV_PCT(100), LV_SIZE_CONTENT, 5,
                                 LV_TEXT_ALIGN_CENTER);
    set_enabled(button, context_.clip_playback.valid());
  }

  sd_button_ = hmi::ui::create_button(list, "", theme, ButtonVariant::kSecondary, on_click, this);
  lv_obj_set_size(sd_button_, LV_PCT(100), 48);
  lv_obj_set_style_border_width(sd_button_, 2, LV_STATE_CHECKED);
  lv_obj_set_style_opa(sd_button_, LV_OPA_50, LV_STATE_DISABLED);
  set_enabled(sd_button_, context.storage && context.clip_playback.valid() && context.clip_playback.play_stream);

  auto *player = panel(root_, theme, 3);
  title_ = hmi::ui::create_label(player, "", theme, TextRole::kTitle);
  status_ = hmi::ui::create_label(player, "", theme, TextRole::kMuted);
  hmi::ui::configure_multiline(title_, LV_PCT(100), LV_SIZE_CONTENT, 6);
  lv_obj_set_style_min_height(title_, 38, 0);
  hmi::ui::configure_multiline(status_, LV_PCT(100), LV_SIZE_CONTENT, 5);
  progress_ = lv_bar_create(player);
  lv_obj_set_size(progress_, LV_PCT(100), 14);
  lv_bar_set_range(progress_, 0, 1000);
  time_ = hmi::ui::create_label(player, "", theme, TextRole::kBody);
  hmi::ui::configure_multiline(time_, LV_PCT(100), LV_SIZE_CONTENT, 5);

  auto *actions = lv_obj_create(player);
  lv_obj_remove_style_all(actions);
  lv_obj_set_size(actions, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(actions, 10, 0);
  lv_obj_clear_flag(actions, LV_OBJ_FLAG_SCROLLABLE);
  primary_ = hmi::ui::create_button(actions, "", theme, ButtonVariant::kPrimary, on_click, this);
  stop_ = hmi::ui::create_button(actions, "", theme, ButtonVariant::kSecondary, on_click, this);
  for (auto *button : {primary_, stop_}) {
    lv_obj_set_height(button, 48);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_opa(button, LV_OPA_50, LV_STATE_DISABLED);
  }

  theme_changed();
  set_locale(context.locale);
  timer_ = lv_timer_create([](lv_timer_t *timer) {
    static_cast<WavSoundsPage *>(timer->user_data)->refresh();
  }, 50, this);
  return timer_ != nullptr;
}

void WavSoundsPage::set_locale(hmi::i18n::Locale locale) {
  context_.locale = locale;
  suite_text::label(list_title_, locale, TextId::wav_sounds_list_title);
  for (std::size_t index = 0; index < clip_buttons_.size(); ++index) {
    suite_text::label(lv_obj_get_child(clip_buttons_[index], 0), locale, kSounds[index].title);
  }
  suite_text::label(lv_obj_get_child(sd_button_, 0), locale, TextId::wav_sounds_sd_play);
  suite_text::label(lv_obj_get_child(stop_, 0), locale, TextId::wav_sounds_action_stop);
  refresh();
}

void WavSoundsPage::theme_changed() {
  const auto &palette = context_.theme->palette();
  lv_obj_set_style_bg_color(progress_, lv_color_hex(palette.border), LV_PART_MAIN);
  lv_obj_set_style_bg_color(progress_, lv_color_hex(palette.primary), LV_PART_INDICATOR);
  lv_obj_set_style_border_color(sd_button_, lv_color_hex(palette.primary), LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sd_button_, lv_color_hex(palette.elevated), LV_STATE_CHECKED);
  for (auto *button : clip_buttons_) {
    lv_obj_set_style_border_color(button, lv_color_hex(palette.primary), LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette.elevated), LV_STATE_CHECKED);
  }
}

void WavSoundsPage::on_click(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) {
    return;
  }
  auto &page = *static_cast<WavSoundsPage *>(lv_event_get_user_data(event));
  const auto &port = page.context_.clip_playback;
  if (!port.valid()) {
    return;
  }
  auto *button = lv_event_get_current_target(event);
  if (button == page.stop_) {
    page.stop_selected();
  } else if (button == page.primary_ && page.selected_ != kNoSelection) {
    const auto state = port.snapshot(port.context).state;
    if (state == ClipState::playing) {
      port.pause(port.context);
    } else if (state == ClipState::paused) {
      port.resume(port.context);
    } else if (state != ClipState::pausing && state != ClipState::starting && page.sd_status_ != WavStatus::loading) {
      page.play_selected();
    }
  } else {
    const auto iter = std::find(page.clip_buttons_.begin(), page.clip_buttons_.end(), button);
    if (button != page.sd_button_ && iter == page.clip_buttons_.end()) {
      return;
    }
    if (page.selected_ != kNoSelection) {
      auto *previous = page.selected_ == kSdIndex ? page.sd_button_ : page.clip_buttons_[page.selected_];
      lv_obj_clear_state(previous, LV_STATE_CHECKED);
    }
    if (page.selected_ == kSdIndex && button != page.sd_button_) {
      page.stop_selected();
    }
    page.selected_ = button == page.sd_button_
        ? kSdIndex : static_cast<std::size_t>(iter - page.clip_buttons_.begin());
    lv_obj_add_state(button, LV_STATE_CHECKED);
    page.play_selected();
  }
  page.refresh();
}

void WavSoundsPage::play_selected() {
  const auto &port = context_.clip_playback;
  if (selected_ != kSdIndex) {
    port.play(port.context, kSounds[selected_].clip);
    return;
  }
  if (!context_.storage || !port.play_stream || sd_status_ == WavStatus::loading) {
    return;
  }
  if (sd_status_ == WavStatus::ready && port.snapshot(port.context).state != ClipState::completed) {
    return;
  }
  port.stop(port.context);
  sd_frames_ = 0;
  sd_status_ = context_.storage->request_wav(kSdWavFile);
}

void WavSoundsPage::stop_selected() {
  const auto &port = context_.clip_playback;
  port.stop(port.context);
  if (selected_ == kSdIndex && context_.storage) {
    context_.storage->cancel_wav();
    sd_status_ = WavStatus::idle;
  }
}

void WavSoundsPage::poll_sd() {
  if (sd_status_ != WavStatus::loading && sd_status_ != WavStatus::ready) {
    return;
  }
  const auto &port = context_.clip_playback;
  sd_status_ = context_.storage->wav_status();
  if (sd_status_ != WavStatus::ready) {
    if (sd_status_ != WavStatus::loading) {
      port.stop(port.context);
      context_.storage->cancel_wav();
    }
    return;
  }
  if (!sd_frames_) {
    const auto source = context_.storage->wav_stream();
    sd_frames_ = source.frames;
    if (!port.play_stream(port.context, source)) {
      context_.storage->cancel_wav();
      sd_status_ = WavStatus::idle;
    }
  } else {
    const auto state = port.snapshot(port.context).state;
    if (state == ClipState::error || state == ClipState::completed || state == ClipState::stopped) {
      context_.storage->cancel_wav();
      sd_status_ = WavStatus::idle;
    }
  }
}

void WavSoundsPage::refresh() {
  const auto &port = context_.clip_playback;
  const auto locale = context_.locale;
  const bool sd = selected_ == kSdIndex;
  const bool selected = selected_ != kNoSelection;
  if (sd) {
    poll_sd();
  }
  const auto snapshot = selected && port.valid()
      ? port.snapshot(port.context) : hmi::audio::ClipPlaybackSnapshot{};
  const auto state = sd && sd_status_ == WavStatus::loading ? ClipState::starting : snapshot.state;
  const auto title = sd ? TextId::wav_sounds_sd_play :
                     selected ? kSounds[selected_].title : TextId::wav_sounds_player_empty_title;
  const auto status = sd && sd_status_ != WavStatus::idle && sd_status_ != WavStatus::ready
      ? sd_status_text(sd_status_) : status_text(state);
  update_caption(title_, locale, title);
  update_caption(status_, locale, port.valid() ? status : TextId::wav_sounds_status_unavailable);
  update_caption(lv_obj_get_child(primary_, 0), locale,
                 state == ClipState::playing ? TextId::wav_sounds_action_pause :
                 state == ClipState::paused ? TextId::wav_sounds_action_resume :
                 state == ClipState::completed ? TextId::wav_sounds_action_replay : TextId::wav_sounds_action_play);
  const bool transitioning = state == ClipState::starting || state == ClipState::pausing;
  set_enabled(primary_, selected && port.valid() && !transitioning);
  set_enabled(stop_, transitioning || state == ClipState::playing || state == ClipState::paused);

  const auto total = sd ? sd_frames_ : selected ? kSounds[selected_].clip.frames : 0;
  const auto position = std::min(snapshot.position_frames, total);
  lv_bar_set_value(progress_, total ? static_cast<int>(std::uint64_t{position} * 1000 / total) : 0,
                   LV_ANIM_OFF);

  char elapsed[20], duration[20], caption[96];
  format_frames(elapsed, position);
  format_frames(duration, total);
  const hmi::i18n::FormatArgument args[] = {
      hmi::i18n::FormatArgument::text("elapsed", elapsed),
      hmi::i18n::FormatArgument::text("total", duration),
  };
  const auto id = TextId::wav_sounds_time_progress;
  const auto format = hmi::i18n::format_to(generated::text(locale, id), args, std::size(args),
                                          caption, sizeof(caption));
  if (format.status == hmi::i18n::FormatStatus::ok && std::strcmp(lv_label_get_text(time_), caption) != 0) {
    lv_obj_set_style_text_font(time_, generated::fixed_font(generated::typography(id)), 0);
    lv_label_set_text(time_, caption);
  }
}

}  // namespace hmi::samples::suite
