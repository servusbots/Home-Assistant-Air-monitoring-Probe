cmake_minimum_required(VERSION 3.20.0)

set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/app.overlay" CACHE STRING "" FORCE)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(cyd_sen69c_air_probe)

zephyr_include_directories(include)

target_include_directories(app PRIVATE
    include
    src/drivers
    src/storage
    src/net
    src/ha_integration
    src/ui
    src/power
    src/ota
)

target_sources(app PRIVATE
    src/main.c
    src/drivers/sen69c_driver.c
    src/drivers/cyd_touch.c
    src/storage/nvs_settings.c
    src/storage/sd_logger.c
    src/net/wifi_sntp_mgr.c
    src/net/sd_http_server.c
    src/net/hass_log_sync.c
    src/ha_integration/hass_esphome_api.c
    src/ui/ui_four_screens.c
    src/ui/servus_logo.c
    src/power/power_backlight_mgr.c
    src/power/battery_mgr.c
    src/ota/ota_mgr.c
)

