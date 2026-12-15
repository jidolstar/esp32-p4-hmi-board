#include <cassert>

#include "level_settings_adapter.hpp"
#include "sdl_lvgl_port.hpp"

namespace {

struct Source {
  unsigned reads = 0;
  std::size_t remaining = 1;

  hmi::audio::PcmStream stream() noexcept {
    return {this, 16000U,
            [](void* context, std::int16_t* samples, std::size_t) -> std::size_t {
              auto& source = *static_cast<Source*>(context);
              ++source.reads;
              samples[0] = 0;
              return source.remaining;
            },
            [](void* context, std::size_t count) {
              static_cast<Source*>(context)->remaining -= count;
            }};
  }
};

}  // namespace

int main() {
  using hmi::audio::ClipState;
  hmi::platform::windows::SdlLvglPort display;
  hmi::platform::windows::LevelSettingsAdapter settings(display);
  const auto level = settings.port();
  const auto port = settings.clip_playback_port();
  const auto snapshot = [&] { return port.snapshot(port.context); };
  Source source;

  assert(!port.pause(port.context) && !port.resume(port.context));
  assert(port.play_stream(port.context, source.stream()));
  assert(source.remaining == 0U && snapshot().state == ClipState::playing);
  assert(!port.play(port.context, {}) && !port.play_stream(port.context, {}));
  assert(snapshot().state == ClipState::playing);
  assert(port.pause(port.context) && snapshot().state == ClipState::paused);
  const auto paused_reads = source.reads;
  assert(!port.pause(port.context) && snapshot().state == ClipState::paused);
  assert(source.reads == paused_reads);
  assert(port.resume(port.context) && snapshot().state == ClipState::playing);
  assert(!port.resume(port.context));
  assert(port.stop(port.context) && port.stop(port.context));
  const auto stopped_reads = source.reads;
  assert(snapshot().state == ClipState::stopped && snapshot().position_frames == 0U);
  assert(source.reads == stopped_reads);

  constexpr std::int16_t sample = 0;
  assert(level.save_volume(level.context, 0U));
  assert(!port.play(port.context, {&sample, 1U}) && !port.play_stream(port.context, source.stream()));
  assert(snapshot().state == ClipState::stopped && source.reads == stopped_reads);
  assert(level.save_volume(level.context, 10U));
  assert(port.play_stream(port.context, source.stream()));
  assert(port.stop(port.context));
}
