/*
 * Hazard Detection Engine Implementation
 * ELEGOO 2.8" CYD + Sensirion SEN69C Air Monitoring Probe
 */

#include "alarm_mgr.h"
#include "alarm_speaker_driver.h"
#include <zephyr/logging/log.h>
#include <string.h>

LOG_MODULE_REGISTER(alarm_mgr, LOG_LEVEL_INF);

/* 3-Point Moving Median Filter Buffers */
#define MEDIAN_WINDOW 3
static float s_buf_co2[MEDIAN_WINDOW];
static float s_buf_hcho[MEDIAN_WINDOW];
static float s_buf_pm25[MEDIAN_WINDOW];
static float s_buf_nox[MEDIAN_WINDOW];
static float s_buf_voc[MEDIAN_WINDOW];
static uint8_t s_median_fill = 0;
static uint8_t s_median_idx = 0;

/* Persistence Debounce Counters */
static uint8_t s_co2_lethal_count = 0;
static uint8_t s_hcho_lethal_count = 0;
static uint8_t s_pm25_lethal_count = 0;
static uint8_t s_nox_lethal_count = 0;
static uint8_t s_voc_lethal_count = 0;

/* Hysteresis Release Counters (30s dwell = 6 samples at 5s interval) */
#define HYSTERESIS_SAMPLES 6
static uint8_t s_safe_dwell_count = 0;

/* Active State & Snooze Tracking */
static enum alarm_state s_alarm_state = ALARM_STATE_IDLE;
static enum alarm_trigger_cause s_alarm_cause = ALARM_CAUSE_NONE;
static char s_cause_str[64] = "Normal";

static int64_t s_snooze_expire_ms = 0;
static float s_snooze_baseline_co2 = 0.0f;
static float s_snooze_baseline_hcho = 0.0f;
static float s_snooze_baseline_pm25 = 0.0f;

/* Helper: Calculate median of 3 floats */
static float calc_median3(float a, float b, float c)
{
	if ((a <= b && b <= c) || (c <= b && b <= a)) {
		return b;
	}
	if ((b <= a && a <= c) || (c <= a && a <= b)) {
		return a;
	}
	return c;
}

int alarm_mgr_init(void)
{
	(void)alarm_speaker_init();
	s_alarm_state = ALARM_STATE_IDLE;
	s_alarm_cause = ALARM_CAUSE_NONE;
	strcpy(s_cause_str, "Normal");
	s_median_fill = 0;
	s_median_idx = 0;
	s_co2_lethal_count = 0;
	s_hcho_lethal_count = 0;
	s_pm25_lethal_count = 0;
	s_nox_lethal_count = 0;
	s_voc_lethal_count = 0;
	s_safe_dwell_count = 0;
	s_snooze_expire_ms = 0;

	LOG_INF("Alarm Manager & 6-Tier False Alarm Filter initialized");
	return 0;
}

void alarm_mgr_evaluate(struct sen69c_sample *sample)
{
	if (sample == NULL || !sample->valid) {
		return;
	}

	int64_t uptime_ms = k_uptime_get();
	bool in_boot_holdoff = (uptime_ms < ((int64_t)ALARM_BOOT_HOLDOFF_SECONDS * 1000LL));

	/* ======================================================================
	 * Tier 3: 3-Point Moving Median Outlier Rejection
	 * ====================================================================== */
	s_buf_co2[s_median_idx] = sample->values[SENSOR_CO2];
	s_buf_hcho[s_median_idx] = sample->values[SENSOR_HCHO];
	s_buf_pm25[s_median_idx] = sample->values[SENSOR_PM2_5];
	s_buf_nox[s_median_idx] = sample->values[SENSOR_NOX_IDX];
	s_buf_voc[s_median_idx] = sample->values[SENSOR_VOC_IDX];

	s_median_idx = (s_median_idx + 1) % MEDIAN_WINDOW;
	if (s_median_fill < MEDIAN_WINDOW) {
		s_median_fill++;
	}

	float med_co2, med_hcho, med_pm25, med_nox, med_voc;
	if (s_median_fill >= MEDIAN_WINDOW) {
		med_co2  = calc_median3(s_buf_co2[0], s_buf_co2[1], s_buf_co2[2]);
		med_hcho = calc_median3(s_buf_hcho[0], s_buf_hcho[1], s_buf_hcho[2]);
		med_pm25 = calc_median3(s_buf_pm25[0], s_buf_pm25[1], s_buf_pm25[2]);
		med_nox  = calc_median3(s_buf_nox[0], s_buf_nox[1], s_buf_nox[2]);
		med_voc  = calc_median3(s_buf_voc[0], s_buf_voc[1], s_buf_voc[2]);
	} else {
		med_co2  = sample->values[SENSOR_CO2];
		med_hcho = sample->values[SENSOR_HCHO];
		med_pm25 = sample->values[SENSOR_PM2_5];
		med_nox  = sample->values[SENSOR_NOX_IDX];
		med_voc  = sample->values[SENSOR_VOC_IDX];
	}

	/* ======================================================================
	 * Tier 4: Multi-Sample Consecutive Persistence Debounce (3 samples = 15s)
	 * ====================================================================== */
	if (med_co2 >= ALARM_CO2_DEADLY_THRESHOLD_PPM) {
		s_co2_lethal_count++;
	} else {
		s_co2_lethal_count = 0;
	}

	if (med_hcho >= ALARM_HCHO_DEADLY_THRESHOLD_PPB) {
		s_hcho_lethal_count++;
	} else {
		s_hcho_lethal_count = 0;
	}

	if (med_pm25 >= ALARM_PM25_DEADLY_THRESHOLD_UGM3) {
		s_pm25_lethal_count++;
	} else {
		s_pm25_lethal_count = 0;
	}

	if (med_nox >= ALARM_NOX_DEADLY_THRESHOLD_IDX) {
		s_nox_lethal_count++;
	} else {
		s_nox_lethal_count = 0;
	}

	if (med_voc >= ALARM_VOC_DEADLY_THRESHOLD_IDX) {
		s_voc_lethal_count++;
	} else {
		s_voc_lethal_count = 0;
	}

	/* Determine Candidate Threat */
	bool lethal_condition = false;
	enum alarm_trigger_cause candidate_cause = ALARM_CAUSE_NONE;

	if (s_co2_lethal_count >= ALARM_DEBOUNCE_SAMPLES) {
		lethal_condition = true;
		candidate_cause = ALARM_CAUSE_CO2;
	} else if (s_hcho_lethal_count >= ALARM_DEBOUNCE_SAMPLES) {
		lethal_condition = true;
		candidate_cause = ALARM_CAUSE_HCHO;
	} else if (s_pm25_lethal_count >= ALARM_DEBOUNCE_SAMPLES) {
		/* ==============================================================
		 * Tier 5: Moisture vs Smoke Co-Occurrence Filter
		 * If RH > 85% and VOC/NOx/CO2 normal, treat as humidifier/steam
		 * ============================================================== */
		if (sample->values[SENSOR_HUMIDITY] > 85.0f &&
		    med_voc < 150.0f && med_nox < 10.0f && med_co2 < 1000.0f) {
			LOG_WRN("Tier 5 Filter: High PM2.5 suppressed as water aerosol (RH=%.1f%%)",
				(double)sample->values[SENSOR_HUMIDITY]);
			lethal_condition = false;
		} else {
			lethal_condition = true;
			candidate_cause = ALARM_CAUSE_PM25;
		}
	} else if (s_nox_lethal_count >= ALARM_DEBOUNCE_SAMPLES) {
		lethal_condition = true;
		candidate_cause = ALARM_CAUSE_NOX;
	} else if (s_voc_lethal_count >= ALARM_DEBOUNCE_SAMPLES) {
		lethal_condition = true;
		candidate_cause = ALARM_CAUSE_VOC;
	}

	/* ======================================================================
	 * Tier 1: Boot Stabilization Holdoff (120s)
	 * Inhibit acoustic siren unless condition is catastrophic (>2x threshold)
	 * ====================================================================== */
	if (in_boot_holdoff && lethal_condition) {
		bool catastrophic = (med_co2 > 10000.0f || med_hcho > 500.0f || med_pm25 > 500.0f);
		if (!catastrophic) {
			LOG_INF("Tier 1 Holdoff: Siren suppressed during sensor warm-up (uptime %lld ms)",
				uptime_ms);
			s_alarm_state = ALARM_STATE_ADVISORY;
			s_alarm_cause = candidate_cause;
			snprintf(s_cause_str, sizeof(s_cause_str), "Sensors Calibrating (Holdoff)");
			sample->alarm_state = s_alarm_state;
			sample->alarm_cause = s_alarm_cause;
			sample->alarm_cause_str = s_cause_str;
			return;
		}
	}

	/* ======================================================================
	 * State Machine & Snooze Escalation Evaluation
	 * ====================================================================== */
	if (s_alarm_state == ALARM_STATE_SNOOZED) {
		if (uptime_ms >= s_snooze_expire_ms) {
			LOG_INF("Snooze timer expired (10 min)");
			if (lethal_condition) {
				s_alarm_state = ALARM_STATE_DEADLY;
				s_alarm_cause = candidate_cause;
			} else {
				s_alarm_state = ALARM_STATE_IDLE;
				s_alarm_cause = ALARM_CAUSE_NONE;
			}
		} else {
			/* Check for escalation above baseline recorded at snooze */
			bool escalated = false;
			if (candidate_cause == ALARM_CAUSE_CO2 && (med_co2 - s_snooze_baseline_co2) > 1000.0f) {
				escalated = true;
			} else if (candidate_cause == ALARM_CAUSE_HCHO && (med_hcho - s_snooze_baseline_hcho) > 50.0f) {
				escalated = true;
			} else if (candidate_cause == ALARM_CAUSE_PM25 && (med_pm25 - s_snooze_baseline_pm25) > 50.0f) {
				escalated = true;
			}

			if (escalated) {
				LOG_WRN("Snooze cancelled: Toxic condition escalated further!");
				s_alarm_state = ALARM_STATE_DEADLY;
				s_alarm_cause = candidate_cause;
			}
		}
	} else if (lethal_condition) {
		s_alarm_state = ALARM_STATE_DEADLY;
		s_alarm_cause = candidate_cause;
		s_safe_dwell_count = 0;
	} else {
		/* ==============================================================
		 * Tier 6: Deadband Hysteresis (15% drop) & 30s Release Dwell
		 * ============================================================== */
		bool safe = (med_co2 < (ALARM_CO2_DEADLY_THRESHOLD_PPM * ALARM_HYSTERESIS_RATIO)) &&
			    (med_hcho < (ALARM_HCHO_DEADLY_THRESHOLD_PPB * ALARM_HYSTERESIS_RATIO)) &&
			    (med_pm25 < (ALARM_PM25_DEADLY_THRESHOLD_UGM3 * ALARM_HYSTERESIS_RATIO)) &&
			    (med_nox < (ALARM_NOX_DEADLY_THRESHOLD_IDX * ALARM_HYSTERESIS_RATIO)) &&
			    (med_voc < (ALARM_VOC_DEADLY_THRESHOLD_IDX * ALARM_HYSTERESIS_RATIO));

		if (safe) {
			s_safe_dwell_count++;
			if (s_safe_dwell_count >= HYSTERESIS_SAMPLES) {
				s_alarm_state = ALARM_STATE_IDLE;
				s_alarm_cause = ALARM_CAUSE_NONE;
				strcpy(s_cause_str, "Normal");
			}
		} else {
			s_safe_dwell_count = 0;
		}
	}

	/* Update Cause String */
	switch (s_alarm_cause) {
	case ALARM_CAUSE_CO2:
		snprintf(s_cause_str, sizeof(s_cause_str), "LETHAL CO2: %.0f ppm", (double)med_co2);
		break;
	case ALARM_CAUSE_HCHO:
		snprintf(s_cause_str, sizeof(s_cause_str), "TOXIC HCHO: %.0f ppb", (double)med_hcho);
		break;
	case ALARM_CAUSE_PM25:
		snprintf(s_cause_str, sizeof(s_cause_str), "HAZARDOUS PM2.5: %.0f ug/m3", (double)med_pm25);
		break;
	case ALARM_CAUSE_NOX:
		snprintf(s_cause_str, sizeof(s_cause_str), "COMBUSTION NOx: %.0f idx", (double)med_nox);
		break;
	case ALARM_CAUSE_VOC:
		snprintf(s_cause_str, sizeof(s_cause_str), "SOLVENT VOC: %.0f idx", (double)med_voc);
		break;
	case ALARM_CAUSE_TEST:
		snprintf(s_cause_str, sizeof(s_cause_str), "ALARM HARDWARE SELF-TEST");
		break;
	default:
		if (s_alarm_state == ALARM_STATE_SNOOZED) {
			snprintf(s_cause_str, sizeof(s_cause_str), "ACKNOWLEDGED (SNOOZED)");
		} else {
			snprintf(s_cause_str, sizeof(s_cause_str), "Air Quality Normal");
		}
		break;
	}

	/* Actuate Audio Speaker based on Alarm State & User Enable */
	if (g_cfg.alarm_enabled) {
		if (s_alarm_state == ALARM_STATE_DEADLY) {
			alarm_speaker_play_pattern(ALARM_SOUND_DEADLY_T3);
		} else if (s_alarm_state == ALARM_STATE_SNOOZED || s_alarm_state == ALARM_STATE_IDLE) {
			if (alarm_speaker_get_pattern() == ALARM_SOUND_DEADLY_T3) {
				alarm_speaker_silence();
			}
		}
	} else {
		alarm_speaker_silence();
	}

	sample->alarm_state = s_alarm_state;
	sample->alarm_cause = s_alarm_cause;
	sample->alarm_cause_str = s_cause_str;
}

void alarm_mgr_acknowledge_and_snooze(void)
{
	LOG_INF("Alarm ACKNOWLEDGED via Touchscreen. Silencing for 10 minutes.");
	alarm_speaker_silence();
	s_alarm_state = ALARM_STATE_SNOOZED;
	s_snooze_expire_ms = k_uptime_get() + ((int64_t)ALARM_SNOOZE_DURATION_SECONDS * 1000LL);

	/* Capture baseline at moment of acknowledgment */
	s_snooze_baseline_co2 = g_latest_sample.values[SENSOR_CO2];
	s_snooze_baseline_hcho = g_latest_sample.values[SENSOR_HCHO];
	s_snooze_baseline_pm25 = g_latest_sample.values[SENSOR_PM2_5];

	snprintf(s_cause_str, sizeof(s_cause_str), "ACKNOWLEDGED (SNOOZED 10 MIN)");
}

void alarm_mgr_trigger_test(void)
{
	LOG_INF("Triggering manual alarm speaker self-test chime");
	alarm_speaker_play_pattern(ALARM_SOUND_TEST_CHIME);
}

void alarm_mgr_cancel_alarm(void)
{
	alarm_speaker_silence();
	s_alarm_state = ALARM_STATE_IDLE;
	s_alarm_cause = ALARM_CAUSE_NONE;
	strcpy(s_cause_str, "Cancelled");
}

enum alarm_state alarm_mgr_get_state(void)
{
	return s_alarm_state;
}

enum alarm_trigger_cause alarm_mgr_get_cause(void)
{
	return s_alarm_cause;
}

const char *alarm_mgr_get_cause_str(void)
{
	return s_cause_str;
}

int32_t alarm_mgr_get_snooze_remaining_sec(void)
{
	if (s_alarm_state != ALARM_STATE_SNOOZED) {
		return 0;
	}
	int64_t diff_ms = s_snooze_expire_ms - k_uptime_get();
	if (diff_ms <= 0) {
		return 0;
	}
	return (int32_t)(diff_ms / 1000LL);
}

bool alarm_mgr_is_flashing_strobe(void)
{
	return (s_alarm_state == ALARM_STATE_DEADLY);
}
