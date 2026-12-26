/*
 * Home Assistant Integration via ESPHome Native API (TCP Port 6053 + mDNS)
 * Allows the Zephyr RTOS Air Monitoring Probe to be auto-discovered and
 * controlled by Home Assistant's built-in ESPHome integration with zero
 * MQTT broker configuration required.
 */

#ifndef HASS_ESPHOME_API_H_
#define HASS_ESPHOME_API_H_

#include <zephyr/net/net_ip.h>
#include "app_config.h"

/**
 * @brief Initialize the ESPHome Native API TCP server (port 6053) and mDNS
 *        (_esphomelib._tcp.local) service advertisement.
 */
void hass_esphome_init(void);

/**
 * @brief Step the non-blocking ESPHome Native API TCP socket server (accepts
 *        Home Assistant connections on port 6053, handles Protobuf handshakes,
 *        entity discovery, ping keepalives, time sync, and remote commands).
 */
void hass_esphome_process(void);

/**
 * @brief Stream the latest 10-channel SEN69C sample and smart-appliance
 *        demand states (purifier, ventilation fan, AC cooling, alert status,
 *        and power mode) to an active Home Assistant ESPHome API subscriber.
 */
int hass_esphome_publish_telemetry(const struct sen69c_sample *sample);

/**
 * @brief Notify Home Assistant immediately when the 3-state Power Mode is
 *        changed locally on Screen 4 or via touch wakeup.
 */
int hass_esphome_publish_power_mode(enum app_power_mode mode);

/**
 * @brief Notify Home Assistant when Master Life-Safety Alerts are toggled.
 */
int hass_esphome_publish_alerts_enabled(bool enabled);

/**
 * @brief Notify Home Assistant of current display orientation state.
 */
int hass_esphome_publish_orientation(uint8_t orientation);

/**
 * @brief Notify Home Assistant of current screen backlight brightness (5-100%).
 */
int hass_esphome_publish_brightness(uint8_t brightness_pct);

/**
 * @brief Notify Home Assistant of firmware update entity state / progress.
 */
int hass_esphome_publish_update_state(void);

/**
 * @brief Query whether a Home Assistant instance is currently connected and
 *        subscribed to the ESPHome Native API stream on port 6053.
 */
bool hass_esphome_is_connected(void);

/**
 * @brief Retrieve the IPv4 address of the connected Home Assistant client.
 */
bool hass_esphome_get_client_ip(struct in_addr *out_ip);

/**
 * @brief Latch pending power mode / alerts state to suppress stale telemetry
 *        overwrite during cross-thread UI drain (called by Web /api/control).
 */
void hass_esphome_mark_pending_power_mode(enum app_power_mode mode);
void hass_esphome_mark_pending_alerts(bool enabled);

#endif /* HASS_ESPHOME_API_H_ */

