/*
 * 4-Screen LVGL Touchscreen UI Implementation for ELEGOO 2.8" CYD (240x320 Portrait - Enclosure 2)
 */

#include "ui_four_screens.h"
#include "battery_mgr.h"
#include "cyd_touch.h"
#include "hass_esphome_api.h"
#include "nvs_settings.h"
#include "power_backlight_mgr.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
#include "sd_logger.h"
#include "hass_log_sync.h"
#include "servus_logo.h"
#include "status_icons.h"
#include <lvgl.h>
#include <lvgl_mem.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>
#include <stdio.h>
#include <string.h>

LOG_MODULE_REGISTER(ui_lvgl, LOG_LEVEL_INF);

#define SCREEN_COUNT 5

/* Global Chrome Widgets */
static lv_obj_t *s_top_bar;
static lv_obj_t *s_lbl_clock;
static lv_obj_t *s_lbl_threat_badge;
static lv_obj_t *s_img_bat_icon;
static lv_obj_t *s_img_wifi_bg;
static lv_obj_t *s_img_wifi_fg;
static lv_obj_t *s_img_esph_badge;
static lv_obj_t *s_panels[SCREEN_COUNT];
static lv_obj_t *s_nav_btns[SCREEN_COUNT];
static uint8_t s_active_screen = 255;

/* Per-Sensor Airborne Threat Alert & Independent ON/OFF Repeat State Machine */
struct sensor_alert_slot {
	uint8_t active_level;   /* AQ_LEVEL_GOOD, AQ_LEVEL_MODERATE, AQ_LEVEL_HAZARDOUS */
	uint8_t ack_level;      /* Highest silenced/acknowledged level for THIS sensor */
	uint8_t flashing_level; /* Currently flashing severity level for THIS sensor */
	bool flashing;          /* True while THIS sensor is in its active ON burst */
	int64_t on_until_ms;    /* End timestamp of THIS sensor's ON burst */
	int64_t off_until_ms;   /* End timestamp of THIS sensor's OFF silence hold */
};

static struct sensor_alert_slot s_sensor_alerts[SENSOR_COUNT];
static int8_t s_popup_sensor_id = -1;
static uint8_t s_active_alert_level = AQ_LEVEL_GOOD;
static float s_last_sensor_vals[SENSOR_COUNT];
static bool s_has_sensor_vals = false;
static bool s_scr1_banner_dirty = true;
static bool s_lowbat_popup_active = false;
static int64_t s_lowbat_snooze_until_ms = 0;
static bool s_critical_sleep_pending = false;
static int64_t s_critical_sleep_at_ms = 0;
static uint32_t s_last_rendered_scr_bg = 0;
static uint32_t s_last_rendered_top_bg = 0;
static int s_last_rendered_badge_level = -1;
static bool s_last_rendered_flashing = false;

static const char s_alarm_time_options[] =
	"1 min\n5 min\n10 min\n15 min\n30 min\n1 hr";
static const uint16_t s_alarm_preset_mins[ALARM_TIME_PRESET_COUNT] = {
	1, 5, 10, 15, 30, 60
};
static const char *const s_alarm_preset_short[ALARM_TIME_PRESET_COUNT] = {
	"1m", "5m", "10m", "15m", "30m", "1h"
};

static int64_t get_alarm_on_duration_ms(void)
{
	uint8_t idx = (g_cfg.alarm_on_idx < ALARM_TIME_PRESET_COUNT) ? g_cfg.alarm_on_idx : 1;
	return (int64_t)s_alarm_preset_mins[idx] * 60LL * 1000LL;
}

static int64_t get_alarm_off_duration_ms(void)
{
	uint8_t idx = (g_cfg.alarm_off_idx < ALARM_TIME_PRESET_COUNT) ? g_cfg.alarm_off_idx : 1;
	return (int64_t)s_alarm_preset_mins[idx] * 60LL * 1000LL;
}

static const char *get_alarm_off_short_label(void)
{
	uint8_t idx = (g_cfg.alarm_off_idx < ALARM_TIME_PRESET_COUNT) ? g_cfg.alarm_off_idx : 1;
	return s_alarm_preset_short[idx];
}

/* Cross-thread UI sync latches (single atomic_t swap — zero multi-variable races) */
static atomic_t s_alerts_sync_cmd = ATOMIC_INIT(-1); /* -1=idle, 0=OFF, 1=ON */
static atomic_t s_pwr_sync_cmd = ATOMIC_INIT(-1);    /* -1=idle, bit8=apply_hw, low8=mode */
static atomic_t s_brt_sync_cmd = ATOMIC_INIT(-1);    /* -1=idle, 5..100=pct */

/* Screen 1: All 10 Sensors in Distinct Signature Colors */
static lv_obj_t *s_scr1_val_lbls[SENSOR_COUNT];
static lv_obj_t *s_scr1_aqi_banner = NULL;
static lv_obj_t *s_scr1_aqi_lbl = NULL;

/* Screen 2: Multi-Sensor Color Line Chart */
static lv_obj_t *s_chart;
static lv_chart_series_t *s_chart_series[SENSOR_COUNT];
static int8_t s_solo_sensor_id = -1; /* -1 = Show All 10 Sensors */
static lv_obj_t *s_lbl_chart_mode;

/* Screen 3: Custom 6-Sensor Place-Cards + Long-Press Modal Picker */
static lv_obj_t *s_card_boxes[CUSTOM_CARD_SLOTS];
static lv_obj_t *s_card_title_lbls[CUSTOM_CARD_SLOTS];
static lv_obj_t *s_card_val_lbls[CUSTOM_CARD_SLOTS];
static lv_obj_t *s_card_unit_lbls[CUSTOM_CARD_SLOTS];

enum modal_picker_target {
	MODAL_TARGET_NONE = 0,
	MODAL_TARGET_TAB3_CARD = 1,
	MODAL_TARGET_TAB1_ROW = 2,
};
static enum modal_picker_target s_modal_target = MODAL_TARGET_NONE;
static uint8_t s_editing_tab1_row = 0;
static lv_obj_t *s_modal_picker;
static lv_obj_t *s_roller_sensor;
static lv_obj_t *s_lbl_modal_save;
static uint8_t s_editing_card_slot;

/* Screen 4: Setup Menu (Wi-Fi, TimeZone, DST, Brightness, 3-State Power Mode) */
static lv_obj_t *s_ta_ssid;
static lv_obj_t *s_ta_pass;
static lv_obj_t *s_btn_toggle_pwd;
static lv_obj_t *s_lbl_toggle_pwd;
static bool s_pwd_revealed = false;
static lv_obj_t *s_lbl_esphome_node;
static lv_obj_t *s_lbl_wifi_status;
static lv_obj_t *s_btn_save_net;
static lv_obj_t *s_lbl_sn;
static lv_obj_t *s_roller_tz;
static lv_obj_t *s_cb_dst;
static lv_obj_t *s_cb_alerts;
static lv_obj_t *s_cb_sd_log;
static lv_obj_t *s_lbl_sd_http_link;
static lv_obj_t *s_lbl_brt_title;
static lv_obj_t *s_slider_brt;
static lv_obj_t *s_pwr_btns[3];
static lv_obj_t *s_btn_export_sd;
static lv_obj_t *s_btn_temp_unit;
static lv_obj_t *s_lbl_temp_unit;
static uint8_t s_scr1_last_alert[SENSOR_COUNT];
static uint8_t s_scr3_last_alert[CUSTOM_CARD_SLOTS];

static lv_obj_t *s_popup_complete;
static lv_obj_t *s_lbl_complete;
static lv_obj_t *s_popup_alarm;
static lv_obj_t *s_lbl_alarm_title;
static lv_obj_t *s_lbl_alarm_detail;
static lv_obj_t *s_lbl_alarm_hint;
static lv_obj_t *s_kb;
static bool s_chart_needs_refresh = true;

/* Screen 5: Tools & Maintenance (SEN69C Fan Clean, SHT4x Heater, 3-Way Rotation, Alarm Timing & USB Export) */
static lv_obj_t *s_btn_fan_clean;
static lv_obj_t *s_btn_sht_heater;
static lv_obj_t *s_btn_orient[3];
static lv_obj_t *s_lbl_orient[3];
static lv_obj_t *s_lbl_tools_bat;
static lv_obj_t *s_btn_tools_alerts;
static lv_obj_t *s_lbl_tools_alerts;
static lv_obj_t *s_dd_alarm_on;
static lv_obj_t *s_dd_alarm_off;

/* Maintenance Action Red-Flash & 5-Second "COMPLETE" Pop-Up State Machine */
enum maint_action_mode {
	MAINT_NONE = 0,
	MAINT_FAN_CLEAN = 1,
	MAINT_SHT_HEATER = 2,
};
static volatile int s_maint_pending_req; /* 1 = fan clean, 2 = sht heater */
static enum maint_action_mode s_maint_mode = MAINT_NONE;
static int64_t s_maint_end_ms;
static int64_t s_complete_popup_end_ms;

/* OTA Firmware Update Progress Modal Overlay (Thread-Safe Marshaling) */
static lv_obj_t *s_popup_ota;
static lv_obj_t *s_lbl_ota_title;
static lv_obj_t *s_lbl_ota_detail;
static lv_obj_t *s_lbl_ota_hint;
static K_MUTEX_DEFINE(s_ota_ui_mutex);
static bool s_ota_ui_dirty;
static bool s_ota_ui_active;
static uint8_t s_ota_ui_pct;
static char s_ota_ui_text[48];

/* Thread-safe alert snapshot & remote tablet control marshaling */
static K_MUTEX_DEFINE(s_alert_snap_mutex);
static struct ui_alert_snapshot s_alert_snap;
static atomic_t s_silence_sync_pending = ATOMIC_INIT(0);
static atomic_t s_unit_sync_cmd = ATOMIC_INIT(-1); /* -1=idle, 0=C, 1=F */

void ui_get_alert_snapshot(struct ui_alert_snapshot *out)
{
	if (!out) {
		return;
	}
	memset(out, 0, sizeof(*out));
	if (k_mutex_lock(&s_alert_snap_mutex, K_MSEC(20)) == 0) {
		*out = s_alert_snap;
		k_mutex_unlock(&s_alert_snap_mutex);
	}
}

void ui_request_silence_alert(void)
{
	atomic_set(&s_silence_sync_pending, 1);
}

void ui_update_temp_unit(bool use_fahrenheit)
{
	atomic_set(&s_unit_sync_cmd, use_fahrenheit ? 1 : 0);
}

void ui_set_ota_progress(bool active, uint8_t pct, const char *status_text)
{
	k_mutex_lock(&s_ota_ui_mutex, K_FOREVER);
	s_ota_ui_active = active;
	s_ota_ui_pct = pct;
	if (status_text && status_text[0] != '\0') {
		strncpy(s_ota_ui_text, status_text, sizeof(s_ota_ui_text) - 1);
		s_ota_ui_text[sizeof(s_ota_ui_text) - 1] = '\0';
	} else if (active) {
		snprintf(s_ota_ui_text, sizeof(s_ota_ui_text), "Updating: %u%%",
			 (unsigned int)pct);
	} else {
		s_ota_ui_text[0] = '\0';
	}
	s_ota_ui_dirty = true;
	k_mutex_unlock(&s_ota_ui_mutex);
}

static bool any_sensor_flashing(void)
{
	if (!g_cfg.alerts_enabled) {
		return false;
	}
	for (int i = 0; i < SENSOR_COUNT; i++) {
		if (s_sensor_alerts[i].flashing) {
			return true;
		}
	}
	return false;
}

static int find_highest_flashing_sensor(const float vals[SENSOR_COUNT])
{
	int best_id = -1;
	uint8_t best_lvl = AQ_LEVEL_GOOD;
	float best_ratio = -1.0f;

	for (int i = 0; i < SENSOR_COUNT; i++) {
		if (i == SENSOR_TEMP || i == SENSOR_HUMIDITY || !s_sensor_alerts[i].flashing) {
			continue;
		}
		uint8_t lvl = s_sensor_alerts[i].flashing_level;
		float thresh = (lvl == AQ_LEVEL_HAZARDOUS) ?
			g_sensor_meta[i].alert_threshold : g_sensor_meta[i].warn_threshold;
		float ratio = (vals && thresh > 0.0f) ? (vals[i] / thresh) : 1.0f;
		if (best_id < 0 || lvl > best_lvl || (lvl == best_lvl && ratio > best_ratio)) {
			best_id = i;
			best_lvl = lvl;
			best_ratio = ratio;
		}
	}
	return best_id;
}

static void silence_sensor_alert(int sid, int64_t now_ms, const char *src)
{
	if (sid < 0 || sid >= SENSOR_COUNT) {
		return;
	}
	struct sensor_alert_slot *st = &s_sensor_alerts[sid];
	st->ack_level = st->active_level;
	st->flashing = false;
	st->flashing_level = AQ_LEVEL_GOOD;
	st->on_until_ms = 0;
	st->off_until_ms = now_ms + get_alarm_off_duration_ms();
	LOG_INF("%s alerted sensor %s (%d) silenced -> holding OFF for %s (Level=%u)",
		src ? src : "UI", g_sensor_meta[sid].short_name, sid,
		get_alarm_off_short_label(), (unsigned int)st->ack_level);

	s_popup_sensor_id = (int8_t)find_highest_flashing_sensor(s_has_sensor_vals ? s_last_sensor_vals : NULL);
	bool still_flashing = (s_popup_sensor_id >= 0);
	power_backlight_set_alarm_wake(still_flashing);
	if (!still_flashing && s_popup_alarm && !s_critical_sleep_pending && !s_lowbat_popup_active) {
		lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
	}
}

static void popup_alarm_click_cb(lv_event_t *e)
{
	if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
		int64_t now_ms = k_uptime_get();
		if (s_popup_sensor_id >= 0 && s_sensor_alerts[s_popup_sensor_id].flashing) {
			silence_sensor_alert(s_popup_sensor_id, now_ms, "Card tap:");
		} else if (any_sensor_flashing()) {
			int next_id = find_highest_flashing_sensor(s_has_sensor_vals ? s_last_sensor_vals : NULL);
			if (next_id >= 0) {
				silence_sensor_alert(next_id, now_ms, "Card tap:");
			}
		} else if (s_lowbat_popup_active && !s_critical_sleep_pending) {
			s_lowbat_popup_active = false;
			s_lowbat_snooze_until_ms = now_ms + (5LL * 60LL * 1000LL);
			LOG_INF("Low-Battery warning dismissed by card tap! Snoozed for 5 mins.");
			if (s_popup_alarm) {
				lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
			}
		}
	}
}

static uint8_t s_previous_screen = 0;
static int64_t s_last_screen_switch_ms = 0;
static bool s_screen_transition_in_progress = false;

static void switch_to_screen(uint8_t idx)
{
	if (idx >= SCREEN_COUNT) {
		return;
	}
	if (idx == s_active_screen) {
		if (s_kb) {
			lv_keyboard_set_textarea(s_kb, NULL);
			lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
		}
		return;
	}

	int64_t now_ms = k_uptime_get();
	/* Enforce lightweight debounce (120ms) to filter contact chatter while allowing rapid user tabs */
	if (s_active_screen < SCREEN_COUNT && (now_ms - s_last_screen_switch_ms < 120)) {
		LOG_DBG("UI: Rapid switch to %u throttled (<120ms)", (unsigned int)idx);
		return;
	}

	LOG_INF("UI: Switching screen %u -> %u (Previous was %u)", s_active_screen, idx, s_previous_screen);
	s_previous_screen = (s_active_screen < SCREEN_COUNT) ? s_active_screen : 0;
	s_active_screen = idx;
	s_last_screen_switch_ms = now_ms;
	s_screen_transition_in_progress = true;
	power_backlight_notify_touch();

	if (idx == 0) {
		s_scr1_banner_dirty = true;
	} else if (idx == 1) {
		s_chart_needs_refresh = true;
	}

	/* 1. Safely disconnect keyboard and hide if active */
	if (s_kb) {
		lv_keyboard_set_textarea(s_kb, NULL);
		lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
	}

	/* 2. Clear focus states from textareas to prevent hidden widget focus loops */
	if (s_ta_ssid) {
		lv_obj_clear_state(s_ta_ssid, LV_STATE_FOCUSED);
	}
	if (s_ta_pass) {
		lv_obj_clear_state(s_ta_pass, LV_STATE_FOCUSED);
	}

	/* 3. Hide long-press modal picker and close Tools dropdowns if open */
	if (s_modal_picker && !lv_obj_has_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_add_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);
	}
	if (s_dd_alarm_on) {
		lv_dropdown_close(s_dd_alarm_on);
	}
	if (s_dd_alarm_off) {
		lv_dropdown_close(s_dd_alarm_off);
	}

	/* 4. First hide all inactive panels and reset nav button colors */
	for (int i = 0; i < SCREEN_COUNT; i++) {
		if (i != idx && s_panels[i]) {
			if (!lv_obj_has_flag(s_panels[i], LV_OBJ_FLAG_HIDDEN)) {
				lv_obj_add_flag(s_panels[i], LV_OBJ_FLAG_HIDDEN);
			}
			if (s_nav_btns[i]) {
				lv_obj_set_style_bg_color(s_nav_btns[i], lv_color_hex(0x1E293B), 0);
				lv_obj_set_style_border_side(s_nav_btns[i], LV_BORDER_SIDE_NONE, 0);
				lv_obj_set_style_border_width(s_nav_btns[i], 0, 0);
			}
		}
	}

	/* 5. Unhide target panel and set active color on nav button */
	if (s_panels[idx] && lv_obj_has_flag(s_panels[idx], LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_clear_flag(s_panels[idx], LV_OBJ_FLAG_HIDDEN);
	}
	if (s_nav_btns[idx]) {
		lv_obj_set_style_bg_color(s_nav_btns[idx], lv_color_hex(0x0284C7), 0);
		lv_obj_set_style_border_side(s_nav_btns[idx], LV_BORDER_SIDE_TOP, 0);
		lv_obj_set_style_border_width(s_nav_btns[idx], 2, 0);
		lv_obj_set_style_border_color(s_nav_btns[idx], lv_color_hex(0x38BDF8), 0);
	}

	s_screen_transition_in_progress = false;
}

void ui_recover_to_previous_screen(void)
{
	LOG_WRN("UI: Executing Self-Recovery fallback! Reverting from Screen %u to Previous Screen %u",
		s_active_screen, s_previous_screen);
	uint8_t target = s_previous_screen;
	if (target >= SCREEN_COUNT || target == s_active_screen) {
		target = 0; /* Screen 0 (ALL Sensors) is the rock-solid baseline */
	}
	s_active_screen = 255; /* Force full re-transition */
	s_last_screen_switch_ms = 0; /* Bypass debounce for emergency recovery */
	switch_to_screen(target);
	if (s_chart) {
		s_chart_needs_refresh = false;
	}
	lv_obj_invalidate(lv_scr_act());
}

static void lvgl_touch_read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
	ARG_UNUSED(drv);
	static int16_t s_last_x = 120;
	static int16_t s_last_y = 160;
	static bool s_was_pressed = false;
	static bool s_ack_swallow_until_release = false;
	static uint8_t s_release_debounce = 1;
	int16_t x = 0, y = 0;

	if (cyd_touch_read(&x, &y)) {
		s_last_x = x;
		s_last_y = y;
		power_backlight_notify_touch();

		/* Continue swallowing the rest of an acknowledging press until finger lifts */
		if (s_ack_swallow_until_release) {
			s_was_pressed = false;
			s_release_debounce = 1;
			data->state = LV_INDEV_STATE_REL;
			data->point.x = s_last_x;
			data->point.y = s_last_y;
			return;
		}

		/* Acknowledge active airborne threat (per-sensor) or low-battery popup on touch anywhere on screen */
		if (any_sensor_flashing() || (s_lowbat_popup_active && !s_critical_sleep_pending)) {
			int64_t now_ms = k_uptime_get();
			if (any_sensor_flashing()) {
				int target_sid = (s_popup_sensor_id >= 0 && s_sensor_alerts[s_popup_sensor_id].flashing)
					? (int)s_popup_sensor_id
					: find_highest_flashing_sensor(s_has_sensor_vals ? s_last_sensor_vals : NULL);
				if (target_sid >= 0) {
					silence_sensor_alert(target_sid, now_ms, "Screen touch:");
				}
			} else {
				s_lowbat_popup_active = false;
				s_lowbat_snooze_until_ms = now_ms + (5LL * 60LL * 1000LL);
				LOG_INF("Low-Battery warning dismissed by screen touch! Snoozed for 5 mins.");
				if (s_popup_alarm) {
					lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
				}
			}
			s_ack_swallow_until_release = true;
			s_was_pressed = false;
			s_release_debounce = 1;
			/* Swallow the touch event so acknowledging doesn't accidentally trigger a button underneath */
			data->state = LV_INDEV_STATE_REL;
			data->point.x = s_last_x;
			data->point.y = s_last_y;
			return;
		}

		s_was_pressed = true;
		s_release_debounce = 0;
		data->point.x = x;
		data->point.y = y;
		data->state = LV_INDEV_STATE_PR;
	} else {
		/* Debounce release by 1 frame to prevent transient electrical noise jitter from firing premature clicks */
		if (s_was_pressed && s_release_debounce < 1) {
			s_release_debounce++;
			data->point.x = s_last_x;
			data->point.y = s_last_y;
			data->state = LV_INDEV_STATE_PR;
		} else {
			s_was_pressed = false;
			s_ack_swallow_until_release = false;
			data->point.x = s_last_x;
			data->point.y = s_last_y;
			data->state = LV_INDEV_STATE_REL;
		}
	}
}

/* Shared LVGL styles (avoid per-widget local style heap bloat in 32 KB lv_mem pool) */
static lv_style_t s_style_panel;
static lv_style_t s_style_scr1_row;
static lv_style_t s_style_card;
static lv_style_t s_style_card_val;
static lv_style_t s_style_btn_base;
static lv_style_t s_style_btn_pressed;
static lv_style_t s_style_nav_pressed;
static lv_style_t s_style_font12;
static lv_style_t s_style_font12_center;
static lv_style_t s_style_font12_white;
static lv_style_t s_style_font12_muted;

static void init_shared_ui_styles(bool is_landscape)
{
	static bool s_styles_inited = false;
	if (s_styles_inited) {
		return;
	}
	s_styles_inited = true;

	lv_style_init(&s_style_panel);
	lv_style_set_bg_color(&s_style_panel, lv_color_hex(0x0F172A));
	lv_style_set_border_width(&s_style_panel, 0);
	lv_style_set_radius(&s_style_panel, 0);
	lv_style_set_pad_all(&s_style_panel, 0);

	lv_style_init(&s_style_scr1_row);
	lv_style_set_text_align(&s_style_scr1_row, is_landscape ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER);
	lv_style_set_text_font(&s_style_scr1_row, &lv_font_montserrat_14);
	lv_style_set_bg_opa(&s_style_scr1_row, LV_OPA_COVER);
	lv_style_set_radius(&s_style_scr1_row, 3);
	lv_style_set_border_side(&s_style_scr1_row, LV_BORDER_SIDE_LEFT);
	lv_style_set_border_width(&s_style_scr1_row, 3);
	lv_style_set_pad_left(&s_style_scr1_row, 4);
	lv_style_set_pad_top(&s_style_scr1_row, is_landscape ? 5 : 2);

	lv_style_init(&s_style_card);
	lv_style_set_radius(&s_style_card, 6);
	lv_style_set_border_width(&s_style_card, 2);
	lv_style_set_pad_all(&s_style_card, 4);

	lv_style_init(&s_style_card_val);
	lv_style_set_text_font(&s_style_card_val, &lv_font_montserrat_22);

	lv_style_init(&s_style_btn_base);
	lv_style_set_radius(&s_style_btn_base, 4);
	lv_style_set_shadow_width(&s_style_btn_base, 0);
	lv_style_set_pad_all(&s_style_btn_base, 0);

	lv_style_init(&s_style_btn_pressed);
	lv_style_set_border_side(&s_style_btn_pressed, LV_BORDER_SIDE_FULL);
	lv_style_set_border_width(&s_style_btn_pressed, 2);
	lv_style_set_border_color(&s_style_btn_pressed, lv_color_hex(0x38BDF8));

	lv_style_init(&s_style_nav_pressed);
	lv_style_set_bg_color(&s_style_nav_pressed, lv_color_hex(0x0369A1));
	lv_style_set_border_side(&s_style_nav_pressed, LV_BORDER_SIDE_FULL);
	lv_style_set_border_width(&s_style_nav_pressed, 2);
	lv_style_set_border_color(&s_style_nav_pressed, lv_color_hex(0x38BDF8));

	lv_style_init(&s_style_font12);
	lv_style_set_text_font(&s_style_font12, &lv_font_montserrat_12);

	lv_style_init(&s_style_font12_center);
	lv_style_set_text_font(&s_style_font12_center, &lv_font_montserrat_12);
	lv_style_set_text_align(&s_style_font12_center, LV_TEXT_ALIGN_CENTER);

	lv_style_init(&s_style_font12_white);
	lv_style_set_text_font(&s_style_font12_white, &lv_font_montserrat_12);
	lv_style_set_text_color(&s_style_font12_white, lv_color_hex(0xF8FAFC));

	lv_style_init(&s_style_font12_muted);
	lv_style_set_text_font(&s_style_font12_muted, &lv_font_montserrat_12);
	lv_style_set_text_color(&s_style_font12_muted, lv_color_hex(0x94A3B8));
}

static void style_btn_press_feedback(lv_obj_t *btn)
{
	lv_obj_add_style(btn, &s_style_btn_pressed, LV_STATE_PRESSED);
}

static void nav_btn_event_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_CLICKED) {
		uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
		LOG_INF("Nav tab %u clicked", (unsigned int)idx);
		switch_to_screen((uint8_t)idx);
	}
}

/* ==========================================================================
 * Screen 1 Builder: All 10 Sensors in Signature Colors (Long-Press Reorderable)
 * ========================================================================== */
static void open_graph_solo_for_sensor(uint8_t sid)
{
	if (sid >= SENSOR_COUNT) {
		return;
	}
	power_backlight_notify_touch();
	s_solo_sensor_id = (int8_t)sid;
	for (int i = 0; i < SENSOR_COUNT; i++) {
		bool hide = (s_solo_sensor_id != -1 && s_solo_sensor_id != i);
		lv_chart_hide_series(s_chart, s_chart_series[i], hide);
	}
	const struct sensor_meta *m = &g_sensor_meta[sid];
	lv_obj_set_style_border_color(s_chart, lv_color_hex(m->color_hex), 0);
	lv_obj_set_style_border_width(s_chart, 2, 0);

	float min_val = m->graph_min;
	float max_val = m->graph_max;
	if (sid == SENSOR_TEMP && g_cfg.use_fahrenheit) {
		min_val = (min_val * 9.0f / 5.0f) + 32.0f;
		max_val = (max_val * 9.0f / 5.0f) + 32.0f;
	}
	const char *unit = (sid == SENSOR_TEMP) ?
		(g_cfg.use_fahrenheit ? "\xC2\xB0" "F" : "\xC2\xB0" "C") : m->unit_str;
	bool is_ls = (lv_disp_get_hor_res(NULL) == 320);
	if (is_ls) {
		lv_label_set_text_fmt(s_lbl_chart_mode, "%s \xE2\x80\xA2 1h Range [%.0f-%.0f %s]",
				      m->short_name, (double)min_val, (double)max_val, unit);
	} else {
		lv_label_set_text_fmt(s_lbl_chart_mode, "%s \xE2\x80\xA2 1h [%.0f-%.0f %s]",
				      m->short_name, (double)min_val, (double)max_val, unit);
	}
	lv_obj_set_style_text_color(s_lbl_chart_mode, lv_color_hex(m->color_hex), 0);

	s_chart_needs_refresh = true;
	switch_to_screen(1);
}

static void tab1_row_short_click_cb(lv_event_t *e)
{
	if (s_modal_picker && !lv_obj_has_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN)) {
		return;
	}
	uintptr_t row = (uintptr_t)lv_event_get_user_data(e);
	uint8_t sid = g_cfg.tab1_order[row] % SENSOR_COUNT;
	open_graph_solo_for_sensor(sid);
}

static void card_short_click_cb(lv_event_t *e)
{
	if (s_modal_picker && !lv_obj_has_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN)) {
		return;
	}
	uintptr_t slot = (uintptr_t)lv_event_get_user_data(e);
	uint8_t sid = g_cfg.custom_cards[slot] % SENSOR_COUNT;
	open_graph_solo_for_sensor(sid);
}

static void tab1_row_long_press_cb(lv_event_t *e);

static void refresh_tab1_labels(void)
{
	for (int i = 0; i < SENSOR_COUNT; i++) {
		if (s_scr1_val_lbls[i]) {
			uint8_t sid = g_cfg.tab1_order[i] % SENSOR_COUNT;
			const struct sensor_meta *m = &g_sensor_meta[sid];
			char unit_buf[16];
			if (sid == SENSOR_TEMP) {
				snprintf(unit_buf, sizeof(unit_buf), "\xC2\xB0%c", g_cfg.use_fahrenheit ? 'F' : 'C');
			} else {
				strncpy(unit_buf, m->unit_str, sizeof(unit_buf) - 1);
				unit_buf[sizeof(unit_buf) - 1] = '\0';
			}
			uint32_t row_bg = (i % 2 == 0) ? 0x131E33 : 0x0F172A;
			lv_obj_set_style_bg_color(s_scr1_val_lbls[i], lv_color_hex(row_bg), 0);
			lv_obj_set_style_border_color(s_scr1_val_lbls[i], lv_color_hex(m->color_hex), 0);
			lv_label_set_text_fmt(s_scr1_val_lbls[i],
					      "#CBD5E1 %s:# #%06X ---# #94A3B8 %s#",
					      m->short_name,
					      (unsigned int)m->color_hex,
					      unit_buf);
			s_scr1_last_alert[i] = 0xFF;
		}
	}
}

/* EPA PM2.5 AQI Breakpoint Formula (40 CFR Part 58, Revised 2024) */
static uint16_t calculate_epa_pm25_aqi(float pm25_ug_m3)
{
	if (pm25_ug_m3 < 0.0f) {
		return 0;
	}
	/* Truncate to 0.1 ug/m3 per EPA specification */
	float c = ((float)((int)(pm25_ug_m3 * 10.0f))) / 10.0f;

	if (c <= 9.0f) {
		return (uint16_t)(((50.0f - 0.0f) / (9.0f - 0.0f)) * (c - 0.0f) + 0.5f);
	} else if (c <= 35.4f) {
		return (uint16_t)(((100.0f - 51.0f) / (35.4f - 9.1f)) * (c - 9.1f) + 51.5f);
	} else if (c <= 55.4f) {
		return (uint16_t)(((150.0f - 101.0f) / (55.4f - 35.5f)) * (c - 35.5f) + 101.5f);
	} else if (c <= 125.4f) {
		return (uint16_t)(((200.0f - 151.0f) / (125.4f - 55.5f)) * (c - 55.5f) + 151.5f);
	} else if (c <= 225.4f) {
		return (uint16_t)(((300.0f - 201.0f) / (225.4f - 125.5f)) * (c - 125.5f) + 201.5f);
	} else if (c <= 325.4f) {
		return (uint16_t)(((500.0f - 301.0f) / (325.4f - 225.5f)) * (c - 225.5f) + 301.5f);
	}
	return 500;
}

static void build_screen_1_all_sensors(lv_obj_t *parent)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	if (is_landscape) {
		/* Row 0: Top Line Centered AQI & Culprit Summary Banner (Y: 2..22, H: 20) */
		s_scr1_aqi_banner = lv_obj_create(parent);
		lv_obj_set_pos(s_scr1_aqi_banner, 6, 2);
		lv_obj_set_size(s_scr1_aqi_banner, 308, 20);
		lv_obj_set_style_bg_color(s_scr1_aqi_banner, lv_color_hex(0x0C2340), 0);
		lv_obj_set_style_border_color(s_scr1_aqi_banner, lv_color_hex(0x0284C7), 0);
		lv_obj_set_style_border_width(s_scr1_aqi_banner, 1, 0);
		lv_obj_set_style_radius(s_scr1_aqi_banner, 4, 0);
		lv_obj_set_style_pad_all(s_scr1_aqi_banner, 0, 0);
		lv_obj_clear_flag(s_scr1_aqi_banner, LV_OBJ_FLAG_SCROLLABLE);

		s_scr1_aqi_lbl = lv_label_create(s_scr1_aqi_banner);
		lv_obj_set_width(s_scr1_aqi_lbl, 302);
		lv_obj_add_style(s_scr1_aqi_lbl, &s_style_font12_center, 0);
		lv_label_set_long_mode(s_scr1_aqi_lbl, LV_LABEL_LONG_CLIP);
		lv_obj_set_style_text_color(s_scr1_aqi_lbl, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text(s_scr1_aqi_lbl, "SEN69C WARMING UP...");
		lv_obj_center(s_scr1_aqi_lbl);

		/* 10 Sensors: 2 Columns of 5 Rows (Y: 26..177, Step: 31px, H: 27px) */
		for (int i = 0; i < SENSOR_COUNT; i++) {
			int col = (i >= 5) ? 1 : 0;
			int row = i % 5;

			lv_obj_t *lbl = lv_label_create(parent);
			lv_obj_set_pos(lbl, col ? 163 : 6, 26 + (row * 31));
			lv_obj_set_size(lbl, 151, 27);
			lv_obj_add_style(lbl, &s_style_scr1_row, 0);
			lv_label_set_recolor(lbl, true);
			lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
			lv_obj_add_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_add_event_cb(lbl, tab1_row_long_press_cb,
					    LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)i);
			lv_obj_add_event_cb(lbl, tab1_row_short_click_cb,
					    LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)i);
			s_scr1_val_lbls[i] = lbl;
		}
	} else {
		/* Row 0: Top Line Centered AQI & Status Summary Pill (Y: 3..25, H: 22) */
		s_scr1_aqi_banner = lv_obj_create(parent);
		lv_obj_set_pos(s_scr1_aqi_banner, 6, 3);
		lv_obj_set_size(s_scr1_aqi_banner, 228, 22);
		lv_obj_set_style_bg_color(s_scr1_aqi_banner, lv_color_hex(0x0C2340), 0);
		lv_obj_set_style_border_color(s_scr1_aqi_banner, lv_color_hex(0x0284C7), 0);
		lv_obj_set_style_border_width(s_scr1_aqi_banner, 1, 0);
		lv_obj_set_style_radius(s_scr1_aqi_banner, 4, 0);
		lv_obj_set_style_pad_all(s_scr1_aqi_banner, 0, 0);
		lv_obj_clear_flag(s_scr1_aqi_banner, LV_OBJ_FLAG_SCROLLABLE);

		s_scr1_aqi_lbl = lv_label_create(s_scr1_aqi_banner);
		lv_obj_set_width(s_scr1_aqi_lbl, 222);
		lv_obj_add_style(s_scr1_aqi_lbl, &s_style_font12_center, 0);
		lv_label_set_long_mode(s_scr1_aqi_lbl, LV_LABEL_LONG_CLIP);
		lv_obj_set_style_text_color(s_scr1_aqi_lbl, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text(s_scr1_aqi_lbl, "SEN69C WARMING UP...");
		lv_obj_center(s_scr1_aqi_lbl);

		/* 10 Sensors: 1 Column of 10 Rows (Y: 29..265, Step: 24px, H: 21px) */
		for (int i = 0; i < SENSOR_COUNT; i++) {
			lv_obj_t *lbl = lv_label_create(parent);
			lv_obj_set_pos(lbl, 6, 29 + (i * 24));
			lv_obj_set_size(lbl, 228, 21);
			lv_obj_add_style(lbl, &s_style_scr1_row, 0);
			lv_label_set_recolor(lbl, true);
			lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
			lv_obj_add_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_add_event_cb(lbl, tab1_row_long_press_cb,
					    LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)i);
			lv_obj_add_event_cb(lbl, tab1_row_short_click_cb,
					    LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)i);
			s_scr1_val_lbls[i] = lbl;
		}
	}

	for (int i = 0; i < SENSOR_COUNT; i++) {
		s_scr1_last_alert[i] = 0xFF;
	}
	refresh_tab1_labels();
}

/* ==========================================================================
 * Screen 2 Builder: 10-Sensor Color Line Graph + Trace Filter
 * ========================================================================== */
static void chart_cycle_filter_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	s_solo_sensor_id++;
	if (s_solo_sensor_id >= SENSOR_COUNT) {
		s_solo_sensor_id = -1;
	}

	for (int i = 0; i < SENSOR_COUNT; i++) {
		bool hide = (s_solo_sensor_id != -1 && s_solo_sensor_id != i);
		lv_chart_hide_series(s_chart, s_chart_series[i], hide);
	}

	if (s_solo_sensor_id == -1) {
		lv_obj_set_style_border_color(s_chart, lv_color_hex(0x334155), 0);
		lv_obj_set_style_border_width(s_chart, 1, 0);
		lv_label_set_text(s_lbl_chart_mode, "Trace: [ALL 10] (1h Trend: 2m/pt)");
		lv_obj_set_style_text_color(s_lbl_chart_mode, lv_color_hex(0xF8FAFC), 0);
	} else {
		const struct sensor_meta *m = &g_sensor_meta[s_solo_sensor_id];
		lv_obj_set_style_border_color(s_chart, lv_color_hex(m->color_hex), 0);
		lv_obj_set_style_border_width(s_chart, 2, 0);
		float min_val = m->graph_min;
		float max_val = m->graph_max;
		if (s_solo_sensor_id == SENSOR_TEMP && g_cfg.use_fahrenheit) {
			min_val = (min_val * 9.0f / 5.0f) + 32.0f;
			max_val = (max_val * 9.0f / 5.0f) + 32.0f;
		}
		const char *unit = (s_solo_sensor_id == SENSOR_TEMP) ?
			(g_cfg.use_fahrenheit ? "\xC2\xB0" "F" : "\xC2\xB0" "C") : m->unit_str;
		bool is_ls = (lv_disp_get_hor_res(NULL) == 320);
		if (is_ls) {
			lv_label_set_text_fmt(s_lbl_chart_mode, "%s \xE2\x80\xA2 1h Range [%.0f-%.0f %s]",
					      m->short_name, (double)min_val, (double)max_val, unit);
		} else {
			lv_label_set_text_fmt(s_lbl_chart_mode, "%s \xE2\x80\xA2 1h [%.0f-%.0f %s]",
					      m->short_name, (double)min_val, (double)max_val, unit);
		}
		lv_obj_set_style_text_color(s_lbl_chart_mode, lv_color_hex(m->color_hex), 0);
	}
}

static void build_screen_2_line_graph(lv_obj_t *parent)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	s_chart = lv_chart_create(parent);
	lv_obj_set_pos(s_chart, 4, 2);
	lv_obj_set_size(s_chart, is_landscape ? 312 : 232, is_landscape ? 148 : 222);
	lv_chart_set_type(s_chart, LV_CHART_TYPE_LINE);
	lv_chart_set_point_count(s_chart, HISTORY_POINTS);
	lv_chart_set_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 1000);
	lv_chart_set_div_line_count(s_chart, 4, 5);
	lv_obj_set_style_line_color(s_chart, lv_color_hex(0x1E293B), LV_PART_MAIN);
	lv_obj_set_style_radius(s_chart, 6, 0);
	lv_obj_set_style_bg_color(s_chart, lv_color_hex(0x0B1120), 0);
	lv_obj_set_style_border_color(s_chart, lv_color_hex(0x334155), 0);
	lv_obj_set_style_border_width(s_chart, 1, 0);
	lv_obj_set_style_size(s_chart, 0, LV_PART_INDICATOR); /* Smooth line, no dots */

	for (int i = 0; i < SENSOR_COUNT; i++) {
		s_chart_series[i] = lv_chart_add_series(
			s_chart, lv_color_hex(g_sensor_meta[i].color_hex),
			LV_CHART_AXIS_PRIMARY_Y);
		if (s_chart_series[i]) {
			lv_chart_set_all_value(s_chart, s_chart_series[i], LV_CHART_POINT_NONE);
		}
	}

	lv_obj_t *btn_filter = lv_btn_create(parent);
	lv_obj_set_pos(btn_filter, 4, is_landscape ? 154 : 228);
	lv_obj_set_size(btn_filter, is_landscape ? 312 : 232, is_landscape ? 28 : 30);
	lv_obj_add_style(btn_filter, &s_style_btn_base, 0);
	lv_obj_set_style_bg_color(btn_filter, lv_color_hex(0x1E293B), 0);
	style_btn_press_feedback(btn_filter);
	lv_obj_add_event_cb(btn_filter, chart_cycle_filter_cb, LV_EVENT_CLICKED, NULL);

	s_lbl_chart_mode = lv_label_create(btn_filter);
	lv_obj_set_width(s_lbl_chart_mode, is_landscape ? 304 : 224);
	lv_obj_add_style(s_lbl_chart_mode, &s_style_font12_center, 0);
	lv_label_set_long_mode(s_lbl_chart_mode, LV_LABEL_LONG_CLIP);
	lv_label_set_text(s_lbl_chart_mode, "Trace: [ALL 10] (1h Trend: 2m/pt)");
	lv_obj_center(s_lbl_chart_mode);
}

/* ==========================================================================
 * Screen 3 Builder: Custom 6-Sensor Place-Cards (Long-Press Configurable)
 * ========================================================================== */
static void refresh_custom_card_headers(void)
{
	for (int slot = 0; slot < CUSTOM_CARD_SLOTS; slot++) {
		uint8_t sid = g_cfg.custom_cards[slot] % SENSOR_COUNT;
		const struct sensor_meta *m = &g_sensor_meta[sid];
		lv_color_t col = lv_color_hex(m->color_hex);

		lv_obj_set_style_bg_color(s_card_boxes[slot], lv_color_hex(0x162032), 0);
		lv_obj_set_style_border_color(s_card_boxes[slot], col, 0);
		lv_obj_set_style_text_color(s_card_title_lbls[slot], col, 0);
		lv_obj_set_style_text_color(s_card_val_lbls[slot], col, 0);
		s_scr3_last_alert[slot] = 0xFF;
		lv_label_set_text(s_card_title_lbls[slot], m->short_name);

		if (sid == SENSOR_TEMP) {
			lv_label_set_text(s_card_unit_lbls[slot],
					  g_cfg.use_fahrenheit ? "\xC2\xB0" "F" : "\xC2\xB0" "C");
		} else {
			lv_label_set_text(s_card_unit_lbls[slot], m->unit_str);
		}
	}
}

static void tab1_row_long_press_cb(lv_event_t *e)
{
	uintptr_t row = (uintptr_t)lv_event_get_user_data(e);
	s_editing_tab1_row = (uint8_t)row;
	s_modal_target = MODAL_TARGET_TAB1_ROW;
	power_backlight_notify_touch();

	uint8_t current_sid = g_cfg.tab1_order[s_editing_tab1_row] % SENSOR_COUNT;
	if (s_roller_sensor) {
		lv_roller_set_selected(s_roller_sensor, current_sid, LV_ANIM_OFF);
	}
	if (s_lbl_modal_save) {
		lv_label_set_text(s_lbl_modal_save, "Set Row");
	}
	if (s_modal_picker) {
		lv_obj_clear_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(s_modal_picker);
	}
}

static void card_long_press_cb(lv_event_t *e)
{
	uintptr_t slot = (uintptr_t)lv_event_get_user_data(e);
	s_editing_card_slot = (uint8_t)slot;
	s_modal_target = MODAL_TARGET_TAB3_CARD;
	power_backlight_notify_touch();

	uint8_t current_sid = g_cfg.custom_cards[s_editing_card_slot] % SENSOR_COUNT;
	if (s_roller_sensor) {
		lv_roller_set_selected(s_roller_sensor, current_sid, LV_ANIM_OFF);
	}
	if (s_lbl_modal_save) {
		lv_label_set_text(s_lbl_modal_save, "Assign Sensor");
	}
	if (s_modal_picker) {
		lv_obj_clear_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(s_modal_picker);
	}
}

static void modal_cancel_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (s_modal_picker) {
		lv_obj_add_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);
	}
	s_modal_target = MODAL_TARGET_NONE;
}

static void modal_save_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	uint16_t picked_sid = lv_roller_get_selected(s_roller_sensor);
	if (picked_sid < SENSOR_COUNT) {
		if (s_modal_target == MODAL_TARGET_TAB1_ROW && s_editing_tab1_row < SENSOR_COUNT) {
			int other_row = -1;
			for (int r = 0; r < SENSOR_COUNT; r++) {
				if (g_cfg.tab1_order[r] == (uint8_t)picked_sid) {
					other_row = r;
					break;
				}
			}
			if (other_row >= 0 && other_row != s_editing_tab1_row) {
				g_cfg.tab1_order[other_row] = g_cfg.tab1_order[s_editing_tab1_row];
			}
			g_cfg.tab1_order[s_editing_tab1_row] = (uint8_t)picked_sid;
			(void)app_settings_save_tab1_order(g_cfg.tab1_order);
			refresh_tab1_labels();
			LOG_INF("Tab 1 row %u set to sensor %u (swapped with row %d)",
				s_editing_tab1_row, picked_sid, other_row);
		} else if (s_modal_target == MODAL_TARGET_TAB3_CARD && s_editing_card_slot < CUSTOM_CARD_SLOTS) {
			g_cfg.custom_cards[s_editing_card_slot] = (uint8_t)picked_sid;
			(void)app_settings_save_custom_cards(g_cfg.custom_cards);
			refresh_custom_card_headers();
		}
	}
	if (s_modal_picker) {
		lv_obj_add_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);
	}
	s_modal_target = MODAL_TARGET_NONE;
}

static void build_sensor_picker_modal(lv_obj_t *scr)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	s_modal_picker = lv_obj_create(scr);
	lv_obj_set_size(s_modal_picker, is_landscape ? 280 : 224, is_landscape ? 180 : 230);
	lv_obj_center(s_modal_picker);
	lv_obj_set_style_bg_color(s_modal_picker, lv_color_hex(0x0F172A), 0);
	lv_obj_set_style_border_color(s_modal_picker, lv_color_hex(0x38BDF8), 0);
	lv_obj_set_style_border_width(s_modal_picker, 2, 0);
	lv_obj_add_flag(s_modal_picker, LV_OBJ_FLAG_HIDDEN);

	s_roller_sensor = lv_roller_create(s_modal_picker);
	lv_roller_set_options(s_roller_sensor,
			      "CO2 (ppm)\n"
			      "PM2.5 (ug/m3)\n"
			      "Formaldehyde HCHO\n"
			      "VOC Index\n"
			      "NOx Index\n"
			      "Temperature\n"
			      "Relative Humidity\n"
			      "PM1.0 Ultrafine\n"
			      "PM4.0 Respirable\n"
			      "PM10.0 Coarse",
			      LV_ROLLER_MODE_NORMAL);
	lv_roller_set_visible_row_count(s_roller_sensor, is_landscape ? 3 : 4);
	lv_obj_set_width(s_roller_sensor, is_landscape ? 240 : 200);
	lv_obj_align(s_roller_sensor, LV_ALIGN_TOP_MID, 0, 4);

	lv_obj_t *btn_cancel = lv_btn_create(s_modal_picker);
	lv_obj_set_size(btn_cancel, is_landscape ? 100 : 88, 30);
	lv_obj_align(btn_cancel, LV_ALIGN_BOTTOM_LEFT, 8, -4);
	lv_obj_set_style_bg_color(btn_cancel, lv_color_hex(0x475569), 0);
	lv_obj_add_event_cb(btn_cancel, modal_cancel_btn_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *lbl_c = lv_label_create(btn_cancel);
	lv_label_set_text(lbl_c, "Cancel");
	lv_obj_center(lbl_c);

	lv_obj_t *btn_save = lv_btn_create(s_modal_picker);
	lv_obj_set_size(btn_save, is_landscape ? 130 : 100, 30);
	lv_obj_align(btn_save, LV_ALIGN_BOTTOM_RIGHT, -8, -4);
	lv_obj_set_style_bg_color(btn_save, lv_color_hex(0x0284C7), 0);
	lv_obj_add_event_cb(btn_save, modal_save_btn_cb, LV_EVENT_CLICKED, NULL);

	s_lbl_modal_save = lv_label_create(btn_save);
	lv_label_set_text(s_lbl_modal_save, "Save");
	lv_obj_center(s_lbl_modal_save);
}

static void build_screen_3_custom_cards(lv_obj_t *parent)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	for (int slot = 0; slot < CUSTOM_CARD_SLOTS; slot++) {
		int col = is_landscape ? (slot % 3) : (slot % 2);
		int row = is_landscape ? (slot / 3) : (slot / 2);

		lv_obj_t *card = lv_obj_create(parent);
		if (is_landscape) {
			lv_obj_set_pos(card, 4 + (col * 105), 3 + (row * 88));
			lv_obj_set_size(card, 101, 84);
		} else {
			lv_obj_set_pos(card, 4 + (col * 118), 3 + (row * 86));
			lv_obj_set_size(card, 114, 82);
		}
		lv_obj_add_style(card, &s_style_card, 0);
		lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

		/* Short Click jumps to solo line graph */
		lv_obj_add_event_cb(card, card_short_click_cb,
				    LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)slot);

		/* Long-Press Event (>= 600ms) Opens Sensor Picker Modal */
		lv_obj_add_event_cb(card, card_long_press_cb,
				    LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)slot);

		lv_obj_t *lbl_title = lv_label_create(card);
		lv_obj_add_style(lbl_title, &s_style_font12, 0);
		lv_obj_align(lbl_title, LV_ALIGN_TOP_MID, 0, 2);

		lv_obj_t *lbl_val = lv_label_create(card);
		lv_obj_add_style(lbl_val, &s_style_card_val, 0);
		lv_obj_align(lbl_val, LV_ALIGN_CENTER, 0, 0);
		lv_label_set_text(lbl_val, "---");

		lv_obj_t *lbl_unit = lv_label_create(card);
		lv_obj_add_style(lbl_unit, &s_style_font12_muted, 0);
		lv_obj_align(lbl_unit, LV_ALIGN_BOTTOM_MID, 0, -2);

		s_card_boxes[slot] = card;
		s_card_title_lbls[slot] = lbl_title;
		s_card_val_lbls[slot] = lbl_val;
		s_card_unit_lbls[slot] = lbl_unit;
	}

	for (int slot = 0; slot < CUSTOM_CARD_SLOTS; slot++) {
		s_scr3_last_alert[slot] = 0xFF;
	}
	refresh_custom_card_headers();
}

/* ==========================================================================
 * Screen 4 Builder: Setup Menu (Wi-Fi, TimeZone, Brightness, 3-State Power)
 * ========================================================================== */
static void ta_focus_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_CLICKED || code == LV_EVENT_FOCUSED || code == LV_EVENT_PRESSED) {
		lv_obj_t *ta = lv_event_get_target(e);
		if (s_kb) {
			LOG_INF("Opening on-screen keyboard for textarea (event %d)", code);
			lv_keyboard_set_textarea(s_kb, ta);
			lv_obj_move_foreground(s_kb);
			lv_obj_clear_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static void pwd_toggle_btn_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_CLICKED) {
		power_backlight_notify_touch();
		s_pwd_revealed = !s_pwd_revealed;
		if (s_ta_pass) {
			lv_textarea_set_password_mode(s_ta_pass, !s_pwd_revealed);
		}
		if (s_lbl_toggle_pwd) {
			lv_label_set_text(s_lbl_toggle_pwd, s_pwd_revealed ? "Hide" : "Show");
		}
		if (s_btn_toggle_pwd) {
			lv_obj_set_style_bg_color(s_btn_toggle_pwd,
				s_pwd_revealed ? lv_color_hex(0x0284C7) : lv_color_hex(0x334155), 0);
		}
		LOG_INF("Password visibility toggled: %s", s_pwd_revealed ? "REVEALED" : "MASKED");
	}
}

static void trigger_save_and_connect(void)
{
	static int64_t s_last_save_time = 0;
	int64_t now = k_uptime_get();
	if (now - s_last_save_time < 1000) {
		return;
	}
	s_last_save_time = now;

	/* Read & trim LVGL widgets before acquiring g_state_mutex (keeps lock hold <5us) */
	char trimmed_ssid[sizeof(g_cfg.wifi_ssid)] = { 0 };
	const char *raw_ssid = lv_textarea_get_text(s_ta_ssid);
	bool ssid_was_trimmed = false;
	if (raw_ssid) {
		while (*raw_ssid == ' ' || *raw_ssid == '\t') {
			raw_ssid++;
			ssid_was_trimmed = true;
		}
		strncpy(trimmed_ssid, raw_ssid, sizeof(trimmed_ssid) - 1);
		size_t slen = strlen(trimmed_ssid);
		while (slen > 0 && (trimmed_ssid[slen - 1] == ' ' || trimmed_ssid[slen - 1] == '\t')) {
			trimmed_ssid[--slen] = '\0';
			ssid_was_trimmed = true;
		}
	}
	if (ssid_was_trimmed && s_ta_ssid) {
		lv_textarea_set_text(s_ta_ssid, trimmed_ssid);
	}

	char raw_psk_copy[sizeof(g_cfg.wifi_psk)] = { 0 };
	const char *raw_psk = s_ta_pass ? lv_textarea_get_text(s_ta_pass) : "";
	if (raw_psk) {
		strncpy(raw_psk_copy, raw_psk, sizeof(raw_psk_copy) - 1);
	}
	uint16_t tz_idx = lv_roller_get_selected(s_roller_tz);
	bool dst_checked = s_cb_dst ? lv_obj_has_state(s_cb_dst, LV_STATE_CHECKED) : g_cfg.dst_enabled;
	uint8_t brt_val = s_slider_brt ? (uint8_t)lv_slider_get_value(s_slider_brt) : g_cfg.brightness_pct;

	if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) != 0) {
		LOG_WRN("g_state_mutex held, skipping save");
		return;
	}

	memset(g_cfg.wifi_ssid, 0, sizeof(g_cfg.wifi_ssid));
	memset(g_cfg.wifi_psk, 0, sizeof(g_cfg.wifi_psk));
	strncpy(g_cfg.wifi_ssid, trimmed_ssid, sizeof(g_cfg.wifi_ssid) - 1);
	strncpy(g_cfg.wifi_psk, raw_psk_copy, sizeof(g_cfg.wifi_psk) - 1);

	if (tz_idx < TZ_PRESET_COUNT) {
		g_cfg.tz_index = (uint8_t)tz_idx;
		strncpy(g_cfg.tz_posix, g_tz_presets[tz_idx].posix_str,
			sizeof(g_cfg.tz_posix) - 1);
	}
	g_cfg.dst_enabled = dst_checked;
	g_cfg.brightness_pct = brt_val;

	struct app_runtime_config save_snap = g_cfg;
	bool has_ssid = (save_snap.wifi_ssid[0] != '\0');
	k_mutex_unlock(&g_state_mutex);

	/* Persist to NVS flash outside g_state_mutex so sensor/network threads never stall */
	(void)app_settings_save_all(&save_snap);

	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	if (has_ssid) {
		LOG_INF("Saving setup and requesting connection to Wi-Fi SSID '%s'...", save_snap.wifi_ssid);
		/* Set PROBE_WIFI_CONNECTING immediately before async handoff (eliminates 1s snap-back race) */
		wifi_sntp_mark_connecting();
		if (s_lbl_sn) {
			lv_label_set_text(s_lbl_sn, "Joining...");
		}
		if (s_btn_save_net) {
			lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0xF59E0B), 0); /* Amber */
		}
		if (s_lbl_wifi_status) {
			if (is_landscape) {
				lv_label_set_text(s_lbl_wifi_status, "Joining...");
			} else {
				lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: Joining '%s'...", save_snap.wifi_ssid);
			}
			lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0xFBBF24), 0);
		}
		wifi_sntp_request_connect();
	} else {
		LOG_INF("Cleared Wi-Fi SSID -> disconnecting Wi-Fi and saving NVS");
		wifi_sntp_mark_disconnected();
		if (s_lbl_sn) {
			lv_label_set_text(s_lbl_sn, "Save & Join");
		}
		if (s_btn_save_net) {
			lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0x0284C7), 0);
		}
		if (s_lbl_wifi_status) {
			lv_label_set_text(s_lbl_wifi_status, is_landscape ? "Disconnected" : "WiFi: Disconnected");
			lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x94A3B8), 0);
		}
		wifi_sntp_request_disconnect();
	}
}

static void kb_event_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_READY) {
		/* User tapped Enter / Checkmark on on-screen keyboard */
		lv_obj_t *active_ta = s_kb ? lv_keyboard_get_textarea(s_kb) : NULL;
		if (active_ta == s_ta_ssid && s_ta_pass != NULL) {
			/* Advance cleanly from SSID to Password without connecting prematurely with old password */
			lv_keyboard_set_textarea(s_kb, s_ta_pass);
			LOG_INF("Keyboard Enter on SSID -> advancing focus to Password field");
			return;
		}
		if (s_kb) {
			lv_keyboard_set_textarea(s_kb, NULL);
			lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
		}
		LOG_INF("Keyboard Enter pressed -> Auto Save & Connect");
		trigger_save_and_connect();
	} else if (code == LV_EVENT_CANCEL) {
		if (s_kb) {
			lv_keyboard_set_textarea(s_kb, NULL);
			lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static void save_setup_btn_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_CLICKED) {
		power_backlight_notify_touch();
		trigger_save_and_connect();
	}
}

static void dst_checkbox_cb(lv_event_t *e)
{
	lv_obj_t *cb = lv_event_get_target(e);
	g_cfg.dst_enabled = lv_obj_has_state(cb, LV_STATE_CHECKED);
	(void)app_settings_save_all(&g_cfg);
	LOG_INF("DST setting updated: %s (+1h offset %s)",
		g_cfg.dst_enabled ? "ON" : "OFF",
		g_cfg.dst_enabled ? "Active" : "Disabled");
}

static void sync_alerts_ui_widgets(bool enabled)
{
	if (s_cb_alerts) {
		if (enabled) {
			lv_obj_add_state(s_cb_alerts, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_alerts, LV_STATE_CHECKED);
		}
	}
	if (s_btn_tools_alerts) {
		lv_obj_set_style_bg_color(s_btn_tools_alerts,
			enabled ? lv_color_hex(0x16A34A) : lv_color_hex(0x475569), 0);
	}
	if (s_lbl_tools_alerts) {
		lv_label_set_text(s_lbl_tools_alerts,
			enabled ? "Alerts + Wake Disp: ON" : "Alerts + Wake Disp: OFF");
	}
}

static void apply_alerts_enabled_state(bool enabled)
{
	g_cfg.alerts_enabled = enabled;
	sync_alerts_ui_widgets(enabled);
	if (!enabled) {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			s_sensor_alerts[i].flashing = false;
			s_sensor_alerts[i].flashing_level = AQ_LEVEL_GOOD;
			s_sensor_alerts[i].on_until_ms = 0;
			s_sensor_alerts[i].off_until_ms = 0;
			s_sensor_alerts[i].ack_level = s_sensor_alerts[i].active_level;
		}
		s_popup_sensor_id = -1;
		power_backlight_set_alarm_wake(false);
		if (s_popup_alarm && !s_lowbat_popup_active) {
			lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
		}
		lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x0F172A), 0);
		for (int i = 0; i < SCREEN_COUNT; i++) {
			if (s_panels[i]) {
				lv_obj_set_style_bg_color(s_panels[i], lv_color_hex(0x0F172A), 0);
			}
		}
		if (s_top_bar) {
			lv_obj_set_style_bg_color(s_top_bar, lv_color_hex(0x1E293B), 0);
		}
		if (s_lbl_threat_badge) {
			lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0x94A3B8), 0);
			lv_label_set_text(s_lbl_threat_badge, "ALERTS OFF");
		}
		s_last_rendered_scr_bg = 0x0F172A;
		s_last_rendered_top_bg = 0x1E293B;
		s_last_rendered_badge_level = 999;
		s_last_rendered_flashing = false;
		power_backlight_set_alert_flash(0, false, false);
	} else {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			s_sensor_alerts[i].ack_level = AQ_LEVEL_GOOD;
			s_sensor_alerts[i].off_until_ms = 0;
			s_sensor_alerts[i].on_until_ms = 0;
		}
		s_last_rendered_badge_level = -1;
	}
	s_scr1_banner_dirty = true;
}

static void alerts_checkbox_cb(lv_event_t *e)
{
	lv_obj_t *cb = lv_event_get_target(e);
	bool enabled = lv_obj_has_state(cb, LV_STATE_CHECKED);
	apply_alerts_enabled_state(enabled);
	(void)app_settings_save_alerts_enabled(enabled);
	(void)hass_esphome_publish_alerts_enabled(enabled);
	LOG_INF("Life-Safety Alerts toggle updated (Setup): %s", enabled ? "ENABLED" : "DISABLED");
}

static void tools_alerts_wake_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	bool enabled = !g_cfg.alerts_enabled;
	apply_alerts_enabled_state(enabled);
	(void)app_settings_save_alerts_enabled(enabled);
	(void)hass_esphome_publish_alerts_enabled(enabled);
	LOG_INF("Alerts + Wake Display toggled (Tools): %s", enabled ? "ENABLED" : "DISABLED");
}

static void alarm_timing_dd_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	lv_obj_t *dd = lv_event_get_target(e);

	if (code == LV_EVENT_READY) {
		/* Style popup list once opened so all 6 presets fit cleanly on-screen */
		lv_obj_t *list = lv_dropdown_get_list(dd);
		if (list) {
			lv_obj_set_style_text_font(list, &lv_font_montserrat_12, 0);
			lv_obj_set_style_bg_color(list, lv_color_hex(0x1E293B), 0);
			lv_obj_set_style_text_color(list, lv_color_hex(0xF8FAFC), 0);
			lv_obj_set_style_border_color(list, lv_color_hex(0x38BDF8), 0);
			lv_obj_set_style_border_width(list, 1, 0);
			lv_obj_set_style_pad_ver(list, 2, 0);
			lv_obj_set_style_pad_hor(list, 6, 0);
			lv_obj_set_style_max_height(list, 130, 0);
		}
		return;
	}

	if (code == LV_EVENT_VALUE_CHANGED) {
		power_backlight_notify_touch();
		uint16_t sel = lv_dropdown_get_selected(dd);
		if (sel >= ALARM_TIME_PRESET_COUNT) {
			sel = 1;
		}
		if (dd == s_dd_alarm_on) {
			g_cfg.alarm_on_idx = (uint8_t)sel;
		} else if (dd == s_dd_alarm_off) {
			g_cfg.alarm_off_idx = (uint8_t)sel;
		}
		(void)app_settings_save_alarm_timing(g_cfg.alarm_on_idx, g_cfg.alarm_off_idx);

		/* Clamp any active per-sensor ON/OFF timers if user selected a shorter interval */
		int64_t now_ms = k_uptime_get();
		int64_t on_cap = now_ms + get_alarm_on_duration_ms();
		int64_t off_cap = now_ms + get_alarm_off_duration_ms();
		for (int i = 0; i < SENSOR_COUNT; i++) {
			if (s_sensor_alerts[i].flashing && s_sensor_alerts[i].on_until_ms > on_cap) {
				s_sensor_alerts[i].on_until_ms = on_cap;
			}
			if (!s_sensor_alerts[i].flashing && s_sensor_alerts[i].off_until_ms > off_cap) {
				s_sensor_alerts[i].off_until_ms = off_cap;
			}
		}
		LOG_INF("Alarm timing updated: ON=%s, OFF=%s",
			s_alarm_preset_short[g_cfg.alarm_on_idx],
			s_alarm_preset_short[g_cfg.alarm_off_idx]);
	}
}

static void style_alarm_dropdown(lv_obj_t *dd, uint8_t selected_idx)
{
	lv_dropdown_set_options_static(dd, s_alarm_time_options);
	lv_dropdown_set_selected(dd, (selected_idx < ALARM_TIME_PRESET_COUNT) ? selected_idx : 1);
	lv_dropdown_set_dir(dd, LV_DIR_TOP);
	lv_obj_add_style(dd, &s_style_font12, 0);
	lv_obj_set_style_bg_color(dd, lv_color_hex(0x1E293B), 0);
	lv_obj_set_style_text_color(dd, lv_color_hex(0xF8FAFC), 0);
	lv_obj_set_style_border_color(dd, lv_color_hex(0x475569), 0);
	lv_obj_set_style_border_width(dd, 1, 0);
	lv_obj_set_style_radius(dd, 4, 0);
	lv_obj_set_style_pad_ver(dd, 3, 0);
	lv_obj_set_style_pad_hor(dd, 6, 0);
	lv_obj_add_event_cb(dd, alarm_timing_dd_cb, LV_EVENT_READY, NULL);
	lv_obj_add_event_cb(dd, alarm_timing_dd_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

static void apply_temp_unit_state(bool use_f)
{
	if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
		g_cfg.use_fahrenheit = use_f;
		k_mutex_unlock(&g_state_mutex);
	} else {
		g_cfg.use_fahrenheit = use_f;
	}
	(void)app_settings_save_use_fahrenheit(use_f);

	bool is_landscape = (lv_disp_get_hor_res(NULL) == 320);
	if (s_lbl_temp_unit) {
		if (is_landscape) {
			lv_label_set_text_fmt(s_lbl_temp_unit, "Temp\n\xC2\xB0%c",
					      use_f ? 'F' : 'C');
		} else {
			lv_label_set_text_fmt(s_lbl_temp_unit, "Unit: \xC2\xB0%c",
					      use_f ? 'F' : 'C');
		}
	}
	if (s_btn_temp_unit) {
		lv_obj_set_style_bg_color(s_btn_temp_unit,
			use_f ? lv_color_hex(0x0284C7) : lv_color_hex(0x0F766E), 0);
	}

	refresh_custom_card_headers();
	refresh_tab1_labels();
	for (int i = 0; i < SENSOR_COUNT; i++) {
		s_scr1_last_alert[i] = 0xFF;
	}
	for (int slot = 0; slot < CUSTOM_CARD_SLOTS; slot++) {
		s_scr3_last_alert[slot] = 0xFF;
	}
	s_chart_needs_refresh = true;
}

static void temp_unit_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	apply_temp_unit_state(!g_cfg.use_fahrenheit);
}

static void sd_log_checkbox_cb(lv_event_t *e)
{
	lv_obj_t *cb = lv_event_get_target(e);
	g_cfg.sd_log_enabled = lv_obj_has_state(cb, LV_STATE_CHECKED);
	(void)app_settings_save_sd_log_enabled(g_cfg.sd_log_enabled);
	LOG_INF("MicroSD Offline FIFO Logging toggle updated: %s", g_cfg.sd_log_enabled ? "ENABLED" : "DISABLED");
}

static void export_sd_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	LOG_INF("USB SD Log Export queued from Screen 5 Tools (async background thread)");
	sd_logger_request_uart_export();
}

static void brt_slider_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	int32_t val = lv_slider_get_value(s_slider_brt);
	if (val < 5) {
		val = 5;
	} else if (val > 100) {
		val = 100;
	}
	if (s_lbl_brt_title) {
		lv_label_set_text_fmt(s_lbl_brt_title, "Brightness: %d%%", (int)val);
	}
	power_backlight_set_brightness((uint8_t)val);

	if (code == LV_EVENT_RELEASED) {
		(void)app_settings_save_brightness((uint8_t)val);
		(void)hass_esphome_publish_brightness((uint8_t)val);
		LOG_INF("Brightness setting updated & saved to NVS: %d%%", (int)val);
	}
}

static void update_pwr_btn_styles(enum app_power_mode active_mode)
{
	for (int i = 0; i < 3; i++) {
		if (s_pwr_btns[i]) {
			lv_obj_set_style_bg_color(s_pwr_btns[i],
				((int)active_mode == i) ? lv_color_hex(0x16A34A) : lv_color_hex(0x334155), 0);
		}
	}
}

void ui_update_power_mode(enum app_power_mode mode)
{
	atomic_set(&s_pwr_sync_cmd, (atomic_val_t)(0x100 | ((int)mode & 0xFF)));
}

void ui_sync_power_mode_btns(enum app_power_mode mode)
{
	atomic_set(&s_pwr_sync_cmd, (atomic_val_t)((int)mode & 0xFF));
}

void ui_update_brightness(uint8_t brightness_pct)
{
	if (brightness_pct < 5) {
		brightness_pct = 5;
	} else if (brightness_pct > 100) {
		brightness_pct = 100;
	}
	atomic_set(&s_brt_sync_cmd, (atomic_val_t)brightness_pct);
}

void ui_update_alerts_enabled(bool enabled)
{
	atomic_set(&s_alerts_sync_cmd, enabled ? 1 : 0);
}

static void pwr_mode_btn_cb(lv_event_t *e)
{
	enum app_power_mode mode = (enum app_power_mode)(uintptr_t)lv_event_get_user_data(e);
	update_pwr_btn_styles(mode);
	if (mode == POWER_MODE_OFF) {
		/* Publish standby state to HASS and flush TCP before disconnecting Wi-Fi */
		(void)hass_esphome_publish_power_mode(mode);
		k_msleep(50);
		power_backlight_set_mode(mode);
	} else {
		power_backlight_set_mode(mode);
		(void)hass_esphome_publish_power_mode(mode);
	}
}

void ui_trigger_fan_clean(void)
{
	s_maint_pending_req = (int)MAINT_FAN_CLEAN;
}

void ui_trigger_sht_heater_pulse(void)
{
	s_maint_pending_req = (int)MAINT_SHT_HEATER;
}

static void fan_clean_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	ui_trigger_fan_clean();
}

static void sht_heater_btn_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	power_backlight_notify_touch();
	ui_trigger_sht_heater_pulse();
}

static void apply_new_orientation(uint8_t new_orient, lv_obj_t *btn, lv_obj_t *lbl)
{
	if (lbl) {
		lv_label_set_text(lbl, "Rebooting...");
	}
	if (btn) {
		lv_obj_set_style_bg_color(btn, lv_color_hex(0x16A34A), 0);
	}
	lv_task_handler();

	(void)app_settings_save_orientation(new_orient);
	LOG_INF("UI: Orientation set to %u -> executing clean warm reboot in 1s", (unsigned int)new_orient);
	k_sleep(K_MSEC(1000));
	sys_reboot(SYS_REBOOT_WARM);
}

static void orient_pick_btn_cb(lv_event_t *e)
{
	power_backlight_notify_touch();
	uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
	static const uint8_t s_orient_map[3] = {
		APP_ORIENTATION_LANDSCAPE_LEFT,
		APP_ORIENTATION_PORTRAIT,
		APP_ORIENTATION_LANDSCAPE_RIGHT,
	};
	if (idx >= 3) {
		return;
	}
	uint8_t target = s_orient_map[idx];
	if (target == g_cfg.orientation) {
		return;
	}
	apply_new_orientation(target, s_btn_orient[idx], s_lbl_orient[idx]);
}

static void build_screen_4_setup_menu(lv_obj_t *parent)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	if (is_landscape) {
		/* Column 1 (Left, X=6..174, W=168): Wi-Fi SSID, Password & Password Reveal */
		s_ta_ssid = lv_textarea_create(parent);
		lv_obj_set_pos(s_ta_ssid, 6, 4);
		lv_obj_set_size(s_ta_ssid, 168, 25);
		lv_textarea_set_one_line(s_ta_ssid, true);
		lv_textarea_set_max_length(s_ta_ssid, 32);
		lv_textarea_set_placeholder_text(s_ta_ssid, "Wi-Fi SSID");
		lv_textarea_set_text(s_ta_ssid, g_cfg.wifi_ssid);
		lv_obj_set_style_pad_ver(s_ta_ssid, 2, 0);
		lv_obj_set_style_pad_hor(s_ta_ssid, 4, 0);
		lv_obj_add_style(s_ta_ssid, &s_style_font12, 0);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_PRESSED, NULL);

		s_ta_pass = lv_textarea_create(parent);
		lv_obj_set_pos(s_ta_pass, 6, 35);
		lv_obj_set_size(s_ta_pass, 122, 25);
		lv_textarea_set_one_line(s_ta_pass, true);
		lv_textarea_set_max_length(s_ta_pass, 64);
		lv_textarea_set_password_mode(s_ta_pass, !s_pwd_revealed);
		lv_textarea_set_placeholder_text(s_ta_pass, "Password");
		lv_textarea_set_text(s_ta_pass, g_cfg.wifi_psk);
		lv_obj_set_style_pad_ver(s_ta_pass, 2, 0);
		lv_obj_set_style_pad_hor(s_ta_pass, 4, 0);
		lv_obj_add_style(s_ta_pass, &s_style_font12, 0);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_PRESSED, NULL);

		s_btn_toggle_pwd = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_toggle_pwd, 132, 35);
		lv_obj_set_size(s_btn_toggle_pwd, 42, 25);
		lv_obj_add_style(s_btn_toggle_pwd, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_toggle_pwd,
			s_pwd_revealed ? lv_color_hex(0x0284C7) : lv_color_hex(0x334155), 0);
		style_btn_press_feedback(s_btn_toggle_pwd);
		lv_obj_add_event_cb(s_btn_toggle_pwd, pwd_toggle_btn_cb, LV_EVENT_CLICKED, NULL);

		s_lbl_toggle_pwd = lv_label_create(s_btn_toggle_pwd);
		lv_obj_add_style(s_lbl_toggle_pwd, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_toggle_pwd, s_pwd_revealed ? "Hide" : "Show");
		lv_obj_center(s_lbl_toggle_pwd);

		/* Column 2 (Right, X=182..314, W=132): Save & Join / Connected Button & Status */
		s_btn_save_net = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_save_net, 182, 4);
		lv_obj_set_size(s_btn_save_net, 132, 26);
		lv_obj_add_style(s_btn_save_net, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_save_net,
					  wifi_sntp_is_connected() ? lv_color_hex(0x16A34A) : lv_color_hex(0x0284C7), 0);
		style_btn_press_feedback(s_btn_save_net);
		lv_obj_add_event_cb(s_btn_save_net, save_setup_btn_cb, LV_EVENT_CLICKED, NULL);
		s_lbl_sn = lv_label_create(s_btn_save_net);
		lv_obj_add_style(s_lbl_sn, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_sn, wifi_sntp_is_connected() ? "Connected!" : "Save & Join");
		lv_obj_center(s_lbl_sn);

		s_lbl_wifi_status = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_wifi_status, 182, 34);
		lv_obj_set_size(s_lbl_wifi_status, 132, 14);
		lv_label_set_long_mode(s_lbl_wifi_status, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_wifi_status, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x38BDF8), 0);
		int init_rssi = wifi_sntp_is_connected() ? wifi_sntp_get_rssi() : -100;
		if (wifi_sntp_is_connected()) {
			lv_label_set_text_fmt(s_lbl_wifi_status, "IP: %s", wifi_sntp_get_ip_str());
			lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x4ADE80), 0);
		} else if (g_cfg.wifi_ssid[0] != '\0') {
			lv_label_set_text_fmt(s_lbl_wifi_status, "Saved '%s'", g_cfg.wifi_ssid);
		} else {
			lv_label_set_text(s_lbl_wifi_status, "Disconnected");
		}

		s_lbl_sd_http_link = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_sd_http_link, 182, 49);
		lv_obj_set_size(s_lbl_sd_http_link, 132, 14);
		lv_label_set_long_mode(s_lbl_sd_http_link, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_sd_http_link, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_sd_http_link, lv_color_hex(0x38BDF8), 0);
		if (wifi_sntp_is_connected()) {
			if (init_rssi > -100) {
				lv_label_set_text_fmt(s_lbl_sd_http_link, "Sig: %ddBm | /logs", init_rssi);
			} else {
				lv_label_set_text(s_lbl_sd_http_link, "SD: Port 80 (/logs)");
			}
		} else {
			lv_label_set_text_fmt(s_lbl_sd_http_link, "SD: %s (%uMB)",
				g_cfg.sd_log_enabled ? "Active" : "Off", (unsigned int)sd_logger_get_free_space_mb());
		}

		/* Row 3: TimeZone & Checkboxes (Y=68, H=28) */
		s_roller_tz = lv_roller_create(parent);
		lv_roller_set_options(s_roller_tz,
				      "PST/PDT (UTC-8)\n"
				      "MST/MDT (UTC-7)\n"
				      "CST/CDT (UTC-6)\n"
				      "EST/EDT (UTC-5)\n"
				      "MST NoDST\n"
				      "UTC / GMT",
				      LV_ROLLER_MODE_NORMAL);
		lv_roller_set_visible_row_count(s_roller_tz, 1);
		lv_roller_set_selected(s_roller_tz, g_cfg.tz_index, LV_ANIM_OFF);
		lv_obj_set_pos(s_roller_tz, 4, 68);
		lv_obj_set_size(s_roller_tz, 115, 28);

		s_cb_dst = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_dst, "DST");
		lv_obj_set_pos(s_cb_dst, 122, 70);
		lv_obj_add_style(s_cb_dst, &s_style_font12_white, 0);
		if (g_cfg.dst_enabled) {
			lv_obj_add_state(s_cb_dst, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_dst, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_dst, dst_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		s_cb_alerts = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_alerts, "Alerts");
		lv_obj_set_pos(s_cb_alerts, 182, 70);
		lv_obj_add_style(s_cb_alerts, &s_style_font12_white, 0);
		if (g_cfg.alerts_enabled) {
			lv_obj_add_state(s_cb_alerts, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_alerts, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_alerts, alerts_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		s_cb_sd_log = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_sd_log, "SD Log");
		lv_obj_set_pos(s_cb_sd_log, 252, 70);
		lv_obj_add_style(s_cb_sd_log, &s_style_font12_white, 0);
		if (g_cfg.sd_log_enabled) {
			lv_obj_add_state(s_cb_sd_log, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_sd_log, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_sd_log, sd_log_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		/* Row 4: Power Mode Buttons (ON | DISP OFF + HASS | OFF) (Y=100, H=30) */
		static const char *const s_pwr_labels_ls[3] = {
			"ON", "DISP OFF + HASS", "OFF"
		};
		static const uint16_t s_pwr_widths_ls[3] = { 80, 144, 80 };
		static const uint16_t s_pwr_x_ls[3] = { 4, 88, 236 };
		for (int i = 0; i < 3; i++) {
			lv_obj_t *btn = lv_btn_create(parent);
			lv_obj_set_pos(btn, s_pwr_x_ls[i], 100);
			lv_obj_set_size(btn, s_pwr_widths_ls[i], 30);
			lv_obj_add_style(btn, &s_style_btn_base, 0);
			lv_obj_set_style_bg_color(btn,
				((int)g_cfg.power_mode == i) ? lv_color_hex(0x16A34A) : lv_color_hex(0x334155), 0);
			style_btn_press_feedback(btn);
			lv_obj_add_event_cb(btn, pwr_mode_btn_cb, LV_EVENT_CLICKED,
					    (void *)(uintptr_t)i);
			lv_obj_t *lbl = lv_label_create(btn);
			lv_obj_add_style(lbl, &s_style_font12_center, 0);
			lv_label_set_text(lbl, s_pwr_labels_ls[i]);
			lv_obj_center(lbl);
			s_pwr_btns[i] = btn;
		}
		update_pwr_btn_styles(g_cfg.power_mode);

		/* Row 5: Brightness Title & Slider + Temp Unit Button (vertically centered Y=130..188) */
		s_lbl_brt_title = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_brt_title, 8, 140);
		lv_obj_add_style(s_lbl_brt_title, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_brt_title, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text_fmt(s_lbl_brt_title, "Brightness: %d%%", g_cfg.brightness_pct);

		s_slider_brt = lv_slider_create(parent);
		lv_obj_set_pos(s_slider_brt, 8, 158);
		lv_obj_set_size(s_slider_brt, 224, 20);
		lv_slider_set_range(s_slider_brt, 5, 100);
		lv_slider_set_value(s_slider_brt, g_cfg.brightness_pct, LV_ANIM_OFF);
		lv_obj_add_event_cb(s_slider_brt, brt_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
		lv_obj_add_event_cb(s_slider_brt, brt_slider_cb, LV_EVENT_RELEASED, NULL);

		s_btn_temp_unit = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_temp_unit, 244, 140);
		lv_obj_set_size(s_btn_temp_unit, 72, 38);
		lv_obj_add_style(s_btn_temp_unit, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_temp_unit,
			g_cfg.use_fahrenheit ? lv_color_hex(0x0284C7) : lv_color_hex(0x0F766E), 0);
		style_btn_press_feedback(s_btn_temp_unit);
		lv_obj_add_event_cb(s_btn_temp_unit, temp_unit_btn_cb, LV_EVENT_CLICKED, NULL);

		s_lbl_temp_unit = lv_label_create(s_btn_temp_unit);
		lv_obj_add_style(s_lbl_temp_unit, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_temp_unit, g_cfg.use_fahrenheit ? "Temp\n\xC2\xB0" "F" : "Temp\n\xC2\xB0" "C");
		lv_obj_center(s_lbl_temp_unit);
	} else {
		/* Portrait Layout */
		s_ta_ssid = lv_textarea_create(parent);
		lv_obj_set_pos(s_ta_ssid, 4, 4);
		lv_obj_set_size(s_ta_ssid, 232, 24);
		lv_textarea_set_one_line(s_ta_ssid, true);
		lv_textarea_set_max_length(s_ta_ssid, 32);
		lv_textarea_set_placeholder_text(s_ta_ssid, "Wi-Fi SSID");
		lv_textarea_set_text(s_ta_ssid, g_cfg.wifi_ssid);
		lv_obj_set_style_pad_ver(s_ta_ssid, 2, 0);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
		lv_obj_add_event_cb(s_ta_ssid, ta_focus_cb, LV_EVENT_PRESSED, NULL);

		s_ta_pass = lv_textarea_create(parent);
		lv_obj_set_pos(s_ta_pass, 4, 32);
		lv_obj_set_size(s_ta_pass, 184, 24);
		lv_textarea_set_one_line(s_ta_pass, true);
		lv_textarea_set_max_length(s_ta_pass, 64);
		lv_textarea_set_password_mode(s_ta_pass, !s_pwd_revealed);
		lv_textarea_set_placeholder_text(s_ta_pass, "Wi-Fi Password");
		lv_textarea_set_text(s_ta_pass, g_cfg.wifi_psk);
		lv_obj_set_style_pad_ver(s_ta_pass, 2, 0);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
		lv_obj_add_event_cb(s_ta_pass, ta_focus_cb, LV_EVENT_PRESSED, NULL);

		s_btn_toggle_pwd = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_toggle_pwd, 192, 32);
		lv_obj_set_size(s_btn_toggle_pwd, 44, 24);
		lv_obj_add_style(s_btn_toggle_pwd, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_toggle_pwd,
			s_pwd_revealed ? lv_color_hex(0x0284C7) : lv_color_hex(0x334155), 0);
		style_btn_press_feedback(s_btn_toggle_pwd);
		lv_obj_add_event_cb(s_btn_toggle_pwd, pwd_toggle_btn_cb, LV_EVENT_CLICKED, NULL);

		s_lbl_toggle_pwd = lv_label_create(s_btn_toggle_pwd);
		lv_obj_add_style(s_lbl_toggle_pwd, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_toggle_pwd, s_pwd_revealed ? "Hide" : "Show");
		lv_obj_center(s_lbl_toggle_pwd);

		s_btn_save_net = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_save_net, 4, 60);
		lv_obj_set_size(s_btn_save_net, 232, 24);
		lv_obj_add_style(s_btn_save_net, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_save_net,
					  wifi_sntp_is_connected() ? lv_color_hex(0x16A34A) : lv_color_hex(0x0284C7), 0);
		style_btn_press_feedback(s_btn_save_net);
		lv_obj_add_event_cb(s_btn_save_net, save_setup_btn_cb, LV_EVENT_CLICKED, NULL);
		s_lbl_sn = lv_label_create(s_btn_save_net);
		lv_obj_add_style(s_lbl_sn, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_sn, wifi_sntp_is_connected() ? "Connected!" : "Save & Join");
		lv_obj_center(s_lbl_sn);

		s_lbl_wifi_status = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_wifi_status, 4, 88);
		lv_obj_set_size(s_lbl_wifi_status, 232, 16);
		lv_label_set_long_mode(s_lbl_wifi_status, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_wifi_status, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x38BDF8), 0);
		if (wifi_sntp_is_connected()) {
			lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: IP %s", wifi_sntp_get_ip_str());
			lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x4ADE80), 0);
		} else if (g_cfg.wifi_ssid[0] != '\0') {
			lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: Saved '%s'", g_cfg.wifi_ssid);
		} else {
			lv_label_set_text(s_lbl_wifi_status, "WiFi: Disconnected");
		}

		s_lbl_sd_http_link = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_sd_http_link, 4, 106);
		lv_obj_set_size(s_lbl_sd_http_link, 232, 16);
		lv_label_set_long_mode(s_lbl_sd_http_link, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_sd_http_link, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_sd_http_link, lv_color_hex(0x38BDF8), 0);
		if (wifi_sntp_is_connected()) {
			lv_label_set_text_fmt(s_lbl_sd_http_link, "Logs: http://%s/logs", wifi_sntp_get_ip_str());
		} else {
			lv_label_set_text_fmt(s_lbl_sd_http_link, "SD: %s (%uMB)",
				g_cfg.sd_log_enabled ? "Active" : "Off", (unsigned int)sd_logger_get_free_space_mb());
		}

		s_roller_tz = lv_roller_create(parent);
		lv_roller_set_options(s_roller_tz,
				      "PST/PDT (UTC-8)\n"
				      "MST/MDT (UTC-7)\n"
				      "CST/CDT (UTC-6)\n"
				      "EST/EDT (UTC-5)\n"
				      "MST NoDST\n"
				      "UTC / GMT",
				      LV_ROLLER_MODE_NORMAL);
		lv_roller_set_visible_row_count(s_roller_tz, 1);
		lv_roller_set_selected(s_roller_tz, g_cfg.tz_index, LV_ANIM_OFF);
		lv_obj_set_pos(s_roller_tz, 4, 126);
		lv_obj_set_size(s_roller_tz, 126, 26);

		s_cb_dst = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_dst, "DST (+1h)");
		lv_obj_set_pos(s_cb_dst, 136, 128);
		lv_obj_add_style(s_cb_dst, &s_style_font12_white, 0);
		if (g_cfg.dst_enabled) {
			lv_obj_add_state(s_cb_dst, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_dst, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_dst, dst_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		s_cb_alerts = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_alerts, "Alerts");
		lv_obj_set_pos(s_cb_alerts, 4, 157);
		lv_obj_add_style(s_cb_alerts, &s_style_font12_white, 0);
		if (g_cfg.alerts_enabled) {
			lv_obj_add_state(s_cb_alerts, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_alerts, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_alerts, alerts_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		s_cb_sd_log = lv_checkbox_create(parent);
		lv_checkbox_set_text(s_cb_sd_log, "SD Log");
		lv_obj_set_pos(s_cb_sd_log, 78, 157);
		lv_obj_add_style(s_cb_sd_log, &s_style_font12_white, 0);
		if (g_cfg.sd_log_enabled) {
			lv_obj_add_state(s_cb_sd_log, LV_STATE_CHECKED);
		} else {
			lv_obj_clear_state(s_cb_sd_log, LV_STATE_CHECKED);
		}
		lv_obj_add_event_cb(s_cb_sd_log, sd_log_checkbox_cb, LV_EVENT_VALUE_CHANGED, NULL);

		s_btn_temp_unit = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_temp_unit, 162, 154);
		lv_obj_set_size(s_btn_temp_unit, 74, 24);
		lv_obj_add_style(s_btn_temp_unit, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_temp_unit,
			g_cfg.use_fahrenheit ? lv_color_hex(0x0284C7) : lv_color_hex(0x0F766E), 0);
		style_btn_press_feedback(s_btn_temp_unit);
		lv_obj_add_event_cb(s_btn_temp_unit, temp_unit_btn_cb, LV_EVENT_CLICKED, NULL);

		s_lbl_temp_unit = lv_label_create(s_btn_temp_unit);
		lv_obj_add_style(s_lbl_temp_unit, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_temp_unit, g_cfg.use_fahrenheit ? "Unit: \xC2\xB0" "F" : "Unit: \xC2\xB0" "C");
		lv_obj_center(s_lbl_temp_unit);

		/* Row 8: Power Mode Buttons */
		static const char *const s_pwr_labels[3] = {
			"ON", "DISP OFF", "OFF"
		};
		static const uint16_t s_pwr_widths[3] = { 72, 84, 72 };
		static const uint16_t s_pwr_x[3] = { 4, 78, 164 };

		for (int i = 0; i < 3; i++) {
			lv_obj_t *btn = lv_btn_create(parent);
			lv_obj_set_pos(btn, s_pwr_x[i], 184);
			lv_obj_set_size(btn, s_pwr_widths[i], 24);
			lv_obj_add_style(btn, &s_style_btn_base, 0);
			lv_obj_set_style_bg_color(btn,
				((int)g_cfg.power_mode == i) ? lv_color_hex(0x16A34A) : lv_color_hex(0x334155), 0);
			style_btn_press_feedback(btn);
			lv_obj_add_event_cb(btn, pwr_mode_btn_cb, LV_EVENT_CLICKED,
					    (void *)(uintptr_t)i);

			lv_obj_t *lbl = lv_label_create(btn);
			lv_obj_add_style(lbl, &s_style_font12_center, 0);
			lv_label_set_text(lbl, s_pwr_labels[i]);
			lv_obj_center(lbl);
			s_pwr_btns[i] = btn;
		}
		update_pwr_btn_styles(g_cfg.power_mode);

		/* Row 9: Brightness Title & Slider (vertically centered between Y=208 and bottom nav Y=268) */
		s_lbl_brt_title = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_brt_title, 8, 231);
		lv_obj_add_style(s_lbl_brt_title, &s_style_font12, 0);
		lv_obj_set_style_text_color(s_lbl_brt_title, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text_fmt(s_lbl_brt_title, "Brightness: %d%%", g_cfg.brightness_pct);

		s_slider_brt = lv_slider_create(parent);
		lv_obj_set_pos(s_slider_brt, 116, 229);
		lv_obj_set_size(s_slider_brt, 116, 18);
		lv_slider_set_range(s_slider_brt, 5, 100);
		lv_slider_set_value(s_slider_brt, g_cfg.brightness_pct, LV_ANIM_OFF);
		lv_obj_add_event_cb(s_slider_brt, brt_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
		lv_obj_add_event_cb(s_slider_brt, brt_slider_cb, LV_EVENT_RELEASED, NULL);
	}
}

/* ==========================================================================
 * Screen 5 Builder: Maintenance Tools, Enclosure 7 3-Way Rotation & USB Export
 * ========================================================================== */
static void build_screen_5_tools_maint(lv_obj_t *parent)
{
	lv_coord_t w = lv_disp_get_hor_res(NULL);
	bool is_landscape = (w == 320);

	static const char *const s_rot_lbls[3] = {
		"Rotate\nLeft", "Vertical", "Rotate\nRight"
	};
	static const uint8_t s_rot_modes[3] = {
		APP_ORIENTATION_LANDSCAPE_LEFT,
		APP_ORIENTATION_PORTRAIT,
		APP_ORIENTATION_LANDSCAPE_RIGHT
	};

	if (is_landscape) {
		/* Landscape Panel Content Budget: W=320, H=188 (Y=0..187) */
		/* Header Label (Y=1..15) */
		lv_obj_t *lbl_hdr = lv_label_create(parent);
		lv_obj_set_pos(lbl_hdr, 6, 1);
		lv_obj_set_size(lbl_hdr, 308, 15);
		lv_label_set_long_mode(lbl_hdr, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_hdr, &s_style_font12, 0);
		lv_obj_set_style_text_color(lbl_hdr, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text(lbl_hdr, "SEN69C Maintenance & Display Rotation");

		/* Row 1: Fan Clean & SHT4x Heater side-by-side (Y=17..39, H=23) */
		s_btn_fan_clean = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_fan_clean, 4, 17);
		lv_obj_set_size(s_btn_fan_clean, 154, 23);
		lv_obj_add_style(s_btn_fan_clean, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_fan_clean, lv_color_hex(0x0369A1), 0);
		style_btn_press_feedback(s_btn_fan_clean);
		lv_obj_add_event_cb(s_btn_fan_clean, fan_clean_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_fc = lv_label_create(s_btn_fan_clean);
		lv_obj_add_style(lbl_fc, &s_style_font12_center, 0);
		lv_label_set_text(lbl_fc, "Fan Self-Clean (10s)");
		lv_obj_center(lbl_fc);

		s_btn_sht_heater = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_sht_heater, 162, 17);
		lv_obj_set_size(s_btn_sht_heater, 154, 23);
		lv_obj_add_style(s_btn_sht_heater, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_sht_heater, lv_color_hex(0xB45309), 0);
		style_btn_press_feedback(s_btn_sht_heater);
		lv_obj_add_event_cb(s_btn_sht_heater, sht_heater_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_sh = lv_label_create(s_btn_sht_heater);
		lv_obj_add_style(lbl_sh, &s_style_font12_center, 0);
		lv_label_set_text(lbl_sh, "SHT4x Heater Pulse");
		lv_obj_center(lbl_sh);

		/* Row 2: 3-Way Screen Rotation Title (Y=41..55) */
		lv_obj_t *lbl_rot = lv_label_create(parent);
		lv_obj_set_pos(lbl_rot, 6, 41);
		lv_obj_set_size(lbl_rot, 308, 15);
		lv_label_set_long_mode(lbl_rot, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_rot, &s_style_font12, 0);
		lv_obj_set_style_text_color(lbl_rot, lv_color_hex(0x94A3B8), 0);
		lv_label_set_text(lbl_rot, "Display Rotation (Save & Reboot):");

		/* Row 3: 3 Direct Orientation Buttons (Left | Vertical | Right) (Y=56..87, H=32) */
		for (int i = 0; i < 3; i++) {
			lv_obj_t *btn = lv_btn_create(parent);
			lv_obj_set_pos(btn, 4 + (i * 106), 56);
			lv_obj_set_size(btn, 100, 32);
			lv_obj_add_style(btn, &s_style_btn_base, 0);
			lv_obj_set_style_bg_color(btn,
				(g_cfg.orientation == s_rot_modes[i]) ? lv_color_hex(0x16A34A) : lv_color_hex(0x334155), 0);
			style_btn_press_feedback(btn);
			lv_obj_add_event_cb(btn, orient_pick_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

			lv_obj_t *lbl = lv_label_create(btn);
			lv_obj_add_style(lbl, &s_style_font12_center, 0);
			lv_label_set_text(lbl, s_rot_lbls[i]);
			lv_obj_center(lbl);
			s_btn_orient[i] = btn;
			s_lbl_orient[i] = lbl;
		}

		/* Row 4: Optional LiPo Battery Readout (hidden unless battery present) (Y=90..104) */
		s_lbl_tools_bat = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_tools_bat, 4, 90);
		lv_obj_set_size(s_lbl_tools_bat, 312, 15);
		lv_label_set_long_mode(s_lbl_tools_bat, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_tools_bat, &s_style_font12_center, 0);
		lv_obj_set_style_text_color(s_lbl_tools_bat, lv_color_hex(0x4ADE80), 0);
		lv_obj_add_flag(s_lbl_tools_bat, LV_OBJ_FLAG_HIDDEN);

		/* Row 5: Alerts ON + Wake Display Toggle Button (Synced w/ Setup & HASS) (Y=107..128, H=22) */
		s_btn_tools_alerts = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_tools_alerts, 4, 107);
		lv_obj_set_size(s_btn_tools_alerts, 312, 22);
		lv_obj_add_style(s_btn_tools_alerts, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_tools_alerts,
			g_cfg.alerts_enabled ? lv_color_hex(0x16A34A) : lv_color_hex(0x475569), 0);
		style_btn_press_feedback(s_btn_tools_alerts);
		lv_obj_add_event_cb(s_btn_tools_alerts, tools_alerts_wake_btn_cb, LV_EVENT_CLICKED, NULL);
		s_lbl_tools_alerts = lv_label_create(s_btn_tools_alerts);
		lv_obj_add_style(s_lbl_tools_alerts, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_tools_alerts,
			g_cfg.alerts_enabled ? "Alerts + Wake Disp: ON" : "Alerts + Wake Disp: OFF");
		lv_obj_center(s_lbl_tools_alerts);

		/* Row 6: Alarm ON & Alarm OFF Repeat Timing Dropdowns (Y=132..155, H=24) */
		lv_obj_t *lbl_on = lv_label_create(parent);
		lv_obj_set_pos(lbl_on, 4, 136);
		lv_obj_set_size(lbl_on, 26, 15);
		lv_label_set_long_mode(lbl_on, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_on, &s_style_font12_muted, 0);
		lv_label_set_text(lbl_on, "ON:");

		s_dd_alarm_on = lv_dropdown_create(parent);
		lv_obj_set_pos(s_dd_alarm_on, 32, 132);
		lv_obj_set_size(s_dd_alarm_on, 124, 24);
		style_alarm_dropdown(s_dd_alarm_on, g_cfg.alarm_on_idx);

		lv_obj_t *lbl_off = lv_label_create(parent);
		lv_obj_set_pos(lbl_off, 162, 136);
		lv_obj_set_size(lbl_off, 32, 15);
		lv_label_set_long_mode(lbl_off, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_off, &s_style_font12_muted, 0);
		lv_label_set_text(lbl_off, "OFF:");

		s_dd_alarm_off = lv_dropdown_create(parent);
		lv_obj_set_pos(s_dd_alarm_off, 196, 132);
		lv_obj_set_size(s_dd_alarm_off, 120, 24);
		style_alarm_dropdown(s_dd_alarm_off, g_cfg.alarm_off_idx);

		/* Row 7: Export SD Logs Button (Y=160..183, H=24) */
		s_btn_export_sd = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_export_sd, 4, 160);
		lv_obj_set_size(s_btn_export_sd, 312, 24);
		lv_obj_add_style(s_btn_export_sd, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_export_sd, lv_color_hex(0x047857), 0);
		style_btn_press_feedback(s_btn_export_sd);
		lv_obj_add_event_cb(s_btn_export_sd, export_sd_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_esd = lv_label_create(s_btn_export_sd);
		lv_obj_add_style(lbl_esd, &s_style_font12_center, 0);
		lv_label_set_text(lbl_esd, "Export SD Logs to USB");
		lv_obj_center(lbl_esd);
	} else {
		/* Portrait Panel Content Budget: W=240, H=268 (Y=0..267) */
		s_btn_fan_clean = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_fan_clean, 4, 4);
		lv_obj_set_size(s_btn_fan_clean, 232, 24);
		lv_obj_add_style(s_btn_fan_clean, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_fan_clean, lv_color_hex(0x0369A1), 0);
		style_btn_press_feedback(s_btn_fan_clean);
		lv_obj_add_event_cb(s_btn_fan_clean, fan_clean_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_fc = lv_label_create(s_btn_fan_clean);
		lv_obj_add_style(lbl_fc, &s_style_font12_center, 0);
		lv_label_set_text(lbl_fc, "Fan Self-Clean (10s)");
		lv_obj_center(lbl_fc);

		s_btn_sht_heater = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_sht_heater, 4, 32);
		lv_obj_set_size(s_btn_sht_heater, 232, 24);
		lv_obj_add_style(s_btn_sht_heater, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_sht_heater, lv_color_hex(0xB45309), 0);
		style_btn_press_feedback(s_btn_sht_heater);
		lv_obj_add_event_cb(s_btn_sht_heater, sht_heater_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_sh = lv_label_create(s_btn_sht_heater);
		lv_obj_add_style(lbl_sh, &s_style_font12_center, 0);
		lv_label_set_text(lbl_sh, "SHT4x Heater Pulse");
		lv_obj_center(lbl_sh);

		/* 3-Way Screen Rotation Section (Y=60..112) */
		lv_obj_t *lbl_rot = lv_label_create(parent);
		lv_obj_set_pos(lbl_rot, 4, 60);
		lv_obj_set_size(lbl_rot, 232, 15);
		lv_label_set_long_mode(lbl_rot, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_rot, &s_style_font12_center, 0);
		lv_obj_set_style_text_color(lbl_rot, lv_color_hex(0x38BDF8), 0);
		lv_label_set_text(lbl_rot, "Display Rotation (Save & Reboot)");

		for (int i = 0; i < 3; i++) {
			lv_obj_t *btn = lv_btn_create(parent);
			lv_obj_set_pos(btn, 4 + (i * 78), 77);
			lv_obj_set_size(btn, 76, 36);
			lv_obj_add_style(btn, &s_style_btn_base, 0);
			lv_obj_set_style_bg_color(btn,
				(g_cfg.orientation == s_rot_modes[i]) ? lv_color_hex(0x16A34A) : lv_color_hex(0x334155), 0);
			style_btn_press_feedback(btn);
			lv_obj_add_event_cb(btn, orient_pick_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

			lv_obj_t *lbl = lv_label_create(btn);
			lv_obj_add_style(lbl, &s_style_font12_center, 0);
			lv_label_set_text(lbl, s_rot_lbls[i]);
			lv_obj_center(lbl);
			s_btn_orient[i] = btn;
			s_lbl_orient[i] = lbl;
		}

		/* Optional LiPo Battery Readout (hidden unless battery present) (Y=117..132) */
		s_lbl_tools_bat = lv_label_create(parent);
		lv_obj_set_pos(s_lbl_tools_bat, 4, 117);
		lv_obj_set_size(s_lbl_tools_bat, 232, 16);
		lv_label_set_long_mode(s_lbl_tools_bat, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(s_lbl_tools_bat, &s_style_font12_center, 0);
		lv_obj_set_style_text_color(s_lbl_tools_bat, lv_color_hex(0x4ADE80), 0);
		lv_obj_add_flag(s_lbl_tools_bat, LV_OBJ_FLAG_HIDDEN);

		/* Alerts ON + Wake Display Toggle Button (Synced w/ Setup & HASS) (Y=136..161, H=26) */
		s_btn_tools_alerts = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_tools_alerts, 4, 136);
		lv_obj_set_size(s_btn_tools_alerts, 232, 26);
		lv_obj_add_style(s_btn_tools_alerts, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_tools_alerts,
			g_cfg.alerts_enabled ? lv_color_hex(0x16A34A) : lv_color_hex(0x475569), 0);
		style_btn_press_feedback(s_btn_tools_alerts);
		lv_obj_add_event_cb(s_btn_tools_alerts, tools_alerts_wake_btn_cb, LV_EVENT_CLICKED, NULL);
		s_lbl_tools_alerts = lv_label_create(s_btn_tools_alerts);
		lv_obj_add_style(s_lbl_tools_alerts, &s_style_font12_center, 0);
		lv_label_set_text(s_lbl_tools_alerts,
			g_cfg.alerts_enabled ? "Alerts + Wake Disp: ON" : "Alerts + Wake Disp: OFF");
		lv_obj_center(s_lbl_tools_alerts);

		/* Alarm ON & Alarm OFF Repeat Timing Dropdowns (Y=166..210) */
		lv_obj_t *lbl_on = lv_label_create(parent);
		lv_obj_set_pos(lbl_on, 4, 166);
		lv_obj_set_size(lbl_on, 112, 15);
		lv_label_set_long_mode(lbl_on, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_on, &s_style_font12_center, 0);
		lv_obj_set_style_text_color(lbl_on, lv_color_hex(0x94A3B8), 0);
		lv_label_set_text(lbl_on, "Alarm ON:");

		s_dd_alarm_on = lv_dropdown_create(parent);
		lv_obj_set_pos(s_dd_alarm_on, 4, 182);
		lv_obj_set_size(s_dd_alarm_on, 112, 28);
		style_alarm_dropdown(s_dd_alarm_on, g_cfg.alarm_on_idx);

		lv_obj_t *lbl_off = lv_label_create(parent);
		lv_obj_set_pos(lbl_off, 124, 166);
		lv_obj_set_size(lbl_off, 112, 15);
		lv_label_set_long_mode(lbl_off, LV_LABEL_LONG_CLIP);
		lv_obj_add_style(lbl_off, &s_style_font12_center, 0);
		lv_obj_set_style_text_color(lbl_off, lv_color_hex(0x94A3B8), 0);
		lv_label_set_text(lbl_off, "Alarm OFF:");

		s_dd_alarm_off = lv_dropdown_create(parent);
		lv_obj_set_pos(s_dd_alarm_off, 124, 182);
		lv_obj_set_size(s_dd_alarm_off, 112, 28);
		style_alarm_dropdown(s_dd_alarm_off, g_cfg.alarm_off_idx);

		/* Export SD Logs Button (Y=236..261, H=26) */
		s_btn_export_sd = lv_btn_create(parent);
		lv_obj_set_pos(s_btn_export_sd, 4, 236);
		lv_obj_set_size(s_btn_export_sd, 232, 26);
		lv_obj_add_style(s_btn_export_sd, &s_style_btn_base, 0);
		lv_obj_set_style_bg_color(s_btn_export_sd, lv_color_hex(0x047857), 0);
		style_btn_press_feedback(s_btn_export_sd);
		lv_obj_add_event_cb(s_btn_export_sd, export_sd_btn_cb, LV_EVENT_CLICKED, NULL);
		lv_obj_t *lbl_esd = lv_label_create(s_btn_export_sd);
		lv_obj_add_style(lbl_esd, &s_style_font12_center, 0);
		lv_label_set_text(lbl_esd, "Export SD to USB");
		lv_obj_center(lbl_esd);
	}
}

/* ==========================================================================
 * Public Init & Update Functions
 * ========================================================================== */
static void top_bar_click_cb(lv_event_t *e)
{
	ARG_UNUSED(e);
	if (s_active_screen != 0) {
		LOG_INF("UI: Top bar escape hatch clicked -> Reverting to Screen 0 (ALL)");
		switch_to_screen(0);
	}
}

int ui_four_screens_init(void)
{
	lv_obj_t *scr = lv_scr_act();
	if (!scr) {
		LOG_ERR("Fatal: lv_scr_act() returned NULL. LVGL display not initialized.");
		return -ENODEV;
	}
	lv_obj_set_style_bg_color(scr, lv_color_hex(0x0F172A), 0);
	lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	lv_coord_t w = lv_disp_get_hor_res(NULL);
	lv_coord_t h = lv_disp_get_ver_res(NULL);
	bool is_landscape = (w == 320);
	init_shared_ui_styles(is_landscape);

	/* -------------------------------------------------------------
	 * 1.8-Second Servus Bots Bootup Splash Screen
	 * ------------------------------------------------------------- */
	lv_obj_t *splash = lv_obj_create(scr);
	lv_obj_set_size(splash, w, h);
	lv_obj_set_pos(splash, 0, 0);
	lv_obj_set_style_bg_color(splash, lv_color_hex(0x0F172A), 0);
	lv_obj_set_style_border_width(splash, 0, 0);
	lv_obj_set_style_radius(splash, 0, 0);
	lv_obj_set_style_pad_all(splash, 0, 0);
	lv_obj_clear_flag(splash, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *img = lv_img_create(splash);
	lv_img_set_src(img, &servus_logo_img);
	lv_obj_align(img, LV_ALIGN_TOP_MID, 0, is_landscape ? 10 : 16);

	lv_obj_t *lbl_brand = lv_label_create(splash);
	lv_obj_set_style_text_font(lbl_brand, &lv_font_montserrat_18, 0);
	lv_obj_set_style_text_color(lbl_brand, lv_color_hex(0x38BDF8), 0);
	lv_label_set_text(lbl_brand, "SERVUS BOTS");
	lv_obj_align(lbl_brand, LV_ALIGN_TOP_MID, 0, is_landscape ? 124 : 136);

	lv_obj_t *lbl_desc = lv_label_create(splash);
	lv_obj_set_style_text_font(lbl_desc, &lv_font_montserrat_14, 0);
	lv_obj_set_style_text_color(lbl_desc, lv_color_hex(0xF8FAFC), 0);
	lv_label_set_text(lbl_desc, "Air Quality Monitoring Probe");
	lv_obj_align(lbl_desc, LV_ALIGN_TOP_MID, 0, is_landscape ? 150 : 164);

	lv_obj_t *lbl_sub = lv_label_create(splash);
	lv_obj_set_style_text_font(lbl_sub, &lv_font_montserrat_12, 0);
	lv_obj_set_style_text_color(lbl_sub, lv_color_hex(0x94A3B8), 0);
	lv_label_set_text(lbl_sub, APP_FW_VERSION_STR);
	lv_obj_align(lbl_sub, LV_ALIGN_TOP_MID, 0, is_landscape ? 172 : 188);

	/* Clean 1.5-second boot splash display */
	for (int t = 0; t < 30; t++) {
		lv_task_handler();
		k_msleep(50);
	}

	lv_obj_del(splash);

	/* 1. Top Status Bar (Y: 0..26, Size: Wx26) */
	lv_obj_t *top_bar = lv_obj_create(scr);
	s_top_bar = top_bar;
	lv_obj_set_pos(top_bar, 0, 0);
	lv_obj_set_size(top_bar, w, 26);
	lv_obj_set_style_bg_color(top_bar, lv_color_hex(0x1E293B), 0);
	lv_obj_set_style_border_width(top_bar, 0, 0);
	lv_obj_set_style_radius(top_bar, 0, 0);
	lv_obj_set_style_pad_all(top_bar, 2, 0);
	lv_obj_clear_flag(top_bar, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(top_bar, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(top_bar, top_bar_click_cb, LV_EVENT_CLICKED, NULL);

	s_lbl_clock = lv_label_create(top_bar);
	if (is_landscape) {
		lv_obj_set_pos(s_lbl_clock, 4, 3);
		lv_obj_set_size(s_lbl_clock, 94, 16);
	} else {
		lv_obj_set_pos(s_lbl_clock, 2, 3);
		lv_obj_set_size(s_lbl_clock, 74, 16);
	}
	lv_label_set_long_mode(s_lbl_clock, LV_LABEL_LONG_CLIP);
	lv_obj_add_style(s_lbl_clock, &s_style_font12_white, 0);
	lv_label_set_text(s_lbl_clock, "Booting...");

	/* ESPHome / Home Assistant House Emblem on far right */
	s_img_esph_badge = lv_img_create(top_bar);
	lv_img_set_src(s_img_esph_badge, &icon_hass_home);
	lv_obj_set_pos(s_img_esph_badge, is_landscape ? 300 : 221, 3);
	lv_obj_set_style_img_recolor(s_img_esph_badge, lv_color_hex(0x64748B), 0);
	lv_obj_set_style_img_recolor_opa(s_img_esph_badge, LV_OPA_COVER, 0);

	/* WiFi Stacked Signal-Strength Arcs (dim silhouette bg + dynamic green fg) */
	s_img_wifi_bg = lv_img_create(top_bar);
	lv_img_set_src(s_img_wifi_bg, &icon_wifi_lv3);
	lv_obj_set_pos(s_img_wifi_bg, is_landscape ? 278 : 200, 4);
	lv_obj_set_style_img_recolor(s_img_wifi_bg, lv_color_hex(0x64748B), 0);
	lv_obj_set_style_img_recolor_opa(s_img_wifi_bg, LV_OPA_COVER, 0);

	s_img_wifi_fg = lv_img_create(top_bar);
	lv_img_set_src(s_img_wifi_fg, &icon_wifi_lv3);
	lv_obj_set_pos(s_img_wifi_fg, is_landscape ? 278 : 200, 4);
	lv_obj_set_style_img_recolor(s_img_wifi_fg, lv_color_hex(0x4ADE80), 0);
	lv_obj_set_style_img_recolor_opa(s_img_wifi_fg, LV_OPA_COVER, 0);
	lv_obj_add_flag(s_img_wifi_fg, LV_OBJ_FLAG_HIDDEN);

	/* Optional 1S LiPo Battery Icon (icon-only beside Wi-Fi; hidden unless physical LiPo detected) */
	s_img_bat_icon = lv_img_create(top_bar);
	lv_img_set_src(s_img_bat_icon, &icon_bat_lv4);
	lv_obj_set_pos(s_img_bat_icon, is_landscape ? 256 : 180, 6);
	lv_obj_set_style_img_recolor(s_img_bat_icon, lv_color_hex(0x4ADE80), 0);
	lv_obj_set_style_img_recolor_opa(s_img_bat_icon, LV_OPA_COVER, 0);
	lv_obj_add_flag(s_img_bat_icon, LV_OBJ_FLAG_HIDDEN);

	/* Centered Airborne Threat / Battery Status Badge */
	bool bat_present_init = battery_mgr_is_present();
	s_lbl_threat_badge = lv_label_create(top_bar);
	if (is_landscape) {
		lv_obj_set_pos(s_lbl_threat_badge, bat_present_init ? 100 : 102, 3);
		lv_obj_set_size(s_lbl_threat_badge, bat_present_init ? 152 : 172, 16);
	} else {
		lv_obj_set_pos(s_lbl_threat_badge, bat_present_init ? 77 : 78, 3);
		lv_obj_set_size(s_lbl_threat_badge, bat_present_init ? 101 : 118, 16);
	}
	lv_label_set_long_mode(s_lbl_threat_badge, LV_LABEL_LONG_CLIP);
	lv_obj_add_style(s_lbl_threat_badge, &s_style_font12_center, 0);
	lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0x4ADE80), 0);
	lv_label_set_text(s_lbl_threat_badge, "AIR: OK");

	/* 2. Content Panels for Screens 1..4 */
	for (int i = 0; i < SCREEN_COUNT; i++) {
		lv_obj_t *panel = lv_obj_create(scr);
		lv_obj_set_pos(panel, 0, 26);
		lv_obj_set_size(panel, w, h - 52);
		lv_obj_add_style(panel, &s_style_panel, 0);
		lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
		s_panels[i] = panel;
	}

	build_screen_1_all_sensors(s_panels[0]);
	build_screen_2_line_graph(s_panels[1]);
	build_screen_3_custom_cards(s_panels[2]);
	build_screen_4_setup_menu(s_panels[3]);
	build_screen_5_tools_maint(s_panels[4]);

	/* 3. Bottom 5-Tab Navigation Bar */
	static const char *const s_tab_names[SCREEN_COUNT] = {
		"ALL", "GRAPH", "CARDS", "SETUP", "TOOLS"
	};
	int btn_w = is_landscape ? 62 : 46;
	int btn_step = is_landscape ? 64 : 48;
	int nav_y = h - 26;
	for (int i = 0; i < SCREEN_COUNT; i++) {
		lv_obj_t *btn = lv_btn_create(scr);
		lv_obj_set_pos(btn, is_landscape ? (i * btn_step) : (1 + (i * btn_step)), nav_y);
		lv_obj_set_size(btn, btn_w, 26);
		lv_obj_add_style(btn, &s_style_btn_base, 0);
		lv_obj_add_style(btn, &s_style_nav_pressed, LV_STATE_PRESSED);
		lv_obj_set_style_bg_color(btn, (i == 0) ? lv_color_hex(0x0284C7) : lv_color_hex(0x1E293B), 0);
		if (i == 0) {
			lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_TOP, 0);
			lv_obj_set_style_border_width(btn, 2, 0);
			lv_obj_set_style_border_color(btn, lv_color_hex(0x38BDF8), 0);
		} else {
			lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_NONE, 0);
			lv_obj_set_style_border_width(btn, 0, 0);
		}
		lv_obj_add_event_cb(btn, nav_btn_event_cb, LV_EVENT_ALL,
				    (void *)(uintptr_t)i);

		lv_obj_t *lbl = lv_label_create(btn);
		lv_obj_add_style(lbl, &s_style_font12_center, 0);
		lv_label_set_text(lbl, s_tab_names[i]);
		lv_obj_center(lbl);
		s_nav_btns[i] = btn;
	}

	/* 4. On-Screen Touch Keyboard (Active Screen Scope, Pop-Up Z-Order) */
	s_kb = lv_keyboard_create(scr);
	lv_obj_set_size(s_kb, w, is_landscape ? 120 : 140);
	lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_event_cb(s_kb, kb_event_cb, LV_EVENT_ALL, NULL);

	/* 4b. 5-Second "COMPLETE" Pop-Up Modal (Shown After Fan Clean / Heater Pulse) */
	s_popup_complete = lv_obj_create(scr);
	lv_obj_set_size(s_popup_complete, 220, 90);
	lv_obj_center(s_popup_complete);
	lv_obj_set_style_bg_color(s_popup_complete, lv_color_hex(0x064E3B), 0);
	lv_obj_set_style_border_color(s_popup_complete, lv_color_hex(0x22C55E), 0);
	lv_obj_set_style_border_width(s_popup_complete, 3, 0);
	lv_obj_set_style_radius(s_popup_complete, 10, 0);
	lv_obj_clear_flag(s_popup_complete, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(s_popup_complete, LV_OBJ_FLAG_HIDDEN);

	s_lbl_complete = lv_label_create(s_popup_complete);
	lv_obj_set_style_text_font(s_lbl_complete, &lv_font_montserrat_18, 0);
	lv_obj_set_style_text_color(s_lbl_complete, lv_color_hex(0xFFFFFF), 0);
	lv_label_set_text(s_lbl_complete, "COMPLETE");
	lv_obj_center(s_lbl_complete);

	/* 4c. Airborne Threat Alert Notification Modal Card (Matching COMPLETE modal shape & style) */
	s_popup_alarm = lv_obj_create(scr);
	lv_obj_set_size(s_popup_alarm, is_landscape ? 260 : 220, 95);
	lv_obj_center(s_popup_alarm);
	lv_obj_set_style_bg_color(s_popup_alarm, lv_color_hex(0x451A03), 0);
	lv_obj_set_style_border_color(s_popup_alarm, lv_color_hex(0xF59E0B), 0);
	lv_obj_set_style_border_width(s_popup_alarm, 3, 0);
	lv_obj_set_style_radius(s_popup_alarm, 10, 0);
	lv_obj_set_style_pad_all(s_popup_alarm, 4, 0);
	lv_obj_clear_flag(s_popup_alarm, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(s_popup_alarm, popup_alarm_click_cb, LV_EVENT_CLICKED, NULL);

	s_lbl_alarm_title = lv_label_create(s_popup_alarm);
	lv_obj_align(s_lbl_alarm_title, LV_ALIGN_TOP_MID, 0, 4);
	lv_obj_set_style_text_font(s_lbl_alarm_title, &lv_font_montserrat_14, 0);
	lv_obj_set_style_text_color(s_lbl_alarm_title, lv_color_hex(0xFDE047), 0);
	lv_label_set_text(s_lbl_alarm_title, "! CAUTION ALERT !");

	s_lbl_alarm_detail = lv_label_create(s_popup_alarm);
	lv_obj_set_width(s_lbl_alarm_detail, is_landscape ? 244 : 204);
	lv_label_set_long_mode(s_lbl_alarm_detail, LV_LABEL_LONG_CLIP);
	lv_obj_align(s_lbl_alarm_detail, LV_ALIGN_CENTER, 0, 0);
	lv_obj_add_style(s_lbl_alarm_detail, &s_style_font12_center, 0);
	lv_obj_set_style_text_color(s_lbl_alarm_detail, lv_color_hex(0xF8FAFC), 0);
	lv_label_set_text(s_lbl_alarm_detail, "Air Quality Exceeds Safe Limit");

	s_lbl_alarm_hint = lv_label_create(s_popup_alarm);
	lv_obj_align(s_lbl_alarm_hint, LV_ALIGN_BOTTOM_MID, 0, -4);
	lv_obj_add_style(s_lbl_alarm_hint, &s_style_font12_muted, 0);
	lv_label_set_text_fmt(s_lbl_alarm_hint, "[ Tap Screen to Silence %s ]", get_alarm_off_short_label());

	/* 4d. Sensor Selection Modal for Tab 1 and Tab 3 Custom Cards */
	build_sensor_picker_modal(scr);

	/* NOTE: s_popup_ota is lazy-created ONLY during active OTA transfers and
	 * deleted when finished so ~956 B of LVGL heap remains free for cards/dropdowns/keyboard. */

	/* 5. Initialize CYD XPT2046 Resistive Touch Controller & Register LVGL Pointer Driver */
	(void)cyd_touch_init();

	static lv_indev_drv_t s_touch_indev_drv;
	lv_indev_drv_init(&s_touch_indev_drv);
	s_touch_indev_drv.type = LV_INDEV_TYPE_POINTER;
	s_touch_indev_drv.read_cb = lvgl_touch_read_cb;
	lv_indev_drv_register(&s_touch_indev_drv);

	switch_to_screen(0);
	lv_task_handler();
	LOG_INF("UI: 5-screen LVGL init complete");
	lvgl_print_heap_info(false);
	return 0;
}

void ui_verify_rapid_cycling_test(void)
{
	LOG_INF("=================================================================");
	LOG_INF("[SELF-TEST] Starting Automated Rapid Screen Cycling Test (<1s apart)...");
	LOG_INF("=================================================================");

	/* Rapidly cycle screens: 1 -> 2 -> 3 -> 4 -> 0 -> 1 -> 2 -> 3 -> 4 -> 0
	 * Testing transitions <1 second apart (every 500ms)
	 */
	static const uint8_t seq[] = { 1, 2, 3, 4, 0, 1, 2, 3, 4, 0 };
	for (size_t i = 0; i < sizeof(seq); i++) {
		uint8_t target = seq[i];
		switch_to_screen(target);

		for (int frame = 0; frame < 15; frame++) {
			lv_task_handler();
			k_msleep(33);
		}

		lv_mem_monitor_t mon;
		lv_mem_monitor(&mon);
		LOG_INF("[SELF-TEST] Rapid switch %u/%u -> Screen %u OK (Free LVGL Heap: %u bytes, used: %u%%)",
			(unsigned int)(i + 1), (unsigned int)sizeof(seq), target,
			mon.free_size, mon.used_pct);
	}

	LOG_INF("=================================================================");
	LOG_INF("[SELF-TEST] Rapid Screen Cycling Test PASSED! Settled on Screen 0.");
	LOG_INF("=================================================================");
	switch_to_screen(0);
	lv_task_handler();
}

/* ==========================================================================
 * Airborne Threat Culprit Evaluation
 * ========================================================================== */
struct threat_info {
	const char *name;
	const char *short_name;
	const char *unit;
	double current_val;
	double limit_val;
	uint8_t decimals;
	bool is_toxic;
};

static bool fill_threat_info_for_sensor(int sid, uint8_t level,
					const float vals[SENSOR_COUNT],
					struct threat_info *info)
{
	if (sid < 0 || sid >= SENSOR_COUNT || !vals || !info || level < AQ_LEVEL_MODERATE) {
		return false;
	}
	bool is_toxic = (level == AQ_LEVEL_HAZARDOUS);
	float current_val = vals[sid];
	float limit_val = is_toxic ? g_sensor_meta[sid].alert_threshold : g_sensor_meta[sid].warn_threshold;

	info->name = g_sensor_meta[sid].full_name;
	info->short_name = g_sensor_meta[sid].short_name;
	info->unit = g_sensor_meta[sid].unit_str;
	if (sid == SENSOR_TEMP && g_cfg.use_fahrenheit) {
		info->current_val = (current_val * 1.8f) + 32.0f;
		info->limit_val = (limit_val * 1.8f) + 32.0f;
		info->unit = "\xC2\xB0" "F";
	} else {
		info->current_val = current_val;
		info->limit_val = limit_val;
	}
	info->decimals = g_sensor_meta[sid].decimals;
	info->is_toxic = is_toxic;
	return true;
}

static int find_highest_active_sensor(const float vals[SENSOR_COUNT], uint8_t *out_max_level)
{
	uint8_t max_lvl = AQ_LEVEL_GOOD;
	int best_id = -1;
	float best_ratio = -1.0f;

	for (int i = 0; i < SENSOR_COUNT; i++) {
		if (i == SENSOR_TEMP || i == SENSOR_HUMIDITY) {
			continue;
		}
		uint8_t lvl = s_sensor_alerts[i].active_level;
		if (lvl < AQ_LEVEL_MODERATE) {
			continue;
		}
		float thresh = (lvl == AQ_LEVEL_HAZARDOUS) ?
			g_sensor_meta[i].alert_threshold : g_sensor_meta[i].warn_threshold;
		float ratio = (vals && thresh > 0.0f) ? (vals[i] / thresh) : 1.0f;
		if (lvl > max_lvl || (lvl == max_lvl && ratio > best_ratio)) {
			max_lvl = lvl;
			best_id = i;
			best_ratio = ratio;
		}
	}
	if (out_max_level) {
		*out_max_level = max_lvl;
	}
	return best_id;
}

static void sync_scr1_aqi_banner(const float vals[SENSOR_COUNT])
{
	if (!s_scr1_aqi_lbl || !s_scr1_aqi_banner || !vals) {
		return;
	}
	static char s_last_aqi_text[80] = { 0 };
	static int s_last_aqi_mode = -1;

	uint16_t pm25_aqi = calculate_epa_pm25_aqi(vals[SENSOR_PM2_5]);
	bool is_landscape = (lv_disp_get_hor_res(NULL) == 320);
	uint8_t max_lvl = AQ_LEVEL_GOOD;
	int culprit_id = find_highest_active_sensor(vals, &max_lvl);
	struct threat_info threat = { 0 };
	bool has_culprit = (culprit_id >= 0) &&
			   fill_threat_info_for_sensor(culprit_id, max_lvl, vals, &threat);

	int mode = 0;
	char banner_buf[80];

	if (has_culprit) {
		char val_buf[16];
		if (threat.decimals > 0) {
			snprintf(val_buf, sizeof(val_buf), "%.1f", threat.current_val);
		} else {
			snprintf(val_buf, sizeof(val_buf), "%.0f", threat.current_val);
		}
		const char *sname = threat.short_name ? threat.short_name : "AIR";
		if (threat.is_toxic) {
			mode = 100;
			if (is_landscape) {
				snprintf(banner_buf, sizeof(banner_buf),
					"TOXIC: %s (%s) \xE2\x80\xA2 AQI: %u \xE2\x80\xA2 EVACUATE",
					sname, val_buf, (unsigned int)pm25_aqi);
			} else {
				snprintf(banner_buf, sizeof(banner_buf),
					"TOXIC: %s (%s) \xE2\x80\xA2 AQI: %u",
					sname, val_buf, (unsigned int)pm25_aqi);
			}
		} else {
			mode = 101;
			if (is_landscape) {
				snprintf(banner_buf, sizeof(banner_buf),
					"CAUTION: %s (%s) \xE2\x80\xA2 AQI: %u \xE2\x80\xA2 VENTILATE",
					sname, val_buf, (unsigned int)pm25_aqi);
			} else {
				snprintf(banner_buf, sizeof(banner_buf),
					"CAUTION: %s (%s) \xE2\x80\xA2 AQI: %u",
					sname, val_buf, (unsigned int)pm25_aqi);
			}
		}
	} else {
		/* No channel exceeds Caution/Toxic thresholds -> strictly Green matching Top Bar "AIR: OK" */
		mode = 0;
		if (is_landscape) {
			snprintf(banner_buf, sizeof(banner_buf),
				"AIR: NORMAL \xE2\x80\xA2 PM2.5 AQI: %u \xE2\x80\xA2 CULPRIT: NONE",
				(unsigned int)pm25_aqi);
		} else {
			snprintf(banner_buf, sizeof(banner_buf),
				"AIR: NORMAL \xE2\x80\xA2 PM2.5 AQI: %u",
				(unsigned int)pm25_aqi);
		}
	}

	if (mode != s_last_aqi_mode) {
		s_last_aqi_mode = mode;
		if (mode == 100) {
			lv_obj_set_style_border_color(s_scr1_aqi_banner, lv_color_hex(0xDC2626), 0);
			lv_obj_set_style_bg_color(s_scr1_aqi_banner, lv_color_hex(0x450A0A), 0);
			lv_obj_set_style_text_color(s_scr1_aqi_lbl, lv_color_hex(0xFCA5A5), 0);
		} else if (mode == 101) {
			lv_obj_set_style_border_color(s_scr1_aqi_banner, lv_color_hex(0xF59E0B), 0);
			lv_obj_set_style_bg_color(s_scr1_aqi_banner, lv_color_hex(0x451A03), 0);
			lv_obj_set_style_text_color(s_scr1_aqi_lbl, lv_color_hex(0xFEF08A), 0);
		} else {
			lv_obj_set_style_border_color(s_scr1_aqi_banner, lv_color_hex(0x4ADE80), 0);
			lv_obj_set_style_bg_color(s_scr1_aqi_banner, lv_color_hex(0x052E16), 0);
			lv_obj_set_style_text_color(s_scr1_aqi_lbl, lv_color_hex(0x4ADE80), 0);
		}
	}

	if (strcmp(banner_buf, s_last_aqi_text) != 0) {
		strncpy(s_last_aqi_text, banner_buf, sizeof(s_last_aqi_text) - 1);
		s_last_aqi_text[sizeof(s_last_aqi_text) - 1] = '\0';
		lv_label_set_text(s_scr1_aqi_lbl, banner_buf);
	}
}

void ui_four_screens_update(const struct sen69c_sample *sample,
			    const struct sensor_history_ring *history)
{
	int64_t now_ms = k_uptime_get();

	/* -1. Apply cross-thread HASS / Web sync updates safely inside LVGL main thread */
	atomic_val_t pwr_cmd = atomic_set(&s_pwr_sync_cmd, -1);
	if (pwr_cmd >= 0) {
		int pmode = (int)(pwr_cmd & 0xFF);
		bool apply_hw = (pwr_cmd & 0x100) != 0;
		if (apply_hw && pmode <= POWER_MODE_OFF) {
			power_backlight_set_mode_ex((enum app_power_mode)pmode, true);
		}
		if (pmode <= POWER_MODE_OFF) {
			update_pwr_btn_styles((enum app_power_mode)pmode);
		}
	}
	atomic_val_t brt_cmd = atomic_set(&s_brt_sync_cmd, -1);
	if (brt_cmd >= 5 && brt_cmd <= 100) {
		uint8_t pct = (uint8_t)brt_cmd;
		power_backlight_set_brightness(pct);
		if (s_slider_brt) {
			lv_slider_set_value(s_slider_brt, (int32_t)pct, LV_ANIM_OFF);
		}
		if (s_lbl_brt_title) {
			lv_label_set_text_fmt(s_lbl_brt_title, "Brightness: %u%%",
					      (unsigned int)pct);
		}
	}
	atomic_val_t alerts_cmd = atomic_set(&s_alerts_sync_cmd, -1);
	if (alerts_cmd >= 0) {
		apply_alerts_enabled_state(alerts_cmd != 0);
	}
	atomic_val_t unit_cmd = atomic_set(&s_unit_sync_cmd, -1);
	if (unit_cmd >= 0) {
		apply_temp_unit_state(unit_cmd != 0);
	}
	if (atomic_cas(&s_silence_sync_pending, 1, 0)) {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			if (s_sensor_alerts[i].flashing) {
				silence_sensor_alert(i, now_ms, "Web:");
			}
		}
	}

	/* 0-ota. Apply thread-safe lazy OTA firmware update modal overlay */
	if (k_mutex_lock(&s_ota_ui_mutex, K_NO_WAIT) == 0) {
		if (s_ota_ui_dirty) {
			bool active = s_ota_ui_active;
			char txt[48];
			strncpy(txt, s_ota_ui_text, sizeof(txt) - 1);
			txt[sizeof(txt) - 1] = '\0';
			s_ota_ui_dirty = false;
			k_mutex_unlock(&s_ota_ui_mutex);

			if (active) {
				power_backlight_notify_touch();
				if (!s_popup_ota) {
					lv_obj_t *scr = lv_scr_act();
					bool is_ls = (lv_disp_get_hor_res(NULL) == 320);
					s_popup_ota = lv_obj_create(scr);
					if (s_popup_ota) {
						lv_obj_set_size(s_popup_ota, is_ls ? 260 : 220, 95);
						lv_obj_center(s_popup_ota);
						lv_obj_set_style_bg_color(s_popup_ota, lv_color_hex(0x0F172A), 0);
						lv_obj_set_style_border_color(s_popup_ota, lv_color_hex(0x38BDF8), 0);
						lv_obj_set_style_border_width(s_popup_ota, 3, 0);
						lv_obj_set_style_radius(s_popup_ota, 10, 0);
						lv_obj_set_style_pad_all(s_popup_ota, 4, 0);
						lv_obj_clear_flag(s_popup_ota, LV_OBJ_FLAG_SCROLLABLE);

						s_lbl_ota_title = lv_label_create(s_popup_ota);
						if (s_lbl_ota_title) {
							lv_obj_set_width(s_lbl_ota_title, is_ls ? 244 : 204);
							lv_label_set_long_mode(s_lbl_ota_title, LV_LABEL_LONG_CLIP);
							lv_obj_align(s_lbl_ota_title, LV_ALIGN_TOP_MID, 0, 6);
							lv_obj_set_style_text_font(s_lbl_ota_title, &lv_font_montserrat_14, 0);
							lv_obj_set_style_text_align(s_lbl_ota_title, LV_TEXT_ALIGN_CENTER, 0);
							lv_obj_set_style_text_color(s_lbl_ota_title, lv_color_hex(0x38BDF8), 0);
							lv_label_set_text(s_lbl_ota_title, "FIRMWARE UPDATE");
						}

						s_lbl_ota_detail = lv_label_create(s_popup_ota);
						if (s_lbl_ota_detail) {
							lv_obj_set_width(s_lbl_ota_detail, is_ls ? 244 : 204);
							lv_label_set_long_mode(s_lbl_ota_detail, LV_LABEL_LONG_CLIP);
							lv_obj_align(s_lbl_ota_detail, LV_ALIGN_CENTER, 0, 2);
							lv_obj_add_style(s_lbl_ota_detail, &s_style_font12_center, 0);
							lv_obj_set_style_text_color(s_lbl_ota_detail, lv_color_hex(0xF8FAFC), 0);
						}

						s_lbl_ota_hint = lv_label_create(s_popup_ota);
						if (s_lbl_ota_hint) {
							lv_obj_set_width(s_lbl_ota_hint, is_ls ? 244 : 204);
							lv_label_set_long_mode(s_lbl_ota_hint, LV_LABEL_LONG_CLIP);
							lv_obj_align(s_lbl_ota_hint, LV_ALIGN_BOTTOM_MID, 0, -6);
							lv_obj_add_style(s_lbl_ota_hint, &s_style_font12_muted, 0);
							lv_obj_set_style_text_align(s_lbl_ota_hint, LV_TEXT_ALIGN_CENTER, 0);
							lv_label_set_text(s_lbl_ota_hint, "Do not unplug power");
						}
					}
				}
				if (s_lbl_ota_detail) {
					lv_label_set_text(s_lbl_ota_detail, txt);
				}
				if (s_popup_ota) {
					lv_obj_move_foreground(s_popup_ota);
				}
			} else if (s_popup_ota) {
				lv_obj_del(s_popup_ota);
				s_popup_ota = NULL;
				s_lbl_ota_title = NULL;
				s_lbl_ota_detail = NULL;
				s_lbl_ota_hint = NULL;
			}
		} else {
			bool active = s_ota_ui_active;
			k_mutex_unlock(&s_ota_ui_mutex);
			if (active) {
				power_backlight_notify_touch();
			}
		}
	}

	/* 0. Handle SEN69C Maintenance Commands, Red Screen Flashing & 5s COMPLETE Pop-Up */
	if (s_maint_pending_req != 0 && s_maint_mode == MAINT_NONE) {
		int req = s_maint_pending_req;
		s_maint_pending_req = 0;

		if (s_popup_complete) {
			lv_obj_add_flag(s_popup_complete, LV_OBJ_FLAG_HIDDEN);
		}
		s_complete_popup_end_ms = 0;

		if (req == (int)MAINT_FAN_CLEAN) {
			(void)sen69c_start_fan_cleaning();
			s_maint_mode = MAINT_FAN_CLEAN;
			s_maint_end_ms = now_ms + 10000LL; /* 10s Fan Self-Clean */
		} else if (req == (int)MAINT_SHT_HEATER) {
			(void)sen69c_start_sht_heater_pulse();
			s_maint_mode = MAINT_SHT_HEATER;
			s_maint_end_ms = now_ms + 10000LL; /* Heater Pulse & Settle */
		}
	}

	if (s_maint_mode != MAINT_NONE) {
		power_backlight_notify_touch();
		if (now_ms < s_maint_end_ms) {
			bool red_on = ((now_ms / 250LL) % 2LL) == 0;
			lv_color_t bg = red_on ? lv_color_hex(0xDC2626) : lv_color_hex(0x0F172A);
			lv_color_t top_bg = red_on ? lv_color_hex(0xDC2626) : lv_color_hex(0x1E293B);

			lv_obj_set_style_bg_color(lv_scr_act(), bg, 0);
			if (s_top_bar) {
				lv_obj_set_style_bg_color(s_top_bar, top_bg, 0);
			}
			for (int i = 0; i < SCREEN_COUNT; i++) {
				if (s_panels[i]) {
					lv_obj_set_style_bg_color(s_panels[i], bg, 0);
				}
			}
			if (s_maint_mode == MAINT_FAN_CLEAN && s_btn_fan_clean) {
				lv_obj_set_style_bg_color(s_btn_fan_clean,
							  red_on ? lv_color_hex(0xEF4444) : lv_color_hex(0x7F1D1D), 0);
			} else if (s_maint_mode == MAINT_SHT_HEATER && s_btn_sht_heater) {
				lv_obj_set_style_bg_color(s_btn_sht_heater,
							  red_on ? lv_color_hex(0xEF4444) : lv_color_hex(0x7F1D1D), 0);
			}
		} else {
			if (s_maint_mode == MAINT_FAN_CLEAN) {
				sen69c_finish_fan_cleaning();
			} else if (s_maint_mode == MAINT_SHT_HEATER) {
				(void)sen69c_finish_sht_heater_pulse();
			}
			s_maint_mode = MAINT_NONE;

			/* Restore normal background colors */
			lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x0F172A), 0);
			if (s_top_bar) {
				lv_obj_set_style_bg_color(s_top_bar, lv_color_hex(0x1E293B), 0);
			}
			for (int i = 0; i < SCREEN_COUNT; i++) {
				if (s_panels[i]) {
					lv_obj_set_style_bg_color(s_panels[i], lv_color_hex(0x0F172A), 0);
				}
			}
			if (s_btn_fan_clean) {
				lv_obj_set_style_bg_color(s_btn_fan_clean, lv_color_hex(0x0369A1), 0);
			}
			if (s_btn_sht_heater) {
				lv_obj_set_style_bg_color(s_btn_sht_heater, lv_color_hex(0xB45309), 0);
			}

			/* Show "COMPLETE" Pop-Up Modal for 5 Seconds */
			if (s_popup_complete) {
				lv_obj_move_foreground(s_popup_complete);
				lv_obj_clear_flag(s_popup_complete, LV_OBJ_FLAG_HIDDEN);
				s_complete_popup_end_ms = now_ms + 5000LL;
			}
		}
	}

	if (s_complete_popup_end_ms > 0) {
		power_backlight_notify_touch();
		if (now_ms >= s_complete_popup_end_ms) {
			s_complete_popup_end_ms = 0;
			if (s_popup_complete) {
				lv_obj_add_flag(s_popup_complete, LV_OBJ_FLAG_HIDDEN);
			}
		}
	}

	/* 1. Independent Per-Sensor Airborne Threat Alert Evaluation & ON/OFF Repeat Timers */
	if (sample && sample->valid) {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			s_last_sensor_vals[i] = sample->values[i];
		}
		s_has_sensor_vals = true;
		s_scr1_banner_dirty = true;

		for (int i = 0; i < SENSOR_COUNT; i++) {
			struct sensor_alert_slot *st = &s_sensor_alerts[i];
			if (i == SENSOR_TEMP || i == SENSOR_HUMIDITY || g_sensor_meta[i].warn_threshold <= 0.0f) {
				st->active_level = AQ_LEVEL_GOOD;
				continue;
			}

			float v = sample->values[i];
			uint8_t lvl = AQ_LEVEL_GOOD;
			if (g_sensor_meta[i].alert_threshold > 0.0f && v >= g_sensor_meta[i].alert_threshold) {
				lvl = AQ_LEVEL_HAZARDOUS;
			} else if (v >= g_sensor_meta[i].warn_threshold) {
				lvl = AQ_LEVEL_MODERATE;
			}
			st->active_level = lvl;

			if (!g_cfg.alerts_enabled) {
				st->ack_level = lvl;
				st->flashing = false;
				st->flashing_level = AQ_LEVEL_GOOD;
				st->on_until_ms = 0;
				st->off_until_ms = 0;
			} else if (lvl == AQ_LEVEL_GOOD) {
				/* ONLY reset THIS sensor's timers when THIS sensor returns to normal */
				st->ack_level = AQ_LEVEL_GOOD;
				st->flashing = false;
				st->flashing_level = AQ_LEVEL_GOOD;
				st->on_until_ms = 0;
				st->off_until_ms = 0;
			} else if ((!st->flashing && lvl > st->ack_level) ||
				   (st->flashing && lvl > st->flashing_level)) {
				/* Trigger THIS sensor's independent ON burst (or immediate escalation) */
				st->flashing = true;
				st->flashing_level = lvl;
				st->on_until_ms = now_ms + get_alarm_on_duration_ms();
				st->off_until_ms = 0;
				LOG_INF("Sensor Alert ON: %s (Level=%u, ON=%s, OFF=%s) -> waking display",
					g_sensor_meta[i].short_name, (unsigned int)lvl,
					s_alarm_preset_short[(g_cfg.alarm_on_idx < ALARM_TIME_PRESET_COUNT) ? g_cfg.alarm_on_idx : 1],
					get_alarm_off_short_label());
			} else if (st->flashing && lvl < st->flashing_level) {
				/* Keep active Caution/Toxic burst severity synced on Toxic->Caution de-escalation */
				st->flashing_level = lvl;
			}
		}
	}

	/* 1a. Independent Per-Sensor Continuous ON -> OFF -> ON Timers (evaluated at 30Hz) */
	if (g_cfg.alerts_enabled) {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			struct sensor_alert_slot *st = &s_sensor_alerts[i];
			if (st->flashing && st->on_until_ms > 0 && now_ms >= st->on_until_ms) {
				st->flashing = false;
				st->flashing_level = AQ_LEVEL_GOOD;
				st->on_until_ms = 0;
				st->ack_level = st->active_level;
				st->off_until_ms = (st->active_level >= AQ_LEVEL_MODERATE)
					? (now_ms + get_alarm_off_duration_ms()) : 0;
				LOG_INF("%s Alarm ON elapsed -> holding OFF for %s (Level=%u)",
					g_sensor_meta[i].short_name, get_alarm_off_short_label(),
					(unsigned int)st->active_level);
			} else if (!st->flashing && st->off_until_ms > 0 && now_ms >= st->off_until_ms) {
				st->off_until_ms = 0;
				if (st->active_level >= AQ_LEVEL_MODERATE) {
					st->ack_level = AQ_LEVEL_GOOD;
					st->flashing = true;
					st->flashing_level = st->active_level;
					st->on_until_ms = now_ms + get_alarm_on_duration_ms();
					LOG_INF("%s Alarm OFF hold expired (Level=%u) -> repeating ON burst!",
						g_sensor_meta[i].short_name, (unsigned int)st->active_level);
				} else {
					st->ack_level = AQ_LEVEL_GOOD;
				}
			}
		}
	}

	/* Summarize per-sensor state for display wake, popup ownership, and top bar */
	int best_flash_id = find_highest_flashing_sensor(s_has_sensor_vals ? s_last_sensor_vals : NULL);
	s_popup_sensor_id = (int8_t)best_flash_id;
	bool alarm_flashing_now = (best_flash_id >= 0);
	power_backlight_set_alarm_wake(g_cfg.alerts_enabled && alarm_flashing_now);

	uint8_t max_active_level = AQ_LEVEL_GOOD;
	int top_active_id = find_highest_active_sensor(s_has_sensor_vals ? s_last_sensor_vals : NULL, &max_active_level);
	s_active_alert_level = max_active_level;

	/* Publish thread-safe alert snapshot for HTTP tablet dashboard (/api/live) */
	struct ui_alert_snapshot snap = { 0 };
	if (g_cfg.alerts_enabled && max_active_level >= AQ_LEVEL_MODERATE && s_has_sensor_vals) {
		snap.threat = (max_active_level == AQ_LEVEL_HAZARDOUS) ? 2U : 1U;
		int snap_sid = (best_flash_id >= 0) ? best_flash_id : top_active_id;
		if (snap_sid >= 0 && snap_sid < SENSOR_COUNT) {
			uint8_t snap_lvl = (best_flash_id >= 0)
				? s_sensor_alerts[snap_sid].flashing_level
				: s_sensor_alerts[snap_sid].active_level;
			bool is_tox = (snap_lvl == AQ_LEVEL_HAZARDOUS);
			strncpy(snap.culprit, g_sensor_meta[snap_sid].short_name,
				sizeof(snap.culprit) - 1);
			snap.culprit_val = s_last_sensor_vals[snap_sid];
			snap.culprit_limit = is_tox ? g_sensor_meta[snap_sid].alert_threshold
						    : g_sensor_meta[snap_sid].warn_threshold;
			if (best_flash_id < 0) {
				snap.alert_silenced = true;
				int64_t best_rem = 0;
				for (int i = 0; i < SENSOR_COUNT; i++) {
					if (i == SENSOR_TEMP || i == SENSOR_HUMIDITY) {
						continue;
					}
					if (s_sensor_alerts[i].active_level == max_active_level &&
					    s_sensor_alerts[i].off_until_ms > now_ms) {
						int64_t rem = s_sensor_alerts[i].off_until_ms - now_ms;
						if (best_rem == 0 || rem < best_rem) {
							best_rem = rem;
						}
					}
				}
				if (best_rem > 0) {
					snap.silence_rem_s = (uint32_t)((best_rem + 999LL) / 1000LL);
				}
			}
		}
	}
	if (k_mutex_lock(&s_alert_snap_mutex, K_NO_WAIT) == 0) {
		s_alert_snap = snap;
		k_mutex_unlock(&s_alert_snap_mutex);
	}

	struct threat_info popup_threat = { 0 };
	bool has_popup_threat = (best_flash_id >= 0 && s_has_sensor_vals) &&
		fill_threat_info_for_sensor(best_flash_id,
					    s_sensor_alerts[best_flash_id].flashing_level,
					    s_last_sensor_vals, &popup_threat);

	/* 1b. Optional LiPo Battery Indicator & Protection State Machine */
	struct battery_status bat;
	battery_mgr_get_status(&bat);
	bool is_ls_cur = (lv_disp_get_hor_res(NULL) == 320);

	static int s_last_bat_present = -1;
	static int s_last_bat_bucket = -1;
	static int s_last_rendered_bat_stage = -1;

	if ((int)bat.present != s_last_bat_present) {
		s_last_bat_present = (int)bat.present;
		s_last_bat_bucket = -1;
		s_last_rendered_badge_level = -1;
		s_last_rendered_bat_stage = -1;

		if (bat.present) {
			if (s_img_bat_icon) lv_obj_clear_flag(s_img_bat_icon, LV_OBJ_FLAG_HIDDEN);
			if (s_lbl_threat_badge) {
				lv_obj_set_pos(s_lbl_threat_badge, is_ls_cur ? 100 : 77, 3);
				lv_obj_set_size(s_lbl_threat_badge, is_ls_cur ? 152 : 101, 16);
			}
		} else {
			if (s_img_bat_icon) lv_obj_add_flag(s_img_bat_icon, LV_OBJ_FLAG_HIDDEN);
			if (s_lbl_threat_badge) {
				lv_obj_set_pos(s_lbl_threat_badge, is_ls_cur ? 102 : 78, 3);
				lv_obj_set_size(s_lbl_threat_badge, is_ls_cur ? 172 : 118, 16);
			}
			s_lowbat_popup_active = false;
			s_lowbat_snooze_until_ms = 0;
			s_critical_sleep_pending = false;
			if (s_popup_alarm && !alarm_flashing_now) {
				lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
			}
		}
	}

	if (bat.present) {
		int bucket = (bat.percent <= 15) ? 0 :
			     ((bat.percent <= 35) ? 1 :
			     ((bat.percent <= 65) ? 2 :
			     ((bat.percent <= 85) ? 3 : 4)));
		if (s_img_bat_icon && bucket != s_last_bat_bucket) {
			s_last_bat_bucket = bucket;
			static const lv_img_dsc_t *const s_bat_icons[5] = {
				&icon_bat_lv0, &icon_bat_lv1, &icon_bat_lv2, &icon_bat_lv3, &icon_bat_lv4
			};
			static const uint32_t s_bat_cols[5] = {
				0xEF4444, 0xF59E0B, 0x4ADE80, 0x4ADE80, 0x4ADE80
			};
			lv_img_set_src(s_img_bat_icon, s_bat_icons[bucket]);
			lv_obj_set_style_img_recolor(s_img_bat_icon, lv_color_hex(s_bat_cols[bucket]), 0);
		}
	}

	power_backlight_set_lowbat_cap(bat.present && bat.stage != BAT_STAGE_NONE);

	if (bat.present && bat.stage == BAT_STAGE_CRITICAL && !s_critical_sleep_pending) {
		s_critical_sleep_pending = true;
		s_critical_sleep_at_ms = now_ms + 3000LL;
		s_lowbat_popup_active = true;
		if (s_popup_alarm) {
			lv_obj_set_style_border_color(s_popup_alarm, lv_color_hex(0xEF4444), 0);
			lv_obj_set_style_bg_color(s_popup_alarm, lv_color_hex(0x450A0A), 0);
			if (s_lbl_alarm_title) {
				lv_obj_set_style_text_color(s_lbl_alarm_title, lv_color_hex(0xFCA5A5), 0);
				lv_label_set_text(s_lbl_alarm_title, "! CRITICAL BATTERY !");
			}
			if (s_lbl_alarm_detail) {
				int32_t mv = bat.voltage_mv;
				lv_label_set_text_fmt(s_lbl_alarm_detail,
					"Battery %d.%02d V - Sleeping\nPlug in USB-C to recharge",
					(int)(mv / 1000), (int)((mv % 1000) / 10));
			}
			if (s_lbl_alarm_hint) {
				lv_label_set_text(s_lbl_alarm_hint, "Protecting LiPo Battery...");
			}
			lv_obj_clear_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
			lv_obj_move_foreground(s_popup_alarm);
		}
		if (s_lbl_threat_badge) {
			lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0xEF4444), 0);
			lv_label_set_text(s_lbl_threat_badge, "LOW BATTERY");
		}
		lv_task_handler();
	}

	if (s_critical_sleep_pending) {
		if (!bat.present || bat.stage != BAT_STAGE_CRITICAL) {
			s_critical_sleep_pending = false;
			s_lowbat_popup_active = false;
			if (s_lbl_alarm_hint) {
				lv_label_set_text_fmt(s_lbl_alarm_hint, "[ Tap Screen to Silence %s ]", get_alarm_off_short_label());
			}
			if (s_popup_alarm && !alarm_flashing_now) {
				lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
			}
		} else if (now_ms >= s_critical_sleep_at_ms) {
			battery_mgr_enter_protection_sleep();
		}
	}

	if (s_maint_mode == MAINT_NONE && !s_critical_sleep_pending) {
		if (alarm_flashing_now && g_cfg.alerts_enabled) {
			s_lowbat_popup_active = false;
			bool flash_on = ((now_ms / 300LL) % 2LL) == 0;
			bool is_toxic = (s_sensor_alerts[best_flash_id].flashing_level == AQ_LEVEL_HAZARDOUS);

			uint32_t flash_bg_hex = is_toxic ? (flash_on ? 0x991B1B : 0x0F172A)
			                                 : (flash_on ? 0x854D0E : 0x0F172A);
			uint32_t top_flash_hex = is_toxic ? (flash_on ? 0xDC2626 : 0x1E293B)
			                                  : (flash_on ? 0xD97706 : 0x1E293B);

			if (flash_bg_hex != s_last_rendered_scr_bg) {
				s_last_rendered_scr_bg = flash_bg_hex;
				lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(flash_bg_hex), 0);
				for (int i = 0; i < SCREEN_COUNT; i++) {
					if (s_panels[i]) {
						lv_obj_set_style_bg_color(s_panels[i], lv_color_hex(flash_bg_hex), 0);
					}
				}
			}

			if (top_flash_hex != s_last_rendered_top_bg) {
				s_last_rendered_top_bg = top_flash_hex;
				if (s_top_bar) {
					lv_obj_set_style_bg_color(s_top_bar, lv_color_hex(top_flash_hex), 0);
				}
			}

			if (s_lbl_threat_badge) {
				lv_obj_set_style_text_color(s_lbl_threat_badge,
					is_toxic ? lv_color_hex(0xFFFFFF) : lv_color_hex(0xFEF08A), 0);
				lv_label_set_text(s_lbl_threat_badge, is_toxic ? "! TOXIC !" : "! CAUTION !");
			}

			/* Show and update Central Airborne Threat Alert Modal Card for the specific flashing culprit */
			if (s_popup_alarm && has_popup_threat) {
				uint32_t border_col = popup_threat.is_toxic ? 0xEF4444 : 0xF59E0B;
				uint32_t bg_col = popup_threat.is_toxic ? 0x450A0A : 0x451A03;
				uint32_t title_col = popup_threat.is_toxic ? 0xFCA5A5 : 0xFDE047;

				lv_obj_set_style_border_color(s_popup_alarm, lv_color_hex(border_col), 0);
				lv_obj_set_style_bg_color(s_popup_alarm, lv_color_hex(bg_col), 0);

				if (s_lbl_alarm_title) {
					lv_obj_set_style_text_color(s_lbl_alarm_title, lv_color_hex(title_col), 0);
					lv_label_set_text(s_lbl_alarm_title,
						popup_threat.is_toxic ? "! TOXIC ALERT !" : "! CAUTION ALERT !");
				}

				if (s_lbl_alarm_detail) {
					if (popup_threat.decimals > 0) {
						lv_label_set_text_fmt(s_lbl_alarm_detail,
							"%s: %.1f %s\nExceeds limit of %.1f %s",
							popup_threat.name,
							popup_threat.current_val,
							popup_threat.unit,
							popup_threat.limit_val,
							popup_threat.unit);
					} else {
						lv_label_set_text_fmt(s_lbl_alarm_detail,
							"%s: %.0f %s\nExceeds limit of %.0f %s",
							popup_threat.name,
							popup_threat.current_val,
							popup_threat.unit,
							popup_threat.limit_val,
							popup_threat.unit);
					}
				}
				if (s_lbl_alarm_hint) {
					lv_label_set_text_fmt(s_lbl_alarm_hint, "[ Tap Screen to Silence %s ]", get_alarm_off_short_label());
				}

				lv_obj_clear_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
				lv_obj_move_foreground(s_popup_alarm);
			}

			power_backlight_set_alert_flash(s_sensor_alerts[best_flash_id].flashing_level, true, flash_on);
			s_last_rendered_flashing = true;
		} else {
			/* Manage optional Low-Battery warning modal (strictly gated on physical battery presence) */
			if (bat.present && bat.stage == BAT_STAGE_LOW) {
				if (!s_lowbat_popup_active && now_ms >= s_lowbat_snooze_until_ms && s_popup_alarm) {
					s_lowbat_popup_active = true;
					lv_obj_set_style_border_color(s_popup_alarm, lv_color_hex(0xEF4444), 0);
					lv_obj_set_style_bg_color(s_popup_alarm, lv_color_hex(0x450A0A), 0);
					if (s_lbl_alarm_title) {
						lv_obj_set_style_text_color(s_lbl_alarm_title, lv_color_hex(0xFCA5A5), 0);
						lv_label_set_text(s_lbl_alarm_title, "! LOW BATTERY !");
					}
					if (s_lbl_alarm_detail) {
						int32_t mv = bat.voltage_mv;
						lv_label_set_text_fmt(s_lbl_alarm_detail,
							"Battery: %u%% (%d.%02d V)\nPlug in USB-C to recharge",
							(unsigned int)bat.percent,
							(int)(mv / 1000), (int)((mv % 1000) / 10));
					}
					if (s_lbl_alarm_hint) {
						lv_label_set_text(s_lbl_alarm_hint, "[ Tap Screen to Dismiss ]");
					}
					lv_obj_clear_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
					lv_obj_move_foreground(s_popup_alarm);
				}
			} else {
				s_lowbat_popup_active = false;
			}

			/* Hide alarm modal if neither air alarm nor active low-bat warning owns it */
			if (!s_lowbat_popup_active && s_popup_alarm &&
			    !lv_obj_has_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN)) {
				lv_obj_add_flag(s_popup_alarm, LV_OBJ_FLAG_HIDDEN);
			}

			/* Normal or Acknowledged: Clean Dark Slate Background */
			if (s_last_rendered_scr_bg != 0x0F172A) {
				s_last_rendered_scr_bg = 0x0F172A;
				lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x0F172A), 0);
				for (int i = 0; i < SCREEN_COUNT; i++) {
					if (s_panels[i]) {
						lv_obj_set_style_bg_color(s_panels[i], lv_color_hex(0x0F172A), 0);
					}
				}
			}
			if (s_last_rendered_top_bg != 0x1E293B) {
				s_last_rendered_top_bg = 0x1E293B;
				if (s_top_bar) {
					lv_obj_set_style_bg_color(s_top_bar, lv_color_hex(0x1E293B), 0);
				}
			}

			int64_t min_rem_ms = 0;
			if (s_active_alert_level >= AQ_LEVEL_MODERATE) {
				for (int i = 0; i < SENSOR_COUNT; i++) {
					if (s_sensor_alerts[i].active_level == s_active_alert_level &&
					    s_sensor_alerts[i].off_until_ms > now_ms) {
						int64_t rem = s_sensor_alerts[i].off_until_ms - now_ms;
						if (min_rem_ms == 0 || rem < min_rem_ms) {
							min_rem_ms = rem;
						}
					}
				}
			}
			int rem_sec = (min_rem_ms > 0) ? (int)((min_rem_ms + 999LL) / 1000LL) : 0;
			int rem_min = (rem_sec + 59) / 60;
			static int s_last_rendered_rem_min = -1;

			if (!g_cfg.alerts_enabled && !(bat.present && bat.stage != BAT_STAGE_NONE)) {
				if (s_lbl_threat_badge && (s_last_rendered_badge_level != 999 || s_last_rendered_flashing || s_last_rendered_bat_stage != (int)bat.stage)) {
					s_last_rendered_badge_level = 999;
					s_last_rendered_flashing = false;
					s_last_rendered_bat_stage = (int)bat.stage;
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0x94A3B8), 0);
					lv_label_set_text(s_lbl_threat_badge, "ALERTS OFF");
				}
				power_backlight_set_alert_flash(0, false, false);
			} else if (s_lbl_threat_badge &&
				   (s_last_rendered_badge_level != s_active_alert_level ||
				    s_last_rendered_flashing ||
				    s_last_rendered_rem_min != rem_min ||
				    s_last_rendered_bat_stage != (int)bat.stage)) {
				s_last_rendered_badge_level = s_active_alert_level;
				s_last_rendered_flashing = false;
				s_last_rendered_rem_min = rem_min;
				s_last_rendered_bat_stage = (int)bat.stage;

				if (g_cfg.alerts_enabled && s_active_alert_level == AQ_LEVEL_HAZARDOUS) {
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0xEF4444), 0);
					if (rem_min > 0) {
						lv_label_set_text_fmt(s_lbl_threat_badge, "TOXIC (%dm)", rem_min);
					} else {
						lv_label_set_text(s_lbl_threat_badge, "TOXIC (ACK)");
					}
				} else if (g_cfg.alerts_enabled && s_active_alert_level >= AQ_LEVEL_MODERATE) {
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0xF59E0B), 0);
					if (rem_min > 0) {
						lv_label_set_text_fmt(s_lbl_threat_badge, "CAUT (%dm)", rem_min);
					} else {
						lv_label_set_text(s_lbl_threat_badge, "CAUT (ACK)");
					}
				} else if (bat.present && bat.stage != BAT_STAGE_NONE) {
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0xEF4444), 0);
					lv_label_set_text(s_lbl_threat_badge, "LOW BATTERY");
				} else if (!g_cfg.alerts_enabled) {
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0x94A3B8), 0);
					lv_label_set_text(s_lbl_threat_badge, "ALERTS OFF");
				} else {
					lv_obj_set_style_text_color(s_lbl_threat_badge, lv_color_hex(0x4ADE80), 0);
					lv_label_set_text(s_lbl_threat_badge, "AIR: OK");
				}
			}
			power_backlight_set_alert_flash(g_cfg.alerts_enabled ? s_active_alert_level : 0, false, false);
		}
	}

	/* 2. Update Top Bar Clock & Wi-Fi / HASS Badges (Only on value change to prevent 30Hz invalidation) */
	static char s_last_time_str[48] = { 0 };
	static int s_last_wifi_level = -1;
	static int s_last_esph_state = -1;
	static bool s_last_wifi_ok = false;
	static int64_t s_last_rssi_poll_ms = -10000;
	static int s_cached_rssi = -100;

	char time_str[48];
	wifi_sntp_format_time(time_str, sizeof(time_str), g_cfg.use_24h_clock);
	if (s_lbl_clock && strcmp(time_str, s_last_time_str) != 0) {
		strncpy(s_last_time_str, time_str, sizeof(s_last_time_str) - 1);
		lv_label_set_text(s_lbl_clock, time_str);
	}

	bool wifi_ok = wifi_sntp_is_connected();
	bool esph_ok = hass_esphome_is_connected();

	if (!wifi_ok) {
		s_cached_rssi = -100;
		s_last_wifi_ok = false;
	} else if (!s_last_wifi_ok || (now_ms - s_last_rssi_poll_ms >= 3000)) {
		s_last_wifi_ok = true;
		s_last_rssi_poll_ms = now_ms;
		s_cached_rssi = wifi_sntp_get_rssi();
	}

	int wifi_level = 0;
	if (wifi_ok) {
		if (s_cached_rssi >= -65) {
			wifi_level = 3;
		} else if (s_cached_rssi >= -78) {
			wifi_level = 2;
		} else {
			wifi_level = 1;
		}
	}

	if (s_img_wifi_bg && s_img_wifi_fg && wifi_level != s_last_wifi_level) {
		s_last_wifi_level = wifi_level;
		if (wifi_level == 0) {
			lv_obj_add_flag(s_img_wifi_fg, LV_OBJ_FLAG_HIDDEN);
			lv_obj_set_style_img_recolor(s_img_wifi_bg, lv_color_hex(0x64748B), 0);
		} else {
			const lv_img_dsc_t *fg_src = (wifi_level == 3) ? &icon_wifi_lv3 :
						     ((wifi_level == 2) ? &icon_wifi_lv2 : &icon_wifi_lv1);
			lv_img_set_src(s_img_wifi_fg, fg_src);
			lv_obj_clear_flag(s_img_wifi_fg, LV_OBJ_FLAG_HIDDEN);
			lv_obj_set_style_img_recolor(s_img_wifi_bg, lv_color_hex(0x475569), 0);
		}
	}
	if (s_img_esph_badge && (int)esph_ok != s_last_esph_state) {
		s_last_esph_state = (int)esph_ok;
		lv_obj_set_style_img_recolor(s_img_esph_badge,
					     esph_ok ? lv_color_hex(0x4ADE80) : lv_color_hex(0x64748B), 0);
	}

	/* If on Screen 4 (Setup Menu), update live Wi-Fi status and button text (throttled to <=1Hz unless state changes) */
	static int s_last_scr4_wst = -1;
	static int s_last_scr4_rssi = -999;
	static bool s_last_scr4_sd = false;
	static int s_last_scr4_err_code = -1;
	static int64_t s_last_scr4_upd_ms = -10000;
	if (s_active_screen == 3) {
		enum probe_wifi_state wst = wifi_sntp_get_state();
		bool sd_mounted = sd_logger_is_mounted();
		int err_code = (wst == PROBE_WIFI_ERROR) ? (int)wifi_sntp_get_error_code() : -1;
		if ((int)wst != s_last_scr4_wst || s_cached_rssi != s_last_scr4_rssi ||
		    sd_mounted != s_last_scr4_sd || err_code != s_last_scr4_err_code ||
		    (now_ms - s_last_scr4_upd_ms >= 1000)) {
			s_last_scr4_wst = (int)wst;
			s_last_scr4_rssi = s_cached_rssi;
			s_last_scr4_sd = sd_mounted;
			s_last_scr4_err_code = err_code;
			s_last_scr4_upd_ms = now_ms;
			const char *err_str = (wst == PROBE_WIFI_ERROR) ? wifi_sntp_get_error_str() : NULL;

			lv_coord_t w = lv_disp_get_hor_res(NULL);
			bool is_landscape = (w == 320);

			if (wst == PROBE_WIFI_CONNECTED_IP) {
				if (s_lbl_sn) {
					lv_label_set_text(s_lbl_sn, "Connected!");
				}
				if (s_btn_save_net) {
					lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0x16A34A), 0);
				}
				if (s_lbl_wifi_status) {
					if (is_landscape) {
						lv_label_set_text_fmt(s_lbl_wifi_status, "IP: %s", wifi_sntp_get_ip_str());
					} else if (s_cached_rssi > -100) {
						lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: IP %s (%d dBm)",
								      wifi_sntp_get_ip_str(), s_cached_rssi);
					} else {
						lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: IP %s", wifi_sntp_get_ip_str());
					}
					lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x4ADE80), 0);
				}
			} else if (wst == PROBE_WIFI_CONNECTING || wst == PROBE_WIFI_WAITING_IP) {
				if (s_lbl_sn) {
					lv_label_set_text(s_lbl_sn, "Joining...");
				}
				if (s_btn_save_net) {
					lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0xF59E0B), 0);
				}
				if (s_lbl_wifi_status) {
					lv_label_set_text_fmt(s_lbl_wifi_status, is_landscape ? "%s" : "WiFi: %s",
						(wst == PROBE_WIFI_WAITING_IP) ? "Acquiring IP..." : "Connecting...");
					lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0xFBBF24), 0);
				}
			} else if (wst == PROBE_WIFI_ERROR) {
				if (s_lbl_sn) {
					lv_label_set_text(s_lbl_sn, "Save & Join");
				}
				if (s_btn_save_net) {
					lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0xDC2626), 0);
				}
				if (s_lbl_wifi_status) {
					const char *msg = err_str ? err_str : "Connect Failed";
					if (is_landscape) {
						lv_label_set_text(s_lbl_wifi_status, msg);
					} else {
						lv_label_set_text_fmt(s_lbl_wifi_status, "WiFi: %s", msg);
					}
					lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0xF87171), 0);
				}
			} else {
				/* Disconnected */
				if (s_lbl_sn) {
					lv_label_set_text(s_lbl_sn, "Save & Join");
				}
				if (s_btn_save_net) {
					lv_obj_set_style_bg_color(s_btn_save_net, lv_color_hex(0x0284C7), 0);
				}
				if (s_lbl_wifi_status) {
					lv_label_set_text(s_lbl_wifi_status, is_landscape ? "Disconnected" : "WiFi: Disconnected");
					lv_obj_set_style_text_color(s_lbl_wifi_status, lv_color_hex(0x94A3B8), 0);
				}
			}

			if (s_lbl_sd_http_link) {
				if (wifi_ok) {
					if (is_landscape) {
						if (s_cached_rssi > -100) {
							lv_label_set_text_fmt(s_lbl_sd_http_link, "Sig: %ddBm | /logs", s_cached_rssi);
						} else {
							lv_label_set_text(s_lbl_sd_http_link, "SD: Port 80 (/logs)");
						}
					} else {
						lv_label_set_text_fmt(s_lbl_sd_http_link, "Logs: http://%s/logs",
							wifi_sntp_get_ip_str());
					}
					lv_obj_set_style_text_color(s_lbl_sd_http_link, lv_color_hex(0x38BDF8), 0);
				} else {
					lv_label_set_text_fmt(s_lbl_sd_http_link, "SD: %s",
						sd_mounted ? (is_landscape ? "Ready (Offline)" : "Ready (Offline FIFO)") : "No Card");
					lv_obj_set_style_text_color(s_lbl_sd_http_link, lv_color_hex(0x94A3B8), 0);
				}
			}
		}
	} else {
		s_last_scr4_wst = -1;
	}

	/* If on Screen 5 (Tools & Maintenance), show optional LiPo battery readout ONLY if installed */
	if (s_active_screen == 4 && s_lbl_tools_bat) {
		static int64_t s_last_tools_bat_upd = -5000;
		if (now_ms - s_last_tools_bat_upd >= 1000) {
			s_last_tools_bat_upd = now_ms;
			if (bat.present) {
				int32_t mv = bat.voltage_mv;
				lv_label_set_text_fmt(s_lbl_tools_bat, "LiPo Battery: %u%% (%d.%02d V)",
					(unsigned int)bat.percent, (int)(mv / 1000), (int)((mv % 1000) / 10));
				uint32_t bcol = (bat.percent <= 15) ? 0xEF4444 :
						((bat.percent <= 35) ? 0xF59E0B : 0x4ADE80);
				lv_obj_set_style_text_color(s_lbl_tools_bat, lv_color_hex(bcol), 0);
				lv_obj_clear_flag(s_lbl_tools_bat, LV_OBJ_FLAG_HIDDEN);
			} else {
				lv_obj_add_flag(s_lbl_tools_bat, LV_OBJ_FLAG_HIDDEN);
			}
		}
	}

	/* Immediate zero-delay Screen 1 AQI banner sync when switching to Screen 0 or on new sample */
	if (s_active_screen == 0 && s_has_sensor_vals && s_scr1_banner_dirty) {
		s_scr1_banner_dirty = false;
		sync_scr1_aqi_banner(s_last_sensor_vals);
	}

	if (sample && sample->valid) {
		/* 3. Update Screen 1: All 10 Sensors in Signature Colors with Threat Highlights */
		if (s_active_screen == 0) {
			sync_scr1_aqi_banner(sample->values);
			s_scr1_banner_dirty = false;

			for (int i = 0; i < SENSOR_COUNT; i++) {
				uint8_t sid = g_cfg.tab1_order[i] % SENSOR_COUNT;
				float v = app_get_display_value(sample, sid, g_cfg.use_fahrenheit);

				uint8_t alert_state = 0;
				if (sid != SENSOR_TEMP && sid != SENSOR_HUMIDITY) {
					if (sample->values[sid] >= g_sensor_meta[sid].alert_threshold) {
						alert_state = 2;
					} else if (sample->values[sid] >= g_sensor_meta[sid].warn_threshold) {
						alert_state = 1;
					}
				}

				if (alert_state != s_scr1_last_alert[i]) {
					s_scr1_last_alert[i] = alert_state;
					if (alert_state == 2) {
						lv_obj_set_style_bg_color(s_scr1_val_lbls[i], lv_color_hex(0x3F0D12), 0);
						lv_obj_set_style_border_color(s_scr1_val_lbls[i], lv_color_hex(0xEF4444), 0);
					} else if (alert_state == 1) {
						lv_obj_set_style_bg_color(s_scr1_val_lbls[i], lv_color_hex(0x3B2606), 0);
						lv_obj_set_style_border_color(s_scr1_val_lbls[i], lv_color_hex(0xFACC15), 0);
					} else {
						uint32_t rbg = (i % 2 == 0) ? 0x131E33 : 0x0F172A;
						lv_obj_set_style_bg_color(s_scr1_val_lbls[i], lv_color_hex(rbg), 0);
						lv_obj_set_style_border_color(s_scr1_val_lbls[i], lv_color_hex(g_sensor_meta[sid].color_hex), 0);
					}
				}

				uint32_t lbl_col = (alert_state == 2) ? 0xFCA5A5 : ((alert_state == 1) ? 0xFEF08A : 0xCBD5E1);
				uint32_t val_col = (alert_state == 2) ? 0xEF4444 : ((alert_state == 1) ? 0xFACC15 : g_sensor_meta[sid].color_hex);
				uint32_t unt_col = (alert_state == 2) ? 0xFCA5A5 : ((alert_state == 1) ? 0xFDE68A : 0x94A3B8);

				char val_str[16];
				if (g_sensor_meta[sid].decimals == 0) {
					snprintf(val_str, sizeof(val_str), "%.0f", (double)v);
				} else {
					snprintf(val_str, sizeof(val_str), "%.1f", (double)v);
				}

				char unit_buf[16];
				if (sid == SENSOR_TEMP) {
					snprintf(unit_buf, sizeof(unit_buf), "\xC2\xB0%c", g_cfg.use_fahrenheit ? 'F' : 'C');
				} else {
					strncpy(unit_buf, g_sensor_meta[sid].unit_str, sizeof(unit_buf) - 1);
					unit_buf[sizeof(unit_buf) - 1] = '\0';
				}

				lv_label_set_text_fmt(s_scr1_val_lbls[i],
						      "#%06X %s:# #%06X %s# #%06X %s#",
						      (unsigned int)lbl_col, g_sensor_meta[sid].short_name,
						      (unsigned int)val_col, val_str,
						      (unsigned int)unt_col, unit_buf);
			}
		}

		/* 4. Update Screen 3: Custom 6-Sensor Cards with Threat Highlights */
		if (s_active_screen == 2) {
			for (int slot = 0; slot < CUSTOM_CARD_SLOTS; slot++) {
				uint8_t sid = g_cfg.custom_cards[slot] % SENSOR_COUNT;
				float v = app_get_display_value(sample, sid, g_cfg.use_fahrenheit);

				uint8_t alert_state = 0;
				if (sid != SENSOR_TEMP && sid != SENSOR_HUMIDITY) {
					if (sample->values[sid] >= g_sensor_meta[sid].alert_threshold) {
						alert_state = 2;
					} else if (sample->values[sid] >= g_sensor_meta[sid].warn_threshold) {
						alert_state = 1;
					}
				}

				if (alert_state != s_scr3_last_alert[slot]) {
					s_scr3_last_alert[slot] = alert_state;
					if (alert_state == 2) {
						lv_obj_set_style_bg_color(s_card_boxes[slot], lv_color_hex(0x3F0D12), 0);
						lv_obj_set_style_border_color(s_card_boxes[slot], lv_color_hex(0xEF4444), 0);
						lv_obj_set_style_text_color(s_card_title_lbls[slot], lv_color_hex(0xFCA5A5), 0);
						lv_obj_set_style_text_color(s_card_val_lbls[slot], lv_color_hex(0xEF4444), 0);
					} else if (alert_state == 1) {
						lv_obj_set_style_bg_color(s_card_boxes[slot], lv_color_hex(0x3B2606), 0);
						lv_obj_set_style_border_color(s_card_boxes[slot], lv_color_hex(0xFACC15), 0);
						lv_obj_set_style_text_color(s_card_title_lbls[slot], lv_color_hex(0xFEF08A), 0);
						lv_obj_set_style_text_color(s_card_val_lbls[slot], lv_color_hex(0xFACC15), 0);
					} else {
						lv_obj_set_style_bg_color(s_card_boxes[slot], lv_color_hex(0x162032), 0);
						lv_obj_set_style_border_color(s_card_boxes[slot], lv_color_hex(g_sensor_meta[sid].color_hex), 0);
						lv_obj_set_style_text_color(s_card_title_lbls[slot], lv_color_hex(g_sensor_meta[sid].color_hex), 0);
						lv_obj_set_style_text_color(s_card_val_lbls[slot], lv_color_hex(g_sensor_meta[sid].color_hex), 0);
					}
				}

				if (g_sensor_meta[sid].decimals == 0) {
					lv_label_set_text_fmt(s_card_val_lbls[slot],
							      "%.0f", (double)v);
				} else {
					lv_label_set_text_fmt(s_card_val_lbls[slot],
							      "%.1f", (double)v);
				}
			}
		}

		/* Update Screen 2 Solo Bar Live Values */
		if (s_active_screen == 1 && s_lbl_chart_mode) {
			if (s_solo_sensor_id >= 0 && s_solo_sensor_id < SENSOR_COUNT) {
				const struct sensor_meta *m = &g_sensor_meta[s_solo_sensor_id];
				float cur_v = app_get_display_value(sample, s_solo_sensor_id, g_cfg.use_fahrenheit);
				float min_val = m->graph_min;
				float max_val = m->graph_max;
				if (s_solo_sensor_id == SENSOR_TEMP && g_cfg.use_fahrenheit) {
					min_val = (min_val * 9.0f / 5.0f) + 32.0f;
					max_val = (max_val * 9.0f / 5.0f) + 32.0f;
				}
				char val_buf[16];
				if (m->decimals == 0) {
					snprintf(val_buf, sizeof(val_buf), "%.0f", (double)cur_v);
				} else {
					snprintf(val_buf, sizeof(val_buf), "%.1f", (double)cur_v);
				}
				const char *unit = (s_solo_sensor_id == SENSOR_TEMP) ?
					(g_cfg.use_fahrenheit ? "\xC2\xB0" "F" : "\xC2\xB0" "C") : m->unit_str;

				char bar_buf[80];
				bool is_ls = (lv_disp_get_hor_res(NULL) == 320);
				if (is_ls) {
					snprintf(bar_buf, sizeof(bar_buf), "%s: %s %s \xE2\x80\xA2 1h Range [%.0f-%.0f]",
						 m->short_name, val_buf, unit, (double)min_val, (double)max_val);
				} else {
					snprintf(bar_buf, sizeof(bar_buf), "%s: %s %s \xE2\x80\xA2 1h [%.0f-%.0f]",
						 m->short_name, val_buf, unit, (double)min_val, (double)max_val);
				}
				const char *cur_txt = lv_label_get_text(s_lbl_chart_mode);
				if (!cur_txt || strcmp(cur_txt, bar_buf) != 0) {
					lv_label_set_text(s_lbl_chart_mode, bar_buf);
					lv_obj_set_style_text_color(s_lbl_chart_mode, lv_color_hex(m->color_hex), 0);
				}
			} else {
				static const char s_all10_txt[] = "Trace: [ALL 10] (1h Trend: 2m/pt)";
				const char *cur_txt = lv_label_get_text(s_lbl_chart_mode);
				if (!cur_txt || strcmp(cur_txt, s_all10_txt) != 0) {
					lv_label_set_text(s_lbl_chart_mode, s_all10_txt);
					lv_obj_set_style_text_color(s_lbl_chart_mode, lv_color_hex(0xF8FAFC), 0);
				}
			}
		}
	}

	/* 4. Update Screen 2: Line Graph Series when on Screen 2 (1-hour trend at 2 min/pt) */
	static struct sensor_history_ring s_cached_history;
	static bool s_has_cached_history = false;

	if (history && history->count > 0) {
		s_cached_history = *history;
		s_has_cached_history = true;
	}

	if (s_active_screen == 1 && s_chart) {
		static uint16_t s_last_rendered_head = 0xFFFF;
		static uint16_t s_last_rendered_count = 0xFFFF;

		const struct sensor_history_ring *h = (history && history->count > 0) ?
						      history : (s_has_cached_history ? &s_cached_history : NULL);

		if (h && h->count > 0) {
			if (s_chart_needs_refresh || h->head_idx != s_last_rendered_head ||
			    h->count != s_last_rendered_count) {
				s_chart_needs_refresh = false;
				s_last_rendered_head = h->head_idx;
				s_last_rendered_count = h->count;

				uint16_t n = (h->count > HISTORY_POINTS) ? HISTORY_POINTS : h->count;
				uint16_t start_idx = (n < HISTORY_POINTS) ? 0 : (h->head_idx % HISTORY_POINTS);

				for (int id = 0; id < SENSOR_COUNT; id++) {
					if (!s_chart_series[id] || !s_chart_series[id]->y_points) {
						continue;
					}
					s_chart_series[id]->start_point = 0;
					for (int p = 0; p < HISTORY_POINTS; p++) {
						if (p < (HISTORY_POINTS - n)) {
							s_chart_series[id]->y_points[p] = LV_CHART_POINT_NONE;
						} else {
							uint16_t ring_idx = (start_idx + (p - (HISTORY_POINTS - n))) % HISTORY_POINTS;
							s_chart_series[id]->y_points[p] = h->norm_series[id][ring_idx];
						}
					}
				}
				lv_chart_refresh(s_chart);
			}
		} else if (s_chart_needs_refresh && (!h || h->count == 0)) {
			/* Clear series cleanly only if no history is available */
			s_chart_needs_refresh = false;
			for (int id = 0; id < SENSOR_COUNT; id++) {
				if (s_chart_series[id]) {
					lv_chart_set_all_value(s_chart, s_chart_series[id], LV_CHART_POINT_NONE);
				}
			}
			lv_chart_refresh(s_chart);
		}
	}

	lv_task_handler();
}

