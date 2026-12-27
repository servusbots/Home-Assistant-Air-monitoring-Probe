# SERVUS BOTS — Air Quality Monitoring Probe
## Firmware Release v61 (`v061`) — Official Changelog

**Release Date:** December 2026  
**Version Tag:** `v61` (`v061`)  
**Bootloader Binary:** `mcuboot_v061.bin` (`51,968` bytes, flash offset `0x1000`, SHA-256: `135565d9052e54097ee5dd4dcb90fdb0bb309e4803c78368e209432a089742aa`)  
**Firmware Binary:** `air_probe_v061.bin` (`1,008,542` bytes, flash offset `0x20000`, SHA-256: `d851ff748858a785ac71987894b1d737d05070ca99e947250e48e4404895662a`)  
**Target Board:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R` / CYD Classic Yellow & White CYD Plus `E32R28T`)  
**Target Sensor:** Sensirion `SEN69C-SIN-T` 10-in-1 Environmental Laser Sensor  
**Operating System:** Zephyr RTOS v3.7 LTS + MCUboot (ECDSA-P256) + Embedded LVGL v8.3 Graphics Engine  

> **Recommended Update for ALL `v59` / `v60` Probes:** Fixes the `BUG-019` hourly (`56m 15s`) reboot caused by mDNS DNS-SD stack overflow. Update wirelessly via **`http://<probe-ip>/update`**, the Web Dashboard banner, or Home Assistant **Settings -> Updates** — **no USB cable required!**  
> **Legacy Probes (`v57` or older):** Use `FLASH_AIR_PROBE_v61.bat` once via USB to install MCUboot + `v61` while preserving all saved NVS settings (`0x250000`).

---

### What's Fixed in Version v61

1. **Critical `BUG-019` Fix — Eliminated Hourly / 56m15s Reboots (`v59`/`v60`):**
   - **Root Cause:** In `v59`/`v60`, fixing mDNS DNS-SD (`mdns_responder_set_ext_records()` with big-endian ports) caused Zephyr's `send_sd_response()` (`336 B`) + synchronous multicast TX (`CONFIG_NET_TC_TX_COUNT=0`, `~1,616 B` peak) to run inside the default `1,408 B` `net_socket_service` thread (`service_thread_stack$1`). Whenever Home Assistant's `zeroconf` sent a cache-refresh PTR query (`75% × 4500 s = 56m 15s`, or `120 s` SRV TTL), the `208+ B` downward overflow corrupted the adjacent `logging_stack` and triggered a fatal reboot on the next 5 s sensor log flush.
   - **Fix:**
     - Increased **`CONFIG_NET_SOCKETS_SERVICE_STACK_SIZE=2688`** (`+1,280 B`, leaving `~708–996 B` headroom above worst-case TX/loopback paths).
     - Added `__noinline` to mutually-exclusive HTTP handlers in `sd_http_server.c` and extracted `handle_set_orientation()`, shrinking `sd_http_server_process()`'s stack frame from **`1,776 B` → `368 B`** (`-1,408 B`).
     - Rebalanced `NET_THREAD_STACK_SIZE = 3712` and `WATCHDOG_THREAD_STACK_SIZE = 1152` so total `dram0_0_seg` remains at **`194,880 B / 192 KB (99.12%)`** — exact `v60` parity safely under the `BUG-018` DRAM cliff.

2. **Clean Version Increment (`v61` / `v061`):**
   - Updated splash screen badge to **`v61`**, boot log banner to **`(v061)`**, and MCUboot sign version to `0.61.0+0`. Includes all `v60` Web GUI auto-update banner + `Skip vXX` + hardened zero-`jq` HA updater, `v59` Tablet Dashboard / `BUG-018` non-blocking streaming, `v58` MCUboot OTA / `BUG-017` freeze protection, `v57` FPU/sanity guards, and `v56` Wi-Fi/HASS/battery fixes.

---

### Memory, Code Review & Live Verification
* **MCUboot (`mcuboot_v061.bin`):** `51,968 B` | flash offset `0x1000`
* **App (`air_probe_v061.bin`):** `1,008,542 B` | `FLASH`: `1,008,328 B` (`24.04%`) | `iram0_0_seg`: `87,552 B` (`36.38%`) | `dram0_0_seg`: **`194,880 B / 192 KB` (`99.12%`)**
* **Stack Allocation (`nm -S`):** `service_thread_stack$1 = 2,688 B` | `net_hass_tid = 3,712 B` | `ui_watchdog_tid = 1,152 B` | `logging_stack = 1,536 B`
* **Cleanliness:** `0` `HIL_TEST`, `SELFTEST`, or `STRESS_TEST` strings in production binary.
* **Independent Adversarial Review (`pro`):** **`VERDICT: PASS`** (`0 [P0]`, `0 [P1]`, `0 [P2]`).
* **Live Hardware Verification (Probe 1 Wireless OTA + mDNS Hammer):**
  - Wireless MCUboot OTA `v60 -> v61` completed and self-confirmed in 33 s (`confirmed: true`, `bat_present: false`, `error: ''`).
  - **20-query live mDNS DNS-SD hammer** (`224.0.0.251:5353`): Probe 1 actively sent **`24` DNS-SD `RESP` packets** (`9× _http._tcp`, `10× _esphomelib._tcp`), followed by unbroken monotonic uptime (`33 s -> 76 s -> 128 s`), **`0` reboots**, and **`0` Home Assistant `unavailable` blips**.
  - Exact gzip match `20,378 B`, concurrent `6/6` pairs (`GET /` + `/api/live` all `200`), all 7 route/security checks passed.
