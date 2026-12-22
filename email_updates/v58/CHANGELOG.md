# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v58 (`v058`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v58` (`v058`)  
**Bootloader Binary:** `mcuboot_v058.bin` (`51,968` bytes, flash offset `0x1000`, SHA-256: `135565D9052E54097EE5DD4DCB90FDB0BB309E4803C78368E209432A089742AA`)  
**Firmware Binary:** `air_probe_v058.bin` (`1,002,762` bytes, flash offset `0x20000`, SHA-256: `4643136116A257F2AFC779AFE5C9913335D73250B9B9E908F196852C910A8F55`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + MCUboot (ECDSA-P256) + Embedded LVGL v8.3 Graphics Engine  

> **One-Time USB Bootstrap:** Probes on `v57` or older require **one final USB flash** via `FLASH_AIR_PROBE_v58.bat` to install MCUboot while preserving all saved NVS settings (`0x250000`). Every update from **`v59` onward** is **100% wireless**!

---

### What's New & Fixed in Version v58

1. **MCUboot Dual-Slot Signed OTA with Automatic Rollback (`app/src/ota/ota_mgr.{h,c}`, `app/sysbuild/`):**
   - Configured a safe 4 MB dual-slot partition table preserving NVS settings at `0x250000` (`24 KB`):
     - `boot_partition`: `0x001000` (`124 KB`)
     - `slot0_partition`: `0x020000` (`1,600 KB`)
     - `scratch_partition`: `0x210000` (`256 KB`)
     - `storage_partition`: `0x250000` (`24 KB`, untouched across updates)
     - `slot1_partition`: `0x260000` (`1,600 KB`)
   - Enforces **ECDSA-P256** cryptographic signature verification in MCUboot plus MCUboot magic (`0x96F3B83D`) and **SHA-256** integrity checking during streaming upload.
   - Boots new updates in **`BOOT_UPGRADE_TEST`** mode and confirms them permanent only after running cleanly for **15 seconds** inside `main()`. If power drops or a crash occurs before confirmation, MCUboot **automatically rolls back** to the previous working firmware slot.
   - Blocks OTA on optional 1S LiPo battery below **`30%`** (and `< 3.70 V`) to protect against mid-write power loss.

2. **Standalone Web OTA Portal — No Home Assistant Required (`app/src/net/sd_http_server.c`):**
   - Added **`GET /update`** (browser-assisted GitHub release checker + live progress bar + **`Manual Offline Upload (.bin)`** fallback), **`GET /api/ota/status`**, and **`POST /api/ota`** (with strict header length validation, magic check, and SHA-256 verification).
   - Linked directly from the `http://<probe-ip>/logs` web dashboard. Zero heavy TLS needed on the ESP32.

3. **Home Assistant Native API v1.10 `Update` Entity & Midnight 12 AM Yes/No Package:**
   - Added ESPHome Native API v1.10 `Update` entity (`116/117/118`, object ID `air_probe_firmware`, key `0x80000101`) bringing totals to **18 core entities** (**20 total** with optional LiPo Battery Level & Voltage).
   - Paired with `home_assistant/air_probe_ota_package.yaml`: polls `ota/manifest.json` every night at **12:00 AM**, sends an actionable **Yes / No** notification, validates SHA-256 before LAN pull, defers probes with active Caution/Toxic alerts, and persists **No (Skip Version)** across Home Assistant restarts until the next release.

4. **Hard UI Freeze Fix (`BUG-017`) & Multi-Layer Freeze Protection:**
   - **Root Cause:** Pre-creating the hidden OTA modal pushed LVGL free heap down to `2,556 B` (`1,748 B` max block), causing `LV_ASSERT_MALLOC` to trap in an infinite `while(1);` loop inside priority-`0` `main()` and starving the priority-`4` watchdog.
   - **Fixes:**
     - Converted the OTA modal (`s_popup_ota`) to lazy create/delete with NULL guards (`ui_four_screens.c`).
     - Expanded LVGL memory pool to **`38 KB`** (`CONFIG_LV_Z_MEM_POOL_SIZE=38912`) — **`5,508 B` free / `4,732 B` max block** baseline (`2.7×` larger contiguous block).
     - Redirected `LV_ASSERT_HANDLER` to `k_panic()` (`app/include/lv_assert_panic.h`, `56` assert sites verified, `0` infinite loops).
     - Elevated cooperative watchdog to priority **`-1`** with atomic wrap-safe 32-bit heartbeat so it preempts `main()`.
     - Enabled ESP32 hardware watchdog **`wdt0`** (`16 s` SOC reset fed inside `main()`'s 1 s loop).
     - Moved Screen 5 `Export SD Logs to USB` off the UI thread onto `sd_logger_tid` (priority `9`), scoped `sen69c_spi3_bus_lock()` per iteration in FIFO cleanup, and made critical-battery Wi-Fi disconnect non-blocking.

5. **Clean Version Increment (`v58` / `v058`):**
   - Updated splash screen badge to **`v58`** and boot telemetry banner to **`(v058)`**. Preserves all `v57` Xtensa FPU/sanity guards and `v56` Wi-Fi/HASS/battery fixes.

---

### Memory, Code Review & Live Hardware Verification
* **MCUboot (`mcuboot_v058.bin`):** `51,968 B` | `iram_seg`: `38,320 / 40 KB` (`93.55%`) | `dram_seg`: `26,064 / 31,232 B` (`83.45%`)
* **App (`air_probe_v058.bin`):** `1,002,762 B` | `FLASH`: `1,002,548 B` | `iram0_0_seg`: `87,296 B` (`36.28%`) | `dram0_0_seg`: `194,752 B / 192 KB` (`99.06%`)
* **Cleanliness:** `0` `HIL_TEST`, `UI_STRESS`, `STRESS_TEST`, or `TEST_TRIGGER` strings in production binary.
* **Independent Adversarial Reviews (`pro`):** **PASS** (both OTA architecture/security and `BUG-017` freeze fix).
* **LVGL Font-Metric Verification:** `ALL_OK = True` (`29/29` checks) + OTA modal fonts verified (`max 171.94 / 204 px`).
* **Hardware OTA & Rollback Proof (Unit 2):**
  - Negative security tests: bad magic → `400`, oversized 65-char `X-SHA256` → `400`, wrong `X-SHA256` → `400 SHA-256 checksum mismatch`.
  - Wireless Web OTA swap (`27.5 s`, `0` missed `SEN69C` polls) → confirmed permanent.
  - Unbrickable Auto-Rollback: unconfirmed `TEST-PENDING` image rebooted and automatically reverted to previous `CONFIRMED` slot.
* **Live UI Stress & Non-Regression Proof:**
  - All 5 screens × 3, all 6 Screen 3 cards, long-press modal, keyboard, dropdowns × 3, 3× lazy OTA create/delete (`5,324 B` free / `4,508 B` max block afterward) — `0` freezes or crashes.
  - Previous alert/banner fixes (`BUG-006` AQI 51 match, `BUG-007` independent 60 m VOC silence + CO₂ toxic alert) verified **`PASS`**.
  - Full regression suite: **`ALL_REGRESSION_GATES_PASSED = True`** (`WDT0=1`, `LVGL=5,508 B`, `20` ESPHome entities + live roundtrips, `10/10 /logs`, CSV downloads, `/update=200`, `confirmed:true`, `SEN69C` 0 errors, LiPo `100%`, SNTP, async USB export `545` rows).
