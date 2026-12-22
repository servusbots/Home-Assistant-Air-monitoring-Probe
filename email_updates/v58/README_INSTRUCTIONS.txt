==============================================================================
                 SERVUS BOTS - AIR QUALITY MONITORING PROBE
                  FIRMWARE v58 (v058) UPDATE & INSTRUCTIONS
==============================================================================

Welcome to Firmware v58 (v058) for the Servus Bots 10-in-1 Indoor Air
Quality Monitoring Probe (ELEGOO ESP32-2432S028R CYD + Sensirion SEN69C).

*** IMPORTANT: FINAL ONE-TIME USB FLASH ***
This v58 update installs the MCUboot dual-slot bootloader so that every
future firmware update (v59 onward) can be installed 100% WIRELESSLY over
Wi-Fi — either directly from your web browser OR automatically through
Home Assistant!

Your saved Wi-Fi credentials, timezone, DST, brightness, orientation, and
Home Assistant settings stored in NVS flash (0x250000) are PRESERVED.

------------------------------------------------------------------------------
WHAT'S IN THIS UPDATE PACKAGE (13 FILES):
------------------------------------------------------------------------------
 1. mcuboot_v058.bin         - Signed-image MCUboot bootloader (offset 0x1000)
 2. air_probe_v058.bin       - ECDSA-P256 signed firmware v58 (offset 0x20000)
 3. FLASH_AIR_PROBE_v58.bat  - 1-Click USB bootstrap flasher (Windows)
 4. flash_v58.ps1            - Native PowerShell USB bootstrap flasher
 5. OFFLOAD_SD_LOGS.bat      - 1-Click MicroSD CSV log offload utility
 6. offload_logs.ps1         - PowerShell MicroSD log offload engine
 7. esptool.exe              - Standalone ROM bootloader flasher
 8. CHANGELOG.md             - Detailed technical changelog (Markdown)
 9. CHANGELOG.txt            - Detailed technical changelog (Plain Text)
10. README_INSTRUCTIONS.txt  - This instruction sheet
11. USER_MANUAL.md           - Complete user manual (Markdown, incl. OTA guide)
12. USER_MANUAL.html         - Complete user manual (Web / HTML)
13. USER_MANUAL.pdf          - Complete user manual (Printable PDF)

------------------------------------------------------------------------------
HOW TO FLASH v58 (FINAL ONE-TIME USB UPDATE):
------------------------------------------------------------------------------
Step 1: Extract ALL files from v58.zip into a single folder.
Step 2: Connect your probe to your Windows PC using a USB-C data cable.
Step 3: Double-click "FLASH_AIR_PROBE_v58.bat".
        (Do NOT run only the .bat by itself — it needs esptool.exe,
         mcuboot_v058.bin, and air_probe_v058.bin in the same folder.)
Step 4: Wait for "[SUCCESS] MCUboot + Firmware v58 successfully flashed!".
        The probe will reboot and display the clean "v58" splash screen.

------------------------------------------------------------------------------
HOW TO UPDATE WIRELESSLY AFTER v58 (v59+):
------------------------------------------------------------------------------
Option A — Standalone Web Portal (No Home Assistant Needed):
  1. Open http://<probe-ip>/update in any phone or PC browser on your Wi-Fi.
  2. Click "Download & Install vXX" (or use Manual Offline Upload with .bin).
  3. Watch the live progress bar on both your browser and the probe screen.

Option B — Home Assistant Midnight (12:00 AM) Auto-Check (Yes / No Prompt):
  1. Copy home_assistant/air_probe_ota_package.yaml from the GitHub repo into
     /config/packages/air_probe_ota_package.yaml.
  2. Update notify service & probe entity IDs, then restart Home Assistant.
  3. Every night at 12:00 AM, HA checks GitHub and prompts Yes / No.
     Tapping "No" skips that release until the next version arrives!

See Section 11 of USER_MANUAL.pdf for complete step-by-step OTA instructions.

------------------------------------------------------------------------------
SUPPORT & ASSISTANCE:
------------------------------------------------------------------------------
For full setup details, troubleshooting, and safety standards, please open
USER_MANUAL.pdf included in this folder.
Enjoy your updated Servus Bots Air Quality Monitoring Probe!
