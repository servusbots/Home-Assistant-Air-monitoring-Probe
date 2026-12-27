/*
 * Main Application Entry & Thread Orchestrator
 * ELEGOO 2.8" ESP32 CYD (ESP32-2432S028R) + Sensirion SEN69C Zephyr Firmware
 */

#include "app_config.h"
#include "battery_mgr.h"
#include "hass_esphome_api.h"
#include "nvs_settings.h"
#include "ota_mgr.h"
#include "power_backlight_mgr.h"
#include "sen69c_driver.h"
#include "sd_http_server.h"
#include "hass_log_sync.h"
#include "sd_logger.h"
#include "ui_four_screens.h"
#include "wifi_sntp_mgr.h"
#include "cyd_touch.h"
#include <lvgl.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(main_app, LOG_LEVEL_INF);

/* Global Shared State Definitions */
K_MUTEX_DEFINE(g_state_mutex);
struct app_runtime_config g_cfg;
struct sen69c_sample g_latest_sample;
struct sensor_history_ring g_history;
char g_device_id[24];
char g_mac_str[18];
static atomic_t s_ui_hb_armed = ATOMIC_INIT(0);
static atomic_t s_ui_last_hb_ms32 = ATOMIC_INIT(0);

/* System Fatal Error Handler Override: Never freeze permanently in zombie halt
 */
void k_sys_fatal_error_handler(unsigned int reason,
                               const struct arch_esf *esf) {
  ARG_UNUSED(esf);
  log_panic();
  LOG_ERR(
      "FATAL SYSTEM EXCEPTION (reason=%u)! Triggering clean recovery reboot...",
      reason);
  k_busy_wait(200000);
  sys_reboot(SYS_REBOOT_WARM);
  CODE_UNREACHABLE;
}

/* ==========================================================================
 * Thread 0: Autonomous UI Watchdog Thread (Cooperative Priority -1)
 * Strictly HIGHER priority than main() (0) so it ALWAYS preempts a stuck UI
 * loop; executes clean warm reboot if UI heartbeat stalls > 5s.
 * ========================================================================== */
#define WATCHDOG_THREAD_STACK_SIZE 1536
#define WATCHDOG_THREAD_PRIORITY -1

static void ui_watchdog_thread_fn(void *p1, void *p2, void *p3) {
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);

  /* Allow 6 seconds for bootup splash screen */
  k_sleep(K_SECONDS(6));

  while (1) {
    k_sleep(K_SECONDS(1));
    if (atomic_get(&s_ui_hb_armed)) {
      uint32_t now32 = k_uptime_get_32();
      uint32_t last32 = (uint32_t)atomic_get(&s_ui_last_hb_ms32);
      int32_t delta = (int32_t)(now32 - last32);
      if (delta > 5000) {
        log_panic();
        LOG_ERR(
            "=================================================================");
        LOG_ERR("[WATCHDOG PANIC] UI Main Thread Stalled for %d ms!",
                (int)delta);
        LOG_ERR("Executing Autonomous Clean Warm Reboot to restore display...");
        LOG_ERR(
            "=================================================================");
        k_busy_wait(100000);
        sys_reboot(SYS_REBOOT_WARM);
      }
    }
  }
}

K_THREAD_DEFINE(ui_watchdog_tid, WATCHDOG_THREAD_STACK_SIZE,
                ui_watchdog_thread_fn, NULL, NULL, NULL,
                WATCHDOG_THREAD_PRIORITY, 0, 0);

/* ==========================================================================
 * Thread 1: Sensirion SEN69C 5-Second Polling & Appliance Demand Thread
 * ========================================================================== */
#define SENSOR_THREAD_STACK_SIZE 2560
#define SENSOR_THREAD_PRIORITY 5

static void sensor_poll_thread_fn(void *p1, void *p2, void *p3) {
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);

  struct sen69c_sample local_sample = {0};
  int64_t next_graph_sample_ms = 0;

  while (1) {
    int64_t now_ms = k_uptime_get();

    if (g_cfg.power_mode != POWER_MODE_OFF) {
      int rc = sen69c_read_sample(&local_sample, g_cfg.temp_offset_mc);
      if (rc == 0) {
        bool push_history = false;
        if (now_ms >= next_graph_sample_ms) {
          push_history = true;
          next_graph_sample_ms =
              now_ms + (120LL * 1000LL); /* 1 point per 2 mins */
        }

        if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) == 0) {
          g_latest_sample = local_sample;
          if (push_history) {
            sen69c_history_push(&g_history, &local_sample);
          }
          k_mutex_unlock(&g_state_mutex);
        }

        /* Stream telemetry to HASS via ESPHome Native API */
        (void)hass_esphome_publish_telemetry(&local_sample);
      }
    }
    k_sleep(K_SECONDS(5));
  }
}

K_THREAD_DEFINE(sensor_poll_tid, SENSOR_THREAD_STACK_SIZE,
                sensor_poll_thread_fn, NULL, NULL, NULL, SENSOR_THREAD_PRIORITY,
                0, 1000);

/* ==========================================================================
 * Thread 2: Wi-Fi, SNTP Clock Sync, ESPHome Native API & HTTP Log Server
 * ========================================================================== */
#define NET_THREAD_STACK_SIZE 4608
#define NET_THREAD_PRIORITY 7

#define WIFI_MAX_AUTO_ATTEMPTS 2

static void net_hass_thread_fn(void *p1, void *p2, void *p3) {
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);

  int64_t next_sntp_sync_ms = 0;
  int wifi_auto_attempts = 0;
  bool wifi_auto_halted = false;
  bool dhcp_grace_used = false;
  bool dhcp_wait_started = false;
  int64_t next_wifi_retry_ms = 0;
  int64_t early_fail_ms = 0;

  /* Attempt 1/2 initial Wi-Fi connection if SSID is stored in NVS */
  char ssid_local[33] = { 0 };
  char psk_local[65] = { 0 };
  uint8_t pwr_mode = POWER_MODE_ON;
  if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) == 0) {
    strncpy(ssid_local, g_cfg.wifi_ssid, sizeof(ssid_local) - 1);
    strncpy(psk_local, g_cfg.wifi_psk, sizeof(psk_local) - 1);
    pwr_mode = g_cfg.power_mode;
    k_mutex_unlock(&g_state_mutex);
  }
  if (ssid_local[0] != '\0' && pwr_mode != POWER_MODE_OFF) {
    wifi_auto_attempts = 1;
    wifi_auto_halted = false;
    dhcp_grace_used = false;
    LOG_INF("Boot: Wi-Fi auto-connect attempt %d/%d to '%s'...",
            wifi_auto_attempts, WIFI_MAX_AUTO_ATTEMPTS, ssid_local);
    (void)wifi_sntp_connect(ssid_local, psk_local);
    next_wifi_retry_ms = k_uptime_get() + 15000LL;
  } else {
    wifi_auto_halted = true;
  }

  while (1) {
    int64_t now_ms = k_uptime_get();

    /* 0. Asynchronous disconnect request (e.g., POWER_MODE_OFF from UI thread) */
    if (wifi_sntp_check_and_clear_disconnect_req()) {
      wifi_auto_attempts = 0;
      wifi_auto_halted = true;
      dhcp_grace_used = false;
      dhcp_wait_started = false;
      early_fail_ms = 0;
      next_wifi_retry_ms = 0;
      (void)wifi_sntp_disconnect();
    }

    /* 1. Manual user connection request from Screen 4 Setup Menu ("Save & Join") or wake from OFF */
    if (wifi_sntp_check_and_clear_connect_req()) {
      memset(ssid_local, 0, sizeof(ssid_local));
      memset(psk_local, 0, sizeof(psk_local));
      if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) != 0) {
        /* Do NOT drop the user's Save & Join if g_state_mutex is momentarily busy */
        wifi_sntp_request_connect();
        k_msleep(50);
        continue;
      }
      strncpy(ssid_local, g_cfg.wifi_ssid, sizeof(ssid_local) - 1);
      strncpy(psk_local, g_cfg.wifi_psk, sizeof(psk_local) - 1);
      pwr_mode = g_cfg.power_mode;
      k_mutex_unlock(&g_state_mutex);

      if (ssid_local[0] != '\0' && pwr_mode != POWER_MODE_OFF) {
        wifi_auto_attempts = 1;
        wifi_auto_halted = false;
        dhcp_grace_used = false;
        dhcp_wait_started = false;
        early_fail_ms = 0;
        bool need_reset = !wifi_sntp_is_connected();
        LOG_INF("Manual Wi-Fi connect attempt %d/%d for SSID '%s' (soft_reset=%d)...",
                wifi_auto_attempts, WIFI_MAX_AUTO_ATTEMPTS, ssid_local, (int)need_reset);
        int conn_rc = wifi_sntp_connect_ex(ssid_local, psk_local, need_reset);
        if (conn_rc == -EINVAL) {
          wifi_auto_halted = true;
          next_wifi_retry_ms = 0;
        } else {
          next_sntp_sync_ms = 0; /* Reset SNTP timer for new link */
          next_wifi_retry_ms = k_uptime_get() + 15000LL;
        }
      } else {
        wifi_auto_attempts = 0;
        wifi_auto_halted = true;
        dhcp_grace_used = false;
        dhcp_wait_started = false;
        early_fail_ms = 0;
        next_wifi_retry_ms = 0;
        (void)wifi_sntp_disconnect();
      }
    }

    /* Auto-reconnect capped at WIFI_MAX_AUTO_ATTEMPTS (2) tries; afterwards wait for manual 'Save & Join' */
    if (k_mutex_lock(&g_state_mutex, K_MSEC(100)) == 0) {
      memset(ssid_local, 0, sizeof(ssid_local));
      memset(psk_local, 0, sizeof(psk_local));
      strncpy(ssid_local, g_cfg.wifi_ssid, sizeof(ssid_local) - 1);
      strncpy(psk_local, g_cfg.wifi_psk, sizeof(psk_local) - 1);
      pwr_mode = g_cfg.power_mode;
      k_mutex_unlock(&g_state_mutex);

      if (pwr_mode == POWER_MODE_OFF || ssid_local[0] == '\0') {
        wifi_auto_attempts = 0;
        wifi_auto_halted = true;
        dhcp_grace_used = false;
        dhcp_wait_started = false;
        early_fail_ms = 0;
        next_wifi_retry_ms = 0;
        if (wifi_sntp_is_connected() || wifi_sntp_get_state() != PROBE_WIFI_DISCONNECTED) {
          (void)wifi_sntp_disconnect();
        }
      } else if (wifi_sntp_is_connected()) {
        wifi_auto_attempts = 0;
        wifi_auto_halted = false;
        dhcp_grace_used = false;
        dhcp_wait_started = false;
        early_fail_ms = 0;
        next_wifi_retry_ms = 0;
      } else if (!wifi_auto_halted) {
        enum probe_wifi_state wst = wifi_sntp_get_state();
        if (wst == PROBE_WIFI_WAITING_IP && !dhcp_wait_started) {
          /* Fresh DHCP lease window (covers Zephyr DHCPv4 initial backoff + offer/ack) */
          dhcp_wait_started = true;
          next_wifi_retry_ms = now_ms + 18000LL;
        } else if (wst != PROBE_WIFI_WAITING_IP) {
          dhcp_wait_started = false;
        }

        if (wst == PROBE_WIFI_ERROR) {
          enum probe_wifi_err_code err = wifi_sntp_get_error_code();
          if (wifi_auto_attempts < WIFI_MAX_AUTO_ATTEMPTS) {
            if (early_fail_ms == 0) {
              early_fail_ms = now_ms + 1500LL;
            } else if (now_ms >= early_fail_ms) {
              wifi_auto_attempts++;
              dhcp_grace_used = false;
              dhcp_wait_started = false;
              early_fail_ms = 0;
              LOG_INF("Wi-Fi auto-connect attempt %d/%d for SSID '%s' (after soft radio reset)...",
                      wifi_auto_attempts, WIFI_MAX_AUTO_ATTEMPTS, ssid_local);
              int conn_rc = wifi_sntp_connect_ex(ssid_local, psk_local, true);
              if (conn_rc == -EINVAL) {
                wifi_auto_halted = true;
                next_wifi_retry_ms = 0;
              } else {
                next_wifi_retry_ms = k_uptime_get() + 15000LL;
              }
            }
          } else {
            wifi_auto_halted = true;
            dhcp_grace_used = false;
            dhcp_wait_started = false;
            early_fail_ms = 0;
            next_wifi_retry_ms = 0;
            if (err != WIFI_ERR_DHCP_TIMEOUT) {
              LOG_INF("Wi-Fi auto-connect stopped after %d attempts; diagnosing '%s'...",
                      WIFI_MAX_AUTO_ATTEMPTS, ssid_local);
              wifi_sntp_diagnose_failure(ssid_local);
            }
            wifi_sntp_halt_keep_error();
          }
        } else {
          early_fail_ms = 0;
          if (next_wifi_retry_ms == 0) {
            next_wifi_retry_ms = now_ms + 15000LL;
          } else if (now_ms >= next_wifi_retry_ms) {
            if (!dhcp_grace_used && wst == PROBE_WIFI_WAITING_IP) {
              dhcp_grace_used = true;
              next_wifi_retry_ms = now_ms + 5000LL;
            } else if (wifi_auto_attempts < WIFI_MAX_AUTO_ATTEMPTS) {
              wifi_auto_attempts++;
              dhcp_grace_used = false;
              dhcp_wait_started = false;
              LOG_INF("Wi-Fi auto-connect attempt %d/%d for SSID '%s' (soft radio reset)...",
                      wifi_auto_attempts, WIFI_MAX_AUTO_ATTEMPTS, ssid_local);
              int conn_rc = wifi_sntp_connect_ex(ssid_local, psk_local, true);
              if (conn_rc == -EINVAL) {
                wifi_auto_halted = true;
                next_wifi_retry_ms = 0;
              } else {
                next_wifi_retry_ms = k_uptime_get() + 15000LL;
              }
            } else {
              wifi_auto_halted = true;
              dhcp_grace_used = false;
              dhcp_wait_started = false;
              next_wifi_retry_ms = 0;
              if (wst == PROBE_WIFI_WAITING_IP) {
                wifi_sntp_mark_dhcp_timeout();
                LOG_WRN("Wi-Fi DHCP lease timed out after %d attempts", WIFI_MAX_AUTO_ATTEMPTS);
              } else {
                wifi_sntp_diagnose_failure(ssid_local);
              }
              wifi_sntp_halt_keep_error();
            }
          }
        }
      }
    }

    /* 2. SNTP clock sync: wait until at least 8 seconds after IP connection to avoid burst */
    if (wifi_sntp_is_connected()) {
      if (next_sntp_sync_ms == 0) {
        next_sntp_sync_ms = now_ms + 8000LL;
      } else if (now_ms >= next_sntp_sync_ms) {
        if (wifi_sntp_sync_clock() == 0) {
          /* Resync clock every 6 hours */
          next_sntp_sync_ms = now_ms + (6LL * 3600LL * 1000LL);
        } else {
          /* Retry after 60 seconds if failed */
          next_sntp_sync_ms = now_ms + 60000LL;
        }
      }
    }

    /* 3. Process ESPHome Native API TCP Server (Port 6053) */
    hass_esphome_process();

    /* 4. Process HTTP Web Server for Wireless CSV Log Downloads (Port 80) */
    sd_http_server_process();

    /* 5. Process Automatic Offline Log Sync to Home Assistant */
    hass_log_sync_process();

    /* 6. Process Home Assistant OTA Check / LAN HTTP Pull Requests */
    ota_mgr_process();

    k_msleep(sd_http_server_has_active_stream() ? 5 : 50);
  }
}

K_THREAD_DEFINE(net_hass_tid, NET_THREAD_STACK_SIZE, net_hass_thread_fn, NULL,
                NULL, NULL, NET_THREAD_PRIORITY, 0, 1500);

/* ==========================================================================
 * Main Thread: Hardware Init, 5-Screen LVGL Loop & Power Manager Tick
 * ========================================================================== */
int main(void) {
  LOG_INF("=== Starting CYD + Sensirion SEN69C Unified Air Quality Probe (" APP_FW_VERSION_PADDED ") ===");

  /* 0. Optional LiPo Battery ADC Init & Critical Deep-Sleep Wake Guard */
  (void)battery_mgr_init();
  battery_mgr_check_wakeup_guard();

  /* 1. Load runtime configuration from NVS flash (zero hard-coding) */
  (void)app_settings_init_and_load(&g_cfg);

  /* 1b. Apply Physical Display & Touch Orientation from NVS (3-Way: Vertical / Left / Right) */
  const struct device *display_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
  bool is_landscape = APP_ORIENTATION_IS_LANDSCAPE(g_cfg.orientation);
  enum display_orientation disp_orient = DISPLAY_ORIENTATION_NORMAL;
  const char *orient_str = "Vertical (240x320)";
  if (g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_LEFT) {
    disp_orient = DISPLAY_ORIENTATION_ROTATED_90;
    orient_str = "Landscape Left (320x240)";
  } else if (g_cfg.orientation == APP_ORIENTATION_LANDSCAPE_RIGHT) {
    disp_orient = DISPLAY_ORIENTATION_ROTATED_270;
    orient_str = "Landscape Right (320x240)";
  }
  if (device_is_ready(display_dev)) {
    int rc = display_set_orientation(display_dev, disp_orient);
    LOG_INF("Display orientation set: %s (rc=%d)", orient_str, rc);
  } else {
    LOG_ERR("Display device not ready to set orientation");
  }

  lv_disp_t *disp = lv_disp_get_default();
  if (disp && disp->driver) {
    disp->driver->hor_res = is_landscape ? 320 : 240;
    disp->driver->ver_res = is_landscape ? 240 : 320;
    lv_disp_drv_update(disp, disp->driver);
    LOG_INF("LVGL Display driver updated to %ux%u",
      disp->driver->hor_res, disp->driver->ver_res);
  }

  cyd_touch_set_orientation(g_cfg.orientation);

  /* 2. Initialize Wi-Fi / SNTP, ESPHome Native API Server & HTTP Web Server */
  wifi_sntp_mgr_init();
  hass_esphome_init();
  sd_http_server_init();
  hass_log_sync_init();
  ota_mgr_init();

  /* 3. Initialize MicroSD Card Storage & FATFS */
  (void)sd_logger_init();

  /* 4. Initialize Sensirion SEN69C on CN1 I2C0 (0x6B) */
  (void)sen69c_init(g_cfg.temp_offset_mc);

  /* 5. Initialize Backlight PWM (GPIO21), LDR (GPIO34) & Rear RGB LED */
  (void)power_backlight_init();

  /* 6. Build 5-Screen LVGL Touchscreen Interface on ILI9341 */
  (void)ui_four_screens_init();

  /* 7. Arm ESP32 Hardware Watchdog (WDT0) as final unfreeze failsafe (16s SOC reset) */
  const struct device *wdt_dev = DEVICE_DT_GET(DT_ALIAS(watchdog0));
  int wdt_chan = -1;
  if (device_is_ready(wdt_dev)) {
    struct wdt_timeout_cfg wdt_cfg = {
        .window = { .min = 0U, .max = 8000U }, /* Stage0 INT 8s + Stage1 RESET 8s = 16s */
        .callback = NULL,
        .flags = WDT_FLAG_RESET_SOC,
    };
    wdt_chan = wdt_install_timeout(wdt_dev, &wdt_cfg);
    if (wdt_chan >= 0 && wdt_setup(wdt_dev, 0) == 0) {
      LOG_INF("Hardware WDT0 armed (16s SOC reset guard, chan=%d)", wdt_chan);
    } else {
      LOG_WRN("Hardware WDT0 setup failed (chan=%d)", wdt_chan);
      wdt_chan = -1;
    }
  } else {
    LOG_WRN("Hardware WDT0 device not ready");
  }

  int64_t last_1s_tick = 0;

  while (1) {
    int64_t now = k_uptime_get();
    if (now - last_1s_tick >= 1000) {
      last_1s_tick = now;

      /* Feed hardware WDT0 only when main UI loop is actively ticking */
      if (wdt_chan >= 0) {
        (void)wdt_feed(wdt_dev, wdt_chan);
      }

      /* Confirm newly swapped MCUboot image permanent once healthy (>=15s uptime) */
      ota_mgr_confirm_if_healthy();

      struct sen69c_sample snap;
      struct sensor_history_ring hist_snap;
      /* Non-blocking mutex lock (max 50ms) guarantees main thread never
       * deadlocks */
      if (k_mutex_lock(&g_state_mutex, K_MSEC(50)) == 0) {
        snap = g_latest_sample;
        hist_snap = g_history;
        k_mutex_unlock(&g_state_mutex);

        ui_four_screens_update(&snap, &hist_snap);
        power_backlight_tick_1s(snap.alert_level);
      } else {
        LOG_WRN("UI: g_state_mutex held by another thread, skipping 1s "
                "telemetry snapshot");
        ui_four_screens_update(NULL, NULL);
      }
    } else {
      /* Keep LVGL touch input responsive at ~30 Hz when screen is on */
      ui_four_screens_update(NULL, NULL);
    }

    atomic_set(&s_ui_last_hb_ms32, (atomic_val_t)k_uptime_get_32());
    atomic_set(&s_ui_hb_armed, 1);
    battery_mgr_sleep_and_sample_33ms();
  }

  return 0;
}
