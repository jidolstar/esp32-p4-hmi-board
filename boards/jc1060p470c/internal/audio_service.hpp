#pragma once

#include <atomic>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "audio.hpp"
#include "storage.hpp"

class TwoWire;

namespace hmi::boards::jc1060p470c::internal {

/**
 * Board가 값으로 소유하는 단일 WAV worker다.
 *
 * 명령 queue는 마지막 요청 하나만 유지한다. WAV 전체를 적재하지 않고 worker stack의
 * 고정 chunk만 사용하며 SD와 codec 세부사항을 Audio facade 밖으로 노출하지 않는다.
 */
class AudioService {
 public:
  AudioService(Storage& storage, TwoWire& wire)
      : storage_(storage), wire_(wire) {}
  AudioService(const AudioService&) = delete;
  AudioService& operator=(const AudioService&) = delete;

  bool begin();
  bool play(const char* path);
  bool play(hmi::audio::PreviewClip clip, hmi::audio::PcmStream stream);
  bool pause();
  bool resume();
  bool stop();
  bool set_volume(std::uint8_t volume);
  [[nodiscard]] AudioStatus status() const noexcept;
  [[nodiscard]] AudioProbeResult probe(const char* path,
                                       AudioFileInfo& output) const;

 private:
  enum class CommandType : std::uint8_t { play, pcm, pause, resume, stop };
  struct Command {
    CommandType type = CommandType::stop;
    char path[257]{};
    hmi::audio::PreviewClip clip{};
    hmi::audio::PcmStream stream{};
    unsigned pcm_generation = 0;
  };

  static void worker_entry(void* context);
  void worker();
  AudioError play_file(const char* path, Command& next, bool& has_next,
                       bool& stopped);
  AudioError play_pcm(Command& next, bool& has_next, bool& stopped);
  void invalidate_pcm() noexcept;
  void set(AudioState state, AudioError error) noexcept;

  Storage& storage_;
  TwoWire& wire_;
  QueueHandle_t queue_ = nullptr;
  std::atomic<AudioState> state_{AudioState::idle};
  std::atomic<AudioError> error_{AudioError::none};
  std::atomic<std::uint32_t> position_ms_{0U};
  std::atomic<std::uint32_t> duration_ms_{0U};
  std::atomic<std::uint32_t> revision_{0U};
  std::atomic<std::uint8_t> volume_{100U};
  // stop과 PCM 큐 읽기/반납을 직렬화한다. I2S 전송 중에는 이 락을 잡지 않는다.
  portMUX_TYPE pcm_lock_ = portMUX_INITIALIZER_UNLOCKED;
  unsigned pcm_generation_ = 0;
};

static_assert(sizeof(AudioService) <= 96U,
              "AudioService state must stay bounded; PCM belongs to worker stack");

}  // namespace hmi::boards::jc1060p470c::internal
