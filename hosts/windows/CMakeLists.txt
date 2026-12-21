add_executable(hmi_profile_windows
  main.cpp)

target_compile_features(hmi_profile_windows PRIVATE cxx_std_17)
target_compile_definitions(hmi_profile_windows PRIVATE
  HMI_PROFILE_HAS_CONNECTIVITY=${HMI_PROFILE_HAS_CONNECTIVITY}
  HMI_PROFILE_HAS_TIME=${HMI_PROFILE_HAS_TIME}
  HMI_PROFILE_HAS_CAMERA=${HMI_PROFILE_HAS_CAMERA}
  HMI_PROFILE_HAS_QR=${HMI_PROFILE_HAS_QR}
  HMI_PROFILE_HAS_STORAGE=${HMI_PROFILE_HAS_STORAGE})
target_link_libraries(hmi_profile_windows PRIVATE
  hmi_selected_app
  hmi_windows_lvgl)
if(HMI_PROFILE_HAS_GOAPI)
  target_link_libraries(hmi_profile_windows PRIVATE advapi32)
endif()

string(REPLACE "-" "_" HMI_PROFILE_TARGET_SUFFIX "${HMI_PROFILE_ID}")
set_target_properties(hmi_profile_windows PROPERTIES
  OUTPUT_NAME "hmi_${HMI_PROFILE_TARGET_SUFFIX}_windows")

if(MSVC)
  target_compile_options(hmi_profile_windows PRIVATE /W4)
else()
  target_compile_options(hmi_profile_windows PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
  set(HMI_PROFILE_SMOKE_TEST "hmi_${HMI_PROFILE_TARGET_SUFFIX}_windows_smoke")
  add_test(NAME "${HMI_PROFILE_SMOKE_TEST}"
    COMMAND hmi_profile_windows --board jc8012p4a1 --smoke)
  add_test(NAME "${HMI_PROFILE_SMOKE_TEST}_jc1060p470c"
    COMMAND hmi_profile_windows --board jc1060p470c --smoke)
  set_tests_properties("${HMI_PROFILE_SMOKE_TEST}" "${HMI_PROFILE_SMOKE_TEST}_jc1060p470c" PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()
