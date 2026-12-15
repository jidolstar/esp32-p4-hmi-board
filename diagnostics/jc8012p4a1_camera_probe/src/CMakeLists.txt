set(board "../../../boards/jc8012p4a1/internal")
idf_component_register(
  SRCS "main.c" "panel_probe.cpp"
    "${board}/mipi_dsi_display.cpp" "${board}/touch_controller.cpp"
    "${board}/vendor/lcd/esp_lcd_jd9365.c"
    "${board}/vendor/touch/esp_lcd_gsl3680.c"
    "${board}/vendor/touch/esp_lcd_touch.c"
    "${board}/vendor/touch/gsl_point_id.c"
  INCLUDE_DIRS "."
  PRIV_INCLUDE_DIRS "${board}" "../../../include"
  PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_ppa esp_timer guition_ov02c10)
