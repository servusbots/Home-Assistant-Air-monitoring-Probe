# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v60 (`v060`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v60` (`v060`)  
**Bootloader Binary:** `mcuboot_v060.bin` (`51,968` bytes, flash offset `0x1000`, SHA-256: `135565d9052e54097ee5dd4dcb90fdb0bb309e4803c78368e209432a089742aa`)  
**Firmware Binary:** `air_probe_v060.bin` (`1,009,864` bytes, flash offset `0x20000`, SHA-256: `152c5b475700087f2d35890e10b78d1a26780533856d2a4509963b2b60136236`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + MCUboot (ECDSA-P256) + Embedded LVGL v8.3 Graphics Engine  

> **Wireless Update Ready:** If your probe is already on **`v58` or `v59`**, update wirelessly via **`http://<probe-ip>/update`**, the new Web Dashboard banner, or Home Assistant's **Settings -> Updates** / midnight **12:00 AM Yes / No** prompt — **no USB cable required!**  
> **Legacy Probes (`v57` or older):** Use `FLASH_AIR_PROBE_v60.bat` once via USB to install MCUboot + `v60` while preserving all saved NVS settings (`0x250000`).

---

### What's New & Fixed in Version v60

1. **Web GUI Auto-Update Banner + `Skip vXX` + `Check Firmware Updates` (`http://<probe-ip>/`, `0 B` Static DRAM):**
   - Built-in dashboard automatically checks GitHub `ota/manifest.json` directly from your browser every 12 hours (`69,827 B` raw -> **`20,378 B` gzip-9** in Flash `.rodata`, `0` ESP32 load).
   - Displays a purple **Firmware Update Available (`vXX`)** banner showing every outdated monitored probe (`Name (v58 -> v60)`), release notes, direct **`Update <Room>`** buttons linking to `/update`, and a **`Skip vXX`** button persisted in browser `localStorage` until the next release arrives.
   - Highlights the `Single` view Utilities button as **`OTA Update (vXX!)`** whenever a probe is outdated (even if the banner was skipped).
   - Added **`Check Firmware Updates`** button inside **`+ Probes`** to force a fresh check and un-skip any dismissed version (only un-skips after a valid fetch succeeds).
   - Hardened `isValidManifest()` validation (`version == tag`, `65536 <= size <= 1638400`, safe filename `< 64 B`, 64-hex SHA-256), `parseFwNum()`, negative cache-age guard, `#otaBar` touch-hold guard + DOM memoization, and mobile wrapping.

2. **Hardened Home Assistant Midnight OTA Package (`home_assistant/air_probe_ota_package.yaml`):**
   - Replaced `jq` dependency with portable **Python 3** (zero external CLI requirements), bounded reads, strict schema validation (`65536 <= size <= 1638400`, ASCII `notes <= 95 B`, `< 900 B` total for ESP32 `OTA_MANIFEST_MAX_LEN = 1024U`), symlink refusal, and atomic `fsync` + `os.replace()`.
   - Smart config path detection: checks `<cwd>/configuration.yaml` -> `/config/configuration.yaml` -> `~/.homeassistant/www/air_probe_ota` (fixes Android/Termux proot environments where `/config` exists as a non-HA mount point).
   - Single-source `rest:` sensor reads `http://127.0.0.1:8123/local/air_probe_ota/manifest.json` to eliminate dual-source GitHub CDN cache skew.
   - Added **`script.air_probe_ota_check_now`** (called nightly at `00:00:00` or manually) that pre-stages the verified `.bin` when outdated and calls `homeassistant.update_entity` on every probe `update.*` entity so **Settings -> Updates** flips immediately from *Up to date* to **Update available** — **without auto-installing**.
   - Hardened **`script.air_probe_ota_install_all`** and Yes/No consent handlers (`continue_on_error: true` on `update.install` loop, `notified_version` mismatch re-prompt on `YES`, prefers `notified_version` on `NO`, tracks `skipped_unknown`, dismisses desktop notice only after staging succeeds).

3. **Clean Version Increment (`v60` / `v060`):**
   - Updated splash screen badge to **`v60`**, boot log banner to **`(v060)`**, and MCUboot sign version to `0.60.0+0`. Preserves all `v59` Tablet Dashboard / `BUG-018` non-blocking HTTP streaming / mDNS fixes, `v58` MCUboot OTA / `BUG-017` freeze protection, `v57` FPU/sanity guards, and `v56` Wi-Fi/HASS/battery fixes.

---

### Memory, Code Review & Live Verification
* **MCUboot (`mcuboot_v060.bin`):** `51,968 B` | flash offset `0x1000`
* **App (`air_probe_v060.bin`):** `1,009,864 B` | `FLASH`: `1,009,648 B` (`24.07%`) | `iram0_0_seg`: `87,552 B` (`36.38%`) | `dram0_0_seg`: **`194,880 B / 192 KB` (`99.12%`)**
* **Cleanliness:** `0` `HIL_TEST`, `SELFTEST`, or `STRESS_TEST` strings in production binary.
* **Independent Adversarial Review (`pro`):** **`VERDICT: PASS`** (`0 [P0]`, `0 [P1]`, `0 [P2]`).
* **LVGL Font-Metric Verification:** `ALL_OK = True` (`29/29` checks).
* **Live Hardware Verification (Probe 1 OTA + S22 HA):**
  - Wireless MCUboot OTA `v59 -> v60` completed and self-confirmed in 33 s (`confirmed: true`, `bat_present: false`, `error: ''`).
  - Live `GET /api/live`: `v60`, `valid=True`, finite monotonic PM `[0.3, 0.4, 0.5, 0.5]`, `CO2=711`.
  - Exact gzip match `20,378 B`, concurrent `6/6` pairs (`GET /` + `/api/live` all `200`), all 7 route/security checks passed.
