/*
 * Lightweight HTTP CSV Log Offloader Implementation
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#include "sd_http_server.h"
#include "app_config.h"
#include "battery_mgr.h"
#include "nvs_settings.h"
#include "ota_mgr.h"
#include "sd_logger.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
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

void sd_http_server_init(void) { s_http_listen_fd = -1; }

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

  if (zsock_listen(fd, 4) < 0) {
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

static void send_json_response(int cli_fd, const char *status, const char *json) {
  char hdr[192];
  size_t jlen = strlen(json);
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 %s\r\n"
           "Content-Type: application/json\r\n"
           "Cache-Control: no-store\r\n"
           "Content-Length: %u\r\n"
           "Connection: close\r\n\r\n",
           status, (unsigned int)jlen);
  (void)http_send_all(cli_fd, hdr, strlen(hdr));
  (void)http_send_all(cli_fd, json, jlen);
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

  char info[320];
  snprintf(info, sizeof(info),
           "<div class='card'><p>Device: <b>%s</b> &bull; Installed: <b>%s</b> "
           "&bull; Slot Status: <b>%s</b>%s</p>"
           "<p><a href='/logs' style='color:#38BDF8'>&larr; Back to Logs Dashboard</a></p></div>",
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

static void handle_ota_upload(int cli_fd, const char *initial, size_t initial_len) {
  struct timeval tv = { .tv_sec = 15, .tv_usec = 0 };
  (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  (void)zsock_setsockopt(cli_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  char *buf = k_malloc(1536);
  if (!buf) {
    send_json_response(cli_fd, "503 Service Unavailable",
                       "{\"ok\":false,\"error\":\"Out of memory\"}");
    return;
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
    return;
  }

  char cl_str[24] = "";
  char sha_str[65] = "";
  if (!extract_http_header(buf, "Content-Length", cl_str, sizeof(cl_str))) {
    k_free(buf);
    send_json_response(cli_fd, "411 Length Required",
                       "{\"ok\":false,\"error\":\"Missing Content-Length\"}");
    return;
  }
  if (has_http_header(buf, "X-SHA256") &&
      !extract_http_header(buf, "X-SHA256", sha_str, sizeof(sha_str))) {
    k_free(buf);
    send_json_response(cli_fd, "400 Bad Request",
                       "{\"ok\":false,\"error\":\"Malformed X-SHA256 header\"}");
    return;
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
    return;
  }

  /* Write any body bytes already buffered past \r\n\r\n */
  size_t body_off = (size_t)((hdr_end + 4) - buf);
  size_t initial_body = (total_read > body_off) ? (total_read - body_off) : 0;
  size_t received = 0;
  if (initial_body > 0) {
    rc = ota_mgr_write((const uint8_t *)(buf + body_off), initial_body);
    if (rc != 0) {
      k_free(buf);
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"Invalid firmware image\"}");
      return;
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
      return;
    }
    rc = ota_mgr_write((const uint8_t *)buf, (size_t)r);
    if (rc != 0) {
      k_free(buf);
      send_json_response(cli_fd, "400 Bad Request",
                         "{\"ok\":false,\"error\":\"Firmware write/validation failed\"}");
      return;
    }
    received += (size_t)r;
  }

  k_free(buf);

  rc = ota_mgr_finish(err, sizeof(err));
  if (rc != 0) {
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"ok\":false,\"error\":\"%.63s\"}", err);
    send_json_response(cli_fd, "400 Bad Request", resp);
    return;
  }

  send_json_response(cli_fd, "200 OK", "{\"ok\":true,\"rebooting\":true}");
  zsock_close(cli_fd);
  ota_mgr_reboot_after(600);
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

  struct fs_dirent st;
  (void)fs_stat(path, &st);
  sen69c_spi3_bus_unlock();

  char hdr[384];
  snprintf(hdr, sizeof(hdr),
           "HTTP/1.1 200 OK\r\n"
           "Content-Type: text/csv\r\n"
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
    if (s_http_listen_fd >= 0) {
      zsock_close(s_http_listen_fd);
      s_http_listen_fd = -1;
    }
    return;
  }

  if (ensure_http_listen_socket() < 0) {
    return;
  }

  struct sockaddr_in cli_addr;
  socklen_t cli_len = sizeof(cli_addr);
  int cli_fd =
      zsock_accept(s_http_listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
  if (cli_fd < 0) {
    return;
  }

  /* Wait up to 1.5 seconds for incoming HTTP request line */
  struct zsock_pollfd pfd = {
      .fd = cli_fd,
      .events = ZSOCK_POLLIN,
  };
  if (zsock_poll(&pfd, 1, 1500) <= 0 || !(pfd.revents & ZSOCK_POLLIN)) {
    zsock_close(cli_fd);
    return;
  }

  char req[256];
  ssize_t r = zsock_recv(cli_fd, req, sizeof(req) - 1, 0);
  if (r > 0) {
    req[r] = '\0';
    if (strncmp(req, "POST /api/ota ", 14) == 0 ||
        strncmp(req, "POST /api/ota?", 14) == 0) {
      handle_ota_upload(cli_fd, req, (size_t)r);
      /* handle_ota_upload either reboots or returns for close */
      if (!ota_mgr_is_active()) {
        zsock_close(cli_fd);
      }
      return;
    } else if (strncmp(req, "GET /api/ota/status ", 20) == 0 ||
               strncmp(req, "GET /api/ota/status?", 20) == 0) {
      serve_ota_status_json(cli_fd);
    } else if (strncmp(req, "GET /update ", 12) == 0 ||
               strncmp(req, "GET /update?", 12) == 0) {
      serve_ota_page(cli_fd);
    } else if (strncmp(req, "GET /download/", 14) == 0) {
      char *end = strchr(&req[14], ' ');
      if (end) {
        *end = '\0';
      }
      serve_csv_download(cli_fd, &req[14]);
    } else if (strncmp(req, "GET /api/export_usb", 19) == 0) {
      sd_logger_dump_logs_to_uart();
      const char *resp = "HTTP/1.1 200 OK\r\nContent-Type: "
                         "text/plain\r\nConnection: close\r\n\r\nOK";
      (void)http_send_all(cli_fd, resp, strlen(resp));
    } else if (strncmp(req, "GET /api/set_orientation", 24) == 0 ||
               strncmp(req, "GET /api/orientation", 20) == 0) {
      uint8_t new_orient = APP_ORIENTATION_PORTRAIT;
      if (strstr(req, "flip") != NULL) {
        if (g_cfg.orientation == APP_ORIENTATION_PORTRAIT) {
          new_orient = APP_ORIENTATION_LANDSCAPE_LEFT;
        } else if (g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_LEFT) {
          new_orient = APP_ORIENTATION_LANDSCAPE_RIGHT;
        } else {
          new_orient = APP_ORIENTATION_PORTRAIT;
        }
      } else if (strstr(req, "left") != NULL || strstr(req, "Left") != NULL) {
        new_orient = APP_ORIENTATION_LANDSCAPE_LEFT;
      } else if (strstr(req, "right") != NULL || strstr(req, "Right") != NULL ||
                 strstr(req, "landscape") != NULL ||
                 strstr(req, "Landscape") != NULL) {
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
      sys_reboot(SYS_REBOOT_WARM);
      return;
    } else if (strncmp(req, "GET /logs", 9) == 0 ||
               strncmp(req, "GET / ", 6) == 0 ||
               strncmp(req, "GET /?", 6) == 0) {
      serve_html_dashboard(cli_fd);
    } else {
      send_http_404(cli_fd);
    }
  }

  zsock_close(cli_fd);
}
