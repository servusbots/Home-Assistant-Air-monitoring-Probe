# Enclosure 1 — Compact Landscape Desktop Edition (Production Release)

> **Status:** **Production Ready (AP242 Analytic B-Rep STEP Standard)**  
> **Target Hardware:** ELEGOO 2.8" ESP32 Touch Display (`E32R28T` / `ESP32-2432S028R` in Landscape) + Sensirion `SEN69C-SIN-T`  
> **Envelope:** `112.00 × 102.00 × 34.50 mm` main body (`112.00 × 102.00 × 36.90 mm` assembled)  
> **Print Orientation:** $Z = 0$ Front-Face Down on Build Plate (`234.0 × 102.0 mm` combined bed)

---

## Visual Verification

![Enclosure 1 Verification Sheet](./renders/enclosure_1_solidcraft_verification.png)

Additional renders: [Print Plate](./renders/sc_print_plate.png) | [Open Main Body](./renders/sc_open_main_body.png) | [Back Lid Inner](./renders/sc_back_lid_inner.png) | [Cutaway Internals](./renders/sc_cutaway_internals.png) | [Assembled Front](./renders/sc_asm_front_face.png) | [Assembled Rear 3/4](./renders/sc_asm_rear_34.png)

---

## Production CAD Files (AP242 `.step` + Editable `.sc`)

All `.step` deliverables are exported as native analytic **ISO-10303-21 AP242 B-Rep** solids (`ADVANCED_BREP_SHAPE_REPRESENTATION`, `FACETED_BREP = 0`) so SolidWorks, Fusion, Onshape, FreeCAD, and modern slicers (Bambu Studio, OrcaSlicer, PrusaSlicer) import exact cylinders, cones, and planes rather than triangle meshes.

| File | Description | Dimensions | Solids | Analytic Entities (`cyl / cone / plane`) | Size |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [`cyd_sen69c_main_body.step`](./cyd_sen69c_main_body.step) | Main body with dual thermal chambers, exact SEN6x cradles/cutouts, 45° screen bevel & cleared USB-C slot | `112.0 × 102.0 × 34.5 mm` | 1 | `25 / 0 / 483` (`vol = 73,916.23 mm³`) | `1,430,691` bytes |
| [`cyd_sen69c_back_lid.step`](./cyd_sen69c_back_lid.step) | Rear cover with integrated stylus holster, SEN69C compression pushers & 4× 90° M3 countersinks | `112.0 × 102.0 × 12.4 mm` | 1 | `20 / 4 / 80` (`vol = 33,497.78 mm³`) | `257,902` bytes |
| [`cyd_sen69c_enclosure.step`](./cyd_sen69c_enclosure.step) | Combined build plate (Main Body + Back Lid side-by-side at $Z = 0$; fits a `256 × 256 mm` bed) | `234.0 × 102.0 × 34.5 mm` | 2 | `45 / 4 / 563` (`vol = 107,414.01 mm³`) | `1,693,219` bytes |
| [`cyd_sen69c_enclosure_assembled.step`](./cyd_sen69c_enclosure_assembled.step) | Full assembled enclosure verification pose (flush lid rear seat, `+0.400 mm` pusher gap) | `112.0 × 102.0 × 36.9 mm` | 2 | `45 / 4 / 563` (`vol = 107,414.01 mm³`) | `1,698,793` bytes |

**Editable SolidCraft Timeline Masters:**
- [`cyd_sen69c_enclosure.sc`](./cyd_sen69c_enclosure.sc) — Print-plate editable SolidCraft master
- [`cyd_sen69c_enclosure_assembled.sc`](./cyd_sen69c_enclosure_assembled.sc) — Assembled reference editable SolidCraft master

---

## Verified Mechanical Highlights

1. **Calibrated Display & 45° Large-Finger Bevel:** `59.20 × 45.00 mm` inner window (`64.00 × 49.80 mm` outer 45° bevel, `0.40 mm` vertical land) concentrically aligned over the `E32R28T` active touch area (`X = 58.10 mm, Y = 63.40 mm`), with `4.35 mm` PCB standoffs yielding a **`+0.350 mm` non-contact screen air gap** and `0.000000 mm³` interference across all 787 solids of `E32R28T_3D.step`.
2. **Cleared External USB-C Slot (`Z = 6.00..14.00 mm` + 45° Roof):** Centered at `Y = 63.40 mm` on the right wall across the `7.63 mm` socket recess (`X = 104.37..112.00 mm`). Verified **`0.000000 mm³` collision** for both standard (`12.0 × 6.5 mm`) and bulky (`13.0 × 7.5 mm`) straight USB-C cable overmolds while preserving a `3.20 mm` solid wall margin to the inner front face (`Z = 2.80 mm`).
3. **1:1 SEN69C Thermal & Airflow Isolation:** Isolated lower bay with `77.3 mm²` intake area (`+38%` over Sensirion minimum) and `184.6 mm²` fan exhaust (`+25%`), `0.400 mm` rear pusher post clearance, and `45°` diamond JST pass-through.

---

## Recommended Print Settings & Hardware BOM

### FDM Print Settings
- **Bed Orientation:** Front face down ($Z = 0$ on build plate), **0 supports required** (`234 × 102 mm` combined plate fits a standard `256 × 256 mm` print bed).
- **Material:** PETG or ASA (recommended over PLA for warm electronic/display chamber stability).
- **Slicer Settings:** `0.20 mm` layer height, `4` perimeter walls, `20%` gyroid infill.

### Hardware BOM & Variant Note
- **Back Lid Fasteners:** `4×` **M3 × 8–10 mm flat-head countersunk (90°) screws** (thread directly into the `Ø 2.60 mm` corner boss pilot holes).
- **CYD PCB Fasteners:** `4×` **M3 × 4–5 mm pan-head screws** (into the `4.35 mm` display standoffs).
- **Variant Scope:** Enclosure 1 is the ultra-compact, silent landscape desk variant and does **not** include an internal speaker cavity.

### Assembly Tip (`CN3` / `CN4` JST Harnesses)
- Because `CN4` (`3.3V`/`GND`) and `CN3` (`GPIO 27 SDA` / `GPIO 18 SCL`) sit **`3.51 mm`** above the horizontal thermal baffle (`Y = 35.40 mm`), plug both 4-pin `1.25 mm` JST connectors into the CYD board and route the sensor cable through the `45°` diamond baffle opening **before** seating and screwing the PCB onto its 4 standoffs.
