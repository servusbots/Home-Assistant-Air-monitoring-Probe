/*
 * 3-State Power Mode, Backlight PWM (GPIO21), Front LDR (GPIO34) & Rear RGB LED
 */

#ifndef POWER_BACKLIGHT_MGR_H_
#define POWER_BACKLIGHT_MGR_H_

#include "app_config.h"

/**
 * @brief Initialize GPIO21 backlight PWM, GPIO34 LDR ADC, and GPIO4/16/17 RGB LED.
 */
int power_backlight_init(void);

/**
 * @brief Transition to a new power mode (ON, DISPLAY_OFF_REPORT, or OFF),
 *        updating the ILI9341 display sleep state, backlight PWM, SEN69C fan,
 *        and persisting the selection to NVS flash.
 *        Local UI calls start a 15-second peek timer for DISPLAY_OFF_REPORT.
 */
void power_backlight_set_mode(enum app_power_mode new_mode);

/**
 * @brief Transition to a new power mode with explicit blanking control.
 *        Must be called from the main UI thread (owns SPI2 ILI9341 display).
 *        When immediate_blank is true (remote HASS command), DISPLAY_OFF_REPORT
 *        blanks the LCD and backlight immediately instead of waiting 15s.
 */
void power_backlight_set_mode_ex(enum app_power_mode new_mode, bool immediate_blank);

/**
 * @brief Set manual backlight brightness percentage (5-100%) and apply PWM.
 */
void power_backlight_set_brightness(uint8_t pct);

/**
 * @brief Notify the power manager that the user touched the screen (wakes the
 *        display for a 15-second peek when in POWER_MODE_DISPLAY_OFF_REPORT).
 */
void power_backlight_notify_touch(void);

/**
 * @brief Periodic 1-second tick to sample the front LDR (GPIO34), handle
 *        auto-dimming, manage the 15-second headless touch peek timeout, and
 *        update the rear wall-wash RGB alert LED.
 */
void power_backlight_tick_1s(enum aq_alert_level current_alert_level);

/**
 * @brief Update the rear wall-wash RGB alert LED state, supporting synchronous
 *        amber/red flashing during active airborne threat alarms, and steady
 *        glow when acknowledged.
 */
void power_backlight_set_alert_flash(enum aq_alert_level level, bool is_flashing, bool flash_phase);

/**
 * @brief Cap display backlight PWM at <= 25% when low battery is active.
 */
void power_backlight_set_lowbat_cap(bool cap_25_pct);

/**
 * @brief Immediately blank display & backlight PWM without overwriting NVS power mode.
 */
void power_backlight_enter_critical_sleep(void);

/**
 * @brief Wake or release the display during an active air-quality alarm when
 *        the probe is in POWER_MODE_DISPLAY_OFF_REPORT (DISP OFF).
 *        Never wakes the display in POWER_MODE_OFF or critical battery sleep.
 */
void power_backlight_set_alarm_wake(bool active);

#endif /* POWER_BACKLIGHT_MGR_H_ */

