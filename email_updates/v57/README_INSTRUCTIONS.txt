==============================================================================
                 SERVUS BOTS - AIR QUALITY MONITORING PROBE
                  FIRMWARE v57 (v057) UPDATE & INSTRUCTIONS
==============================================================================

Welcome to Firmware v57 (v057) for the Servus Bots 10-in-1 Indoor Air
Quality Monitoring Probe (ELEGOO ESP32-2432S028R CYD + Sensirion SEN69C).

------------------------------------------------------------------------------
WHAT'S IN THIS UPDATE PACKAGE:
------------------------------------------------------------------------------
1. air_probe_v057.bin        - Production firmware binary (v57)
2. FLASH_AIR_PROBE_v57.bat   - 1-Click flasher script for Windows
3. flash_v57.ps1             - Native PowerShell flasher script
4. OFFLOAD_SD_LOGS.bat       - 1-Click MicroSD CSV log offload utility
5. offload_logs.ps1          - PowerShell MicroSD log offload engine
6. esptool.exe               - Standalone ROM bootloader flasher
7. CHANGELOG.md / txt        - Detailed technical changelog
8. USER_MANUAL.md/html/pdf   - Complete hardware and software user guide

------------------------------------------------------------------------------
HOW TO FLASH YOUR PROBE (1-CLICK INSTRUCTIONS):
------------------------------------------------------------------------------
Step 1: Connect your probe to your Windows PC using a USB-C data cable.
Step 2: Double-click "FLASH_AIR_PROBE_v57.bat".
Step 3: The script will automatically detect your probe's COM port and flash
        the update at high speed (460800 baud).
Step 4: Once complete, the probe will automatically reboot and display the
        clean "v57" splash screen.

NOTE: Your saved Wi-Fi credentials, timezone, brightness, orientation, and
Home Assistant settings in NVS flash are preserved across the update.

------------------------------------------------------------------------------
KEY FIXES & FEATURES IN FIRMWARE v57:
------------------------------------------------------------------------------
1. FIXED RARE SINGLE-POLL PM1.0 / FLOAT SPIKES (BUG-016):
   - Enabled full hardware FPU register context saving/restoring
     (CONFIG_FPU=y, CONFIG_FPU_SHARING=y) so preemptive UI and sensor
     threads can never corrupt floating-point divisions mid-calculation.
   - Rebalanced watchdog and logging stacks (+512 B each, 0 B net DRAM
     growth) for full headroom with FPU context frames.

2. DEFENSE-IN-DEPTH SENSOR VALIDATION:
   - Atomic decoding ensures invalid/corrupt frames never pollute live
     telemetry or Home Assistant.
   - Validates finite floats, SEN69C datasheet physical ranges, and PM
     size hierarchy (PM1.0 <= PM2.5 <= PM4.0 <= PM10.0), with raw hex
     diagnostic logging on any rejected frame.
   - ESPHome publisher refuses to transmit NaN/Inf floats.

3. ALL v56 FEATURES PRESERVED:
   - Fixed Wi-Fi "Save & Join" 1-2s snap-back, automatic software radio
     reset, RF stability tuning (PS=NONE, 18.0 dBm TX cap, faster DHCP),
     clear Screen 4 Wi-Fi error reasons, HASS Screen Brightness slider,
     fixed Power Mode & Life-Safety Alerts control, 2-client ESPHome
     server stability, and IRAM-safe SPI flash cache/IRQ guard.

------------------------------------------------------------------------------
SUPPORT & ASSISTANCE:
------------------------------------------------------------------------------
For troubleshooting or questions, please refer to the included USER_MANUAL.pdf.
Enjoy your updated Servus Bots Air Quality Monitoring Probe!
