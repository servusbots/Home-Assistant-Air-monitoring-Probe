/*
 * ESPHome Native API Server (api.proto over TCP Port 6053 + mDNS) for Zephyr RTOS
 * Exposes the ELEGOO CYD + Sensirion SEN69C probe to Home Assistant's native
 * ESPHome integration as a single unified device with:
 *   - 10 SEN69C Environmental Sensors (CO2, PM1/2.5/4/10, HCHO, VOC, NOx, Temp, RH)
 *   - 2 Smart Appliance Proportional Speed Sensors (Purifier %, Ventilation %)
 *   - 3 Smart Appliance Hysteresis Binary Sensors (Purifier, Ventilation, AC Cooling)
 *   - 1 Air Quality Status Text Sensor (Good / Moderate / Unhealthy / Hazardous)
 *   - 1 Bi-Directional 3-State Power Mode Select (ON / DISPLAY_OFF_HASS / OFF)
 *   - 2 Maintenance Action Buttons (SEN69C Fan Self-Clean & SHT4x Anti-Creep Heater)
 */

#include "hass_esphome_api.h"
#include "battery_mgr.h"
#include "nvs_settings.h"
#include "ota_mgr.h"
#include "power_backlight_mgr.h"
#include "sen69c_driver.h"
#include "ui_four_screens.h"
#include "wifi_sntp_mgr.h"
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/net/dns_sd.h>
#include <zephyr/net/socket.h>
#include <zephyr/posix/fcntl.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <zephyr/net/mdns_responder.h>
#include <zephyr/sys/byteorder.h>
#include <string.h>

LOG_MODULE_REGISTER(esphome_api, LOG_LEVEL_INF);

/* ==========================================================================
 * 1. Dynamic mDNS / DNS-SD Advertisement (Unique g_device_id, BE16 ports, RFC 6763 TXT)
 *    Registers both _esphomelib._tcp.local (6053) and _http._tcp.local (80).
 * ========================================================================== */
#define ESPHOME_DEFAULT_PORT 6053
static const uint16_t s_esphome_port_be = sys_cpu_to_be16(ESPHOME_DEFAULT_PORT);
static const uint16_t s_http_port_be = sys_cpu_to_be16(80);

static const char s_esphome_txt[] =
	"\x11" "version=2026.10.0"
	"\x15" "board=esp32-2432s028r"
	"\x0e" "platform=ESP32"
	"\x0c" "network=wifi";

static const char s_http_txt[] =
	"\x06" "path=/"
	"\x15" "board=esp32-2432s028r"
	"\x18" "app=servusbots-air-probe";

static struct dns_sd_rec s_mdns_ext_recs[2];

/* ==========================================================================
 * 2. ESPHome Native API Message Type IDs (from official api.proto)
 * ========================================================================== */
#define API_MSG_HELLO_REQ                 1
#define API_MSG_HELLO_RESP                2
#define API_MSG_CONNECT_REQ               3
#define API_MSG_CONNECT_RESP              4
#define API_MSG_DISCONNECT_REQ            5
#define API_MSG_DISCONNECT_RESP           6
#define API_MSG_PING_REQ                  7
#define API_MSG_PING_RESP                 8
#define API_MSG_DEVICE_INFO_REQ           9
#define API_MSG_DEVICE_INFO_RESP          10
#define API_MSG_LIST_ENTITIES_REQ         11
#define API_MSG_LIST_ENTITIES_BIN_SENSOR  12
#define API_MSG_LIST_ENTITIES_SENSOR      16
#define API_MSG_LIST_ENTITIES_SWITCH      17
#define API_MSG_LIST_ENTITIES_TEXT_SENSOR 18
#define API_MSG_LIST_ENTITIES_DONE_RESP   19
#define API_MSG_SUBSCRIBE_STATES_REQ      20
#define API_MSG_BIN_SENSOR_STATE_RESP     21
#define API_MSG_SWITCH_STATE_RESP         26
#define API_MSG_SENSOR_STATE_RESP         25
#define API_MSG_TEXT_SENSOR_STATE_RESP    27
#define API_MSG_SUBSCRIBE_LOGS_REQ        28
#define API_MSG_SWITCH_COMMAND_REQ        33
#define API_MSG_SUBSCRIBE_HA_SERVICES_REQ 34
#define API_MSG_GET_TIME_REQ              36
#define API_MSG_GET_TIME_RESP             37
#define API_MSG_SUBSCRIBE_HA_STATES_REQ   38
#define API_MSG_LIST_ENTITIES_NUMBER      49
#define API_MSG_NUMBER_STATE_RESP         50
#define API_MSG_NUMBER_COMMAND_REQ        51
#define API_MSG_LIST_ENTITIES_SELECT      52
#define API_MSG_SELECT_STATE_RESP         53
#define API_MSG_SELECT_COMMAND_REQ        54
#define API_MSG_LIST_ENTITIES_BUTTON      61
#define API_MSG_BUTTON_COMMAND_REQ        62
#define API_MSG_LIST_ENTITIES_UPDATE      116
#define API_MSG_UPDATE_STATE_RESP         117
#define API_MSG_UPDATE_COMMAND_REQ        118

#define UPDATE_COMMAND_NONE               0U
#define UPDATE_COMMAND_UPDATE             1U
#define UPDATE_COMMAND_CHECK              2U

/* Unique 32-Bit Entity Keys (Fixed32 hashes for ESPHome Native API) */
#define KEY_SENSOR_BASE           0x10000100U /* +0..9 for 10 SEN69C channels */
#define KEY_SENSOR_PURIFIER_PCT   0x10000201U
#define KEY_SENSOR_VENT_PCT       0x10000202U
#define KEY_BIN_PURIFIER_DEMAND   0x20000101U
#define KEY_BIN_VENT_DEMAND       0x20000102U
#define KEY_BIN_AC_COOLING_DEMAND 0x20000103U
#define KEY_TEXT_AQ_STATUS        0x30000101U
#define KEY_SELECT_POWER_MODE     0x40000101U
#define KEY_SELECT_ORIENTATION    0x40000102U
#define KEY_BTN_FAN_CLEAN         0x50000101U
#define KEY_BTN_SHT_HEATER        0x50000102U
#define KEY_SWITCH_ALERTS_EN      0x60000101U
#define KEY_NUMBER_BRIGHTNESS     0x70000101U
#define KEY_UPDATE_FIRMWARE       0x80000101U
#define KEY_SENSOR_BATTERY         0x20000020U
#define KEY_SENSOR_BATTERY_VOLTAGE 0x20000021U

/* Protobuf Wire Types */
#define PB_WIRE_VARINT 0U
#define PB_WIRE_64BIT  1U
#define PB_WIRE_LEN    2U
#define PB_WIRE_32BIT  5U

/* Server Socket & Multi-Client Session State */
#define ESPHOME_MAX_CLIENTS 2
#define ESPHOME_RX_BUF_SIZE 256

struct esphome_client {
	int fd;
	bool subscribed;
	int8_t last_advertised_bat_present;
	uint8_t rx_buf[ESPHOME_RX_BUF_SIZE];
	size_t rx_len; /* Owned exclusively by net_hass_tid (hass_esphome_process) */
};

static int s_listen_fd = -1;
static struct esphome_client s_clients[ESPHOME_MAX_CLIENTS];
static uint8_t s_evict_cursor;
static volatile int8_t s_pending_power_mode = -1;
static volatile int64_t s_pending_power_mode_until_ms = 0;
static volatile int8_t s_pending_alerts_en = -1;
static volatile int64_t s_pending_alerts_until_ms = 0;
static struct in_addr s_hass_client_ip;
static bool s_has_client_ip = false;
static K_MUTEX_DEFINE(s_socket_mutex);

/* ==========================================================================
 * 3. Lightweight Zero-Dependency Protobuf Wire Encoder / Decoder
 * ========================================================================== */
struct pb_writer {
	uint8_t *buf;
	size_t cap;
	size_t len;
};

static void pb_put_byte(struct pb_writer *w, uint8_t b)
{
	if (w->len < w->cap) {
		w->buf[w->len++] = b;
	}
}

static void pb_put_varint(struct pb_writer *w, uint32_t val)
{
	while (val >= 0x80U) {
		pb_put_byte(w, (uint8_t)((val & 0x7FU) | 0x80U));
		val >>= 7;
	}
	pb_put_byte(w, (uint8_t)(val & 0x7FU));
}

static void pb_put_tag(struct pb_writer *w, uint32_t field_num, uint32_t wire_type)
{
	pb_put_varint(w, (field_num << 3) | (wire_type & 0x07U));
}

static void pb_put_uint32(struct pb_writer *w, uint32_t field_num, uint32_t val)
{
	if (val == 0) {
		return;
	}
	pb_put_tag(w, field_num, PB_WIRE_VARINT);
	pb_put_varint(w, val);
}

static void pb_put_bool(struct pb_writer *w, uint32_t field_num, bool val)
{
	if (!val) {
		return;
	}
	pb_put_tag(w, field_num, PB_WIRE_VARINT);
	pb_put_byte(w, 1U);
}

static void pb_put_fixed32(struct pb_writer *w, uint32_t field_num, uint32_t val)
{
	pb_put_tag(w, field_num, PB_WIRE_32BIT);
	pb_put_byte(w, (uint8_t)(val & 0xFFU));
	pb_put_byte(w, (uint8_t)((val >> 8) & 0xFFU));
	pb_put_byte(w, (uint8_t)((val >> 16) & 0xFFU));
	pb_put_byte(w, (uint8_t)((val >> 24) & 0xFFU));
}

static void pb_put_float(struct pb_writer *w, uint32_t field_num, float val)
{
	uint32_t bits = 0;
	memcpy(&bits, &val, sizeof(bits));
	pb_put_fixed32(w, field_num, bits);
}

static void pb_put_str(struct pb_writer *w, uint32_t field_num, const char *str)
{
	if (!str || str[0] == '\0') {
		return;
	}
	size_t slen = strlen(str);
	pb_put_tag(w, field_num, PB_WIRE_LEN);
	pb_put_varint(w, (uint32_t)slen);
	for (size_t i = 0; i < slen; i++) {
		pb_put_byte(w, (uint8_t)str[i]);
	}
}

static int pb_read_varint(const uint8_t *buf, size_t len, size_t *offset, uint32_t *out_val)
{
	uint32_t res = 0;
	uint32_t shift = 0;

	while (*offset < len && shift < 35) {
		uint8_t b = buf[(*offset)++];
		res |= ((uint32_t)(b & 0x7FU)) << shift;
		if ((b & 0x80U) == 0) {
			*out_val = res;
			return 0;
		}
		shift += 7;
	}
	return -EAGAIN;
}

static void close_client_slot_locked(int slot)
{
	if (slot < 0 || slot >= ESPHOME_MAX_CLIENTS) {
		return;
	}
	if (s_clients[slot].fd >= 0) {
		zsock_close(s_clients[slot].fd);
		s_clients[slot].fd = -1;
	}
	s_clients[slot].subscribed = false;
	s_clients[slot].last_advertised_bat_present = -1;
	/* Note: rx_len is owned exclusively by net_hass_tid (hass_esphome_process) */
}

static void close_client_slot(int slot)
{
	k_mutex_lock(&s_socket_mutex, K_FOREVER);
	close_client_slot_locked(slot);
	k_mutex_unlock(&s_socket_mutex);
}

static void close_all_clients(void)
{
	k_mutex_lock(&s_socket_mutex, K_FOREVER);
	for (int i = 0; i < ESPHOME_MAX_CLIENTS; i++) {
		close_client_slot_locked(i);
	}
	s_pending_power_mode = -1;
	s_pending_power_mode_until_ms = 0;
	s_pending_alerts_en = -1;
	s_pending_alerts_until_ms = 0;
	k_mutex_unlock(&s_socket_mutex);
}

static int esphome_send_frame_checked(int slot, int expected_fd, bool require_subscribed,
				      uint32_t msg_type, const uint8_t *payload, size_t payload_len)
{
	if (slot < 0 || slot >= ESPHOME_MAX_CLIENTS) {
		return -EINVAL;
	}

	if (k_mutex_lock(&s_socket_mutex, K_MSEC(100)) != 0) {
		return -EBUSY;
	}
	if (s_clients[slot].fd < 0 ||
	    (expected_fd >= 0 && s_clients[slot].fd != expected_fd) ||
	    (require_subscribed && !s_clients[slot].subscribed)) {
		k_mutex_unlock(&s_socket_mutex);
		return -ENOTCONN;
	}

	uint8_t frame[384];
	struct pb_writer hdr = { .buf = frame, .cap = sizeof(frame), .len = 0 };

	/* Plaintext ESPHome Native API frame indicator = 0x00 */
	pb_put_byte(&hdr, 0x00);
	pb_put_varint(&hdr, (uint32_t)payload_len);
	pb_put_varint(&hdr, msg_type);

	if (hdr.len + payload_len > sizeof(frame)) {
		k_mutex_unlock(&s_socket_mutex);
		return -ENOMEM;
	}
	if (payload_len > 0 && payload) {
		memcpy(&frame[hdr.len], payload, payload_len);
	}

	size_t total = hdr.len + payload_len;
	size_t sent_total = 0;
	int retries = 0;

	while (sent_total < total && retries < 30) {
		ssize_t sent = zsock_send(s_clients[slot].fd, &frame[sent_total], total - sent_total, 0);
		if (sent > 0) {
			sent_total += (size_t)sent;
			retries = 0;
		} else if (sent == 0) {
			k_msleep(5);
			retries++;
			continue;
		} else {
			int err = errno;
			if (err == EAGAIN || err == EWOULDBLOCK) {
				k_msleep(5);
				retries++;
				continue;
			}
			LOG_WRN("ESPHome socket[%d] send failed (errno=%d); closing slot", slot, err);
			close_client_slot_locked(slot);
			k_mutex_unlock(&s_socket_mutex);
			return -err;
		}
	}

	if (sent_total < total) {
		LOG_WRN("ESPHome socket[%d] send timeout (sent %u/%u); closing slot",
			slot, (unsigned)sent_total, (unsigned)total);
		close_client_slot_locked(slot);
		k_mutex_unlock(&s_socket_mutex);
		return -ETIMEDOUT;
	}
	k_mutex_unlock(&s_socket_mutex);
	return 0;
}

static int esphome_send_frame_to(int slot, uint32_t msg_type, const uint8_t *payload, size_t payload_len)
{
	return esphome_send_frame_checked(slot, -1, false, msg_type, payload, payload_len);
}

static int esphome_broadcast_frame(uint32_t msg_type, const uint8_t *payload,
				   size_t payload_len, bool require_subscribed)
{
	int sent_ok = 0;
	int last_err = -ENOTCONN;

	for (int slot = 0; slot < ESPHOME_MAX_CLIENTS; slot++) {
		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		int target_fd = (s_clients[slot].fd >= 0 &&
				 (!require_subscribed || s_clients[slot].subscribed))
				? s_clients[slot].fd : -1;
		k_mutex_unlock(&s_socket_mutex);
		if (target_fd < 0) {
			continue;
		}
		int rc = esphome_send_frame_checked(slot, target_fd, require_subscribed,
						    msg_type, payload, payload_len);
		if (rc == 0) {
			sent_ok++;
		} else {
			last_err = rc;
		}
	}
	return (sent_ok > 0) ? 0 : last_err;
}

/* ==========================================================================
 * 4. Entity Discovery & State Builders
 * ========================================================================== */
static const char *power_mode_to_str(enum app_power_mode mode)
{
	switch (mode) {
	case POWER_MODE_DISPLAY_OFF_REPORT:
		return "Display OFF + HASS";
	case POWER_MODE_OFF:
		return "Power OFF (Standby)";
	case POWER_MODE_ON:
	default:
		return "Power ON";
	}
}

static int send_sensor_entity_def(int slot, uint32_t key, const char *obj_id,
				  const char *name, const char *unit,
				  uint8_t decimals, const char *dev_class)
{
	uint8_t buf[256];
	struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };

	pb_put_str(&w, 1, obj_id);
	pb_put_fixed32(&w, 2, key);
	pb_put_str(&w, 3, name);
	pb_put_str(&w, 6, unit);
	pb_put_uint32(&w, 7, decimals);
	pb_put_str(&w, 9, dev_class);
	pb_put_uint32(&w, 10, 1U); /* STATE_CLASS_MEASUREMENT = 1 */

	return esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_SENSOR, buf, w.len);
}

static void __maybe_unused send_binary_sensor_entity_def(int slot, uint32_t key, const char *obj_id,
					  const char *name, const char *dev_class)
{
	uint8_t buf[192];
	struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };

	pb_put_str(&w, 1, obj_id);
	pb_put_fixed32(&w, 2, key);
	pb_put_str(&w, 3, name);
	pb_put_str(&w, 5, dev_class);

	(void)esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_BIN_SENSOR, buf, w.len);
}

static void send_all_entity_definitions(int slot)
{
	/* 1. All 10 Sensirion SEN69C Environmental Channels */
	for (int i = 0; i < SENSOR_COUNT; i++) {
		const struct sensor_meta *m = &g_sensor_meta[i];
		const char *unit = "";
		if (i == SENSOR_TEMP) {
			unit = "°C";
		} else if (i == SENSOR_HUMIDITY) {
			unit = "%";
		} else if (i == SENSOR_CO2) {
			unit = "ppm";
		} else if (i == SENSOR_HCHO) {
			unit = "ppb";
		} else if (i == SENSOR_VOC_IDX || i == SENSOR_NOX_IDX) {
			unit = ""; /* AQI device class in Home Assistant expects no unit of measurement */
		} else {
			/* PM1.0, PM2.5, PM4.0, PM10.0: standard UTF-8 microgram per cubic meter */
			unit = "\xC2\xB5\x67\x2F\x6D\xC2\xB3"; /* "µg/m³" */
		}
		if (send_sensor_entity_def(slot, KEY_SENSOR_BASE + (uint32_t)i,
					   m->hass_object_id,
					   m->full_name,
					   unit,
					   m->decimals,
					   m->hass_device_class) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 2. Overall Air Quality Status Text Sensor */
	{
		uint8_t buf[160];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "air_quality_status");
		pb_put_fixed32(&w, 2, KEY_TEXT_AQ_STATUS);
		pb_put_str(&w, 3, "Air Quality Status");
		pb_put_str(&w, 5, "mdi:air-filter");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_TEXT_SENSOR, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 3. Bi-Directional 3-State Power Mode Select Entity */
	{
		uint8_t buf[192];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "power_mode");
		pb_put_fixed32(&w, 2, KEY_SELECT_POWER_MODE);
		pb_put_str(&w, 3, "Probe Power Mode");
		pb_put_str(&w, 5, "mdi:power");
		pb_put_str(&w, 6, "Power ON");
		pb_put_str(&w, 6, "Display OFF + HASS");
		pb_put_str(&w, 6, "Power OFF (Standby)");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_SELECT, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}
	{
		uint8_t buf[220];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "probe_orientation");
		pb_put_fixed32(&w, 2, KEY_SELECT_ORIENTATION);
		pb_put_str(&w, 3, "Display Orientation");
		pb_put_str(&w, 5, "mdi:screen-rotation");
		pb_put_str(&w, 6, "Vertical (Portrait)");
		pb_put_str(&w, 6, "Landscape Right");
		pb_put_str(&w, 6, "Landscape Left");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_SELECT, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 3b. Optional LiPo Battery Level & Voltage Sensors (ONLY advertised when battery is detected) */
	bool bat_present = battery_mgr_is_present();
	k_mutex_lock(&s_socket_mutex, K_FOREVER);
	if (s_clients[slot].fd >= 0) {
		s_clients[slot].last_advertised_bat_present = bat_present ? 1 : 0;
	}
	k_mutex_unlock(&s_socket_mutex);
	if (bat_present) {
		if (send_sensor_entity_def(slot, KEY_SENSOR_BATTERY,
					   "probe_battery_level",
					   "Battery Level",
					   "%",
					   0,
					   "battery") < 0) {
			return;
		}
		k_msleep(5);
		if (send_sensor_entity_def(slot, KEY_SENSOR_BATTERY_VOLTAGE,
					   "probe_battery_voltage",
					   "Battery Voltage",
					   "V",
					   2,
					   "voltage") < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 4. SEN69C Maintenance Action Buttons (Fan Clean & SHT4x Anti-Creep Heater) */
	{
		uint8_t buf[160];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "sen69c_fan_clean");
		pb_put_fixed32(&w, 2, KEY_BTN_FAN_CLEAN);
		pb_put_str(&w, 3, "SEN69C Fan Self-Clean (10s)");
		pb_put_str(&w, 5, "mdi:fan-alert");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_BUTTON, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}
	{
		uint8_t buf[160];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "sen69c_sht_anticreep_heater");
		pb_put_fixed32(&w, 2, KEY_BTN_SHT_HEATER);
		pb_put_str(&w, 3, "SEN69C SHT4x Anti-Creep Heater Pulse");
		pb_put_str(&w, 5, "mdi:radiator");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_BUTTON, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 5. Master Life-Safety Alerts Switch */
	{
		uint8_t buf[160];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "probe_alerts_enabled");
		pb_put_fixed32(&w, 2, KEY_SWITCH_ALERTS_EN);
		pb_put_str(&w, 3, "Probe Life-Safety Alerts");
		pb_put_str(&w, 5, "mdi:bell-alert");
		pb_put_bool(&w, 6, false); /* assumed_state = false */
		pb_put_bool(&w, 7, false); /* disabled_by_default = false */
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_SWITCH, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 5b. Screen Backlight Brightness Number Entity (Slider 5..100%) */
	{
		uint8_t buf[160];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "display_brightness");
		pb_put_fixed32(&w, 2, KEY_NUMBER_BRIGHTNESS);
		pb_put_str(&w, 3, "Screen Brightness");
		pb_put_str(&w, 5, "mdi:brightness-6");
		pb_put_float(&w, 6, 5.0f);
		pb_put_float(&w, 7, 100.0f);
		pb_put_float(&w, 8, 1.0f);
		pb_put_bool(&w, 9, false);   /* disabled_by_default = false */
		pb_put_uint32(&w, 10, 0U);   /* entity_category = NONE */
		pb_put_str(&w, 11, "%");
		pb_put_uint32(&w, 12, 2U);   /* NUMBER_MODE_SLIDER = 2 */
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_NUMBER, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 5c. Firmware Update Entity (ESPHome Native OTA Update) */
	{
		uint8_t buf[192];
		struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
		pb_put_str(&w, 1, "air_probe_firmware");
		pb_put_fixed32(&w, 2, KEY_UPDATE_FIRMWARE);
		pb_put_str(&w, 3, "Firmware Update");
		pb_put_str(&w, 5, "mdi:package-up");
		pb_put_bool(&w, 6, false);  /* disabled_by_default = false */
		pb_put_uint32(&w, 7, 1U);   /* entity_category = CONFIG (1) */
		pb_put_str(&w, 8, "firmware");
		if (esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_UPDATE, buf, w.len) < 0) {
			return;
		}
		k_msleep(5);
	}

	/* 6. ListEntitiesDoneResponse */
	(void)esphome_send_frame_to(slot, API_MSG_LIST_ENTITIES_DONE_RESP, NULL, 0);
}

static int send_sensor_state_to(int slot, int expected_fd, uint32_t key, float value)
{
	if (!isfinite(value)) {
		LOG_WRN("ESPHome: refusing to publish non-finite float for key 0x%08X", key);
		return 0;
	}
	uint8_t buf[32];
	struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
	pb_put_fixed32(&w, 1, key);
	pb_put_float(&w, 2, value);
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_SENSOR_STATE_RESP, buf, w.len);
}

static void send_sensor_state_missing_to(int slot, uint32_t key)
{
	uint8_t buf[32];
	struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
	pb_put_fixed32(&w, 1, key);
	pb_put_bool(&w, 3, true); /* missing_state = true */
	(void)esphome_send_frame_to(slot, API_MSG_SENSOR_STATE_RESP, buf, w.len);
}

static int send_text_sensor_state_to(int slot, int expected_fd, uint32_t key, const char *text)
{
	uint8_t buf[96];
	struct pb_writer w = { .buf = buf, .cap = sizeof(buf), .len = 0 };
	pb_put_fixed32(&w, 1, key);
	pb_put_str(&w, 2, text ? text : "Good");
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_TEXT_SENSOR_STATE_RESP, buf, w.len);
}

static size_t build_power_mode_frame(uint8_t *buf, size_t cap, enum app_power_mode mode)
{
	if (s_pending_power_mode >= 0 && (enum app_power_mode)s_pending_power_mode != mode) {
		s_pending_power_mode = -1;
	}
	struct pb_writer w = { .buf = buf, .cap = cap, .len = 0 };
	pb_put_fixed32(&w, 1, KEY_SELECT_POWER_MODE);
	pb_put_str(&w, 2, power_mode_to_str(mode));
	pb_put_bool(&w, 3, false); /* missing_state = false */
	return w.len;
}

static int publish_power_mode_to(int slot, int expected_fd, enum app_power_mode mode)
{
	uint8_t buf[64];
	size_t len = build_power_mode_frame(buf, sizeof(buf), mode);
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_SELECT_STATE_RESP, buf, len);
}

int hass_esphome_publish_power_mode(enum app_power_mode mode)
{
	uint8_t buf[64];
	size_t len = build_power_mode_frame(buf, sizeof(buf), mode);
	return esphome_broadcast_frame(API_MSG_SELECT_STATE_RESP, buf, len, true);
}

static const char *orient_to_hass_str(uint8_t orientation)
{
	if (orientation == APP_ORIENTATION_LANDSCAPE_LEFT) {
		return "Landscape Left";
	}
	if (orientation == APP_ORIENTATION_LANDSCAPE_RIGHT) {
		return "Landscape Right";
	}
	return "Vertical (Portrait)";
}

static size_t build_orientation_frame(uint8_t *buf, size_t cap, uint8_t orientation)
{
	struct pb_writer w = { .buf = buf, .cap = cap, .len = 0 };
	pb_put_fixed32(&w, 1, KEY_SELECT_ORIENTATION);
	pb_put_str(&w, 2, orient_to_hass_str(orientation));
	pb_put_bool(&w, 3, false); /* missing_state = false */
	return w.len;
}

static int publish_orientation_to(int slot, int expected_fd, uint8_t orientation)
{
	uint8_t buf[128];
	size_t len = build_orientation_frame(buf, sizeof(buf), orientation);
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_SELECT_STATE_RESP, buf, len);
}

int hass_esphome_publish_orientation(uint8_t orientation)
{
	uint8_t buf[128];
	size_t len = build_orientation_frame(buf, sizeof(buf), orientation);
	return esphome_broadcast_frame(API_MSG_SELECT_STATE_RESP, buf, len, true);
}

static size_t build_brightness_frame(uint8_t *buf, size_t cap, uint8_t brightness_pct)
{
	if (brightness_pct < 5) {
		brightness_pct = 5;
	} else if (brightness_pct > 100) {
		brightness_pct = 100;
	}
	struct pb_writer w = { .buf = buf, .cap = cap, .len = 0 };
	pb_put_fixed32(&w, 1, KEY_NUMBER_BRIGHTNESS);
	pb_put_float(&w, 2, (float)brightness_pct);
	pb_put_bool(&w, 3, false); /* missing_state = false */
	return w.len;
}

static int publish_brightness_to(int slot, int expected_fd, uint8_t brightness_pct)
{
	uint8_t buf[32];
	size_t len = build_brightness_frame(buf, sizeof(buf), brightness_pct);
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_NUMBER_STATE_RESP, buf, len);
}

int hass_esphome_publish_brightness(uint8_t brightness_pct)
{
	uint8_t buf[32];
	size_t len = build_brightness_frame(buf, sizeof(buf), brightness_pct);
	return esphome_broadcast_frame(API_MSG_NUMBER_STATE_RESP, buf, len, true);
}

static size_t build_alerts_enabled_frame(uint8_t *buf, size_t cap, bool enabled)
{
	if (s_pending_alerts_en >= 0 && (s_pending_alerts_en != 0) != enabled) {
		s_pending_alerts_en = -1;
	}
	struct pb_writer w = { .buf = buf, .cap = cap, .len = 0 };
	pb_put_fixed32(&w, 1, KEY_SWITCH_ALERTS_EN);
	pb_put_bool(&w, 2, enabled);
	pb_put_bool(&w, 4, false); /* missing_state = false */
	return w.len;
}

static int publish_alerts_enabled_to(int slot, int expected_fd, bool enabled)
{
	uint8_t buf[32];
	size_t len = build_alerts_enabled_frame(buf, sizeof(buf), enabled);
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_SWITCH_STATE_RESP, buf, len);
}

static int publish_battery_states_to(int slot, int expected_fd)
{
	struct battery_status st;
	battery_mgr_get_status(&st);
	if (!st.present) {
		return 0;
	}
	int rc = send_sensor_state_to(slot, expected_fd, KEY_SENSOR_BATTERY, (float)st.percent);
	if (rc < 0) {
		return rc;
	}
	return send_sensor_state_to(slot, expected_fd, KEY_SENSOR_BATTERY_VOLTAGE,
				    (float)st.voltage_mv / 1000.0f);
}

static bool resolve_publish_alerts(void)
{
	bool pub_alerts = g_cfg.alerts_enabled;
	int8_t pend_al = s_pending_alerts_en;
	if (pend_al >= 0) {
		if (pub_alerts == (pend_al != 0) ||
		    k_uptime_get() >= s_pending_alerts_until_ms) {
			s_pending_alerts_en = -1;
		} else {
			pub_alerts = (pend_al != 0);
		}
	}
	return pub_alerts;
}

static enum app_power_mode resolve_publish_power_mode(void)
{
	enum app_power_mode pub_mode = g_cfg.power_mode;
	int8_t pend = s_pending_power_mode;
	if (pend >= 0) {
		if (pub_mode == (enum app_power_mode)pend ||
		    k_uptime_get() >= s_pending_power_mode_until_ms) {
			s_pending_power_mode = -1;
		} else {
			pub_mode = (enum app_power_mode)pend;
		}
	}
	return pub_mode;
}

static int publish_telemetry_to_slot(int slot, int expected_fd, const struct sen69c_sample *sample,
				     bool pub_alerts, enum app_power_mode pub_mode)
{
	int rc;

	/* 1. Stream all 10 SEN69C environmental sensor values */
	for (int i = 0; i < SENSOR_COUNT; i++) {
		rc = send_sensor_state_to(slot, expected_fd,
					  KEY_SENSOR_BASE + (uint32_t)i, sample->values[i]);
		if (rc < 0) {
			return rc;
		}
		if (((i + 1) & 3) == 0) {
			k_msleep(2);
		}
	}

	/* 2. Stream overall air quality status, battery sensors, alerts switch, power mode & brightness */
	rc = send_text_sensor_state_to(slot, expected_fd, KEY_TEXT_AQ_STATUS, sample->status_text);
	if (rc < 0) {
		return rc;
	}
	rc = publish_battery_states_to(slot, expected_fd);
	if (rc < 0) {
		return rc;
	}
	k_msleep(2);

	rc = publish_alerts_enabled_to(slot, expected_fd, pub_alerts);
	if (rc < 0) {
		return rc;
	}
	rc = publish_power_mode_to(slot, expected_fd, pub_mode);
	if (rc < 0) {
		return rc;
	}
	rc = publish_orientation_to(slot, expected_fd, g_cfg.orientation);
	if (rc < 0) {
		return rc;
	}
	return publish_brightness_to(slot, expected_fd, g_cfg.brightness_pct);
}

int hass_esphome_publish_telemetry(const struct sen69c_sample *sample)
{
	if (!sample || !sample->valid) {
		return -EINVAL;
	}

	bool pub_alerts = resolve_publish_alerts();
	enum app_power_mode pub_mode = resolve_publish_power_mode();

	int sent_ok = 0;
	int last_err = -ENOTCONN;

	for (int slot = 0; slot < ESPHOME_MAX_CLIENTS; slot++) {
		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		int target_fd = (s_clients[slot].fd >= 0 && s_clients[slot].subscribed)
				? s_clients[slot].fd : -1;
		k_mutex_unlock(&s_socket_mutex);
		if (target_fd < 0) {
			continue;
		}
		int rc = publish_telemetry_to_slot(slot, target_fd, sample, pub_alerts, pub_mode);
		if (rc == 0) {
			sent_ok++;
		} else {
			last_err = rc;
		}
	}

	return (sent_ok > 0) ? 0 : last_err;
}

/* ==========================================================================
 * 5. Incoming ESPHome Native API Request Dispatcher
 * ========================================================================== */
static bool pb_skip_field(const uint8_t *buf, size_t len, size_t *off, uint32_t wire)
{
	if (wire == PB_WIRE_VARINT) {
		for (int i = 0; i < 10 && *off < len; i++) {
			if ((buf[(*off)++] & 0x80U) == 0) {
				return true;
			}
		}
		return false;
	} else if (wire == PB_WIRE_64BIT) {
		if (*off + 8 > len) {
			return false;
		}
		*off += 8;
		return true;
	} else if (wire == PB_WIRE_LEN) {
		uint32_t dlen = 0;
		if (pb_read_varint(buf, len, off, &dlen) < 0 || *off + dlen > len) {
			return false;
		}
		*off += dlen;
		return true;
	} else if (wire == PB_WIRE_32BIT) {
		if (*off + 4 > len) {
			return false;
		}
		*off += 4;
		return true;
	}
	return false;
}

static char ascii_lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool str_eq_ci(const char *a, const char *b)
{
	while (*a && *b) {
		if (ascii_lower(*a++) != ascii_lower(*b++)) {
			return false;
		}
	}
	return (*a == '\0' && *b == '\0');
}

static bool str_contains_ci(const char *haystack, const char *needle)
{
	if (!haystack || !needle || needle[0] == '\0') {
		return false;
	}
	for (const char *h = haystack; *h != '\0'; h++) {
		const char *p = h;
		const char *q = needle;
		while (*p && *q && ascii_lower(*p) == ascii_lower(*q)) {
			p++;
			q++;
		}
		if (*q == '\0') {
			return true;
		}
	}
	return false;
}

static void handle_select_command(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	uint32_t key = 0;
	char state_str[48] = { 0 };

	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		uint32_t field = tag_wire >> 3;
		uint32_t wire = tag_wire & 0x07U;

		if (field == 1 && wire == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&key, &payload[off], 4);
			off += 4;
		} else if (field == 2 && wire == PB_WIRE_LEN) {
			uint32_t slen = 0;
			if (pb_read_varint(payload, len, &off, &slen) < 0 || off + slen > len) {
				break;
			}
			size_t copy_len = (slen < sizeof(state_str) - 1) ? slen : (sizeof(state_str) - 1);
			memcpy(state_str, &payload[off], copy_len);
			state_str[copy_len] = '\0';
			off += slen;
		} else {
			if (!pb_skip_field(payload, len, &off, wire)) {
				break;
			}
		}
	}

	if (key == KEY_SELECT_POWER_MODE && state_str[0] != '\0') {
		enum app_power_mode target_mode;
		bool matched = true;

		if (strcmp(state_str, "Display OFF + HASS") == 0 ||
		    str_contains_ci(state_str, "display") ||
		    str_contains_ci(state_str, "disp") ||
		    str_contains_ci(state_str, "bedroom")) {
			target_mode = POWER_MODE_DISPLAY_OFF_REPORT;
		} else if (strcmp(state_str, "Power OFF (Standby)") == 0 ||
			   str_contains_ci(state_str, "standby") ||
			   str_contains_ci(state_str, "power off") ||
			   str_eq_ci(state_str, "off")) {
			target_mode = POWER_MODE_OFF;
		} else if (strcmp(state_str, "Power ON") == 0 ||
			   str_contains_ci(state_str, "power on") ||
			   str_eq_ci(state_str, "on")) {
			target_mode = POWER_MODE_ON;
		} else {
			matched = false;
			target_mode = g_cfg.power_mode;
		}

		if (!matched) {
			LOG_WRN("HASS API: Unknown power mode option '%s' ignored", state_str);
			(void)hass_esphome_publish_power_mode(g_cfg.power_mode);
			return;
		}

		LOG_INF("HASS API: Power mode select command -> '%s' (mode=%d)",
			state_str, (int)target_mode);

		/* Publish confirmed state immediately BEFORE disconnecting Wi-Fi (for Standby)
		 * and marshal hardware SPI2 display/SEN69C transition onto the main UI thread.
		 */
		s_pending_power_mode = (int8_t)target_mode;
		s_pending_power_mode_until_ms = k_uptime_get() + 500LL;
		(void)hass_esphome_publish_power_mode(target_mode);
		if (target_mode == POWER_MODE_OFF) {
			/* Let TCP flush SelectStateResponse before main thread disconnects Wi-Fi */
			k_msleep(60);
		}
		ui_update_power_mode(target_mode);
	} else if (key == KEY_SELECT_ORIENTATION && state_str[0] != '\0') {
		uint8_t new_orient = APP_ORIENTATION_PORTRAIT;
		if (str_contains_ci(state_str, "left")) {
			new_orient = APP_ORIENTATION_LANDSCAPE_LEFT;
		} else if (str_contains_ci(state_str, "right") ||
			   str_contains_ci(state_str, "landscape")) {
			new_orient = APP_ORIENTATION_LANDSCAPE_RIGHT;
		}
		LOG_INF("HASS API: Orientation select command -> %s (current: %s)",
			orient_to_hass_str(new_orient), orient_to_hass_str(g_cfg.orientation));
		if (new_orient != g_cfg.orientation) {
			(void)app_settings_save_orientation(new_orient);
			(void)hass_esphome_publish_orientation(new_orient);
			k_sleep(K_MSEC(500));
			app_settings_lock_for_reboot();
			sys_reboot(SYS_REBOOT_WARM);
		}
	} else {
		LOG_WRN("HASS API: SelectCommand unhandled key=0x%08X state='%s' (len=%u)",
			key, state_str, (unsigned int)len);
	}
}

static void handle_number_command(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	uint32_t key = 0;
	float state_val = 0.0f;

	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		uint32_t fn = tag_wire >> 3;
		uint32_t wt = tag_wire & 0x07U;

		if (fn == 1 && wt == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&key, &payload[off], 4);
			off += 4;
		} else if (fn == 2 && wt == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&state_val, &payload[off], 4);
			off += 4;
		} else {
			if (!pb_skip_field(payload, len, &off, wt)) {
				break;
			}
		}
	}

	if (key == KEY_NUMBER_BRIGHTNESS) {
		if (!(state_val == state_val)) {
			LOG_WRN("HASS API: Ignoring NaN brightness command");
			return;
		}
		float clamped = state_val;
		if (clamped < 5.0f) {
			clamped = 5.0f;
		} else if (clamped > 100.0f) {
			clamped = 100.0f;
		}
		uint8_t pct = (uint8_t)(clamped + 0.5f);
		LOG_INF("HASS API: Brightness number command -> %u%%", (unsigned int)pct);
		int rc = app_settings_save_brightness(pct);
		if (rc != 0) {
			LOG_WRN("HASS API: NVS save brightness rc=%d (updating RAM+UI)", rc);
			g_cfg.brightness_pct = pct;
		}
		ui_update_brightness(pct);
		(void)hass_esphome_publish_brightness(pct);
	} else {
		LOG_WRN("HASS API: NumberCommand unhandled key=0x%08X val=%.2f (len=%u)",
			key, (double)state_val, (unsigned int)len);
	}
}

static void handle_button_command(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	uint32_t key = 0;

	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		uint32_t fn = tag_wire >> 3;
		uint32_t wt = tag_wire & 0x07U;

		if (fn == 1 && wt == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&key, &payload[off], 4);
			off += 4;
		} else {
			if (!pb_skip_field(payload, len, &off, wt)) {
				break;
			}
		}
	}

	if (key == KEY_BTN_FAN_CLEAN) {
		LOG_INF("HASS API: ButtonCommand -> SEN69C Fan Self-Clean");
		ui_trigger_fan_clean();
	} else if (key == KEY_BTN_SHT_HEATER) {
		LOG_INF("HASS API: ButtonCommand -> SEN69C SHT4x Heater Pulse");
		ui_trigger_sht_heater_pulse();
	} else {
		LOG_WRN("HASS API: ButtonCommand unhandled key=0x%08X (len=%u)",
			key, (unsigned int)len);
	}
}

static void handle_switch_command(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	uint32_t key = 0;
	bool state = false;

	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		uint32_t fn = tag_wire >> 3;
		uint32_t wt = tag_wire & 0x07U;

		if (fn == 1 && wt == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&key, &payload[off], 4);
			off += 4;
		} else if (fn == 2 && wt == PB_WIRE_VARINT) {
			uint32_t val = 0;
			if (pb_read_varint(payload, len, &off, &val) == 0) {
				state = (val != 0);
			}
		} else {
			if (!pb_skip_field(payload, len, &off, wt)) {
				break;
			}
		}
	}

	if (key == KEY_SWITCH_ALERTS_EN) {
		LOG_INF("HASS API: Switch command received for alerts_enabled -> %s",
			state ? "ON" : "OFF");
		s_pending_alerts_en = state ? 1 : 0;
		s_pending_alerts_until_ms = k_uptime_get() + 500LL;
		int rc = app_settings_save_alerts_enabled(state);
		if (rc != 0) {
			LOG_WRN("HASS API: NVS save alerts_enabled rc=%d (updating RAM+UI)", rc);
			g_cfg.alerts_enabled = state;
		}
		ui_update_alerts_enabled(state);
		(void)hass_esphome_publish_alerts_enabled(state);
	} else {
		LOG_WRN("HASS API: SwitchCommand unhandled key=0x%08X state=%d (len=%u)",
			key, state ? 1 : 0, (unsigned int)len);
	}
}

int hass_esphome_publish_alerts_enabled(bool enabled)
{
	uint8_t buf[32];
	size_t len = build_alerts_enabled_frame(buf, sizeof(buf), enabled);
	return esphome_broadcast_frame(API_MSG_SWITCH_STATE_RESP, buf, len, true);
}

static size_t build_update_state_frame(uint8_t *buf, size_t cap)
{
	struct ota_status st;
	ota_mgr_get_status(&st);

	struct pb_writer w = { .buf = buf, .cap = cap, .len = 0 };
	pb_put_fixed32(&w, 1, KEY_UPDATE_FIRMWARE);
	pb_put_bool(&w, 2, false); /* missing_state = false */
	pb_put_bool(&w, 3, st.in_progress);
	pb_put_bool(&w, 4, st.in_progress); /* has_progress */
	if (st.in_progress) {
		pb_put_float(&w, 5, (float)st.progress_pct);
	}
	pb_put_str(&w, 6, APP_FW_VERSION_STR);
	pb_put_str(&w, 7, (st.latest_tag[0] != '\0') ? st.latest_tag : APP_FW_VERSION_STR);
	pb_put_str(&w, 8, "Air Monitoring Probe");
	if (st.last_error[0] != '\0') {
		pb_put_str(&w, 9, st.last_error);
	} else if (st.latest_summary[0] != '\0') {
		pb_put_str(&w, 9, st.latest_summary);
	}
	pb_put_str(&w, 10, "https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe");
	return w.len;
}

static int publish_update_state_to(int slot, int expected_fd)
{
	uint8_t buf[256];
	size_t len = build_update_state_frame(buf, sizeof(buf));
	return esphome_send_frame_checked(slot, expected_fd, true,
					  API_MSG_UPDATE_STATE_RESP, buf, len);
}

int hass_esphome_publish_update_state(void)
{
	uint8_t buf[256];
	size_t len = build_update_state_frame(buf, sizeof(buf));
	return esphome_broadcast_frame(API_MSG_UPDATE_STATE_RESP, buf, len, true);
}

static void handle_update_command(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	uint32_t key = 0;
	uint32_t cmd = UPDATE_COMMAND_NONE;

	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		uint32_t fn = tag_wire >> 3;
		uint32_t wt = tag_wire & 0x07U;

		if (fn == 1 && wt == PB_WIRE_32BIT && off + 4 <= len) {
			memcpy(&key, &payload[off], 4);
			off += 4;
		} else if (fn == 2 && wt == PB_WIRE_VARINT) {
			(void)pb_read_varint(payload, len, &off, &cmd);
		} else {
			if (!pb_skip_field(payload, len, &off, wt)) {
				break;
			}
		}
	}

	if (key == KEY_UPDATE_FIRMWARE) {
		if (cmd == UPDATE_COMMAND_CHECK) {
			LOG_INF("HASS API: UpdateCommand CHECK queued");
			ota_mgr_request_ha_check();
		} else if (cmd == UPDATE_COMMAND_UPDATE) {
			LOG_INF("HASS API: UpdateCommand UPDATE queued");
			ota_mgr_request_ha_install();
		} else {
			LOG_WRN("HASS API: UpdateCommand unknown cmd=%u", (unsigned int)cmd);
		}
	} else {
		LOG_WRN("HASS API: UpdateCommand unhandled key=0x%08X", key);
	}
}

static void handle_get_time_response(const uint8_t *payload, size_t len)
{
	size_t off = 0;
	while (off < len) {
		uint32_t tag_wire = 0;
		if (pb_read_varint(payload, len, &off, &tag_wire) < 0) {
			break;
		}
		if ((tag_wire >> 3) == 1 && (tag_wire & 0x07U) == PB_WIRE_32BIT && off + 4 <= len) {
			uint32_t epoch_sec = 0;
			memcpy(&epoch_sec, &payload[off], 4);
			wifi_sntp_set_epoch_from_hass(epoch_sec);
			break;
		}
		break;
	}
}

static void dispatch_esphome_message(int slot, uint32_t msg_type, const uint8_t *payload, size_t len)
{
	uint8_t resp[256];
	struct pb_writer w = { .buf = resp, .cap = sizeof(resp), .len = 0 };

	switch (msg_type) {
	case API_MSG_HELLO_REQ:
		pb_put_uint32(&w, 1, 1); /* api_version_major = 1 */
		pb_put_uint32(&w, 2, 10); /* api_version_minor = 10 (Update entity) */
		pb_put_str(&w, 3, "Zephyr-RTOS-SEN69C-ESPHome");
		pb_put_str(&w, 4, g_device_id);
		(void)esphome_send_frame_to(slot, API_MSG_HELLO_RESP, resp, w.len);
		LOG_INF("Handshake[%d]: Replied HelloResponse (major=1, minor=10, name='%s')",
			slot, g_device_id);
		break;

	case API_MSG_CONNECT_REQ:
		/* invalid_password = false (0) */
		(void)esphome_send_frame_to(slot, API_MSG_CONNECT_RESP, NULL, 0);
		LOG_INF("Handshake[%d]: Home Assistant connected via ESPHome Native API", slot);
		break;

	case API_MSG_DEVICE_INFO_REQ:
		pb_put_bool(&w, 1, g_cfg.esphome_api_password[0] != '\0');
		pb_put_str(&w, 2, g_device_id);
		pb_put_str(&w, 3, g_mac_str);
		pb_put_str(&w, 4, "2026.10.0 (" APP_FW_VERSION_STR ")");
		pb_put_str(&w, 5, __DATE__ " " __TIME__);
		pb_put_str(&w, 6, "ELEGOO-ESP32-2432S028R-SEN69C");
		pb_put_str(&w, 12, "Sensirion / ELEGOO");
		pb_put_str(&w, 13, g_cfg.hass_friendly_name);
		(void)esphome_send_frame_to(slot, API_MSG_DEVICE_INFO_RESP, resp, w.len);
		LOG_INF("Handshake[%d]: Sent DeviceInfoResponse for node '%s'", slot, g_device_id);
		break;

	case API_MSG_LIST_ENTITIES_REQ:
		LOG_INF("Handshake[%d]: Received ListEntitiesRequest -> streaming entity descriptors", slot);
		send_all_entity_definitions(slot);
		break;

	case API_MSG_SUBSCRIBE_STATES_REQ: {
		int sub_fd = -1;
		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		if (s_clients[slot].fd >= 0) {
			s_clients[slot].subscribed = true;
			sub_fd = s_clients[slot].fd;
		}
		k_mutex_unlock(&s_socket_mutex);
		if (sub_fd < 0) {
			break;
		}
		LOG_INF("Client[%d] subscribed to live SEN69C state stream", slot);
		/* Request current wall-clock time from Home Assistant */
		if (esphome_send_frame_checked(slot, sub_fd, true,
					       API_MSG_GET_TIME_REQ, NULL, 0) < 0) {
			break;
		}
		/* Push initial snapshot immediately to this slot (bounded timeout prevents lock) */
		{
			struct sen69c_sample initial_snap = { 0 };
			if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) == 0) {
				initial_snap = g_latest_sample;
				k_mutex_unlock(&g_state_mutex);
			}
			bool pub_alerts = resolve_publish_alerts();
			enum app_power_mode pub_mode = resolve_publish_power_mode();
			if (initial_snap.valid) {
				(void)publish_telemetry_to_slot(slot, sub_fd, &initial_snap,
								pub_alerts, pub_mode);
			} else {
				if (publish_alerts_enabled_to(slot, sub_fd, pub_alerts) < 0) {
					break;
				}
				if (publish_power_mode_to(slot, sub_fd, pub_mode) < 0) {
					break;
				}
				if (publish_orientation_to(slot, sub_fd, g_cfg.orientation) < 0) {
					break;
				}
				if (publish_brightness_to(slot, sub_fd, g_cfg.brightness_pct) < 0) {
					break;
				}
				(void)publish_battery_states_to(slot, sub_fd);
			}
			(void)publish_update_state_to(slot, sub_fd);
		}
		break;
	}

	case API_MSG_SUBSCRIBE_LOGS_REQ:
		LOG_INF("Handshake[%d]: Client subscribed to logs", slot);
		break;

	case API_MSG_SUBSCRIBE_HA_SERVICES_REQ:
	case API_MSG_SUBSCRIBE_HA_STATES_REQ:
		/* Expected standard client subscriptions with no device-side action needed */
		break;

	case API_MSG_PING_REQ:
		(void)esphome_send_frame_to(slot, API_MSG_PING_RESP, NULL, 0);
		break;

	case API_MSG_DISCONNECT_REQ:
		(void)esphome_send_frame_to(slot, API_MSG_DISCONNECT_RESP, NULL, 0);
		close_client_slot(slot);
		break;

	case API_MSG_NUMBER_COMMAND_REQ:
		handle_number_command(payload, len);
		break;

	case API_MSG_SELECT_COMMAND_REQ:
		handle_select_command(payload, len);
		break;

	case API_MSG_SWITCH_COMMAND_REQ:
		handle_switch_command(payload, len);
		break;

	case API_MSG_BUTTON_COMMAND_REQ:
		handle_button_command(payload, len);
		break;

	case API_MSG_UPDATE_COMMAND_REQ:
		handle_update_command(payload, len);
		break;

	case API_MSG_GET_TIME_RESP:
		handle_get_time_response(payload, len);
		break;

	default:
		LOG_WRN("ESPHome API[%d]: Unhandled msg_type=%u (len=%u)",
			slot, (unsigned int)msg_type, (unsigned int)len);
		break;
	}
}

/* ==========================================================================
 * 6. Non-Blocking Multi-Client TCP Server Lifecycle (Port 6053)
 * ========================================================================== */
static int ensure_listen_socket(void)
{
	if (s_listen_fd >= 0) {
		return 0;
	}

	s_listen_fd = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s_listen_fd < 0) {
		return -errno;
	}

	int opt = 1;
	(void)zsock_setsockopt(s_listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	int fl = zsock_fcntl(s_listen_fd, F_GETFL, 0);
	if (fl >= 0) {
		zsock_fcntl(s_listen_fd, F_SETFL, fl | O_NONBLOCK);
	}

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons(g_cfg.esphome_port ? g_cfg.esphome_port : ESPHOME_DEFAULT_PORT),
		.sin_addr.s_addr = htonl(INADDR_ANY),
	};

	if (zsock_bind(s_listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		int err = errno;
		zsock_close(s_listen_fd);
		s_listen_fd = -1;
		return -err;
	}

	if (zsock_listen(s_listen_fd, 2) < 0) {
		int err = errno;
		zsock_close(s_listen_fd);
		s_listen_fd = -1;
		return -err;
	}

	LOG_INF("ESPHome Native API Server listening on TCP port %u (mDNS: %s.local)",
		ntohs(addr.sin_port), g_device_id);
	return 0;
}

void hass_esphome_mark_pending_power_mode(enum app_power_mode mode)
{
	s_pending_power_mode = (int8_t)mode;
	s_pending_power_mode_until_ms = k_uptime_get() + 500LL;
}

void hass_esphome_mark_pending_alerts(bool enabled)
{
	s_pending_alerts_en = enabled ? 1 : 0;
	s_pending_alerts_until_ms = k_uptime_get() + 500LL;
}

void hass_esphome_init(void)
{
	s_listen_fd = -1;
	s_evict_cursor = 0;
	for (int i = 0; i < ESPHOME_MAX_CLIENTS; i++) {
		s_clients[i].fd = -1;
		s_clients[i].subscribed = false;
		s_clients[i].last_advertised_bat_present = -1;
		s_clients[i].rx_len = 0;
	}
	s_pending_power_mode = -1;
	s_pending_power_mode_until_ms = 0;
	s_pending_alerts_en = -1;
	s_pending_alerts_until_ms = 0;

	/* Register unique per-probe DNS-SD records (BE16 ports + RFC 6763 TXT) */
	s_mdns_ext_recs[0] = (struct dns_sd_rec){
		.instance = g_device_id,
		.service = "_esphomelib",
		.proto = "_tcp",
		.domain = "local",
		.text = s_esphome_txt,
		.text_size = sizeof(s_esphome_txt) - 1,
		.port = &s_esphome_port_be,
	};
	s_mdns_ext_recs[1] = (struct dns_sd_rec){
		.instance = g_device_id,
		.service = "_http",
		.proto = "_tcp",
		.domain = "local",
		.text = s_http_txt,
		.text_size = sizeof(s_http_txt) - 1,
		.port = &s_http_port_be,
	};
	int mdns_rc = mdns_responder_set_ext_records(s_mdns_ext_recs,
						     ARRAY_SIZE(s_mdns_ext_recs));
	if (mdns_rc != 0) {
		LOG_WRN("mDNS ext record register failed (rc=%d)", mdns_rc);
	}
}

void hass_esphome_process(void)
{
	if (!g_cfg.hass_enabled || g_cfg.power_mode == POWER_MODE_OFF ||
	    !wifi_sntp_is_connected()) {
		close_all_clients();
		for (int i = 0; i < ESPHOME_MAX_CLIENTS; i++) {
			s_clients[i].rx_len = 0;
		}
		if (s_listen_fd >= 0) {
			zsock_close(s_listen_fd);
			s_listen_fd = -1;
		}
		return;
	}

	if (ensure_listen_socket() < 0) {
		return;
	}

	/* 1. Non-blocking accept check (supports up to ESPHOME_MAX_CLIENTS concurrent sessions) */
	struct sockaddr_in cli_addr;
	socklen_t cli_len = sizeof(cli_addr);
	int new_fd = zsock_accept(s_listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
	if (new_fd >= 0) {
		int cfl = zsock_fcntl(new_fd, F_GETFL, 0);
		if (cfl >= 0) {
			zsock_fcntl(new_fd, F_SETFL, cfl | O_NONBLOCK);
		}
		int target = -1;
		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		for (int i = 0; i < ESPHOME_MAX_CLIENTS; i++) {
			if (s_clients[i].fd < 0) {
				target = i;
				break;
			}
		}
		if (target < 0) {
			target = (int)s_evict_cursor;
			s_evict_cursor = (uint8_t)((s_evict_cursor + 1U) % ESPHOME_MAX_CLIENTS);
			close_client_slot_locked(target);
		}
		s_clients[target].fd = new_fd;
		s_clients[target].subscribed = false;
		s_clients[target].last_advertised_bat_present = -1;
		if (!s_has_client_ip || target == 0) {
			s_hass_client_ip = cli_addr.sin_addr;
			s_has_client_ip = true;
		}
		k_mutex_unlock(&s_socket_mutex);
		s_clients[target].rx_len = 0;
		LOG_INF("Accepted ESPHome Native API client connection (slot=%d, fd=%d)",
			target, new_fd);
	} else if (errno != EAGAIN && errno != EWOULDBLOCK) {
		LOG_WRN("zsock_accept error (errno=%d), resetting listening socket", errno);
		if (s_listen_fd >= 0) {
			zsock_close(s_listen_fd);
			s_listen_fd = -1;
		}
	}

	/* 2. Detect battery hot-insert / hot-remove and refresh connected HASS clients */
	for (int slot = 0; slot < ESPHOME_MAX_CLIENTS; slot++) {
		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		bool check_bat = (s_clients[slot].fd >= 0 &&
				  s_clients[slot].subscribed &&
				  s_clients[slot].last_advertised_bat_present >= 0);
		int8_t prev_bat = s_clients[slot].last_advertised_bat_present;
		k_mutex_unlock(&s_socket_mutex);

		if (check_bat) {
			int cur_bat_present = battery_mgr_is_present() ? 1 : 0;
			if (cur_bat_present != prev_bat) {
				LOG_INF("ESPHome API[%d]: Battery presence changed (%d -> %d); refreshing entities",
					slot, prev_bat, cur_bat_present);
				if (cur_bat_present == 0) {
					send_sensor_state_missing_to(slot, KEY_SENSOR_BATTERY);
					send_sensor_state_missing_to(slot, KEY_SENSOR_BATTERY_VOLTAGE);
					k_msleep(30);
				}
				(void)esphome_send_frame_to(slot, API_MSG_DISCONNECT_REQ, NULL, 0);
				k_msleep(30);
				close_client_slot(slot);
				s_clients[slot].rx_len = 0;
			}
		}
	}

	/* 3. Process incoming Protobuf frames from all connected clients */
	for (int slot = 0; slot < ESPHOME_MAX_CLIENTS; slot++) {
		int fd = -1;
		ssize_t r = 0;
		int rx_err = 0;
		bool rx_full = false;

		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		fd = s_clients[slot].fd;
		if (fd >= 0) {
			if (s_clients[slot].rx_len >= sizeof(s_clients[slot].rx_buf)) {
				rx_full = true;
			} else {
				r = zsock_recv(fd,
					       &s_clients[slot].rx_buf[s_clients[slot].rx_len],
					       sizeof(s_clients[slot].rx_buf) - s_clients[slot].rx_len,
					       0);
				if (r < 0) {
					rx_err = errno;
				}
			}
		}
		k_mutex_unlock(&s_socket_mutex);

		if (fd < 0) {
			s_clients[slot].rx_len = 0;
			continue;
		}
		if (rx_full) {
			LOG_WRN("ESPHome[%d] RX buffer full (%u B) -> resetting slot",
				slot, (unsigned)s_clients[slot].rx_len);
			close_client_slot(slot);
			s_clients[slot].rx_len = 0;
			continue;
		}
		if (r < 0) {
			if (rx_err != EAGAIN && rx_err != EWOULDBLOCK) {
				LOG_INF("ESPHome[%d] client read error (errno=%d)", slot, rx_err);
				close_client_slot(slot);
				s_clients[slot].rx_len = 0;
			}
			continue;
		}
		if (r == 0) {
			LOG_INF("ESPHome[%d] client disconnected gracefully", slot);
			close_client_slot(slot);
			s_clients[slot].rx_len = 0;
			continue;
		}
		s_clients[slot].rx_len += (size_t)r;

		size_t parse_pos = 0;
		bool slot_aborted = false;
		while (parse_pos < s_clients[slot].rx_len) {
			if (s_clients[slot].rx_buf[parse_pos] != 0x00) {
				LOG_WRN("ESPHome[%d] unexpected preamble 0x%02X at pos %u",
					slot, s_clients[slot].rx_buf[parse_pos], (unsigned)parse_pos);
				close_client_slot(slot);
				s_clients[slot].rx_len = 0;
				slot_aborted = true;
				break;
			}

			size_t cur = parse_pos + 1;
			uint32_t msg_len = 0;
			uint32_t msg_type = 0;

			if (pb_read_varint(s_clients[slot].rx_buf, s_clients[slot].rx_len, &cur, &msg_len) < 0 ||
			    pb_read_varint(s_clients[slot].rx_buf, s_clients[slot].rx_len, &cur, &msg_type) < 0) {
				/* Wait for more bytes */
				break;
			}

			if (cur + msg_len > s_clients[slot].rx_len) {
				/* Incomplete frame payload -> wait for next recv */
				break;
			}

			k_mutex_lock(&s_socket_mutex, K_FOREVER);
			bool still_same_client = (s_clients[slot].fd == fd);
			k_mutex_unlock(&s_socket_mutex);
			if (!still_same_client) {
				s_clients[slot].rx_len = 0;
				slot_aborted = true;
				break;
			}

			dispatch_esphome_message(slot, msg_type, &s_clients[slot].rx_buf[cur], msg_len);

			k_mutex_lock(&s_socket_mutex, K_FOREVER);
			still_same_client = (s_clients[slot].fd == fd);
			k_mutex_unlock(&s_socket_mutex);
			if (!still_same_client) {
				s_clients[slot].rx_len = 0;
				slot_aborted = true;
				break;
			}
			parse_pos = cur + msg_len;
		}
		if (slot_aborted) {
			continue;
		}

		k_mutex_lock(&s_socket_mutex, K_FOREVER);
		bool still_open = (s_clients[slot].fd == fd);
		k_mutex_unlock(&s_socket_mutex);
		if (!still_open) {
			s_clients[slot].rx_len = 0;
			continue;
		}
		if (parse_pos > 0) {
			if (parse_pos < s_clients[slot].rx_len) {
				memmove(s_clients[slot].rx_buf,
					&s_clients[slot].rx_buf[parse_pos],
					s_clients[slot].rx_len - parse_pos);
			}
			s_clients[slot].rx_len -= parse_pos;
		}
	}
}

bool hass_esphome_is_connected(void)
{
	bool any = false;
	k_mutex_lock(&s_socket_mutex, K_FOREVER);
	for (int i = 0; i < ESPHOME_MAX_CLIENTS; i++) {
		if (s_clients[i].fd >= 0 && s_clients[i].subscribed) {
			any = true;
			break;
		}
	}
	k_mutex_unlock(&s_socket_mutex);
	return any;
}

bool hass_esphome_get_client_ip(struct in_addr *out_ip)
{
	if (s_has_client_ip && out_ip) {
		*out_ip = s_hass_client_ip;
		return true;
	}
	return false;
}

