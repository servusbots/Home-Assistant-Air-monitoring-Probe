@echo off
setlocal EnableDelayedExpansion
title Servus Bots Air Quality Probe - 1-Click Firmware v58 Flasher (One-Time OTA Bootstrap)
cd /d "%~dp0"
color 0B

echo ==============================================================================
echo                 SERVUS BOTS - AIR QUALITY MONITORING PROBE
echo                  1-Click Firmware Update: Version v58 (v058)
echo                      (Final One-Time USB OTA Bootstrap)
echo ==============================================================================
echo.
echo   Hardware Target: ELEGOO 2.8" ESP32 Touch Display (CYD) + Sensirion SEN69C
echo   Bootloader:      mcuboot_v058.bin  (flash offset 0x1000)
echo   Firmware Binary: air_probe_v058.bin (flash offset 0x20000, ECDSA-P256 signed)
echo.
echo   What's New in Version v58:
echo     1. MCUboot dual-slot signed OTA with automatic 15s rollback protection.
echo     2. Standalone Web OTA portal (http://^<probe-ip^>/update) - no HA needed.
echo     3. Home Assistant Native API v1.10 Update entity + midnight 12AM Yes/No.
echo     4. Fixed UI freeze (BUG-017): 38 KB LVGL heap, lazy OTA modal, WDT0 reset.
echo     5. Async USB SD export ^& all v57 FPU / v56 Wi-Fi ^& HASS fixes included.
echo.
echo   NOTE: This is your FINAL one-time USB flash. Your saved Wi-Fi, timezone,
echo         brightness, orientation, and HA settings in NVS (0x250000) are KEPT.
echo         Every update from v59 onward is 100%% wireless!
echo.
echo ==============================================================================
echo   [*] Step 1: Checking for standalone flasher, bootloader, and firmware...
echo ==============================================================================

if not exist "%~dp0esptool.exe" (
    color 0C
    echo [ERROR] esptool.exe not found in this folder!
    echo Please make sure you unzipped all files into the same folder.
    goto :FAIL
)

if not exist "%~dp0mcuboot_v058.bin" (
    color 0C
    echo [ERROR] mcuboot_v058.bin not found in this folder!
    echo Please make sure you unzipped all files into the same folder.
    goto :FAIL
)

if not exist "%~dp0air_probe_v058.bin" (
    color 0C
    echo [ERROR] air_probe_v058.bin not found in this folder!
    echo Please make sure you unzipped all files into the same folder.
    goto :FAIL
)

echo [OK] esptool.exe found.
echo [OK] mcuboot_v058.bin found.
echo [OK] air_probe_v058.bin found.
echo.

echo ==============================================================================
echo   [*] Step 2: Auto-detecting connected Air Quality Probe COM port...
echo ==============================================================================

set TARGET_PORT=

for /f "tokens=*" %%P in ('powershell -NoProfile -ExecutionPolicy Bypass -Command "try { $p = Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -match 'CH340|USB-SERIAL|CP210|ESP' }; if ($p -and $p.FriendlyName -match '\((COM\d+)\)') { $Matches[1] } } catch {}"') do (
    set TARGET_PORT=%%P
)

if not defined TARGET_PORT (
    for /f "tokens=*" %%P in ('powershell -NoProfile -ExecutionPolicy Bypass -Command "[System.IO.Ports.SerialPort]::GetPortNames() | Where-Object { $_ -ne 'COM1' } | Select-Object -First 1"') do (
        set TARGET_PORT=%%P
    )
)

if not defined TARGET_PORT (
    echo [WARNING] Automatic detection could not find a USB-serial port.
    echo.
    set /p TARGET_PORT="Please enter your probe's COM port (e.g. COM6, COM12): "
)

if not defined TARGET_PORT (
    color 0C
    echo [ERROR] No COM port specified. Aborting.
    goto :FAIL
)

echo.
echo   [TARGET] Target Hardware Serial Port: %TARGET_PORT%
echo.

echo ==============================================================================
echo   [*] Step 3: Flashing MCUboot + Firmware v58 to %TARGET_PORT% at 460800 baud...
echo ==============================================================================
echo.

"%~dp0esptool.exe" --chip esp32 --port %TARGET_PORT% --baud 460800 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 "%~dp0mcuboot_v058.bin" 0x20000 "%~dp0air_probe_v058.bin"

if %ERRORLEVEL% equ 0 (
    color 0A
    echo.
    echo ==============================================================================
    echo   [SUCCESS] MCUboot + Firmware v58 successfully flashed to %TARGET_PORT%!
    echo   Your probe will now reboot and display the "v58" splash screen.
    echo   Future updates (v59+) can be installed wirelessly via /update or HA!
    echo ==============================================================================
    echo.
    pause
    exit /b 0
) else (
    color 0E
    echo.
    echo [WARNING] Flashing failed at 460800 baud. Retrying at 115200 baud...
    echo.
    "%~dp0esptool.exe" --chip esp32 --port %TARGET_PORT% --baud 115200 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 "%~dp0mcuboot_v058.bin" 0x20000 "%~dp0air_probe_v058.bin"
    if !ERRORLEVEL! equ 0 (
        color 0A
        echo.
        echo ==============================================================================
        echo   [SUCCESS] MCUboot + Firmware v58 successfully flashed at 115200 baud!
        echo   Your probe will now reboot and display the "v58" splash screen.
        echo   Future updates (v59+) can be installed wirelessly via /update or HA!
        echo ==============================================================================
        echo.
        pause
        exit /b 0
    ) else (
        color 0C
        echo.
        echo [ERROR] Flashing failed on %TARGET_PORT%.
        goto :FAIL
    )
)

:FAIL
echo.
echo ==============================================================================
echo   [TROUBLESHOOTING TIPS]
echo   1. Ensure the USB cable is a DATA cable (not charge-only).
echo   2. Close any open serial monitors (Arduino IDE, PuTTY, VS Code) on %TARGET_PORT%.
echo   3. Hold the BOOT button on the CYD board while plugging in USB if needed.
echo ==============================================================================
echo.
pause
exit /b 1
