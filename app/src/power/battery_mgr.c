/*
 * Optional 1S LiPo Battery ADC Monitor & 2-Stage Low-Battery Protection
 * Hardware: JP2 BAT+ -> R2(100K) -> GPIO34 (ADC1_CH6) -> R3(100K)||200nF -> GND (V_BAT = 2 * V_ADC)
 */

#include "battery_mgr.h"
#include "power_backlight_mgr.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <esp_sleep.h>

LOG_MODULE_REGISTER(bat_mgr, LOG_LEVEL_INF);

/* Set to 1 ONLY during Phase 1 HIL testing to cycle synthetic Normal -> Low -> Hidden */
#define BATTERY_HIL_TEST_MODE 0

/* Temporary 333 Hz waveform trace logger (0 for production) */
#define BAT_CHAR_DIAG_MODE     0

#define BAT_ADC_CHANNEL        6   /* GPIO 34 = ADC1_CH6 (configured in app.overlay) */
#define BAT_WAVE_SAMPLES       128 /* 128 x 3ms = ~384 ms anti-aliased waveform window */
#define BAT_PRESENT_DEBOUNCE   3   /* 3 consecutive matching windows (~1.15s) to toggle presence */
#define BAT_CRIT_SUSTAIN_MS    10000LL

static const struct device *const s_adc_dev = DEVICE_DT_GET(DT_NODELABEL(adc0));
static K_MUTEX_DEFINE(s_bat_mutex);

static bool s_adc_ready = false;
static struct battery_status s_status;
static int32_t s_ema_mv = 0;
static int64_t s_crit_since_ms = 0;

/* Rolling high-speed waveform buffer (used from 33ms main loop @ 333 Hz) */
static int16_t s_wave_buf[BAT_WAVE_SAMPLES];
static uint16_t s_wave_idx = 0;
static uint32_t s_wave_win_cnt = 0;
static uint8_t s_pres_match_cnt = 0;
static bool s_pres_candidate = false;

static uint8_t soc_from_mv(int32_t mv)
{
	static const struct {
		int32_t mv;
		uint8_t pct;
	} tbl[] = {
		{ 4150, 100 },
		{ 4050,  90 },
		{ 3950,  80 },
		{ 3860,  70 },
		{ 3790,  60 },
		{ 3740,  50 },
		{ 3690,  40 },
		{ 3640,  30 },
		{ 3580,  20 },
		{ 3480,  10 },
		{ 3350,   5 },
		{ 3200,   0 },
	};

	if (mv >= tbl[0].mv) {
		return 100;
	}
	const size_t n = ARRAY_SIZE(tbl);
	if (mv <= tbl[n - 1].mv) {
		return 0;
	}
	for (size_t i = 0; i < n - 1; i++) {
		if (mv >= tbl[i + 1].mv) {
			int32_t span_mv = tbl[i].mv - tbl[i + 1].mv;
			int32_t span_pct = (int32_t)tbl[i].pct - (int32_t)tbl[i + 1].pct;
			int32_t delta = mv - tbl[i + 1].mv;
			return (uint8_t)(tbl[i + 1].pct + (delta * span_pct) / span_mv);
		}
	}
	return 0;
}

static int read_bat_mv_once(int32_t *out_bat_mv)
{
	if (!s_adc_ready || !out_bat_mv) {
		return -ENODEV;
	}

	uint16_t raw = 0;
	struct adc_sequence seq = {
		.channels = BIT(BAT_ADC_CHANNEL),
		.buffer = &raw,
		.buffer_size = sizeof(raw),
		.resolution = 12,
	};

	int rc = adc_read(s_adc_dev, &seq);
	if (rc < 0) {
		return rc;
	}

	int32_t adc_mv = (int32_t)raw;
	rc = adc_raw_to_millivolts(adc_ref_internal(s_adc_dev), ADC_GAIN_1_4, 12, &adc_mv);
	if (rc < 0) {
		return rc;
	}

	/* E32R28T uses symmetrical 100K/100K divider (R2=100K, R3=100K) + empirical 0.970x ADC1 trim */
	*out_bat_mv = (adc_mv * 2 * 970) / 1000;
	return 0;
}

static void bat_wave_compute_metrics(const int16_t *buf, int count,
				     int32_t *out_avg, int32_t *out_min, int32_t *out_max,
				     int32_t *out_p95_5, int32_t *out_mad10, int32_t *out_d10)
{
	int32_t sum = 0;
	int32_t min_mv = 0x7FFFFFFF;
	int32_t max_mv = -0x7FFFFFFF;
	int16_t sorted[BAT_WAVE_SAMPLES];

	for (int i = 0; i < count; i++) {
		int32_t v = (int32_t)buf[i];
		sum += v;
		if (v < min_mv) min_mv = v;
		if (v > max_mv) max_mv = v;
		sorted[i] = buf[i];
	}
	int32_t avg = sum / count;

	for (int i = 1; i < count; i++) {
		int16_t key = sorted[i];
		int j = i - 1;
		while (j >= 0 && sorted[j] > key) {
			sorted[j + 1] = sorted[j];
			j--;
		}
		sorted[j + 1] = key;
	}
	int idx_lo = (count * 5) / 100;
	int idx_hi = (count - 1) - idx_lo;
	int32_t p95_5 = (int32_t)sorted[idx_hi] - (int32_t)sorted[idx_lo];

	int32_t mad_sum = 0;
	int32_t step_abs_sum = 0;
	for (int i = 0; i < count; i++) {
		int32_t dv = (int32_t)buf[i] - avg;
		mad_sum += (dv < 0) ? -dv : dv;
		if (i > 0) {
			int32_t d = (int32_t)buf[i] - (int32_t)buf[i - 1];
			step_abs_sum += (d < 0) ? -d : d;
		}
	}

	*out_avg = avg;
	*out_min = min_mv;
	*out_max = max_mv;
	*out_p95_5 = p95_5;
	*out_mad10 = (mad_sum * 10) / count;
	*out_d10 = (count > 1) ? ((step_abs_sum * 10) / (count - 1)) : 0;
}

static void apply_window_result(int32_t avg_mv, int32_t min_mv, int32_t max_mv,
				int32_t p95_5, int32_t mad10, int32_t d10,
				bool initial_burst)
{
	int32_t ripple_mv = max_mv - min_mv;
	bool raw_present = false;
	if (avg_mv >= 2600 && avg_mv <= 4450) {
		if (avg_mv >= 3700) {
			/* Anti-aliased 333 Hz gate: real LiPo clamps p95_5<=13 mV, mad10<=41, d10<=41;
			 * unplugged TP4054 C22 sawtooth (~24 ms period) shows p95_5>=62, mad10>=176, d10>=152. */
			raw_present = (p95_5 < 28) && (mad10 < 85) && (d10 < 80);
		} else {
			/* Battery-only deep discharge (<3.70V): no USB TP4054 sawtooth present */
			raw_present = (p95_5 < 80) && (mad10 < 200);
		}
	}
	int64_t now_ms = k_uptime_get();

	k_mutex_lock(&s_bat_mutex, K_FOREVER);

	s_status.avg_mv = avg_mv;
	s_status.min_mv = min_mv;
	s_status.max_mv = max_mv;
	s_status.ripple_mv = ripple_mv;

	if (initial_burst) {
		s_status.present = raw_present;
		s_pres_candidate = raw_present;
		s_pres_match_cnt = 0;
		s_ema_mv = raw_present ? avg_mv : 0;
	} else {
		if (raw_present != s_status.present) {
			if (raw_present == s_pres_candidate) {
				if (++s_pres_match_cnt >= BAT_PRESENT_DEBOUNCE) {
					s_status.present = raw_present;
					s_pres_match_cnt = 0;
					s_ema_mv = raw_present ? avg_mv : 0;
					s_crit_since_ms = 0;
					LOG_INF("Battery presence changed -> %s (avg=%d mV, p95_5=%d mV, mad10=%d, d10=%d)",
						raw_present ? "INSTALLED" : "NOT PRESENT",
						avg_mv, p95_5, mad10, d10);
				}
			} else {
				s_pres_candidate = raw_present;
				s_pres_match_cnt = 1;
			}
		} else {
			s_pres_match_cnt = 0;
			if (s_status.present) {
				s_ema_mv = (s_ema_mv == 0) ? avg_mv : ((7 * s_ema_mv + avg_mv) / 8);
			}
		}
	}

	if (s_status.present) {
		enum bat_prot_stage prev_stage = s_status.stage;
		s_status.voltage_mv = s_ema_mv;
		s_status.percent = soc_from_mv(s_ema_mv);

		/* Hysteretic Low Battery (<= 3500 mV set, >= 3620 mV clear) */
		bool low_active = (prev_stage != BAT_STAGE_NONE) ?
			(s_ema_mv < 3620) : (s_ema_mv <= 3500);

		/* Critical Battery (<= 3300 mV sustained continuously for 10 seconds) */
		if (s_ema_mv <= 3300) {
			if (s_crit_since_ms == 0) {
				s_crit_since_ms = now_ms;
			}
		} else if (s_ema_mv > 3340) {
			s_crit_since_ms = 0;
		}

		if (s_crit_since_ms > 0 && (now_ms - s_crit_since_ms >= BAT_CRIT_SUSTAIN_MS)) {
			s_status.stage = BAT_STAGE_CRITICAL;
		} else if (low_active) {
			s_status.stage = BAT_STAGE_LOW;
		} else {
			s_status.stage = BAT_STAGE_NONE;
		}

		if (s_status.stage != prev_stage) {
			LOG_INF("Battery protection stage %d -> %d (V=%d mV, SoC=%u%%)",
				prev_stage, s_status.stage, s_ema_mv, s_status.percent);
		}
	} else {
		s_status.voltage_mv = avg_mv;
		s_status.percent = 0;
		s_status.stage = BAT_STAGE_NONE;
		s_crit_since_ms = 0;
	}

	k_mutex_unlock(&s_bat_mutex);
}

int battery_mgr_init(void)
{
	if (!device_is_ready(s_adc_dev)) {
		LOG_WRN("ADC0 device not ready; optional LiPo monitor disabled");
		return -ENODEV;
	}

	static const struct adc_channel_cfg ch_cfg = {
		.gain = ADC_GAIN_1_4,
		.reference = ADC_REF_INTERNAL,
		.acquisition_time = ADC_ACQ_TIME_DEFAULT,
		.channel_id = BAT_ADC_CHANNEL,
		.differential = 0,
	};

	int rc = adc_channel_setup(s_adc_dev, &ch_cfg);
	if (rc < 0) {
		LOG_ERR("adc_channel_setup(CH%d) failed (rc=%d)", BAT_ADC_CHANNEL, rc);
		return rc;
	}
	s_adc_ready = true;

	int valid = 0;
	for (int i = 0; i < BAT_WAVE_SAMPLES; i++) {
		int32_t mv = 0;
		if (read_bat_mv_once(&mv) == 0) {
			s_wave_buf[valid++] = (int16_t)mv;
		}
		k_msleep(3);
	}

	if (valid > 0) {
		int32_t avg, min_mv, max_mv, p95_5, mad10, d10;
		bat_wave_compute_metrics(s_wave_buf, valid, &avg, &min_mv, &max_mv, &p95_5, &mad10, &d10);
		apply_window_result(avg, min_mv, max_mv, p95_5, mad10, d10, true);
		struct battery_status st;
		battery_mgr_get_status(&st);
		LOG_INF("Battery ADC Init (GPIO34/CH6 333Hz): avg=%d mV, rip=%d mV, p95_5=%d mV, mad10=%d, d10=%d -> %s (%u%%)",
			st.avg_mv, st.ripple_mv, p95_5, mad10, d10,
			st.present ? "LiPo INSTALLED" : "NO BATTERY", st.percent);
	}

	return 0;
}

void battery_mgr_check_wakeup_guard(void)
{
	if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
		struct battery_status st;
		battery_mgr_get_status(&st);
		if (st.present && st.voltage_mv < 3550) {
			LOG_WRN("Low-Bat wake check: still %d mV (<3550 mV) -> returning to 30s deep sleep",
				st.voltage_mv);
			k_msleep(50);
			esp_sleep_enable_timer_wakeup(30ULL * 1000000ULL);
			esp_deep_sleep_start();
		}
	}
}

void battery_mgr_tick_33ms(void)
{
#if BATTERY_HIL_TEST_MODE
	int64_t now_s = k_uptime_get() / 1000LL;
	k_mutex_lock(&s_bat_mutex, K_FOREVER);
	if (now_s < 15) {
		/* Phase A: Healthy 82% LiPo */
		s_status.present = true;
		s_status.voltage_mv = 3970;
		s_status.avg_mv = 3970;
		s_status.min_mv = 3960;
		s_status.max_mv = 3980;
		s_status.ripple_mv = 20;
		s_status.percent = 82;
		s_status.stage = BAT_STAGE_NONE;
	} else if (now_s < 30) {
		/* Phase B: Low Battery (10%, triggers Low-Bat modal + badge + 25% dim cap) */
		s_status.present = true;
		s_status.voltage_mv = 3480;
		s_status.avg_mv = 3480;
		s_status.min_mv = 3470;
		s_status.max_mv = 3490;
		s_status.ripple_mv = 20;
		s_status.percent = 10;
		s_status.stage = BAT_STAGE_LOW;
	} else {
		/* Phase C: No battery installed -> indicator & warning hidden */
		s_status.present = false;
		s_status.voltage_mv = 4180;
		s_status.avg_mv = 4180;
		s_status.min_mv = 4070;
		s_status.max_mv = 4290;
		s_status.ripple_mv = 220;
		s_status.percent = 0;
		s_status.stage = BAT_STAGE_NONE;
	}
	k_mutex_unlock(&s_bat_mutex);
#endif
}

static void bat_wave_process_window(void)
{
	int32_t avg, min_mv, max_mv, p95_5, mad10, d10;
	bat_wave_compute_metrics(s_wave_buf, BAT_WAVE_SAMPLES, &avg, &min_mv, &max_mv, &p95_5, &mad10, &d10);
	apply_window_result(avg, min_mv, max_mv, p95_5, mad10, d10, false);
	s_wave_win_cnt++;

	static int64_t s_last_diag_log_ms = 0;
	int64_t now_ms = k_uptime_get();
	if (now_ms - s_last_diag_log_ms >= 30000LL) {
		s_last_diag_log_ms = now_ms;
		struct battery_status st;
		battery_mgr_get_status(&st);
		LOG_INF("Battery Diag (GPIO34/CH6 333Hz): avg=%d mV, rip=%d mV, p95_5=%d mV, mad10=%d, d10=%d -> %s (%u%%, stage=%d)",
			st.avg_mv, st.ripple_mv, p95_5, mad10, d10,
			st.present ? "PRESENT" : "NONE", st.percent, st.stage);
	}

#if BAT_CHAR_DIAG_MODE
	if ((s_wave_win_cnt % 4U) == 0U) {
		struct battery_status st;
		battery_mgr_get_status(&st);
		LOG_INF("BAT_WAVE: avg=%d rip=%d p95_5=%d mad10=%d d10=%d -> %s(%u%%)",
			avg, max_mv - min_mv, p95_5, mad10, d10,
			st.present ? "PRES" : "NONE", st.percent);
	}
#endif
}

void battery_mgr_sleep_and_sample_33ms(void)
{
#if BATTERY_HIL_TEST_MODE
	battery_mgr_tick_33ms();
	k_msleep(33);
	return;
#endif
	if (!s_adc_ready) {
		k_msleep(33);
		return;
	}

	for (int sub = 0; sub < 11; sub++) {
		int32_t mv = 0;
		if (read_bat_mv_once(&mv) == 0) {
			s_wave_buf[s_wave_idx++] = (int16_t)mv;
			if (s_wave_idx >= BAT_WAVE_SAMPLES) {
				bat_wave_process_window();
				s_wave_idx = 0;
			}
		}
		k_msleep(3);
	}
}

void battery_mgr_get_status(struct battery_status *out)
{
	if (!out) {
		return;
	}
	k_mutex_lock(&s_bat_mutex, K_FOREVER);
	*out = s_status;
	k_mutex_unlock(&s_bat_mutex);
}

bool battery_mgr_is_present(void)
{
	bool p;
	k_mutex_lock(&s_bat_mutex, K_FOREVER);
	p = s_status.present;
	k_mutex_unlock(&s_bat_mutex);
	return p;
}

uint8_t battery_mgr_get_percent(void)
{
	uint8_t pct;
	k_mutex_lock(&s_bat_mutex, K_FOREVER);
	pct = s_status.present ? s_status.percent : 0;
	k_mutex_unlock(&s_bat_mutex);
	return pct;
}

void battery_mgr_enter_protection_sleep(void)
{
	struct battery_status st;
	battery_mgr_get_status(&st);
	LOG_ERR("CRITICAL LOW BATTERY (%d mV)! Shutting down peripherals and entering 30s deep sleep...",
		st.voltage_mv);
	(void)sen69c_set_measurement_active(false);
	wifi_sntp_request_disconnect();
	power_backlight_enter_critical_sleep();
	k_msleep(200);
	esp_sleep_enable_timer_wakeup(30ULL * 1000000ULL);
	esp_deep_sleep_start();
}
