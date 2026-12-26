/*
 * Zephyr NVS Settings Implementation for Portable Provisioning
 */

#include "nvs_settings.h"
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/hostname.h>
#include <zephyr/settings/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(CONFIG_SOC_SERIES_ESP32)
#include <esp_attr.h>
#include <esp_flash.h>
#include <esp_rom_sys.h>
#include <host_flash/cache_utils.h>

void IRAM_ATTR spi_flash_disable_interrupts_caches_and_other_cpu(void);
void IRAM_ATTR spi_flash_enable_interrupts_caches_and_other_cpu(void);

static IRAM_ATTR esp_err_t probe_flash_os_start(void *arg)
{
	ARG_UNUSED(arg);
	spi_flash_disable_interrupts_caches_and_other_cpu();
	return ESP_OK;
}

static IRAM_ATTR esp_err_t probe_flash_os_end(void *arg)
{
	ARG_UNUSED(arg);
	spi_flash_enable_interrupts_caches_and_other_cpu();
	return ESP_OK;
}

static IRAM_ATTR esp_err_t probe_flash_os_delay_us(void *arg, uint32_t us)
{
	ARG_UNUSED(arg);
	esp_rom_delay_us(us);
	return ESP_OK;
}

/* MUST be non-const DRAM_ATTR (NOT .rodata/DROM!) because spiflash_end_default()
 * dereferences os_func->end while CPU0 flash cache is disabled. */
static DRAM_ATTR uint32_t s_flash_os_dummy_ctx = 1U;
static DRAM_ATTR esp_flash_os_functions_t s_probe_flash_os_funcs = {
	.start = probe_flash_os_start,
	.end = probe_flash_os_end,
	.delay_us = probe_flash_os_delay_us,
	.region_protected = NULL,
	.get_temp_buffer = NULL,
	.release_temp_buffer = NULL,
	.yield = NULL,
};
#endif

LOG_MODULE_REGISTER(nvs_cfg, LOG_LEVEL_INF);

/* Serializes slow SPI flash writes without holding g_state_mutex across flash erase/program */
static K_MUTEX_DEFINE(s_nvs_write_mutex);

const struct tz_preset g_tz_presets[TZ_PRESET_COUNT] = {
	{ "Pacific (PST/PDT)",  "PST8PDT,M3.2.0,M11.1.0" },
	{ "Mountain (MST/MDT)", "MST7MDT,M3.2.0,M11.1.0" },
	{ "Central (CST/CDT)",  "CST6CDT,M3.2.0,M11.1.0" },
	{ "Eastern (EST/EDT)",  "EST5EDT,M3.2.0,M11.1.0" },
	{ "Arizona (MST NoDST)","MST7"                   },
	{ "UTC / GMT",          "UTC0"                   },
};

static void load_factory_defaults(struct app_runtime_config *cfg)
{
	memset(cfg, 0, sizeof(*cfg));

	/* Blank Wi-Fi credentials by default - provisioned on Screen 4 */
	cfg->wifi_ssid[0] = '\0';
	cfg->wifi_psk[0] = '\0';

	/* Default Home Assistant ESPHome Native API settings (Zero-Config mDNS) */
	cfg->hass_enabled = true;
	cfg->esphome_port = 6053;
	cfg->esphome_api_password[0] = '\0';
	strncpy(cfg->hass_friendly_name, "Air Quality Probe",
		sizeof(cfg->hass_friendly_name) - 1);

	/* Default Time Zone: Pacific (PST/PDT) */
	cfg->tz_index = 0;
	strncpy(cfg->tz_posix, g_tz_presets[0].posix_str,
		sizeof(cfg->tz_posix) - 1);
	cfg->dst_enabled = false;
	cfg->use_24h_clock = false;
	cfg->use_fahrenheit = true;

	/* Default 6 Custom Card Slots for Screen 3: CO2, PM2.5, HCHO, Temp, Humid, VOC */
	cfg->custom_cards[0] = SENSOR_CO2;
	cfg->custom_cards[1] = SENSOR_PM2_5;
	cfg->custom_cards[2] = SENSOR_HCHO;
	cfg->custom_cards[3] = SENSOR_TEMP;
	cfg->custom_cards[4] = SENSOR_HUMIDITY;
	cfg->custom_cards[5] = SENSOR_VOC_IDX;

	/* Default Screen 1 Tab ("ALL") 10-Sensor Display Order */
	for (int i = 0; i < SENSOR_COUNT; i++) {
		cfg->tab1_order[i] = (uint8_t)i;
	}

	/* Master Life-Safety Alerts Default: ON */
	cfg->alerts_enabled = true;

	/* MicroSD Offline CSV FIFO Logging Default: OFF */
	cfg->sd_log_enabled = false;

	/* Thermal offset: -1.2 C (-1200 mC) */
	cfg->temp_offset_mc = -1200;

	/* Power & Backlight Defaults */
	cfg->brightness_pct = 75;
	cfg->auto_ldr_dimming = true;
	cfg->power_mode = POWER_MODE_ON;

	/* Physical Orientation Default: Portrait (Enclosure 4/2) */
	cfg->orientation = APP_ORIENTATION_PORTRAIT;

	/* Alarm ON / OFF Repeat Timing Defaults: 5 min ON (idx=1), 5 min OFF (idx=1) */
	cfg->alarm_on_idx = 1;
	cfg->alarm_off_idx = 1;
	cfg->alarm_cfg_magic = ALARM_CFG_MAGIC;
}

static int app_settings_set(const char *name, size_t len,
			    settings_read_cb read_cb, void *cb_arg)
{
	const char *next;
	int rc;

	if (settings_name_steq(name, "blob", &next) && !next) {
		if (len > sizeof(struct app_runtime_config)) {
			return -EINVAL;
		}
		rc = read_cb(cb_arg, &g_cfg, len);
		return (rc >= 0) ? 0 : rc;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(air_probe, "air_probe", NULL,
			       app_settings_set, NULL, NULL);

static void derive_unique_device_id(void)
{
	uint8_t dev_id_buf[8] = { 0 };
	ssize_t len = hwinfo_get_device_id(dev_id_buf, sizeof(dev_id_buf));

	if (len >= 6) {
		snprintf(g_device_id, sizeof(g_device_id),
			 "sen69c_%02x%02x%02x",
			 dev_id_buf[len - 3],
			 dev_id_buf[len - 2],
			 dev_id_buf[len - 1]);
		snprintf(g_mac_str, sizeof(g_mac_str),
			 "%02X:%02X:%02X:%02X:%02X:%02X",
			 dev_id_buf[len - 6], dev_id_buf[len - 5],
			 dev_id_buf[len - 4], dev_id_buf[len - 3],
			 dev_id_buf[len - 2], dev_id_buf[len - 1]);
	} else if (len >= 3) {
		snprintf(g_device_id, sizeof(g_device_id),
			 "sen69c_%02x%02x%02x",
			 dev_id_buf[len - 3],
			 dev_id_buf[len - 2],
			 dev_id_buf[len - 1]);
		snprintf(g_mac_str, sizeof(g_mac_str),
			 "A4:CF:12:%02X:%02X:%02X",
			 dev_id_buf[len - 3],
			 dev_id_buf[len - 2],
			 dev_id_buf[len - 1]);
	} else {
		snprintf(g_device_id, sizeof(g_device_id), "sen69c_default");
		snprintf(g_mac_str, sizeof(g_mac_str), "A4:CF:12:00:00:01");
	}

#if defined(CONFIG_NET_HOSTNAME_DYNAMIC)
	(void)net_hostname_set(g_device_id, strlen(g_device_id));
#endif
	LOG_INF("Derived ESPHome Node Name: %s (MAC=%s)", g_device_id, g_mac_str);
}

int app_settings_init_and_load(struct app_runtime_config *cfg)
{
#if defined(CONFIG_SOC_SERIES_ESP32)
	if (esp_flash_default_chip != NULL) {
		esp_flash_default_chip->os_func = &s_probe_flash_os_funcs;
		esp_flash_default_chip->os_func_data = &s_flash_os_dummy_ctx;
		LOG_INF("Installed IRAM-safe ESP32 SPI flash cache/IRQ guard on default flash chip");
	}
#endif

	derive_unique_device_id();
	load_factory_defaults(cfg);

	int rc = settings_subsys_init();
	if (rc) {
		LOG_ERR("settings_subsys_init failed (rc=%d)", rc);
		return rc;
	}

	rc = settings_load_subtree("air_probe");
	if (rc) {
		LOG_WRN("settings_load_subtree returned %d, using defaults", rc);
	}

	/* Sanity check tab1_order loaded from NVS (migrate from older firmware) */
	bool tab1_valid = false;
	for (int i = 1; i < SENSOR_COUNT; i++) {
		if (cfg->tab1_order[i] != 0 && cfg->tab1_order[i] < SENSOR_COUNT) {
			tab1_valid = true;
			break;
		}
	}
	if (!tab1_valid) {
		for (int i = 0; i < SENSOR_COUNT; i++) {
			cfg->tab1_order[i] = (uint8_t)i;
		}
	}

	if (cfg->brightness_pct < 5 || cfg->brightness_pct > 100) {
		cfg->brightness_pct = 75;
	}
	if (cfg->orientation > APP_ORIENTATION_LANDSCAPE_LEFT) {
		cfg->orientation = APP_ORIENTATION_PORTRAIT;
	}
	if (cfg->alarm_cfg_magic != ALARM_CFG_MAGIC) {
		/* Migrate pre-v52 NVS blob (trailing zero padding) to 5m ON / 5m OFF defaults */
		cfg->alarm_on_idx = 1;
		cfg->alarm_off_idx = 1;
		cfg->alarm_cfg_magic = ALARM_CFG_MAGIC;
	}
	if (cfg->alarm_on_idx >= ALARM_TIME_PRESET_COUNT) {
		cfg->alarm_on_idx = 1;
	}
	if (cfg->alarm_off_idx >= ALARM_TIME_PRESET_COUNT) {
		cfg->alarm_off_idx = 1;
	}

	/* POSIX timezone environment variable (Picolibc embedded doesn't use environ table) */
	/* setenv("TZ", cfg->tz_posix, 1); tzset(); */

	LOG_INF("Loaded NVS config: SSID='%s', ESPHome Port=%u (en=%d), TZ='%s', Mode=%d, Orient=%s, AlarmON=%u, AlarmOFF=%u (magic=0x%02X)",
		cfg->wifi_ssid, cfg->esphome_port,
		cfg->hass_enabled, cfg->tz_posix, cfg->power_mode,
		(cfg->orientation == APP_ORIENTATION_LANDSCAPE_LEFT) ? "Landscape Left" :
		((cfg->orientation == APP_ORIENTATION_LANDSCAPE_RIGHT) ? "Landscape Right" : "Vertical"),
		(unsigned int)cfg->alarm_on_idx, (unsigned int)cfg->alarm_off_idx,
		(unsigned int)cfg->alarm_cfg_magic);
	return 0;
}

static int save_config_snapshot(struct app_runtime_config *save_copy)
{
	/* Ensure alarm migration magic is always persisted cleanly */
	if (save_copy->alarm_cfg_magic != ALARM_CFG_MAGIC) {
		save_copy->alarm_on_idx = (save_copy->alarm_on_idx < ALARM_TIME_PRESET_COUNT) ? save_copy->alarm_on_idx : 1;
		save_copy->alarm_off_idx = (save_copy->alarm_off_idx < ALARM_TIME_PRESET_COUNT) ? save_copy->alarm_off_idx : 1;
		save_copy->alarm_cfg_magic = ALARM_CFG_MAGIC;
	}

	if (k_mutex_lock(&s_nvs_write_mutex, K_MSEC(500)) != 0) {
		LOG_ERR("Timed out acquiring NVS write mutex");
		return -EBUSY;
	}
	int rc = settings_save_one("air_probe/blob", save_copy, sizeof(*save_copy));
	k_mutex_unlock(&s_nvs_write_mutex);

	if (rc == 0) {
		LOG_INF("Saved runtime configuration to NVS flash");
	} else {
		LOG_ERR("Failed to save NVS config (rc=%d)", rc);
	}
	return rc;
}

int app_settings_save_all(const struct app_runtime_config *cfg)
{
	struct app_runtime_config save_copy = *cfg;
	return save_config_snapshot(&save_copy);
}

int app_settings_save_custom_cards(const uint8_t cards[CUSTOM_CARD_SLOTS])
{
	struct app_runtime_config snap;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	memcpy(g_cfg.custom_cards, cards, CUSTOM_CARD_SLOTS);
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_power(enum app_power_mode mode, uint8_t brightness_pct,
			    bool auto_ldr)
{
	struct app_runtime_config snap;
	if (brightness_pct < 5) {
		brightness_pct = 5;
	} else if (brightness_pct > 100) {
		brightness_pct = 100;
	}
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.power_mode = mode;
	g_cfg.brightness_pct = brightness_pct;
	g_cfg.auto_ldr_dimming = auto_ldr;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_brightness(uint8_t brightness_pct)
{
	struct app_runtime_config snap;
	if (brightness_pct < 5) {
		brightness_pct = 5;
	} else if (brightness_pct > 100) {
		brightness_pct = 100;
	}
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.brightness_pct = brightness_pct;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_tab1_order(const uint8_t order[SENSOR_COUNT])
{
	struct app_runtime_config snap;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	memcpy(g_cfg.tab1_order, order, SENSOR_COUNT);
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_alerts_enabled(bool enabled)
{
	struct app_runtime_config snap;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.alerts_enabled = enabled;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_sd_log_enabled(bool enabled)
{
	struct app_runtime_config snap;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.sd_log_enabled = enabled;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	return save_config_snapshot(&snap);
}

int app_settings_save_orientation(uint8_t orient)
{
	struct app_runtime_config snap;
	if (orient > APP_ORIENTATION_LANDSCAPE_LEFT) {
		orient = APP_ORIENTATION_PORTRAIT;
	}
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.orientation = orient;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	int rc = save_config_snapshot(&snap);
	LOG_INF("Saved orientation setting: %s (rc=%d)",
		(orient == APP_ORIENTATION_LANDSCAPE_LEFT) ? "Landscape Left" :
		((orient == APP_ORIENTATION_LANDSCAPE_RIGHT) ? "Landscape Right" : "Vertical"), rc);
	return rc;
}

int app_settings_save_use_fahrenheit(bool use_f)
{
	struct app_runtime_config snap;
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.use_fahrenheit = use_f;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	int rc = save_config_snapshot(&snap);
	LOG_INF("Saved temperature unit: %s (rc=%d)", use_f ? "Fahrenheit" : "Celsius", rc);
	return rc;
}

int app_settings_save_alarm_timing(uint8_t on_idx, uint8_t off_idx)
{
	struct app_runtime_config snap;
	if (on_idx >= ALARM_TIME_PRESET_COUNT) {
		on_idx = 1;
	}
	if (off_idx >= ALARM_TIME_PRESET_COUNT) {
		off_idx = 1;
	}
	if (k_mutex_lock(&g_state_mutex, K_MSEC(200)) != 0) {
		return -EBUSY;
	}
	g_cfg.alarm_on_idx = on_idx;
	g_cfg.alarm_off_idx = off_idx;
	g_cfg.alarm_cfg_magic = ALARM_CFG_MAGIC;
	snap = g_cfg;
	k_mutex_unlock(&g_state_mutex);
	int rc = save_config_snapshot(&snap);
	LOG_INF("Saved alarm timing presets: ON_idx=%u, OFF_idx=%u (rc=%d)",
		(unsigned int)on_idx, (unsigned int)off_idx, rc);
	return rc;
}

void app_settings_lock_for_reboot(void)
{
	/* Bounded wait: ensures no concurrent NVS flash erase/program is torn by reset */
	(void)k_mutex_lock(&s_nvs_write_mutex, K_MSEC(1500));
}



