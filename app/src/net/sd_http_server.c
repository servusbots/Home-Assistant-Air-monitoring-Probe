/*
 * Lightweight HTTP CSV Log Offloader Implementation
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Probe
 */

#include "sd_http_server.h"
#include "app_config.h"
#include "nvs_settings.h"
#include "sd_logger.h"
#include "sen69c_driver.h"
#include "wifi_sntp_mgr.h"
#include <stdio.h>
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
      "8px'>Right</a></p>"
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

static void serve_csv_download(int cli_fd, const char *filename) {
  /* Security: validate filename format */
  if (!is_safe_csv_name(filename)) {
    send_http_404(cli_fd);
    return;
  }

  char path[128];
  snprintf(path, sizeof(path), "/SD:/LOGS/%s", filename);

  struct fs_file_t file;
  fs_file_t_init(&file);

  sen69c_spi3_bus_lock();
  if (fs_open(&file, path, FS_O_READ) != 0) {
    /* Fallback check in root /SD:/ */
    snprintf(path, sizeof(path), "/SD:/%s", filename);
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
    if (strncmp(req, "GET /download/", 14) == 0) {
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
