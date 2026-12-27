/*
 * Lightweight HTTP CSV Log Offloader Implementation
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#include "sd_http_server.h"
#include "app_config.h"
#include "battery_mgr.h"
#include "dashboard_html.h"
#include "hass_esphome_api.h"
#include "nvs_settings.h"
#include "ota_mgr.h"
#include "sd_logger.h"
#include "sen69c_driver.h"
#include "ui_four_screens.h"
#include "wifi_sntp_mgr.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/posix/fcntl.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(sd_http, LOG_LEVEL_INF);

static int s_http_listen_fd = -1;
static int s_dash_fd = -1;
static size_t s_dash_off = 0;
static int64_t s_dash_deadline_ms = 0;

bool sd_http_server_has_active_stream(void) { return s_dash_fd >= 0; }

static void close_dashboard_stream(void) {
  if (s_dash_fd >= 0) {
    zsock_close(s_dash_fd);
    s_dash_fd = -1;
    s_dash_off = 0;
    s_dash_deadline_ms = 0;
  }
}

extern struct k_mutex g_state_mutex;
extern struct sen69c_sample g_latest_sample;

static bool is_safe_csv_name(const char *name) {
  size_t len = strlen(name);
  if (len < 5 || len > 32) {
    return false;
  }
  if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL ||
      strstr(name, "..") != NULL) {
    return false;
  }
  const char *ext = &name[len - 4];
  bool is_csv =
      (ext[0] == '.' && (ext[1] == 'c' || ext[1] == 'C') &&
       (ext[2] == 's' || ext[2] == 'S') && (ext[3] == 'v' || ext[3] == 'V'));
  bool is_syn =
      (ext[0] == '.' && (ext[1] == 's' || ext[1] == 'S') &&
       (ext[2] == 'y' || ext[2] == 'Y') && (ext[3] == 'n' || ext[3] == 'N'));
  return (is_csv || is_syn);
}

void sd_http_server_init(void) {
  s_http_listen_fd = -1;
  s_dash_fd = -1;
  s_dash_off = 0;
  s_dash_deadline_ms = 0;
}

static int ensure_http_listen_socket(void) {
  if (s_http_listen_fd >= 0) {
    return 0;
  }

  int fd = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd < 0) {
    LOG_ERR("HTTP server socket create failed (errno=%d)", errno);
    return -errno;
  }

  int opt = 1;
  (void)zsock_setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  int fl = zsock_fcntl(fd, F_GETFL, 0);
  if (fl >= 0) {
    zsock_fcntl(fd, F_SETFL, fl | O_NONBLOCK);
  }

  struct sockaddr_in addr = {
      .sin_family = AF_INET,
      .sin_port = htons(80),
      .sin_addr.s_addr = htonl(INADDR_ANY),
  };

  if (zsock_bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    LOG_ERR("HTTP server bind port 80 failed (errno=%d)", errno);
    zsock_close(fd);
    return -errno;
  }

  if (zsock_listen(fd, 3) < 0) {
    LOG_ERR("HTTP server listen failed (errno=%d)", errno);
    zsock_close(fd);
    return -errno;
  }

  s_http_listen_fd = fd;
  LOG_INF("HTTP Web Server ready on port 80: http://%s/logs",
          wifi_sntp_get_ip_str());
  return 0;
}

static int http_send_all(int fd, const void *buf, size_t len) {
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

static void send_http_404(int cli_fd) {
  const char *resp =
      "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nContent-Length: "
      "9\r\nConnection: close\r\n\r\nNot Found";
  (void)http_send_all(cli_fd, resp, strlen(resp));
}

static void serve_html_dashboard(int cli_fd) {
  static const char html_top[] =
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: text/html; charset=utf-8\r\n"
      "Connection: close\r\n\r\n"
      "<!DOCTYPE html><html><head><title>Air Quality Probe Logs</title>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<style>body{background:#0F172A;color:#F8FAFC;font-family:-apple-system,"
      "BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;padding:20px;margin:0}"
      "h1{color:#38BDF8;margin-bottom:4px}p{color:#94A3B8;margin-top:0}"
      "table{width:100%;max-width:680px;border-collapse:collapse;margin-top:"
      "16px;background:#1E293B;border-radius:8px;overflow:hidden}"
      "th,td{padding:12px;text-align:left;border-bottom:1px solid #334155}"
      "th{background:#0284C7;color:#fff}"
      ".btn{display:inline-block;background:#16A34A;color:#fff;padding:6px "
      "12px;border-radius:4px;text-decoration:none;font-weight:bold}"
      ".btn:hover{background:#15803D}"
      "</style></head><body>"
      "<h1>Air Quality Probe Logs</h1>";

  (void)http_send_all(cli_fd, html_top, sizeof(html_top) - 1);

  char info_hdr[320];
  const char *cur_orient =
      (g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_LEFT)
          ? "Landscape Left (90)"
          : ((g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_RIGHT)
                 ? "Landscape Right (270)"
                 : "Vertical (Portrait)");
  snprintf(info_hdr, sizeof(info_hdr),
           "<p>Device ID: <b>%s</b> | Free SD Space: <b>%u MB</b></p>"
           "<p style='margin:12px 0 16px 0;background:#1E293B;padding:10px "
           "14px;border-radius:6px;max-width:680px'>"
           "<b>Orientation:</b> %s &nbsp;&bull;&nbsp; ",
           g_device_id, (unsigned int)sd_logger_get_free_space_mb(),
           cur_orient);
  (void)http_send_all(cli_fd, info_hdr, strlen(info_hdr));
  static const char orient_btns[] =
      "<a href='/api/set_orientation?mode=left' class='btn' "
      "style='background:#0284C7;font-size:0.85em;padding:4px 8px'>Left</a> "
      "<a href='/api/set_orientation?mode=portrait' class='btn' "
      "style='background:#0284C7;font-size:0.85em;padding:4px "
      "8px'>Vertical</a> "
      "<a href='/api/set_orientation?mode=right' class='btn' "
      "style='background:#0284C7;font-size:0.85em;padding:4px "
      "8px'>Right</a> &nbsp;&bull;&nbsp; "
      "<a href='/' class='btn' "
      "style='background:#0284C7;font-size:0.85em;padding:4px 8px'>"
      "&larr; Live Dashboard</a> &nbsp;&bull;&nbsp; "
      "<a href='/update' class='btn' "
      "style='background:#7C3AED;font-size:0.85em;padding:4px 8px'>"
      "Firmware Update (" APP_FW_VERSION_STR ")</a></p>"
      "<table><tr><th>Filename</th><th>Size</th><th>Action</th></tr>";
  (void)http_send_all(cli_fd, orient_btns, sizeof(orient_btns) - 1);

  char seen_names[16][16];
  int seen_count = 0;
  int files_found = 0;
  static const char *const search_dirs[] = {"/SD:/LOGS", "/SD:"};

  for (size_t d = 0; d < ARRAY_SIZE(search_dirs); d++) {
    struct fs_dir_t dir;
    fs_dir_t_init(&dir);
    sen69c_spi3_bus_lock();
    if (fs_opendir(&dir, search_dirs[d]) != 0) {
      sen69c_spi3_bus_unlock();
      continue;
    }

    struct fs_dirent entry;
    while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
      if (entry.type != FS_DIR_ENTRY_DIR && is_safe_csv_name(entry.name)) {
        /* Deduplicate across directories */
        bool duplicate = false;
        for (int i = 0; i < seen_count; i++) {
          if (strcasecmp(seen_names[i], entry.name) == 0) {
            duplicate = true;
            break;
          }
        }
        if (duplicate) {
          continue;
        }
        if (seen_count < 16) {
          strncpy(seen_names[seen_count], entry.name,
                  sizeof(seen_names[0]) - 1);
          seen_names[seen_count][sizeof(seen_names[0]) - 1] = '\0';
          seen_count++;
        }

        files_found++;
        char row[256];
        uint32_t size_kb = (uint32_t)((entry.size + 1023) / 1024);
        snprintf(
            row, sizeof(row),
            "<tr><td><b>%s</b></td><td>%u KB</td>"
            "<td><a class='btn' href='/download/%s'>Download CSV</a></td></tr>",
            entry.name, (unsigned int)size_kb, entry.name);
        sen69c_spi3_bus_unlock();
        (void)http_send_all(cli_fd, row, strlen(row));
        sen69c_spi3_bus_lock();
      }
    }
    fs_closedir(&dir);
    sen69c_spi3_bus_unlock();
  }

  if (files_found == 0) {
    const char *no_files =
        "<tr><td colspan='3' style='text-align:center;color:#94A3B8'>No log "
        "files on MicroSD card yet.</td></tr>";
    (void)http_send_all(cli_fd, no_files, strlen(no_files));
  }

  const char *footer = "</table></body></html>";
  (void)http_send_all(cli_fd, footer, strlen(footer));
}

static void drain_rx_nonblock(int fd) {
  char tmp[128];
  for (int i = 0; i < 32; i++) {
    ssize_t n = zsock_recv(fd, tmp, sizeof(tmp), ZSOCK_MSG_DONTWAIT);
    if (n <= 0) {
      break;
    }
  }
}

static void send_json_response(int cli_fd, const char *status, const char *json) {
  char hdr[384];
  size_t jlen = strlen(json);
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 %s\r\n"
           "Content-Type: application/json\r\n"
           "Access-Control-Allow-Origin: *\r\n"
           "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
           "Access-Control-Allow-Headers: Content-Type\r\n"
           "Access-Control-Allow-Private-Network: true\r\n"
           "Cache-Control: no-store\r\n"
           "Content-Length: %u\r\n"
           "Connection: close\r\n\r\n",
           status, (unsigned int)jlen);
  (void)http_send_all(cli_fd, hdr, strlen(hdr));
  (void)http_send_all(cli_fd, json, jlen);
}

static void send_cors_preflight(int cli_fd) {
  static const char resp[] =
      "HTTP/1.1 204 No Content\r\n"
      "Access-Control-Allow-Origin: *\r\n"
      "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
      "Access-Control-Allow-Headers: Content-Type\r\n"
      "Access-Control-Allow-Private-Network: true\r\n"
      "Access-Control-Max-Age: 600\r\n"
      "Content-Length: 0\r\n"
      "Connection: close\r\n\r\n";
  (void)http_send_all(cli_fd, resp, sizeof(resp) - 1);
}

static bool is_route_match(const char *req, const char *method, const char *path) {
  size_t mlen = strlen(method);
  if (strncmp(req, method, mlen) != 0 || req[mlen] != ' ') {
    return false;
  }
  const char *p = req + mlen + 1;
  size_t plen = strlen(path);
  return (strncmp(p, path, plen) == 0 && (p[plen] == ' ' || p[plen] == '?'));
}

static double safe_f(float v) {
  return isfinite(v) ? (double)v : 0.0;
}

static int pm25_to_epa_aqi(float pm25) {
  static const struct {
    float cl, ch;
    int il, ih;
  } bps[] = {
      {0.0f, 9.0f, 0, 50},       {9.1f, 35.4f, 51, 100},
      {35.5f, 55.4f, 101, 150},  {55.5f, 125.4f, 151, 200},
      {125.5f, 225.4f, 201, 300},{225.5f, 500.0f, 301, 500},
  };
  if (!isfinite(pm25) || pm25 < 0.0f) {
    return 0;
  }
  float v = floorf(pm25 * 10.0f + 0.5f) / 10.0f;
  for (size_t i = 0; i < ARRAY_SIZE(bps); i++) {
    if (v <= bps[i].ch) {
      float frac = (v - bps[i].cl) / (bps[i].ch - bps[i].cl);
      if (frac < 0.0f) {
        frac = 0.0f;
      }
      return bps[i].il + (int)(frac * (float)(bps[i].ih - bps[i].il) + 0.5f);
    }
  }
  return 500;
}

static void pump_dashboard_stream(void) {
  if (s_dash_fd < 0) {
    return;
  }
  drain_rx_nonblock(s_dash_fd);
  for (int iter = 0; iter < 2 && s_dash_fd >= 0; iter++) {
    if (s_dash_off >= k_dashboard_html_gz_len) {
      close_dashboard_stream();
      return;
    }
    size_t chunk = k_dashboard_html_gz_len - s_dash_off;
    if (chunk > 1024) {
      chunk = 1024;
    }
    ssize_t s = zsock_send(s_dash_fd, k_dashboard_html_gz + s_dash_off, chunk,
                           ZSOCK_MSG_DONTWAIT);
    if (s > 0) {
      s_dash_off += (size_t)s;
      if (s_dash_off >= k_dashboard_html_gz_len) {
        close_dashboard_stream();
        return;
      }
    } else if (s < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    } else {
      close_dashboard_stream();
      return;
    }
  }
  if (s_dash_fd >= 0 && k_uptime_get() >= s_dash_deadline_ms) {
    close_dashboard_stream();
  }
}

static bool start_tablet_dashboard(int cli_fd) {
  if (s_dash_fd >= 0) {
    pump_dashboard_stream();
  }
  if (s_dash_fd >= 0) {
    static const char busy[] =
        "HTTP/1.1 503 Service Unavailable\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Retry-After: 1\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n"
        "<!DOCTYPE html><html><head><meta http-equiv='refresh' content='1'>"
        "<body style='background:#0B1120;color:#94A3B8;font-family:sans-serif;"
        "padding:24px'>Loading Air Monitor...</body></html>";
    (void)http_send_all(cli_fd, busy, sizeof(busy) - 1);
    return false;
  }

  char hdr[256];
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 200 OK\r\n"
           "Content-Type: text/html; charset=utf-8\r\n"
           "Content-Encoding: gzip\r\n"
           "Cache-Control: no-store\r\n"
           "Content-Length: %u\r\n"
           "Connection: close\r\n\r\n",
           (unsigned int)k_dashboard_html_gz_len);
  if (http_send_all(cli_fd, hdr, strlen(hdr)) < 0) {
    return false;
  }

  int fl = zsock_fcntl(cli_fd, F_GETFL, 0);
  if (fl >= 0) {
    (void)zsock_fcntl(cli_fd, F_SETFL, fl | O_NONBLOCK);
  }
  s_dash_fd = cli_fd;
  s_dash_off = 0;
  s_dash_deadline_ms = k_uptime_get() + 8000;
  pump_dashboard_stream();
  return true;
}

static void serve_favicon_204(int cli_fd) {
  static const char resp[] =
      "HTTP/1.1 204 No Content\r\n"
      "Cache-Control: public, max-age=86400\r\n"
      "Content-Length: 0\r\n"
      "Connection: close\r\n\r\n";
  (void)http_send_all(cli_fd, resp, sizeof(resp) - 1);
}

static void serve_pwa_manifest(int cli_fd) {
  static const char body[] =
      "{\"name\":\"Servus Bots Air Monitor\",\"short_name\":\"Air Monitor\","
      "\"start_url\":\"/\",\"display\":\"standalone\","
      "\"background_color\":\"#0B1120\",\"theme_color\":\"#0B1120\"}";
  char hdr[256];
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 200 OK\r\n"
           "Content-Type: application/manifest+json\r\n"
           "Access-Control-Allow-Origin: *\r\n"
           "Cache-Control: no-store\r\n"
           "Content-Length: %u\r\n"
           "Connection: close\r\n\r\n",
           (unsigned int)(sizeof(body) - 1));
  (void)http_send_all(cli_fd, hdr, strlen(hdr));
  (void)http_send_all(cli_fd, body, sizeof(body) - 1);
}

static void serve_live_json(int cli_fd) {
  struct sen69c_sample sample = {0};
  uint8_t brightness = 80;
  uint8_t pwr_mode = POWER_MODE_ON;
  uint8_t orient = APP_ORIENTATION_PORTRAIT;
  bool alerts_en = true;
  bool use_f = true;

  if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
    sample = g_latest_sample;
    brightness = g_cfg.brightness_pct;
    pwr_mode = (uint8_t)g_cfg.power_mode;
    orient = g_cfg.orientation;
    alerts_en = g_cfg.alerts_enabled;
    use_f = g_cfg.use_fahrenheit;
    k_mutex_unlock(&g_state_mutex);
  } else {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Sensor state busy\"}");
    return;
  }

  struct ui_alert_snapshot alert = {0};
  ui_get_alert_snapshot(&alert);

  struct battery_status bst = {0};
  battery_mgr_get_status(&bst);

  char *json = k_malloc(768);
  if (!json) {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Out of memory\"}");
    return;
  }

  const char *status_txt =
      (sample.status_text && sample.status_text[0] != '\0')
          ? sample.status_text
          : (sample.valid ? "Good" : "Warming up");
  int aqi = sample.valid ? pm25_to_epa_aqi(sample.values[SENSOR_PM2_5]) : 0;
  double bat_v = bst.present ? ((double)bst.voltage_mv / 1000.0) : 0.0;
  uint32_t uptime_s = (uint32_t)(k_uptime_get() / 1000LL);

  int n = snprintf(
      json, 768,
      "{\"device_id\":\"%s\",\"fw_version\":\"%s\",\"uptime_s\":%u,"
      "\"rssi\":%d,\"bat_present\":%s,\"bat_pct\":%u,\"bat_v\":%.2f,\"lowbat_cap\":%s,"
      "\"brightness\":%u,\"power_mode\":%u,\"orientation\":%u,"
      "\"alerts_enabled\":%s,\"temp_unit\":\"%c\","
      "\"threat\":%u,\"alert_silenced\":%s,\"silence_rem_s\":%u,"
      "\"culprit\":\"%s\",\"culprit_val\":%.1f,\"culprit_limit\":%.1f,"
      "\"status_text\":\"%s\",\"aqi\":%d,"
      "\"purifier_pct\":%u,\"vent_pct\":%u,\"valid\":%s,"
      "\"sensors\":{\"co2\":%.0f,\"pm1\":%.1f,\"pm25\":%.1f,\"pm4\":%.1f,"
      "\"pm10\":%.1f,\"hcho\":%.1f,\"voc\":%.0f,\"nox\":%.0f,"
      "\"temp\":%.1f,\"hum\":%.0f}}",
      g_device_id, APP_FW_VERSION_STR, (unsigned int)uptime_s,
      wifi_sntp_get_rssi(), bst.present ? "true" : "false",
      (unsigned int)bst.percent, bat_v,
      (bst.present && bst.stage >= BAT_STAGE_LOW) ? "true" : "false",
      (unsigned int)brightness,
      (unsigned int)pwr_mode, (unsigned int)orient,
      alerts_en ? "true" : "false", use_f ? 'F' : 'C',
      (unsigned int)alert.threat, alert.alert_silenced ? "true" : "false",
      (unsigned int)alert.silence_rem_s, alert.culprit,
      safe_f(alert.culprit_val), safe_f(alert.culprit_limit), status_txt, aqi,
      (unsigned int)sample.purifier_speed_pct,
      (unsigned int)sample.ventilation_speed_pct,
      sample.valid ? "true" : "false", safe_f(sample.values[SENSOR_CO2]),
      safe_f(sample.values[SENSOR_PM1_0]), safe_f(sample.values[SENSOR_PM2_5]),
      safe_f(sample.values[SENSOR_PM4_0]), safe_f(sample.values[SENSOR_PM10_0]),
      safe_f(sample.values[SENSOR_HCHO]), safe_f(sample.values[SENSOR_VOC_IDX]),
      safe_f(sample.values[SENSOR_NOX_IDX]), safe_f(sample.values[SENSOR_TEMP]),
      safe_f(sample.values[SENSOR_HUMIDITY]));

  if (n < 0 || n >= 768) {
    k_free(json);
    send_json_response(cli_fd, "500 Internal Server Error",
                       "{\"ok\":false,\"error\":\"JSON overflow\"}");
    return;
  }

  send_json_response(cli_fd, "200 OK", json);
  k_free(json);
}

static void serve_logs_json(int cli_fd) {
  char *json = k_malloc(768);
  if (!json) {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Out of memory\"}");
    return;
  }

  char seen_names[16][16];
  int seen_count = 0;
  size_t pos = 0;
  json[pos++] = '[';
  bool first = true;
  static const char *const search_dirs[] = {"/SD:/LOGS", "/SD:"};

  for (size_t d = 0; d < ARRAY_SIZE(search_dirs); d++) {
    struct fs_dir_t dir;
    fs_dir_t_init(&dir);
    sen69c_spi3_bus_lock();
    if (fs_opendir(&dir, search_dirs[d]) != 0) {
      sen69c_spi3_bus_unlock();
      continue;
    }

    struct fs_dirent entry;
    while (fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
      bool add = false;
      char safe_name[16] = {0};
      uint32_t fsize = 0;
      if (entry.type != FS_DIR_ENTRY_DIR && is_safe_csv_name(entry.name)) {
        bool dup = false;
        for (int i = 0; i < seen_count; i++) {
          if (strcasecmp(seen_names[i], entry.name) == 0) {
            dup = true;
            break;
          }
        }
        if (!dup && seen_count < 16) {
          strncpy(seen_names[seen_count], entry.name,
                  sizeof(seen_names[0]) - 1);
          seen_names[seen_count][sizeof(seen_names[0]) - 1] = '\0';
          strncpy(safe_name, seen_names[seen_count], sizeof(safe_name) - 1);
          fsize = (uint32_t)entry.size;
          seen_count++;
          add = true;
        }
      }
      sen69c_spi3_bus_unlock();

      if (add && pos < 700) {
        int wrote = snprintf(json + pos, 768 - pos,
                             "%s{\"name\":\"%s\",\"size\":%u}",
                             first ? "" : ",", safe_name, (unsigned int)fsize);
        if (wrote > 0 && (size_t)wrote < (768 - pos - 2)) {
          pos += (size_t)wrote;
          first = false;
        }
      }
      sen69c_spi3_bus_lock();
    }
    fs_closedir(&dir);
    sen69c_spi3_bus_unlock();
  }

  if (pos < 766) {
    json[pos++] = ']';
    json[pos] = '\0';
  } else {
    strcpy(json, "[]");
  }

  send_json_response(cli_fd, "200 OK", json);
  k_free(json);
}

static bool is_json_delim(char c) {
  return (c == '\0' || c == ',' || c == '}' || isspace((unsigned char)c));
}

static const char *json_find_key_val(const char *json, const char *key) {
  char pat[36];
  int plen = snprintf(pat, sizeof(pat), "\"%s\"", key);
  if (plen <= 0 || plen >= (int)sizeof(pat)) {
    return NULL;
  }
  const char *p = json;
  bool in_str = false;
  int depth = 0;
  while (*p) {
    if (*p == '\\' && in_str) {
      p++;
      if (*p) {
        p++;
      }
      continue;
    }
    if (*p == '"') {
      if (!in_str && depth == 1 && strncmp(p, pat, (size_t)plen) == 0) {
        const char *v = p + plen;
        while (*v && isspace((unsigned char)*v)) {
          v++;
        }
        if (*v == ':') {
          v++;
          while (*v && isspace((unsigned char)*v)) {
            v++;
          }
          return v;
        }
      }
      in_str = !in_str;
      p++;
      continue;
    }
    if (!in_str) {
      if (*p == '{') {
        depth++;
      } else if (*p == '}') {
        depth--;
      }
    }
    p++;
  }
  return NULL;
}

static bool json_parse_int(const char *json, const char *key, int *out,
                           bool *present) {
  const char *v = json_find_key_val(json, key);
  if (!v) {
    *present = false;
    return true;
  }
  *present = true;
  if (!isdigit((unsigned char)*v) && *v != '-') {
    return false;
  }
  errno = 0;
  char *end = NULL;
  long parsed = strtol(v, &end, 10);
  if (end == v || errno == ERANGE || !is_json_delim(*end)) {
    return false;
  }
  *out = (int)parsed;
  return true;
}

static bool json_parse_bool(const char *json, const char *key, bool *out,
                            bool *present) {
  const char *v = json_find_key_val(json, key);
  if (!v) {
    *present = false;
    return true;
  }
  *present = true;
  if (strncmp(v, "true", 4) == 0 && is_json_delim(v[4])) {
    *out = true;
    return true;
  }
  if (strncmp(v, "false", 5) == 0 && is_json_delim(v[5])) {
    *out = false;
    return true;
  }
  return false;
}

static bool json_parse_str(const char *json, const char *key, char *out,
                           size_t cap, bool *present) {
  const char *v = json_find_key_val(json, key);
  if (!v) {
    *present = false;
    return true;
  }
  *present = true;
  if (*v != '"' || cap < 2) {
    return false;
  }
  v++;
  size_t i = 0;
  while (*v && *v != '"') {
    if (*v == '\\') {
      return false; /* Disallow escape sequences in control tokens */
    }
    if (i + 1 >= cap) {
      out[0] = '\0';
      return false;
    }
    out[i++] = *v++;
  }
  if (*v != '"' || !is_json_delim(v[1])) {
    out[0] = '\0';
    return false;
  }
  out[i] = '\0';
  return true;
}

static bool extract_http_header(const char *hdrs, const char *name,
                                char *out, size_t cap);

static void handle_control_post(int cli_fd, const char *initial,
                                size_t initial_len) {
  if (ota_mgr_is_active()) {
    send_json_response(cli_fd, "409 Conflict",
                       "{\"ok\":false,\"error\":\"OTA update in progress\"}");
    return;
  }

  const size_t BUF_CAP = 1536;
  char *buf = k_malloc(BUF_CAP);
  if (!buf) {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Out of memory\"}");
    return;
  }

  size_t total_read = (initial_len > BUF_CAP - 1) ? (BUF_CAP - 1) : initial_len;
  memcpy(buf, initial, total_read);
  buf[total_read] = '\0';

  char *hdr_end = strstr(buf, "\r\n\r\n");
  while (!hdr_end && total_read < BUF_CAP - 1) {
    ssize_t r = zsock_recv(cli_fd, buf + total_read, (BUF_CAP - 1) - total_read, 0);
    if (r <= 0) {
      break;
    }
    total_read += (size_t)r;
    buf[total_read] = '\0';
    hdr_end = strstr(buf, "\r\n\r\n");
  }
  if (!hdr_end) {
    k_free(buf);
    send_json_response(cli_fd, "431 Request Header Fields Too Large",
                       "{\"ok\":false,\"error\":\"Incomplete or oversized headers\"}");
    return;
  }

  char cl_str[24] = "";
  size_t content_len = 0;
  if (extract_http_header(buf, "Content-Length", cl_str, sizeof(cl_str))) {
    char *end = NULL;
    errno = 0;
    unsigned long parsed = strtoul(cl_str, &end, 10);
    if (end == cl_str || *end != '\0' || errno == ERANGE || parsed > 512UL) {
      k_free(buf);
      send_json_response(cli_fd, "413 Payload Too Large",
                         "{\"ok\":false,\"error\":\"Body too large\"}");
      return;
    }
    content_len = (size_t)parsed;
  } else {
    k_free(buf);
    send_json_response(cli_fd, "411 Length Required",
                       "{\"ok\":false,\"error\":\"Missing Content-Length\"}");
    return;
  }

  size_t body_off = (size_t)((hdr_end + 4) - buf);
  if (body_off + content_len > BUF_CAP - 1) {
    k_free(buf);
    send_json_response(cli_fd, "431 Request Header Fields Too Large",
                       "{\"ok\":false,\"error\":\"Headers plus body too large\"}");
    return;
  }
  while ((total_read - body_off) < content_len) {
    size_t want = content_len - (total_read - body_off);
    ssize_t r = zsock_recv(cli_fd, buf + total_read, want, 0);
    if (r <= 0) {
      break;
    }
    total_read += (size_t)r;
    buf[total_read] = '\0';
  }
  if ((total_read - body_off) < content_len) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Incomplete JSON body\"}");
    return;
  }

  buf[body_off + content_len] = '\0';
  const char *body = buf + body_off;
  while (*body && isspace((unsigned char)*body)) {
    body++;
  }
  size_t blen = strlen(body);
  while (blen > 0 && isspace((unsigned char)body[blen - 1])) {
    blen--;
  }
  if (blen < 2 || body[0] != '{' || body[blen - 1] != '}') {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Invalid JSON\"}");
    return;
  }

  /* Phase 1: Parse & validate ALL fields into locals before applying ANY side effect */
  bool has_brt = false, has_alerts = false, has_pm = false;
  bool has_unit = false, has_act = false, has_orient = false;
  int brt_val = 0, pm_val = 0, orient_val = 0;
  bool alerts_val = false;
  char unit_str[8] = "", act_str[24] = "";

  if (!json_parse_int(body, "brightness", &brt_val, &has_brt) ||
      (has_brt && (brt_val < 5 || brt_val > 100))) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"brightness must be 5-100\"}");
    return;
  }
  if (!json_parse_bool(body, "alerts", &alerts_val, &has_alerts)) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"alerts must be boolean\"}");
    return;
  }
  if (!json_parse_int(body, "power_mode", &pm_val, &has_pm) ||
      (has_pm && (pm_val < 0 || pm_val > 2))) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"power_mode must be 0-2\"}");
    return;
  }
  bool use_f = true;
  if (!json_parse_str(body, "temp_unit", unit_str, sizeof(unit_str), &has_unit)) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Invalid temp_unit\"}");
    return;
  }
  if (has_unit) {
    if (strcmp(unit_str, "F") == 0 || strcmp(unit_str, "f") == 0) {
      use_f = true;
    } else if (strcmp(unit_str, "C") == 0 || strcmp(unit_str, "c") == 0) {
      use_f = false;
    } else {
      k_free(buf);
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"temp_unit must be F or C\"}");
      return;
    }
  }
  if (!json_parse_str(body, "action", act_str, sizeof(act_str), &has_act)) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Invalid action\"}");
    return;
  }
  if (has_act &&
      strcmp(act_str, "silence_alert") != 0 &&
      strcmp(act_str, "fan_clean") != 0 &&
      strcmp(act_str, "sht4x_heater") != 0) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Unknown action\"}");
    return;
  }
  if (!json_parse_int(body, "orientation", &orient_val, &has_orient) ||
      (has_orient && (orient_val < 0 || orient_val > 2))) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"orientation must be 0-2\"}");
    return;
  }

  k_free(buf);

  if (!has_brt && !has_alerts && !has_pm && !has_unit && !has_act && !has_orient) {
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"No valid control fields\"}");
    return;
  }

  /* Phase 2: Apply validated commands cleanly with NVS fallback & HASS sync latches */
  if (has_brt) {
    uint8_t pct = (uint8_t)brt_val;
    int rc = app_settings_save_brightness(pct);
    if (rc != 0) {
      LOG_WRN("Web API: NVS save brightness rc=%d (applying RAM+UI)", rc);
      if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
        g_cfg.brightness_pct = pct;
        k_mutex_unlock(&g_state_mutex);
      } else {
        g_cfg.brightness_pct = pct;
      }
    }
    ui_update_brightness(pct);
    (void)hass_esphome_publish_brightness(pct);
  }
  if (has_alerts) {
    int rc = app_settings_save_alerts_enabled(alerts_val);
    if (rc != 0) {
      LOG_WRN("Web API: NVS save alerts rc=%d (applying RAM+UI)", rc);
      if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
        g_cfg.alerts_enabled = alerts_val;
        k_mutex_unlock(&g_state_mutex);
      } else {
        g_cfg.alerts_enabled = alerts_val;
      }
    }
    hass_esphome_mark_pending_alerts(alerts_val);
    ui_update_alerts_enabled(alerts_val);
    (void)hass_esphome_publish_alerts_enabled(alerts_val);
  }
  if (has_unit) {
    ui_update_temp_unit(use_f);
  }
  if (has_act) {
    if (strcmp(act_str, "silence_alert") == 0) {
      ui_request_silence_alert();
    } else if (strcmp(act_str, "fan_clean") == 0) {
      ui_trigger_fan_clean();
    } else if (strcmp(act_str, "sht4x_heater") == 0) {
      ui_trigger_sht_heater_pulse();
    }
  }
  if (has_pm) {
    enum app_power_mode pm = (enum app_power_mode)pm_val;
    hass_esphome_mark_pending_power_mode(pm);
    (void)hass_esphome_publish_power_mode(pm);
    if (pm == POWER_MODE_OFF) {
      k_msleep(50);
    }
    ui_update_power_mode(pm);
  }

  bool should_reboot = false;
  if (has_orient) {
    uint8_t new_orient = (uint8_t)orient_val;
    uint8_t cur_orient = g_cfg.orientation;
    if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
      cur_orient = g_cfg.orientation;
      k_mutex_unlock(&g_state_mutex);
    }
    if (new_orient != cur_orient) {
      (void)app_settings_save_orientation(new_orient);
      (void)hass_esphome_publish_orientation(new_orient);
      should_reboot = true;
    }
  }

  if (should_reboot) {
    send_json_response(cli_fd, "200 OK", "{\"ok\":true,\"rebooting\":true}");
    zsock_close(cli_fd);
    k_sleep(K_MSEC(500));
    app_settings_lock_for_reboot();
    sys_reboot(SYS_REBOOT_WARM);
    return;
  }

  send_json_response(cli_fd, "200 OK", "{\"ok\":true,\"rebooting\":false}");
}

static void serve_ota_status_json(int cli_fd) {
  struct ota_status st;
  ota_mgr_get_status(&st);
  struct battery_status bst;
  battery_mgr_get_status(&bst);
  char json[320];
  snprintf(json, sizeof(json),
           "{\"version\":%d,\"tag\":\"%s\",\"confirmed\":%s,"
           "\"in_progress\":%s,\"progress\":%u,\"latest\":\"%s\","
           "\"bat_present\":%s,\"bat_pct\":%u,\"error\":\"%s\"}",
           st.current_version_num, APP_FW_VERSION_STR,
           st.img_confirmed ? "true" : "false",
           st.in_progress ? "true" : "false",
           (unsigned int)st.progress_pct,
           st.latest_tag,
           bst.present ? "true" : "false",
           (unsigned int)bst.percent,
           st.last_error);
  send_json_response(cli_fd, "200 OK", json);
}

static void serve_ota_page(int cli_fd) {
  struct ota_status st;
  ota_mgr_get_status(&st);
  struct battery_status bst;
  battery_mgr_get_status(&bst);

  static const char ota_html_head[] =
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: text/html; charset=utf-8\r\n"
      "Cache-Control: no-store\r\n"
      "Connection: close\r\n\r\n"
      "<!DOCTYPE html><html><head><title>Air Probe Firmware Update</title>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<style>body{background:#0F172A;color:#F8FAFC;font-family:-apple-system,"
      "BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;padding:20px;margin:0}"
      ".card{background:#1E293B;border:1px solid #334155;border-radius:10px;"
      "padding:18px;max-width:560px;margin:14px 0}"
      "h1{color:#38BDF8;margin:0 0 6px}h2{color:#E2E8F0;font-size:1.05em;margin:0 0 8px}"
      "p{color:#94A3B8;margin:6px 0;font-size:0.92em}"
      ".btn{display:inline-block;background:#0284C7;color:#fff;border:0;"
      "padding:10px 16px;border-radius:6px;font-weight:bold;cursor:pointer;"
      "text-decoration:none;font-size:0.92em;margin-top:8px}"
      ".btn:disabled{opacity:.5;cursor:not-allowed}"
      ".ok{background:#16A34A}.bar{width:100%;height:14px;background:#0F172A;"
      "border-radius:7px;overflow:hidden;margin-top:10px;border:1px solid #334155}"
      ".fill{height:100%;width:0%;background:#38BDF8;transition:width .2s}"
      "#log{margin-top:10px;font-size:0.88em;color:#E2E8F0}"
      "</style></head><body>"
      "<h1>Firmware Update</h1>";
  (void)http_send_all(cli_fd, ota_html_head, sizeof(ota_html_head) - 1);

  char info[448];
  snprintf(info, sizeof(info),
           "<div class='card'><p>Device: <b>%s</b> &bull; Installed: <b>%s</b> "
           "&bull; Slot Status: <b>%s</b>%s</p>"
           "<p><a href='/' style='color:#38BDF8'>&larr; Live Dashboard</a> &nbsp;&bull;&nbsp; "
           "<a href='/logs' style='color:#38BDF8'>MicroSD Logs</a></p></div>",
           g_device_id, APP_FW_VERSION_STR,
           st.img_confirmed ? "Confirmed" : "Test Boot",
           (bst.present && bst.percent < 30 && bst.voltage_mv < 3700)
               ? " &bull; <b style='color:#F59E0B'>Low Battery &mdash; Plug in USB</b>"
               : "");
  (void)http_send_all(cli_fd, info, strlen(info));

  static const char ota_html_body[] =
      "<div class='card'><h2>1. Online Update (from GitHub)</h2>"
      "<p id='ghStatus'>Checking GitHub for a newer release...</p>"
      "<button id='btnCheck' class='btn' onclick='checkGH()'>Check for Update</button> "
      "<button id='btnInstall' class='btn ok' style='display:none' onclick='installGH()'>Download &amp; Install</button>"
      "</div>"
      "<div class='card'><h2>2. Manual Offline Upload (.bin)</h2>"
      "<p>Select a signed MCUboot OTA binary (<code>air_probe_v0XX_ota.bin</code>).</p>"
      "<input id='fileIn' type='file' accept='.bin' style='color:#E2E8F0;margin-top:6px'><br>"
      "<button id='btnUpload' class='btn' onclick='uploadFile()'>Upload &amp; Flash</button>"
      "</div>"
      "<div class='card'><h2>Progress</h2>"
      "<div class='bar'><div id='fill' class='fill'></div></div>"
      "<div id='log'>Idle</div></div>"
      "<script>"
      "const CUR=" ;
  (void)http_send_all(cli_fd, ota_html_body, sizeof(ota_html_body) - 1);

  char ver_js[16];
  snprintf(ver_js, sizeof(ver_js), "%d;", APP_FW_VERSION_NUM);
  (void)http_send_all(cli_fd, ver_js, strlen(ver_js));

  static const char ota_html_js[] =
      "const BASE='https://raw.githubusercontent.com/servusbots/Home-Assistant-Air-monitoring-Probe/main/ota/';"
      "let MAN=null;"
      "function ui(p,t){document.getElementById('fill').style.width=p+'%';document.getElementById('log').textContent=t;}"
      "function lock(b){['btnCheck','btnInstall','btnUpload'].forEach(id=>document.getElementById(id).disabled=b);}"
      "async function checkGH(){"
      "  const s=document.getElementById('ghStatus');"
      "  const bi=document.getElementById('btnInstall');"
      "  s.textContent='Checking GitHub...'; bi.style.display='none';"
      "  try{"
      "    const r=await fetch(BASE+'manifest.json?t='+Date.now(),{cache:'no-store'});"
      "    if(!r.ok) throw new Error('HTTP '+r.status);"
      "    MAN=await r.json();"
      "    if(MAN.version>CUR){"
      "      s.textContent='New update available: '+MAN.tag+' — '+(MAN.notes||'Ready to install');"
      "      bi.textContent='Download & Install '+MAN.tag; bi.style.display='inline-block';"
      "    }else{s.textContent='Up to date (latest is '+MAN.tag+').';}"
      "  }catch(e){s.textContent='Could not reach GitHub ('+e.message+'). Use manual upload below.';}"
      "}"
      "function postBin(buf,sha){"
      "  return new Promise((res,rej)=>{"
      "    const x=new XMLHttpRequest();"
      "    x.open('POST','/api/ota',true);"
      "    x.setRequestHeader('Content-Type','application/octet-stream');"
      "    if(sha) x.setRequestHeader('X-SHA256',sha);"
      "    x.upload.onprogress=e=>{if(e.lengthComputable){const p=Math.round(e.loaded*100/e.total);ui(p,'Uploading to probe: '+p+'%');}};"
      "    x.onload=()=>{let j={};try{j=JSON.parse(x.responseText);}catch(_){}x.status===200?res(j):rej(new Error(j.error||('HTTP '+x.status)));};"
      "    x.onerror=()=>rej(new Error('Network error'));"
      "    x.send(buf);"
      "  });"
      "}"
      "async function installGH(){"
      "  if(!MAN) return; lock(true); ui(2,'Downloading '+MAN.tag+' from GitHub...');"
      "  try{"
      "    const r=await fetch(BASE+MAN.file,{cache:'no-store'});"
      "    if(!r.ok) throw new Error('Download failed HTTP '+r.status);"
      "    const buf=await r.arrayBuffer();"
      "    await postBin(buf,MAN.sha256||'');"
      "    ui(100,'Update verified! Probe is rebooting (~15s)...');"
      "    setTimeout(()=>location.reload(),15000);"
      "  }catch(e){ui(0,'Failed: '+e.message); lock(false);}"
      "}"
      "async function uploadFile(){"
      "  const f=document.getElementById('fileIn').files[0];"
      "  if(!f){ui(0,'Pick a signed .bin file first.');return;}"
      "  lock(true); ui(1,'Uploading '+f.name+'...');"
      "  try{"
      "    const buf=await f.arrayBuffer();"
      "    await postBin(buf,'');"
      "    ui(100,'Update verified! Probe is rebooting (~15s)...');"
      "    setTimeout(()=>location.reload(),15000);"
      "  }catch(e){ui(0,'Failed: '+e.message); lock(false);}"
      "}"
      "checkGH();"
      "</script></body></html>";
  (void)http_send_all(cli_fd, ota_html_js, sizeof(ota_html_js) - 1);
}

static bool has_http_header(const char *hdrs, const char *name) {
  size_t nlen = strlen(name);
  const char *p = hdrs;
  while ((p = strchr(p, '\n')) != NULL) {
    p++;
    if (strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
      return true;
    }
  }
  return false;
}

static bool extract_http_header(const char *hdrs, const char *name,
                                char *out, size_t cap) {
  size_t nlen = strlen(name);
  const char *p = hdrs;
  while ((p = strchr(p, '\n')) != NULL) {
    p++;
    if (strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
      p += nlen + 1;
      while (*p == ' ' || *p == '\t') {
        p++;
      }
      size_t i = 0;
      while (*p && *p != '\r' && *p != '\n') {
        if (i + 1 >= cap) {
          out[0] = '\0';
          return false; /* Reject oversized header instead of truncating */
        }
        out[i++] = *p++;
      }
      out[i] = '\0';
      return true;
    }
  }
  return false;
}

static bool handle_ota_upload(int cli_fd, const char *initial, size_t initial_len) {
  struct timeval tv = { .tv_sec = 15, .tv_usec = 0 };
  (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  char *buf = k_malloc(1536);
  if (!buf) {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Out of memory\"}");
    return false;
  }

  size_t total_read = 0;
  if (initial_len > 1535) {
    initial_len = 1535;
  }
  memcpy(buf, initial, initial_len);
  total_read = initial_len;
  buf[total_read] = '\0';

  char *hdr_end = strstr(buf, "\r\n\r\n");
  while (!hdr_end && total_read < 1535) {
    ssize_t r = zsock_recv(cli_fd, buf + total_read, 1535 - total_read, 0);
    if (r <= 0) {
      break;
    }
    total_read += (size_t)r;
    buf[total_read] = '\0';
    hdr_end = strstr(buf, "\r\n\r\n");
  }

  if (!hdr_end) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Incomplete HTTP headers\"}");
    return false;
  }

  char cl_str[24] = "";
  char sha_str[65] = "";
  if (!extract_http_header(buf, "Content-Length", cl_str, sizeof(cl_str))) {
    k_free(buf);
    send_json_response(cli_fd, "411 Length Required",
                       "{\"ok\":false,\"error\":\"Missing Content-Length\"}");
    return false;
  }
  if (has_http_header(buf, "X-SHA256") &&
      !extract_http_header(buf, "X-SHA256", sha_str, sizeof(sha_str))) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Malformed X-SHA256 header\"}");
    return false;
  }
  size_t content_len = (size_t)strtoul(cl_str, NULL, 10);

  char err[64] = "";
  int rc = ota_mgr_begin(content_len, sha_str, false, err, sizeof(err));
  if (rc != 0) {
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"ok\":false,\"error\":\"%.63s\"}", err);
    k_free(buf);
    send_json_response(cli_fd, (rc == -EBUSY || rc == -EAGAIN) ? "409 Conflict" : "400 Bad Request",
                       resp);
    return false;
  }

  /* Pause accepting new HTTP connections during the 1 MB OTA stream so
   * polling tabs cannot queue in backlog and starve NET_BUF_RX. If OTA
   * fails/aborts, ensure_http_listen_socket() re-opens port 80 next tick. */
  close_dashboard_stream();
  if (s_http_listen_fd >= 0) {
    zsock_close(s_http_listen_fd);
    s_http_listen_fd = -1;
  }

  /* Write any body bytes already buffered past \r\n\r\n */
  size_t body_off = (size_t)((hdr_end + 4) - buf);
  size_t initial_body = (total_read > body_off) ? (total_read - body_off) : 0;
  size_t received = 0;
  if (initial_body > 0) {
    rc = ota_mgr_write((const uint8_t *)(buf + body_off), initial_body);
    if (rc != 0) {
      k_free(buf);
      ota_mgr_abort("Firmware write/validation failed");
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"Invalid firmware image\"}");
      return false;
    }
    received += initial_body;
  }

  while (received < content_len) {
    size_t want = content_len - received;
    if (want > 1024) {
      want = 1024;
    }
    ssize_t r = zsock_recv(cli_fd, buf, want, 0);
    if (r <= 0) {
      k_free(buf);
      ota_mgr_abort("Upload connection interrupted");
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"Connection dropped\"}");
      return false;
    }
    rc = ota_mgr_write((const uint8_t *)buf, (size_t)r);
    if (rc != 0) {
      k_free(buf);
      ota_mgr_abort("Firmware write/validation failed");
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"Firmware write/validation failed\"}");
      return false;
    }
    received += (size_t)r;
  }

  k_free(buf);

  rc = ota_mgr_finish(err, sizeof(err));
  if (rc != 0) {
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"ok\":false,\"error\":\"%.63s\"}", err);
    send_json_response(cli_fd, "400 Bad Request", resp);
    return false;
  }

  send_json_response(cli_fd, "200 OK", "{\"ok\":true,\"rebooting\":true}");
  zsock_close(cli_fd);
  ota_mgr_reboot_after(600);
  return true;
}

static void serve_csv_download(int cli_fd, const char *filename) {
  /* Security: validate filename format */
  if (!is_safe_csv_name(filename)) {
    send_http_404(cli_fd);
    return;
  }

  char path[128];
  snprintf(path, sizeof(path), "/SD:/LOGS/%.32s", filename);

  struct fs_file_t file;
  fs_file_t_init(&file);

  sen69c_spi3_bus_lock();
  if (fs_open(&file, path, FS_O_READ) != 0) {
    /* Fallback check in root /SD:/ */
    snprintf(path, sizeof(path), "/SD:/%.32s", filename);
    if (fs_open(&file, path, FS_O_READ) != 0) {
      sen69c_spi3_bus_unlock();
      send_http_404(cli_fd);
      return;
    }
  }

  struct fs_dirent st = {0};
  int stat_rc = fs_stat(path, &st);
  sen69c_spi3_bus_unlock();
  if (stat_rc != 0) {
    sen69c_spi3_bus_lock();
    (void)fs_close(&file);
    sen69c_spi3_bus_unlock();
    send_http_404(cli_fd);
    return;
  }

  char hdr[480];
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 200 OK\r\n"
           "Content-Type: text/csv\r\n"
           "Access-Control-Allow-Origin: *\r\n"
           "Content-Disposition: attachment; filename=\"%s\"\r\n"
           "Content-Length: %u\r\n"
           "Connection: close\r\n\r\n",
           filename, (unsigned int)st.size);
  (void)http_send_all(cli_fd, hdr, strlen(hdr));

  char buf[256];
  while (1) {
    sen69c_spi3_bus_lock();
    ssize_t r = fs_read(&file, buf, sizeof(buf));
    sen69c_spi3_bus_unlock();
    if (r <= 0) {
      break;
    }
    if (http_send_all(cli_fd, buf, (size_t)r) < 0) {
      break;
    }
  }

  sen69c_spi3_bus_lock();
  (void)fs_close(&file);
  sen69c_spi3_bus_unlock();
}

void sd_http_server_process(void) {
  if (!wifi_sntp_is_connected()) {
    close_dashboard_stream();
    if (s_http_listen_fd >= 0) {
      zsock_close(s_http_listen_fd);
      s_http_listen_fd = -1;
    }
    return;
  }

  pump_dashboard_stream();

  if (ensure_http_listen_socket() < 0) {
    return;
  }

  int64_t burst_end = k_uptime_get() + 300;
  for (int handled = 0; handled < 6; handled++) {
    if (handled > 0 && k_uptime_get() >= burst_end) {
      break;
    }
    struct sockaddr_in cli_addr;
    socklen_t cli_len = sizeof(cli_addr);
    int cli_fd =
        zsock_accept(s_http_listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
    if (cli_fd < 0) {
      break;
    }

    /* Wait up to 250 ms for incoming HTTP request line */
    struct zsock_pollfd pfd = {
        .fd = cli_fd,
        .events = ZSOCK_POLLIN,
    };
    if (zsock_poll(&pfd, 1, 250) <= 0 || !(pfd.revents & ZSOCK_POLLIN)) {
      zsock_close(cli_fd);
      continue;
    }

    /* Ensure blocking mode with bounded socket timeouts for split TCP segments */
    int cfl = zsock_fcntl(cli_fd, F_GETFL, 0);
    if (cfl >= 0 && (cfl & O_NONBLOCK)) {
      (void)zsock_fcntl(cli_fd, F_SETFL, cfl & ~O_NONBLOCK);
    }
    struct timeval tv_rx = { .tv_sec = 2, .tv_usec = 0 };
    struct timeval tv_tx = { .tv_sec = 3, .tv_usec = 0 };
    (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_RCVTIMEO, &tv_rx, sizeof(tv_rx));
    (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_SNDTIMEO, &tv_tx, sizeof(tv_tx));

    char req[256];
    ssize_t r = zsock_recv(cli_fd, req, sizeof(req) - 1, 0);
    if (r > 0) {
      req[r] = '\0';
      if (strncmp(req, "OPTIONS ", 8) == 0) {
        drain_rx_nonblock(cli_fd);
        send_cors_preflight(cli_fd);
      } else if (is_route_match(req, "POST", "/api/control")) {
        handle_control_post(cli_fd, req, (size_t)r);
      } else if (is_route_match(req, "POST", "/api/ota")) {
        bool closed = handle_ota_upload(cli_fd, req, (size_t)r);
        if (!closed) {
          zsock_close(cli_fd);
        }
        return;
      } else if (is_route_match(req, "GET", "/api/live")) {
        drain_rx_nonblock(cli_fd);
        serve_live_json(cli_fd);
      } else if (is_route_match(req, "GET", "/api/logs")) {
        drain_rx_nonblock(cli_fd);
        serve_logs_json(cli_fd);
      } else if (is_route_match(req, "GET", "/api/ota/status")) {
        drain_rx_nonblock(cli_fd);
        serve_ota_status_json(cli_fd);
      } else if (is_route_match(req, "GET", "/manifest.webmanifest")) {
        drain_rx_nonblock(cli_fd);
        serve_pwa_manifest(cli_fd);
      } else if (is_route_match(req, "GET", "/favicon.ico")) {
        drain_rx_nonblock(cli_fd);
        serve_favicon_204(cli_fd);
      } else if (is_route_match(req, "GET", "/update")) {
        drain_rx_nonblock(cli_fd);
        serve_ota_page(cli_fd);
      } else if (strncmp(req, "GET /download/", 14) == 0) {
        drain_rx_nonblock(cli_fd);
        char *end = strchr(&req[14], ' ');
        if (end) {
          *end = '\0';
        }
        serve_csv_download(cli_fd, &req[14]);
      } else if (is_route_match(req, "GET", "/api/export_usb")) {
        drain_rx_nonblock(cli_fd);
        sd_logger_request_uart_export();
        const char *resp = "HTTP/1.1 200 OK\r\nContent-Type: "
                           "text/plain\r\nConnection: close\r\n\r\nOK";
        (void)http_send_all(cli_fd, resp, strlen(resp));
      } else if (is_route_match(req, "GET", "/api/set_orientation") ||
                 is_route_match(req, "GET", "/api/orientation")) {
        drain_rx_nonblock(cli_fd);
        /* Inspect only the request line target (not User-Agent / Referer headers) */
        char target_line[96] = {0};
        const char *line_end = strstr(req, " HTTP/");
        size_t tlen = line_end ? (size_t)(line_end - req) : strlen(req);
        if (tlen >= sizeof(target_line)) {
          tlen = sizeof(target_line) - 1;
        }
        memcpy(target_line, req, tlen);
        target_line[tlen] = '\0';

        uint8_t new_orient = APP_ORIENTATION_PORTRAIT;
        if (strstr(target_line, "flip") != NULL) {
          if (g_cfg.orientation == APP_ORIENTATION_PORTRAIT) {
            new_orient = APP_ORIENTATION_LANDSCAPE_LEFT;
          } else if (g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_LEFT) {
            new_orient = APP_ORIENTATION_LANDSCAPE_RIGHT;
          } else {
            new_orient = APP_ORIENTATION_PORTRAIT;
          }
        } else if (strstr(target_line, "left") != NULL || strstr(target_line, "Left") != NULL) {
          new_orient = APP_ORIENTATION_LANDSCAPE_LEFT;
        } else if (strstr(target_line, "right") != NULL || strstr(target_line, "Right") != NULL ||
                   strstr(target_line, "landscape") != NULL ||
                   strstr(target_line, "Landscape") != NULL) {
          new_orient = APP_ORIENTATION_LANDSCAPE_RIGHT;
        } else {
          new_orient = APP_ORIENTATION_PORTRAIT;
        }
        LOG_INF("HTTP Web Server: Set orientation request -> %s",
                (new_orient == APP_ORIENTATION_LANDSCAPE_LEFT)
                    ? "Landscape Left"
                    : ((new_orient == APP_ORIENTATION_LANDSCAPE_RIGHT)
                           ? "Landscape Right"
                           : "Vertical"));
        (void)app_settings_save_orientation(new_orient);
        (void)hass_esphome_publish_orientation(new_orient);
        const char *resp = "HTTP/1.1 200 OK\r\n"
                           "Content-Type: text/html; charset=utf-8\r\n"
                           "Connection: close\r\n\r\n"
                           "<!DOCTYPE html><html><body "
                           "style='background:#0F172A;color:#38BDF8;font-family:"
                           "sans-serif;text-align:center;padding:50px'>"
                           "<h2>Orientation Updated!</h2>"
                           "<p style='color:#F8FAFC'>Probe is executing a clean "
                           "reboot into the new orientation.</p>"
                           "<p style='color:#94A3B8'>Redirecting back to "
                           "dashboard in 6 seconds...</p>"
                           "<script>setTimeout(function(){ "
                           "window.location.href='/'; }, 6000);</script>"
                           "</body></html>";
        (void)http_send_all(cli_fd, resp, strlen(resp));
        zsock_close(cli_fd);
        k_sleep(K_MSEC(500));
        app_settings_lock_for_reboot();
        sys_reboot(SYS_REBOOT_WARM);
        return;
      } else if (is_route_match(req, "GET", "/logs")) {
        drain_rx_nonblock(cli_fd);
        serve_html_dashboard(cli_fd);
      } else if (is_route_match(req, "GET", "/") ||
                 is_route_match(req, "GET", "/index.html")) {
        drain_rx_nonblock(cli_fd);
        if (start_tablet_dashboard(cli_fd)) {
          continue; /* cli_fd owned/closed by dashboard streamer */
        }
      } else {
        drain_rx_nonblock(cli_fd);
        send_http_404(cli_fd);
      }
      drain_rx_nonblock(cli_fd);
    }

    zsock_close(cli_fd);
    pump_dashboard_stream();
  }
}
