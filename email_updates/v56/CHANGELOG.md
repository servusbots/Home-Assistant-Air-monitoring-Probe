# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v56 (`v056`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v56` (`v056`)  
**Firmware Binary:** `air_probe_v056.bin` (`980,216` bytes, SHA-256: `B64336E48FEC543CB7D5EE25894A9D15EA618692AB858DCB05D85944B1613E45`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + Embedded LVGL v8.3 Graphics Engine  

---

### What's New & Fixed in Version v56

1. **Fixed Wi-Fi `"Save & Join"` 1–2s Snap-Back to `"Disconnected"` & Swallowed Join Errors:**
   - **Real Failure Reporting:** Zephyr 3.7 reports failed `esp_wifi_connect()` attempts via `NET_EVENT_WIFI_DISCONNECT_RESULT` (`status == -1`) rather than `NET_EVENT_WIFI_CONNECT_RESULT`. `wifi_sntp_mgr.c` now transitions failed joins to `PROBE_WIFI_ERROR` (red button on Screen 4) instead of silently showing gray `"Disconnected"`.
   - **Eliminated 1-Second UI Race:** Screen 4 now marks `PROBE_WIFI_CONNECTING` immediately before queuing `wifi_sntp_request_connect()`, skips the dead `950 ms` disconnect wait when already unassociated, reads/trims SSID whitespace before holding `g_state_mutex`, enforces textarea `max_length` (`32`/`64`), uses `"Joining..."` in Landscape, and tracks dirty error updates by integer enum code.

2. **Automatic Software Radio Reset & RF Stability Tuning (Fixes Wedged Radio Without Unplugging):**
   - Added `wifi_radio_soft_reset()` (`esp_wifi_stop()` → `120 ms` → `esp_wifi_set_mode(ESP32_WIFI_MODE_STA)` → `esp_wifi_start()` → poll `WIFI_STATE_DISCONNECTED` → apply RF tuning), replicating a 10-second unplug/replug automatically in `~176 ms`.
   - Explicitly sets **`WIFI_PS_NONE`** (disables flaky modem sleep) and caps max TX power at **`18.0 dBm`** (`72` quarter-dBm vs `20 dBm` default) to reduce CYD 3.3V AMS1117 LDO droop during association bursts.
   - Reduced DHCPv4 initial delay (`CONFIG_NET_DHCPV4_INITIAL_DELAY_MAX=4`) and armed a fresh `18 s` DHCP lease window upon entering `PROBE_WIFI_WAITING_IP`.

3. **Clear Screen 4 Wi-Fi Diagnostic Error Reasons (Safe Zephyr Scan):**
   - After 2 failed attempts (strict 2-attempt cap preserved; `-EINVAL` fast-fails without pointless reset), a safe `NET_REQUEST_WIFI_SCAN` (executed strictly after `WIFI_STATE_DISCONNECTED`, with tri-state `1/0/-1` handling) classifies and displays the exact cause on Screen 4:
     - **`AP Not Found`** — SSID not visible on 2.4 GHz.
     - **`Auth/Pwd Fail`** — AP visible on 2.4 GHz, handshake/password rejected.
     - **`WPA3 Not Supp.`** — AP requires WPA3-only (`CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE` remains off to preserve ESP32 DRAM headroom).
     - **`DHCP Timeout`** — Associated to AP, but no IPv4 lease received.
     - **`Connect Failed`** — Generic or aborted link/scan failure.

4. **Thread Serialization & Hardening:**
   - Serialized Wi-Fi control transitions via `s_wifi_ctrl_mutex`, converted `s_ignore_disc_events` to an `atomic_inc`/`atomic_dec` refcount, added non-blocking `wifi_sntp_request_disconnect()` / `wifi_sntp_mark_disconnected()` for `POWER_MODE_OFF` and UI SSID-clear paths, guarded `main.c` against `g_state_mutex` timeouts, preserved `WIFI_ERR_DHCP_TIMEOUT`, and aborted diagnosis/halt if a user taps `Save & Join` mid-scan.

5. **Clean Splash Badge & Version Increment:**
   - Updated splash screen badge to **`v56`** and boot telemetry banner to **`(v056)`**. All `v55` features (HASS Screen Brightness slider, Power Mode/Alerts control, 2-client ESPHome TCP server, IRAM-safe SPI flash cache guard) remain intact.

---

### Memory & Hardware Verification
* **Code Review:** **PASS (`0` P0/P1/P2 defects)**
* **LVGL Font-Metric Verification (`lv_font_montserrat_12.c`):** `ALL_OK = True` (`29/29` checks pass, including all 16 new Screen 4 LS/PT Wi-Fi status strings, `0 px` overflow).
* **FLASH Utilization:** `987,468 B / 4,194,048 B` (`23.54%` used)
* **IRAM Utilization (`iram0_0_seg`):** `95,488 B / 235 KB` (`39.68%` used)
* **Static DRAM (`dram0_0_seg`):** `195,456 B / 196,608 B` (`99.41%` used, `1,152 B` free, `0 B` overflow)
* **Binary Image (`air_probe_v056.bin`):** `980,216 B` (`SHA-256: B64336E48FEC543CB7D5EE25894A9D15EA618692AB858DCB05D85944B1613E45`, `0` HIL/selftest strings)
* **LVGL Heap (`lvgl_heap_mem` 36 KB Pool):** `3,176 B` free (`29,996 B` allocated)
* **Wi-Fi State-Machine Hardware Verification:**
  - `TEST1 PASS`: Forced soft radio reset (`~176 ms`), `PS=NONE (rc=0)`, `max_tx=18.0dBm (rc=0)`, DHCP IPv4 lease acquired, ESPHome `:6053` + HTTP `:80` active (`eth_esp32_rx` preserved).
  - `TEST2 PASS`: `NonExistent_V56_Test_AP` → immediate `state=1`, 2 attempts + soft reset, scan saw `4` APs (missing) → `state=4`, `'AP Not Found'`, held silent `20 s` (`0` retries).
  - `TEST3 PASS`: `<Test_2.4GHz_AP>` + wrong password → 2 attempts + soft reset, scan found `ch=9, rssi=-53 dBm, sec=1` → `state=4`, `'Auth/Pwd Fail'`.
  - `TEST4 PASS`: Restored `<Test_2.4GHz_AP>` → immediate `state=1` → soft reset → associated in `42 ms`, DHCP IPv4 lease acquired in `1.1 s`, continuous `SEN69C LIVE DATA` (`0` CRC/I²C errors).
* **Production Regression Verification:**
  - Clean `(v056)` boot, IP acquired in **`7.6 s`**, `SEN69C (0x6B)` `8` live samples (`0` critical/CRC/I²C/panic errors), `333 Hz` `NO BATTERY (0%)`, SNTP clock sync (`pool.ntp.org`), ESPHome **`17` entities** + live `PowerMode`/`Alerts`/`Brightness=100%` roundtrips, `10/10` HTTP `GET /logs` `200 OK`, and `404` traversal/missing security checks (`ALL_REGRESSION_GATES_PASSED = True`).
