# Bill of Materials (BOM) — Servus Bots Air Quality Monitoring Probe

Complete parts list to build one **10-in-1 Air Quality Monitoring Probe** (`ELEGOO 2.8" ESP32 CYD` + `Sensirion SEN69C`), compatible with **Enclosure 1** (USB-C powered desktop) and **Enclosure 7** (dual-orientation with optional 1S LiPo battery bay).

> **Note:** Prices and availability vary by supplier and tariff conditions. Verify all part numbers and connector polarity before assembly.

---

## 1. Core Electronics & Wiring (Per 1 Probe Unit)

| Qty | Component | Exact Description / Part Number | Source | Notes |
| :---: | :--- | :--- | :--- | :--- |
| **1** *(sold as 2-pack)* | **Display & ESP32 Board** | `ELEGOO 2-Pack ESP32 2.8-Inch Touch Displays, 240×320 ILI9341, USB-C WiFi` (`ESP32-2432S028R Plus` / `E32R28T`) | Amazon | One 2-pack builds 2 probes |
| **1** | **10-in-1 Air Quality Sensor** | **Sensirion AG `SEN69C-SIN-T`**<br>Digi-Key P/N: **`1649-SEN69C-SIN-T-ND`**<br>*(Sensing Platform for PM, RH/T, CO₂, HCHO, VOC, NOₓ)* | Digi-Key | Strictly **3.3 V DC** only |
| **1** | **Sensor Cable Harness** | **SparkFun Electronics `23353`**<br>Digi-Key P/N: **`1568-23353-ND`**<br>*(Breadboard to JST-GHR-06V Cable, 6-pin 1.25 mm pitch JST GH)* | Digi-Key | Plugs into the `SEN69C` 6-pin `GHR-06V-S` port |
| **2** | **I²C Pull-Up Resistors** | **`10 kΩ` Resistor** (1/4 W, 1% or 5%) | Amazon | Pull-ups: `SDA` (`GPIO 27`) → `3.3V` and `SCL` (`GPIO 18`) → `3.3V` |
| **1 kit** *(multi-unit)* | **1.25 mm JST Connector & Wire Kit** | `JST MX 1.25mm Connector Kit` — *2/3/4/5/6/7/8/9/10 Pin Male and Female Micro Wire Connectors Kit with 28AWG Premium Pre-Crimped Cables* | Amazon | Builds the 4-pin `CN3` & `CN4` board harnesses (and optional 2-pin `JP2` battery plug) |
| **1** *(optional, Enc 7 only)* | **1S LiPo Pouch Battery** | **`3.7 V` 1S LiPo Pouch Cell** with **2-pin `1.25 mm` pitch JST (`MX 1.25` / PicoBlade) connector** for `JP2` | Amazon / Electronics Supplier | **Max bay size:** `53.0 mm (W) × 60.0 mm (H) × 6.0 mm (T)` — see Section 2 |

---

## 2. Optional 1S LiPo Battery Sizing & Safety (`Enclosure 7` Only)

- **Verified Enclosure 7 Battery Bay Dimensions:** **`53.0 mm (W) × 60.0 mm (H) × 6.0 mm (T)`**
- **Typical Matching Cell Code:** `605060` or `605260` (approx. **2000–2500 mAh** with built-in PCM protection circuit)
- **Installation Orientation:** Mount vertically with the **battery leads facing UP** toward the `E32R28T` `JP2` connector (`Y = 74.20 mm` top edge in Enclosure 7 CAD)
- **Connector:** 2-pin **`1.25 mm` pitch** (`MX 1.25` / Molex PicoBlade style) — plugs into `JP2` on the rear of the `E32R28T` PCB (charged via the onboard `TP4054` IC over USB-C)
- **Enclosure Compatibility:** **Enclosure 1** does **not** include a battery bay (USB-C powered only). **Enclosure 7** includes the dedicated `53.0 × 60.0 × 6.0 mm` bay.

> [!CAUTION]
> **Check Battery Polarity Before Plugging In:** Different pre-wired 1S LiPo cells use opposite pin ordering on 2-pin `1.25 mm` JST plugs. Always verify that **Red (`+`)** and **Black (`−`)** match the **`JP2` silkscreen markings** on your `E32R28T` board **before** connecting the battery. Gently lift the plastic housing latch and swap the two crimped pins if reversed.

---

## 3. M3 Fastener BOM (By Enclosure)

Standard M3 machine or thread-forming screws thread directly into the `Ø 2.60 mm` 3D-printed pilot holes (no heat-set inserts required).

### Enclosure 1 — Compact Landscape Desktop (`8` screws total)

| Qty | Fastener Spec | Location |
| :---: | :--- | :--- |
| **4×** | **M3 × 4–5 mm** Pan Head | `E32R28T` PCB mounting standoffs |
| **4×** | **M3 × 8–10 mm** Flat Head Countersunk (90°) | Back Lid corner bosses |

### Enclosure 7 — Dual-Orientation w/ 1S LiPo Bay (`9` screws total)

| Qty | Fastener Spec | Location |
| :---: | :--- | :--- |
| **4×** | **M3 × 4–5 mm** Pan Head | `E32R28T` PCB mounting standoffs |
| **2×** | **M3 × 10–12 mm** Flat Head Countersunk (90°) | Upper Back Lid corners |
| **2×** | **M3 × 14–16 mm** Flat Head Countersunk (90°) | Lower Micro-Heel + Back Lid → Bulkhead corners |
| **1×** | **M3 × 8–10 mm** Socket or Pan Head | Center Micro-Heel → Back Lid low boss |

---

## 4. Optional Accessories & 3D-Printing Materials

| Item | Specification | Notes |
| :--- | :--- | :--- |
| **USB-C Power/Data Cable** | **Straight USB-C** (Enclosure 1)<br>**90° Right-Angle USB-C** (Enclosure 7, plug body ≤ `14 × 18 × 17 mm`) | Use a data-capable cable for flashing and USB SD log offload |
| **MicroSD Card** | FAT32 formatted, ≤ 32 GB | Optional; enables offline FIFO CSV logging when off Wi-Fi |
| **Heat-Shrink Tubing / Electrical Tape** | `2 mm` and `4 mm` heat-shrink (or tape) | Required to insulate all 4 solder joints and cap `SEN69C` Pins 5 & 6 |
| **3D-Printing Filament** | **PETG** or **ASA** *(recommended over PLA)* | Better thermal stability around the warm display and electronics bay |

---

## 5. Quick Wiring Reference (`E32R28T` White CYD Plus ↔ `SEN69C`)

> **Need Step-by-Step Instructions?** See the beginner-friendly [**Wiring & `10 kΩ` Pull-Up Resistor Guide (`WIRING_GUIDE.md`)**](./WIRING_GUIDE.md) and high-resolution [**Wiring Diagram**](./wiring/cyd_sen69c_wiring_diagram.png).

| `SEN69C` Pin (`GHR-06V-S`) | Signal | `E32R28T` Board Connection | Notes |
| :---: | :---: | :--- | :--- |
| **Pin 1** | `VDD` (+3.3 V) | **`CN4` Pin 1 (Far-Right, `3V3 •`)** | Regulated `+3.3 V DC` + both `10 kΩ` top legs |
| **Pin 2** | `GND` | **`CN4` Pin 4 (Far-Left, `GND`)** | Common ground *(Green wire on SparkFun `23353`)* |
| **Pin 3** | `SDA` | **`CN3` Pin 1 (Far-Left, `GPIO 27`)** | Add **`10 kΩ` pull-up resistor** to `3.3 V` |
| **Pin 4** | `SCL` | **`CN3` Pin 2 (2nd-Left, `GPIO 18`)** | Add **`10 kΩ` pull-up resistor** to `3.3 V` |
| **Pin 5** | `GND` *(Internal)* | *Trim & cap separately* | Internally tied to Pin 2 |
| **Pin 6** | `VDD` *(Internal)* | *Trim & cap separately* | Internally tied to Pin 1 — **DO NOT ground!** *(Black wire on SparkFun `23353`!)* |

> [!WARNING]
> **3.3 V ONLY — Never Connect to `CN2` (5 V VBUS):** Connecting the Sensirion `SEN69C` to a `5 V` rail will permanently damage the sensor. Always power the sensor from **`CN4` Pin 1 (`3.3 V`)**.
