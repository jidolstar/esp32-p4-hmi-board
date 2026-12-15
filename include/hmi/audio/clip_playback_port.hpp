#pragma once

#include "hmi/audio/pcm_stream.hpp"

namespace hmi::audio {

enum class ClipState : std::uint8_t {
  idle, starting, playing, pausing, paused, completed, stopped, error,
};

struct ClipPlaybackSnapshot {
  ClipState state = ClipState::idle;
  // 실제 출력 기준의 추정 위치다. 갱신 단위는 출력 장치에 따라 달라진다.
  std::size_t position_frames = 0;
};

/**
 * 호출 태스크에서 호스트 오디오를 제어한다. 잘못된 PCM과 음량 0인 재생 요청은
 * 기존 출력을 바꾸지 않고 거절한다. 시작과 출력 중 발생한 장치 오류는 error로 보고한다.
 * 일시정지는 playing, 재개는 paused에서 받는다. 출력 큐가 비면 완료가 먼저 올 수 있다.
 * PCM 원본은 재생 종료 또는 성공한 stop까지 유지한다. 그 뒤 포트가 원본을 읽지 않는다.
 */
struct ClipPlaybackPort {
  void *context = nullptr;
  bool (*play)(void *, PreviewClip) = nullptr;
  bool (*pause)(void *) = nullptr;
  bool (*resume)(void *) = nullptr;
  bool (*stop)(void *) = nullptr;
  ClipPlaybackSnapshot (*snapshot)(void *) = nullptr;
  bool (*play_stream)(void *, PcmStream) = nullptr;

  [[nodiscard]] bool valid() const noexcept {
    return context && play && pause && resume && stop && snapshot;
  }
};

}  // namespace hmi::audio
