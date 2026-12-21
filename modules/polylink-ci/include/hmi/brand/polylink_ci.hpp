#pragma once

#include "hmi/ui/theme.hpp"

namespace hmi::brand {

/** PolyLink CI의 라이트·다크 프리셋이다. 정적 정의는 테마와 위젯보다 오래 유지된다. */
[[nodiscard]] hmi::ui::ThemeDefinitions polylink_themes() noexcept;

/** 수평형 로고를 배치한다. 반환된 타일과 이미지는 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_polylink_brand_tile(lv_obj_t *parent,
                                                  hmi::ui::UiTheme &theme) noexcept;

/** 어두운 배경용 Go 워드마크를 배치한다. 반환된 이미지는 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_polylink_go_wordmark(lv_obj_t *parent) noexcept;

/** 원색 CI 심볼을 밝은 타일 위에 배치한다. 반환된 위젯은 parent가 소유한다. */
[[nodiscard]] lv_obj_t *create_polylink_mark(lv_obj_t *parent, hmi::ui::UiTheme &theme) noexcept;

}  // namespace hmi::brand
