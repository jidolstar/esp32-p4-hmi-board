#pragma once

#include <array>
#include <atomic>
#include <cstdio>

#include "hmi/audio/pcm_stream.hpp"
#include "hmi/storage/wav_reader.hpp"

namespace hmi::storage {

enum class WavStatus : std::uint8_t {
  idle, loading, ready, busy, no_card, missing, invalid, unsupported, read_failed,
};

/**
 * 한 작업 태스크가 파일을 읽고 하나의 오디오 소비자가 PCM을 받는다.
 * 생산자는 reset할 때만 읽기 위치를 재설정한다. 호출자는 reset 전에 오디오를 정지한다.
 */
class WavStream {
 public:
  ~WavStream() { close(); }

  void reset() noexcept;
  void open(std::FILE *file) noexcept;
  void fail(WavStatus status) noexcept;
  /** 한 번에 최대 1024 출력 프레임을 만든다. 입력이 끝나면 파일을 닫는다. */
  void fill() noexcept;
  void close() noexcept;
  [[nodiscard]] bool reading() const noexcept { return file_ != nullptr; }
  [[nodiscard]] WavStatus status() const noexcept { return status_.load(std::memory_order_acquire); }
  [[nodiscard]] hmi::audio::PcmStream stream() noexcept;

 private:
  static bool read_at(void *context, std::uint64_t offset, std::uint8_t *data, std::size_t size);
  bool next_sample() noexcept;
  std::size_t peek(std::int16_t *out, std::size_t capacity) const noexcept;

  static constexpr std::size_t kQueueFrames = 8192;
  std::array<std::int16_t, kQueueFrames> pcm_{};
  std::atomic<std::uint32_t> write_{0};
  std::atomic<std::uint32_t> read_{0};
  std::atomic<WavStatus> status_{WavStatus::idle};
  std::FILE *file_ = nullptr;
  WavInfo info_{};
  std::array<std::uint8_t, 3072> input_{};
  std::size_t input_size_ = 0;
  std::size_t input_at_ = 0;
  std::uint32_t bytes_left_ = 0;
  std::size_t total_frames_ = 0;
  std::uint32_t sample_ticks_ = 0;
  std::int16_t source_sample_ = 0;
};

}  // namespace hmi::storage
