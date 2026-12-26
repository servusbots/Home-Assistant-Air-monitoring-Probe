==============================================================================
                 SERVUS BOTS - AIR QUALITY MONITORING PROBE
                  FIRMWARE v59 (v059) UPDATE & INSTRUCTIONS
==============================================================================

Welcome to Firmware v59 (v059) for the Servus Bots 10-in-1 Indoor Air
Quality Monitoring Probe (ELEGOO ESP32-2432S028R CYD + Sensirion SEN69C).

NEW IN v59: BUILT-IN MULTI-PROBE TABLET & BROWSER DASHBOARD!
Open http://<probe-ip>/ on any Android tablet, phone, or PC browser on your
local Wi-Fi to view 1 or ALL of your probes together — NO Home Assistant
server and NO app store download required!

------------------------------------------------------------------------------
HOW TO UPDATE TO v59:
------------------------------------------------------------------------------
OPTION A — Already on v58 (Wireless OTA, NO USB Cable Needed):
  * Standalone Web Portal: Open http://<probe-ip>/update in your browser and
    click "Download & Install v59" (or upload air_probe_v059.bin manually).
  * Home Assistant (if configured): Wait for the 12:00 AM nightly prompt and
    tap "Yes — Download & Install".

OPTION B — Currently on v57 or older (One-Time USB Flash):
  1. Extract ALL files from air_probe_v59_update.zip (or v59.zip) into a folder.
  2. Connect your probe to your Windows PC using a USB-C data cable.
  3. Double-click "FLASH_AIR_PROBE_v59.bat".
     (Do NOT run only the .bat alone — keep esptool.exe, mcuboot_v059.bin,
      and air_probe_v059.bin in the same extracted folder.)
  4. Wait for "[SUCCESS] MCUboot + Firmware v59 successfully flashed!".
     Your saved Wi-Fi, timezone, brightness, orientation & HA settings in
     NVS flash (0x250000) are PRESERVED. Future updates are 100% wireless!

------------------------------------------------------------------------------
HOW TO USE THE NEW TABLET DASHBOARD (http://<probe-ip>/):
------------------------------------------------------------------------------
1. Find your probe's IP address on Screen 4 (4: SETUP).
2. Open Chrome on your tablet/phone/PC and visit:  http://<probe-ip>/
3. Optional Android App Mode: Chrome menu (3 dots) -> "Add to Home screen".
4. Switch between Cards, Compare, and Single views at the top.
5. Tap "+ Probes" -> "Scan Network" to discover & add other probes on Wi-Fi.
6. Tap "Outdoor: Set ZIP / Address" to compare indoor air vs local outdoor AQI.
7. See Section 12 of USER_MANUAL.pdf for the complete Tablet Dashboard guide!

------------------------------------------------------------------------------
WHAT'S IN THIS UPDATE PACKAGE (13 FILES):
------------------------------------------------------------------------------
 1. mcuboot_v059.bin         - Signed-image MCUboot bootloader (offset 0x1000)
 2. air_probe_v059.bin       - ECDSA-P256 signed firmware v59 (offset 0x20000)
 3. FLASH_AIR_PROBE_v59.bat  - 1-Click USB flasher (Windows)
 4. flash_v59.ps1            - Native PowerShell USB flasher
 5. OFFLOAD_SD_LOGS.bat      - 1-Click MicroSD CSV log offload utility
 6. offload_logs.ps1         - PowerShell MicroSD log offload engine
 7. esptool.exe              - Standalone ROM bootloader flasher
 8. CHANGELOG.md             - Detailed technical changelog (Markdown)
 9. CHANGELOG.txt            - Detailed technical changelog (Plain Text)
10. README_INSTRUCTIONS.txt  - This instruction sheet
11. USER_MANUAL.md           - Complete user manual (Markdown)
12. USER_MANUAL.html         - Complete user manual (Web / HTML)
13. USER_MANUAL.pdf          - Complete user manual (Printable PDF)

Enjoy your updated Servus Bots Air Quality Monitoring Probe!
