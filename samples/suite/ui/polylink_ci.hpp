#pragma once

#include "hmi/ui/theme.hpp"

namespace hmi::samples::suite {

/** 샘플이 사용하는 정적 CI 테마 목록이다. 두 호스트가 같은 프리셋을 적용한다. */
[[nodiscard]] hmi::ui::ThemeDefinitions polylink_themes() noexcept;

/** 대시보드용 수평형 로고를 배치한다. 반환된 타일과 이미지는 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_polylink_brand_tile(lv_obj_t *parent,
                                                  hmi::ui::UiTheme &theme) noexcept;

}  // namespace hmi::samples::suite
