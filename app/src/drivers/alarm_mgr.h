/*
 * Hazard Detection Engine & False Alarm Reduction State Machine
 *
 * Implements 6-tier false alarm reduction, locked-in deadly thresholds,
 * anti-spike debounce, 30-second hysteresis release, and 10-minute snooze escalation.
 */

#ifndef ALARM_MGR_H_
#define ALARM_MGR_H_

#include "app_config.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize the alarm manager and acoustic driver.
 */
int alarm_mgr_init(void);

/**
 * @brief Run 6-tier false alarm evaluation against the latest 5s sensor sample.
 * @param sample Pointer to the live SEN69C sample.
 */
void alarm_mgr_evaluate(struct sen69c_sample *sample);

/**
 * @brief User touch acknowledgment: silences speaker, stops red strobe,
 *        and starts 10-minute snooze window.
 */
void alarm_mgr_acknowledge_and_snooze(void);

/**
 * @brief Trigger a 3-second self-test alarm chime.
 */
void alarm_mgr_trigger_test(void);

/**
 * @brief Cancel active alarm remotely.
 */
void alarm_mgr_cancel_alarm(void);

/**
 * @brief Current alarm evaluation state.
 */
enum alarm_state alarm_mgr_get_state(void);

/**
 * @brief Specific chemical/particulate cause of the active alarm.
 */
enum alarm_trigger_cause alarm_mgr_get_cause(void);

/**
 * @brief Human-readable alarm cause string for display and HASS.
 */
const char *alarm_mgr_get_cause_str(void);

/**
 * @brief Remaining snooze seconds (or 0 if not snoozed).
 */
int32_t alarm_mgr_get_snooze_remaining_sec(void);

/**
 * @brief Check if visual flashing red strobe is currently active.
 */
bool alarm_mgr_is_flashing_strobe(void);

#endif /* ALARM_MGR_H_ */
