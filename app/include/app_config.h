/*
 * Shared Application Types, 10-Sensor Metadata & Runtime State
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Zephyr Firmware
 */

#ifndef APP_CONFIG_H_
#define APP_CONFIG_H_

#include <zephyr/kernel.h>
#include <stdbool.h>
#include <stdint.h>

/* Firmware Version (Single Source of Truth) */
#define APP_FW_VERSION_NUM    58
#define APP_FW_VERSION_STR    "v58"
#define APP_FW_VERSION_PADDED "v058"

/* ==========================================================================
 * 1. Ten-Sensor Enumeration & Signature Color Palette (Screens 1, 2 & 3)
 * ========================================================================== */
enum sen69c_sensor_id {
	SENSOR_CO2 = 0,          /* Carbon Dioxide (ppm)        - Cyan      #00E5FF */
	SENSOR_PM2_5 = 1,        /* PM < 2.5 ug/m3              - Amber     #FF9100 */
	SENSOR_HCHO = 2,         /* Formaldehyde (ppb)          - Magenta   #FF4081 */
	SENSOR_VOC_IDX = 3,      /* VOC Index (100 = baseline)  - Lime      #76FF03 */
	SENSOR_NOX_IDX = 4,      /* NOx Index (1 = baseline)    - Violet    #E040FB */
	SENSOR_TEMP = 5,         /* Temperature (C / F)         - Coral Red #FF5252 */
	SENSOR_HUMIDITY = 6,     /* Relative Humidity (%RH)     - Sky Blue  #40C4FF */
	SENSOR_PM1_0 = 7,        /* PM < 1.0 ug/m3              - Yellow    #FFEA00 */
	SENSOR_PM4_0 = 8,        /* PM < 4.0 ug/m3              - Aqua Teal #1DE9B6 */
	SENSOR_PM10_0 = 9,       /* PM < 10.0 ug/m3             - Lavender  #B388FF */
	SENSOR_COUNT = 10
};

/* Air Quality Overall Alert Level (Used by HASS Notifications & Rear RGB LED) */
enum aq_alert_level {
	AQ_LEVEL_GOOD = 0,       /* Healthy baseline */
	AQ_LEVEL_MODERATE = 1,   /* Elevated - advisory */
	AQ_LEVEL_UNHEALTHY = 2,  /* Poor - active ventilation / purifier needed */
	AQ_LEVEL_HAZARDOUS = 3   /* Critical alert */
};

/* 3-State Power Mode (Selectable on Screen 4 & Synchronized with Home Assistant) */
enum app_power_mode {
	POWER_MODE_ON = 0,                 /* Display ON + Sensors ON + HASS Reporting ON */
	POWER_MODE_DISPLAY_OFF_REPORT = 1, /* Display OFF (0% heat) + Sensors & HASS ON   */
	POWER_MODE_OFF = 2                 /* Standby: Display OFF + SEN69C Fan/Sensor OFF */
};

/* Physical Display & Touch Orientation (Unified Single Firmware for Enclosures 1, 4/2, and 7) */
enum app_display_orientation {
	APP_ORIENTATION_PORTRAIT = 0,        /* 240x320 Vertical (DISPLAY_ORIENTATION_NORMAL) */
	APP_ORIENTATION_LANDSCAPE_RIGHT = 1, /* 320x240 Rotate Right / 270 deg (NVS compat w/ old LANDSCAPE=1) */
	APP_ORIENTATION_LANDSCAPE_LEFT = 2,  /* 320x240 Rotate Left / 90 deg */
	APP_ORIENTATION_LANDSCAPE = 1        /* Legacy alias */
};

#define APP_ORIENTATION_IS_LANDSCAPE(o) \
	((o) == APP_ORIENTATION_LANDSCAPE_RIGHT || (o) == APP_ORIENTATION_LANDSCAPE_LEFT)

/* Metadata Descriptor for Each of the 10 SEN69C Sensors */
struct sensor_meta {
	enum sen69c_sensor_id id;
	const char *short_name;
	const char *full_name;
	const char *unit_str;
	const char *hass_object_id;
	const char *hass_device_class; /* NULL if unitless/generic */
	uint32_t color_hex;            /* 24-bit hex color for LVGL lv_color_hex() */
	float graph_min;               /* 0% baseline for normalized Screen 2 chart */
	float graph_max;               /* 100% ceiling for normalized Screen 2 chart */
	float warn_threshold;          /* Yellow/Amber moderate threshold */
	float alert_threshold;         /* Red unhealthy threshold */
	uint8_t decimals;              /* Display decimal places (0 or 1) */
};

extern const struct sensor_meta g_sensor_meta[SENSOR_COUNT];

/* ==========================================================================
 * 2. Live Sensor Snapshot & Smart Appliance Automation Demands
 * ========================================================================== */
struct sen69c_sample {
	bool valid;
	int64_t timestamp_ms;

	/* Raw 10-channel values in standard engineering units (Temp in Celsius) */
	float values[SENSOR_COUNT];

	/* Onboard CYD front-bezel LDR ambient light reading (mV) */
	int32_t ldr_millivolts;

	/* Computed Smart Home Automation & Appliance Control Outputs */
	enum aq_alert_level alert_level;
	const char *status_text;        /* "Good", "Moderate", "Unhealthy", "Hazardous" */

	bool purifier_demand;           /* True when PM2.5, PM10, VOC, or HCHO is elevated */
	uint8_t purifier_speed_pct;     /* 0-100% proportional speed for smart air purifiers */

	bool ventilation_fan_demand;    /* True when CO2 (>1000ppm) or NOx (>15) is high */
	uint8_t ventilation_speed_pct;  /* 0-100% proportional speed for exhaust/ERV fans */

	bool ac_cooling_demand;         /* True when Temp > 24.5C (76.1F) or RH > 60% */
};

/* ==========================================================================
 * 3. Circular Trend History Ring Buffer for Screen 2 Multi-Line Graph
 * ========================================================================== */
#define HISTORY_POINTS 30 /* 30 points @ 2 mins/sample = 60 minutes (1 hour) trend */

struct sensor_history_ring {
	/* Stored as normalized 0..1000 permille integers to save SRAM */
	int16_t norm_series[SENSOR_COUNT][HISTORY_POINTS];
	uint16_t head_idx;
	uint16_t count;
};

/* ==========================================================================
 * 4. Runtime Configuration Persisted in Zephyr NVS Flash (Zero Hard-Coding)
 * ========================================================================== */
#define CUSTOM_CARD_SLOTS 6
#define ALARM_TIME_PRESET_COUNT 6 /* 0=1m, 1=5m, 2=10m, 3=15m, 4=30m, 5=1h */
#define ALARM_CFG_MAGIC 0xA5      /* Guard byte migrating v51 trailing zero padding -> 5m/5m */

struct app_runtime_config {
	/* Network Credentials (Entered on Screen 4) */
	char wifi_ssid[33];
	char wifi_psk[65];

	/* Home Assistant ESPHome Native API Settings (TCP Port 6053 + mDNS) */
	bool hass_enabled;
	uint16_t esphome_port;         /* Default: 6053 */
	char esphome_api_password[32]; /* Optional Native API password (blank = open) */
	char hass_friendly_name[32];

	/* Time Zone & Display Formatting */
	uint8_t tz_index;
	char tz_posix[40];
	bool use_24h_clock;
	bool use_fahrenheit;
	bool dst_enabled; /* Daylight Saving Time (+1h) toggle */

	/* Screen 3 Custom 6-Card Slot Assignments (Long-Press Configurable) */
	uint8_t custom_cards[CUSTOM_CARD_SLOTS];

	/* Screen 1 Tab ("ALL") 10-Sensor Display Order (Long-Press Configurable) */
	uint8_t tab1_order[SENSOR_COUNT];

	/* Master Life-Safety Alerts Enable/Disable Toggle (Screen 4 Setup Menu) */
	bool alerts_enabled;

	/* MicroSD Offline CSV FIFO Logging Toggle (Screen 4 Setup Menu) */
	bool sd_log_enabled;

	/* Thermal Offset in milli-Celsius (Default: -1200 = -1.2 C) */
	int16_t temp_offset_mc;

	/* Backlight Brightness & 3-State Power Mode */
	uint8_t brightness_pct;
	bool auto_ldr_dimming;
	enum app_power_mode power_mode;

	/* Physical Orientation (Persisted in Zephyr NVS Flash) */
	uint8_t orientation; /* enum app_display_orientation: 0 = Vertical, 1 = Rotate Right (270), 2 = Rotate Left (90) */

	/* Alarm ON / OFF Repeat Timing Presets (Appended in v51 trailing padding; 0 extra struct bytes)
	 * Indices: 0=1m, 1=5m (default), 2=10m, 3=15m, 4=30m, 5=1h */
	uint8_t alarm_on_idx;
	uint8_t alarm_off_idx;
	uint8_t alarm_cfg_magic;
};

/* Global Shared State & Synchronization Primitives */
extern struct k_mutex g_state_mutex;
extern struct app_runtime_config g_cfg;
extern struct sen69c_sample g_latest_sample;
extern struct sensor_history_ring g_history;
extern char g_device_id[24]; /* e.g., "sen69c_a4cf12" derived from ESP32 MAC */
extern char g_mac_str[18];   /* e.g., "A4:CF:12:9B:00:01" for ESPHome DeviceInfo */

/* Helper to read a sensor value formatted in user's preferred °C or °F */
static inline float app_get_display_value(const struct sen69c_sample *s,
					  enum sen69c_sensor_id id,
					  bool use_fahrenheit)
{
	if (id == SENSOR_TEMP && use_fahrenheit) {
		return (s->values[SENSOR_TEMP] * 1.8f) + 32.0f;
	}
	return s->values[id];
}

#endif /* APP_CONFIG_H_ */

