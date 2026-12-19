/*
 * Alarm Speaker PWM Driver for ELEGOO 2.8" CYD (GPIO 26 / LEDC Channel 1)
 *
 * Drives the onboard SC8002B audio amplifier via LEDC Channel 1 to produce
 * ISO/NFPA Temporal-3 evacuation sirens, warning chirps, and advisory chimes.
 */

#ifndef ALARM_SPEAKER_DRIVER_H_
#define ALARM_SPEAKER_DRIVER_H_

#include <zephyr/kernel.h>
#include <stdint.h>
#include <stdbool.h>

enum alarm_sound_pattern {
	ALARM_SOUND_NONE = 0,
	ALARM_SOUND_DEADLY_T3,       /* ISO 7731 / NFPA 72 Temporal-3 Evacuation Siren */
	ALARM_SOUND_WARNING_CHIRP,   /* Urgent double chirp (repeating every 15s) */
	ALARM_SOUND_ADVISORY_PING,   /* Single soft notification ping (one-shot) */
	ALARM_SOUND_TEST_CHIME       /* Ascending triad self-test confirmation */
};

/**
 * @brief Initialize the speaker PWM controller on GPIO 26.
 * @return 0 on success, negative error code on failure.
 */
int alarm_speaker_init(void);

/**
 * @brief Output a steady tone at a given frequency and volume.
 * @param freq_hz Frequency in Hertz (0 to silence).
 * @param volume_pct Volume from 0 to 100%.
 */
void alarm_speaker_set_tone(uint32_t freq_hz, uint8_t volume_pct);

/**
 * @brief Immediately silence audio output.
 */
void alarm_speaker_silence(void);

/**
 * @brief Start non-blocking playback of an alarm sound pattern.
 * @param pattern The pattern enum to execute.
 */
void alarm_speaker_play_pattern(enum alarm_sound_pattern pattern);

/**
 * @brief Get the currently active sound pattern.
 */
enum alarm_sound_pattern alarm_speaker_get_pattern(void);

/**
 * @brief Check if an alarm tone or pattern is currently playing.
 */
bool alarm_speaker_is_playing(void);

#endif /* ALARM_SPEAKER_DRIVER_H_ */
