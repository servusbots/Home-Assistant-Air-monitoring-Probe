/*
 * Optional 1S LiPo Battery ADC Monitor & 2-Stage Low-Battery Protection
 * Hardware (E32R28T Schematic): BAT+ -> 100K (R2) -> GPIO34 (ADC1_CH6) -> 100K (R3) || 200nF -> GND
 */

#ifndef BATTERY_MGR_H_
#define BATTERY_MGR_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum bat_prot_stage {
	BAT_STAGE_NONE = 0,     /* Normal battery or no battery installed */
	BAT_STAGE_LOW = 1,      /* <= 3500 mV (~10%): Low-Bat warning + 25% backlight cap */
	BAT_STAGE_CRITICAL = 2  /* <= 3300 mV sustained 10s: Critical -> ESP32 deep sleep */
};

struct battery_status {
	bool present;
	int32_t voltage_mv;
	int32_t avg_mv;
	int32_t min_mv;
	int32_t max_mv;
	int32_t ripple_mv;
	uint8_t percent;
	enum bat_prot_stage stage;
};

/**
 * @brief Initialize ADC1_CH6 (GPIO 34) and run initial 16-sample detection burst.
 */
int battery_mgr_init(void);

/**
 * @brief Deep-sleep wake guard: if woken by timer from critical protection and
 *        battery is still attached & < 3550 mV, re-enter 30s deep sleep immediately.
 */
void battery_mgr_check_wakeup_guard(void);

/**
 * @brief Non-blocking 33 ms sample step (accumulates 16-sample ~528 ms windows).
 */
void battery_mgr_tick_33ms(void);

/**
 * @brief 33 ms LVGL frame sleep interleaved with 3 ms (333 Hz) GPIO 34 ADC sampling.
 */
void battery_mgr_sleep_and_sample_33ms(void);

/**
 * @brief Thread-safe getter for latest battery telemetry.
 */
void battery_mgr_get_status(struct battery_status *out);

/**
 * @brief Convenience check for optional battery presence.
 */
bool battery_mgr_is_present(void);

/**
 * @brief Convenience getter for smoothed battery percentage (0..100).
 */
uint8_t battery_mgr_get_percent(void);

/**
 * @brief Shut down SEN69C fan, Wi-Fi, and display, then enter 30s ESP32 deep sleep.
 */
void battery_mgr_enter_protection_sleep(void);

#ifdef __cplusplus
}
#endif

#endif /* BATTERY_MGR_H_ */
