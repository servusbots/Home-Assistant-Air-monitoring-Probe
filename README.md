# Servus Bots — Home Assistant Air Quality Monitoring Probe

> **Latest Firmware:** `v61` (`v061`) — [**Download `v60.zip` (All-in-One Bundle + Manual)**](https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe/raw/main/email_updates/v61.zip) | Browse [`email_updates/v61/`](./email_updates/v61/)   (fixes the v59/v60 56-min mDNS reboot bug!) (Release v61: Fix hourly (56m15s) mDNS DNS-SD stack overflow reboot (BUG-019))
> **Tablet / Browser Dashboard (No HA Required):** Open **`http://<probe-ip>/`** on any Android tablet, phone, or PC browser (PWA installable!)  
> **Wireless OTA Feed (`v59+`):** [`ota/manifest.json`](https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe/raw/main/ota/manifest.json) | [HA Midnight 12 AM Yes/No Package](./home_assistant/air_probe_ota_package.yaml)  
> **Operating System & UI:** Zephyr RTOS (`v3.7.0 LTS`) + Embedded LVGL (`v8.3`)  
> **Microcontroller:** Dual-Core `ESP32` (`ELEGOO 2.8" ESP32-2432S028R` Yellow CYD & White CYD Plus `E32R28T`)  
> **Display & Touch:** 2.8" `ILI9341` TFT LCD (`320×240`) + `XPT2046` Resistive Touchscreen  
> **Sensor Module:** Sensirion `SEN69C-SIN-T` (10-Channel Particulate, Gas, Temp & Humidity Module)  
> **Smart Home Integration:** Broker-Free ESPHome Native API (`TCP Port 6053` + mDNS Auto-Discovery)

---

## Repository Contents

```text
├── app/                   # Complete Zephyr RTOS C firmware source code, sysbuild & overlays
├── west.yml               # Zephyr West workspace manifest (v3.7.0 + MCUboot)
├── ota/                   # Signed OTA feed (manifest.json + air_probe_v061_ota.bin)
├── home_assistant/        # Optional midnight 12:00 AM Yes/No OTA auto-updater package
├── BOM.md                 # Complete Bill of Materials (parts, Digi-Key P/Ns, battery size, M3 screws)
├── WIRING_GUIDE.md        # Beginner-friendly (age 9+) wiring & 10 kΩ pull-up mod guide
├── wiring/                # High-resolution wiring diagram (PNG & SVG)
├── email_updates/
│   ├── v61.zip            # All-in-one v61 download bundle (MCUboot + firmware + flasher + manual)
│   ├── v61/               # Browsable unpacked v61 firmware, 1-click USB flasher, log offloader & manual
│   ├── v60.zip            # Previous v60 all-in-one download bundle
│   ├── v60/               # Previous v60 release archive
│   ├── v59.zip            # Previous v59 all-in-one download bundle
│   ├── v59/               # Previous v59 release archive
│   ├── v58.zip            # Previous v58 all-in-one download bundle
│   ├── v58/               # Previous v58 release archive
│   ├── v57.zip            # Previous v57 all-in-one download bundle
│   ├── v57/               # Previous v57 release archive
│   └── v56/               # Previous v56 release archive
├── enclosure 1/           # Compact Landscape Desktop Enclosure (AP242 .step, editable .sc, renders)
├── enclosure 7/           # Dual-Orientation 20°/15° Enclosure w/ 1S LiPo Bay (AP242 .step, editable .sc, renders)
└── README.md              # This guide
```

---

## Built-In Multi-Probe Tablet & Browser Dashboard (`v59+`, No Home Assistant Required)

Open **`http://<probe-ip>/`** directly in Chrome on any Android tablet, phone, or computer on your local Wi-Fi (tap **Add to Home screen** in Android Chrome for full-screen PWA app mode):
- **3 View Modes:** `Cards` (all probes summary), `Compare` (side-by-side table with worst-room highlighting + outdoor column), and `Single` (balanced `5×2` all-10-sensor tiles + Live 60-min & SD Log CSV trend history charts).
- **Multi-Probe Manager (`+ Probes`):** Add multiple probes manually or run **Scan Network** (`/24` subnet discovery) to view 1 or all probes together.
- **Full Remote Controls:** Brightness slider, Alerts ON/OFF & Silence 1h, Power Mode (`ON` / `Disp OFF` / `OFF`), `°F`/`°C` sync, Orientation, Fan Clean 10s, SHT4x Heater, plus direct links to `/logs` and `/update`.
- **Outdoor AQI Compare:** Browser-direct Open-Meteo lookup by US ZIP code or city/address (no API key, zero ESP32 load).

---

## Quick 1-Click Firmware Update (`v61`)

- **Already on `v58`, `v59`, or `v60`?** Update **100% wirelessly** via **`http://<probe-ip>/update`** or Home Assistant's **midnight 12:00 AM Yes / No** prompt — **no USB cable needed!**
- **On `v57` or older (One-Time USB Bootstrap):**
  1. Download the complete all-in-one bundle: [**`email_updates/v61.zip`**](https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe/raw/main/email_updates/v61.zip).
     > **Important:** Do **not** download only `FLASH_AIR_PROBE_v61.bat` by itself — the flasher requires `esptool.exe`, `flash_v61.ps1`, `mcuboot_v061.bin`, and `air_probe_v061.bin` in the same extracted folder to work.
  2. Right-click **`v61.zip`** → **Extract All...** into a folder on your Windows PC.
  3. Plug your Air Quality Monitoring Probe into your Windows PC using a USB-C data cable.
  4. Inside the extracted folder, double-click **`FLASH_AIR_PROBE_v61.bat`** (or right-click `flash_v61.ps1` → *Run with PowerShell*).
  5. The standalone flasher automatically detects your probe's COM port and flashes both the **MCUboot dual-slot bootloader (`0x1000`)** and **signed `v61` firmware (`0x20000`)**. Your saved Wi-Fi credentials, timezone, brightness, orientation, and Home Assistant settings in NVS flash (`0x250000`) are preserved.

### Wireless OTA Updates (`v59+` — No USB Cable Required)

Once `v58` is installed, every future update is **100% wireless** with **ECDSA-P256** signature checks, **SHA-256** verification, and **15-second automatic rollback protection**:

- **Without Home Assistant (Standalone Browser Portal):** Open **`http://<probe_ip>/update`** on your local Wi-Fi. Your browser automatically checks GitHub, lets you click **`Download & Install vXX`** with a live progress bar, or accepts a manual `.bin` upload offline.
- **With Home Assistant (Midnight 12:00 AM Yes / No Prompt):** Copy [`home_assistant/air_probe_ota_package.yaml`](./home_assistant/air_probe_ota_package.yaml) to `/config/packages/` (or `~/.homeassistant/packages/`, zero `jq` needed — portable Python 3; see [`README_OTA_SETUP.md`](./home_assistant/README_OTA_SETUP.md)). Every night at 12:00 AM (or via `script.air_probe_ota_check_now`), Home Assistant refreshes **Settings → Updates** (`Update available`) without auto-installing and sends an actionable **Yes / No** prompt — tapping **No** skips that version until the next release arrives.

**Full Documentation:**
- Step-by-step update instructions: [`email_updates/v61/README_INSTRUCTIONS.txt`](./email_updates/v61/README_INSTRUCTIONS.txt)
- Release changelog: [`email_updates/v61/CHANGELOG.md`](./email_updates/v61/CHANGELOG.md)
- Complete User Manual (includes Tablet Dashboard & OTA guides): [`USER_MANUAL.pdf`](./email_updates/v61/USER_MANUAL.pdf) | [`USER_MANUAL.md`](./email_updates/v61/USER_MANUAL.md) | [`USER_MANUAL.html`](./email_updates/v61/USER_MANUAL.html)

---

## 3D-Printable Enclosures (AP242 `.step` + Editable `.sc`)

Both enclosure folders include exact analytic **ISO-10303-21 AP242 B-Rep `.step`** files (ready to import directly into Bambu Studio, OrcaSlicer, PrusaSlicer, Fusion, SolidWorks, Onshape, or FreeCAD) and editable SolidCraft `.sc` archives.

| Enclosure | Form Factor | Highlights |
| :--- | :--- | :--- |
| **[`enclosure 1/`](./enclosure%201/README.md)** | **Compact Landscape Desktop** | Support-free print (`234 × 102 mm` bed), dual-chamber thermal isolation, 45° touch bevel, cleared straight USB-C slot, stylus holster |
| **[`enclosure 7/`](./enclosure%207/README.md)** | **Dual-Orientation (`20°` Vert / `15°` Horiz)** | Support-free print (`178 × 200 mm` bed), dedicated `53 × 60 × 6 mm` 1S LiPo pouch bay, 25 mm 90° USB-C bay, tapered Micro-Heel with 90° M3 countersinks |

---

## Hardware Pinout & Home Assistant Integration

> **Building a Probe?** See the complete [**Bill of Materials (`BOM.md`)**](./BOM.md) for exact Amazon and Digi-Key part numbers, and follow the beginner-friendly [**Step-by-Step Wiring & Pull-Up Resistor Guide (`WIRING_GUIDE.md`)**](./WIRING_GUIDE.md) with the [**High-Res Wiring Diagram**](./wiring/cyd_sen69c_wiring_diagram.png).

### Board Wiring Summary
- **White CYD Plus (`ESP32-2432S028R Plus` / `E32R28T`):** `SEN69C` on `CN3` (`SDA = GPIO 27`, `SCL = GPIO 18`) and `CN4` (`3.3V`, `GND`). Note: `GPIO 18` is atomically multiplexed with MicroSD `SPI3_SCLK` in software.
- **Classic Yellow CYD (`ESP32-2432S028R`):** `SEN69C` on `CN1` (`SDA = GPIO 27`, `SCL = GPIO 22`, `3.3V`, `GND`).

| Peripheral | ESP32 GPIO | Function |
| :--- | :---: | :--- |
| `SEN69C` I²C (`SDA` / `SCL`) | `27` / `18` (or `22`) | 10-channel environmental sensor (`0x6B`) |
| MicroSD `SPI3` (`MISO`/`MOSI`/`CLK`/`CS`) | `19`, `23`, `18`, `5` | Offline CSV FIFO logging |
| `ILI9341` Display (`HSPI`) | `12`, `13`, `14`, `15`, `2` | 320×240 TFT LCD |
| Display Backlight PWM | `21` | Brightness control (`5–100%`) |
| `XPT2046` Touch (`CLK`/`MOSI`/`CS`/`IRQ`/`MISO`) | `25`, `32`, `33`, `36`, `39` | Resistive touchscreen |
| Onboard Audio / Speaker | `26` | Alarm tones via SC8002B amplifier |
| Ambient Light Sensor / Battery ADC | `34` | `ADC1_CH6` photoresistor & optional LiPo telemetry |
| Rear RGB Status LED | `4`, `16`, `17` | Active-low visual alert strobe |

### Home Assistant Discovery
Home Assistant automatically discovers the probe via mDNS (`_esphomelib._tcp.local`) over the broker-free **ESPHome Native API v1.10 (`TCP Port 6053`)**, exposing **18 core entities** (+ optional Battery Level `%` & Voltage `V` = 20 total):
- **10 Environmental Sensors:** CO₂, PM1.0, PM2.5, PM4.0, PM10.0, Formaldehyde (HCHO), VOC Index, NOx Index, Temperature, Relative Humidity
- **Automation, Control & Update Entities:** Purifier demand & speed %, Ventilation demand & speed %, AC cooling demand, Air quality status, Master alerts toggle, Power mode select, Screen brightness slider, and native Firmware Update entity (`air_probe_firmware`)

### Accessing MicroSD Logs
1. **Automatic Sync to Home Assistant:** Uploads unsynced CSV logs to `POST http://<homeassistant_ip>:8123/api/webhook/air_probe_sync` and renames synced files to `.SYN`.
2. **Built-in Web Dashboard:** Open `http://<probe_ip>/logs` (e.g., `http://192.168.1.100/logs`) in any browser on your local network (or `http://<probe_ip>/update` for wireless firmware updates).
3. **USB Serial Offload:** Run [`email_updates/v61/OFFLOAD_SD_LOGS.bat`](./email_updates/v61/OFFLOAD_SD_LOGS.bat) and tap **Export SD to USB** on Screen 5 (`TOOLS`).

---

## Building from Source (Zephyr West + MCUboot Sysbuild)

Install the [Zephyr SDK and `west`](https://docs.zephyrproject.org/latest/develop/getting_started/index.html) (`v3.7.0`), generate your own local ECDSA-P256 signing key (never commit private keys), then build with sysbuild:

```bash
west init -l app
west update
imgtool keygen -k keys/mcuboot_ecdsa_p256.pem -t ecdsa-p256
west build --sysbuild -b esp32_devkitc_wroom/esp32/procpu app
```

Flash both MCUboot (`0x1000`) and the signed application (`0x20000`) using `esptool` (preserves NVS at `0x250000`):

```bash
esptool --chip esp32 --baud 460800 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 build/mcuboot/zephyr/zephyr.bin 0x20000 build/app/zephyr/zephyr.signed.bin
```

---

*Privacy Notice: All Wi-Fi credentials, passwords, timezone, and Home Assistant preferences are configured locally on the probe touchscreen (Screen 4: `SETUP`) and stored only in your device's on-board NVS flash. No personal credentials or private network details are included in this repository.*
