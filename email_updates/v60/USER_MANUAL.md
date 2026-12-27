# Air Quality Monitoring Probe — Complete User Manual
> **Hardware:** ELEGOO 2.8" ESP32 Touch Display (`ESP32-2432S028R Plus` / `E32R28T` White & Classic Yellow CYD) + Sensirion `SEN69C-SIN-T`  
> **Firmware:** Zephyr RTOS v3.7+ &bull; Firmware v060 (v60: Auto Update-Available Banner + `Skip vXX` + `Check Firmware Updates` in Web Dashboard, Hardened Zero-`jq` Home Assistant Midnight Updater with `Settings → Updates` Auto-Refresh, plus all v59/v58/v57/v56 features) &bull; LVGL v8.3.x GUI  
> **Safety Standards:** OSHA 29 CFR 1910, CDC/NIOSH REL, EPA NAAQS (2024 Breakpoints), ASHRAE Standard 62.1  
> **Home Assistant Integration:** ESPHome Native API v1.10 (`TCP Port 6053`, up to 2 concurrent clients + mDNS `_esphomelib._tcp.local`) &bull; 18 Core Entities (+ Optional `Battery Level %` & `Battery Voltage V` = 20 Total) &bull; Native Firmware Update Entity &bull; Offline SD Auto-Sync Webhook  
> **Documentation Formats:** [`USER_MANUAL.html`](./USER_MANUAL.html) | [`USER_MANUAL.pdf`](./USER_MANUAL.pdf)

---

## Quick Navigation
1. [Boot Sequence & Global Top Status Bar](#1-boot-sequence--global-top-status-bar)
   - [New Unit Power-Up: Warm-Up, Stabilization & Self-Calibration Milestones](#new-unit-power-up-warm-up-stabilization--self-calibration-milestones)
2. [Airborne Threat Alerts, Touch Acknowledge & Master Alerts Toggle (OSHA / CDC / EPA)](#2-airborne-threat-alerts-touch-acknowledge--master-alerts-toggle-osha--cdc--epa)
3. [3-Way Enclosure Orientation Setup (Enclosure 7, 4, 2 & 1)](#3-3-way-enclosure-orientation-setup-enclosure-7-4-2--1)
   - [Method 1: Direct 3-Way Picker (Screen 5 TOOLS)](#method-1-direct-3-way-picker-screen-5-tools)
   - [Method 2: Remote Configuration via Home Assistant & Web Browser Portal](#method-2-remote-configuration-via-home-assistant--web-browser-portal)
4. [How to Set Up or Switch Wi-Fi, Timezone & DST (Screen 4)](#4-how-to-set-up-or-switch-wi-fi-timezone--dst-screen-4)
5. [How to Connect to Home Assistant & MicroSD Auto-Sync](#5-how-to-connect-to-home-assistant--microsd-auto-sync)
6. [Complete 5-Screen Interface Reference](#6-complete-5-screen-interface-reference)
   - [Screen 1: `1: ALL` — All 10 Sensors Master Overview & Row Customization](#screen-1-1-all--all-10-sensors-master-overview--row-customization)
   - [Screen 2: `2: GRAPH` — Real-Time 10-Sensor Trend Graph & Solo Filter](#screen-2-2-graph--real-time-10-sensor-trend-graph--solo-filter)
   - [Screen 3: `3: CARDS` — Custom 6-Sensor Dashboard (Long-Press Configurable)](#screen-3-3-cards--custom-6-sensor-dashboard-long-press-configurable)
   - [Screen 4: `4: SETUP` — Network, Password Reveal, Alerts Toggle, SD FIFO Log & Power](#screen-4-4-setup--network-password-reveal-alerts-toggle-sd-fifo-log--power)
   - [Screen 5: `5: TOOLS` — SEN69C Maintenance, 3-Way Rotation, LiPo Status & USB Export](#screen-5-5-tools--sen69c-maintenance-3-way-rotation-lipo-status--usb-export)
7. [MicroSD Offline Logging & 3-Way Offload Methods](#7-microsd-offline-logging--3-way-offload-methods)
8. [What All 10 SEN69C Sensors Mean & Regulatory Safety Thresholds](#8-what-all-10-sen69c-sensors-mean--regulatory-safety-thresholds)
9. [Complete List of Home Assistant Entities (18 Core + Optional Battery Level & Voltage)](#9-complete-list-of-home-assistant-entities-18-core--optional-battery-level--voltage)
10. [Device Placement, Optional 1S LiPo Battery & Maintenance](#10-device-placement-optional-1s-lipo-battery--maintenance)
11. [Wireless Firmware Updates (OTA) — Web Portal & Home Assistant Auto-Check](#11-wireless-firmware-updates-ota--web-portal--home-assistant-auto-check)
    - [One-Time USB Bootstrap (`v58`)](#one-time-usb-bootstrap-v58)
    - [Method 1: Standalone Web Portal (`/update`, No Home Assistant Required)](#method-1-standalone-web-portal-update-no-home-assistant-required)
    - [Method 2: Home Assistant Midnight (12:00 AM) Auto-Check with Yes / No Prompt](#method-2-home-assistant-midnight-1200-am-auto-check-with-yes--no-prompt)
    - [On-Screen Progress & Built-In Safety Protections](#on-screen-progress--built-in-safety-protections)
12. [Built-In Multi-Probe Tablet & Browser Dashboard (`http://<probe-ip>/`, No Home Assistant Required)](#12-built-in-multi-probe-tablet--browser-dashboard-httpprobe-ip-no-home-assistant-required)
    - [Opening the Dashboard & Installing as a Tablet App (PWA)](#opening-the-dashboard--installing-as-a-tablet-app-pwa)
    - [The 3 View Modes: Cards, Compare & Single Probe](#the-3-view-modes-cards-compare--single-probe)
    - [Managing Multiple Probes & Local Network Quick-Scan](#managing-multiple-probes--local-network-quick-scan)
    - [Remote Controls, Outdoor AQI & Alert Chime](#remote-controls-outdoor-aqi--alert-chime)
13. [Frequently Asked Questions (FAQ)](#13-frequently-asked-questions-faq)

---

## 1. Boot Sequence & Global Top Status Bar

Plug a standard 5V USB-C power cable into the probe (or run off an optional installed 1S LiPo cell). Upon power-up, the device displays the clean **SERVUS BOTS Air Quality Monitoring Probe (`v59`)** splash screen for **1.5 seconds** while initializing the Sensirion SEN69C sensor array over I²C (`0x6B` on SDA=GPIO27, SCL=GPIO18), sampling `GPIO 34` (`ADC1_CH6` at `333 Hz` / `3 ms` with trimmed `p95–p5`, `MAD`, and step-delta analysis) to auto-detect whether a 1S LiPo battery is installed, installing an IRAM-safe SPI flash cache/IRQ guard before loading saved configuration from non-volatile flash (NVS), and initiating Wi-Fi connection (up to 2 attempts, unless Power Mode is set to `OFF` / Standby). During initial cold warm-up before the first valid sensor frame arrives, the Screen 1 banner shows **`SEN69C WARMING UP...`** in cyan. All sensor floating-point math runs with full hardware FPU context saving (`CONFIG_FPU_SHARING=y`) and atomic pre-publish sanity, range, and PM-hierarchy validation (`PM1.0 ≤ PM2.5 ≤ PM4.0 ≤ PM10.0`). Starting in `v58`, the probe boots through the **MCUboot ECDSA-P256 verified bootloader**, automatically confirms a newly installed OTA firmware permanent after running cleanly for **15 seconds**, and rolls back automatically if a test image ever fails. A cooperative priority-`-1` watchdog paired with the ESP32 hardware watchdog (`wdt0`, `16 s` SOC reset) protects against UI or task freezes.

> [!NOTE]
> **Startup Warm-Up Protection:** Sensirion environmental sensors require 10–30 seconds for the internal optics, laser, and micro-hotplates to thermally stabilize. During this boot period, uninitialized sensor data codes (`0x7FFF` / `0xFFFF`) are automatically filtered to safe ambient baselines, preventing false warning alarms on power-up.

### New Unit Power-Up: Warm-Up, Stabilization & Self-Calibration Milestones

Because the Sensirion **SEN69C** integrates multiple sensing technologies (optical laser scattering, photoacoustic NDIR, metal-oxide MOX semiconductor hotplates, capacitive polymer, and electrochemical fuel cells) into one compact housing, different channels reach equilibrium on different timelines:

| Channel / Sensor | Technology | Initial Warm-Up & Read Ready | Baseline Learning & Self-Calibration |
| :--- | :--- | :--- | :--- |
| **Particulate Matter**<br>($\text{PM}_{1.0}$, $\text{PM}_{2.5}$, $\text{PM}_{4.0}$, $\text{PM}_{10}$) | Optical laser scattering + micro-fan | **30 seconds** | **Factory Calibrated:** Complete module-level calibration performed by Sensirion before shipping. No field calibration needed. *(Automated 10s high-RPM fan cleaning runs weekly).* |
| **Temperature & Humidity** | CMOSens SHT4x bandgap & capacitive polymer | **15 – 30 minutes** | **Thermal Equilibrium:** Sensors respond in seconds, but require 15–30 minutes to equilibrate with the probe's dual-chamber enclosure and internal electronics. The firmware automatically applies calibrated thermal compensation offsets. |
| **Carbon Dioxide** ($\text{CO}_2$) | PASens photoacoustic NDIR | **12 hours** (initial setup)<br>*(1 hour on warm reboot)* | **Automatic Self-Calibration (ASC):** The sensor continuously tracks ambient baselines over a rolling **7-day window**. Must be exposed to fresh outdoor air (~400–420 ppm) at least once every 7 days (e.g. open window or ventilated unoccupied room). |
| **VOC & $\text{NO}_x$ Index** | Sensirion SGP41 (dual micro-hotplates) | **1 – 2 hours** (hotplate conditioning) | **Sensirion Gas Index Learning:** The algorithm dynamically adapts to the room's normal environment. Settles to the standard baseline of **100** after **24 to 48 hours** in its permanent location. |
| **Formaldehyde** ($\text{HCHO}$) | Micro-electrochemical fuel cell | **24 – 48 hours** | **Electrochemical Equilibration:** Fresh out of packaging/unpowered storage, the internal electrolyte and electrode chemistry requires 24–48 hours of continuous power to settle baseline drift and reach full measurement stability. |

#### Key Milestones Timeline for New or Newly Moved Units

```
[ Power On ]
      │
      ├─► 0–30s:   Fan spins up, laser pulses, PM1.0/2.5/4.0/10 data immediately accurate
      │
      ├─► 15–30m:  Electronics warm-up stabilizes; Temperature & Humidity reach thermal equilibrium
      │
      ├─► 1–2h:    MOX hotplates burn off storage humidity/volatiles; VOC/NOx track ambient trends
      │
      ├─► 12h:     CO2 photoacoustic cell achieves full rated datasheet accuracy
      │
      ├─► 24–48h:  VOC Index baseline finishes adaptive room learning (centers at 100);
      │            HCHO electrochemical cell reaches full electrolyte equilibrium
      │
      └─► Day 7:   CO2 Automatic Self-Calibration (ASC) completes its first rolling 7-day cycle
```

#### Best Practices for Your New Unit's First 48 Hours

1. **Keep Power Continuous:** Avoid unplugging or power-cycling the probe during its first 48 hours. Interrupting power resets the adaptive VOC baseline learning window and $\text{CO}_2$ thermal equilibrium.
2. **Provide Fresh Outdoor Air Once During Week 1:** To allow the $\text{CO}_2$ Automatic Self-Calibration (ASC) to anchor its 400–420 ppm clean-air baseline accurately, ventilate the room with outdoor air at least once during the first 7 days (open a window for 15–30 minutes or operate in an unoccupied, well-ventilated room).
3. **Avoid Solvents and Cleaning Chemicals Near the Sensor:** During the initial 48-hour burn-in, keep high-proof rubbing alcohol, aerosol sprays, solvent-based glues, and wet paint away from the sensor intake grille. High chemical saturation will temporarily skew the baseline learning of the VOC and HCHO cells.

### Understanding the Global Top Status Bar

Every screen shares a persistent top status bar (`Y: 0–26px`) and bottom 5-tab navigation bar (`Y: 214–240px` in Landscape, `Y: 294–320px` in Portrait), with non-overlapping fixed coordinates so the clock, alert badge, and status icons never collide in either orientation:

```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          ((•))  [🏠]  │  <-- Top Bar (Y: 0–26px)
├────────────────────────────────────────────────────────┤
│                                                        │
│                  ACTIVE SCREEN VIEW                    │
│           (Screen 1, 2, 3, 4, or 5 Body Area)          │
│                                                        │
├────────────┬───────────┬───────────┬───────────┬───────┤
│    ALL     │   GRAPH   │   CARDS   │   SETUP   │ TOOLS │  <-- Nav Bar (Bottom 26px)
└────────────┴───────────┴───────────┴───────────┴───────┘
```

| Indicator Region | Displayed Icon / Text | Meaning & State |
| :--- | :--- | :--- |
| **Left (Clock / Uptime)** | `11:25:40 PM` | **Clock Synchronized:** Displays local 12-hour (or 24-hour) time with automatic Daylight Saving Time (DST). Synchronized via Google/NIST SNTP servers or Home Assistant. |
| **Left (Before Sync)** | `Up 00:00:25` | **Pre-Sync Counter:** Shown briefly after boot until Wi-Fi connects and acquires network time. |
| **Center (Threat Badge)** | `AIR: OK` (Green) | **All Clear:** All 10 environmental metrics are safely within standard baseline limits. Full clear badge labels fit cleanly in both Portrait and Landscape even when an optional battery icon is shown. |
| **Center (Threat Badge)** | `ALERTS OFF` (Slate Gray) | **Alerts Muted:** Master Alerts checkbox on Screen 4 is disabled. Alarms, popups, and flashing are suppressed without interfering with adjacent icons. |
| **Center (Threat Badge)** | `! CAUTION !` (Flashing Yellow) | **Caution Active:** At least one channel exceeds OSHA/CDC/EPA advisory thresholds. The display and rear LED are actively flashing amber/yellow. |
| **Center (Threat Badge)** | `CAUT (5m)` / `CAUT (ACK)` (Yellow) | **Caution Acknowledged:** A user tapped the screen. Flashing is silenced, dark UI background is restored, countdown shows remaining snooze minutes, and the elevated card stays highlighted. |
| **Center (Threat Badge)** | `! TOXIC !` (Flashing Red) | **Toxic / Hazard Active:** At least one channel exceeds acute health hazard limits. The display and rear LED are aggressively flashing red. |
| **Center (Threat Badge)** | `TOXIC (5m)` / `TOXIC (ACK)` (Red) | **Toxic Acknowledged:** A user tapped the screen. Flashing is silenced, dark UI background is restored, countdown shows remaining snooze minutes, and the hazard card stays highlighted red. |
| **Center (Threat Badge)** | `LOW BATTERY` (Red) | **Optional LiPo Low Battery:** Shown ONLY when a physical 1S LiPo battery is detected (`<= 3.50 V`). Completely omitted when USB-powered without a battery. |
| **Right (Optional LiPo Battery)** | **5-Level Battery Icon** (Green / Amber / Red) | **Auto-Detected Optional LiPo (`GPIO 34`):** Icon-only 5-level bar (`0..4` bars) appears immediately to the left of the Wi-Fi icon ONLY when a real 1S LiPo cell is plugged into `JP2` (exact `%` and voltage `V` appear on Screen 5 `TOOLS` and in Home Assistant). When running on USB-C with no battery attached, the icon stays hidden and Home Assistant automatically refreshes its entity list to clear battery entities. |
| **Right (Wi-Fi Signal Icon)** | **3-Arc Wi-Fi Icon** (Green `1–3` lit arcs) | **Connected & Passive RSSI:** Anti-aliased 3-arc signal-strength icon turns **green** when connected (`>= -65 dBm` = 3 arcs, `-78 to -66 dBm` = 2 arcs, `< -78 dBm` = 1 arc over dim unlit outer arcs). Polled purely passively from RAM beacon data at `0.33 Hz` — **zero RF transmission bursts** and **zero hardware interference** with the `SEN69C` sensor. |
| **Right (Wi-Fi Offline)** | **3-Arc Wi-Fi Icon** (Dimmed Gray) | **Wi-Fi Disconnected:** Go to **Screen 4 (`SETUP`)** to configure your network SSID and password. |
| **Right (ESPHome House)** | **House Emblem** (Green) | **Home Assistant Connected:** Classic Home Assistant / ESPHome house emblem with 3-node circuit cutout turns **green** when actively streaming over ESPHome Native API (`TCP port 6053`). |
| **Right (ESPHome Standby)** | **House Emblem** (Dimmed Gray) | **Listening / Offline:** Probe is waiting for Home Assistant on port `6053` (or Wi-Fi is offline). |

---

## 2. Airborne Threat Alerts & Master Alerts Toggle (OSHA / CDC / EPA)

The probe is engineered as a true life-safety environmental monitor. Every second, all 10 channels are evaluated against authoritative **OSHA**, **CDC / NIOSH**, **EPA**, and **ASHRAE** standards.

### Master Alerts Toggle (`[Alerts]` Checkbox & HASS Entity)
On **Screen 4 (`4: SETUP`)**, you can toggle the **`[x] Alerts`** checkbox:
* **Checked (Alerts ON - Default):** Full OSHA/EPA/NIOSH life-safety alert dispatching active. When thresholds are crossed, visual popups, 1.5 Hz flashing, and acoustic tones trigger immediately.
* **Unchecked (Alerts OFF):** Mutes all nuisance alarms, central popups, flashing screens, and acoustic siren tones (e.g. during cooking, cleaning, or sleep), while live sensor readings and color metrics remain active. Top status bar displays `ALERTS OFF`.
* **Home Assistant Control:** Exposes bidirectional entity `switch.air_quality_probe_probe_alerts_enabled` so you can enable or mute life-safety alerts directly from Home Assistant with immediate UI checkbox/Screen 5 synchronization and NVS persistence.

### Alert Threat Levels

```
                     ┌──────────────────────────────────────────────┐
                     │          AIR QUALITY MONITOR STATUS          │
                     └──────────────────────┬───────────────────────┘
                                            │
               ┌────────────────────────────┼────────────────────────────┐
               ▼                            ▼                            ▼
      ┌─────────────────┐          ┌─────────────────┐          ┌─────────────────┐
      │     AIR: OK     │          │  CAUTION ALERT  │          │   TOXIC ALARM   │
      │   (All Safe)    │          │ (OSHA Advisory) │          │  (Acute Hazard) │
      ├─────────────────┤          ├─────────────────┤          ├─────────────────┤
      │ • Steady Green  │          │ • 300ms Yellow  │          │ • 300ms Red     │
      │ • Dark Slate UI │          │   Screen Flash  │          │   Screen Flash  │
      │ • Rear LED Off  │          │ • Amber Wall-   │          │ • Vivid Red     │
      │                 │          │   Wash LED      │          │   Wall-Wash LED │
      └─────────────────┘          └────────┬────────┘          └────────┬────────┘
                                            │                            │
                                            └─────────────┬──────────────┘
                                                          │
                                                [ TAP TOUCHSCREEN ]
                                                          │
                                                          ▼
                                           ┌─────────────────────────────┐
                                           │     ACKNOWLEDGED STATE      │
                                           ├─────────────────────────────┤
                                           │ • Flashing Halts Instantly  │
                                           │ • Dark Slate UI Restored    │
                                           │ • Badge: CAUTION / TOXIC ACK│
                                           │ • Specific Card Stays Bold  │
                                           │ • Rear LED: Steady Glow     │
                                           └─────────────────────────────┘
```

#### 1. Caution Alert (Flashing Yellow / Amber)
* **Trigger:** Any sensor crosses into the OSHA / CDC / EPA advisory range (e.g., $\text{CO}_2 \ge 1,000\text{ ppm}$, $\text{PM}_{2.5} \ge 12.0\,\mu\text{g/m}^3$, $\text{HCHO} \ge 80.0\text{ ppb}$, $\text{VOC} \ge 150$, $\text{NO}_x \ge 20$).
* **Visual Behavior:** 
  - **Top Status Bar:** Displays compact yellow badge `! CAUTION !` (bounded strictly to center coordinates, never colliding with the clock or Wi-Fi badges).
  - **Alarm Notification Modal Card:** A high-contrast rounded card ($260 \times 95\text{ px}$, identical to the Maintenance Complete card) pops up in the screen center identifying the exact culprit metric, live reading, and safe threshold limit (e.g. `Formaldehyde: 84.2 ppb / Exceeds limit of 80.0 ppb`).
  - **Screen Pulsing & Wake-on-Alarm:** The display background pulses yellow/amber at a 300 ms cadence. If the probe is in `DISP OFF` (`POWER_MODE_DISPLAY_OFF_REPORT`) and Alerts are enabled, the screen automatically wakes up for the configured **Alarm ON** duration.
  - **Rear LED:** Permanently deactivated across all builds for zero nighttime bedroom glare.
  - **Sensor Card:** The elevated sensor card turns bright yellow.

#### 2. Toxic / Hazard Alarm (Flashing Red)
* **Trigger:** Any sensor crosses acute hazard limits (e.g., $\text{CO}_2 \ge 2,000\text{ ppm}$, $\text{PM}_{2.5} \ge 35.5\,\mu\text{g/m}^3$, $\text{PM}_{10} \ge 150\,\mu\text{g/m}^3$, $\text{HCHO} \ge 100.0\text{ ppb}$, $\text{VOC} \ge 250$, $\text{NO}_x \ge 50$).
* **Visual Behavior:**
  - **Top Status Bar:** Displays compact crimson badge `! TOXIC !`.
  - **Alarm Notification Modal Card:** High-contrast crimson card pops up in the center detailing the acute hazard reading and limit.
  - **Screen Pulsing & Wake-on-Alarm:** The display background pulses bright red at a 300 ms cadence and automatically wakes the display from `DISP OFF` mode.
  - **Rear LED:** Permanently deactivated (front-display alerting only).
  - **Sensor Card:** The offending sensor card turns bold red.

#### 3. Configurable Alarm ON / OFF Repeat Cycle & Touch-to-Acknowledge
* **Configurable Timers (Screen 5 `TOOLS`):** Choose from **`1 min`, `5 min`, `10 min`, `15 min`, `30 min`, or `1 hr`** (persisted in NVS flash; default `5 min` ON / `5 min` OFF):
  - **`Alarm ON`:** How long the alarm stays actively flashing (and keeps the display awake in `DISP OFF` mode) per burst before pausing automatically.
  - **`Alarm OFF`:** How long the alarm stays silent—whether the `Alarm ON` burst timed out automatically *or* you tapped the screen to silence it—before re-triggering if the air hazard has not cleared.
* **How to Silence Early:** Tap anywhere on the touchscreen or directly on the Alarm Notification Modal Card (with finger or stylus). A release-latched touch filter swallows the entire press until your finger lifts so one tap never double-silences a second active alert or triggers a button underneath.
* **Independent Per-Sensor Alert, Wake & Silence Tracking:** All 10 SEN69C channels maintain independent active, burst (`Alarm ON`), and silence (`Alarm OFF`) timers. For example, if a VOC Caution alert is silenced for 1 hour and a $\text{CO}_2$ Toxic alert fires 15 seconds later, silencing or clearing $\text{CO}_2$ never resets VOC's remaining 1-hour silence timer.
* **Instant Action & Repeat Cycle:**
  1. The Alarm Notification Modal Card **dismisses immediately** and flashing stops.
  2. The dark slate background (`#0F172A`) is restored so all sensor numbers remain legible.
  3. The top badge displays a live minute countdown (e.g., `TOXIC (5m)` or `CAUT (10m)`) for the remaining **Alarm OFF** hold.
  4. The offending sensor card **remains highlighted in yellow or red** so you can identify the culprit.
  5. In `DISP OFF` mode, once the alarm pauses or clears, the display automatically returns to sleep (after a 15-second peek if manually tapped).
* **Continuous Repeat Until Clear:**
  - While the hazardous or caution condition persists, the probe cycles **`Alarm ON` → `Alarm OFF` → `Alarm ON`** until all readings return below threshold.
* **Automatic Clear & Escalation Rules:**
  - **Automatic Clear:** Once the room is ventilated and all values drop below caution thresholds, the system automatically cancels the repeat cycle, returns to `AIR: OK` (green badge), and returns the display to sleep if in `DISP OFF` mode.
  - **Escalation Re-Trigger:** If a caution condition is in an `Alarm OFF` hold, but air quality degrades further into the **Toxic** threshold (e.g., $\text{HCHO}$ rises from $85\text{ ppb}$ to $\ge 100\text{ ppb}$ or $\text{CO}_2$ rises to $\ge 2,000\text{ ppm}$), the system **immediately breaks the OFF hold**, wakes the display, pops up the toxic alert card, and begins flashing Red.

---

## 3. 3-Way Enclosure Orientation Setup (Enclosure 7, 4, 2 & 1)

The Air Monitoring Probe firmware features a **Unified Single-Firmware Architecture** supporting **3 display & touch orientations** for multi-stance desk and wall placement (specifically designed for **Enclosure 7** plus legacy Enclosures 1, 2, and 4):
1. **Vertical / Portrait ($240 \times 320$, `0°`, USB-C Downward):** Designed for standing upright in **Enclosure 7** (`20°` tilt), **Enclosure 4**, and **Enclosure 2**. Renders the ergonomic single-column card layout.
2. **Landscape Right ($320 \times 240$, `270°`, USB-C Rightward):** Side-laying right stance in **Enclosure 7** (`15°` tilt) or **Enclosure 1**. Renders the 2-column wide dashboard with touch mapped for USB-C on the right edge.
3. **Landscape Left ($320 \times 240$, `90°`, USB-C Leftward):** Side-laying left stance in **Enclosure 7** (`15°` tilt). Renders the 2-column wide dashboard rotated `180°` opposite Landscape Right so you can route the USB-C cable out the left side instead.

Your preferred orientation is permanently saved in the ESP32's non-volatile flash storage (**Zephyr NVS**), so the device retains its configuration through power outages, unplugs, and firmware updates.

You can switch orientations at any time using either on-device controls or remote controls:

---

### Method 1: Direct 3-Way Picker (Screen 5 TOOLS)

1. Tap the **`TOOLS`** tab along the bottom navigation bar to open Screen 5.
2. In the **Display Rotation (Save & Reboot)** row, tap **`Rotate Left`**, **`Vertical`**, or **`Rotate Right`** directly (the active orientation button is highlighted green).
3. The button flashes emerald (`Rebooting...`), saves the exact orientation to NVS flash, and reboots into the chosen rotation in 1 second.

---

### Method 2: Remote Configuration via Home Assistant & Web Browser Portal

You can also reorient your probe remotely from your smartphone, tablet, or desktop without touching the device:

#### Option A: Via Home Assistant (ESPHome Native API)
1. In Home Assistant, navigate to **Settings** &rarr; **Devices & Services** &rarr; **ESPHome**.
2. Select your **Air Quality Probe** device card.
3. Locate the **`Display Orientation`** select entity (`select.probe_orientation`):
   - Options:
     - `Vertical (Portrait)`
     - `Landscape Right`
     - `Landscape Left`
4. Change the dropdown to your desired Enclosure 7 stance.
5. Home Assistant transmits the native protobuf command over TCP port `6053`. The probe acknowledges the change, saves to NVS, and executes a clean 1-second warm reboot into the new orientation.

#### Option B: Via Local Web Browser Portal
1. Find your probe's IP address displayed on Screen 4 (`SETUP`) or in Home Assistant (e.g., `192.168.1.50`).
2. Open any web browser on your phone or PC on the same Wi-Fi network and navigate to:  
   `http://<probe-ip>/` (or `http://<probe-ip>/logs`)
3. At the top of the dashboard, you will see the active orientation and 1-click buttons for **`Left`**, **`Vertical`**, and **`Right`** (or visit `http://<probe-ip>/api/set_orientation?mode=left`, `mode=portrait`, or `mode=right`).
4. The webpage displays:  
   *`Orientation Updated! Probe is executing a clean reboot into the new orientation...`*  
   The page automatically refreshes back to your dashboard in 6 seconds once the probe is back online.

---

## 4. How to Set Up or Switch Wi-Fi, Timezone & DST (Screen 4)

All network and device settings are configured directly on the touchscreen—no computer or code re-flashing required.

1. **Tap the `[ 4: SETUP ]` Tab:**  
   Touch the **`4: SETUP`** button along the bottom navigation bar.
2. **Enter or Replace Your 2.4 GHz Wi-Fi SSID & Password:**  
   - Tap the top-left **Wi-Fi SSID** box. An on-screen touch keyboard pops up automatically. Type your 2.4 GHz Wi-Fi network name (or backspace out an old network and type the new one—switching SSIDs on Screen 4 cleanly disconnects the prior network and DHCP lease before joining the new AP with **no power cycle required**).
   - Tap Enter on the SSID keyboard (or tap the **Wi-Fi Password** box) and enter your Wi-Fi password. Clearing the SSID field to blank and tapping `Save & Join` cleanly disconnects Wi-Fi and stops background reconnects.
   - **Password Visibility Eye Button (`[Show]` / `[Hide]`):** Tap the `[Show]` button directly beside the password box to reveal your password in plaintext and verify accuracy before saving! Tap `[Hide]` to mask it with asterisks again.
3. **Select Your Local Timezone & DST:**  
   - Roll the **Timezone Selector** (`PST/PDT (UTC-8)`, `MST/MDT (UTC-7)`, `CST/CDT (UTC-6)`, `EST/EDT (UTC-5)`, `MST NoDST`, or `UTC / GMT`) to match your region.
   - **Daylight Saving Time Checkbox (`[x] DST (+1h)`):** Toggle the DST checkbox on or off. Check it during Daylight Saving Time (e.g. spring through autumn) to add +1 hour; uncheck it during Standard Time (e.g. winter) to maintain exact wall-clock time. Changes are saved automatically.
4. **2-Attempt Wi-Fi Auto-Connect Cap & Manual Retry:**  
   Tap the **`Save & Join`** button (or the checkmark key on the touch keyboard). Watch the real-time status feedback:
   * **2-Attempt Auto-Connect Limit:** When powered on (or waking from `OFF` standby), the probe tries connecting to your saved Wi-Fi SSID at most **twice** (`Attempt 1/2` at boot, `Attempt 2/2` 15 seconds later). If your router is offline or out of range, auto-retry cleanly stops and disconnects the Wi-Fi radio until you manually tap **`Save & Join`** on Screen 4 (no endless background retry loops).
   * **Manual Reconnect:** Tapping `Save & Join` resets the 2-attempt counter and triggers a fresh background connection attempt.
   * **Amber Button (`Joining...`):** Status updates (`Connecting...` / `Acquiring IP...`) while negotiating WPA2/WPA3 and DHCP.
   * **Green Button (`Connected!`):** Once DHCP completes, the button turns green and displays your probe's IP address and passive signal strength:
     * **Landscape Mode (Right Column under `Connected!`):** Displays **`IP: <assigned-ip>`** and **`Sig: -XXdBm | /logs`**.
     * **Portrait Mode:** Displays **`WiFi: IP <assigned-ip> (-XX dBm)`** and **`Logs: http://<assigned-ip>/logs`**.
   * **Red Button (`Save & Join` with Diagnostic Reason):** Shown if connection fails after 2 attempts (with automatic software radio reset between attempts—no power unplug needed). The status line identifies the exact cause: **`AP Not Found`** (missing on 2.4 GHz), **`Auth/Pwd Fail`** (wrong password or handshake rejected), **`WPA3 Not Supp.`** (router requires WPA3-only), **`DHCP Timeout`** (no IPv4 lease received), or **`Connect Failed`** (general link error). Leading/trailing spaces in the SSID field are automatically trimmed.

---

## 5. How to Connect to Home Assistant & MicroSD Auto-Sync

The probe runs a built-in **ESPHome Native API TCP Server** on port **`6053`**. It connects directly to Home Assistant's core **ESPHome** integration with zero external brokers required.

1. **Find the Probe's IP Address on Screen 4:**  
   Look on **Screen 4 (`SETUP`)** directly below the green **`Connected!`** button—in Landscape the right column displays `IP: <assigned-ip>` (with `Sig: -XXdBm | /logs` below it), and in Portrait the status line displays `WiFi: IP <assigned-ip> (-XX dBm)`. Note that IP address.
2. **Add the ESPHome Integration in Home Assistant:**  
   In Home Assistant, go to **Settings → Devices & Services**:
   * **If Auto-Discovered:** Look for `sen69c_<mac6>` / `Air Quality Probe` under *Discovered* and click **Configure**.
   * **To Add Manually by IP:** Click the blue **+ Add Integration** button (bottom right), search for **ESPHome**, and enter:
     * **Host:** Your probe's IP address (shown on Screen 4) or `sen69c_<mac6>.local`
     * **Port:** `6053` (default)
3. **View Your Device & All Entities (`17` Core, or `19` with Optional LiPo Battery):**  
   Click **Submit**. Home Assistant immediately handshakes with the probe (the server supports up to **2 concurrent ESPHome Native API clients** with persistent session isolation), synchronizes wall-clock time, registers the **Air Quality Probe** device card (`ELEGOO-ESP32-2432S028R-SEN69C`), and populates all **`17` core entities** (10 environmental sensors, 1 air quality text status, 1 power mode selector, 1 display orientation selector, 1 master life-safety alerts switch, 1 screen brightness slider, and 2 sensor maintenance buttons)—plus **`2` optional LiPo battery entities** (`19` total) whenever a 1S LiPo battery is attached.
4. **Primary Real-Time Logging vs. Secondary Offline Store-and-Forward:**  
   * **Home Assistant is Primary:** When the probe is connected to Wi-Fi, Home Assistant acts as the primary logging database, capturing real-time telemetry from all 10 sensors into your Home Assistant database (`recorder` / `history`) every second.
   * **MicroSD is Secondary Offline Failover:** The onboard MicroSD card is designed strictly as an **offline failover buffer**. When Wi-Fi is disconnected (and the `[x] SD Log` checkbox is enabled on Screen 4), the probe records locally to the SD card.
   * **Automatic Store-and-Forward Sync:** When Wi-Fi reconnects, the probe discovers Home Assistant, automatically uploads those offline CSV files via webhook (`POST /api/webhook/air_probe_sync`), and renames them to `.SYN`. See Section 7 for full configuration.

---

## 6. Complete 5-Screen Interface Reference

Use the 5 buttons along the bottom navigation bar to switch views at any time.

---

### Screen 1: `1: ALL` — All 10 Sensors Master Overview & Row Customization

Screen 1 provides your comprehensive environmental dashboard, combining a dedicated **Centered Air Quality & EPA PM2.5 AQI Top Banner** (Row 0) with all 10 raw environmental channels below it in signature colors.

#### Landscape Orientation (320x240 — Enclosure 1):
```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          ((•))  [🏠]  │ Top Bar (H: 26px)
├────────────────────────────────────────────────────────┤
│ ┌────────────────────────────────────────────────────┐ │
│ │ ROW 0: AIR: NORMAL  •  PM2.5 AQI: 18  •  CULPRIT: -│ │ Summary Pill (H: 20px)
│ └────────────────────────────────────────────────────┘ │
│  CO2   : 410 ppm          │  Temp  : 22.4 C            │ 2 Columns of 5 Rows
│  PM2.5 : 3.2 ug/m3        │  Humid : 46.5 %RH          │ (Signature Colors,
│  HCHO  : 0.0 ppb          │  PM1.0 : 1.8 ug/m3         │  Font: Montserrat-14,
│  VOC   : 1 idx            │  PM4.0 : 4.1 ug/m3         │  Step: 31px)
│  NOx   : 0 idx            │  PM10  : 5.0 ug/m3         │
├────────────┬───────────┬──┴────────┬───────────┬───────┤
│ [ 1: ALL ] │  2: GRAPH │  3: CARDS │  4: SETUP │5:TOOLS│ Nav Tabs (H: 26px)
└────────────┴───────────┴───────────┴───────────┴───────┘
```

#### Portrait Orientation (240x320 — Enclosures 2 & 4):
```
┌────────────────────────────────────────┐
│ 11:25 PM    [ AIR: OK ]    ((•))  [🏠] │ Top Bar (H: 26px)
├────────────────────────────────────────┤
│ ┌────────────────────────────────────┐ │
│ │  ROW 0: AIR: NORMAL • PM2.5 AQI: 18│ │ Summary Pill (H: 22px)
│ └────────────────────────────────────┘ │
│    CO2      : 410 ppm                  │
│    PM2.5    : 3.2 ug/m3                │ 1 Column of 10 Rows
│    HCHO     : 0.0 ppb                  │ (Signature Colors,
│    VOC      : 1 idx                    │  Font: Montserrat-14,
│    NOx      : 0 idx                    │  Step: 24px)
│    Temp     : 22.4 C                   │
│    Humidity : 46.5 %RH                 │
│    PM1.0    : 1.8 ug/m3                │
│    PM4.0    : 4.1 ug/m3                │
│    PM10     : 5.0 ug/m3                │
├────────┬───────┬───────┬───────┬───────┤
│ [ALL]  │ GRAPH │ CARDS │ SETUP │ TOOLS │ Nav Tabs (H: 26px)
└────────┴───────┴───────┴───────┴───────┘
```

* **Row 0 Centered Summary Banner (Unified Hazard State & Immediate Sync):**
  - **Warm-Up State:** Displays `SEN69C WARMING UP...` in cyan (`#38BDF8`) until the first valid sensor frame arrives.
  - **Normal Clean Air:** Displays `AIR: NORMAL • PM2.5 AQI: XX • CULPRIT: NONE` in Landscape (or `AIR: NORMAL • PM2.5 AQI: XX` in Portrait) in crisp **green** matching Top Bar `AIR: OK`, while still reporting live calculated EPA PM2.5 AQI without mismatched amber colors when all channels are below Caution thresholds.
  - **Caution Threat State:** Displays `CAUTION: <SENSOR> (<VAL>) • AQI: XX • VENTILATE` in Landscape (or `CAUTION: <SENSOR> (<VAL>) • AQI: XX` in Portrait) in alert yellow (`#FEF08A`) with an amber border (`#F59E0B`), matching Top Bar `! CAUTION !` / `CAUT (Xm)` immediately upon switching back to Screen 1. Compact sensor names (`CO2`, `PM2.5`, `HCHO`, `VOC`, `NOx`, `PM1.0`, `PM4.0`, `PM10`) render with zero text clipping.
  - **Toxic Threat State:** Displays `TOXIC: <SENSOR> (<VAL>) • AQI: XX • EVACUATE` in Landscape (or `TOXIC: <SENSOR> (<VAL>) • AQI: XX` in Portrait) in warning red (`#FCA5A5`) with a crimson border (`#DC2626`), matching Top Bar `! TOXIC !` / `TOXIC (Xm)` with zero delay.
* **Three-Tone Row Cards & Left Accent Bars:** Each row renders an alternating dark card (`#131E33` / `#0F172A`) with a `3 px` signature left color strip, crisp silver sensor label, neon signature value, and muted unit (`°F` / `°C`).
* **Tap-to-Graph Shortcut & Long-Press Reorder:** Single-tap any sensor row to jump directly to **Screen 2 (`GRAPH`)** soloed on that metric; **long-press (&ge; 600 ms)** to swap/reorder any sensor row (saved to NVS).
* **Dynamic Threat Highlighting:** When any individual sensor enters Caution or Toxic range, its entire row card shifts to warm amber (`#3B2606`) or deep crimson (`#3F0D12`) with matching border/value contrast even when alerts are muted.
* **Signature Sensor Colors:**
  - `CO2`: Electric Cyan (`#00E5FF`)
  - `Temp`: Coral Red (`#FF5252`)
  - `PM2.5`: Vivid Amber (`#FF9100`)
  - `Humid`: Sky Blue (`#40C4FF`)
  - `HCHO`: Neon Magenta (`#FF4081`)
  - `PM1.0`: Bright Yellow (`#FFEA00`)
  - `VOC`: Lime Green (`#76FF03`)
  - `PM4.0`: Aqua Teal (`#1DE9B6`)
  - `NOx`: Vivid Violet (`#E040FB`)
  - `PM10`: Orange-Red (`#FF6E40`)

---

### Screen 2: `2: GRAPH` — Real-Time 10-Sensor Trend Graph & Solo Filter

Plots a scrolling 120-point historical line graph of your air quality trends. In multi-trace mode, each sensor is normalized (0–1000 scale) between its minimum and maximum range so all 10 traces can be compared together.

```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          ((•))  [🏠]  │
├────────────────────────────────────────────────────────┤
│ ┌────────────────────────────────────────────────────┐ │
│ │  ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ ~ │ │
│ │   [Normalized 120-Point Multi-Trace Scrolling Line]│ │
│ │  _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ │ │
│ └────────────────────────────────────────────────────┘ │
│ [ Trace: [ALL 10 SENSORS] (Tap to Solo)              ] │
├────────────┬─────────────┬─────────────┬───────────────┤
│   1: ALL   │ [ 2: GRAPH] │   3: CARDS  │   4: SETUP    │
└────────────┴─────────────┴─────────────┴───────────────┘
```

* **Interactive Trace Solo Button & Tap-to-Solo Navigation:** Tap any sensor row on Screen 1 or any card on Screen 3 to jump directly to Screen 2 soloed on that sensor (with a color-matched chart frame, `4×5` dark gridlines, live reading + 1h range bar, and instant cyan press halo feedback on interactive buttons). Or tap the bar below the chart to cycle through all 10 sensors and back to `[ALL 10]`.

---

### Screen 3: `3: CARDS` — Custom 6-Sensor Dashboard (Long-Press Configurable)

Displays a 3&times;2 grid of large, high-contrast place-cards for your 6 most important metrics. Each card is framed in the assigned sensor's signature color.

```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          ((•))  [🏠]  │
├────────────────────────────────────────────────────────┤
│ ┌──────────────┐ ┌──────────────┐ ┌──────────────────┐ │
│ │   CO2  (ppm) │ │ PM2.5 (ug/m3)│ │   HCHO   (ppb)   │ │
│ │     410      │ │      3.2     │ │       0.0        │ │
│ └──────────────┘ └──────────────┘ └──────────────────┘ │
│ ┌──────────────┐ ┌──────────────┐ ┌──────────────────┐ │
│ │  VOC   (idx) │ │  Temp (degC) │ │   Humid  (%RH)   │ │
│ │       1      │ │     22.4     │ │        46        │ │
│ └──────────────┘ └──────────────┘ └──────────────────┘ │
├────────────┬─────────────┬─────────────┬───────────────┤
│   1: ALL   │   2: GRAPH  │ [ 3: CARDS] │   4: SETUP    │
└────────────┴─────────────┴─────────────┴───────────────┘
```

* **22 px Hero Typography & Dynamic Alert Tinting:** Cards render `12 px` metric titles, bold `22 px` hero values, and `12 px` units (`°F` / `°C`). During a Caution or Toxic alert, the affected card dynamically shifts both its fill and border to warm amber (`#3B2606` / `#FACC15`) or crimson (`#3F0D12` / `#EF4444`).
* **Tap-to-Graph & Long-Press Assign:** Single-tap any card to inspect its 1-hour trend on Screen 2; **long-press (&ge; 0.6 seconds)** to assign any of the 10 sensors to that slot (saved to NVS flash across reboots).

---

### Screen 4: `4: SETUP` — Network, Password Reveal, Alerts Toggle, SD FIFO Log & Power

Your on-device control center for Wi-Fi credentials, password verification, local timezone selection, Daylight Saving Time adjustment, Master Alerts toggle, MicroSD offline logging, 3-state power modes, and display backlight brightness.

```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          ((•))  [🏠]  │
├────────────────────────────────────────────────────────┤
│ [ Your_WiFi_SSID            ]  [     Connected!      ] │
│ [ •••••••••••••••• ] [ Show ]  IP: 192.168.1.50      │
│                                Sig: -58dBm | /logs     │
│ [ PST/PDT (UTC-8) ]  [x]DST   [x]Alerts   [x]SD Log    │
│ [     ON     ]   [  DISP OFF + HASS  ]   [    OFF    ] │
│ Brightness: 80%                           [  Temp   ]  │
│ [================================O------] [   °F    ]  │
├───────────┬───────────┬───────────┬───────────┬────────┤
│  1: ALL   │  2: GRAPH │  3: CARDS │[ 4: SETUP ]  5: TOOLS│
└───────────┴───────────┴───────────┴───────────┴────────┘
```

* **Rows 1–2 — 2-Column Network Split (Zero Touch/Visual Interference in Landscape):**
  - **Left Column (Credentials):**
    - **`Wi-Fi SSID` Box (Top Left):** Tap to open the touch keyboard and enter your 2.4 GHz network name.
    - **`Password` Box & `[ Show ]` / `[ Hide ]` Button (Below SSID):** Separated cleanly underneath the SSID box; tap `[ Show ]` to reveal plaintext password or `[ Hide ]` to mask with asterisks.
  - **Right Column (Action & Live Status):**
    - **`[ Save & Join ]` / `[ Connected! ]` Button (Top Right):** Separated horizontally from the Password box to prevent accidental taps; triggers a non-blocking single-shot Wi-Fi connection.
    - **Live IP Address (`IP: <probe-ip>`):** Positioned directly below the action button (never adjacent to the SSID box).
    - **Passive Signal & Web Portal Line (`Sig: -XXdBm | /logs`):** Displays live passive Wi-Fi beacon RSSI (or `SD: Port 80 (/logs)` / `SD: Ready (Offline)` when disconnected) on a clipped single line. The built-in local web portal serves both **`http://<probe-ip>/logs`** (MicroSD CSV log downloads) and **`http://<probe-ip>/update`** (Wireless OTA Firmware Updater). *(In Portrait mode, the controls stack cleanly row-by-row with `WiFi: IP <ip> (-XX dBm)` and `Logs: http://<ip>/logs`.)*
* **Row 3 (Timezone, DST, Life-Safety Alerts & Offline SD Checkboxes):**
  - **Timezone Roller:** Select your home timezone region (`PST/PDT`, `MST/MDT`, `CST/CDT`, `EST/EDT`, `MST NoDST`, or `UTC/GMT`).
  - **`[x] DST (+1h)` Checkbox:** Check when Daylight Saving Time is active (+1h offset); uncheck for Standard Time (e.g. winter). Saves immediately.
  - **`[x] Alerts` Checkbox:** Toggle on/off master life-safety alerts. Unchecking immediately silences active alarms, hides any open alert popup, restores slate backgrounds, and sets the top badge to `ALERTS OFF` while keeping live sensor readouts running (synced cleanly both on-screen and from Home Assistant).
  - **`Unit: °F` / `Temp °F` (`°F / °C`) Toggle Button:** Located on Screen 4 (`Unit: °F` beside `SD Log` in Portrait; `Temp °F`/`°C` beside the Brightness slider in Landscape). Tap anytime to switch between Fahrenheit (`°F`) and Celsius (`°C`) instantaneously across all screens and save to NVS flash without rebooting.
  - **`[x] SD Log` Checkbox:** Arms automatic offline telemetry logging to the onboard MicroSD card whenever Wi-Fi is disconnected.
    > [!IMPORTANT]
    > **How SD Logging Works:**
    > * **Online with Wi-Fi (Primary):** Home Assistant is your primary real-time logging engine. While connected to Wi-Fi, the probe **intentionally suspends MicroSD writes** to eliminate flash memory wear and prevent SPI bus contention with the primary Sensirion SEN69C laser sensor (`GPIO 18`).
    > * **Offline / No Wi-Fi (Secondary Failover):** When Wi-Fi is disconnected (or out of range) **AND** this `[x] SD Log` checkbox is checked, the probe actively logs all 10 environmental metrics to `/SD:/LOGS/LOG_xxxx.CSV` every 10 seconds.
    > * Checking this box while sitting at your desk connected to Wi-Fi will *not* produce immediate SD card writes—this is normal, intentional failover behavior.
* **Row 4 (3-State Power Mode Buttons & Bidirectional HASS Control):**
  - **`ON`:** LCD display on, SEN69C actively sampling every 5s, and Home Assistant streaming active.
  - **`DISP OFF + HASS` (Bedroom / Zero-Heat Mode):** Turns off the LCD backlight (0% PWM) to eliminate screen light at night and eliminate display heat for maximum temperature accuracy, while keeping Wi-Fi and Home Assistant reporting 100% active. *Local touchscreen taps give a 15-second peek; selecting `Display OFF + HASS` remotely from Home Assistant blanks the display immediately.*
  - **`OFF` (Standby):** Turns off the screen, stops the SEN69C fan/laser, confirms `Power OFF (Standby)` state to Home Assistant before disconnecting, and puts networking into standby. Tap the screen to wake back to `ON` mode (automatically syncing Screen 4 buttons).
* **Row 5 (Brightness Slider & `°F / °C` Temperature Unit Toggle):**
  - **Brightness Title & Slider:** Displays real-time brightness percentage (`Brightness: 80%`) and adjusts LCD backlight PWM from `5%` to `100%`, saving permanently to NVS flash upon release. Fully synchronized bidirectionally with Home Assistant's **`Screen Brightness`** slider (`number.air_quality_probe_display_brightness`).
  - **Temperature Unit Button (`Temp °F` / `Temp °C`):** Switches live temperature units across all screens immediately without rebooting. *(Display rotation controls now live cleanly on Screen 5 `TOOLS`.)*

---

### Screen 5: `TOOLS` — SEN69C Maintenance, 3-Way Rotation, Alerts+Wake Timing, LiPo Status & USB SD Export

Dedicated screen for hardware maintenance commands, direct 3-way orientation buttons (`Rotate Left` / `Vertical` / `Rotate Right`), optional LiPo battery voltage readout, synced **Alerts + Wake Display** toggle, configurable **Alarm ON / Alarm OFF** repeat timing dropdowns, and direct USB MicroSD log offloading:

```
┌────────────────────────────────────────────────────────┐
│ 11:25:40 PM         [ AIR: OK ]          [▓]  ((•)) [🏠] │
├────────────────────────────────────────────────────────┤
│ SEN69C Maintenance & Display Rotation                  │
│ [ Fan Self-Clean (10s) ]   [ SHT4x Heater Pulse ]      │
│ Display Rotation (Save & Reboot):                      │
│ [  Rotate Left  ]   [   Vertical   ]   [  Rotate Right ]│
│            LiPo Battery: 82% (3.98 V)                  │  <-- Hidden if no battery
│ [              Alerts + Wake Disp: ON               ]  │  <-- Synced w/ Setup & HASS
│ ON:  [ 5 min   v ]         OFF: [ 5 min   v ]          │  <-- 1m, 5m, 10m, 15m, 30m, 1h
│ [              Export SD Logs to USB               ]   │
├───────────┬───────────┬───────────┬───────────┬────────┤
│    ALL    │   GRAPH   │   CARDS   │   SETUP   │ [TOOLS]│
└───────────┴───────────┴───────────┴───────────┴────────┘
```

* **`Fan Self-Clean (10s)` Button:**
  - Sends I²C command `0x5607` directly to the Sensirion SEN69C to spin the internal particle-sampling fan at maximum RPM for 10 seconds to blow out accumulated dust.
* **`SHT4x Heater Pulse` Button:**
  - Pauses continuous measurement (`0x0104`), activates the internal SHT4x 200 mW anti-creep heater pulse (`0x6765`) over I²C to bake off high-humidity polymer creep, and automatically resumes continuous measurement (`0x0021`) once finished.
* **Visual Feedback During Maintenance:** The screen flashes red during execution and displays a centered **`COMPLETE`** modal pop-up for 5 seconds when finished.
* **Display Rotation (`Rotate Left` | `Vertical` | `Rotate Right`):**
  - Active mode is highlighted green; tapping either other stance saves to NVS and performs a 1-second warm reboot.
* **Optional LiPo Battery Readout (`LiPo Battery: XX% (X.XX V)`):**
  - Displayed automatically **only** when a physical 1S LiPo cell is detected on `JP2`/`GPIO 34`. Completely hidden when USB-powered without a battery.
* **`[ Alerts + Wake Disp: ON / OFF ]` Button (Synced with Setup & Home Assistant):**
  - Placed directly beneath the LiPo Battery readout. Toggling this button immediately synchronizes with the `[x] Alerts` checkbox on Screen 4 (`SETUP`) and `switch.air_quality_probe_probe_alerts_enabled` in Home Assistant.
  - When **ON**, active caution/toxic alarms automatically wake the display out of `DISP OFF` mode and return it to sleep once the alarm pauses or clears.
* **`Alarm ON` & `Alarm OFF` Dropdowns (`1 min`, `5 min`, `10 min`, `15 min`, `30 min`, `1 hr`):**
  - **`Alarm ON`:** Sets how long an alarm stays actively flashing / display awake per burst.
  - **`Alarm OFF`:** Sets how long the alarm holds silent (after timing out or after tapping to silence) before automatically repeating until the air hazard clears. Saved permanently to NVS flash.
* **`[ Export SD Logs to USB ]` Green Button:**
  - Triggers asynchronous background streaming of all offline CSV telemetry logs stored on the MicroSD card across the USB-C cable to your connected PC without removing the card—keeping the touchscreen responsive throughout the transfer. See Section 7 for full details.

---

## 7. MicroSD Offline Logging & 3-Way Offload Methods

The probe features complete store-and-forward environmental telemetry logging to an onboard MicroSD card.

### Primary Real-Time Recording vs. Secondary Offline Failover

To maximize sensor accuracy, protect MicroSD flash memory from premature write fatigue, and guarantee zero bus latency for the primary Sensirion SEN69C laser sensor (`GPIO 18`), the probe operates a **two-tier logging hierarchy**:

1. **Tier 1: Home Assistant Primary (Online Mode)**
   * **Trigger:** Active Wi-Fi and Home Assistant connection (green Wi-Fi signal icon and green Home Assistant house icon).
   * **How it records:** The probe streams all 10 environmental metrics in real-time over the network via ESPHome Native API (`TCP port 6053`) every second directly to Home Assistant. Home Assistant automatically records historical states and graphs in its database.
   * **MicroSD Behavior:** MicroSD card writing is **deliberately suspended** while Wi-Fi is connected.
2. **Tier 2: MicroSD Offline Failover Buffer (Offline Mode)**
   * **Trigger:** Wi-Fi is disconnected (or out of range) **AND** the `[x] SD Log` checkbox is enabled on Screen 4.
   * **Cadence & Format:** The probe logs a new line every **10 seconds** to `/SD:/LOGS/LOG_xxxx.CSV` with synchronized UTC timestamps.
   * **Capacity & Rollover:** Each file holds up to **1,000 rows** (~2 hours and 46 minutes of continuous offline data). A new file (`LOG_0002.CSV`, `LOG_0003.CSV`) is only created when the current file fills 1,000 rows or after an existing file is synced to Home Assistant.
   * **First-In-First-Out (FIFO) Overwrite:** If remaining free space on the card drops below 20 MB, the logger automatically deletes the oldest CSV file to prevent disk exhaustion.
3. **Tier 3: Automatic Reconnect & Store-and-Forward Sync**
   * **Trigger:** Wi-Fi and Home Assistant connection are restored.
   * **How it syncs:** The probe automatically scans `/SD:/LOGS` for any un-synced `.CSV` files, uploads them to Home Assistant via webhook (`POST /api/webhook/air_probe_sync`), and renames each file from `.CSV` to **`.SYN`** upon receiving HTTP `200 OK`.
   * **Understanding `.SYN` Files:** Any file ending in `.SYN` indicates offline telemetry that has already been safely uploaded to Home Assistant.

> [!NOTE]
> **Why do I only see a few files when running `OFFLOAD_SD_LOGS.bat`?**  
> If your probe has been sitting at your desk connected to Wi-Fi, it has not generated new offline SD files because Home Assistant was already capturing all data online. You will only see past offline recordings or files already marked `.SYN`. To test offline logging, disconnect from Wi-Fi for 5 minutes with `[x] SD Log` checked, then offload!

### Choosing the Right Log Offload Method

| Offload Method | When to Use | Connection Needed | How It Works |
| :--- | :--- | :--- | :--- |
| **Method 1: Automatic HASS Sync** | **Default / Smart Home** | Wi-Fi connected to Home Assistant | Probe automatically uploads CSVs to Home Assistant via webhook when Wi-Fi connects. Zero manual clicks. |
| **Method 2: Direct Probe Web Server** | **Local Browser / Quick Download** | Phone, tablet, or PC on local Wi-Fi | Open `http://<probe-ip>/logs` in your browser to view a web table and click green **`[Download CSV]`** buttons. |
| **Method 3: Export SD to USB** | **Off-Grid / Field / No Wi-Fi** | USB-C data cable to Windows PC | Launch `OFFLOAD_SD_LOGS.bat` on PC, tap **`Export SD to USB`** on Screen 5, and files stream directly over cable. |

---

### Method 1: Automatic Store-and-Forward Sync to Home Assistant (Zero-Touch)
* **When to Use:** Ideal for everyday smart home deployments where you want all offline telemetry captured during internet/router outages to seamlessly merge into Home Assistant without any human intervention.
* **How It Works:**
  1. When Wi-Fi reconnects and Home Assistant connects to the probe over ESPHome Native API (TCP port 6053), the probe discovers Home Assistant's local IP address.
  2. The background sync worker scans `/SD:/LOGS` for un-synced CSV files and streams them via HTTP POST to Home Assistant:
     ```http
     POST http://<homeassistant_ip>:8123/api/webhook/air_probe_sync?filename=LOG_xxxx.CSV
     ```
  3. Upon receiving HTTP `200 OK`, the probe renames the file from `.CSV` to `.SYN` (standard 8.3 FAT extension) so it is never uploaded twice.
  4. Screen 4 displays live status: `"SD: http://<ip>/logs | All Synced"`.
* **Home Assistant Automation YAML:** Add this to your `automations.yaml`:
  ```yaml
  - id: 'air_probe_log_receiver'
    alias: 'Air Quality Probe - Receive Offline SD Logs'
    description: 'Receives and stores offline telemetry CSV uploads from the probe'
    trigger:
      - platform: webhook
        webhook_id: 'air_probe_sync'
        allowed_methods:
          - POST
        local_only: true
    action:
      - action: system_log.write
        data:
          message: "Air Probe uploaded log file: {{ trigger.query.filename }}"
          level: info
      - action: notify.persistent_notification
        data:
          title: "Air Probe Log Synced"
          message: "New offline telemetry log {{ trigger.query.filename }} received."
  ```

---

### Method 2: Direct Probe Web Server (Browser & Lovelace Iframe)
* **When to Use:** Use when you want to quickly download a specific CSV log directly onto your phone, iPad, or computer without opening Home Assistant or plugging in a cable.
* **How to Use:**
  1. Make sure your device (phone, laptop) is on the same local Wi-Fi network as the probe.
  2. Look at Screen 4 ("4: SETUP") on the probe to find your live web link: `http://<probe-ip>/logs` (e.g. `http://192.168.1.50/logs`).
  3. Open that URL in any web browser.
  4. An interactive dark-mode dashboard displays all files, file sizes, and green **`[ Download CSV ]`** buttons. Tap any button to download the file directly.
* **Home Assistant Lovelace Dashboard Card:** Embed the live log offloader directly in your Home Assistant UI with a Webpage (Iframe) card:
  ```yaml
  type: iframe
  url: http://192.168.1.50/logs
  aspect_ratio: 75%
  title: Air Probe SD Logs
  ```

---

### Method 3: Export SD to USB (Field / Offline Cable Offload)

```
┌───────────────────────────┐      USB-C Cable (115200 Baud)     ┌───────────────────────────┐
│     AIR QUALITY PROBE     │ ─────────────────────────────────> │         YOUR PC           │
│                           │                                    │                           │
│ 1. Tap [Export SD to USB] │  === EXPORT_BEGIN ===              │ Double-click:             │
│ 2. Reads /SD:/LOGS/       │  === START_FILE: LOG_0001.CSV ===  │ OFFLOAD_SD_LOGS.bat       │
│ 3. Streams CSV via UART0  │  [Raw Telemetry Lines...]          │                           │
│ 4. Completes transfer     │  === END_FILE: LOG_0001.CSV ===    │ Saves into:               │
│                           │  === EXPORT_COMPLETE ===           │   \SD_Logs\LOG_0001.CSV   │
└───────────────────────────┘                                    └───────────────────────────┘
```

#### When to Use:
* **Off-Grid Field Deployments:** When operating the probe on a portable battery pack or in locations without Wi-Fi (e.g. workshops, new construction, garages, RVs, outdoor testing).
* **Initial Setup / No Network:** When Wi-Fi is not yet configured or is temporarily down.
* **Zero Disassembly:** Avoids ever having to remove the probe from its 3D enclosure or eject the delicate MicroSD card.

#### Step-by-Step Instructions:
1. **Connect Probe to Computer:**  
   Plug your Air Quality Probe into your Windows PC using a standard USB-C data cable.
2. **Launch the Receiver Tool on PC:**  
   Open your firmware update folder (`email_updates\v58` or extracted zip) and double-click:
   ```text
   OFFLOAD_SD_LOGS.bat
   ```
   *(Or right-click `offload_logs.ps1` and select "Run with PowerShell".)*  
   The tool will automatically scan COM ports, connect to your probe at 115200 baud, and display:
   ```text
   [CONNECTED] Detected Air Quality Probe on COM6.
   Listening on COM6 at 115200 baud... (Waiting for Export button tap)
   ```
3. **Trigger Export on Probe Screen:**  
   - On the probe touchscreen, tap Tab 5 (**`5: TOOLS`**) along the bottom navigation bar.
   - Tap the green button in Row 4: **`Export SD to USB`**.
4. **Automatic File Capture:**  
   The probe reads `/SD:/LOGS`, transmits a start delimiter, streams the CSV content, and sends a completion handshake. The PC terminal will immediately report:
   ```text
   [*] Received EXPORT_BEGIN trigger from probe!
   [+] Downloading LOG_0001.CSV...
   [OK] Saved LOG_0001.CSV (42.5 KB)
   [SUCCESS] All files exported successfully!
   ```
5. **Access Your CSV Files:**  
   The script automatically creates an **`SD_Logs\`** folder right inside your update directory and saves every CSV file with its original timestamp and formatting, ready to open in Microsoft Excel, Google Sheets, or Python pandas!

---

## 8. What All 10 SEN69C Sensors Mean & Regulatory Safety Thresholds

| Sensor & Color | Unit | What It Measures | Baseline (Normal) | Caution (Flashing Yellow) | Toxic / Hazard (Flashing Red) | Regulatory Reference Standard |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **CO2** (Carbon Dioxide)<br>Electric Cyan (`#00E5FF`) | `ppm` | Exhaled breath accumulation & room ventilation freshness (NDIR optical sensor). | 400 – 999 ppm | &ge; 1,000 ppm<br>*(Ventilate room)* | &ge; 2,000 ppm<br>*(Cognitive impairment / OSHA PEL)* | ASHRAE Standard 62.1 / OSHA 29 CFR 1910.1000 |
| **PM2.5** (Fine Dust)<br>Vivid Amber (`#FF9100`) | `µg/m³` | Fine inhalable particles (&le;2.5 µm) from wildfire smoke, cooking, pets, and smog. | 0.0 – 11.9 µg/m³ | &ge; 12.0 µg/m³<br>*(Moderate)* | &ge; 35.5 µg/m³<br>*(EPA Unhealthy / Hazardous)* | EPA NAAQS Clean Air Act Standard |
| **PM10** (Coarse Dust)<br>Orange-Red (`#FF6E40`) | `µg/m³` | Coarse airborne particles (&le;10.0 µm) such as pollen, pet dander, mold spores, and household dust. | 0.0 – 53.9 µg/m³ | &ge; 54.0 µg/m³ | &ge; 150.0 µg/m³<br>*(EPA 24-hr standard / OSHA nuisance)* | EPA 40 CFR Part 50 / OSHA PEL |
| **PM1.0** (Ultrafine Dust)<br>Bright Yellow (`#FFEA00`) | `µg/m³` | Sub-micron particles (&le;1.0 µm) from combustion, 3D printing, and vape/smoke aerosols. | 0.0 – 9.9 µg/m³ | &ge; 10.0 µg/m³ | &ge; 25.0 µg/m³<br>*(Deep lung penetration)* | WHO Global Air Quality Guidelines |
| **PM4.0** (Respirable Dust)<br>Aqua Teal (`#1DE9B6`) | `µg/m³` | Medium respirable dust particles (&le;4.0 µm) entering deep bronchial airways. | 0.0 – 24.9 µg/m³ | &ge; 25.0 µg/m³ | &ge; 50.0 µg/m³<br>*(Respirable dust hazard)* | OSHA Respirable Fraction Guidelines |
| **HCHO** (Formaldehyde)<br>Neon Magenta (`#FF4081`) | `ppb` | Carcinogenic chemical off-gassing from adhesives, 3D printers, resins, carpets, and pressed wood. | 0.0 – 79.9 ppb | &ge; 80.0 ppb<br>*(WHO 30m guideline)* | &ge; 100.0 ppb<br>*(ACGIH TLV / NIOSH 15m ceiling)* | WHO 30m Guideline (80 ppb) / ACGIH TLV (100 ppb) / OSHA PEL (750 ppb) |
| **VOC** (VOC Index)<br>Lime Green (`#76FF03`) | `idx`<br>(1–500) | Volatile Organic Compounds from cleaning sprays, solvents, cooking odors, and paints. **100 = 24h average baseline.** | 1 – 149 idx | &ge; 150 idx<br>*(Chemical spike)* | &ge; 250 idx<br>*(High chemical contamination)* | German Federal Environment Agency (UBA) |
| **NOx** (NOx Index)<br>Vivid Violet (`#E040FB`) | `idx`<br>(1–500) | Nitrogen Oxides from gas stoves, ovens, candles, fireplaces, or vehicle exhaust. **1 = clean air baseline.** | 1 – 19 idx | &ge; 20 idx<br>*(Gas burner active)* | &ge; 50 idx<br>*(Combustion hazard / Hood required)* | EPA Ambient Air / CDC Indoor Hazard |
| **Temp** (Temperature)<br>Coral Red (`#FF5252`) | `°C / °F` | Ambient room temperature with internal thermal compensation. | 18.0 – 26.9 °C | &lt; 18.0 °C or &ge; 27.0 °C | &lt; 10.0 °C or &ge; 35.0 °C<br>*(95°F OSHA Heat Stress)* | OSHA Heat Illness Prevention / ASHRAE 55 |
| **Humid** (Relative Humidity)<br>Sky Blue (`#40C4FF`) | `%RH` | Indoor moisture level. High humidity (>60%) promotes rapid mold and pathogen propagation. | 30 – 59 %RH | &lt; 30 %RH or &ge; 60 %RH | &lt; 20 %RH or &ge; 75 %RH<br>*(CDC mold pathogen hazard)* | CDC / NIOSH Dampness & Mold Standards |

---

## 9. Complete List of Home Assistant Entities (18 Core + Optional Battery Level & Voltage)

Once added to Home Assistant, your **Air Quality Probe** device page exposes **18 core entities**—plus optional **`Battery Level`** (`%`) and **`Battery Voltage`** (`V`) entities (**20 total**) whenever a 1S LiPo cell is physically installed:

| Category | Home Assistant Entity ID | Friendly Name | Description / Automation Use |
| :--- | :--- | :--- | :--- |
| **SEN69C Sensors (10)** | `sensor.air_quality_probe_carbon_dioxide`<br>`sensor.air_quality_probe_pm_2_5_fine_dust`<br>`sensor.air_quality_probe_formaldehyde`<br>`sensor.air_quality_probe_voc_index`<br>`sensor.air_quality_probe_nox_index`<br>`sensor.air_quality_probe_temperature`<br>`sensor.air_quality_probe_relative_humidity`<br>`sensor.air_quality_probe_pm_1_0_ultrafine`<br>`sensor.air_quality_probe_pm_4_0_respirable`<br>`sensor.air_quality_probe_pm_10_0_coarse` | Carbon Dioxide<br>PM &lt;2.5 Fine Dust<br>Formaldehyde<br>VOC Index<br>NOx Index<br>Temperature<br>Relative Humidity<br>PM &lt;1.0 Ultrafine<br>PM &lt;4.0 Respirable<br>PM &lt;10.0 Coarse | Live telemetry updated every 5 seconds with full Home Assistant long-term statistics (`state_class: measurement`). |
| **Overall Status (1)** | `sensor.air_quality_probe_air_quality_status` | Air Quality Status | Text summary (`GOOD`, `MODERATE`, `POOR - VENTILATE`, `HAZARDOUS`) for dashboard badges or TTS voice announcements. |
| **Optional LiPo Battery (2)** | `sensor.air_quality_probe_battery_level`<br>`sensor.air_quality_probe_battery_voltage` *(Only when LiPo installed)* | Battery Level<br>Battery Voltage | Battery percentage (`0–100%`, `device_class: battery`) and cell voltage (`V`, 2 decimals, `device_class: voltage`). Automatically omitted from Home Assistant discovery if running on USB power without a battery. |
| **Power Mode Control (1)** | `select.air_quality_probe_probe_power_mode` | Probe Power Mode | Bi-directional dropdown (`Power ON`, `Display OFF + HASS`, `Power OFF (Standby)`). Remotely switch modes from Home Assistant with immediate display blanking and clean standby ACK. |
| **Display Orientation Control (1)** | `select.air_quality_probe_display_orientation` | Display Orientation | Bi-directional dropdown (`Vertical (Portrait)`, `Landscape Right`, `Landscape Left`). Remotely switch between all 3 Enclosure 7 orientations with automatic 1-second reboot! |
| **Screen Brightness Slider (1)** | `number.air_quality_probe_display_brightness` | Screen Brightness | Bidirectional slider (`5%`–`100%`, step `1%`). Synchronized in real time with the Screen 4 brightness slider, backlight PWM, and NVS flash. |
| **Master Alerts Toggle (1)** | `switch.air_quality_probe_probe_alerts_enabled` | Probe Life-Safety Alerts | Remotely enable or mute OSHA/EPA warning sirens and screen flashes from Home Assistant (bidirectional sync with Screen 4 & Screen 5). |
| **Sensor Maintenance (2)** | `button.air_quality_probe_sen69c_fan_self_clean_10s`<br>`button.air_quality_probe_sen69c_sht4x_anti_creep_heater_pulse` | SEN69C Fan Self-Clean (10s)<br>SEN69C SHT4x Anti-Creep Heater Pulse | Press in Home Assistant (or directly on Screen 5) to trigger a 10-second high-RPM fan dust blowout or pulse the internal SHT4x humidity sensor heater. |
| **Firmware Update (1)** | `update.air_quality_probe_firmware` *(object ID: `air_probe_firmware`)* | Firmware Update | Native ESPHome API v1.10 Update entity showing installed/latest firmware version, live OTA progress %, and remote Check/Install triggers (pairs with the optional midnight 12:00 AM Yes/No Home Assistant package). |

---

## 10. Device Placement, Optional 1S LiPo Battery & Maintenance

* **Optional 1S LiPo Battery Support (`JP2` / `GPIO 34` Protection):**
  - On **E32R28T / Enclosure 7** units with a `3.7 V` 1S LiPo cell installed in `JP2` (charged via the onboard `TP4054` IC when USB-C is plugged in), the probe automatically detects the battery via an anti-aliased **`333 Hz` (`3 ms`)** multi-feature `GPIO 34` (`ADC1_CH6`) waveform classifier (`128` samples = `384 ms` window with `0.970×` divider trim: real LiPo cells clamp `p95–p5 <= 13 mV`, `MAD <= 4.1 mV`, and step-delta `<= 4.1 mV`, whereas an open-circuit `TP4054` `~24 ms` sawtooth swings `p95–p5 >= 62 mV`, `MAD >= 16.8 mV`, and step-delta `>= 15.2 mV`).
  - **When Battery Is Installed:** Displays the 5-level battery icon beside Wi-Fi, shows live `LiPo Battery: XX% (X.XX V)` on Screen 5 (`TOOLS`), exposes both **`Battery Level` (`%`)** and **`Battery Voltage` (`V`)** in Home Assistant, and activates 2-stage low-battery cell protection:
    - **Stage 1 Low Battery (`<= 3.50 V`, clears `>= 3.62 V`):** Triggers a dismissible **`! LOW BATTERY !`** warning popup (`Plug in USB-C to recharge`), sets the status badge to `LOW BAT`, and caps active screen brightness at `<= 25%`.
    - **Stage 2 Critical Battery (`<= 3.30 V` sustained `10 s`):** Displays **`! CRITICAL BATTERY !`** for `3 s`, blanks the LCD (`0%`), powers down the SEN69C sensor, and enters ESP32 deep sleep (`30 s` timer wakeup). On wake, if voltage remains `< 3.55 V` without a USB-C charger, it immediately returns to deep sleep to protect the cell against over-discharge.
  - **When No Battery Is Connected (or Hot-Removed):** All battery icons, Screen 5 readouts, and low-battery warnings/protections remain completely hidden and inactive. If unplugged live while Home Assistant is connected, the probe marks `Battery Level` / `Battery Voltage` missing (`unavailable`) and briefly cycles the ESPHome Native API connection so Home Assistant re-runs discovery cleanly with zero power cycle.

* **Vertical Chimney Airflow:** Stand the unit upright on its base. The enclosure features a dual-chamber thermal chimney that pulls room air through lower front intake slots and expels air out the top rear exhaust, keeping sensor chambers isolated from internal electronics heat.
* **Breathing Height Placement:** Place the probe 1.0 m to 1.5 m (3 to 5 ft) above floor level (seated or sleeping breathing height), away from direct sunlight, heating radiators, humidifier mists, or drafts.
* **Monthly Fan Self-Clean:** Every 30 to 60 days, tap **`SEN69C Fan Self-Clean (10s)`** on **Screen 5 (`5: TOOLS`)** (or press the button in Home Assistant) to run the Sensirion high-RPM dust blow-out cycle. The screen will flash red during the 10-second clean and display a **`COMPLETE`** pop-up for 5 seconds when finished.
* **SHT4x Anti-Creep Heater:** In continuously damp environments (>75% RH), tap **`SEN69C SHT4x Anti-Creep Heater Pulse`** on **Screen 5 (`5: TOOLS`)** (or trigger from Home Assistant) to burn off accumulated polymer moisture creep. The screen flashes red during the pulse/settle cycle and shows **`COMPLETE`** for 5 seconds upon completion.

---

## 11. Wireless Firmware Updates (OTA) — Web Portal & Home Assistant Auto-Check

Starting with **Firmware `v58` (`v058`)**, your Air Quality Monitoring Probe supports safe, signed **Over-the-Air (OTA)** wireless updates—both **with Home Assistant** and **completely standalone without Home Assistant**.

### One-Time USB Bootstrap (`v58`)

If your probe is currently running **`v57` or older**, you need **one final USB flash** using **`FLASH_AIR_PROBE_v58.bat`** from the extracted `v58.zip` bundle:
* This one-time flash installs the **MCUboot dual-slot bootloader** (`0x1000`) alongside the signed `v58` firmware (`0x20000`).
* All of your saved **Wi-Fi credentials, timezone, DST, brightness, orientation, and Home Assistant settings** stored in NVS flash (`0x250000`) are **preserved untouched**.
* Every firmware update from **`v59` onward** is **100% wireless** — no USB cable or PC flasher required!

---

### Method 1: Standalone Web Portal (`/update`, No Home Assistant Required)

Use this method if you do **not** run Home Assistant, or whenever you want to update a single probe directly from your phone, tablet, or computer:

1. Connect your phone or PC to the **same local Wi-Fi network** as your probe.
2. Find your probe's IP address on **Screen 4 (`4: SETUP`)** (for example, `192.168.1.50`).
3. Open a web browser and go to:
   ```text
   http://<probe-ip>/update
   ```
   *(You can also click the purple **`Firmware Update (v059)`** button at the top of `http://<probe-ip>/logs`, or **`OTA Update`** inside the tablet dashboard at `http://<probe-ip>/`.)*
4. **Online Update (from GitHub):** The page automatically checks GitHub for a newer official signed release (or click **`Check for Update`** anytime). When a new version is found, tap **`Download & Install vXX`**. Your browser downloads the signed firmware from GitHub and streams it over local Wi-Fi to the probe with a live progress bar (keeping heavy TLS off the ESP32).
5. **Manual Offline Upload (`.bin`):** If your network has no internet access, pick any downloaded signed OTA binary (`air_probe_v0XX_ota.bin` or `air_probe_v0XX.bin`) under **`2. Manual Offline Upload (.bin)`** and tap **`Upload & Flash`**.
6. When the progress bar reaches `100%`, the probe automatically verifies the image, reboots (~15 seconds), and reloads the page on the new version.

---

### Method 2: Home Assistant Midnight (12:00 AM) Auto-Check with Yes / No Prompt

Home Assistant users can add automatic nightly **12:00 AM** update checks with an interactive **Yes / No** mobile app notification:

1. Copy **`home_assistant/air_probe_ota_package.yaml`** from the GitHub repository into your Home Assistant server at `/config/packages/air_probe_ota_package.yaml`.
2. Make sure `configuration.yaml` loads packages:
   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```
3. Inside `air_probe_ota_package.yaml`, replace:
   - `notify.notify` with your preferred phone notification service (e.g., `notify.mobile_app_your_phone`).
   - `update.air_probe_firmware` under `probes:` (and `probe_map:`) with your probe's actual `update.*` and `sensor.*_air_quality_status` entity IDs from **Settings → Devices & Services → ESPHome**.
4. Requires only **Python 3** (no `jq` dependency). Auto-detects `<cwd>/www/air_probe_ota`, `/config/www/air_probe_ota` (HA OS / Docker), or `~/.homeassistant/www/air_probe_ota` (Termux / Linux Core). Restart Home Assistant after adding the package.
5. **How the nightly check works (and manual check):**
   - Every night at **12:00 AM (`00:00:00`)** — or anytime you run **Developer Tools → Actions → `script.air_probe_ota_check_now`** — Home Assistant fetches `ota/manifest.json` from GitHub, validates version/tag/filename/size (`<= 1,638,400 B`)/SHA-256/ASCII notes (`<= 95 B`), **pre-stages** the signed `.bin` if any online probe is outdated, and calls `homeassistant.update_entity` on every probe `update.*` entity so **Settings → Updates** flips immediately from *Up to date* to **Update available** — **without auto-installing**.
   - If a newer firmware exists (and you haven't skipped that version), you receive an actionable notification: ***"New update vXX is ready — Download and install?"*** with **`Yes — Install Now`** and **`No — Skip vXX`** buttons (plus a persistent desktop notification). Ignored prompts repeat nightly at 12:00 AM.
   - **Tap YES** (or click **Install** in **Settings → Updates**): Home Assistant uses the verified signed `.bin` in `<config>/www/air_probe_ota/`, automatically **defers** any probe experiencing an active Caution/Toxic air-quality alert (or unknown status) when using `script.air_probe_ota_install_all`, and instructs each eligible probe to pull and install the update over your local LAN HTTP port `8123`.
   - **Tap NO:** Home Assistant saves the notified version tag in `input_text.air_probe_ota_skipped_version` (persisted across Home Assistant restarts) and stays completely quiet until the **next** new firmware release arrives!

---

### On-Screen Progress & Built-In Safety Protections

* **Live Touchscreen Progress Modal:** While flashing, the screen displays a centered **`FIRMWARE UPDATE`** popup showing live percentage progress (`Updating: XX%`) and **`Do not unplug power`**. `SEN69C` environmental sensing continues uninterrupted in the background.
* **ECDSA-P256 Signature & SHA-256 Verification:** Every OTA binary is cryptographically signed with **ECDSA-P256** and checked by MCUboot on boot, plus verified against its **SHA-256** checksum before swapping. Unsigned, corrupted, or wrong-checksum files are rejected safely with zero effect on your running firmware.
* **Low-Battery Safety Gate:** When running on an optional 1S LiPo battery below **`30%`** (and `< 3.70 V`), OTA installation is blocked until USB-C power is connected so a battery cannot die mid-write.
* **Unbrickable Automatic Rollback:** New OTA firmware boots in MCUboot **test-swap mode** and only marks itself permanent after running cleanly for **15 seconds** inside `main()`. If power drops or a crash occurs before confirmation, MCUboot **automatically rolls back** to your previous working firmware on the next reboot.

---

## 12. Built-In Multi-Probe Tablet & Browser Dashboard (`http://<probe-ip>/`, No Home Assistant Required)

Starting in **`v59` (`v059`)**, every probe hosts a full, dark-mode, **zero-dependency web dashboard** directly inside its ESP32 flash memory. You can monitor **one probe** or **every probe on your Wi-Fi** from any Android tablet, iPad, phone, or PC browser — **no app store download, no cloud account, and no Home Assistant server required.**

### Opening the Dashboard & Installing as a Tablet App (PWA)

1. Connect your Android tablet, phone, or computer to the **same local Wi-Fi network** as your probe.
2. Find your probe's IP address on **Screen 4 (`4: SETUP`)** (for example, `192.168.1.50`).
3. Open Chrome (or any modern browser) and navigate to:
   ```text
   http://<probe-ip>/
   ```
   *(The probe serves the dashboard compressed with `gzip` in non-blocking mode so sensor polling and Home Assistant stay uninterrupted.)*
4. **Optional Full-Screen Tablet App (PWA):** In Android Chrome, tap the menu (**⋮**) → **Add to Home screen** / **Install app**. The dashboard launches full-screen without browser address bars just like a dedicated wall-mounted air quality display.

> [!TIP]
> **Direct Utility Links:** Your existing MicroSD log download page remains at **`http://<probe-ip>/logs`**, and the wireless firmware update portal remains at **`http://<probe-ip>/update`**. Both are also linked directly inside the dashboard's **Probe Controls** panel.

### The 3 View Modes: Cards, Compare & Single Probe

Use the segmented switcher in the top header bar to switch views anytime:

| View Mode | Best For | What It Shows |
| :--- | :--- | :--- |
| **`Cards`** | Wall-mounted whole-home overview | One live summary card per probe showing `CO₂`, `PM2.5`, `VOC`, `HCHO`, `Temp`, `Humid`, active Caution/Toxic banners with 1-tap **`Silence 1h`**, battery/USB badge, Wi-Fi RSSI, firmware tag, and quick links. |
| **`Compare`** | Side-by-side multi-room analysis | Clean matrix table listing every probe in columns with all 10 sensors, EPA `PM2.5` AQI, optional **Outdoor** column, purifier/vent speeds, and highlighted cells for Caution/Toxic values and worst room. |
| **`Single`** | Deep-dive inspection & controls | Balanced **`5×2` tile grid** for all 10 `SEN69C` channels, interactive **Trend History** chart (toggle between **Live 60 min** and **SD Log History** CSV plotting), and the full **Probe Controls** panel. |

### Managing Multiple Probes & Local Network Quick-Scan

1. Tap **`+ Probes`** in the top-right header bar to open the **Manage Air Probes** dialog.
2. **Add Manually:** Type a friendly room name (e.g., `Living Room`, `Upstairs`, `Bedroom`) and the probe's IP address (e.g., `192.168.1.105`), then tap **`Add`**.
3. **Quick-Scan Local Network:** Tap **`Scan Network`** to automatically sweep your local `/24` Wi-Fi subnet and discover every other probe online, with 1-tap **`+ Add`** buttons.
4. Room names and your probe list are saved strictly in your browser's local storage — nothing is sent to any cloud server.

### Remote Controls, Outdoor AQI & Alert Chime

Inside **`Single`** view (**Probe Controls**), every control syncs bidirectionally with the physical touchscreen (and Home Assistant if used):

* **Brightness (`5–100%`):** Smooth slider adjusting LCD backlight PWM in real time (saved to NVS flash). On low battery (`≤ 25%` cap), a status note explains the hardware limit; when Power Mode is `Disp OFF`, the new brightness applies when the screen wakes.
* **Life-Safety Alerts (`Alerts ON/OFF` & `Silence 1h`):** Toggle the siren/flash/popup alerts on or off, or remotely acknowledge and silence active hazard popups for 1 hour.
* **Power Mode (`ON` / `Disp OFF` / `OFF`):** Blank the screen immediately while keeping `SEN69C` + Wi-Fi live (`Disp OFF`), put the probe into full standby (`OFF` — tap the probe screen to wake), or return to `ON`.
* **Temperature Unit (`°F` / `°C`):** Syncs displayed units across both the tablet dashboard and the probe's physical screen.
* **Orientation (`Portrait` / `Land. R` / `Land. L`):** Saves your chosen enclosure orientation to NVS and performs a clean reboot.
* **SEN69C Maintenance:** Trigger **Fan Clean 10s** (high-RPM particulate self-clean) or **SHT4x Heater** (integrated drift bake pulse).
* **Utilities:** Direct **`SD Logs`** (`/logs`) and **`OTA Update`** (`/update`) links. When a newer release is available on GitHub, the button highlights as **`OTA Update (vXX!)`**.
* **Automatic Web GUI Update Banner + `Skip vXX` (`v60+`):** The dashboard automatically checks GitHub's `ota/manifest.json` directly from your browser every 12 hours (zero ESP32 load). If any monitored probe is outdated, a purple **Firmware Update Available (`vXX`)** banner appears at the top showing each outdated room (`v58 → v60`), release notes, direct **`Update <Room>`** buttons linking to `/update`, and a **`Skip vXX`** button (persisted in browser `localStorage` until the next release arrives). Open **`+ Probes`** and tap **`Check Firmware Updates`** anytime to force a fresh check and un-skip a dismissed banner.
* **Outdoor AQI Comparison (`Outdoor: Set ZIP / Address`):** Enter any 5-digit US ZIP code or city/address in the header pill. Your tablet fetches outdoor AQI, `PM2.5`, `PM10`, temperature, and humidity directly from **Open-Meteo** (no API key required, **zero** load on the ESP32).
* **Browser Alert Chime (`Muted` by default):** Tap the header speaker button to enable optional Web Audio chimes when any monitored probe enters Caution or Toxic status.

> [!NOTE]
> **Keep Concurrent Polling Light on `v59`:** For best responsiveness, keep only one or two browser tabs open directly against a single probe's IP at a time. Each ESP32 serves Wi-Fi, Home Assistant, and HTTP on a single 2.4 GHz radio with compact internal RAM.

---

## 13. Frequently Asked Questions (FAQ)

* **Q: I just powered up a brand-new unit (or replaced my SEN69C). How long do I wait for readings to stabilize or self-calibrate?**  
  *A:* Particulate matter ($\text{PM}_{1.0}$, $\text{PM}_{2.5}$, $\text{PM}_{4.0}$, $\text{PM}_{10}$) is accurate within **30 seconds** of power-up. Temperature and humidity reach enclosure thermal equilibrium in **15–30 minutes**. The $\text{CO}_2$ sensor reaches specified accuracy after **12 hours** of continuous runtime and completes its Automatic Self-Calibration (ASC) cycle over **7 days**. The VOC Index and Formaldehyde ($\text{HCHO}$) electrochemical cells require **24 to 48 hours** of continuous power to fully adapt to your room's background baseline. Refer to [Section 1: New Unit Power-Up Milestones](#new-unit-power-up-warm-up-stabilization--self-calibration-milestones) for the complete milestone timeline and first-48-hour best practices!
* **Q: How do I test the caution and toxic alarm behavior?**  
  *A:* Exhale gently into the sensor intake grille. Human breath contains high levels of $\text{CO}_2$ (~40,000 ppm) and humidity. Within 2–3 seconds, $\text{CO}_2$ will surge above $1,000\text{ ppm}$ (Caution yellow) and $>2,000\text{ ppm}$ (Toxic red). The screen and rear LED will flash. Tap the screen anywhere to acknowledge and silence the flashing. Within 30–60 seconds in fresh air, the system will automatically return to `AIR: OK`.
* **Q: Why does the screen stop flashing after I tap it, but the number stays colored?**  
  *A:* This is intentional by design. Tapping acknowledges the alert and stops the flashing light so it doesn't disturb the room, while keeping the specific elevated sensor highlighted in yellow or red so you know exactly which metric triggered the alarm.
* **Q: How does the offline MicroSD logging work, and why do I only see 3 files (or only `.SYN` files) when I run `OFFLOAD_SD_LOGS.bat`?**  
  *A:* Home Assistant is your **primary real-time recorder** whenever the probe is connected to Wi-Fi. The `[x] SD Log` checkbox on Screen 4 is an arming switch for **offline logging only**. While connected to Wi-Fi, the probe intentionally suspends writing to the SD card to prevent flash wear and ensure 100% bus speed for the Sensirion SEN69C laser sensor (`GPIO 18`). The probe ONLY logs to the SD card when Wi-Fi is lost or unavailable. Furthermore, each log file stores up to 1,000 rows (~2.8 hours of continuous data), and any file already uploaded to Home Assistant is renamed with a `.SYN` extension. If your probe was connected to Wi-Fi the entire time, no new offline files were generated. To test offline logging: ensure `[x] SD Log` is checked, disconnect from Wi-Fi (or take the probe to an area with no Wi-Fi) for 2–5 minutes, and then run `OFFLOAD_SD_LOGS.bat`!
* **Q: What is the difference between the "SD Log" checkbox on Screen 4 and "Export SD to USB" on Screen 5?**  
  *A:* On **Screen 4 (`4: SETUP`)**, `SD Log` is a configuration setting that enables or disables the background offline logging thread. On **Screen 5 (`5: TOOLS`)**, `Export SD to USB` is an action button that triggers the probe to stream all offline `.CSV` and `.SYN` files across the USB cable to your PC when `OFFLOAD_SD_LOGS.bat` is running.
* **Q: Can I change which sensors appear on the first tab ("1: ALL")?**  
  *A:* Yes! Long-press on any sensor row for &ge; 600 ms. A selector modal will pop up allowing you to choose any of the 10 sensors for that row. Your preference is automatically saved to flash memory.
* **Q: What happens if my Wi-Fi router is offline when the probe boots?**  
  *A:* While Power Mode is active (`ON` or `DISP OFF`), the background network thread attempts up to **2 Wi-Fi connections** (~15 seconds apart, asynchronously so the touchscreen UI stays at 30 Hz) and then halts and disconnects until you manually tap `Save & Join` on Screen 4 (or wake from `OFF` standby). While off Wi-Fi, offline MicroSD logging continues automatically if `[x] SD Log` is enabled.
* **Q: Does the alarm make an audible buzzer sound?**  
  *A:* Audible tones on GPIO 26 are active in standard life-safety alert mode and can be completely muted at any time using the `[Alerts]` checkbox on Screen 4 or via the Home Assistant switch entity.
* **Q: Does the sensor trigger false alarms immediately after powering on?**  
  *A:* No. The firmware implements Sensirion warm-up filtering (`0x7FFF` / `0xFFFF` guard), which holds all readings at safe baseline values for the first 10–20 seconds while the internal optical and chemical sensors reach operating temperature.
* **Q: Both the Wi-Fi signal icon and Home Assistant house icon remain dimmed gray after power-on.**  
  *A:* Go to **Screen 4 (`4: SETUP`)** and verify your Wi-Fi SSID and password. Ensure your router broadcasts a **2.4 GHz** Wi-Fi band (ESP32 does not support 5 GHz). You can tap `[Show]` to verify your password before joining. When connected, the Wi-Fi arcs turn green (1–3 lit arcs indicating signal strength) and the House emblem turns green once Home Assistant connects on port `6053`.
* **Q: The clock shows `Up 00:00:25` or the wrong time zone.**  
  *A:* Uptime is displayed until an NTP or Home Assistant connection is established. Set your local timezone on Screen 4 and tap `Save & Join`. Once Home Assistant connects over port `6053`, it automatically synchronizes the clock to your Home Assistant server time.
* **Q: Why do I still need a USB cable for `v58` if wireless OTA is included?**  
  *A:* Probes on `v57` or older do not have the MCUboot dual-slot bootloader installed yet. Flashing `v58` once via `FLASH_AIR_PROBE_v58.bat` installs MCUboot while preserving your NVS Wi-Fi and sensor settings. Every update from `v59` onward is 100% wireless!
* **Q: What happens if power goes out or I upload the wrong file during a wireless update?**  
  *A:* The probe writes new firmware into a separate backup flash slot (`slot1`) and never touches your running firmware until MCUboot verifies its ECDSA-P256 signature and SHA-256 checksum. Even after rebooting, the new firmware runs in test mode for 15 seconds — if anything fails, MCUboot automatically rolls back to the previous working version.
* **Q: If I tap "No" on the Home Assistant midnight update prompt, will it keep nagging me every night?**  
  *A:* No. Tapping **`No — Skip vXX`** saves that release tag in `input_text.air_probe_ota_skipped_version` (persisted across Home Assistant restarts). Home Assistant stays quiet for that release and automatically prompts you again when the next new version is published.
* **Q: Can I view my air monitoring probe on an Android tablet without Home Assistant?**  
  *A:* Yes! Starting in **`v59`**, open **`http://<probe-ip>/`** directly in Chrome on any tablet, phone, or computer on the same Wi-Fi network. Use **`+ Probes` → `Scan Network`** to add multiple probes into one dashboard (`Cards`, `Compare`, and `Single` views) with full remote controls and outdoor AQI comparison. See [Section 12](#12-built-in-multi-probe-tablet--browser-dashboard-httpprobe-ip-no-home-assistant-required) for setup steps.
* **Q: If I don't use Home Assistant, will the Web Dashboard notify me when new firmware is available?**  
  *A:* Yes! Starting in **`v60`**, the built-in dashboard (`http://<probe-ip>/`) automatically checks GitHub every 12 hours and displays a **Firmware Update Available** banner with direct **`Update <Room>`** links and a **`Skip vXX`** button. You can also tap **`Check Firmware Updates`** inside **`+ Probes`** anytime to re-check immediately.
* **Q: Why does a page I opened on `http://<probe-ip>/` work even faster when I close extra duplicate tabs?**  
  *A:* The ESP32 microcontroller shares a compact TCP buffer pool across Home Assistant (`TCP 6053`) and HTTP (`TCP 80`). `v59`/`v60` stream the dashboard non-blockingly and defer manifest loading so a single browser tab loads smoothly alongside Home Assistant; keeping duplicate polling tabs closed leaves maximum network headroom.
