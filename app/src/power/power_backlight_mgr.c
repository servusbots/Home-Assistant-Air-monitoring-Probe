/*
 * Power Mode State Machine, Backlight PWM & Rear RGB Wall-Wash Controller
 */

#include "power_backlight_mgr.h"
#include "nvs_settings.h"
#include "sen69c_driver.h"
#include "ui_four_screens.h"
#include "wifi_sntp_mgr.h"
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(pwr_mgr, LOG_LEVEL_INF);

static const struct pwm_dt_spec s_bl_pwm = PWM_DT_SPEC_GET(DT_ALIAS(backlight_pwm));
static const struct gpio_dt_spec s_led_r = GPIO_DT_SPEC_GET(DT_ALIAS(rgb_red), gpios);
static const struct gpio_dt_spec s_led_g = GPIO_DT_SPEC_GET(DT_ALIAS(rgb_green), gpios);
static const struct gpio_dt_spec s_led_b = GPIO_DT_SPEC_GET(DT_ALIAS(rgb_blue), gpios);
static const struct device *s_display_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

static int64_t s_peek_expire_ms;
static bool s_lowbat_cap;
static bool s_alarm_wake_active;

static void apply_backlight_pwm(uint8_t duty_pct)
{
	if (!pwm_is_ready_dt(&s_bl_pwm)) {
		return;
	}
	if (duty_pct > 100) {
		duty_pct = 100;
	}
	if (s_lowbat_cap && duty_pct > 25) {
		duty_pct = 25;
	}
	uint32_t pulse_ns = (s_bl_pwm.period * duty_pct) / 100U;
	(void)pwm_set_pulse_dt(&s_bl_pwm, pulse_ns);
}

static void set_rear_rgb(bool r, bool g, bool b)
{
	ARG_UNUSED(r);
	ARG_UNUSED(g);
	ARG_UNUSED(b);
	/*
	 * Rear RGB LED permanently disabled altogether across all builds per user mandate (zero blinking, zero rear glare).
	 * We explicitly drive all 4 potential RGB LED pins across both hardware schematics HIGH (3.3V):
	 * - Classic CYD: GPIO 4 (Red), GPIO 16 (Green), GPIO 17 (Blue)
	 * - White CYD Plus (E32R28T / MHP5050RGBDT): GPIO 17, GPIO 22, GPIO 16
	 * All diodes are common-anode (anode = 3.3V), so driving the cathodes HIGH to 3.3V
	 * guarantees V_anode - V_cathode = 0V (100% extinguished, 0% current).
	 */
	const struct device *g0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
	if (device_is_ready(g0)) {
		gpio_pin_set_raw(g0, 4, 1);
		gpio_pin_set_raw(g0, 16, 1);
		gpio_pin_set_raw(g0, 17, 1);
		gpio_pin_set_raw(g0, 22, 1);
	}
}

int power_backlight_init(void)
{
	const struct device *g0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
	if (device_is_ready(g0)) {
		/* Explicitly configure ALL potential rear RGB LED GPIOs across ALL CYD board variants:
		 * - GPIO 4  (Red on Classic Yellow CYD)
		 * - GPIO 16 (Green on Classic CYD / Blue on White CYD Plus)
		 * - GPIO 17 (Blue on Classic CYD / Red on White CYD Plus)
		 * - GPIO 22 (Green/Red on White CYD Plus E32R28T / MHP5050RGBDT)
		 * Configure as strong push-pull outputs and hold HIGH at 3.3V.
		 */
		gpio_pin_configure(g0, 4, GPIO_OUTPUT_HIGH);
		gpio_pin_configure(g0, 16, GPIO_OUTPUT_HIGH);
		gpio_pin_configure(g0, 17, GPIO_OUTPUT_HIGH);
		gpio_pin_configure(g0, 22, GPIO_OUTPUT_HIGH);
		gpio_pin_set_raw(g0, 4, 1);
		gpio_pin_set_raw(g0, 16, 1);
		gpio_pin_set_raw(g0, 17, 1);
		gpio_pin_set_raw(g0, 22, 1);
	}

	power_backlight_set_mode(g_cfg.power_mode);
	return 0;
}

void power_backlight_set_mode_ex(enum app_power_mode new_mode, bool immediate_blank)
{
	enum app_power_mode old_mode = g_cfg.power_mode;
	uint8_t brt_pct = g_cfg.brightness_pct;
	bool auto_ldr = g_cfg.auto_ldr_dimming;

	if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) == 0) {
		old_mode = g_cfg.power_mode;
		g_cfg.power_mode = new_mode;
		brt_pct = g_cfg.brightness_pct;
		auto_ldr = g_cfg.auto_ldr_dimming;
		k_mutex_unlock(&g_state_mutex);
	} else {
		g_cfg.power_mode = new_mode;
	}

	switch (new_mode) {
	case POWER_MODE_ON:
		if (old_mode == POWER_MODE_OFF) {
			(void)sen69c_set_measurement_active(true);
			wifi_sntp_request_connect();
		}
		s_peek_expire_ms = 0;
		if (device_is_ready(s_display_dev)) {
			(void)display_blanking_off(s_display_dev);
		}
		apply_backlight_pwm(brt_pct);
		LOG_INF("Power Mode -> ON (Display ON + SEN69C Active + HASS Active)");
		break;

	case POWER_MODE_DISPLAY_OFF_REPORT:
		if (old_mode == POWER_MODE_OFF) {
			(void)sen69c_set_measurement_active(true);
			wifi_sntp_request_connect();
		}
		if (immediate_blank) {
			s_peek_expire_ms = 0;
			if (!s_alarm_wake_active) {
				apply_backlight_pwm(0);
				if (device_is_ready(s_display_dev)) {
					(void)display_blanking_on(s_display_dev);
				}
			}
			LOG_INF("Power Mode -> DISPLAY OFF + HASS (immediate blank via HASS)");
		} else {
			s_peek_expire_ms = k_uptime_get() + 15000;
			if (device_is_ready(s_display_dev)) {
				(void)display_blanking_off(s_display_dev);
			}
			apply_backlight_pwm(brt_pct);
			LOG_INF("Power Mode -> DISPLAY OFF + HASS (15s display timer started)");
		}
		break;

	case POWER_MODE_OFF:
		s_peek_expire_ms = 0;
		s_alarm_wake_active = false;
		apply_backlight_pwm(0);
		set_rear_rgb(false, false, false);
		if (device_is_ready(s_display_dev)) {
			(void)display_blanking_on(s_display_dev);
		}
		(void)sen69c_set_measurement_active(false);
		wifi_sntp_mark_disconnected();
		wifi_sntp_request_disconnect();
		LOG_INF("Power Mode -> OFF (SEN69C Fan & Display Powered Down)");
		break;
	}

	(void)app_settings_save_power(new_mode, brt_pct, auto_ldr);
}

void power_backlight_set_mode(enum app_power_mode new_mode)
{
	power_backlight_set_mode_ex(new_mode, false);
}

void power_backlight_set_brightness(uint8_t pct)
{
	if (pct < 5) {
		pct = 5;
	} else if (pct > 100) {
		pct = 100;
	}
	enum app_power_mode cur_mode = g_cfg.power_mode;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
		g_cfg.brightness_pct = pct;
		cur_mode = g_cfg.power_mode;
		k_mutex_unlock(&g_state_mutex);
	} else {
		g_cfg.brightness_pct = pct;
	}
	if (cur_mode == POWER_MODE_ON ||
	    (cur_mode == POWER_MODE_DISPLAY_OFF_REPORT &&
	     (s_peek_expire_ms > k_uptime_get() || s_alarm_wake_active))) {
		apply_backlight_pwm(pct);
	}
}

void power_backlight_notify_touch(void)
{
	if (g_cfg.power_mode == POWER_MODE_DISPLAY_OFF_REPORT) {
		/* Wake screen for 15 seconds so user can view readings or change mode */
		s_peek_expire_ms = k_uptime_get() + 15000;
		if (device_is_ready(s_display_dev)) {
			(void)display_blanking_off(s_display_dev);
		}
		apply_backlight_pwm(g_cfg.brightness_pct);
		LOG_INF("Touch wake in DISPLAY_OFF mode: 15s screen peek active");
	} else if (g_cfg.power_mode == POWER_MODE_OFF) {
		/* Wake unit back to ON when screen is touched in standby */
		power_backlight_set_mode(POWER_MODE_ON);
		ui_sync_power_mode_btns(POWER_MODE_ON);
	}
}

void power_backlight_tick_1s(enum aq_alert_level current_alert_level)
{
	if (g_cfg.power_mode == POWER_MODE_OFF) {
		return;
	}

	/* Handle 15-second peek expiration in POWER_MODE_DISPLAY_OFF_REPORT */
	if (g_cfg.power_mode == POWER_MODE_DISPLAY_OFF_REPORT &&
	    s_peek_expire_ms > 0 && k_uptime_get() >= s_peek_expire_ms) {
		s_peek_expire_ms = 0;
		if (!s_alarm_wake_active) {
			apply_backlight_pwm(0);
			if (device_is_ready(s_display_dev)) {
				(void)display_blanking_on(s_display_dev);
			}
			LOG_INF("15s peek expired -> returning display to OFF (HASS active)");
		}
	}

	/* Rear RGB LED is permanently disabled across all builds */
	set_rear_rgb(false, false, false);
}

void power_backlight_set_alert_flash(enum aq_alert_level level, bool is_flashing, bool flash_phase)
{
	ARG_UNUSED(level);
	ARG_UNUSED(is_flashing);
	ARG_UNUSED(flash_phase);
	/* Rear RGB LED blinking disabled altogether across all builds per user mandate */
	set_rear_rgb(false, false, false);
}

void power_backlight_set_lowbat_cap(bool cap_25_pct)
{
	if (s_lowbat_cap == cap_25_pct) {
		return;
	}
	s_lowbat_cap = cap_25_pct;
	if (g_cfg.power_mode == POWER_MODE_ON ||
	    s_peek_expire_ms > k_uptime_get() ||
	    (g_cfg.power_mode == POWER_MODE_DISPLAY_OFF_REPORT && s_alarm_wake_active)) {
		apply_backlight_pwm(g_cfg.brightness_pct);
	}
	LOG_INF("Low-battery backlight cap (<=25%%): %s", cap_25_pct ? "ACTIVE" : "RELEASED");
}

void power_backlight_enter_critical_sleep(void)
{
	s_alarm_wake_active = false;
	s_peek_expire_ms = 0;
	apply_backlight_pwm(0);
	set_rear_rgb(false, false, false);
	if (device_is_ready(s_display_dev)) {
		(void)display_blanking_on(s_display_dev);
	}
}

void power_backlight_set_alarm_wake(bool active)
{
	if (s_alarm_wake_active == active) {
		return;
	}
	s_alarm_wake_active = active;

	if (g_cfg.power_mode != POWER_MODE_DISPLAY_OFF_REPORT) {
		return;
	}

	if (active) {
		if (device_is_ready(s_display_dev)) {
			(void)display_blanking_off(s_display_dev);
		}
		apply_backlight_pwm(g_cfg.brightness_pct);
		LOG_INF("Alarm wake in DISPLAY_OFF mode -> display ON");
	} else {
		/* Return display to sleep unless user is currently in a 15s touch peek */
		if (s_peek_expire_ms == 0 || k_uptime_get() >= s_peek_expire_ms) {
			s_peek_expire_ms = 0;
			apply_backlight_pwm(0);
			if (device_is_ready(s_display_dev)) {
				(void)display_blanking_on(s_display_dev);
			}
			LOG_INF("Alarm ended/silenced in DISPLAY_OFF mode -> display OFF");
		}
	}
}

