SERVUS BOTS - AIR QUALITY MONITORING PROBE
Firmware Update Package v60 (v060) - Instructions
================================================

ALREADY ON v58 OR v59? (WIRELESS OTA - NO USB CABLE NEEDED)
-----------------------------------------------------------
1. Open http://<probe-ip>/ in your browser to see the automatic Update banner,
   or open http://<probe-ip>/update directly and click "Download & Install v60".
2. Home Assistant users with home_assistant/air_probe_ota_package.yaml installed
   will see "Update available (v60)" in Settings -> Updates and get a midnight
   12:00 AM Yes / No notification (or run script.air_probe_ota_check_now).

ON v57 OR OLDER? (ONE-TIME USB FLASH TO INSTALL MCUBOOT + v60)
--------------------------------------------------------------
1. Extract ALL files from this ZIP into a single folder on your Windows PC.
2. Connect the Air Quality Monitoring Probe via USB-C data cable.
3. Double-click FLASH_AIR_PROBE_v60.bat (auto-detects your COM port).
   Your saved Wi-Fi, timezone, brightness, orientation, and Home Assistant
   settings in NVS flash (0x250000) are preserved automatically.
4. All future updates after v58+ are 100% wireless!

OTHER FILES IN THIS PACKAGE:
  - USER_MANUAL.pdf / .html / .md : Complete user manual (updated for v60)
  - OFFLOAD_SD_LOGS.bat           : Export offline MicroSD logs via USB
  - CHANGELOG.md / CHANGELOG.txt  : Detailed release notes
