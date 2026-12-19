/*
 * Runtime Wi-Fi Connection Manager & SNTP Time Synchronization Implementation
 */

#define _POSIX_C_SOURCE 200809L

#include "wifi_sntp_mgr.h"
#include "app_config.h"
#include "nvs_settings.h"
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/wifi_mgmt.h>
#include <esp_wifi.h>
#include <esp_err.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

LOG_MODULE_REGISTER(wifi_sntp, LOG_LEVEL_INF);

static struct net_mgmt_event_callback s_wifi_cb;
static struct net_mgmt_event_callback s_ipv4_cb;
static struct net_mgmt_event_callback s_scan_cb;
static K_MUTEX_DEFINE(s_wifi_ctrl_mutex);
static atomic_t s_wifi_has_ip = ATOMIC_INIT(0);
static atomic_t s_wifi_state = ATOMIC_INIT(PROBE_WIFI_DISCONNECTED);
static atomic_t s_connect_requested = ATOMIC_INIT(0);
static atomic_t s_disconnect_requested = ATOMIC_INIT(0);
static atomic_t s_ignore_disc_events = ATOMIC_INIT(0);
static atomic_t s_scan_in_flight = ATOMIC_INIT(0);
static K_SEM_DEFINE(s_disc_sem, 0, 1);
static K_SEM_DEFINE(s_scan_done_sem, 0, 1);
static bool s_clock_synced;
static int64_t s_epoch_offset_sec;

static atomic_t s_wifi_err_code = ATOMIC_INIT(WIFI_ERR_NONE);

/* Last targeted diagnostic scan match (protected by s_scan_lock) */
static struct k_spinlock s_scan_lock;
static char s_scan_target_ssid[33];
static bool s_scan_found;
static int8_t s_scan_rssi = -100;
static uint8_t s_scan_ch;
static uint8_t s_scan_sec = WIFI_SECURITY_TYPE_UNKNOWN;
static uint16_t s_scan_total_aps;

static const char *err_code_to_str(enum probe_wifi_err_code code)
{
	switch (code) {
	case WIFI_ERR_AP_NOT_FOUND:
		return "AP Not Found";
	case WIFI_ERR_AUTH_FAIL:
		return "Auth/Pwd Fail";
	case WIFI_ERR_WPA3_UNSUPP:
		return "WPA3 Not Supp.";
	case WIFI_ERR_DHCP_TIMEOUT:
		return "DHCP Timeout";
	case WIFI_ERR_JOIN_FAIL:
	case WIFI_ERR_NONE:
	default:
		return "Connect Failed";
	}
}

static bool wifi_wait_sta_idle(struct net_if *iface, int timeout_ms)
{
	if (!iface) {
		return false;
	}
	int elapsed = 0;
	while (elapsed <= timeout_ms) {
		struct wifi_iface_status ist = { 0 };
		if (net_mgmt(NET_REQUEST_WIFI_IFACE_STATUS, iface,
			     &ist, sizeof(ist)) == 0 &&
		    ist.state == WIFI_STATE_DISCONNECTED) {
			return true;
		}
		k_msleep(25);
		elapsed += 25;
	}
	return false;
}

static void wifi_apply_rf_tuning(void)
{
	esp_err_t ps_rc = esp_wifi_set_ps(WIFI_PS_NONE);
	/* 72 quarter-dBm = 18.0 dBm (vs 20 dBm default) to prevent CYD 3.3V LDO droop on TX bursts */
	esp_err_t tx_rc = esp_wifi_set_max_tx_power(72);
	LOG_INF("Wi-Fi RF tuning applied: PS=NONE (rc=%d), max_tx=18.0dBm (rc=%d)",
		(int)ps_rc, (int)tx_rc);
}

/* Caller MUST hold s_wifi_ctrl_mutex */
static int wifi_radio_soft_reset(struct net_if *iface)
{
	atomic_inc(&s_ignore_disc_events);
	atomic_set(&s_wifi_has_ip, 0);
	if (iface) {
		net_dhcpv4_stop(iface);
	}

	LOG_INF("Performing Wi-Fi soft radio reset (stop/start) to clear STA state...");
	(void)esp_wifi_disconnect();
	esp_err_t stop_rc = esp_wifi_stop();
	if (stop_rc != ESP_OK && stop_rc != ESP_ERR_WIFI_NOT_STARTED) {
		LOG_WRN("esp_wifi_stop() returned %d during soft reset", (int)stop_rc);
	}
	k_msleep(120);

	esp_err_t mode_rc = esp_wifi_set_mode(ESP32_WIFI_MODE_STA);
	if (mode_rc != ESP_OK) {
		LOG_ERR("esp_wifi_set_mode(STA) failed (%d) during soft reset", (int)mode_rc);
	}

	esp_err_t start_rc = esp_wifi_start();
	if (start_rc != ESP_OK) {
		LOG_ERR("esp_wifi_start() failed (%d) during soft reset", (int)start_rc);
		atomic_dec(&s_ignore_disc_events);
		return -EIO;
	}

	bool ready = wifi_wait_sta_idle(iface, 600);
	if (!ready) {
		LOG_ERR("Wi-Fi soft radio reset timed out waiting for ESP32_STA_STARTED");
		atomic_dec(&s_ignore_disc_events);
		return -ETIMEDOUT;
	}

	wifi_apply_rf_tuning();
	k_msleep(50);
	atomic_dec(&s_ignore_disc_events);
	LOG_INF("Wi-Fi soft radio reset complete (STA restarted cleanly)");
	return 0;
}

static void wifi_scan_event_handler(struct net_mgmt_event_callback *cb,
				    uint32_t mgmt_event, struct net_if *iface)
{
	ARG_UNUSED(iface);

	if (mgmt_event == NET_EVENT_WIFI_SCAN_RESULT) {
		if (atomic_get(&s_scan_in_flight) == 0) {
			return;
		}
		const struct wifi_scan_result *res =
			(const struct wifi_scan_result *)cb->info;
		if (!res || res->ssid_length == 0) {
			return;
		}
		k_spinlock_key_t key = k_spin_lock(&s_scan_lock);
		s_scan_total_aps++;
		size_t tgt_len = strlen(s_scan_target_ssid);
		if (tgt_len > 0 && res->ssid_length == tgt_len &&
		    memcmp(res->ssid, s_scan_target_ssid, tgt_len) == 0) {
			if (!s_scan_found || res->rssi > s_scan_rssi) {
				s_scan_found = true;
				s_scan_rssi = res->rssi;
				s_scan_ch = res->channel;
				s_scan_sec = (uint8_t)res->security;
			}
		}
		k_spin_unlock(&s_scan_lock, key);
	} else if (mgmt_event == NET_EVENT_WIFI_SCAN_DONE) {
		if (atomic_cas(&s_scan_in_flight, 1, 0)) {
			k_sem_give(&s_scan_done_sem);
		}
	}
}

static void wifi_mgmt_event_handler(struct net_mgmt_event_callback *cb,
				    uint32_t mgmt_event, struct net_if *iface)
{
	switch (mgmt_event) {
	case NET_EVENT_WIFI_CONNECT_RESULT: {
		const struct wifi_status *status =
			(const struct wifi_status *)cb->info;
		if (status && status->status == 0) {
			LOG_INF("Wi-Fi connected to AP. Requesting DHCPv4 lease...");
			atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
			atomic_set(&s_wifi_state, PROBE_WIFI_WAITING_IP);
			net_dhcpv4_start(iface);
		} else {
			LOG_WRN("Wi-Fi connect failed (status=%d)",
				status ? status->status : -1);
			atomic_set(&s_wifi_has_ip, 0);
			if (atomic_get(&s_wifi_err_code) == WIFI_ERR_NONE) {
				atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
			}
			atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
		}
		break;
	}
	case NET_EVENT_WIFI_DISCONNECT_RESULT: {
		const struct wifi_status *st =
			(const struct wifi_status *)cb->info;
		k_sem_give(&s_disc_sem);
		if (atomic_get(&s_ignore_disc_events) > 0) {
			LOG_INF("Ignoring stale disconnect during Wi-Fi switch/reset");
			break;
		}
		enum probe_wifi_state prev =
			(enum probe_wifi_state)atomic_get(&s_wifi_state);
		int disc_status = st ? st->status : 0;
		atomic_set(&s_wifi_has_ip, 0);
		net_dhcpv4_stop(iface);

		if (disc_status != 0 ||
		    prev == PROBE_WIFI_CONNECTING ||
		    prev == PROBE_WIFI_WAITING_IP) {
			LOG_WRN("Wi-Fi join/link failed (prev=%d, status=%d)",
				(int)prev, disc_status);
			if (prev == PROBE_WIFI_WAITING_IP && disc_status == 0 &&
			    atomic_get(&s_wifi_err_code) == WIFI_ERR_NONE) {
				atomic_set(&s_wifi_err_code, WIFI_ERR_DHCP_TIMEOUT);
			} else if (atomic_get(&s_wifi_err_code) == WIFI_ERR_NONE) {
				atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
			}
			atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
		} else {
			LOG_INF("Wi-Fi disconnected");
			atomic_set(&s_wifi_state, PROBE_WIFI_DISCONNECTED);
		}
		break;
	}
	case NET_EVENT_IPV4_ADDR_ADD:
		LOG_INF("IPv4 DHCP lease acquired: IP %s", wifi_sntp_get_ip_str());
		atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
		atomic_set(&s_wifi_has_ip, 1);
		atomic_set(&s_wifi_state, PROBE_WIFI_CONNECTED_IP);
		break;
	case NET_EVENT_IPV4_ADDR_DEL:
		LOG_INF("IPv4 address removed");
		atomic_set(&s_wifi_has_ip, 0);
		if (atomic_get(&s_wifi_state) == PROBE_WIFI_CONNECTED_IP) {
			atomic_set(&s_wifi_state, PROBE_WIFI_DISCONNECTED);
		}
		break;
	default:
		break;
	}
}

void wifi_sntp_mgr_init(void)
{
	net_mgmt_init_event_callback(&s_wifi_cb, wifi_mgmt_event_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT |
				     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&s_wifi_cb);

	net_mgmt_init_event_callback(&s_scan_cb, wifi_scan_event_handler,
				     NET_EVENT_WIFI_SCAN_RESULT |
				     NET_EVENT_WIFI_SCAN_DONE);
	net_mgmt_add_event_callback(&s_scan_cb);

	net_mgmt_init_event_callback(&s_ipv4_cb, wifi_mgmt_event_handler,
				     NET_EVENT_IPV4_ADDR_ADD |
				     NET_EVENT_IPV4_ADDR_DEL);
	net_mgmt_add_event_callback(&s_ipv4_cb);

	wifi_apply_rf_tuning();
}

void wifi_sntp_mark_connecting(void)
{
	atomic_set(&s_disconnect_requested, 0);
	atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
	atomic_set(&s_wifi_state, PROBE_WIFI_CONNECTING);
}

void wifi_sntp_mark_disconnected(void)
{
	atomic_set(&s_wifi_has_ip, 0);
	atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
	atomic_set(&s_wifi_state, PROBE_WIFI_DISCONNECTED);
}

void wifi_sntp_request_connect(void)
{
	atomic_set(&s_disconnect_requested, 0);
	atomic_set(&s_connect_requested, 1);
}

void wifi_sntp_request_disconnect(void)
{
	atomic_set(&s_connect_requested, 0);
	atomic_set(&s_disconnect_requested, 1);
}

bool wifi_sntp_check_and_clear_connect_req(void)
{
	return atomic_cas(&s_connect_requested, 1, 0);
}

bool wifi_sntp_check_and_clear_disconnect_req(void)
{
	return atomic_cas(&s_disconnect_requested, 1, 0);
}

enum probe_wifi_state wifi_sntp_get_state(void)
{
	return (enum probe_wifi_state)atomic_get(&s_wifi_state);
}

enum probe_wifi_err_code wifi_sntp_get_error_code(void)
{
	return (enum probe_wifi_err_code)atomic_get(&s_wifi_err_code);
}

const char *wifi_sntp_get_error_str(void)
{
	return err_code_to_str((enum probe_wifi_err_code)atomic_get(&s_wifi_err_code));
}

void wifi_sntp_mark_dhcp_timeout(void)
{
	atomic_set(&s_wifi_err_code, WIFI_ERR_DHCP_TIMEOUT);
	atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
}

void wifi_sntp_halt_keep_error(void)
{
	/* Do not clobber a manual Save & Join tapped during recovery/scan */
	if (atomic_get(&s_connect_requested) != 0) {
		return;
	}

	k_mutex_lock(&s_wifi_ctrl_mutex, K_FOREVER);
	if (atomic_get(&s_connect_requested) == 0) {
		atomic_inc(&s_ignore_disc_events);
		k_sem_reset(&s_disc_sem);
		(void)esp_wifi_disconnect();
		(void)k_sem_take(&s_disc_sem, K_MSEC(400));
		atomic_dec(&s_ignore_disc_events);
		atomic_set(&s_wifi_has_ip, 0);
		atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
	}
	k_mutex_unlock(&s_wifi_ctrl_mutex);
}

/* Returns: 1 = found, 0 = scan completed & AP not found, -1 = scan error/aborted/timeout.
 * Caller MUST hold s_wifi_ctrl_mutex. */
static int wifi_run_target_scan(const char *ssid, uint8_t *out_sec,
				int8_t *out_rssi, uint8_t *out_ch)
{
	struct net_if *iface = net_if_get_default();
	if (!iface || !ssid || ssid[0] == '\0') {
		return -1;
	}

	if (atomic_get(&s_connect_requested) != 0 ||
	    atomic_get(&s_disconnect_requested) != 0) {
		return -1;
	}

	/* Ensure STA is fully idle (WIFI_STATE_DISCONNECTED) BEFORE calling NET_REQUEST_WIFI_SCAN,
	 * otherwise Zephyr 3.7 esp32_wifi_scan() can leave data->scan_cb stuck non-NULL on error. */
	atomic_inc(&s_ignore_disc_events);
	k_sem_reset(&s_disc_sem);
	(void)net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
	bool idle = wifi_wait_sta_idle(iface, 800);
	atomic_dec(&s_ignore_disc_events);

	if (!idle) {
		LOG_WRN("Diagnostic Wi-Fi scan skipped: STA not idle");
		return -1;
	}

	if (atomic_get(&s_connect_requested) != 0 ||
	    atomic_get(&s_disconnect_requested) != 0) {
		return -1;
	}

	if (atomic_get(&s_scan_in_flight) != 0) {
		LOG_WRN("Diagnostic Wi-Fi scan skipped: previous scan still active");
		return -1;
	}

	k_spinlock_key_t key = k_spin_lock(&s_scan_lock);
	memset(s_scan_target_ssid, 0, sizeof(s_scan_target_ssid));
	strncpy(s_scan_target_ssid, ssid, sizeof(s_scan_target_ssid) - 1);
	s_scan_found = false;
	s_scan_rssi = -100;
	s_scan_ch = 0;
	s_scan_sec = WIFI_SECURITY_TYPE_UNKNOWN;
	s_scan_total_aps = 0;
	k_spin_unlock(&s_scan_lock, key);

	k_sem_reset(&s_scan_done_sem);
	atomic_set(&s_scan_in_flight, 1);

	int rc = net_mgmt(NET_REQUEST_WIFI_SCAN, iface, NULL, 0);
	if (rc != 0) {
		atomic_set(&s_scan_in_flight, 0);
		LOG_WRN("Diagnostic Wi-Fi scan request failed (rc=%d)", rc);
		return -1;
	}

	if (k_sem_take(&s_scan_done_sem, K_MSEC(4500)) != 0) {
		atomic_set(&s_scan_in_flight, 0);
		LOG_WRN("Diagnostic Wi-Fi scan timed out");
		return -1;
	}

	key = k_spin_lock(&s_scan_lock);
	bool found = s_scan_found;
	int8_t rssi = s_scan_rssi;
	uint8_t ch = s_scan_ch;
	uint8_t sec = s_scan_sec;
	uint16_t total = s_scan_total_aps;
	k_spin_unlock(&s_scan_lock, key);

	if (found) {
		LOG_INF("Diag scan: FOUND '%s' (ch=%u, rssi=%ddBm, sec=%u, total_aps=%u)",
			ssid, (unsigned int)ch, (int)rssi, (unsigned int)sec, (unsigned int)total);
		if (out_sec) {
			*out_sec = sec;
		}
		if (out_rssi) {
			*out_rssi = rssi;
		}
		if (out_ch) {
			*out_ch = ch;
		}
		return 1;
	}

	LOG_WRN("Diag scan: AP '%s' NOT found on 2.4GHz (total_aps=%u)",
		ssid, (unsigned int)total);
	return 0;
}

void wifi_sntp_diagnose_failure(const char *ssid)
{
	if (atomic_get(&s_connect_requested) != 0 ||
	    atomic_get(&s_disconnect_requested) != 0) {
		return;
	}

	if (!ssid || ssid[0] == '\0') {
		atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
		return;
	}

	uint8_t sec = WIFI_SECURITY_TYPE_UNKNOWN;
	int8_t rssi = -100;
	uint8_t ch = 0;

	k_mutex_lock(&s_wifi_ctrl_mutex, K_FOREVER);
	int scan_rc = wifi_run_target_scan(ssid, &sec, &rssi, &ch);
	k_mutex_unlock(&s_wifi_ctrl_mutex);

	/* Abort updating error state if user initiated a new Save & Join during scan */
	if (atomic_get(&s_connect_requested) != 0 ||
	    atomic_get(&s_disconnect_requested) != 0) {
		return;
	}

	if (scan_rc == 0) {
		atomic_set(&s_wifi_err_code, WIFI_ERR_AP_NOT_FOUND);
	} else if (scan_rc < 0) {
		if (atomic_get(&s_wifi_err_code) == WIFI_ERR_NONE) {
			atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
		}
	} else if (sec == WIFI_SECURITY_TYPE_SAE &&
		   !IS_ENABLED(CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE)) {
		atomic_set(&s_wifi_err_code, WIFI_ERR_WPA3_UNSUPP);
	} else {
		if (sec == WIFI_SECURITY_TYPE_UNKNOWN) {
			LOG_WRN("AP '%s' reports mixed/transition security (sec=UNKNOWN)", ssid);
		}
		atomic_set(&s_wifi_err_code, WIFI_ERR_AUTH_FAIL);
	}
	LOG_WRN("Wi-Fi diagnostic classification for '%s': %s",
		ssid, wifi_sntp_get_error_str());
}

int wifi_sntp_connect_ex(const char *ssid, const char *psk, bool force_radio_reset)
{
	struct net_if *iface = net_if_get_default();

	if (!ssid || ssid[0] == '\0') {
		LOG_INF("No Wi-Fi SSID configured yet (use Screen 4 Setup Menu)");
		atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
		if (iface) {
			(void)wifi_sntp_disconnect();
		} else {
			atomic_set(&s_wifi_has_ip, 0);
			atomic_set(&s_wifi_state, PROBE_WIFI_DISCONNECTED);
		}
		return -ENOENT;
	}

	if (!iface) {
		atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
		atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
		return -ENODEV;
	}

	k_mutex_lock(&s_wifi_ctrl_mutex, K_FOREVER);

	if (atomic_get(&s_disconnect_requested) != 0) {
		k_mutex_unlock(&s_wifi_ctrl_mutex);
		return -ECANCELED;
	}

	net_dhcpv4_stop(iface);

	/* Mark CONNECTING immediately so Screen 4 never snaps back during reset/handoff */
	atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
	atomic_set(&s_wifi_has_ip, 0);
	atomic_set(&s_wifi_state, PROBE_WIFI_CONNECTING);

	wifi_ap_record_t ap_info;
	bool currently_assoc = (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK);

	if (force_radio_reset) {
		(void)wifi_radio_soft_reset(iface);
	} else if (currently_assoc) {
		atomic_inc(&s_ignore_disc_events);
		k_sem_reset(&s_disc_sem);
		LOG_INF("Disconnecting active AP before switching to '%s'...", ssid);
		(void)net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
		(void)k_sem_take(&s_disc_sem, K_MSEC(800));
		(void)wifi_wait_sta_idle(iface, 400);
		atomic_dec(&s_ignore_disc_events);
	}

	if (atomic_get(&s_disconnect_requested) != 0) {
		k_mutex_unlock(&s_wifi_ctrl_mutex);
		return -ECANCELED;
	}

	/* Keep CONNECTING active after disconnect/reset */
	atomic_set(&s_wifi_state, PROBE_WIFI_CONNECTING);

	struct wifi_connect_req_params params = { 0 };
	params.ssid = (const uint8_t *)ssid;
	params.ssid_length = strlen(ssid);
	params.psk = (const uint8_t *)psk;
	params.psk_length = psk ? strlen(psk) : 0;
	params.channel = WIFI_CHANNEL_ANY;
	params.security = (params.psk_length > 0) ?
			  WIFI_SECURITY_TYPE_PSK : WIFI_SECURITY_TYPE_NONE;
	params.band = WIFI_FREQ_BAND_2_4_GHZ;
	params.mfp = WIFI_MFP_OPTIONAL;

	/* Allow at most 1 internal soft-reset recovery when force_radio_reset was false
	 * (prevents nested 2x2 reset storms; main.c owns the 2-attempt cap). */
	int max_tries = force_radio_reset ? 1 : 2;
	int rc = -EIO;
	for (int attempt = 0; attempt < max_tries; attempt++) {
		LOG_INF("Connecting to Wi-Fi SSID '%s' (drv try %d/%d)...",
			ssid, attempt + 1, max_tries);
		rc = net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &params, sizeof(params));
		if (rc == 0) {
			k_mutex_unlock(&s_wifi_ctrl_mutex);
			return 0;
		}
		if (rc == -EINVAL) {
			LOG_WRN("Wi-Fi connect rejected invalid params (-EINVAL) for '%s'", ssid);
			atomic_set(&s_wifi_err_code, WIFI_ERR_AUTH_FAIL);
			atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
			k_mutex_unlock(&s_wifi_ctrl_mutex);
			return rc;
		}
		if (attempt + 1 < max_tries &&
		    (rc == -EALREADY || rc == -EIO || rc == -EAGAIN)) {
			LOG_WRN("Wi-Fi connect returned %d -> soft radio reset & retry", rc);
			(void)wifi_radio_soft_reset(iface);
			atomic_set(&s_wifi_state, PROBE_WIFI_CONNECTING);
		} else {
			break;
		}
	}

	LOG_WRN("net_mgmt NET_REQUEST_WIFI_CONNECT failed: %d", rc);
	atomic_set(&s_wifi_err_code, WIFI_ERR_JOIN_FAIL);
	atomic_set(&s_wifi_state, PROBE_WIFI_ERROR);
	k_mutex_unlock(&s_wifi_ctrl_mutex);
	return rc;
}

int wifi_sntp_connect(const char *ssid, const char *psk)
{
	return wifi_sntp_connect_ex(ssid, psk, false);
}

int wifi_sntp_disconnect(void)
{
	struct net_if *iface = net_if_get_default();
	if (!iface) {
		return -ENODEV;
	}
	k_mutex_lock(&s_wifi_ctrl_mutex, K_FOREVER);
	atomic_inc(&s_ignore_disc_events);
	k_sem_reset(&s_disc_sem);
	atomic_set(&s_wifi_has_ip, 0);
	atomic_set(&s_wifi_err_code, WIFI_ERR_NONE);
	atomic_set(&s_wifi_state, PROBE_WIFI_DISCONNECTED);
	net_dhcpv4_stop(iface);
	int rc = net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
	if (rc == 0) {
		(void)k_sem_take(&s_disc_sem, K_MSEC(500));
	}
	atomic_dec(&s_ignore_disc_events);
	k_mutex_unlock(&s_wifi_ctrl_mutex);
	return rc;
}

int wifi_sntp_trigger_scan(void)
{
	struct net_if *iface = net_if_get_default();
	if (!iface) {
		return -ENODEV;
	}
	return net_mgmt(NET_REQUEST_WIFI_SCAN, iface, NULL, 0);
}

bool wifi_sntp_is_connected(void)
{
	return atomic_get(&s_wifi_has_ip) != 0;
}

const char *wifi_sntp_get_ip_str(void)
{
	static char ip_buf[16] = "0.0.0.0";
	struct net_if *iface = net_if_get_default();
	if (iface) {
		struct in_addr *addr = net_if_ipv4_get_global_addr(iface, NET_ADDR_ANY_STATE);
		if (!addr) {
			addr = net_if_ipv4_get_ll(iface, NET_ADDR_ANY_STATE);
		}
		if (addr) {
			net_addr_ntop(AF_INET, addr, ip_buf, sizeof(ip_buf));
			return ip_buf;
		}
	}
	return "0.0.0.0";
}

int wifi_sntp_sync_clock(void)
{
	if (!wifi_sntp_is_connected()) {
		return -ENETDOWN;
	}

	/* Try primary NTP servers with 1500ms timeout.
	 * Only try at most 2 servers per call to prevent thread stalls.
	 */
	static const char *const s_ntp_servers[] = {
		"pool.ntp.org",
		"time.google.com",
	};

	struct sntp_time sntp_now;
	int rc = -ETIMEDOUT;

	for (size_t i = 0; i < ARRAY_SIZE(s_ntp_servers); i++) {
		k_yield();
		LOG_INF("Attempting SNTP sync with %s...", s_ntp_servers[i]);
		rc = sntp_simple(s_ntp_servers[i], 1500, &sntp_now);
		if (rc == 0) {
			s_epoch_offset_sec = (int64_t)sntp_now.seconds - (k_uptime_get() / 1000LL);
			s_clock_synced = true;
			LOG_INF("SNTP clock synchronized via %s (epoch=%lld)",
				s_ntp_servers[i], (long long)sntp_now.seconds);
			return 0;
		} else {
			LOG_WRN("SNTP sync with %s failed (%d)", s_ntp_servers[i], rc);
		}
	}

	return rc;
}

void wifi_sntp_set_epoch_from_hass(uint32_t epoch_sec)
{
	if (epoch_sec < 1700000000U) {
		return;
	}
	s_epoch_offset_sec = (int64_t)epoch_sec - (k_uptime_get() / 1000LL);
	s_clock_synced = true;
	LOG_INF("Wall-clock synchronized via ESPHome Native API GetTimeResponse (epoch=%u)",
		epoch_sec);
}

static int32_t calc_tz_offset_sec(uint8_t tz_index, bool dst_enabled, time_t utc_sec)
{
	ARG_UNUSED(utc_sec);

	/* Standard time UTC offsets in seconds */
	static const int32_t s_std_offsets[TZ_PRESET_COUNT] = {
		-8 * 3600, /* 0: Pacific (PST) */
		-7 * 3600, /* 1: Mountain (MST) */
		-6 * 3600, /* 2: Central (CST) */
		-5 * 3600, /* 3: Eastern (EST) */
		-7 * 3600, /* 4: Arizona (MST NoDST) */
		 0 * 3600, /* 5: UTC / GMT */
	};

	if (tz_index >= TZ_PRESET_COUNT) {
		tz_index = 0;
	}

	int32_t offset = s_std_offsets[tz_index];

	/* Indexes 4 (Arizona) and 5 (UTC) do NOT observe DST */
	if (tz_index == 4 || tz_index == 5) {
		return offset;
	}

	/* User-controlled Daylight Saving Time (+1 hour) */
	if (dst_enabled) {
		offset += 3600;
	}

	return offset;
}

int64_t wifi_sntp_get_utc_epoch(void)
{
	int64_t up_sec = k_uptime_get() / 1000LL;
	if (!s_clock_synced) {
		return up_sec;
	}
	return s_epoch_offset_sec + up_sec;
}

void wifi_sntp_format_time(char *out_buf, size_t buf_len, bool use_24h)
{
	if (!s_clock_synced) {
		int64_t up_sec = k_uptime_get() / 1000;
		snprintf(out_buf, buf_len, "Up %02lld:%02lld:%02lld",
			 up_sec / 3600, (up_sec % 3600) / 60, up_sec % 60);
		return;
	}

	time_t utc_now = (time_t)(s_epoch_offset_sec + (k_uptime_get() / 1000LL));
	int32_t tz_offset = calc_tz_offset_sec(g_cfg.tz_index, g_cfg.dst_enabled, utc_now);
	time_t local_now = utc_now + tz_offset;

	struct tm local_tm;
	gmtime_r(&local_now, &local_tm);

	if (use_24h) {
		snprintf(out_buf, buf_len, "%02d:%02d:%02d",
			 local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);
	} else {
		int hr12 = local_tm.tm_hour % 12;
		if (hr12 == 0) {
			hr12 = 12;
		}
		const char *ampm = (local_tm.tm_hour >= 12) ? "PM" : "AM";
		snprintf(out_buf, buf_len, "%02d:%02d:%02d %s",
			 hr12, local_tm.tm_min, local_tm.tm_sec, ampm);
	}
}

int wifi_sntp_get_rssi(void)
{
	if (!wifi_sntp_is_connected()) {
		return -100;
	}
	int rssi = -100;
	esp_err_t err = esp_wifi_sta_get_rssi(&rssi);
	if (err == ESP_OK) {
		return rssi;
	}
	return -100;
}


