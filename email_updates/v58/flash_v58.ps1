# Servus Bots Air Quality Probe - 1-Click Firmware v58 Flasher (PowerShell)
$Host.UI.RawUI.WindowTitle = "Servus Bots Air Quality Probe - Firmware v58 Flasher (One-Time OTA Bootstrap)"

Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "                SERVUS BOTS - AIR QUALITY MONITORING PROBE                    " -ForegroundColor White
Write-Host "        1-Click Firmware Update: Version v58 (Final One-Time USB Flash)       " -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "  Hardware Target: ELEGOO ESP32 2.8`" Touch Display (CYD) + Sensirion SEN69C" -ForegroundColor Gray
Write-Host "  Bootloader:      mcuboot_v058.bin  (flash offset 0x1000)" -ForegroundColor Gray
Write-Host "  Firmware Binary: air_probe_v058.bin (flash offset 0x20000, ECDSA-P256 signed)" -ForegroundColor Gray
Write-Host ""
Write-Host "  What's New in Version v58:" -ForegroundColor White
Write-Host "    1. MCUboot dual-slot signed OTA with automatic 15s rollback protection." -ForegroundColor White
Write-Host "    2. Standalone Web OTA portal (http://<probe-ip>/update) - no HA needed." -ForegroundColor White
Write-Host "    3. Home Assistant Native API v1.10 Update entity + midnight 12AM Yes/No." -ForegroundColor White
Write-Host "    4. Fixed UI freeze (BUG-017): 38 KB LVGL heap, lazy OTA modal, WDT0 reset." -ForegroundColor White
Write-Host "    5. Async USB SD export & all v57 FPU / v56 Wi-Fi & HASS fixes included." -ForegroundColor White
Write-Host ""
Write-Host "  NOTE: Your saved Wi-Fi, timezone, brightness, orientation & HA settings" -ForegroundColor Yellow
Write-Host "        in NVS (0x250000) are preserved. Updates from v59+ are wireless!" -ForegroundColor Yellow
Write-Host ""

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $scriptDir) { $scriptDir = Get-Location }
$esptool = Join-Path $scriptDir "esptool.exe"
$bootFile = Join-Path $scriptDir "mcuboot_v058.bin"
$binFile = Join-Path $scriptDir "air_probe_v058.bin"

if (-not (Test-Path $esptool)) {
    Write-Host "[ERROR] esptool.exe not found in $scriptDir!" -ForegroundColor Red
    Write-Host "Please extract all files from the zip into a folder and try again." -ForegroundColor Yellow
    Read-Host "Press Enter to exit..."
    exit 1
}

if (-not (Test-Path $bootFile)) {
    Write-Host "[ERROR] mcuboot_v058.bin not found in $scriptDir!" -ForegroundColor Red
    Write-Host "Please extract all files from the zip into a folder and try again." -ForegroundColor Yellow
    Read-Host "Press Enter to exit..."
    exit 1
}

if (-not (Test-Path $binFile)) {
    Write-Host "[ERROR] air_probe_v058.bin not found in $scriptDir!" -ForegroundColor Red
    Write-Host "Please extract all files from the zip into a folder and try again." -ForegroundColor Yellow
    Read-Host "Press Enter to exit..."
    exit 1
}

Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "  [*] Step 1: Scanning for connected Air Quality Probe..." -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""

$port = $null
try {
    $pnp = Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue | Where-Object {
        $_.FriendlyName -match 'CH340|USB-SERIAL|CP210|ESP'
    }
    if ($pnp -and $pnp.FriendlyName -match '\((COM\d+)\)') {
        $port = $Matches[1]
    }
} catch { }

if (-not $port) {
    try {
        $allPorts = [System.IO.Ports.SerialPort]::GetPortNames() | Where-Object { $_ -ne 'COM1' }
        if ($allPorts) {
            $port = $allPorts[0]
        }
    } catch { }
}

if ($port) {
    Write-Host "  [FOUND] Detected Air Quality Probe on $port!" -ForegroundColor Green
} else {
    Write-Host "  [?] Could not auto-detect COM port." -ForegroundColor Yellow
    $port = Read-Host "  Please enter your probe COM port (e.g. COM6, COM12)"
}

if (-not $port) {
    Write-Host "[ERROR] No COM port specified. Exiting..." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    exit 1
}

Write-Host ""
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "  [*] Step 2: Flashing MCUboot + Firmware v58 to $port at 460800 baud..." -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""

& $esptool --chip esp32 --port $port --baud 460800 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 $bootFile 0x20000 $binFile

if ($LASTEXITCODE -eq 0) {
    Write-Host ""
    Write-Host "==============================================================================" -ForegroundColor Green
    Write-Host "  [SUCCESS] MCUboot + Firmware v58 successfully flashed to $port!" -ForegroundColor Green
    Write-Host "  Your probe is rebooting now into v58. Future updates (v59+) are wireless!" -ForegroundColor White
    Write-Host "==============================================================================" -ForegroundColor Green
} else {
    Write-Host ""
    Write-Host "  [WARNING] High-speed flash failed. Retrying at 115200 baud..." -ForegroundColor Yellow
    & $esptool --chip esp32 --port $port --baud 115200 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 $bootFile 0x20000 $binFile
    if ($LASTEXITCODE -eq 0) {
        Write-Host ""
        Write-Host "==============================================================================" -ForegroundColor Green
        Write-Host "  [SUCCESS] MCUboot + Firmware v58 successfully flashed at 115200 baud!" -ForegroundColor Green
        Write-Host "  Your probe is rebooting now into v58. Future updates (v59+) are wireless!" -ForegroundColor White
        Write-Host "==============================================================================" -ForegroundColor Green
    } else {
        Write-Host ""
        Write-Host "[ERROR] Flashing failed. Please check cable and COM port, then try again." -ForegroundColor Red
    }
}

Write-Host ""
Read-Host "Press Enter to exit..."
