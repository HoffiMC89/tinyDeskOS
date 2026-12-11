# Fonts, logo and maps: the public set in assets/, with any file of the same name in owner/assets
# (this display's own, never published) taking its place.
file(GLOB UI_ASSETS "${CMAKE_CURRENT_LIST_DIR}/assets/*.c")
file(GLOB OWN_ASSETS "${CMAKE_CURRENT_LIST_DIR}/../../owner/assets/*.c")
foreach(own ${OWN_ASSETS})
    get_filename_component(own_name ${own} NAME)
    list(FILTER UI_ASSETS EXCLUDE REGEX "/main/assets/${own_name}$")
endforeach()
list(APPEND UI_ASSETS ${OWN_ASSETS})
idf_component_register(
    SRCS "main.c" "board.c" "net.c" "settings.c" "ui.c" "ui_theme.c" "ui_dash.c" "ui_screens.c" "data.c" "wx_api.c" "mkt_api.c" "cal_api.c" "pf_api.c" "hs_api.c" "tk_api.c" "ui_tasks.c" "ui_focus.c" "focus_log.c" "meet_log.c" "demo.c" "provision.c" "camera.c" "tasks.c" "rlog.c" "guard.c" "ui_lock.c" "updater.c" "cp_update.c" ${UI_ASSETS}
    INCLUDE_DIRS "." "../config"
    REQUIRES esp_lcd esp_driver_ledc esp_driver_i2c esp_hw_support esp_timer nvs_flash
             esp_netif esp_event esp_http_client esp_https_ota app_update esp_app_format
             esp_lcd_touch_gsl3680 esp_partition mbedtls esp-tls esp_driver_i2s esp_driver_uart esp_driver_ppa esp_driver_tsens
)

# rlog.c notes where a crash happened before the system's own crash handler runs.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
