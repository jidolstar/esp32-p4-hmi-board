#pragma once

#include "hmi/ui/theme.hpp"

namespace hmi::samples::suite {

/** 샘플 프로필의 색상과 형태를 공통 LVGL 테마에 전달한다. */
inline hmi::ui::ThemeTokens suite_theme_tokens() {
  auto tokens = hmi::ui::default_theme_tokens();
  tokens.dark = {
      0x0C1424U,  // 배경
      0x152139U,  // 상단바
      0x111D32U,  // 패널
      0x1A2A44U,  // 카드
      0x405574U,  // 외곽선
      0x365CB8U,  // 기본 버튼
      0x2C4684U,  // 누른 기본 버튼
      0xA8C5FFU,  // 강조
      0xF2F6FFU,  // 본문
      0xB4C4DBU,  // 보조 문구
      0x136452U,  // 완료
      0x070D18U,  // 오버레이
  };
  tokens.light = {
      0xE9EFF7U,  // 배경
      0xFFFFFFU,  // 상단바
      0xF4F7FCU,  // 패널
      0xFFFFFFU,  // 카드
      0xCEDAEAU,  // 외곽선
      0x3457ADU,  // 기본 버튼
      0x263E80U,  // 누른 기본 버튼
      0x3158AEU,  // 강조
      0x142540U,  // 본문
      0x4D617CU,  // 보조 문구
      0x13745CU,  // 완료
      0x142540U,  // 오버레이
  };
  tokens.shape = {16, 18, 16, 10, 10, 18, false};
  return tokens;
}

}  // namespace hmi::samples::suite
