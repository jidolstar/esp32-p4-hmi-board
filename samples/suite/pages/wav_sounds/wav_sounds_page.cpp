#include "pages/wav_sounds/wav_sounds_page.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "hmi/i18n/format.hpp"
#include "hmi/ui/layout.hpp"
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
  locale_ = context.locale;
  storage_ = context.storage;
  playback_ = context.clip_playback;
  auto &theme = *context.theme;
  using namespace hmi::ui;
  root_ = create_panel(parent, theme, PanelRole::surface, {LV_PCT(100), LV_PCT(100), 16, 16, LV_FLEX_FLOW_ROW});
  PanelLayout panel{0, LV_PCT(100), 16, 10};
  panel.scroll = true;
  panel.grow = 2;
  auto *list = create_panel(root_, theme, PanelRole::card, panel);
  list_title_ = create_paragraph(list, theme, TextRole::kTitle);
  if (!list_title_) return false;
  const auto clip_action = [&] {
    auto action = create_action(list, theme, {""}, ButtonVariant::kSecondary, on_click, this, LV_PCT(100));
    if (action) {
      auto *mark = create_selection_mark(action.button, theme);
      if (!mark) {
        lv_obj_del(action.button);
        return static_cast<lv_obj_t *>(nullptr);
      }
      theme.apply_selection(action.button);
      lv_obj_set_style_pad_hor(action.button, 36, 0);
      lv_obj_align(mark, LV_ALIGN_RIGHT_MID, 22, 0);
      configure_multiline(action.caption, LV_PCT(100), LV_SIZE_CONTENT, 5, LV_TEXT_ALIGN_CENTER);
    }
    return action.button;
  };
  for (auto &button : clip_buttons_) {
    button = clip_action();
    if (!button) return false;
    set_enabled(button, playback_.valid());
  }
  sd_button_ = clip_action();
  if (!sd_button_) return false;
  set_enabled(sd_button_, context.storage && context.clip_playback.valid() && context.clip_playback.play_stream);

  panel.grow = 3;
  auto *player = create_panel(root_, theme, PanelRole::card, panel);
  title_ = create_paragraph(player, theme, TextRole::kTitle, 6);
  status_ = create_paragraph(player, theme, TextRole::kMuted);
  progress_ = create_meter(player, theme, 1000);
  time_ = create_paragraph(player, theme, TextRole::kBody);
  auto *actions = create_panel(player, theme, PanelRole::plain,
                               {LV_PCT(100), LV_SIZE_CONTENT, 0, 10, LV_FLEX_FLOW_ROW});
  primary_ = create_action(actions, theme, {""}, ButtonVariant::kPrimary, on_click, this, 0).button;
  stop_ = create_action(actions, theme, {""}, ButtonVariant::kSecondary, on_click, this, 0).button;
  if (!title_ || !status_ || !progress_ || !time_ || !primary_ || !stop_) return false;
  lv_obj_set_style_min_height(title_, 38, 0);
  lv_obj_set_flex_grow(primary_, 1);
  lv_obj_set_flex_grow(stop_, 1);

  set_locale(context.locale);
  timer_ = lv_timer_create([](lv_timer_t *timer) {
    static_cast<WavSoundsPage *>(timer->user_data)->refresh();
  }, 50, this);
  return timer_ != nullptr;
}

void WavSoundsPage::set_locale(hmi::i18n::Locale locale) {
  locale_ = locale;
  suite_text::label(list_title_, locale, TextId::wav_sounds_list_title);
  for (std::size_t index = 0; index < clip_buttons_.size(); ++index) {
    suite_text::label(lv_obj_get_child(clip_buttons_[index], 0), locale, kSounds[index].title);
  }
  suite_text::label(lv_obj_get_child(sd_button_, 0), locale, TextId::wav_sounds_sd_play);
  suite_text::label(lv_obj_get_child(stop_, 0), locale, TextId::wav_sounds_action_stop);
  refresh();
}

void WavSoundsPage::on_click(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) {
    return;
  }
  auto &page = *static_cast<WavSoundsPage *>(lv_event_get_user_data(event));
  const auto &port = page.playback_;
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
      hmi::ui::set_selection_mark(lv_obj_get_child(previous, 1), false);
    }
    if (page.selected_ == kSdIndex && button != page.sd_button_) {
      page.stop_selected();
    }
    page.selected_ = button == page.sd_button_
        ? kSdIndex : static_cast<std::size_t>(iter - page.clip_buttons_.begin());
    lv_obj_add_state(button, LV_STATE_CHECKED);
    hmi::ui::set_selection_mark(lv_obj_get_child(button, 1), true);
    page.play_selected();
  }
  page.refresh();
}

void WavSoundsPage::play_selected() {
  const auto &port = playback_;
  if (selected_ != kSdIndex) {
    port.play(port.context, kSounds[selected_].clip);
    return;
  }
  if (!storage_ || !port.play_stream || sd_status_ == WavStatus::loading) {
    return;
  }
  if (sd_status_ == WavStatus::ready && port.snapshot(port.context).state != ClipState::completed) {
    return;
  }
  port.stop(port.context);
  sd_frames_ = 0;
  sd_status_ = storage_->request_wav(kSdWavFile);
}

void WavSoundsPage::stop_selected() {
  const auto &port = playback_;
  port.stop(port.context);
  if (selected_ == kSdIndex && storage_) {
    storage_->cancel_wav();
    sd_status_ = WavStatus::idle;
  }
}

void WavSoundsPage::poll_sd() {
  if (sd_status_ != WavStatus::loading && sd_status_ != WavStatus::ready) {
    return;
  }
  const auto &port = playback_;
  sd_status_ = storage_->wav_status();
  if (sd_status_ != WavStatus::ready) {
    if (sd_status_ != WavStatus::loading) {
      port.stop(port.context);
      storage_->cancel_wav();
    }
    return;
  }
  if (!sd_frames_) {
    const auto source = storage_->wav_stream();
    sd_frames_ = source.frames;
    if (!port.play_stream(port.context, source)) {
      storage_->cancel_wav();
      sd_status_ = WavStatus::idle;
    }
  } else {
    const auto state = port.snapshot(port.context).state;
    if (state == ClipState::error || state == ClipState::completed || state == ClipState::stopped) {
      storage_->cancel_wav();
      sd_status_ = WavStatus::idle;
    }
  }
}

void WavSoundsPage::refresh() {
  const auto &port = playback_;
  const auto locale = locale_;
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
