add_executable(hmi_sample_suite_basic_test tests/basic_interaction_test.cpp)
target_link_libraries(hmi_sample_suite_basic_test PRIVATE hmi_selected_app hmi_windows_lvgl)
add_test(NAME hmi_sample_suite_basic_interaction COMMAND hmi_sample_suite_basic_test)
set_tests_properties(hmi_sample_suite_basic_interaction PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

function(add_suite_module_test name source)
  add_executable(${name} "${PROJECT_SOURCE_DIR}/${source}")
  target_link_libraries(${name} PRIVATE hmi_selected_app)
  if(MSVC)
    target_compile_options(${name} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${name} PRIVATE -UNDEBUG)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

foreach(test utf8 editor hangul_composer input_model keyboard_layout)
  add_suite_module_test(hmi_text_${test} modules/text/tests/${test}_test.cpp)
endforeach()
add_suite_module_test(hmi_i18n_format modules/i18n/tests/format_test.cpp)
add_suite_module_test(hmi_settings_level modules/settings/tests/level_settings_test.cpp)
add_suite_module_test(hmi_wifi_sta_registration modules/connectivity/tests/wifi_sta_registration_test.cpp)
target_sources(hmi_wifi_sta_registration PRIVATE
  "${PROJECT_SOURCE_DIR}/platform/windows/connectivity/virtual_wifi_sta.cpp")
target_include_directories(hmi_wifi_sta_registration PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows")

add_suite_module_test(hmi_msc_sector_transfer boards/jc8012p4a1/tests/msc_sector_transfer_test.cpp)
