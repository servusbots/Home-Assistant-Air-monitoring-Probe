# Step-by-Step Wiring & Pull-Up Resistor Guide (Ages 9+)

Welcome! This guide walks you through building the custom cable harness that connects your **ELEGOO White CYD Plus (`E32R28T` / `ESP32-2432S028R Plus`)** display board to the **Sensirion `SEN69C`** air quality sensor — including soldering the two **`10 kΩ` pull-up resistors** and splitting the **6-pin `JST-GHR-06V` sensor cable** into the two **4-pin `1.25 mm` board plugs**.

> **Adult Supervision Required:** A soldering iron gets very hot (around `350 °C / 660 °F`), and heat-shrink shrinks with hot air. Have an adult help with all cutting, stripping, soldering, and heat-shrinking steps!

![Complete Wiring and 10 kΩ Pull-Up Resistor Diagram](./wiring/cyd_sen69c_wiring_diagram.png)

*(Zoomable vector version: [`wiring/cyd_sen69c_wiring_diagram.svg`](./wiring/cyd_sen69c_wiring_diagram.svg))*

---

## Before You Start — Safety Rules & Tools

### Golden Safety Rules
1. **Unplug EVERYTHING first.** Do NOT plug in the USB-C cable or a battery until Step 8.
2. **3.3 Volts ONLY.** The `SEN69C` sensor only runs on `3.3 V`. **Never plug anything into `CN2` (`5 V UART`)** — `5 V` will break the sensor right away.
3. **Zero bare metal showing.** Every solder joint and unused wire tip must be completely covered with heat-shrink tubing (or electrical tape) before power-up.

### Tools & Parts Checklist
- [ ] ELEGOO White CYD Plus (`E32R28T`) display board
- [ ] Sensirion `SEN69C` sensor module (`1649-SEN69C-SIN-T-ND`)
- [ ] SparkFun `CAB-23353` 6-pin `JST-GHR-06V` cable (`1568-23353-ND`)
- [ ] Two **`4-pin` `1.25 mm` JST (`MX 1.25`) plugs** + pre-crimped 28 AWG wires from your kit
- [ ] Two **`10 kΩ` resistors** (1/4 W, 1% or 5%)
- [ ] Heat-shrink tubing (`2 mm` and `4 mm` sizes) *or* electrical tape
- [ ] Small wire cutters / strippers, soldering iron + rosin-core solder, and a lighter/heat gun (for heat-shrink)
- [ ] *Optional (super helpful!):* A basic digital multimeter

---

## What Are the Two `10 kΩ` Resistors For?

Think of the `SDA` (data) and `SCL` (clock) wires like **two walkie-talkies**. Inside the sensor and screen chip, they can pull the wire **down to `0 V`**, so they need a gentle little spring to pull the wire **back up to `3.3 V`** whenever nobody is talking. The two `10 kΩ` resistors act like those gentle pull-up springs so every message arrives crystal clear!

**How to recognize a `10 kΩ` resistor (color stripes on the little tan/blue cylinder):**
- **4-Band resistor (5%):** `Brown` – `Black` – `Orange` – `Gold`
- **5-Band resistor (1%):** `Brown` – `Black` – `Black` – `Red` – `Brown`

*(Resistors have no backwards or forwards — either end can face up!)*

---

## Step 1: Find the Right Sockets on the Display Board

Lay your **ELEGOO White CYD Plus (`E32R28T`)** **face-down** (screen touching the table, white back facing you) with the **USB-C port on the LEFT** and the **row of white sockets along the TOP edge**.

Look at the 5 white sockets on the back of the board:

| Socket | Where It Is | Size | What It Does | Use It? |
| :--- | :--- | :---: | :--- | :---: |
| **`CN1`** | Top-Left | 2-pin `2.0 mm` | Speaker audio output | **NO — Leave empty** |
| **`CN3`** | Top-Middle | 4-pin `1.25 mm` | **DATA** (`27 = SDA`, `18 = SCL`) | **YES — Data Plug** |
| **`CN4`** | Top-Right | 4-pin `1.25 mm` | **POWER** (`GND` and `3V3`) | **YES — Power Plug** |
| **`CN2`** | Bottom-Middle | 4-pin `1.25 mm` | `5 V` UART Serial | **DANGER — NEVER USE** |
| **`JP2`** | Bottom-Left | 2-pin `1.25 mm` | Optional `3.7 V` 1S LiPo Battery | *Enclosure 7 only* |

---

## Step 2: Build the Two 4-Pin `1.25 mm` Board Plugs

Take **two empty 4-pin `1.25 mm` plastic plug housings** from your `JST MX 1.25mm` kit and **4 pre-crimped wires** (cut each wire to about **`90 mm` / `3.5 inches`** long so it reaches comfortably inside your enclosure).

Push the shiny metal crimped tip into each slot until you hear or feel a tiny *click*. Give each wire a gentle tug to make sure it stays locked in.

### Plug A — **`CN4` Power Plug** (Goes in Top-Right Socket)
Hold the plug so it matches the white **`CN4`** socket (check the tiny silkscreen text printed on the PCB right next to the pins):

| Slot (Left → Right) | PCB Label | Wire Color to Use | Notes |
| :--- | :---: | :--- | :--- |
| **Far-Left** | `GND` | **Black** | Ground (`−`) |
| **2nd from Left** | `IO22` | *Leave EMPTY* | No wire |
| **3rd from Left** | `IO35` | *Leave EMPTY* | No wire |
| **Far-Right** *(dot •)* | `3V3` | **Red** | `+3.3 V` power (`+`) |

### Plug B — **`CN3` Data Plug** (Goes in Top-Middle Socket)
Hold the plug so it matches the white **`CN3`** socket:

| Slot (Left → Right) | PCB Label | Wire Color to Use | Notes |
| :--- | :---: | :--- | :--- |
| **Far-Left** | `27(CS)` | **Cyan / Green / Blue** | `SDA` (I²C Data) |
| **2nd from Left** | `18(SCK)` | **Yellow** | `SCL` (I²C Clock) |
| **3rd from Left** | `19(MISO)` | *Leave EMPTY* | No wire |
| **Far-Right** | `23(MOSI)` | *Leave EMPTY* | No wire |

> **Test-Fit Check:** Gently press Plug A into `CN4` and Plug B into `CN3` to double-check that **Red lines up with `3V3`**, **Black lines up with `GND`**, **SDA lines up with `27`**, and **SCL lines up with `18`**. Then **unplug both** so it's easy to solder on the table! *(Pro tip: put a tiny piece of masking tape on each plug labeled `CN4` and `CN3` so you never mix them up.)*

---

## Step 3: Prep the 6-Pin SparkFun `GHR-06V` Sensor Cable

Take the **SparkFun `CAB-23353` (`1568-23353-ND`)** cable. One end has a small white locking **6-pin `JST-GHR-06V` plug** (this clicks into the `SEN69C` sensor). The other end has 6 black breadboard pins.

1. Measure about **`90 mm` (`3.5 inches`)** away from the white 6-pin plug and **snip off the breadboard-pin end**.
2. Hold the white 6-pin plug with the **tiny locking tab facing UP** and the **wires facing toward you**. Count the holes from **LEFT to RIGHT (`1, 2, 3, 4, 5, 6`)**.

> [!WARNING]
> **DO NOT Trust Wire Colors Blindly — Always Count Pins 1 to 6!**  
> On SparkFun's **`CAB-23353`** cable, the **Black wire is Pin 6 (`3.3 V VDD`), NOT Ground!** If you connected the Black wire to Ground, you would short-circuit `3.3 V` straight to `GND`! *(Factory wire colors can also change between batches.)*

Here is the official Sensirion `SEN69C` pinout counting **LEFT → RIGHT (`tab UP`)**:

| Pin # (Left → Right) | Official Signal | Typical SparkFun `23353` Color* | What to Do With This Wire |
| :---: | :---: | :--- | :--- |
| **Pin 1** *(Far Left)* | **`VDD (+3.3 V)`** | Red | Keep — strip `6 mm` (`¼"`) of plastic off the tip |
| **Pin 2** | **`GND`** | Green | Keep — strip `6 mm` (`¼"`) off the tip |
| **Pin 3** | **`SDA` (Data)** | Orange | Keep — strip `6 mm` (`¼"`) off the tip |
| **Pin 4** | **`SCL` (Clock)** | Blue | Keep — strip `6 mm` (`¼"`) off the tip |
| **Pin 5** | `GND` *(internal)* | Yellow | **Snip short (`~15 mm`) & cap tip with heat-shrink/tape!** |
| **Pin 6** *(Far Right)* | `VDD` *(internal)* | **Black** *(NOT Ground!)* | **Snip short (`~15 mm`) & cap tip separately! DO NOT touch Ground!** |

*\*Always verify by counting Pin 1 → Pin 6 from the connector housing itself.*

3. **Slide a tiny cap of heat-shrink tubing (or fold electrical tape) over the cut tip of Pin 5 AND a separate cap over the cut tip of Pin 6.** Never twist Pins 5 and 6 together — they are already wired inside the sensor!
4. Strip about **`6 mm` (`¼ inch`)** of plastic insulation off the ends of **Pins 1, 2, 3, and 4**, and also strip `6 mm` off all **4 loose wire ends** coming from your `CN4` and `CN3` plugs.

---

## Step 4: Solder the Two `10 kΩ` Pull-Up Resistors & Splice `3.3V`, `SDA`, `SCL`

> **Secret Pro Trick:** **Slide your heat-shrink tubes onto the wires BEFORE you twist and solder them!** You can't slide a tube past a finished joint afterward.

Trim the metal legs of both `10 kΩ` resistors so they are neat and short (about `10 mm` / `⅜"` on each side).

### Joint 1 — **`+3.3 V` Power + Both Resistor Top Legs**
1. Slide one piece of **`4 mm` heat-shrink** onto the `CN4` **Red (`3V3`)** wire (push it back out of the way).
2. Twist together these **4 bare metal pieces**:
   - `CN4` Far-Right (**`3V3` Red**)
   - `SEN69C` **Pin 1** (`VDD`)
   - **ONE leg** of Resistor **R1** (`10 kΩ`)
   - **ONE leg** of Resistor **R2** (`10 kΩ`)
3. Solder the twisted bundle so it's shiny and solid (not blobby).

### Joint 2 — **`SDA` Data + Resistor R1 Bottom Leg**
1. Slide one piece of **`2–3 mm` heat-shrink** onto the `CN3` **`SDA`** wire (push it back).
2. Twist together these **3 bare metal pieces**:
   - `CN3` Far-Left (**`27 / SDA`**)
   - `SEN69C` **Pin 3** (`SDA`)
   - The **other leg** of Resistor **R1** (`10 kΩ`)
3. Solder neatly.

### Joint 3 — **`SCL` Clock + Resistor R2 Bottom Leg**
1. Slide one piece of **`2–3 mm` heat-shrink** onto the `CN3` **`SCL`** wire (push it back).
2. Twist together these **3 bare metal pieces**:
   - `CN3` 2nd-from-Left (**`18 / SCL`**)
   - `SEN69C` **Pin 4** (`SCL`)
   - The **other leg** of Resistor **R2** (`10 kΩ`)
3. Solder neatly. **Make sure Resistor R2's leg does NOT touch Joint 2 (`SDA`)!**

---

## Step 5: Splice the Ground (`GND`) Wire (Joint 4)

1. Slide one piece of **`2–3 mm` heat-shrink** onto the `CN4` **Black (`GND`)** wire (push it back).
2. Twist together these **2 bare metal ends**:
   - `CN4` Far-Left (**`GND` Black**)
   - `SEN69C` **Pin 2** (`GND` — *Green on SparkFun `23353`*)
3. Solder neatly.

*(No resistor connects to `GND`!)*

---

## Step 6: Insulate Everything (Zero Exposed Metal!)

1. Slide each piece of heat-shrink tubing right over **Joint 1, Joint 2, Joint 3, and Joint 4**, making sure it covers **all** bare wire and bare resistor legs.
2. Have an adult shrink each tube with a heat gun (or quickly waving the side of a lighter — don't melt the wires!).
3. Wrap a small piece of electrical tape (or slide one big sleeve of heat-shrink) around the **two resistor bodies** so they stay tidy and can't press against the metal `ESP32` shield inside the case.
4. Double-check that **Pin 5** and **Pin 6** stubs are each safely capped by themselves.

---

## Step 7: 30-Second Safety Check (Before Plugging In Power!)

Stop and check **every box** before turning it on:

- [ ] Plug A (`CN4` Power): **Red** is in **`3V3`** (far-right, dot side), **Black** is in **`GND`** (far-left). Middle 2 slots empty.
- [ ] Plug B (`CN3` Data): **`SDA`** is in **`27(CS)`** (far-left), **`SCL`** is in **`18(SCK)`** (2nd from left). Right 2 slots empty.
- [ ] Nothing is plugged into **`CN1`** (speaker) or **`CN2`** (`5 V` danger!).
- [ ] On the `SEN69C` plug (tab UP, Left → Right): **Pin 1 → `3V3`**, **Pin 2 → `GND`**, **Pin 3 → `SDA`**, **Pin 4 → `SCL`**, **Pins 5 & 6 capped separately**.
- [ ] Zero bare copper or shiny solder is peeking out anywhere.

### Optional Multimeter Check *(Unplugged from Power!)*
Set a multimeter to **Ohms (`Ω`) / Resistance**:
- Touch **`3.3 V`** and **`GND`**: Should **NOT beep** (high/open resistance — proves zero short circuit!).
- Touch **`3.3 V`** and **`SDA`**: Should read about **`10 kΩ`** (`~9.5–10.5 kΩ`).
- Touch **`3.3 V`** and **`SCL`**: Should read about **`10 kΩ`** (`~9.5–10.5 kΩ`).
- Touch **`SDA`** and **`SCL`**: Should read about **`20 kΩ`** (two `10 kΩ` resistors in series — proves they aren't accidentally touching!).

---

## Step 8: Plug In & First Power-Up Test!

1. Plug **`CN4`**, **`CN3`**, and the **6-pin `SEN69C` plug** firmly until each one clicks into place.
2. Plug a **USB-C data cable** into the left edge of the display board.
3. Within 2 seconds, you should see the **Servus Bots `v56` splash screen**!
4. After **15–30 seconds**, live numbers should appear on Screen 1 (`1: ALL`) for CO₂, PM2.5, VOC, NOₓ, HCHO, Temperature, and Humidity.

### Quick Troubleshooting (If Something Looks Wrong)

| What You See | Most Likely Cause & Easy Fix |
| :--- | :--- |
| Screen stays dark or board feels warm | **Unplug immediately!** Check `CN4` `3V3`/`GND` and make sure **Pin 6 (Black on SparkFun `23353`)** is NOT connected to `GND`! |
| Screen works, but says `WARMING UP...` forever / no sensor data | 1. Double-check **`SDA` (Pin 3 → `CN3` `27`)** and **`SCL` (Pin 4 → `CN3` `18`)** aren't swapped.<br>2. Double-check **Pin 1 (`VDD`)** gets `3.3 V` from `CN4` far-right and **Pin 2** goes to `GND`.<br>3. Verify both **`10 kΩ` resistors** connect to **`3.3 V`** and haven't popped loose. |
| Works without SD card, flickers with SD card | Normal during boot while testing — make sure your `10 kΩ` pull-ups are soldered tightly to `3.3 V` (`GPIO 18` is shared with the SD card clock and the firmware switches it automatically!). |

---

## Step 9: Optional 1S LiPo Battery (`Enclosure 7` Only)

Skip this step if you are building **Enclosure 1** (USB-C powered only).

1. Use a **`3.7 V` 1S LiPo pouch battery** no larger than **`53.0 mm (W) × 60.0 mm (H) × 6.0 mm (T)`** with a **2-pin `1.25 mm` JST (`MX 1.25`)** plug.
2. **CHECK POLARITY FIRST!** Look closely at the `+` and `−` silkscreen printed right next to **`JP2`** on the back of the `E32R28T` board.
   - Make sure the battery's **Red wire** goes to **`+`** and **Black wire** goes to **`−`**.
   - *If they are backwards,* gently lift the tiny white plastic latch on the battery plug with a toothpick, slide both metal pins out, swap them, and click them back in.
3. Sit the battery vertically inside the Enclosure 7 bay with its **wires facing UP**, then plug it into **`JP2`**. When USB-C is plugged in, the board charges the battery automatically!

---

## Quick Note for Classic Yellow CYD (`ESP32-2432S028R`)

If you have the older **Yellow** board instead of the **White Plus (`E32R28T`)**, all power and data pins are combined into **one single 4-pin `1.25 mm` socket named `CN1`**:
- `CN1` **Pin 1** (`GND`) → `SEN69C` **Pin 2** (`GND`)
- `CN1` **Pin 2** (`IO22 SCL`) → `SEN69C` **Pin 4** (`SCL`) + `10 kΩ` pull-up to `3.3 V`
- `CN1` **Pin 3** (`IO27 SDA`) → `SEN69C` **Pin 3** (`SDA`) + `10 kΩ` pull-up to `3.3 V`
- `CN1` **Pin 4** (`3V3`) → `SEN69C` **Pin 1** (`VDD`) + top legs of both `10 kΩ` pull-ups
- Cap `SEN69C` **Pins 5 & 6** separately just like above!
