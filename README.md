# Servus Bots — Home Assistant Air Quality Monitoring Probe

> **Latest Firmware:** `v57` (`v057`) — [**Download `v57.zip` (All-in-One Flasher + Firmware + Manual)**](https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe/raw/main/email_updates/v57.zip) | Browse [`email_updates/v57/`](./email_updates/v57/)  
> **Operating System & UI:** Zephyr RTOS (`v3.7.0 LTS`) + Embedded LVGL (`v8.3`)  
> **Microcontroller:** Dual-Core `ESP32` (`ELEGOO 2.8" ESP32-2432S028R` Yellow CYD & White CYD Plus `E32R28T`)  
> **Display & Touch:** 2.8" `ILI9341` TFT LCD (`320×240`) + `XPT2046` Resistive Touchscreen  
> **Sensor Module:** Sensirion `SEN69C-SIN-T` (10-Channel Particulate, Gas, Temp & Humidity Module)  
> **Smart Home Integration:** Broker-Free ESPHome Native API (`TCP Port 6053` + mDNS Auto-Discovery)

---

## Repository Contents

```text
├── app/                   # Complete Zephyr RTOS C firmware source code & overlays
├── west.yml               # Zephyr West workspace manifest (v3.7.0)
├── BOM.md                 # Complete Bill of Materials (parts, Digi-Key P/Ns, battery size, M3 screws)
├── WIRING_GUIDE.md        # Beginner-friendly (age 9+) wiring & 10 kΩ pull-up mod guide
├── wiring/                # High-resolution wiring diagram (PNG & SVG)
├── email_updates/
│   ├── v57.zip            # All-in-one 1-click download bundle (flasher, esptool, firmware & manual)
│   ├── v57/               # Browsable unpacked v57 firmware, 1-click flasher, USB log offloader & User Manual
│   └── v56/               # Previous v56 release archive
├── enclosure 1/           # Compact Landscape Desktop Enclosure (AP242 .step, editable .sc, renders)
├── enclosure 7/           # Dual-Orientation 20°/15° Enclosure w/ 1S LiPo Bay (AP242 .step, editable .sc, renders)
└── README.md              # This guide
```

---

## Quick 1-Click Firmware Update (No Coding Required)

1. Download the complete all-in-one bundle: [**`email_updates/v57.zip`**](https://github.com/servusbots/Home-Assistant-Air-monitoring-Probe/raw/main/email_updates/v57.zip).
   > **Important:** Do **not** download only `FLASH_AIR_PROBE_v57.bat` by itself — the flasher requires `esptool.exe`, `flash_v57.ps1`, and `air_probe_v057.bin` in the same extracted folder to work.
2. Right-click **`v57.zip`** → **Extract All...** into a folder on your Windows PC.
3. Plug your Air Quality Monitoring Probe into your Windows PC using a USB-C data cable.
4. Inside the extracted folder, double-click **`FLASH_AIR_PROBE_v57.bat`** (or right-click `flash_v57.ps1` → *Run with PowerShell*).
5. The standalone flasher automatically detects your probe's COM port and writes firmware `v57` in a few seconds. Your saved Wi-Fi credentials, timezone, brightness, orientation, and Home Assistant settings in NVS flash are preserved.

**Full Documentation:**
- Step-by-step update instructions: [`email_updates/v57/README_INSTRUCTIONS.txt`](./email_updates/v57/README_INSTRUCTIONS.txt)
- Release changelog: [`email_updates/v57/CHANGELOG.md`](./email_updates/v57/CHANGELOG.md)
- Complete User Manual: [`USER_MANUAL.pdf`](./email_updates/v57/USER_MANUAL.pdf) | [`USER_MANUAL.md`](./email_updates/v57/USER_MANUAL.md) | [`USER_MANUAL.html`](./email_updates/v57/USER_MANUAL.html)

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
Home Assistant automatically discovers the probe via mDNS (`_esphomelib._tcp.local`) over the broker-free **ESPHome Native API (`TCP Port 6053`)**, exposing **17 core entities** (+ optional Battery Level `%` & Voltage `V` = 19 total):
- **10 Environmental Sensors:** CO₂, PM1.0, PM2.5, PM4.0, PM10.0, Formaldehyde (HCHO), VOC Index, NOx Index, Temperature, Relative Humidity
- **Automation & Control Entities:** Purifier demand & speed %, Ventilation demand & speed %, AC cooling demand, Air quality status, Master alerts toggle, Power mode select, and Screen brightness slider

### Accessing MicroSD Logs
1. **Automatic Sync to Home Assistant:** Uploads unsynced CSV logs to `POST http://<homeassistant_ip>:8123/api/webhook/air_probe_sync` and renames synced files to `.SYN`.
2. **Built-in Web Dashboard:** Open `http://<probe_ip>/logs` (e.g., `http://192.168.1.100/logs`) in any browser on your local network.
3. **USB Serial Offload:** Run [`email_updates/v57/OFFLOAD_SD_LOGS.bat`](./email_updates/v57/OFFLOAD_SD_LOGS.bat) and tap **Export SD to USB** on Screen 5 (`TOOLS`).

---

## Building from Source (Zephyr West)

Install the [Zephyr SDK and `west`](https://docs.zephyrproject.org/latest/develop/getting_started/index.html) (`v3.7.0`), then build:

```bash
west init -l app
west update
west build -b esp32_devkitc_wroom/esp32/procpu app
```

Flash the resulting `build/zephyr/zephyr.bin` at offset `0x1000` using `esptool`:

```bash
esptool --chip esp32 --baud 460800 write-flash 0x1000 build/zephyr/zephyr.bin
```

---

*Privacy Notice: All Wi-Fi credentials, passwords, timezone, and Home Assistant preferences are configured locally on the probe touchscreen (Screen 4: `SETUP`) and stored only in your device's on-board NVS flash. No personal credentials or private network details are included in this repository.*
