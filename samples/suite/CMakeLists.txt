add_executable(hmi_sample_suite_basic_test tests/basic_interaction_test.cpp)
target_link_libraries(hmi_sample_suite_basic_test PRIVATE hmi_selected_app hmi_windows_lvgl)
add_test(NAME hmi_sample_suite_basic_interaction COMMAND hmi_sample_suite_basic_test)
set_tests_properties(hmi_sample_suite_basic_interaction PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

function(add_suite_test name source)
  add_executable(${name} "${PROJECT_SOURCE_DIR}/${source}")
  if(MSVC)
    target_compile_options(${name} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${name} PRIVATE -UNDEBUG)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

function(add_suite_module_test name source)
  add_suite_test(${name} "${source}")
  target_link_libraries(${name} PRIVATE hmi_selected_app)
endfunction()

foreach(test mqtt_monitor mqtt_message_history)
  add_suite_module_test(hmi_${test} modules/mqtt/tests/${test}_test.cpp)
endforeach()
foreach(test mqtt_packet_codec winsock_mqtt_client)
  add_suite_module_test(hmi_windows_${test} platform/windows/mqtt/tests/${test}_test.cpp)
endforeach()
add_executable(hmi_windows_mqtt_broker_test
  "${PROJECT_SOURCE_DIR}/platform/windows/mqtt/tests/mqtt_broker_integration_test.cpp")
target_link_libraries(hmi_windows_mqtt_broker_test PRIVATE hmi_selected_app)
add_suite_module_test(hmi_mqtt_data_interaction samples/suite/pages/mqtt_data/tests/mqtt_data_interaction_test.cpp)
target_link_libraries(hmi_mqtt_data_interaction PRIVATE hmi_windows_lvgl)
add_test(NAME hmi_mqtt_data_interaction_1024 COMMAND hmi_mqtt_data_interaction --compact)
set_tests_properties(hmi_mqtt_data_interaction hmi_mqtt_data_interaction_1024 PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

foreach(test utf8 editor hangul_composer input_model keyboard_layout)
  add_suite_module_test(hmi_text_${test} modules/text/tests/${test}_test.cpp)
endforeach()
add_suite_module_test(hmi_i18n_format modules/i18n/tests/format_test.cpp)
add_suite_module_test(hmi_settings_level modules/settings/tests/level_settings_test.cpp)
add_suite_module_test(hmi_wifi_sta_registration modules/connectivity/tests/wifi_sta_registration_test.cpp)
target_sources(hmi_wifi_sta_registration PRIVATE
  "${PROJECT_SOURCE_DIR}/platform/windows/connectivity/virtual_wifi_sta.cpp")
target_include_directories(hmi_wifi_sta_registration PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows")

add_suite_module_test(hmi_date_time modules/time/tests/date_time_test.cpp)
add_subdirectory("${PROJECT_SOURCE_DIR}/modules/ui/tests"
  "${CMAKE_CURRENT_BINARY_DIR}/ui-module-tests")
add_suite_module_test(hmi_rx8025t_calendar boards/jc8012p4a1/tests/rx8025t_calendar_test.cpp)
add_suite_module_test(hmi_msc_sector_transfer boards/jc8012p4a1/tests/msc_sector_transfer_test.cpp)
add_suite_test(hmi_7in_usb_msc_events boards/jc1060p470c/tests/usb_msc_event_state_test.cpp)
add_suite_test(hmi_7in_storage_msc boards/jc1060p470c/tests/storage_msc_transition_test.cpp)
add_suite_test(hmi_7in_storage_capacity boards/jc1060p470c/tests/storage_capacity_retry_test.cpp)
foreach(test hmi_7in_usb_msc_events hmi_7in_storage_msc hmi_7in_storage_capacity)
  target_include_directories(${test} PRIVATE "${PROJECT_SOURCE_DIR}")
endforeach()
add_suite_module_test(hmi_7in_pointer_timing boards/jc1060p470c/tests/lvgl_pointer_timing_test.cpp)
target_sources(hmi_7in_pointer_timing PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows/lvgl_mem.cpp")
add_suite_module_test(hmi_time_sync_controller modules/time/tests/time_sync_controller_test.cpp)
add_suite_module_test(hmi_virtual_time_sync_ports platform/windows/time/tests/virtual_time_sync_ports_test.cpp)
target_sources(hmi_virtual_time_sync_ports PRIVATE
  "${PROJECT_SOURCE_DIR}/platform/windows/time/virtual_time_sync_ports.cpp")
target_include_directories(hmi_virtual_time_sync_ports PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows")
add_suite_module_test(hmi_wav_stream modules/storage/tests/wav_stream_test.cpp)
add_suite_module_test(hmi_clip_playback_port platform/windows/tests/clip_playback_port_test.cpp)
target_link_libraries(hmi_clip_playback_port PRIVATE hmi_windows_lvgl)
set_tests_properties(hmi_clip_playback_port PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
add_suite_module_test(hmi_storage_access modules/storage/tests/storage_access_controller_test.cpp)
target_include_directories(hmi_storage_access PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows")
add_suite_module_test(hmi_screen_power modules/power/tests/screen_power_controller_test.cpp)
add_suite_module_test(hmi_power_saving_state samples/suite/pages/power_saving/tests/power_saving_state_test.cpp)
add_suite_module_test(hmi_screen_wake samples/suite/tests/screen_power_wake_test.cpp)
target_link_libraries(hmi_screen_wake PRIVATE hmi_windows_lvgl)
set_tests_properties(hmi_screen_wake PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

add_suite_module_test(hmi_camera_contract modules/camera/tests/camera_contract_test.cpp)
add_suite_module_test(hmi_camera_frame_lease_tracker boards/jc8012p4a1/tests/camera_frame_lease_tracker_test.cpp)
add_suite_module_test(hmi_camera_gallery_controller modules/camera/tests/camera_gallery_controller_test.cpp)
add_suite_module_test(hmi_camera_gallery_interaction samples/suite/pages/camera_gallery/tests/camera_gallery_interaction_test.cpp)
target_sources(hmi_camera_gallery_controller PRIVATE
  "${PROJECT_SOURCE_DIR}/platform/windows/camera/virtual_camera_port.cpp"
  "${PROJECT_SOURCE_DIR}/platform/windows/camera/virtual_gallery_storage.cpp")
target_include_directories(hmi_camera_gallery_controller PRIVATE "${PROJECT_SOURCE_DIR}/platform/windows")
target_link_libraries(hmi_camera_gallery_interaction PRIVATE hmi_windows_lvgl)
set_tests_properties(hmi_camera_gallery_interaction PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

set(connectivity_sources ${HMI_MODULE_SOURCES})
list(FILTER connectivity_sources INCLUDE REGEX "/modules/connectivity/src/")
add_library(hmi_connectivity_test_support STATIC
  ${connectivity_sources}
  "${PROJECT_SOURCE_DIR}/platform/windows/connectivity/virtual_wifi_sta.cpp"
  "${PROJECT_SOURCE_DIR}/platform/windows/connectivity/virtual_wifi_ap.cpp")
target_compile_features(hmi_connectivity_test_support PUBLIC cxx_std_17)
target_include_directories(hmi_connectivity_test_support PUBLIC
  "${PROJECT_SOURCE_DIR}/modules/connectivity/include"
  "${PROJECT_SOURCE_DIR}/platform/windows")

foreach(test wifi_ap_runtime wifi_ap_web_controller)
  add_suite_test(hmi_${test} modules/connectivity/tests/${test}_test.cpp)
  target_link_libraries(hmi_${test} PRIVATE hmi_connectivity_test_support)
endforeach()
add_suite_test(hmi_wifi_ap_web_switches samples/suite/pages/wifi_ap_web/tests/switch_web_application_test.cpp)
target_sources(hmi_wifi_ap_web_switches PRIVATE pages/wifi_ap_web/switch_web_application.cpp)
target_include_directories(hmi_wifi_ap_web_switches PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hmi_wifi_ap_web_switches PRIVATE hmi_connectivity_test_support)

add_suite_module_test(hmi_wifi_ap_web_qr samples/suite/pages/wifi_ap_web/tests/wifi_ap_web_qr_test.cpp)
add_suite_module_test(hmi_wifi_ap_web_interaction samples/suite/pages/wifi_ap_web/tests/wifi_ap_web_interaction_test.cpp)
target_link_libraries(hmi_wifi_ap_web_interaction PRIVATE hmi_windows_lvgl)
add_test(NAME hmi_wifi_ap_web_interaction_1024 COMMAND hmi_wifi_ap_web_interaction --compact)
set_tests_properties(hmi_wifi_ap_web_interaction hmi_wifi_ap_web_interaction_1024 PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

add_suite_module_test(hmi_interfaces_info_state samples/suite/pages/interfaces_info/tests/interfaces_info_state_test.cpp)
add_suite_module_test(hmi_interfaces_info_interaction samples/suite/pages/interfaces_info/tests/interfaces_info_interaction_test.cpp)
target_link_libraries(hmi_interfaces_info_interaction PRIVATE hmi_windows_lvgl)
add_test(NAME hmi_interfaces_info_interaction_1024 COMMAND hmi_interfaces_info_interaction --compact)
set_tests_properties(hmi_interfaces_info_interaction hmi_interfaces_info_interaction_1024 PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
