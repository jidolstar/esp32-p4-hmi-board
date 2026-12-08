#pragma once

namespace hmi::samples::suite::basic_text {

// 첫 화면은 자산 없이 부팅해야 하므로 기본 글꼴로 표시할 문구를 내장한다.
inline constexpr char kTitle[] = "HMI Sample";
inline constexpr char kTap[] = "Tap";
inline constexpr char kCountFormat[] = "Count: %lu";

}  // namespace hmi::samples::suite::basic_text
