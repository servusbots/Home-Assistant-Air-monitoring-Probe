# Home Assistant Midnight OTA Setup Guide

This package adds automatic nightly **12:00 AM** update checks against the public GitHub repository with an interactive **Yes / No** prompt:

- **YES** downloads the MCUboot-signed firmware into `/config/www/air_probe_ota/`, verifies its **SHA-256** checksum, and tells each outdated probe to pull and flash it over your local LAN (zero TLS needed on the ESP32).
- **NO** stores that version tag in `input_text.air_probe_ota_skipped_version` so Home Assistant stays silent until the **next** firmware release arrives.

## Installation

1. Copy [`air_probe_ota_package.yaml`](./air_probe_ota_package.yaml) to `/config/packages/air_probe_ota_package.yaml`.
2. Ensure `configuration.yaml` loads packages:
   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```
3. In `air_probe_ota_package.yaml`, replace:
   - `notify.notify` with your preferred mobile app service (e.g., `notify.mobile_app_pixel_9`).
   - `update.air_probe_firmware` under `probes:` with each of your probe update entities (found under **Settings → Devices & Services → ESPHome**).
4. Ensure `curl` and `jq` are installed in Home Assistant (included by default in Home Assistant OS).
5. Restart Home Assistant (or reload packages/automations).

## Non-HASS Users (Standalone Web OTA)

Probes **without** Home Assistant can update wirelessly from any phone or computer browser:
1. Open `http://<probe_ip>/update` on your local Wi-Fi.
2. Tap **Download & Install** (your browser fetches the signed release from GitHub and streams it to the probe with a live progress bar).
3. Offline fallback: use **Manual Offline Upload (.bin)** on the same page.

## Safety & Automatic Rollback

- Every OTA image is signed with **ECDSA-P256** and checked by MCUboot at boot.
- Updates run in **test-swap mode** — if a new firmware crashes or fails to run cleanly for 15 seconds, MCUboot **automatically rolls back** to the previous working version.
- Existing probes on `v57` or older require **one final USB flash (`v58`)** to install MCUboot; every update from `v59` onward is 100% wireless.
