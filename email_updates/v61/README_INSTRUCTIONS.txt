SERVUS BOTS - AIR QUALITY MONITORING PROBE
Firmware Update Package v61 (v061) - Instructions
================================================

ALREADY ON v58, v59, OR v60? (WIRELESS OTA - NO USB CABLE NEEDED)
----------------------------------------------------------------
1. Recommended for ALL v59/v60 probes to fix hourly (56m 15s) mDNS reboots.
2. Open http://<probe-ip>/update (or click the Update banner at http://<probe-ip>/)
   and tap "Download & Install v61".
3. Home Assistant users can install via Settings -> Updates or run
   script.air_probe_ota_check_now.

ON v57 OR OLDER? (ONE-TIME USB FLASH TO INSTALL MCUBOOT + v61)
--------------------------------------------------------------
1. Extract ALL files from this ZIP into a single folder on your Windows PC.
2. Connect the Air Quality Monitoring Probe via USB-C data cable.
3. Double-click FLASH_AIR_PROBE_v61.bat (auto-detects your COM port).
   Your saved Wi-Fi, timezone, brightness, orientation, and Home Assistant
   settings in NVS flash (0x250000) are preserved automatically.
