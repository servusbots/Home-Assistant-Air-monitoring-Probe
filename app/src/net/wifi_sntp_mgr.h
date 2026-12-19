/*
 * Runtime Wi-Fi Connection, SSID Scanner & SNTP Wall-Clock Synchronization
 */

#ifndef WIFI_SNTP_MGR_H_
#define WIFI_SNTP_MGR_H_

#include "app_config.h"

#define WIFI_SCAN_MAX_RESULTS 12

enum probe_wifi_state {
	PROBE_WIFI_DISCONNECTED = 0,
	PROBE_WIFI_CONNECTING,
	PROBE_WIFI_WAITING_IP,
	PROBE_WIFI_CONNECTED_IP,
	PROBE_WIFI_ERROR,
};

enum probe_wifi_err_code {
	WIFI_ERR_NONE = 0,
	WIFI_ERR_AP_NOT_FOUND,
	WIFI_ERR_AUTH_FAIL,
	WIFI_ERR_WPA3_UNSUPP,
	WIFI_ERR_DHCP_TIMEOUT,
	WIFI_ERR_JOIN_FAIL,
};

struct wifi_scan_item {
	char ssid[33];
	int8_t rssi;
};

/**
 * @brief Initialize Zephyr net_mgmt callbacks for Wi-Fi and IPv4 DHCP events.
 */
void wifi_sntp_mgr_init(void);

/**
 * @brief Immediately mark Wi-Fi state as PROBE_WIFI_CONNECTING and clear any
 *        previous error string before queuing an async connect request.
 *        Prevents the 1 Hz UI refresh from snapping back to "Disconnected".
 */
void wifi_sntp_mark_connecting(void);

/**
 * @brief Immediately mark Wi-Fi state as PROBE_WIFI_DISCONNECTED and clear any
 *        previous error code (used when clearing SSID from Screen 4).
 */
void wifi_sntp_mark_disconnected(void);

/**
 * @brief Queue an asynchronous request to connect to Wi-Fi.
 *        Does NOT block the caller or UI thread.
 */
void wifi_sntp_request_connect(void);

/**
 * @brief Queue an asynchronous request to disconnect Wi-Fi on net_hass_tid.
 *        Safe and non-blocking when invoked from the LVGL/main thread.
 */
void wifi_sntp_request_disconnect(void);

/**
 * @brief Check and clear pending asynchronous connect request.
 */
bool wifi_sntp_check_and_clear_connect_req(void);

/**
 * @brief Check and clear pending asynchronous disconnect request.
 */
bool wifi_sntp_check_and_clear_disconnect_req(void);

/**
 * @brief Get current Wi-Fi connection state.
 */
enum probe_wifi_state wifi_sntp_get_state(void);

/**
 * @brief Get lock-free Wi-Fi diagnostic error enum code.
 */
enum probe_wifi_err_code wifi_sntp_get_error_code(void);

/**
 * @brief Get short human-readable diagnostic string for PROBE_WIFI_ERROR
 *        (e.g., "AP Not Found", "Auth/Pwd Fail", "DHCP Timeout").
 */
const char *wifi_sntp_get_error_str(void);

/**
 * @brief Set Wi-Fi diagnostic error code for DHCP timeout reporting.
 */
void wifi_sntp_mark_dhcp_timeout(void);

/**
 * @brief Connect (or reconnect) to the 2.4 GHz Wi-Fi network stored in NVS.
 *        Invoked from background network thread.
 */
int wifi_sntp_connect(const char *ssid, const char *psk);

/**
 * @brief Connect with optional full software radio reset
 *        (esp_wifi_stop() / esp_wifi_start()) to clear wedged ESP32 STA state.
 */
int wifi_sntp_connect_ex(const char *ssid, const char *psk, bool force_radio_reset);

/**
 * @brief Run a safe Zephyr NET_REQUEST_WIFI_SCAN to diagnose why joining
 *        the target SSID failed (missing AP, WPA3-only, auth failure).
 */
void wifi_sntp_diagnose_failure(const char *ssid);

/**
 * @brief Stop any in-flight Wi-Fi join attempt silently while preserving
 *        PROBE_WIFI_ERROR and its diagnostic string on Screen 4.
 */
void wifi_sntp_halt_keep_error(void);

/**
 * @brief Cleanly disconnect Wi-Fi (used when entering POWER_MODE_OFF).
 */
int wifi_sntp_disconnect(void);

/**
 * @brief Trigger an active 2.4 GHz Wi-Fi scan to populate Screen 4's SSID roller.
 */
int wifi_sntp_trigger_scan(void);

/**
 * @brief Query whether Wi-Fi has acquired an IPv4 lease via DHCP.
 */
bool wifi_sntp_is_connected(void);

/**
 * @brief Perform SNTP clock synchronization against pool.ntp.org and update
 *        CLOCK_REALTIME for Screen 1's local clock.
 */
int wifi_sntp_sync_clock(void);

/**
 * @brief Synchronize CLOCK_REALTIME directly from Home Assistant's ESPHome
 *        Native API GetTimeResponse (0x25) epoch timestamp (works even on
 *        offline VLANs without internet NTP access).
 */
void wifi_sntp_set_epoch_from_hass(uint32_t epoch_sec);

/**
 * @brief Format current local wall-clock time using the user's POSIX TZ and
 *        12h/24h preference.
 */
void wifi_sntp_format_time(char *out_buf, size_t buf_len, bool use_24h);

/**
 * @brief Return current UTC epoch timestamp in seconds (or uptime seconds if
 *        SNTP / HASS clock has not synced yet).
 */
int64_t wifi_sntp_get_utc_epoch(void);

/**
 * @brief Get human-readable IPv4 address string (e.g. "192.168.1.105").
 */
const char *wifi_sntp_get_ip_str(void);

/**
 * @brief Get passive Wi-Fi RSSI (dBm) from the last received AP beacon.
 *        Returns -100 if disconnected or unavailable. Zero RF transmission.
 */
int wifi_sntp_get_rssi(void);

#endif /* WIFI_SNTP_MGR_H_ */

