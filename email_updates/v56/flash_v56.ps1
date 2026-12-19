# Servus Bots Air Quality Probe - 1-Click Firmware v56 Flasher (PowerShell)
$Host.UI.RawUI.WindowTitle = "Servus Bots Air Quality Probe - Firmware v56 Flasher"

Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "                SERVUS BOTS - AIR QUALITY MONITORING PROBE                    " -ForegroundColor White
Write-Host "                   1-Click Firmware Update: Version v56                       " -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "  Hardware Target: ELEGOO ESP32 2.8`" Touch Display (CYD) + Sensirion SEN69C" -ForegroundColor Gray
Write-Host "  Firmware Binary: air_probe_v056.bin (Unified 3-Way Orientation)" -ForegroundColor Gray
Write-Host ""
Write-Host "  What's New in Version v56:" -ForegroundColor White
Write-Host "    1. Fixed Wi-Fi 'Save & Join' 1-2s snap-back to 'Disconnected'." -ForegroundColor White
Write-Host "    2. Added automatic software radio reset (clears stuck Wi-Fi w/o unplug)." -ForegroundColor White
Write-Host "    3. Added RF stability tuning (PS=NONE, 18.0 dBm TX cap, faster DHCP)." -ForegroundColor White
Write-Host "    4. Shows clear Wi-Fi error reasons (AP Not Found, Auth/Pwd Fail, etc.)." -ForegroundColor White
Write-Host "    5. Auto-trims SSID spaces, thread-safe Wi-Fi serialization & v56 badge." -ForegroundColor White
Write-Host ""

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $scriptDir) { $scriptDir = Get-Location }
$esptool = Join-Path $scriptDir "esptool.exe"
$binFile = Join-Path $scriptDir "air_probe_v056.bin"

if (-not (Test-Path $esptool)) {
    Write-Host "[ERROR] esptool.exe not found in $scriptDir!" -ForegroundColor Red
    Write-Host "Please extract all files from the zip into a folder and try again." -ForegroundColor Yellow
    Read-Host "Press Enter to exit..."
    exit 1
}

if (-not (Test-Path $binFile)) {
    Write-Host "[ERROR] air_probe_v056.bin not found in $scriptDir!" -ForegroundColor Red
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
    $port = Read-Host "  Please enter your probe COM port (e.g. COM3, COM6)"
}

if (-not $port) {
    Write-Host "[ERROR] No COM port specified. Exiting..." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    exit 1
}

Write-Host ""
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "  [*] Step 2: Flashing Firmware v56 to $port at 460800 baud..." -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""

& $esptool --chip esp32 --port $port --baud 460800 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 $binFile

if ($LASTEXITCODE -eq 0) {
    Write-Host ""
    Write-Host "==============================================================================" -ForegroundColor Green
    Write-Host "  [SUCCESS] Firmware v56 successfully flashed to $port!" -ForegroundColor Green
    Write-Host "  Your probe is rebooting now into v56." -ForegroundColor White
    Write-Host "==============================================================================" -ForegroundColor Green
} else {
    Write-Host ""
    Write-Host "  [WARNING] High-speed flash failed. Retrying at 115200 baud..." -ForegroundColor Yellow
    & $esptool --chip esp32 --port $port --baud 115200 --before default-reset --after hard-reset write-flash -z --flash-mode dio --flash-freq 40m --flash-size detect 0x1000 $binFile
    if ($LASTEXITCODE -eq 0) {
        Write-Host ""
        Write-Host "==============================================================================" -ForegroundColor Green
        Write-Host "  [SUCCESS] Firmware v56 successfully flashed at 115200 baud!" -ForegroundColor Green
        Write-Host "  Your probe is rebooting now into v56." -ForegroundColor White
        Write-Host "==============================================================================" -ForegroundColor Green
    } else {
        Write-Host ""
        Write-Host "[ERROR] Flashing failed. Please check cable and COM port, then try again." -ForegroundColor Red
    }
}

Write-Host ""
Read-Host "Press Enter to exit..."
