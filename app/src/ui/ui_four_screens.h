/*
 * 4-Screen LVGL Touchscreen Interface (240x320 Portrait ILI9341 + XPT2046 - Enclosure 2)
 *   - Screen 1: Main All-Sensors (10 Color-Coded Metrics) + Live Clock
 *   - Screen 2: Multi-Sensor Color Line Graph (10 Series + Trace Filter)
 *   - Screen 3: Custom 6-Sensor Place-Cards (Long-Press Slot Selector + NVS Save)
 *   - Screen 4: Setup & Power Menu (Wi-Fi SSID/Pass Keyboard, TimeZone, Brightness,
 *               and 3-State Power Mode: ON / DISPLAY OFF + HASS / OFF)
 */

#ifndef UI_FOUR_SCREENS_H_
#define UI_FOUR_SCREENS_H_

#include "app_config.h"

/**
 * @brief Build all 4 LVGL screens, shared status/navigation bars, long-press
 *        modal selector, and on-screen keyboard.
 */
int ui_four_screens_init(void);

/**
 * @brief Refresh the active LVGL screen widgets with the latest SEN69C sample,
 *        clock string, and network status, then run lv_task_handler().
 */
void ui_four_screens_update(const struct sen69c_sample *sample,
			    const struct sensor_history_ring *history);

/**
 * @brief Marshal a remote Home Assistant power mode command onto the main LVGL
 *        thread (executes SPI2 display blanking/unblanking, SEN69C/Wi-Fi state,
 *        NVS persistence, and Screen 4 button highlight sync).
 */
void ui_update_power_mode(enum app_power_mode mode);

/**
 * @brief Synchronize Screen 4 power mode button highlight styles only (without
 *        re-running hardware power transitions; used on local touch wake).
 */
void ui_sync_power_mode_btns(enum app_power_mode mode);

/**
 * @brief Marshal a remote Home Assistant screen brightness update (5-100%) onto
 *        the main LVGL thread (applies backlight PWM and updates Screen 4 slider).
 */
void ui_update_brightness(uint8_t brightness_pct);

/**
 * @brief Synchronize Screen 4 alerts checkbox state with external command (HASS).
 */
void ui_update_alerts_enabled(bool enabled);

/**
 * @brief Trigger SEN69C 10-second Fan Self-Clean via I2C, flash screen red
 *        while running, and show "COMPLETE" pop-up for 5 seconds when done.
 */
void ui_trigger_fan_clean(void);

/**
 * @brief Trigger SEN69C SHT4x Anti-Creep Heater Pulse via I2C, flash screen red
 *        while running, and show "COMPLETE" pop-up for 5 seconds when done.
 */
void ui_trigger_sht_heater_pulse(void);

/**
 * @brief Autonomous Self-Recovery Fallback: Revert to previous safe screen (or Screen 0: ALL)
 *        when a screen switch stall, unresponsiveness, or watchdog timeout is detected.
 */
void ui_recover_to_previous_screen(void);

/**
 * @brief Run automated rapid screen-cycling verification (<1s apart) to prove stability.
 */
void ui_verify_rapid_cycling_test(void);

/**
 * @brief Thread-safe OTA firmware update progress overlay controller.
 *        Marshals UI updates safely onto the main LVGL thread.
 */
void ui_set_ota_progress(bool active, uint8_t pct, const char *status_text);

/**
 * @brief Thread-safe snapshot of the active alert state for the HTTP tablet API.
 */
struct ui_alert_snapshot {
	uint8_t threat;        /* 0=OK, 1=CAUTION, 2=TOXIC */
	bool alert_silenced;
	uint32_t silence_rem_s;
	char culprit[16];
	float culprit_val;
	float culprit_limit;
};

/**
 * @brief Copy current alert state snapshot (safe to call from HTTP/network thread).
 */
void ui_get_alert_snapshot(struct ui_alert_snapshot *out);

/**
 * @brief Request silencing all currently flashing alerts (marshaled onto main thread,
 *        preserving independent per-sensor silence timers).
 */
void ui_request_silence_alert(void);

/**
 * @brief Request temperature display unit change (marshaled onto main thread).
 */
void ui_update_temp_unit(bool use_fahrenheit);

#endif /* UI_FOUR_SCREENS_H_ */

