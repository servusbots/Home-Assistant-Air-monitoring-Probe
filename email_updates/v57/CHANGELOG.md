# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v57 (`v057`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v57` (`v057`)  
**Firmware Binary:** `air_probe_v057.bin` (`980,648` bytes, SHA-256: `498901C220BABDAE513580229A8806BDBE8576BA0372014C844A88DFB0E18B79`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + Embedded LVGL v8.3 Graphics Engine  

---

### What's New & Fixed in Version v57

1. **Fixed Rare Single-Poll Float Corruption / Impossible PM1.0 Spike (`BUG-016`):**
   - **Root Cause:** On Zephyr 3.7 ESP32, `CONFIG_CPU_HAS_FPU=y` was enabled with `# CONFIG_FPU is not set` (`CONFIG_FPU_SHARING` disabled). GCC's Xtensa backend emitted hardware FPU instructions (`float.s`, `__divsf3`, `mul.s`, `add.s`, `lsi`, `ssi`) across both the sensor polling thread (priority 5) and the UI/main thread (priority 0). When preempted mid-division during `PM1.0` conversion (`words[0] / 10.0f`), `_restore_context` (`68 B` integer-only BSA) did not restore `f0..f15`, corrupting the IEEE-754 mantissa/exponent bits into non-`0.1` multiples (e.g. `1507.8286 µg/m³`).
   - **Kernel Fix (`app/prj.conf`):** Enabled **`CONFIG_FPU=y`** and **`CONFIG_FPU_SHARING=y`** so all 18 hardware FPU registers (`f0..f15`, `FCR`, `FSR`, `BSA = 140 B`) are saved and restored on every thread switch and IRQ preemption — with **`0 B` net static DRAM growth**.

2. **FPU-Safe Thread Stack Rebalancing (`0 B` Net DRAM Delta):**
   - Accounted for the `+72 B` FPU save frame across preempted stacks while keeping static DRAM strictly unchanged (`99.41%`):
     - `ui_watchdog_tid`: `1024 B → 1536 B` (`+496 B` margin over worst-case `log_panic()` float flush).
     - `logging_stack` (`CONFIG_LOG_PROCESS_THREAD_STACK_SIZE`): `1024 B → 1536 B` (`+512 B` margin on every `5 s` float log).
     - `sensor_poll_tid`: `3072 B → 2560 B` (`>1.7 KB` verified margin).
     - `net_hass_tid`: `5120 B → 4608 B` (`>3.1 KB` verified margin).

3. **Atomic Sensor Decode, Range/Hierarchy Sanity Guards & Raw Hex Diagnostics (`sen69c_driver.c`, `hass_esphome_api.c`):**
   - Decodes all 10 `SEN69C` readings into a temporary local `vals[SENSOR_COUNT]` array and copies to `out_sample->values[]` only after validation succeeds (zero torn snapshots on `-EIO`).
   - Validates `isfinite()`, datasheet physical ranges (`PM 0–1050 µg/m³`, `RH 0–100%`, `Temp -40–125°C`, `VOC/NOx 0–550`, `HCHO 0–5500 ppb`, `CO2 0–45000 ppm`), and PM monotonicity (`PM1.0 ≤ PM2.5 + 2.0`, `PM2.5 ≤ PM4.0 + 2.0`, `PM4.0 ≤ PM10.0 + 2.0`).
   - Logs `SEN69C SANITY REJECT` with rejection reason, channel, parsed PM floats, and all 10 raw `uint16_t` I²C hex words if any frame is ever rejected.
   - Added an `isfinite(value)` publish guard in ESPHome `send_sensor_state_to()` and expanded the `SEN69C LIVE DATA:` UART log to include all 4 PM channels (`PM1`, `PM2.5`, `PM4`, `PM10`).

4. **Clean Version Increment (`v57` / `v057`):**
   - Updated splash screen badge to **`v57`** and boot telemetry banner to **`(v057)`**. All `v56` features (Wi-Fi snap-back fix, soft radio reset, RF stability tuning, diagnostic error codes, HASS Screen Brightness slider, Power Mode/Alerts control, 2-client ESPHome TCP server, IRAM-safe SPI flash cache guard) remain intact.

*(Tracked upstream note: Zephyr 3.7.0 Xtensa `xtensa_asm2_*` does not save/restore the optional Boolean Register `BR` (`b0..b15`); this did not cause the float division corruption and is tracked for a future Zephyr upgrade.)*

---

### Memory, Code Review & Live Hardware Verification
* **Disassembly Proof (`zephyr.elf`):** Verified `wur.fcr`, `wur.fsr`, and `lsi f0..f15` emitted in `_restore_context` (`BSA = 140 B`), and `0x600` (`1,536 B`) allocated for both `ui_watchdog_tid` and `logging_stack`.
* **Independent Adversarial Code Review (`pro`):** **PASS (`0` app-scope P0/P1/P2 defects remaining).**
* **LVGL Font-Metric Verification (`lv_font_montserrat_12.c`):** `ALL_OK = True` (`29/29` checks pass, `0 px` overflow).
* **FLASH Utilization:** `988,516 B / 4,194,048 B` (`23.57%` used)
* **IRAM Utilization (`iram0_0_seg`):** `95,744 B / 235 KB` (`39.79%` used)
* **Static DRAM (`dram0_0_seg`):** `195,456 B / 196,608 B` (`99.41%` used, `1,152 B` free, `0 B` delta vs `v56`)
* **Binary Image (`air_probe_v057.bin`):** `980,648 B` (`SHA-256: 498901C220BABDAE513580229A8806BDBE8576BA0372014C844A88DFB0E18B79`, `0` HIL/selftest strings)
* **Deterministic FPU Preemption Stress Proof:** `400,000 / 400,000` `uint16 / 10.0f` divisions exact (`0` corruptions across `176` forced Priority-0 FPU-churn preemptions).
* **Full Production Regression Suite (Production Probe w/ MicroSD + 1S LiPo + `SEN69C`):**
  - Clean `(v057)` boot, IP acquired in `6.4 s`, `SEN69C (0x6B)` `8` live samples (`Critical_Errors=0`), `333 Hz` LiPo `INSTALLED (100%)`, MicroSD mount & CSV downloads (`171 B` & `172,236 B`), `10/10` HTTP `/logs`, `404` security checks, SNTP clock sync, ESPHome `19` entities + live `PowerMode`/`Alerts`/`Brightness` roundtrips, and USB serial export (`1,092` lines / `540` CSV rows + concurrent `SEN69C`) — **`ALL_REGRESSION_GATES_PASSED = True`**.
* **2-Hour Live Forensic Soak (`7,200.88 s`, UART + ESPHome TCP `6053`):**
  - **`14,140 / 14,140`** raw IEEE-754 `float32` sensor messages (`1,414` samples × `10` channels, `5.093 s` median cadence).
  - **`0`** ULP mismatches, **`0`** non-finite values, **`0`** range violations, **`0`** PM hierarchy violations, **`0`** CRC/I²C errors, **`0`** sanity rejects, **`0`** panics/reboots, **`0`** Wi-Fi disconnects, **`0`** ESPHome reconnects (`verdict=PASS`).
  - Max single-poll step across all 4 PM channels: **`0.20 µg/m³`**.
