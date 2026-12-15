#pragma once

namespace hmi::boards::jc1060p470c { class Board; class Camera; class Storage; }
namespace hmi::boards::jc8012p4a1 { class Board; class Camera; class Storage; }

// 각 펌웨어에는 선택된 Board의 공개 타입만 연결한다.
namespace hmi::platform {
#if HMI_BOARD_JC1060P470C
namespace board_target = boards::jc1060p470c;
#else
namespace board_target = boards::jc8012p4a1;
#endif
}
