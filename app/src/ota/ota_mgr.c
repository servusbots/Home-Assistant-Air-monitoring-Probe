/*
 * Streaming MCUboot Dual-Slot OTA Manager Implementation
 * Allocates flash_img_context & SHA-256 state on kernel heap ONLY during active OTA
 * to preserve tight ESP32 static DRAM headroom.
 */

#include "ota_mgr.h"
#include "app_config.h"
#include "battery_mgr.h"
#include "hass_esphome_api.h"
#include "sd_logger.h"
#include "ui_four_screens.h"
#include "wifi_sntp_mgr.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <mbedtls/sha256.h>
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(ota_mgr, LOG_LEVEL_INF);

#define OTA_MIN_IMAGE_SIZE   65536U
#define OTA_SLOT1_MAX_SIZE   DT_REG_SIZE(DT_NODELABEL(slot1_partition))
#define OTA_MCUBOOT_MAGIC    0x96F3B83DU
#define OTA_CONFIRM_UPTIME_MS 15000LL
#define OTA_PULL_CHUNK_SIZE  1024U
#define OTA_MANIFEST_MAX_LEN 1024U
#define OTA_DEFAULT_HA_PORT  8123U

static K_MUTEX_DEFINE(s_ota_mutex);
static int64_t s_boot_main_ms = 0;

static struct ota_status s_status = {
	.state = OTA_STATE_IDLE,
	.in_progress = false,
	.img_confirmed = false,
	.progress_pct = 0,
	.current_version_num = APP_FW_VERSION_NUM,
	.latest_version_num = APP_FW_VERSION_NUM,
	.latest_tag = APP_FW_VERSION_STR,
	.latest_summary = "",
	.last_error = "",
};

/* Active transfer resources (heap-allocated only while OTA runs) */
static struct flash_img_context *s_img_ctx = NULL;
static mbedtls_sha256_context *s_sha_ctx = NULL;
static size_t s_expected_size = 0;
static size_t s_bytes_written = 0;
static uint8_t s_last_reported_pct = 255;
static bool s_has_expected_sha = false;
static uint8_t s_expected_sha[32];
static uint8_t s_magic_buf[4];
static uint8_t s_magic_len = 0;
static bool s_magic_checked = false;

/* Cached manifest metadata from Home Assistant LAN relay */
static int s_manifest_version = APP_FW_VERSION_NUM;
static char s_manifest_tag[16] = APP_FW_VERSION_STR;
static char s_manifest_file[64] = "";
static size_t s_manifest_size = 0;
static char s_manifest_sha256[65] = "";
static char s_manifest_notes[96] = "";
static bool s_manifest_valid = false;

/* Queued HA commands (processed on net_hass_tid) */
static volatile bool s_req_ha_check = false;
static volatile bool s_req_ha_install = false;
static bool s_has_pull_override = false;
static struct in_addr s_pull_override_ip;
static uint16_t s_pull_override_port = OTA_DEFAULT_HA_PORT;

/* ==========================================================================
 * Helpers
 * ========================================================================== */
static void set_err(char *buf, size_t cap, const char *msg)
{
	if (buf && cap > 0) {
		strncpy(buf, msg ? msg : "OTA error", cap - 1);
		buf[cap - 1] = '\0';
	}
}

static int hex_nibble(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return 10 + (c - 'a');
	}
	if (c >= 'A' && c <= 'F') {
		return 10 + (c - 'A');
	}
	return -1;
}

static bool parse_sha256_hex(const char *hex, uint8_t out[32])
{
	if (!hex || strlen(hex) != 64) {
		return false;
	}
	for (int i = 0; i < 32; i++) {
		int hi = hex_nibble(hex[i * 2]);
		int lo = hex_nibble(hex[i * 2 + 1]);
		if (hi < 0 || lo < 0) {
			return false;
		}
		out[i] = (uint8_t)((hi << 4) | lo);
	}
	return true;
}

static void release_active_resources(void)
{
	if (s_img_ctx) {
		k_free(s_img_ctx);
		s_img_ctx = NULL;
	}
	if (s_sha_ctx) {
		mbedtls_sha256_free(s_sha_ctx);
		k_free(s_sha_ctx);
		s_sha_ctx = NULL;
	}
	s_expected_size = 0;
	s_bytes_written = 0;
	s_has_expected_sha = false;
	memset(s_expected_sha, 0, sizeof(s_expected_sha));
	s_magic_len = 0;
	s_magic_checked = false;
	s_last_reported_pct = 255;
	sd_logger_set_paused(false);
}

static int send_all(int fd, const void *buf, size_t len)
{
	const uint8_t *p = (const uint8_t *)buf;
	while (len > 0) {
		ssize_t s = zsock_send(fd, p, len, 0);
		if (s <= 0) {
			return -1;
		}
		p += s;
		len -= (size_t)s;
	}
	return 0;
}

/* Lightweight zero-alloc JSON string/int extractors for manifest.json */
static bool json_get_string(const char *json, const char *key, char *out, size_t cap)
{
	if (!json || !key || !out || cap == 0) {
		return false;
	}
	char pat[32];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	const char *p = strstr(json, pat);
	if (!p) {
		return false;
	}
	p += strlen(pat);
	while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	if (*p != ':') {
		return false;
	}
	p++;
	while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	if (*p != '"') {
		return false;
	}
	p++;
	size_t i = 0;
	while (*p && *p != '"' && i + 1 < cap) {
		if (*p == '\\' && *(p + 1) != '\0') {
			p++;
		}
		out[i++] = *p++;
	}
	out[i] = '\0';
	return true;
}

static bool json_get_uint(const char *json, const char *key, unsigned long *out)
{
	if (!json || !key || !out) {
		return false;
	}
	char pat[32];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	const char *p = strstr(json, pat);
	if (!p) {
		return false;
	}
	p += strlen(pat);
	while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	if (*p != ':') {
		return false;
	}
	p++;
	while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	if (!isdigit((unsigned char)*p)) {
		return false;
	}
	*out = strtoul(p, NULL, 10);
	return true;
}

static bool is_safe_ota_filename(const char *name)
{
	if (!name) {
		return false;
	}
	size_t len = strlen(name);
	if (len < 5 || len >= sizeof(s_manifest_file)) {
		return false;
	}
	if (strchr(name, '/') || strchr(name, '\\') || strstr(name, "..")) {
		return false;
	}
	return (len > 4 && strcasecmp(&name[len - 4], ".bin") == 0);
}

static bool is_http_200_status(const char *resp)
{
	return (strncmp(resp, "HTTP/1.1 200", 12) == 0 ||
		strncmp(resp, "HTTP/1.0 200", 12) == 0) &&
	       (resp[12] == ' ' || resp[12] == '\r' || resp[12] == '\n');
}

static bool parse_content_length_hdr(const char *hdr, size_t *out_len)
{
	const char *p = hdr;
	while ((p = strchr(p, '\n')) != NULL) {
		p++;
		if (strncasecmp(p, "Content-Length:", 15) == 0) {
			p += 15;
			while (*p == ' ' || *p == '\t') {
				p++;
			}
			unsigned long v = strtoul(p, NULL, 10);
			if (v > 0) {
				*out_len = (size_t)v;
				return true;
			}
		}
	}
	return false;
}

/* ==========================================================================
 * Lifecycle & Confirmation
 * ========================================================================== */
void ota_mgr_init(void)
{
	bool confirmed = boot_is_img_confirmed();
	s_boot_main_ms = k_uptime_get();
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	s_status.img_confirmed = confirmed;
	s_status.current_version_num = APP_FW_VERSION_NUM;
	s_status.latest_version_num = APP_FW_VERSION_NUM;
	strncpy(s_status.latest_tag, APP_FW_VERSION_STR, sizeof(s_status.latest_tag) - 1);
	k_mutex_unlock(&s_ota_mutex);

	LOG_INF("MCUboot OTA Manager ready (%s, max slot1=%u B, image %s)",
		APP_FW_VERSION_PADDED, (unsigned int)OTA_SLOT1_MAX_SIZE,
		confirmed ? "CONFIRMED" : "TEST-PENDING (will auto-confirm after 15s healthy)");
}

void ota_mgr_confirm_if_healthy(void)
{
	static uint8_t s_confirm_attempts = 0;
	if (s_confirm_attempts >= 3) {
		return;
	}

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	bool already = s_status.img_confirmed;
	k_mutex_unlock(&s_ota_mutex);
	if (already) {
		s_confirm_attempts = 3;
		return;
	}

	if ((k_uptime_get() - s_boot_main_ms) < OTA_CONFIRM_UPTIME_MS) {
		return;
	}

	s_confirm_attempts++;
	int rc = boot_write_img_confirmed();
	if (rc == 0) {
		s_confirm_attempts = 3;
		k_mutex_lock(&s_ota_mutex, K_FOREVER);
		s_status.img_confirmed = true;
		k_mutex_unlock(&s_ota_mutex);
		LOG_INF("MCUboot: Firmware image %s CONFIRMED permanent (rollback cleared)",
			APP_FW_VERSION_PADDED);
		(void)hass_esphome_publish_update_state();
	} else {
		LOG_ERR("MCUboot: boot_write_img_confirmed() failed (rc=%d, attempt=%u/3)",
			rc, (unsigned int)s_confirm_attempts);
	}
}

bool ota_mgr_is_img_confirmed(void)
{
	bool c;
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	c = s_status.img_confirmed;
	k_mutex_unlock(&s_ota_mutex);
	return c;
}

bool ota_mgr_is_active(void)
{
	bool a;
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	a = s_status.in_progress;
	k_mutex_unlock(&s_ota_mutex);
	return a;
}

void ota_mgr_get_status(struct ota_status *out)
{
	if (!out) {
		return;
	}
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	*out = s_status;
	k_mutex_unlock(&s_ota_mutex);
}

/* ==========================================================================
 * Preconditions & Streaming Flash API
 * ========================================================================== */
int ota_mgr_check_preconditions(bool is_auto, char *err_buf, size_t err_len)
{
	if (ota_mgr_is_active()) {
		set_err(err_buf, err_len, "OTA update already in progress");
		return -EBUSY;
	}

	struct battery_status bst;
	battery_mgr_get_status(&bst);
	if (bst.present && bst.percent < 30 && bst.voltage_mv < 3700) {
		set_err(err_buf, err_len, "Low battery (<30%): plug in USB power");
		return -EAGAIN;
	}

	if (is_auto) {
		enum aq_alert_level lvl = AQ_LEVEL_GOOD;
		if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
			if (g_latest_sample.valid) {
				lvl = g_latest_sample.alert_level;
			}
			k_mutex_unlock(&g_state_mutex);
		}
		if (lvl >= AQ_LEVEL_MODERATE) {
			set_err(err_buf, err_len, "Deferred: air quality alert active");
			return -EAGAIN;
		}
	}

	return 0;
}

int ota_mgr_begin(size_t total_size, const char *expected_sha256_hex,
		  bool is_auto, char *err_buf, size_t err_len)
{
	int rc = ota_mgr_check_preconditions(is_auto, err_buf, err_len);
	if (rc != 0) {
		return rc;
	}

	if (total_size < OTA_MIN_IMAGE_SIZE || total_size > OTA_SLOT1_MAX_SIZE) {
		char msg[64];
		snprintf(msg, sizeof(msg), "Invalid image size (%u B, max %u B)",
			 (unsigned int)total_size, (unsigned int)OTA_SLOT1_MAX_SIZE);
		set_err(err_buf, err_len, msg);
		return -EINVAL;
	}

	bool has_sha = false;
	uint8_t sha_bin[32];
	if (expected_sha256_hex && expected_sha256_hex[0] != '\0') {
		if (!parse_sha256_hex(expected_sha256_hex, sha_bin)) {
			set_err(err_buf, err_len, "Malformed X-SHA256 header");
			return -EINVAL;
		}
		has_sha = true;
	}

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	release_active_resources();

	s_img_ctx = k_malloc(sizeof(*s_img_ctx));
	s_sha_ctx = k_malloc(sizeof(*s_sha_ctx));
	if (!s_img_ctx || !s_sha_ctx) {
		release_active_resources();
		s_status.state = OTA_STATE_ERROR;
		strncpy(s_status.last_error, "Out of heap memory for OTA",
			sizeof(s_status.last_error) - 1);
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "Out of heap memory for OTA");
		return -ENOMEM;
	}

	mbedtls_sha256_init(s_sha_ctx);
	rc = mbedtls_sha256_starts(s_sha_ctx, 0);
	if (rc != 0) {
		release_active_resources();
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "SHA-256 init failed");
		return -EIO;
	}

	/* Pause MicroSD writes to keep SPI3/GPIO18 quiet during flash erase/write */
	sd_logger_set_paused(true);

	rc = flash_img_init(s_img_ctx);
	if (rc != 0) {
		release_active_resources();
		s_status.state = OTA_STATE_ERROR;
		snprintf(s_status.last_error, sizeof(s_status.last_error),
			 "flash_img_init failed (%d)", rc);
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "Failed to open slot1 partition");
		return rc;
	}

	s_expected_size = total_size;
	s_bytes_written = 0;
	s_has_expected_sha = has_sha;
	if (has_sha) {
		memcpy(s_expected_sha, sha_bin, sizeof(s_expected_sha));
	}
	s_magic_len = 0;
	s_magic_checked = false;
	s_last_reported_pct = 0;

	s_status.state = OTA_STATE_DOWNLOADING;
	s_status.in_progress = true;
	s_status.progress_pct = 0;
	s_status.last_error[0] = '\0';
	k_mutex_unlock(&s_ota_mutex);

	ui_set_ota_progress(true, 0, "Downloading: 0%");
	(void)hass_esphome_publish_update_state();
	LOG_INF("OTA started: expecting %u bytes (sha256_pin=%d, auto=%d)",
		(unsigned int)total_size, has_sha ? 1 : 0, is_auto ? 1 : 0);
	return 0;
}

int ota_mgr_write(const uint8_t *data, size_t len)
{
	if (!data || len == 0) {
		return 0;
	}

	bool notify_ha = false;
	uint8_t pct_snap = 0;

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	if (!s_status.in_progress || !s_img_ctx || !s_sha_ctx) {
		k_mutex_unlock(&s_ota_mutex);
		return -EINVAL;
	}

	if (s_bytes_written + len > s_expected_size) {
		k_mutex_unlock(&s_ota_mutex);
		ota_mgr_abort("Image exceeds declared Content-Length");
		return -EFBIG;
	}

	/* Verify MCUboot signed image magic (0x96F3B83D LE) before erasing/writing slot1 */
	if (!s_magic_checked) {
		size_t need = 4U - s_magic_len;
		size_t take = (len < need) ? len : need;
		memcpy(&s_magic_buf[s_magic_len], data, take);
		s_magic_len += (uint8_t)take;
		if (s_magic_len == 4U) {
			uint32_t magic = (uint32_t)s_magic_buf[0] |
					 ((uint32_t)s_magic_buf[1] << 8) |
					 ((uint32_t)s_magic_buf[2] << 16) |
					 ((uint32_t)s_magic_buf[3] << 24);
			if (magic != OTA_MCUBOOT_MAGIC) {
				k_mutex_unlock(&s_ota_mutex);
				LOG_ERR("OTA rejected: bad MCUboot magic 0x%08X (expected 0x%08X)",
					magic, OTA_MCUBOOT_MAGIC);
				ota_mgr_abort("Invalid firmware file (not MCUboot signed)");
				return -EBADMSG;
			}
			s_magic_checked = true;
			LOG_INF("OTA header magic verified (0x%08X)", magic);
		}
	}

	int rc = mbedtls_sha256_update(s_sha_ctx, data, len);
	if (rc != 0) {
		k_mutex_unlock(&s_ota_mutex);
		ota_mgr_abort("SHA-256 update failed");
		return -EIO;
	}

	rc = flash_img_buffered_write(s_img_ctx, data, len, false);
	if (rc != 0) {
		k_mutex_unlock(&s_ota_mutex);
		LOG_ERR("OTA flash_img_buffered_write failed (rc=%d, offset=%u)",
			rc, (unsigned int)s_bytes_written);
		ota_mgr_abort("Flash write failed");
		return rc;
	}

	s_bytes_written += len;
	pct_snap = (uint8_t)((s_bytes_written * 100U) / s_expected_size);
	if (pct_snap > 99) {
		pct_snap = 99;
	}
	s_status.progress_pct = pct_snap;
	if (pct_snap >= s_last_reported_pct + 5 || pct_snap == 99) {
		s_last_reported_pct = pct_snap;
		notify_ha = true;
	}
	k_mutex_unlock(&s_ota_mutex);

	if (notify_ha) {
		char msg[32];
		snprintf(msg, sizeof(msg), "Downloading: %u%%", (unsigned int)pct_snap);
		ui_set_ota_progress(true, pct_snap, msg);
		(void)hass_esphome_publish_update_state();
	}

	/* Yield briefly so UI watchdog and SEN69C polling stay responsive */
	k_msleep(1);
	return 0;
}

int ota_mgr_finish(char *err_buf, size_t err_len)
{
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	if (!s_status.in_progress || !s_img_ctx || !s_sha_ctx) {
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "No active OTA session");
		return -EINVAL;
	}

	if (s_bytes_written != s_expected_size) {
		size_t got = s_bytes_written;
		size_t exp = s_expected_size;
		k_mutex_unlock(&s_ota_mutex);
		char msg[64];
		snprintf(msg, sizeof(msg), "Incomplete upload (%u / %u B)",
			 (unsigned int)got, (unsigned int)exp);
		set_err(err_buf, err_len, msg);
		ota_mgr_abort(msg);
		return -EIO;
	}

	s_status.state = OTA_STATE_VERIFYING;
	k_mutex_unlock(&s_ota_mutex);
	ui_set_ota_progress(true, 99, "Verifying image...");

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	int rc = flash_img_buffered_write(s_img_ctx, NULL, 0, true);
	if (rc != 0) {
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "Failed to flush flash buffer");
		ota_mgr_abort("Failed to flush flash buffer");
		return rc;
	}

	uint8_t digest[32];
	rc = mbedtls_sha256_finish(s_sha_ctx, digest);
	if (rc != 0) {
		k_mutex_unlock(&s_ota_mutex);
		set_err(err_buf, err_len, "SHA-256 finalize failed");
		ota_mgr_abort("SHA-256 finalize failed");
		return -EIO;
	}

	if (s_has_expected_sha && memcmp(digest, s_expected_sha, 32) != 0) {
		k_mutex_unlock(&s_ota_mutex);
		LOG_ERR("OTA rejected: SHA-256 checksum mismatch!");
		set_err(err_buf, err_len, "SHA-256 checksum mismatch");
		ota_mgr_abort("SHA-256 checksum mismatch");
		return -EBADMSG;
	}

	/* Request MCUboot test swap — auto-rolls back if new image fails to confirm! */
	rc = boot_request_upgrade(BOOT_UPGRADE_TEST);
	if (rc != 0) {
		k_mutex_unlock(&s_ota_mutex);
		LOG_ERR("MCUboot boot_request_upgrade(TEST) failed (rc=%d)", rc);
		set_err(err_buf, err_len, "MCUboot upgrade request failed");
		ota_mgr_abort("MCUboot upgrade request failed");
		return rc;
	}

	size_t final_bytes = s_bytes_written;
	release_active_resources();
	s_status.state = OTA_STATE_READY_REBOOT;
	s_status.in_progress = false;
	s_status.progress_pct = 100;
	s_status.last_error[0] = '\0';
	k_mutex_unlock(&s_ota_mutex);

	ui_set_ota_progress(true, 100, "Update Ready! Rebooting...");
	(void)hass_esphome_publish_update_state();
	LOG_INF("OTA complete (%u B verified). MCUboot TEST swap queued — ready to reboot!",
		(unsigned int)final_bytes);
	return 0;
}

void ota_mgr_abort(const char *reason)
{
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	release_active_resources();
	s_status.state = OTA_STATE_ERROR;
	s_status.in_progress = false;
	s_status.progress_pct = 0;
	if (reason && reason[0] != '\0') {
		strncpy(s_status.last_error, reason, sizeof(s_status.last_error) - 1);
		s_status.last_error[sizeof(s_status.last_error) - 1] = '\0';
	}
	k_mutex_unlock(&s_ota_mutex);

	ui_set_ota_progress(false, 0, NULL);
	(void)hass_esphome_publish_update_state();
	LOG_WRN("OTA aborted: %s", reason ? reason : "unspecified");
}

void ota_mgr_reboot_after(uint32_t delay_ms)
{
	LOG_INF("OTA: Rebooting into MCUboot swap in %u ms...", (unsigned int)delay_ms);
	k_sleep(K_MSEC(delay_ms));
	sys_reboot(SYS_REBOOT_WARM);
}

/* ==========================================================================
 * Home Assistant LAN Relay Pull (Zero TLS — Plain HTTP to HA :8123/local/)
 * ========================================================================== */
void ota_mgr_request_ha_check(void)
{
	s_req_ha_check = true;
}

void ota_mgr_request_ha_install(void)
{
	s_req_ha_install = true;
}

void ota_mgr_set_pull_endpoint(const struct in_addr *ip, uint16_t port)
{
	if (!ip || port == 0) {
		s_has_pull_override = false;
		return;
	}
	s_pull_override_ip = *ip;
	s_pull_override_port = port;
	s_has_pull_override = true;
}

static bool get_pull_endpoint(struct in_addr *out_ip, uint16_t *out_port)
{
	if (s_has_pull_override) {
		*out_ip = s_pull_override_ip;
		*out_port = s_pull_override_port;
		return true;
	}
	if (hass_esphome_get_client_ip(out_ip)) {
		*out_port = OTA_DEFAULT_HA_PORT;
		return true;
	}
	return false;
}

static int fetch_ha_manifest(void)
{
	struct in_addr ha_ip;
	uint16_t ha_port = OTA_DEFAULT_HA_PORT;
	if (!get_pull_endpoint(&ha_ip, &ha_port)) {
		LOG_WRN("OTA check: Home Assistant client IP unknown");
		return -ENOTCONN;
	}

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	s_status.state = OTA_STATE_CHECKING;
	s_status.last_error[0] = '\0';
	k_mutex_unlock(&s_ota_mutex);

	int sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock < 0) {
		return -errno;
	}
	struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons(ha_port),
		.sin_addr = ha_ip,
	};
	if (zsock_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		int err = errno;
		zsock_close(sock);
		ota_mgr_abort("HA OTA relay unreachable");
		return -err;
	}

	uint8_t *b = (uint8_t *)&ha_ip.s_addr;
	char req[192];
	snprintf(req, sizeof(req),
		 "GET /local/air_probe_ota/manifest.json HTTP/1.1\r\n"
		 "Host: %u.%u.%u.%u:%u\r\n"
		 "Connection: close\r\n\r\n",
		 b[0], b[1], b[2], b[3], (unsigned int)ha_port);

	if (send_all(sock, req, strlen(req)) < 0) {
		zsock_close(sock);
		ota_mgr_abort("Failed sending manifest request");
		return -EIO;
	}

	char *buf = k_malloc(OTA_MANIFEST_MAX_LEN + 256);
	if (!buf) {
		zsock_close(sock);
		ota_mgr_abort("OOM fetching manifest");
		return -ENOMEM;
	}

	size_t total = 0;
	while (total < OTA_MANIFEST_MAX_LEN + 255) {
		ssize_t r = zsock_recv(sock, buf + total,
				       (OTA_MANIFEST_MAX_LEN + 255) - total, 0);
		if (r <= 0) {
			break;
		}
		total += (size_t)r;
	}
	zsock_close(sock);
	buf[total] = '\0';

	if (!is_http_200_status(buf)) {
		LOG_WRN("OTA manifest HTTP error: %.48s", buf);
		k_free(buf);
		ota_mgr_abort("Manifest not staged on HA yet");
		return -ENOENT;
	}

	const char *body = strstr(buf, "\r\n\r\n");
	if (!body) {
		k_free(buf);
		ota_mgr_abort("Malformed manifest response");
		return -EPROTO;
	}
	body += 4;

	unsigned long ver = 0;
	unsigned long fsz = 0;
	char tag[16] = "";
	char file[64] = "";
	char sha[65] = "";
	char notes[96] = "";
	uint8_t sha_bin[32];

	bool ok = json_get_uint(body, "version", &ver) &&
		  json_get_string(body, "tag", tag, sizeof(tag)) &&
		  json_get_string(body, "file", file, sizeof(file)) &&
		  json_get_uint(body, "size", &fsz) &&
		  json_get_string(body, "sha256", sha, sizeof(sha)) &&
		  parse_sha256_hex(sha, sha_bin) &&
		  is_safe_ota_filename(file);
	(void)json_get_string(body, "notes", notes, sizeof(notes));
	k_free(buf);

	if (!ok || fsz < OTA_MIN_IMAGE_SIZE || fsz > OTA_SLOT1_MAX_SIZE) {
		ota_mgr_abort("Invalid manifest.json fields");
		return -EINVAL;
	}

	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	s_manifest_version = (int)ver;
	strncpy(s_manifest_tag, tag, sizeof(s_manifest_tag) - 1);
	s_manifest_tag[sizeof(s_manifest_tag) - 1] = '\0';
	strncpy(s_manifest_file, file, sizeof(s_manifest_file) - 1);
	s_manifest_file[sizeof(s_manifest_file) - 1] = '\0';
	s_manifest_size = (size_t)fsz;
	strncpy(s_manifest_sha256, sha, sizeof(s_manifest_sha256) - 1);
	s_manifest_sha256[sizeof(s_manifest_sha256) - 1] = '\0';
	strncpy(s_manifest_notes, notes, sizeof(s_manifest_notes) - 1);
	s_manifest_notes[sizeof(s_manifest_notes) - 1] = '\0';
	s_manifest_valid = true;

	s_status.state = OTA_STATE_IDLE;
	s_status.latest_version_num = (int)ver;
	strncpy(s_status.latest_tag, tag, sizeof(s_status.latest_tag) - 1);
	s_status.latest_tag[sizeof(s_status.latest_tag) - 1] = '\0';
	strncpy(s_status.latest_summary, notes, sizeof(s_status.latest_summary) - 1);
	s_status.latest_summary[sizeof(s_status.latest_summary) - 1] = '\0';
	s_status.last_error[0] = '\0';
	k_mutex_unlock(&s_ota_mutex);

	LOG_INF("OTA manifest loaded from HA: %s (ver=%lu, file=%s, size=%lu B)",
		tag, ver, file, fsz);
	return 0;
}

static int perform_ha_pull_install(void)
{
	/* Always refresh manifest right before installing so filename/SHA-256 are current */
	int rc = fetch_ha_manifest();
	if (rc != 0) {
		return rc;
	}

	struct in_addr ha_ip;
	uint16_t ha_port = OTA_DEFAULT_HA_PORT;
	if (!get_pull_endpoint(&ha_ip, &ha_port)) {
		return -ENOTCONN;
	}

	char file[64];
	char sha[65];
	size_t expected_sz = 0;
	k_mutex_lock(&s_ota_mutex, K_FOREVER);
	if (!s_manifest_valid) {
		k_mutex_unlock(&s_ota_mutex);
		return -ENOENT;
	}
	strncpy(file, s_manifest_file, sizeof(file) - 1);
	file[sizeof(file) - 1] = '\0';
	strncpy(sha, s_manifest_sha256, sizeof(sha) - 1);
	sha[sizeof(sha) - 1] = '\0';
	expected_sz = s_manifest_size;
	k_mutex_unlock(&s_ota_mutex);

	int sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock < 0) {
		return -errno;
	}
	struct timeval tv = { .tv_sec = 15, .tv_usec = 0 };
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons(ha_port),
		.sin_addr = ha_ip,
	};
	if (zsock_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		int err = errno;
		zsock_close(sock);
		ota_mgr_abort("Failed connecting to HA OTA file server");
		return -err;
	}

	uint8_t *b = (uint8_t *)&ha_ip.s_addr;
	char req[256];
	snprintf(req, sizeof(req),
		 "GET /local/air_probe_ota/%s HTTP/1.1\r\n"
		 "Host: %u.%u.%u.%u:%u\r\n"
		 "Connection: close\r\n\r\n",
		 file, b[0], b[1], b[2], b[3], (unsigned int)ha_port);

	if (send_all(sock, req, strlen(req)) < 0) {
		zsock_close(sock);
		ota_mgr_abort("Failed requesting OTA binary from HA");
		return -EIO;
	}

	uint8_t *chunk = k_malloc(OTA_PULL_CHUNK_SIZE + 1);
	if (!chunk) {
		zsock_close(sock);
		ota_mgr_abort("OOM allocating OTA pull buffer");
		return -ENOMEM;
	}

	/* Read HTTP headers up to \r\n\r\n */
	size_t hdr_len = 0;
	char *hdr_end = NULL;
	while (hdr_len < OTA_PULL_CHUNK_SIZE) {
		ssize_t r = zsock_recv(sock, chunk + hdr_len, OTA_PULL_CHUNK_SIZE - hdr_len, 0);
		if (r <= 0) {
			break;
		}
		hdr_len += (size_t)r;
		chunk[hdr_len] = '\0';
		hdr_end = strstr((char *)chunk, "\r\n\r\n");
		if (hdr_end) {
			break;
		}
	}

	if (!hdr_end || !is_http_200_status((const char *)chunk)) {
		k_free(chunk);
		zsock_close(sock);
		ota_mgr_abort("HA returned error for OTA binary");
		return -ENOENT;
	}

	size_t content_len = expected_sz;
	(void)parse_content_length_hdr((const char *)chunk, &content_len);
	if (expected_sz > 0 && content_len != expected_sz) {
		k_free(chunk);
		zsock_close(sock);
		ota_mgr_abort("HA binary size does not match manifest");
		return -EINVAL;
	}

	char err[64] = "";
	rc = ota_mgr_begin(content_len, sha, false, err, sizeof(err));
	if (rc != 0) {
		k_free(chunk);
		zsock_close(sock);
		if (rc != -EBUSY) {
			ota_mgr_abort(err);
		}
		return rc;
	}

	/* Write any initial body bytes that arrived in the header packet */
	size_t body_start = (size_t)((hdr_end + 4) - (char *)chunk);
	size_t initial_body = (hdr_len > body_start) ? (hdr_len - body_start) : 0;
	size_t received = 0;
	if (initial_body > 0) {
		rc = ota_mgr_write(chunk + body_start, initial_body);
		if (rc != 0) {
			k_free(chunk);
			zsock_close(sock);
			return rc;
		}
		received += initial_body;
	}

	while (received < content_len) {
		size_t want = content_len - received;
		if (want > OTA_PULL_CHUNK_SIZE) {
			want = OTA_PULL_CHUNK_SIZE;
		}
		ssize_t r = zsock_recv(sock, chunk, want, 0);
		if (r <= 0) {
			k_free(chunk);
			zsock_close(sock);
			ota_mgr_abort("Connection dropped during HA OTA pull");
			return -EIO;
		}
		rc = ota_mgr_write(chunk, (size_t)r);
		if (rc != 0) {
			k_free(chunk);
			zsock_close(sock);
			return rc;
		}
		received += (size_t)r;
	}

	k_free(chunk);
	zsock_close(sock);

	rc = ota_mgr_finish(err, sizeof(err));
	if (rc == 0) {
		ota_mgr_reboot_after(700);
	}
	return rc;
}

void ota_mgr_process(void)
{
	if (!wifi_sntp_is_connected() || ota_mgr_is_active()) {
		return;
	}

	if (s_req_ha_install) {
		s_req_ha_install = false;
		s_req_ha_check = false;
		LOG_INF("OTA: Processing Home Assistant UPDATE_COMMAND_UPDATE...");
		(void)perform_ha_pull_install();
		return;
	}

	if (s_req_ha_check) {
		s_req_ha_check = false;
		LOG_INF("OTA: Processing Home Assistant UPDATE_COMMAND_CHECK...");
		if (fetch_ha_manifest() == 0) {
			(void)hass_esphome_publish_update_state();
		}
	}
}
