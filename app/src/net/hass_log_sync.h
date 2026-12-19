/*
 * Home Assistant Auto-Sync Log Worker Header
 * Automatically uploads offline MicroSD CSV logs to Home Assistant upon Wi-Fi connection
 */

#ifndef HASS_LOG_SYNC_H_
#define HASS_LOG_SYNC_H_

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initialize the Home Assistant offline log sync manager.
 */
void hass_log_sync_init(void);

/**
 * @brief Step the automatic sync worker: checks for unsynced CSV files and uploads to HA.
 */
void hass_log_sync_process(void);

/**
 * @brief Get human-readable status string of current log sync activity.
 */
const char *hass_log_sync_get_status_str(void);

#endif /* HASS_LOG_SYNC_H_ */
