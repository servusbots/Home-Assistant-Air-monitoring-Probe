/*
 * Zero-Hardcode Runtime Configuration Storage via Zephyr Settings (NVS)
 * Enables identical firmware to run across your home and your friend's home.
 */

#ifndef NVS_SETTINGS_H_
#define NVS_SETTINGS_H_

#include "app_config.h"

struct tz_preset {
	const char *label;
	const char *posix_str;
};

#define TZ_PRESET_COUNT 6
extern const struct tz_preset g_tz_presets[TZ_PRESET_COUNT];

/**
 * @brief Initialize Zephyr NVS settings subsystem, derive unique hardware ID
 *        (sen69c_<MAC6>), and load persisted configuration (or safe defaults).
 */
int app_settings_init_and_load(struct app_runtime_config *cfg);

/**
 * @brief Save the full runtime configuration struct to NVS flash.
 */
int app_settings_save_all(const struct app_runtime_config *cfg);

/**
 * @brief Save only the 6 custom card slot assignments (called after long-press
 *        reassignment on Screen 3).
 */
int app_settings_save_custom_cards(const uint8_t cards[CUSTOM_CARD_SLOTS]);

/**
 * @brief Save the 10-sensor display order for Screen 1 ("ALL").
 */
int app_settings_save_tab1_order(const uint8_t order[SENSOR_COUNT]);

/**
 * @brief Save life-safety alerts toggle state.
 */
int app_settings_save_alerts_enabled(bool enabled);

/**
 * @brief Save MicroSD offline logging toggle state.
 */
int app_settings_save_sd_log_enabled(bool enabled);

/**
 * @brief Save only power mode and brightness (called from Screen 4 or HASS).
 */
int app_settings_save_power(enum app_power_mode mode, uint8_t brightness_pct,
			    bool auto_ldr);

/**
 * @brief Save backlight brightness percentage (5-100%) to NVS without
 *        overwriting the current power mode.
 */
int app_settings_save_brightness(uint8_t brightness_pct);

/**
 * @brief Save display orientation setting (0 = Portrait, 1 = Landscape).
 */
int app_settings_save_orientation(uint8_t orient);

/**
 * @brief Save temperature display unit setting (true = Fahrenheit, false = Celsius).
 */
int app_settings_save_use_fahrenheit(bool use_f);

/**
 * @brief Save Alarm ON / OFF repeat timing preset indices (0=1m..5=1h).
 */
int app_settings_save_alarm_timing(uint8_t on_idx, uint8_t off_idx);

/**
 * @brief Wait for any in-flight NVS flash write and hold s_nvs_write_mutex
 *        immediately before calling sys_reboot() to prevent mid-write corruption.
 */
void app_settings_lock_for_reboot(void);

#endif /* NVS_SETTINGS_H_ */

