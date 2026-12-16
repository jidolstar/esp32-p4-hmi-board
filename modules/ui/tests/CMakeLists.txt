add_executable(hmi_date_time_view
  date_time_view_test.cpp
  ../src/date_time_view.cpp
  ../src/components.cpp
  ../src/theme.cpp
  ../../time/src/date_time.cpp
  ../../time/src/date_time_model.cpp
  ../../time/src/time_sync_controller.cpp
  "${PROJECT_SOURCE_DIR}/platform/windows/lvgl_mem.cpp")
target_include_directories(hmi_date_time_view PRIVATE
  ../include
  ../../time/include
  ../../i18n/include)
target_compile_features(hmi_date_time_view PRIVATE cxx_std_17)
target_link_libraries(hmi_date_time_view PRIVATE lvgl::lvgl)
if(MSVC)
  target_compile_options(hmi_date_time_view PRIVATE /UNDEBUG)
else()
  target_compile_options(hmi_date_time_view PRIVATE -UNDEBUG)
endif()
add_test(NAME hmi_date_time_view COMMAND hmi_date_time_view)

add_executable(hmi_material_ui_consumer
  material_ui_consumer_test.cpp
  ../src/components.cpp
  ../src/theme.cpp
  "${PROJECT_SOURCE_DIR}/platform/windows/lvgl_mem.cpp")
target_include_directories(hmi_material_ui_consumer PRIVATE ../include)
target_compile_features(hmi_material_ui_consumer PRIVATE cxx_std_17)
target_link_libraries(hmi_material_ui_consumer PRIVATE lvgl::lvgl)
if(MSVC)
  target_compile_options(hmi_material_ui_consumer PRIVATE /UNDEBUG)
else()
  target_compile_options(hmi_material_ui_consumer PRIVATE -UNDEBUG)
endif()
add_test(NAME hmi_material_ui_consumer COMMAND hmi_material_ui_consumer)
