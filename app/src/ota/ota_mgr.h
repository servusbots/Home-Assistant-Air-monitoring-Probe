/*
 * Streaming MCUboot Dual-Slot OTA Manager
 * Supports:
 *   - Standalone Web OTA (POST /api/ota from browser GitHub fetch or manual .bin)
 *   - Home Assistant LAN HTTP Pull (http://<ha_ip>:8123/local/air_probe_ota/)
 *   - ECDSA-P256 MCUboot signature check (at boot) + SHA-256 verification
 *   - Test-swap boot with automatic rollback if new image fails to confirm
 */

#ifndef OTA_MGR_H_
#define OTA_MGR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/net/net_ip.h>

#ifdef __cplusplus
extern "C" {
#endif

enum ota_state {
	OTA_STATE_IDLE = 0,
	OTA_STATE_CHECKING = 1,
	OTA_STATE_DOWNLOADING = 2,
	OTA_STATE_VERIFYING = 3,
	OTA_STATE_READY_REBOOT = 4,
	OTA_STATE_ERROR = 5
};

struct ota_status {
	enum ota_state state;
	bool in_progress;
	bool img_confirmed;
	uint8_t progress_pct;
	int current_version_num;
	int latest_version_num;
	char latest_tag[16];
	char latest_summary[96];
	char last_error[64];
};

/**
 * @brief Initialize OTA manager and log MCUboot image confirmation state.
 */
void ota_mgr_init(void);

/**
 * @brief Called periodically from main thread; confirms the running image
 *        permanently once uptime >= 15 s and core hardware is healthy.
 */
void ota_mgr_confirm_if_healthy(void);

/**
 * @brief Returns true if running image has been confirmed permanent in MCUboot.
 */
bool ota_mgr_is_img_confirmed(void);

/**
 * @brief Returns true while an OTA flash write is actively in progress.
 */
bool ota_mgr_is_active(void);

/**
 * @brief Copy current OTA status snapshot (thread-safe).
 */
void ota_mgr_get_status(struct ota_status *out);

/**
 * @brief Validate preconditions before starting an OTA update.
 */
int ota_mgr_check_preconditions(bool is_auto, char *err_buf, size_t err_len);

/**
 * @brief Begin streaming a signed MCUboot OTA image into slot1_partition.
 * @param total_size Expected exact byte length of signed .bin file.
 * @param expected_sha256_hex Optional 64-char hex SHA-256 string (may be NULL/empty).
 * @param is_auto True if triggered unattended (enforces air-quality alert deferral).
 */
int ota_mgr_begin(size_t total_size, const char *expected_sha256_hex,
		  bool is_auto, char *err_buf, size_t err_len);

/**
 * @brief Stream a chunk of signed firmware bytes to slot1_partition and SHA-256.
 */
int ota_mgr_write(const uint8_t *data, size_t len);

/**
 * @brief Flush slot1 write buffer, verify exact length + SHA-256, and request
 *        MCUboot test swap (BOOT_UPGRADE_TEST) with automatic rollback protection.
 */
int ota_mgr_finish(char *err_buf, size_t err_len);

/**
 * @brief Abort active OTA transfer, release heap buffers, and restore normal state.
 */
void ota_mgr_abort(const char *reason);

/**
 * @brief Perform a clean warm reboot after a short delay (to allow HTTP/API flush).
 */
void ota_mgr_reboot_after(uint32_t delay_ms);

/**
 * @brief Queue a Home Assistant LAN manifest check (executed by net_hass_tid).
 */
void ota_mgr_request_ha_check(void);

/**
 * @brief Queue a Home Assistant LAN download & install (executed by net_hass_tid).
 */
void ota_mgr_request_ha_install(void);

/**
 * @brief Optional override for the LAN HTTP pull endpoint (default: HA client IP:8123).
 */
void ota_mgr_set_pull_endpoint(const struct in_addr *ip, uint16_t port);

/**
 * @brief Process queued HA manifest check / install requests (call on net_hass_tid).
 */
void ota_mgr_process(void);

#ifdef __cplusplus
}
#endif

#endif /* OTA_MGR_H_ */
