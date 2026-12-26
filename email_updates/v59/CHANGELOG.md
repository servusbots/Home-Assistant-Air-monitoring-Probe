# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v59 (`v059`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v59` (`v059`)  
**Bootloader Binary:** `mcuboot_v059.bin` (`51,968` bytes, flash offset `0x1000`, SHA-256: `135565d9052e54097ee5dd4dcb90fdb0bb309e4803c78368e209432a089742aa`)  
**Firmware Binary:** `air_probe_v059.bin` (`1,009,868` bytes, flash offset `0x20000`, SHA-256: `9c7ffcac315ac9205c637f7b90acac54a41ef1ddc1a70507ad66c0b32d5fd328`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + MCUboot (ECDSA-P256) + Embedded LVGL v8.3 Graphics Engine  

> **Wireless Update Ready:** If your probe is already on **`v58`**, update wirelessly via **`http://<probe-ip>/update`** or Home Assistant's midnight **12:00 AM Yes / No** prompt — **no USB cable required!**  
> **Legacy Probes (`v57` or older):** Use `FLASH_AIR_PROBE_v59.bat` once via USB to install MCUboot + `v59` while preserving all saved NVS settings (`0x250000`). Every future update is wireless.

---

### What's New & Fixed in Version v59

1. **Built-In Multi-Probe Tablet & PWA Web Dashboard (`http://<probe-ip>/`, `0 B` Static DRAM):**
   - Embedded directly into ESP32 Flash `.rodata` (`62,641 B` raw → **`18,448 B` gzip-9**), with zero external CDN dependencies and PWA manifest support (**Add to Home screen** on Android tablets).
   - **3 View Modes:**
     - **`Cards`:** Multi-room overview cards with `CO₂`, `PM2.5`, `VOC`, `HCHO`, `Temp`, `Humid`, active Caution/Toxic banners + 1-tap `Silence 1h`, battery/USB indicator, RSSI, and firmware badge.
     - **`Compare`:** Side-by-side multi-probe matrix with EPA `PM2.5` AQI, worst-room highlighting, flush aligned borders, and optional Outdoor column.
     - **`Single`:** Balanced **`5×2` tile grid** for all 10 `SEN69C` sensors, HiDPI **Trend History** chart (**Live 60 min** + **SD Log History** CSV plotter), and full **Probe Controls**.
   - **Multi-Probe Manager (`+ Probes`):** View 1 probe or all probes together; add manually by IP or use **Quick-Scan Local Network** (`/24` subnet discovery); room names persist in browser `localStorage`.
   - **Full Remote Controls (`POST /api/control`):** Brightness slider (`5–100%`), Life-Safety Alerts ON/OFF & `Silence 1h`, Power Mode (`ON` / `Disp OFF` / `OFF`), `°F`/`°C` sync, Orientation (`Portrait` / `Land. R` / `Land. L`), `SEN69C` Fan Clean 10s & SHT4x Heater, plus direct links to `SD Logs` (`/logs`) & `OTA Update` (`/update`).
   - **Outdoor AQI Comparison:** Browser-direct Open-Meteo + Zippopotam lookup by US ZIP code or city/address (no API key, zero ESP32 load).
   - **Alert Chime:** Optional Web Audio alert chime, muted by default.

2. **Non-Blocking `GET /` HTTP Streaming & Concurrency Fix (`BUG-018`):**
   - Replaced blocking `18 KB` `serve_tablet_dashboard()` loop with a single-slot **non-blocking `s_dash_fd` streamer** pumped every `5 ms` on `net_hass_tid`, preventing `NET_BUF_RX` starvation when Home Assistant (`TCP 6053`) and browsers connect simultaneously.
   - Deferred PWA manifest injection by `400 ms` and replaced external favicon lookup with `<link rel="icon" href="data:,">` so Chrome makes only **1 TCP connection** on initial page load.
   - Added pre-response `drain_rx_nonblock()` (`32 × 128 B`), `204` `/favicon.ico`, `300 ms` burst cap, `503` auto-refresh busy fallback, and closing `s_http_listen_fd` + active dashboard stream during OTA uploads.
   - Added `Access-Control-Allow-Private-Network: true` CORS/PNA headers on `OPTIONS` and `POST /api/control` (`Content-Type: text/plain`) for seamless multi-probe cross-origin control.

3. **mDNS DNS-SD & Cross-Thread Safety Hardening:**
   - Fixed Zephyr 3.7 `mdns_responder_set_ext_records()` service registration using unique `g_device_id`, network-byte-order `be16` ports (`6053`/`80`), and RFC 6763 length-prefixed TXT records for both `_esphomelib._tcp` and `_http._tcp`.
   - Converted all 4 UI cross-thread latches (`power_mode`, `brightness`, `alerts`, `temp_unit`) to atomic single-word swaps, added thread-safe `ui_get_alert_snapshot()`, strict Phase 1 validate-before-apply JSON parser (`BUF_CAP=1536`), `app_settings_lock_for_reboot()`, and `BUG-002` warmup timestamp reset on wake (`sen69c_set_measurement_active(true)`).

4. **Clean Version Increment (`v59` / `v059`):**
   - Updated splash screen badge to **`v59`**, boot log banner to **`(v059)`**, and MCUboot sign version to `0.59.0+0`. Preserves all `v58` MCUboot OTA / `BUG-017` freeze protection, `v57` Xtensa FPU/sanity guards, and `v56` Wi-Fi/HASS/battery fixes.

---

### Memory, Code Review & Live Hardware Verification
* **MCUboot (`mcuboot_v059.bin`):** `51,968 B` | `iram_seg`: `38,320 / 40 KB` (`93.55%`) | `dram_seg`: `26,064 / 31,232 B` (`83.45%`)
* **App (`air_probe_v059.bin`):** `1,009,868 B` | `FLASH`: `1,009,652 B` (`24.07%`) | `iram0_0_seg`: `87,552 B` (`36.38%`) | `dram0_0_seg`: **`194,880 B / 192 KB` (`99.12%`)** | `LVGL`: **`5,248 B` free** (`5,188 B` largest chunk)
* **Cleanliness:** `0` `HIL_TEST`, `SELFTEST`, or `STRESS_TEST` strings in production binary.
* **Independent Adversarial Reviews (`pro`):** **PASS** (`0 [P0]`, `0 [P1]`, `0 [P2]`) on both `v59` dashboard/API integration and non-blocking `GET /` streamer.
* **LVGL Font-Metric Verification:** `ALL_OK = True` (`29/29` checks).
* **Live Hardware Verification (Probe 1 / `COM23`):**
  - Fast `0.440 s` `main_app` boot, Wi-Fi connect on attempt `1/2`, `WDT0` armed, `confirmed: true`.
  - Stage 3 `firmware-regression-guard`: **`ALL_REGRESSION_GATES_PASSED = True`** (`18` ESPHome entities + roundtrips OK, `10/10 GET /logs`, `/update=200`, `404` checks, `0` critical errors).
  - Live Chrome (same-origin + cross-origin from `127.0.0.1:8787`): `0` console/network/CORS/PNA errors; `Disp OFF` → `ON` and Brightness `52%` → `100%` verified on live `COM23` UART and physical display.
  - Concurrent `GET /` + `/api/live` while Chrome polled every 5 s and Home Assistant was subscribed on `TCP 6053`: **`6/6 PASS`**, **`0` `Failed to allocate net buffer`**, **`0` HA disconnects**.
