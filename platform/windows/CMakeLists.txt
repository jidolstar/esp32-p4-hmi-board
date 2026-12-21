hmi_load_windows_ui_dependencies()

target_include_directories(lvgl PUBLIC "${PROJECT_SOURCE_DIR}/include")

add_library(hmi_windows_lvgl OBJECT
  level_settings_adapter.cpp
  settings/registry_settings.cpp
  lvgl_mem.cpp
  sdl_lvgl_port.cpp)
if(HMI_PROFILE_HAS_POWER)
  target_sources(hmi_windows_lvgl PRIVATE power/memory_screen_power_settings.cpp)
  target_include_directories(hmi_windows_lvgl PRIVATE ${HMI_INCLUDE_DIRS})
endif()
if(HMI_PROFILE_HAS_CAMERA)
  target_sources(hmi_windows_lvgl PRIVATE camera/virtual_camera_port.cpp)
  if(HMI_PROFILE_HAS_STORAGE)
    target_sources(hmi_windows_lvgl PRIVATE camera/virtual_gallery_storage.cpp)
  endif()
  target_include_directories(hmi_windows_lvgl PRIVATE ${HMI_INCLUDE_DIRS})
endif()
if(HMI_PROFILE_HAS_CONNECTIVITY)
  target_sources(hmi_windows_lvgl PRIVATE
    connectivity/virtual_wifi_sta.cpp connectivity/virtual_wifi_ap.cpp
    connectivity/windows_wifi_station_settings_store.cpp)
  target_include_directories(hmi_windows_lvgl PRIVATE ${HMI_INCLUDE_DIRS})
endif()
if(HMI_PROFILE_HAS_TIME)
  target_sources(hmi_windows_lvgl PRIVATE time/virtual_time_sync_ports.cpp)
  target_include_directories(hmi_windows_lvgl PRIVATE ${HMI_INCLUDE_DIRS})
endif()
if(HMI_PROFILE_HAS_GOAPI)
  set(settings_sources ${HMI_HOST_SOURCES})
  list(FILTER settings_sources INCLUDE REGEX "/platform/windows/settings/")
  target_sources(hmi_windows_lvgl PRIVATE ${settings_sources})
endif()
target_compile_features(hmi_windows_lvgl PUBLIC cxx_std_17)
target_compile_definitions(hmi_windows_lvgl PUBLIC SDL_MAIN_HANDLED)
target_include_directories(hmi_windows_lvgl PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(hmi_windows_lvgl PUBLIC lvgl::lvgl SDL2::SDL2-static advapi32)

if(MSVC)
  target_compile_options(hmi_windows_lvgl PRIVATE /W4)
else()
  target_compile_options(hmi_windows_lvgl PRIVATE -Wall -Wextra -Wpedantic)
endif()
