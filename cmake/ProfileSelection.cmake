include_guard(GLOBAL)

if(NOT DEFINED HMI_GENERATED_DIR OR HMI_GENERATED_DIR STREQUAL "")
  set(HMI_GENERATED_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/.generated/windows/sample-suite"
    CACHE PATH "Generated Windows profile input directory")
endif()

get_filename_component(HMI_GENERATED_DIR "${HMI_GENERATED_DIR}" ABSOLUTE)
set(HMI_PROFILE_CMAKE_INPUT "${HMI_GENERATED_DIR}/profile.cmake")

if(NOT EXISTS "${HMI_PROFILE_CMAKE_INPUT}")
  message(FATAL_ERROR
    "Generated profile input is missing: ${HMI_PROFILE_CMAKE_INPUT}\n"
    "Run: tools/project.bat prepare --host windows --profile <id>")
endif()

include("${HMI_PROFILE_CMAKE_INPUT}")

foreach(required_variable
    HMI_PROFILE_ID
    HMI_PROFILE_ROOT
    HMI_PROFILE_SOURCES
    HMI_INCLUDE_DIRS
    HMI_PROFILE_HAS_AUDIO
    HMI_PROFILE_HAS_TIME
    HMI_PROFILE_HAS_MQTT
    HMI_PROFILE_HAS_POWER
    HMI_PROFILE_HAS_GOAPI
    HMI_SELECTED_PROFILE_INCLUDE_DIR)
  if(NOT DEFINED ${required_variable})
    message(FATAL_ERROR
      "Generated profile input does not define ${required_variable}")
  endif()
endforeach()

function(hmi_add_selected_profile_app)
  add_library(hmi_selected_app STATIC
    ${HMI_PROFILE_SOURCES}
    ${HMI_MODULE_SOURCES})

  target_compile_features(hmi_selected_app PUBLIC cxx_std_17)
  target_include_directories(hmi_selected_app PUBLIC
    ${HMI_INCLUDE_DIRS}
    "${HMI_SELECTED_PROFILE_INCLUDE_DIR}")
  target_compile_definitions(hmi_selected_app PUBLIC
    HMI_PROFILE_HAS_AUDIO=${HMI_PROFILE_HAS_AUDIO}
    HMI_PROFILE_HAS_TIME=${HMI_PROFILE_HAS_TIME}
    HMI_PROFILE_HAS_MQTT=${HMI_PROFILE_HAS_MQTT}
    HMI_PROFILE_HAS_POWER=${HMI_PROFILE_HAS_POWER}
    HMI_PROFILE_HAS_GOAPI=${HMI_PROFILE_HAS_GOAPI})
  target_link_libraries(hmi_selected_app PUBLIC lvgl::lvgl)
  # Windows MQTT adapter는 Winsock을 사용한다. MQTT가 없는 profile은 링크하지 않는다.
  if(WIN32 AND HMI_PROFILE_HAS_MQTT)
    set(mqtt_sources ${HMI_HOST_SOURCES})
    list(FILTER mqtt_sources INCLUDE REGEX "/platform/windows/mqtt/")
    target_sources(hmi_selected_app PRIVATE ${mqtt_sources})
    target_link_libraries(hmi_selected_app PUBLIC ws2_32 advapi32)
  endif()
  # Windows HTTPS adapter는 WinHTTP를 사용한다. GO API가 없는 profile은 링크하지 않는다.
  if(WIN32 AND HMI_PROFILE_HAS_GOAPI)
    set(http_sources ${HMI_HOST_SOURCES})
    list(FILTER http_sources INCLUDE REGEX "/platform/windows/http/")
    target_sources(hmi_selected_app PRIVATE ${http_sources})
    target_link_libraries(hmi_selected_app PUBLIC winhttp)
  endif()

  if(MSVC)
    target_compile_options(hmi_selected_app PRIVATE /W4)
  else()
    target_compile_options(hmi_selected_app PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()
