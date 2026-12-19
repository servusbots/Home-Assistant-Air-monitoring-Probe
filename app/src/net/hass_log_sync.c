/*
 * Home Assistant Auto-Sync Log Worker Implementation
 * Uploads offline MicroSD CSV logs directly to Home Assistant Webhook on port 8123
 */

#include "hass_log_sync.h"
#include "sd_logger.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
#include "hass_esphome_api.h"
#include "app_config.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/fs/fs.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

LOG_MODULE_REGISTER(ha_sync, LOG_LEVEL_INF);

static char s_status_str[64] = "Idle";
static int64_t s_next_sync_check_ms = 0;
static bool s_is_syncing = false;

void hass_log_sync_init(void)
{
	snprintf(s_status_str, sizeof(s_status_str), "Idle");
	s_next_sync_check_ms = 0;
	s_is_syncing = false;
}

const char *hass_log_sync_get_status_str(void)
{
	return s_status_str;
}

static int upload_file_to_hass(const char *filepath, struct in_addr ha_ip)
{
	struct fs_file_t file;
	fs_file_t_init(&file);
	sen69c_spi3_bus_lock();
	if (fs_open(&file, filepath, FS_O_READ) != 0) {
		sen69c_spi3_bus_unlock();
		return -ENOENT;
	}

	struct fs_dirent st;
	if (fs_stat(filepath, &st) != 0 || st.size == 0) {
		fs_close(&file);
		sen69c_spi3_bus_unlock();
		return -EINVAL;
	}
	sen69c_spi3_bus_unlock();

	const char *filename = strrchr(filepath, '/');
	if (filename) {
		filename++;
	} else {
		filename = filepath;
	}

	int sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock < 0) {
		sen69c_spi3_bus_lock();
		fs_close(&file);
		sen69c_spi3_bus_unlock();
		return -errno;
	}

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons(8123),
		.sin_addr = ha_ip,
	};

	struct timeval tv = { .tv_sec = 4, .tv_usec = 0 };
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	(void)zsock_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	if (zsock_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		int err = errno;
		zsock_close(sock);
		sen69c_spi3_bus_lock();
		fs_close(&file);
		sen69c_spi3_bus_unlock();
		return -err;
	}

	char ip_str[16];
	uint8_t *b = (uint8_t *)&ha_ip.s_addr;
	snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);

	char hdr[256];
	snprintf(hdr, sizeof(hdr),
		 "POST /api/webhook/air_probe_sync HTTP/1.1\r\n"
		 "Host: %s:8123\r\n"
		 "Content-Type: text/csv\r\n"
		 "X-Filename: %s\r\n"
		 "Content-Length: %u\r\n"
		 "Connection: close\r\n\r\n",
		 ip_str, filename, (unsigned int)st.size);

	if (zsock_send(sock, hdr, strlen(hdr), 0) < 0) {
		zsock_close(sock);
		sen69c_spi3_bus_lock();
		fs_close(&file);
		sen69c_spi3_bus_unlock();
		return -EIO;
	}

	char chunk[512];
	while (1) {
		sen69c_spi3_bus_lock();
		ssize_t bytes_read = fs_read(&file, chunk, sizeof(chunk));
		sen69c_spi3_bus_unlock();
		if (bytes_read <= 0) {
			break;
		}
		ssize_t sent = 0;
		while (sent < bytes_read) {
			ssize_t s = zsock_send(sock, &chunk[sent], bytes_read - sent, 0);
			if (s <= 0) {
				zsock_close(sock);
				sen69c_spi3_bus_lock();
				fs_close(&file);
				sen69c_spi3_bus_unlock();
				return -EIO;
			}
			sent += s;
		}
	}
	sen69c_spi3_bus_lock();
	fs_close(&file);
	sen69c_spi3_bus_unlock();

	char resp[128];
	ssize_t r = zsock_recv(sock, resp, sizeof(resp) - 1, 0);
	zsock_close(sock);

	if (r > 0) {
		resp[r] = '\0';
		if (strstr(resp, "200 OK") || strstr(resp, "204 No Content") || strstr(resp, "201 Created")) {
			char new_path[64];
			strncpy(new_path, filepath, sizeof(new_path) - 1);
			new_path[sizeof(new_path) - 1] = '\0';
			char *dot = strrchr(new_path, '.');
			if (dot && (strcasecmp(dot, ".csv") == 0)) {
				strcpy(dot, ".SYN");
			} else {
				strncat(new_path, ".SYN", sizeof(new_path) - strlen(new_path) - 1);
			}
			sen69c_spi3_bus_lock();
			/* Remove any pre-existing .SYN file with the same name so FATFS rename never fails with -EEXIST (-17) */
			struct fs_dirent existing_st;
			if (fs_stat(new_path, &existing_st) == 0) {
				(void)fs_unlink(new_path);
			}
			int ren_rc = fs_rename(filepath, new_path);
			if (ren_rc != 0) {
				/* Fallback: unlink original .CSV to prevent infinite re-upload loop */
				(void)fs_unlink(filepath);
			}
			sen69c_spi3_bus_unlock();
			LOG_INF("Auto-Sync: Uploaded %s (%u bytes) to Home Assistant at %s:8123 (renamed to %s, rc=%d)",
				filename, (unsigned int)st.size, ip_str, new_path, ren_rc);
			return 0;
		} else {
			LOG_WRN("Home Assistant Webhook response: %.32s", resp);
			return -EPROTO;
		}
	}

	return -EIO;
}

void hass_log_sync_process(void)
{
	int64_t now_ms = k_uptime_get();

	if (s_is_syncing || now_ms < s_next_sync_check_ms) {
		return;
	}

	if (!wifi_sntp_is_connected() || !sd_logger_is_mounted()) {
		return;
	}

	struct in_addr ha_ip;
	if (!hass_esphome_get_client_ip(&ha_ip)) {
		return; /* Home Assistant not connected to ESPHome port 6053 yet */
	}

	char file_to_upload[64] = { 0 };
	static const char *const search_dirs[] = { "/SD:/LOGS", "/SD:" };

	for (size_t d = 0; d < ARRAY_SIZE(search_dirs) && file_to_upload[0] == '\0'; d++) {
		struct fs_dir_t dir;
		fs_dir_t_init(&dir);

		sen69c_spi3_bus_lock();
		if (fs_opendir(&dir, search_dirs[d]) != 0) {
			sen69c_spi3_bus_unlock();
			continue;
		}

		struct fs_dirent entry;
		while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
			size_t len = strlen(entry.name);
			if (entry.type != FS_DIR_ENTRY_DIR && len > 4 &&
			    strcasecmp(&entry.name[len - 4], ".csv") == 0) {
				snprintf(file_to_upload, sizeof(file_to_upload), "%s/%s", search_dirs[d], entry.name);
				break;
			}
		}
		fs_closedir(&dir);
		sen69c_spi3_bus_unlock();
	}

	if (file_to_upload[0] != '\0') {
		const char *disp_name = strrchr(file_to_upload, '/');
		disp_name = disp_name ? disp_name + 1 : file_to_upload;
		s_is_syncing = true;
		snprintf(s_status_str, sizeof(s_status_str), "Syncing %.32s...", disp_name);
		int rc = upload_file_to_hass(file_to_upload, ha_ip);
		s_is_syncing = false;

		if (rc == 0) {
			snprintf(s_status_str, sizeof(s_status_str), "%.32s Synced!", disp_name);
			s_next_sync_check_ms = now_ms + 1000LL; /* Check for next file in 1s */
		} else {
			snprintf(s_status_str, sizeof(s_status_str), "Sync Wait (rc=%d)", rc);
			s_next_sync_check_ms = now_ms + 30000LL; /* Back off for 30s before retry */
		}
	} else {
		snprintf(s_status_str, sizeof(s_status_str), "All Logs Synced");
		s_next_sync_check_ms = now_ms + 15000LL; /* Scan every 15s */
	}
}
