cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/src")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(jc8012p4a1_camera_probe)

# esp_ipa 2.0.0에서 센서용 IPA 설정이 없으면 생성되는 stub에 NULL 선언이 빠진다.
# 진단에서 사용하는 고정 ISP 변환과 별개이므로 해당 컴포넌트에 표준 헤더만 보탠다.
idf_component_get_property(esp_ipa_lib espressif__esp_ipa COMPONENT_LIB)
target_compile_options(${esp_ipa_lib} PRIVATE -include stddef.h)
