#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "hmi/connectivity/wifi_ap_web_controller.hpp"

namespace hmi::samples::suite::wifi_ap_web {

inline constexpr std::size_t kSwitchCount = 4U;
inline constexpr std::size_t kCommandQueueCapacity = 8U;

/** Web/HMI가 공유하는 고정 switch 식별자다. 외부 protocol과 맞춰 1부터 시작한다. */
enum class SwitchId : std::uint8_t {
  one = 1U,
  two = 2U,
  three = 3U,
  four = 4U,
};

/** transport가 controller에 전달하는 revision 기반 변경 명령이다. */
struct SwitchCommand {
  std::uint32_t expected_revision = 0U;
  std::uint8_t switch_id = 0U;
  bool value = false;
};

enum class CommandStatus : std::uint8_t {
  applied,
  unchanged,
  invalid_switch,
  inactive,
  stale_revision,
  revision_exhausted,
};

/** 명령 처리 뒤 transport가 응답을 만들 수 있는 작은 결과다. */
struct CommandResult {
  std::uint32_t revision = 0U;
  CommandStatus status = CommandStatus::inactive;
  std::uint8_t switch_id = 0U;
  bool value = false;
};

struct SwitchSnapshot {
  std::uint32_t revision = 0U;
  std::array<bool, kSwitchCount> switch_values{};
};

/** 샘플 화면과 브라우저가 공유하는 네 스위치의 상태·revision·명령 큐다.
 * 페이지가 소유하며, 세션을 연결한 동안 AP 컨트롤러에 빌려준다.
 */
class SwitchWebApplication final : public hmi::connectivity::WifiApWebApplication {
 public:
  [[nodiscard]] SwitchSnapshot snapshot() const noexcept { return switches_; }
  [[nodiscard]] CommandResult apply(const SwitchCommand& command, bool ready) noexcept;

  void reset_state() noexcept override;
  void discard_pending() noexcept override;
  hmi::connectivity::WifiApWebFrameStatus enqueue(
      std::uint32_t client_id, const char* frame, std::size_t size) noexcept override;
  bool process(const hmi::connectivity::WifiApWebController& session,
               std::uint32_t& client_id, char* output, std::size_t capacity) noexcept override;
  bool copy_snapshot(std::uint8_t client_count, char* output,
                     std::size_t capacity) const noexcept override;
  [[nodiscard]] std::uint32_t revision() const noexcept override { return switches_.revision; }

 private:
  struct PendingCommand {
    SwitchCommand command{};
    std::uint32_t client_id = 0U;
  };

  bool write_snapshot(std::uint8_t client_count, char* output, std::size_t capacity,
                      const char* result = nullptr) const noexcept;

  SwitchSnapshot switches_{};
  std::array<PendingCommand, kCommandQueueCapacity> command_queue_{};
  std::uint8_t queue_head_ = 0U;
  std::uint8_t queue_size_ = 0U;
};

static_assert(sizeof(SwitchWebApplication) <= 128U,
              "The demo keeps a bounded queue of decoded switch commands");

}  // namespace hmi::samples::suite::wifi_ap_web
