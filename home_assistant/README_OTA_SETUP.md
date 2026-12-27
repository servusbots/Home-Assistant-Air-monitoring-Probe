# Home Assistant Midnight OTA Setup Guide

This package adds automatic nightly **12:00 AM** update checks against the public GitHub repository with an interactive **Yes / No** prompt and native **Settings → Updates** integration:

- Uses portable **Python 3** (zero `jq` or external CLI dependencies required).
- Auto-detects `<cwd>/www/air_probe_ota` (when `configuration.yaml` is in `cwd`), `/config/www/air_probe_ota` (Home Assistant OS / Docker), or `~/.homeassistant/www/air_probe_ota` (both `/root/.homeassistant` and non-root `/home/<user>/.homeassistant` installs).
- At **12:00 AM** (or when running `script.air_probe_ota_check_now`), Home Assistant fetches `ota/manifest.json`, validates version/tag/filename/size (`<= 1,638,400 B`)/SHA-256/ASCII notes (`<= 95 B`), **pre-stages** the signed `.bin` when any online probe is outdated, and calls `homeassistant.update_entity` on every probe `update.*` entity so **Settings → Updates** flips immediately from *Up to date* to **Update available** — **without auto-installing**.
- **YES** (or clicking **Install** in **Settings → Updates**) tells each eligible probe (status `Good` when using `script.air_probe_ota_install_all`) to pull and flash the verified `.bin` over your local LAN HTTP on port `8123` (zero TLS needed on the ESP32).
- **NO** stores the **notified** version tag in `input_text.air_probe_ota_skipped_version` so Home Assistant stays silent until the **next** firmware release arrives. Ignored prompts repeat nightly at 12:00 AM.

## Installation

1. Copy [`air_probe_ota_package.yaml`](./air_probe_ota_package.yaml) to `/config/packages/air_probe_ota_package.yaml` (or `~/.homeassistant/packages/air_probe_ota_package.yaml`).
2. Ensure `configuration.yaml` loads packages:
   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```
3. In `air_probe_ota_package.yaml`, replace:
   - `notify.notify` with your preferred mobile app service (e.g., `notify.mobile_app_pixel_9`).
   - `update.air_probe_firmware` under `probes:` and `probe_map:` with each of your probe update entities and matching `air_quality_status` sensors (found under **Settings → Devices & Services → ESPHome**).
4. Validate config (`hass --script check_config`) and restart Home Assistant.
5. *(Optional immediate test)* Run **Developer Tools → Actions → `script.air_probe_ota_check_now`**.

## Non-HASS Users (Standalone Web Dashboard & OTA)

Probes **without** Home Assistant automatically check GitHub for updates right inside the built-in Web Dashboard (`http://<probe_ip>/`) and display a non-intrusive **Update Available** banner with a **`Skip vXX`** button (saved in your browser until the next release) and a **`Check Firmware Updates`** button inside **`+ Probes`**.

To install wirelessly:
1. Click the banner link or open `http://<probe_ip>/update` on your local Wi-Fi.
2. Tap **Download & Install** (your browser fetches the signed release from GitHub and streams it to the probe with a live progress bar).
3. Offline fallback: use **Manual Offline Upload (.bin)** on the same page.

## Safety & Automatic Rollback

- Every OTA image is signed with **ECDSA-P256** and checked by MCUboot at boot.
- Updates run in **test-swap mode** — if a new firmware crashes or fails to run cleanly for 15 seconds, MCUboot **automatically rolls back** to the previous working version.
- Existing probes on `v57` or older require **one final USB flash (`v58` or newer)** to install MCUboot; probes already on `v58` or newer update 100% wirelessly.
