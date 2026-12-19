==============================================================================
                 SERVUS BOTS - AIR QUALITY MONITORING PROBE
                  FIRMWARE v56 (v056) UPDATE & INSTRUCTIONS
==============================================================================

Welcome to Firmware v56 (v056) for the Servus Bots 10-in-1 Indoor Air
Quality Monitoring Probe (ELEGOO ESP32-2432S028R CYD + Sensirion SEN69C).

------------------------------------------------------------------------------
WHAT'S IN THIS UPDATE PACKAGE:
------------------------------------------------------------------------------
1. air_probe_v056.bin        - Production firmware binary (v56)
2. FLASH_AIR_PROBE_v56.bat   - 1-Click flasher script for Windows
3. flash_v56.ps1             - Native PowerShell flasher script
4. OFFLOAD_SD_LOGS.bat       - 1-Click MicroSD CSV log offload utility
5. offload_logs.ps1          - PowerShell MicroSD log offload engine
6. esptool.exe               - Standalone ROM bootloader flasher
7. CHANGELOG.md / txt        - Detailed technical changelog
8. USER_MANUAL.md/html/pdf   - Complete hardware and software user guide

------------------------------------------------------------------------------
HOW TO FLASH YOUR PROBE (1-CLICK INSTRUCTIONS):
------------------------------------------------------------------------------
Step 1: Connect your probe to your Windows PC using a USB-C data cable.
Step 2: Double-click "FLASH_AIR_PROBE_v56.bat".
Step 3: The script will automatically detect your probe's COM port and flash
        the update at high speed (460800 baud).
Step 4: Once complete, the probe will automatically reboot and display the
        clean "v56" splash screen.

NOTE: Your saved Wi-Fi credentials, timezone, brightness, orientation, and
Home Assistant settings in NVS flash are preserved across the update.

------------------------------------------------------------------------------
KEY FIXES & FEATURES IN FIRMWARE v56:
------------------------------------------------------------------------------
1. FIXED WI-FI "SAVE & JOIN" 1-2s SNAP-BACK & SILENT ERRORS:
   - Tapping "Save & Join" on Screen 4 ("SETUP") now holds "Joining..."
     smoothly without snapping back to gray "Disconnected" during handoff.
   - Connection failures now show a red button with the exact reason:
     * "AP Not Found"   - Network name not found on 2.4 GHz.
     * "Auth/Pwd Fail"  - Network found, password or handshake rejected.
     * "WPA3 Not Supp." - Router requires WPA3-only.
     * "DHCP Timeout"   - Connected to Wi-Fi, no IP address received.
     * "Connect Failed" - General connection error.
   - Accidental leading/trailing spaces in the SSID field are automatically
     trimmed.

2. AUTOMATIC SOFTWARE RADIO RESET & RF STABILITY TUNING:
   - If the Wi-Fi radio gets stuck (previously requiring a 10-second power
     unplug), v56 now automatically performs a ~176 ms software radio reset
     when retrying or tapping "Save & Join" while disconnected.
   - Disables flaky Wi-Fi modem sleep (WIFI_PS_NONE) and backs off peak TX
     power slightly to 18.0 dBm for rock-solid CYD 3.3V stability.
   - Faster DHCP IP lease acquisition (7.6 s cold boot on test unit).

3. ALL v55 FEATURES PRESERVED:
   - Home Assistant Screen Brightness slider (5%-100%), fixed Power Mode &
     Life-Safety Alerts remote control, 2-client ESPHome TCP server stability,
     and IRAM-safe ESP32 SPI flash cache/IRQ guard.

------------------------------------------------------------------------------
SUPPORT & ASSISTANCE:
------------------------------------------------------------------------------
For troubleshooting or questions, please refer to the included USER_MANUAL.pdf.
Enjoy your updated Servus Bots Air Quality Monitoring Probe!
