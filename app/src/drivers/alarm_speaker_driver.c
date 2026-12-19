/*
 * Alarm Speaker PWM Driver Implementation
 * ELEGOO 2.8" CYD (ESP32-2432S028R) + SC8002B Audio Amp on GPIO 26
 */

#include "alarm_speaker_driver.h"
#include "app_config.h"
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(alarm_speaker, LOG_LEVEL_INF);

static const struct pwm_dt_spec s_spk_pwm = PWM_DT_SPEC_GET(DT_ALIAS(speaker_pwm));

static enum alarm_sound_pattern s_current_pattern = ALARM_SOUND_NONE;
static uint16_t s_pattern_step = 0;
static struct k_work_delayable s_pattern_work;
static bool s_is_init = false;

/* Sequencer Step Definition */
struct tone_step {
	uint32_t freq_hz;
	uint16_t duration_ms;
};

/* Temporal-3 Evacuation Siren Sequence (Repeats while active)
 * 3 pulses of 500ms (warbling 2600 Hz / 3100 Hz), 500ms pauses, 1500ms tail silence
 */
static const struct tone_step s_t3_steps[] = {
	/* Pulse 1: 500ms warble (5 x 100ms alternating) */
	{ 2600, 100 }, { 3100, 100 }, { 2600, 100 }, { 3100, 100 }, { 2800, 100 },
	/* Pause 1: 500ms silence */
	{ 0,    500 },
	/* Pulse 2: 500ms warble */
	{ 2600, 100 }, { 3100, 100 }, { 2600, 100 }, { 3100, 100 }, { 2800, 100 },
	/* Pause 2: 500ms silence */
	{ 0,    500 },
	/* Pulse 3: 500ms warble */
	{ 2600, 100 }, { 3100, 100 }, { 2600, 100 }, { 3100, 100 }, { 2800, 100 },
	/* Tail Pause: 1500ms silence */
	{ 0,    1500 },
};
#define T3_STEP_COUNT (sizeof(s_t3_steps) / sizeof(s_t3_steps[0]))

/* Warning Double-Chirp (Repeats every 15 seconds) */
static const struct tone_step s_warning_steps[] = {
	{ 1200, 150 },
	{ 0,    100 },
	{ 1800, 250 },
	{ 0,    14500 }
};
#define WARNING_STEP_COUNT (sizeof(s_warning_steps) / sizeof(s_warning_steps[0]))

/* Advisory Single Harmonic Ping (One-shot) */
static const struct tone_step s_advisory_steps[] = {
	{ 880, 80 },
	{ 0,   10 }
};
#define ADVISORY_STEP_COUNT (sizeof(s_advisory_steps) / sizeof(s_advisory_steps[0]))

/* Self-Test Confirmation Triad (One-shot) */
static const struct tone_step s_test_steps[] = {
	{ 1046, 120 }, /* C6 */
	{ 1318, 120 }, /* E6 */
	{ 1568, 280 }, /* G6 */
	{ 0,    10 }
};
#define TEST_STEP_COUNT (sizeof(s_test_steps) / sizeof(s_test_steps[0]))

void alarm_speaker_set_tone(uint32_t freq_hz, uint8_t volume_pct)
{
	if (!s_is_init || !pwm_is_ready_dt(&s_spk_pwm)) {
		return;
	}

	if (freq_hz == 0 || volume_pct == 0) {
		(void)pwm_set_pulse_dt(&s_spk_pwm, 0);
		return;
	}

	if (volume_pct > 100) {
		volume_pct = 100;
	}

	/* Period in nanoseconds = 1,000,000,000 / freq_hz */
	uint32_t period_ns = 1000000000UL / freq_hz;

	/* Max power on BTL amplifier is at 50% duty cycle.
	 * Scale pulse_ns from 0 up to period_ns / 2 based on volume_pct.
	 */
	uint32_t max_pulse_ns = period_ns / 2UL;
	uint32_t pulse_ns = (max_pulse_ns * (uint32_t)volume_pct) / 100UL;

	if (pulse_ns == 0 && volume_pct > 0) {
		pulse_ns = 1; /* Ensure minimal pulse if volume > 0 */
	}

	(void)pwm_set_dt(&s_spk_pwm, period_ns, pulse_ns);
}

void alarm_speaker_silence(void)
{
	(void)k_work_cancel_delayable(&s_pattern_work);
	s_current_pattern = ALARM_SOUND_NONE;
	s_pattern_step = 0;
	if (s_is_init && pwm_is_ready_dt(&s_spk_pwm)) {
		(void)pwm_set_pulse_dt(&s_spk_pwm, 0);
	}
}

static void pattern_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	if (s_current_pattern == ALARM_SOUND_NONE) {
		alarm_speaker_silence();
		return;
	}

	const struct tone_step *step = NULL;
	uint16_t max_steps = 0;
	bool repeat = false;

	switch (s_current_pattern) {
	case ALARM_SOUND_DEADLY_T3:
		step = &s_t3_steps[s_pattern_step];
		max_steps = T3_STEP_COUNT;
		repeat = true;
		break;
	case ALARM_SOUND_WARNING_CHIRP:
		step = &s_warning_steps[s_pattern_step];
		max_steps = WARNING_STEP_COUNT;
		repeat = true;
		break;
	case ALARM_SOUND_ADVISORY_PING:
		step = &s_advisory_steps[s_pattern_step];
		max_steps = ADVISORY_STEP_COUNT;
		repeat = false;
		break;
	case ALARM_SOUND_TEST_CHIME:
		step = &s_test_steps[s_pattern_step];
		max_steps = TEST_STEP_COUNT;
		repeat = false;
		break;
	default:
		alarm_speaker_silence();
		return;
	}

	if (step == NULL) {
		alarm_speaker_silence();
		return;
	}

	/* Output the step tone using configured runtime volume */
	uint8_t vol = g_cfg.alarm_volume_pct;
	if (vol == 0) {
		vol = 80; /* Default safe audible volume */
	}

	alarm_speaker_set_tone(step->freq_hz, vol);

	/* Advance step counter */
	s_pattern_step++;
	if (s_pattern_step >= max_steps) {
		if (repeat) {
			s_pattern_step = 0;
		} else {
			s_current_pattern = ALARM_SOUND_NONE;
			s_pattern_step = 0;
			k_work_schedule(&s_pattern_work, K_MSEC(step->duration_ms));
			return;
		}
	}

	/* Schedule next step */
	k_work_schedule(&s_pattern_work, K_MSEC(step->duration_ms));
}

void alarm_speaker_play_pattern(enum alarm_sound_pattern pattern)
{
	if (!s_is_init) {
		return;
	}

	if (pattern == ALARM_SOUND_NONE) {
		alarm_speaker_silence();
		return;
	}

	/* Don't restart if already playing the exact same repeating pattern */
	if (s_current_pattern == pattern && (pattern == ALARM_SOUND_DEADLY_T3 || pattern == ALARM_SOUND_WARNING_CHIRP)) {
		return;
	}

	(void)k_work_cancel_delayable(&s_pattern_work);
	s_current_pattern = pattern;
	s_pattern_step = 0;

	/* Trigger first step immediately */
	k_work_schedule(&s_pattern_work, K_NO_WAIT);
}

enum alarm_sound_pattern alarm_speaker_get_pattern(void)
{
	return s_current_pattern;
}

bool alarm_speaker_is_playing(void)
{
	return (s_current_pattern != ALARM_SOUND_NONE);
}

int alarm_speaker_init(void)
{
	if (!pwm_is_ready_dt(&s_spk_pwm)) {
		LOG_WRN("Speaker PWM DT device not ready (check overlay)");
		return -ENODEV;
	}

	k_work_init_delayable(&s_pattern_work, pattern_work_handler);
	s_is_init = true;
	s_current_pattern = ALARM_SOUND_NONE;
	s_pattern_step = 0;

	/* Ensure speaker starts completely silent */
	(void)pwm_set_pulse_dt(&s_spk_pwm, 0);

	LOG_INF("CYD SC8002B Speaker PWM Driver initialized on GPIO 26");
	return 0;
}
