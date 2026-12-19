# Enclosure 7 (Rev 2 + Option 1 Cradle Relief) — Dual-Orientation (`20°` Vertical / `15°` Horizontal) w/ `53 × 60 × 6 mm` 1S LiPo Bay (`SolidCraft AP242`)

**CAD Pipeline:** SolidCraft `v0.51.2` `AP242` analytic B-Rep + independent `OCP`/`trimesh`/`manifold3d` verification  
**Target Display Hardware:** ELEGOO 2.8" ESP32 Touch Display (`E32R28T` / `ESP32-2432S028R`) shifted **`+8.00 mm` UP** (`cyd_y0 = 67.10 mm`) for `25.00 mm` 90° USB-C plug clearance  
**Target Environmental Sensor:** Sensirion `SEN69C-SIN-T` (`55.2 × 25.6 × 21.3 mm`) verified in-and-out with real OEM `PS_CD_SEN6x_D1.STEP`  
**Target Battery:** **1-Cell LiPo Pouch (`53.0 mm W × 60.0 mm H × 6.0 mm T`)**, vertical in upright mode at `Y = 14.20..74.20 mm` with **leads facing UP (`Y = 74.20 mm`)**  
**Viewing Orientations:**
- **Vertical Desk Mode (`20.0°` upward tilt):** Rests on the flat `20.0°` cut base + `15.60 mm` Micro-Heel (`+17.04 mm` CG restoring margin).
- **Horizontal Side-Laying Mode (`15.0°` upward tilt):** Rests flat on **either `15.0°` inward-angled side wall** (`96.00 mm → 66.53 mm` continuous planar taper across Body + Lid + Heel, `+10.31 mm` CG margin).

> [!IMPORTANT]
> **Print the AP242 `.step` Files:** Import `cyd_sen69c_enclosure_7.step` (single-bed plate) or the three individual `.step` parts directly into your slicer (Bambu Studio, OrcaSlicer, PrusaSlicer) for exact analytic geometry.

---

## 1. Visual Verification

![Enclosure 7 Rev 2 + Option 1 Verification Sheet](./renders/enclosure_7_rev2_final_verification.png)

Additional renders: [Installed Internals](./renders/enclosure_7_installed_internals.png) | [Open Main Body](./renders/sc_open_main_body.png) | [Cutaway Internals](./renders/sc_cutaway_internals.png) | [Back Lid Inner](./renders/sc_back_lid_inner.png) | [Micro-Heel CSK](./renders/sc_micro_heel_csk.png) | [Print Plate](./renders/sc_print_plate.png) | [Assembled Front](./renders/sc_asm_front_face.png) | [Assembled Rear 3/4](./renders/sc_asm_rear_34.png) | [Side Profile](./renders/sc_asm_side_right.png) | [Top Taper](./renders/sc_asm_top_taper.png)

---

## 2. Rev 2 + Option 1 Engineering Changes (`96.00 → 66.53 mm × 158.00 × 55.00 mm`)

1. **Display Shifted `+8.00 mm` UP (`H = 158.00 mm`, `cyd_y0 = 67.10 mm`):**
   - Opens a **`25.00 mm`** tall downward USB-C bay (`Y = 42.10..67.10 mm`) while preserving the `2.50 mm` top chimney plenum (`153.10..155.60 mm`).
   - Verified with an oversized `14.0 × 18.0 × 17.0 mm` 90° USB-C plug + cable routed through the Back Lid right crossover saddle (`Y = 50.0..60.0 mm`) and `L4` `6.50 mm` U-arch with `0.000000 mm³` collision.
2. **Bulkhead Lowered `-7.00 mm` (`Z = 24.20 → 17.20 mm`) + Option 1 Cradle Relief:**
   - Lowered bulkhead pass-through cut (`Z = 17.20..38.0 mm`, width `57.60 mm`) + `45°` support-free JST cable V-notch at `(X = 36.0, Z = 12.70..17.20 mm)`.
   - Bottom cradle `PTS_BOT` trimmed to `Z ≤ 5.50 mm` and given **`+0.15 mm`** bottom slip-fit relief (`Y = 10.35..12.35 mm`); top cradle `PTS_TOP` trimmed to `Z ≤ 5.00 mm` with **`+0.15 mm`** top slip-fit relief (`Y = 38.25..39.30 mm`).
   - Verified with the real OEM **`PS_CD_SEN6x_D1.STEP`**: slides cleanly in and out along a continuous `0° → 20°` tilted insertion path with **`+1.00 mm/side` (`+2.00 mm` total)** clearance margin even with `E32R28T` already installed, then locks in all 6 DOFs once the `1S LiPo` + Back Lid are fastened.
3. **Zero Inner Corner-Boss Ledges (`boss_coords` `R = 3.20 mm`):**
   - Lower (`(16.0, 42.5)` & `(80.0, 42.5)`) and upper (`(16.0, 151.0)` & `(80.0, 151.0)`) corner bosses tie outward only to the `15°` side walls, leaving a clean **`57.40–57.60 mm`** unobstructed central internal bay.
4. **Uniform `2.80 mm` Perpendicular Bottom Wall:**
   - Removed the stepped internal bottom lip; bottom wall thickness is uniform **`2.80 mm`** perpendicular to the `20.0°` desk cut across the full `37.00 mm` body depth (`Z = 6, 15, 25, 35 mm` verified `[2.8, 2.8, 2.8, 2.8] mm`), seating the `1S LiPo` flush at `Y = 14.20..74.20 mm`, `Z = 24.30..30.30 mm`.
5. **Micro-Heel `90°` M3 Countersunk Lower Holes:**
   - Both lower Micro-Heel mounting flanges (`(16.0, 42.5)` & `(80.0, 42.5)`) now have true **`90°` M3 countersinks** (`CONICAL_SURFACE = 2`, `Ø 6.50 mm` CSK over `Z_asm = 41.90..43.45 mm`, `2.50 mm` clamping barrel, `Ø 6.60 mm` outward entry bore).

---

## 3. Independent Verification Audit Results

| Gate | Result | Measured Evidence |
| :--- | :---: | :--- |
| **STEP Schema & Analytic B-Rep Entities** | **PASS** | `AP242` `ADVANCED_BREP_SHAPE_REPRESENTATION` (`39` cyls, `6` cones, `498` planes, `0` `FACETED_BREP`) |
| **`15.0°` Side-Wall Planar Accuracy** | **PASS** | Max outer plane linearity deviation **`0.00000 mm`**, normal error **`0.00000`** |
| **Uniform `2.80 mm` Bottom Wall** | **PASS** | Perpendicular thickness at `Z = 6, 15, 25, 35 mm`: **`[2.8, 2.8, 2.8, 2.8] mm`** |
| **Lower-Boss Unobstructed Bay Width** | **PASS** | Contiguous central span at `Y = 42.5, Z = 25.0`: **`57.40 mm`** (`19.30..76.70 mm`) |
| **OEM `PS_CD_SEN6x_D1.STEP` In/Out Check** | **PASS** | Seated overlap `0.0000 mm³`; **`+0.15 mm`** top/bot relief; **`+1.00 mm/side`** (`+2.00 mm` total) continuous path (`60` steps, min 3D throat gap **`0.400 mm`**) |
| **Watertightness & Overhangs (`≤ 45.2°`)** | **PASS** | `proc_wt = True` on all 3 print parts; `back_lid = 0`, `micro_heel = 0`, `main_body = 266.998 mm²` (`102` apex/bridged faces) |
| **20-Check Hardware, LiPo, Plug & Cable Booleans** | **PASS** | All 20 intersection checks **`0.000000 mm³`** (incl. oversized `14 × 18 × 17 mm` 90° USB-C plug) |
| **787-Solid OEM `E32R28T_3D.step` Collision** | **PASS** | **`0` hits** (`> 0.05 mm³`); **`+11.55 mm`** Z air gap to LiPo front (`Z = 24.30`) |
| **Vertical `20.0°` CG Stability (`201.05 g` w/ LiPo)** | **PASS** | **`+17.04 mm`** restoring margin |
| **Horizontal `15.0°` Side CG Stability (`201.05 g`)** | **PASS** | **`+10.31 mm`** rear restoring margin |

---

## 4. Fastener BOM (`M3` Thread-Forming)

| Qty | Fastener Spec | Location |
| :---: | :--- | :--- |
| **2×** | **M3 × 10–12 mm** Countersunk (Flat Head) | Top Back Lid corners `(16.0, 151.0)` & `(80.0, 151.0)` |
| **2×** | **M3 × 14–16 mm** **Countersunk (Flat Head)** | Lower Micro-Heel + Back Lid → Bulkhead corners `(16.0, 42.5)` & `(80.0, 42.5)` (`Ø 6.50 mm` `90°` CSK) |
| **1×** | **M3 × 8–10 mm** Socket / Pan Head | Center Micro-Heel → Back Lid low boss `(44.0, 26.0)` |
| **4×** | **M3 × 4–5 mm** Pan Head | `E32R28T` PCB mounting standoffs `(27.0/69.0, 71.1/151.1)` |

---

## 5. Print-Ready Deliverables Manifest (`AP242` `.step` + Editable `.sc`)

- [`cyd_sen69c_enclosure_7.step`](./cyd_sen69c_enclosure_7.step) — **Single-bed print plate** (`3` solids, `1,567,957 B`, `141,509.97 mm³`, `178.09 × 200.00 × 37.00 mm`, prints support-free at `Z = 0`)
- [`cyd_sen69c_enclosure_7_main_body.step`](./cyd_sen69c_enclosure_7_main_body.step) — Main body (`1` solid, `1,285,700 B`, `90,353.41 mm³`, `96.00 × 158.00 × 37.00 mm`)
- [`cyd_sen69c_enclosure_7_back_lid.step`](./cyd_sen69c_enclosure_7_back_lid.step) — Back lid w/ tapered sides & battery retention (`1` solid, `203,751 B`, `30,994.34 mm³`, `76.172 × 144.533 × 13.40 mm`)
- [`cyd_sen69c_enclosure_7_micro_heel.step`](./cyd_sen69c_enclosure_7_micro_heel.step) — Tapered `15.60 mm` Micro-Heel w/ lower `90°` M3 CSK holes (`1` solid, `69,872 B`, `20,162.22 mm³`, `74.886 × 33.660 × 15.60 mm`)
- [`cyd_sen69c_enclosure_7_assembled.step`](./cyd_sen69c_enclosure_7_assembled.step) — Clamped reference assembly (`3` solids, `1,572,155 B`, `96.00 × 158.00 × 55.00 mm`)
- Editable SolidCraft Timeline Archives: [`cyd_sen69c_enclosure_7.sc`](./cyd_sen69c_enclosure_7.sc), [`cyd_sen69c_enclosure_7_assembled.sc`](./cyd_sen69c_enclosure_7_assembled.sc)
- Renders Directory: [`renders/`](./renders/)
