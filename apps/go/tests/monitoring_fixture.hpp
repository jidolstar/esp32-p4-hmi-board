#pragma once

namespace go_fixture {

// GO JSON 응답 계약으로 구성한 비운영 측정 자료다.
inline constexpr char kSites[] = R"go_json(
{"success":true,"data":{"site_list":[{"id":"site-1","name":"가상농장","point_list":[{"id":"dp_01","name":"분만사 1실 전류","kind":"instant","unit":"A","scale_factor":"1"},
{"id":"dp_02","name":"분만사 2실 전류","kind":"instant","unit":"A","scale_factor":"1"},
{"id":"dp_03","name":"자돈사 1동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_04","name":"자돈사 2동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_05","name":"자돈사 3동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_06","name":"자돈사 4동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_07","name":"자돈사 5동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_08","name":"자돈사 6동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_09","name":"북쪽 환기동 출입구 인근 암모니아 센서 A-03","kind":"instant","unit":"ppm","scale_factor":"1"},
{"id":"dp_10","name":"자돈사 7동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_11","name":"자돈사 8동 유량","kind":"cumulative","unit":"L","scale_factor":"1"},
{"id":"dp_12","name":"자돈사 9동 유량","kind":"cumulative","unit":"L","scale_factor":"1"}]},
{"id":"site-2","name":"북부 스마트팜","point_list":[{"id":"dp_13","name":"육묘실 온도","kind":"instant","unit":"°C","scale_factor":"1"},
{"id":"dp_14","name":"생육실 온도","kind":"instant","unit":"°C","scale_factor":"1"},
{"id":"dp_15","name":"포장실 온도","kind":"instant","unit":"°C","scale_factor":"1"},
{"id":"dp_16","name":"육묘실 습도","kind":"instant","unit":"%","scale_factor":"1"},
{"id":"dp_17","name":"생육실 습도","kind":"instant","unit":"%","scale_factor":"1"},
{"id":"dp_18","name":"급수 탱크 수위","kind":"instant","unit":"m","scale_factor":"1"}]},
{"id":"site-3","name":"제2 수처리 시설","point_list":[{"id":"dp_19","name":"유입조 수위","kind":"instant","unit":"m","scale_factor":"1"},
{"id":"dp_20","name":"방류조 수위","kind":"instant","unit":"m","scale_factor":"1"},
{"id":"dp_21","name":"순환 펌프","kind":"state","unit":"","scale_factor":"1"}]}]},"meta":{"generated_at":"2026-12-17 09:42:18"}}
)go_json";

inline constexpr char kLatest[] = R"go_json(
{"success":true,"data":{"fields":["data_id","received_at","value","value_status"],"point_list":[{"point_id":"dp_01","data_list":[["1","2026-12-17 09:41:48","4.6","available"]]},
{"point_id":"dp_02","data_list":[["2","2026-12-17 06:42:18","4.2","available"]]},
{"point_id":"dp_03","data_list":[["3","2026-12-17 09:40:18","1184","available"]]},
{"point_id":"dp_04","data_list":[["4","2026-12-17 09:41:33","200","available"]]},
{"point_id":"dp_05","data_list":[["5","2026-12-17 09:41:18","0","available"]]},
{"point_id":"dp_07","data_list":[["7","2026-12-17 09:41:23","500","available"]]},
{"point_id":"dp_08","data_list":[["8","2026-12-17 09:28:18","600","available"]]},
{"point_id":"dp_09","data_list":[["9","2026-12-17 09:41:18","7.4","available"]]},
{"point_id":"dp_10","data_list":[["10","2026-12-17 09:41:18","700","available"]]},
{"point_id":"dp_11","data_list":[["11","2026-12-17 09:41:18","800","available"]]},
{"point_id":"dp_12","data_list":[["12","2026-12-17 09:41:18","900","available"]]},
{"point_id":"dp_13","data_list":[["13","2026-12-17 09:41:18","23.4","available"]]},
{"point_id":"dp_14","data_list":[["14","2026-12-17 09:41:18","24.1","available"]]},
{"point_id":"dp_15","data_list":[["15","2026-12-17 09:41:18","19.6","available"]]},
{"point_id":"dp_16","data_list":[["16","2026-12-17 09:41:18","75","available"]]},
{"point_id":"dp_17","data_list":[["17","2026-12-17 09:41:18","71","available"]]},
{"point_id":"dp_18","data_list":[["18","2026-12-17 09:41:18","82","available"]]},
{"point_id":"dp_19","data_list":[["19","2026-12-17 09:24:18","1.6","available"]]},
{"point_id":"dp_20","data_list":[["20","2026-12-17 09:41:18","1.2","available"]]},
{"point_id":"dp_21","data_list":[["21","2026-12-17 09:41:18","1","available"]]}]},"meta":{"mode":"latest","next_cursor":null}}
)go_json";

inline constexpr char kUsage[] = R"go_json(
{"success":true,"data":{"type":"usage","items":[{"point_id":"dp_03","today":{"value":"1184","received_at":"2026-12-17 09:40:18"},"yesterday":{"value":"4122"}},
{"point_id":"dp_04","today":{"value":"200","received_at":"2026-12-17 09:41:33"},"yesterday":{"value":"400"}},
{"point_id":"dp_05","today":{"value":"0","received_at":"2026-12-17 09:41:18"},"yesterday":{"value":"600"}},
{"point_id":"dp_07","today":{"value":"500","received_at":"2026-12-17 09:41:23"},"yesterday":{"value":"1000"}},
{"point_id":"dp_08","today":{"value":"600","received_at":"2026-12-17 09:28:18"},"yesterday":{"value":"1200"}},
{"point_id":"dp_10","today":{"value":"700","received_at":"2026-12-17 09:41:18"},"yesterday":{"value":"14290"}},
{"point_id":"dp_11","today":{"value":"800","received_at":"2026-12-17 09:41:18"},"yesterday":{"value":"1600"}},
{"point_id":"dp_12","today":{"value":"900","received_at":"2026-12-17 09:41:18"},"yesterday":{"value":"1800"}}]}}
)go_json";

inline constexpr char kExtrema[] = R"go_json(
{"success":true,"data":{"type":"extrema","items":[{"point_id":"dp_01","min":"4.1","max":"4.9"},
{"point_id":"dp_02","min":"4.1","max":"4.9"},
{"point_id":"dp_09","min":"4.2","max":"9.6"},
{"point_id":"dp_13","min":"4.1","max":"4.9"},
{"point_id":"dp_14","min":"4.1","max":"4.9"},
{"point_id":"dp_15","min":"4.1","max":"4.9"},
{"point_id":"dp_16","min":"4.1","max":"4.9"},
{"point_id":"dp_17","min":"4.1","max":"4.9"},
{"point_id":"dp_18","min":"4.1","max":"4.9"},
{"point_id":"dp_19","min":"4.1","max":"4.9"},
{"point_id":"dp_20","min":"4.1","max":"4.9"}]}}
)go_json";

}  // namespace go_fixture
