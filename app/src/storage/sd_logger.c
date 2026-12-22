/*
 * MicroSD Offline FIFO CSV Data Logger Implementation
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#include "sd_logger.h"
#include "app_config.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/fs/fs.h>
#include <ff.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

LOG_MODULE_REGISTER(sd_logger, LOG_LEVEL_INF);

static FATFS s_fat_fs;
static struct fs_mount_t s_mp = {
	.type = FS_FATFS,
	.fs_data = &s_fat_fs,
	.mnt_point = "/SD:",
};

static bool s_sd_mounted = false;
static volatile bool s_sd_paused = false;
static volatile bool s_uart_export_req = false;
static uint32_t s_current_file_idx = 1;
static uint32_t s_current_file_rows = 0;

#define SD_LOGGER_MAX_ROWS_PER_FILE 1000
#define SD_LOGGER_MIN_FREE_SPACE_MB 20

bool sd_logger_is_mounted(void)
{
	return s_sd_mounted;
}

void sd_logger_set_paused(bool paused)
{
	s_sd_paused = paused;
}

void sd_logger_request_uart_export(void)
{
	s_uart_export_req = true;
}

uint32_t sd_logger_get_free_space_mb(void)
{
	if (!s_sd_mounted) {
		return 0;
	}
	uint32_t mb = 0;
	struct fs_statvfs stat;
	sen69c_spi3_bus_lock();
	if (fs_statvfs("/SD:", &stat) == 0) {
		uint64_t bytes = (uint64_t)stat.f_bfree * (uint64_t)stat.f_frsize;
		mb = (uint32_t)(bytes / (1024ULL * 1024ULL));
	}
	sen69c_spi3_bus_unlock();
	return mb;
}

static void sd_logger_find_highest_index(void)
{
	struct fs_dir_t dir;
	fs_dir_t_init(&dir);

	if (fs_opendir(&dir, "/SD:/LOGS") != 0) {
		return;
	}

	uint32_t max_idx = 0;
	struct fs_dirent entry;

	while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
		if (strncmp(entry.name, "LOG_", 4) == 0) {
			const char *p = entry.name + 4;
			unsigned int idx = 0;
			bool has_digit = false;
			while (*p >= '0' && *p <= '9') {
				idx = (idx * 10) + (*p - '0');
				p++;
				has_digit = true;
			}
			if (has_digit && idx > max_idx) {
				max_idx = idx;
			}
		}
	}
	fs_closedir(&dir);

	if (max_idx > 0) {
		s_current_file_idx = max_idx;
		char csv_path[32];
		char syn_path[32];
		snprintf(csv_path, sizeof(csv_path), "/SD:/LOGS/LOG_%04u.CSV", (unsigned int)max_idx);
		snprintf(syn_path, sizeof(syn_path), "/SD:/LOGS/LOG_%04u.SYN", (unsigned int)max_idx);
		struct fs_dirent st;
		if (fs_stat(syn_path, &st) == 0 && fs_stat(csv_path, &st) != 0) {
			/* Highest file index was already synced (.SYN); advance to next index */
			s_current_file_idx = max_idx + 1;
			s_current_file_rows = 0;
		} else if (fs_stat(csv_path, &st) == 0 && st.size > 0) {
			s_current_file_rows = (uint32_t)(st.size / 60); /* ~60 bytes/line */
			if (s_current_file_rows >= SD_LOGGER_MAX_ROWS_PER_FILE) {
				s_current_file_idx++;
				s_current_file_rows = 0;
			}
		}
	} else {
		s_current_file_idx = 1;
		s_current_file_rows = 0;
	}
}

static void sd_logger_enforce_fifo_space(void)
{
	uint32_t free_mb = sd_logger_get_free_space_mb();
	int safety_limit = 50; /* Never delete more than 50 files in one pass */

	while (!s_sd_paused && free_mb < SD_LOGGER_MIN_FREE_SPACE_MB && safety_limit-- > 0) {
		struct fs_dir_t dir;
		fs_dir_t_init(&dir);

		sen69c_spi3_bus_lock();
		if (fs_opendir(&dir, "/SD:/LOGS") != 0) {
			sen69c_spi3_bus_unlock();
			break;
		}

		uint32_t min_idx = 0xFFFFFFFFU;
		struct fs_dirent entry;

		while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
			if (strncmp(entry.name, "LOG_", 4) == 0) {
				const char *p = entry.name + 4;
				unsigned int idx = 0;
				bool has_digit = false;
				while (*p >= '0' && *p <= '9') {
					idx = (idx * 10) + (*p - '0');
					p++;
					has_digit = true;
				}
				if (has_digit && idx < min_idx) {
					min_idx = idx;
				}
			}
		}
		fs_closedir(&dir);
		sen69c_spi3_bus_unlock();

		if (min_idx != 0xFFFFFFFFU && min_idx < s_current_file_idx) {
			char del_path[32];
			snprintf(del_path, sizeof(del_path), "/SD:/LOGS/LOG_%04u.CSV", (unsigned int)min_idx);
			LOG_WRN("FIFO Rotation: Low space (<%dMB). Deleting oldest log %s",
				SD_LOGGER_MIN_FREE_SPACE_MB, del_path);
			sen69c_spi3_bus_lock();
			(void)fs_unlink(del_path);
			sen69c_spi3_bus_unlock();
			free_mb = sd_logger_get_free_space_mb();
			k_yield();
		} else {
			break;
		}
	}
}

int sd_logger_init(void)
{
	if (s_sd_mounted) {
		return 0;
	}

	sen69c_spi3_bus_lock();
	int rc = fs_mount(&s_mp);
	if (rc == 0) {
		s_sd_mounted = true;
		struct fs_dirent dir_st;
		if (fs_stat("/SD:/LOGS", &dir_st) != 0) {
			(void)fs_mkdir("/SD:/LOGS");
		}
		sd_logger_find_highest_index();
		uint32_t free_mb = sd_logger_get_free_space_mb();
		sen69c_spi3_bus_unlock();
		LOG_INF("MicroSD Card successfully mounted at /SD: (Free: %u MB, Active File: LOG_%04u.CSV)",
			free_mb, (unsigned int)s_current_file_idx);
		return 0;
	}
	sen69c_spi3_bus_unlock();

	s_sd_mounted = false;
	LOG_DBG("MicroSD card not detected or mount failed (rc=%d)", rc);
	return rc;
}

static void sd_logger_write_record(const struct sen69c_sample *s)
{
	if (!s_sd_mounted) {
		return;
	}

	char path[32];
	char syn_path[32];
	struct fs_file_t file;
	fs_file_t_init(&file);

	sen69c_spi3_bus_lock();

	/* If current file index was synced and renamed to .SYN while online, advance to next index */
	snprintf(syn_path, sizeof(syn_path), "/SD:/LOGS/LOG_%04u.SYN", (unsigned int)s_current_file_idx);
	struct fs_dirent syn_st;
	if (fs_stat(syn_path, &syn_st) == 0) {
		s_current_file_idx++;
		s_current_file_rows = 0;
	}

	snprintf(path, sizeof(path), "/SD:/LOGS/LOG_%04u.CSV", (unsigned int)s_current_file_idx);
	int rc = fs_open(&file, path, FS_O_CREATE | FS_O_WRITE | FS_O_APPEND);
	if (rc != 0) {
		sen69c_spi3_bus_unlock();
		LOG_WRN("Failed to open %s for write (rc=%d)", path, rc);
		return;
	}

	/* Write standard CSV header if file is freshly created */
	if (fs_tell(&file) == 0) {
		const char *header = "Timestamp,CO2_ppm,PM25_ugm3,PM10_ugm3,PM1_ugm3,PM4_ugm3,HCHO_ppb,VOC_idx,NOx_idx,Temp_C,Hum_pct,Alert_Level\r\n";
		(void)fs_write(&file, header, strlen(header));
	}

	char time_str[64];
	time_t epoch = (time_t)wifi_sntp_get_utc_epoch();
	struct tm tm_buf;
	gmtime_r(&epoch, &tm_buf);
	snprintf(time_str, sizeof(time_str), "%04d-%02d-%02d %02d:%02d:%02d",
		 tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
		 tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);

	char line[160];
	int line_len = snprintf(line, sizeof(line),
		"%s,%.0f,%.1f,%.1f,%.1f,%.1f,%.1f,%.0f,%.0f,%.1f,%.1f,%d\r\n",
		time_str,
		(double)s->values[SENSOR_CO2],
		(double)s->values[SENSOR_PM2_5],
		(double)s->values[SENSOR_PM10_0],
		(double)s->values[SENSOR_PM1_0],
		(double)s->values[SENSOR_PM4_0],
		(double)s->values[SENSOR_HCHO],
		(double)s->values[SENSOR_VOC_IDX],
		(double)s->values[SENSOR_NOX_IDX],
		(double)s->values[SENSOR_TEMP],
		(double)s->values[SENSOR_HUMIDITY],
		(int)s->alert_level);

	if (line_len > 0) {
		(void)fs_write(&file, line, (size_t)line_len);
		s_current_file_rows++;
	}

	(void)fs_close(&file);
	sen69c_spi3_bus_unlock();

	if (s_current_file_rows >= SD_LOGGER_MAX_ROWS_PER_FILE) {
		s_current_file_idx++;
		s_current_file_rows = 0;
		LOG_INF("Rolled over to new CSV log file: LOG_%04u.CSV", (unsigned int)s_current_file_idx);
	}
}

static bool is_csv_file(const char *name)
{
	size_t len = strlen(name);
	if (len < 5) {
		return false;
	}
	return (strcasecmp(&name[len - 4], ".csv") == 0 ||
	        strcasecmp(&name[len - 4], ".syn") == 0);
}

void sd_logger_dump_logs_to_uart(void)
{
	if (!s_sd_mounted) {
		if (sd_logger_init() != 0) {
			printk("ERR: MicroSD card not mounted\r\n");
			return;
		}
	}

	printk("=== EXPORT_BEGIN ===\r\n");

	static const char *const search_dirs[] = { "/SD:/LOGS", "/SD:" };
	char exported_files[16][16];
	int exported_count = 0;

	for (size_t d = 0; d < ARRAY_SIZE(search_dirs); d++) {
		struct fs_dir_t dir;
		fs_dir_t_init(&dir);

		sen69c_spi3_bus_lock();
		if (fs_opendir(&dir, search_dirs[d]) != 0) {
			sen69c_spi3_bus_unlock();
			continue;
		}

		struct fs_dirent entry;
		char chunk[256];

		while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
			if (entry.type != FS_DIR_ENTRY_DIR && is_csv_file(entry.name)) {
				/* Deduplicate across directories */
				bool duplicate = false;
				for (int i = 0; i < exported_count; i++) {
					if (strcasecmp(exported_files[i], entry.name) == 0) {
						duplicate = true;
						break;
					}
				}
				if (duplicate) {
					continue;
				}
				if (exported_count < 16) {
					strncpy(exported_files[exported_count], entry.name, sizeof(exported_files[0]) - 1);
					exported_files[exported_count][sizeof(exported_files[0]) - 1] = '\0';
					exported_count++;
				}

				char path[64];
				snprintf(path, sizeof(path), "%s/%s", search_dirs[d], entry.name);

				struct fs_file_t f;
				fs_file_t_init(&f);

				if (fs_open(&f, path, FS_O_READ) == 0) {
					printk("=== START_FILE: %s ===\r\n", entry.name);
					ssize_t bytes_read;
					while ((bytes_read = fs_read(&f, chunk, sizeof(chunk) - 1)) > 0) {
						chunk[bytes_read] = '\0';
						printk("%s", chunk);
						sen69c_spi3_bus_unlock();
						k_msleep(10);
						sen69c_spi3_bus_lock();
					}
					printk("\r\n=== END_FILE: %s ===\r\n", entry.name);
					(void)fs_close(&f);
				}
			}
		}
		fs_closedir(&dir);
		sen69c_spi3_bus_unlock();
	}

	printk("=== EXPORT_COMPLETE ===\r\n");
}

/* ==========================================================================
 * Background Offline FIFO Logging Thread (Priority 9, Stack 2560)
 * ========================================================================== */
#define SD_LOGGER_THREAD_STACK_SIZE 2560
#define SD_LOGGER_THREAD_PRIORITY 9

#define SD_HIL_TEST_MODE 0

static void sd_logger_thread_fn(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	/* Allow 8 seconds for system boot */
	k_sleep(K_SECONDS(8));

	while (1) {
		for (int s = 0; s < 10; s++) {
			if (s_uart_export_req && !s_sd_paused) {
				s_uart_export_req = false;
				sd_logger_dump_logs_to_uart();
			}
			k_sleep(K_SECONDS(1));
		}

#if SD_HIL_TEST_MODE
		static bool s_hil_logged_once = false;
		if (!s_hil_logged_once) {
			/* Wait until clock is synced (UTC > 2023) so real UTC timestamp is verified */
			if (wifi_sntp_get_utc_epoch() < 1700000000LL) {
				continue;
			}
			s_hil_logged_once = true;
			LOG_INF("[HIL-TEST] Writing 1 synthetic offline CSV record to /SD:/LOGS/LOG_%04u.CSV...",
				(unsigned int)s_current_file_idx);
		} else
#endif
		{
			/* 1. Only log when enabled in Setup Menu */
			if (!g_cfg.sd_log_enabled) {
				continue;
			}

			/* 2. Requirement: "log data on SD card when not connected to wifi" */
			if (wifi_sntp_is_connected()) {
				continue;
			}
		}

		/* 0. Skip SD writes while OTA firmware update is active */
		if (s_sd_paused) {
			continue;
		}

		/* 3. Ensure SD card is mounted */
		if (!s_sd_mounted) {
			if (sd_logger_init() != 0) {
				continue;
			}
		}

		/* 4. Obtain latest sensor snapshot */
		struct sen69c_sample snap;
		if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) != 0) {
			continue;
		}
		snap = g_latest_sample;
		k_mutex_unlock(&g_state_mutex);

		if (!snap.valid) {
			continue;
		}

		/* 5. Check FIFO free space and write record (re-check pause right before bus lock) */
		if (s_sd_paused) {
			continue;
		}
		sd_logger_enforce_fifo_space();
		sd_logger_write_record(&snap);
	}
}

K_THREAD_DEFINE(sd_logger_tid, SD_LOGGER_THREAD_STACK_SIZE,
		sd_logger_thread_fn, NULL, NULL, NULL,
		SD_LOGGER_THREAD_PRIORITY, 0, 8000);
