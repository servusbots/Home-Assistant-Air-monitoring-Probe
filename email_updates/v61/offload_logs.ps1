# Servus Bots Air Quality Probe - MicroSD Log Offloader via USB Serial
$Host.UI.RawUI.WindowTitle = "Servus Bots Air Quality Probe - MicroSD Log Downloader"

Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "                SERVUS BOTS - AIR QUALITY MONITORING PROBE                    " -ForegroundColor White
Write-Host "                   MicroSD Offline CSV Log Downloader (USB)                   " -ForegroundColor Yellow
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "  This utility retrieves offline environmental CSV logs directly from the" -ForegroundColor Gray
Write-Host "  MicroSD card via the USB-C cable without removing the SD card." -ForegroundColor Gray
Write-Host ""
Write-Host "  [TIP] You can also download logs wirelessly over Wi-Fi without a cable!" -ForegroundColor Green
Write-Host "        Just visit: http://<probe_ip>/logs in your web browser." -ForegroundColor Green
Write-Host ""

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $scriptDir) { $scriptDir = Get-Location }
$outputDir = Join-Path $scriptDir "SD_Logs"

if (-not (Test-Path $outputDir)) {
    New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
}

$port = $null
try {
    $devices = @(Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object {
        $_.Name -match 'CH340|USB-SERIAL|CP210|ESP' -and $_.Name -match '\(COM\d+\)'
    })
    foreach ($dev in $devices) {
        if ($dev.Name -match '\((COM\d+)\)') {
            $port = $Matches[1]
            break
        }
    }
} catch { }

if (-not $port) {
    Write-Host "[ERROR] Could not detect connected Air Quality Probe!" -ForegroundColor Red
    Write-Host "Please connect the probe via USB-C and run this script again." -ForegroundColor Yellow
    if (-not [Console]::IsInputRedirected) { Read-Host "Press Enter to exit..." }
    exit 1
}

Write-Host "  [CONNECTED] Detected Air Quality Probe on $port." -ForegroundColor Green
Write-Host ""
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "  INSTRUCTIONS:" -ForegroundColor Yellow
Write-Host "  1. On the Air Quality Probe display, tap Tab 5 ('5: TOOLS')." -ForegroundColor White
Write-Host "  2. Tap the green button: 'Export SD to USB'." -ForegroundColor White
Write-Host "  3. The probe will stream all offline CSV logs over the USB cable." -ForegroundColor White
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "  Listening on $port at 115200 baud... (Waiting for Export button tap)" -ForegroundColor Gray
Write-Host ""

$sp = New-Object System.IO.Ports.SerialPort $port, 115200, "None", 8, "One"
$sp.DtrEnable = $false
$sp.RtsEnable = $false
$sp.ReadTimeout = 1000
$sp.WriteTimeout = 1000

try {
    $sp.Open()
} catch {
    Write-Host "[ERROR] Could not open $port. Ensure no other application (PuTTY, Arduino) is using it." -ForegroundColor Red
    Read-Host "Press Enter to exit..."
    exit 1
}

$currentFile = $null
$fileWriter = $null
$filesSaved = 0
$totalBytes = 0
$timeoutCounter = 0

while ($timeoutCounter -lt 120) {
    try {
        $line = $sp.ReadLine().Trim()
        $timeoutCounter = 0

        if ($line -eq "=== EXPORT_BEGIN ===") {
            Write-Host "  [*] Received EXPORT_BEGIN trigger from probe!" -ForegroundColor Green
        }
        elseif ($line -match '^=== START_FILE:\s*([A-Za-z0-9_.~-]+)\s*===$') {
            $fname = $Matches[1]
            $filePath = Join-Path $outputDir $fname
            Write-Host "  [+] Downloading $fname..." -ForegroundColor Cyan
            $fileWriter = [System.IO.StreamWriter]::new($filePath, $false, [System.Text.Encoding]::UTF8)
            $currentFile = $fname
        }
        elseif ($line -match '^=== END_FILE:\s*([A-Za-z0-9_.~-]+)\s*===$') {
            if ($fileWriter) {
                $fileWriter.Close()
                $fileWriter = $null
                $filesSaved++
                $savedFile = Join-Path $outputDir $Matches[1]
                if (Test-Path $savedFile) {
                    $sz = (Get-Item $savedFile).Length
                    $totalBytes += $sz
                    Write-Host "  [OK] Saved $($Matches[1]) ($([Math]::Round($sz / 1024, 1)) KB)" -ForegroundColor Green
                }
            }
            $currentFile = $null
        }
        elseif ($line -eq "=== EXPORT_COMPLETE ===") {
            Write-Host ""
            Write-Host "  [SUCCESS] All files exported successfully!" -ForegroundColor Green
            break
        }
        elseif ($currentFile -and $fileWriter) {
            $fileWriter.WriteLine($line)
        }
    } catch [System.TimeoutException] {
        $timeoutCounter++
        if ($timeoutCounter % 10 -eq 0) {
            Write-Host "  ... Waiting for export button tap ($timeoutCounter s) ..." -ForegroundColor Gray
        }
    } catch {
        Write-Host "  [NOTE] $($_.Exception.Message)" -ForegroundColor DarkGray
    }
}

if ($fileWriter) {
    $fileWriter.Close()
}
$sp.Close()

Write-Host ""
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host "  DOWNLOAD COMPLETE: $filesSaved files saved ($([Math]::Round($totalBytes / 1024, 1)) KB total)" -ForegroundColor Yellow
Write-Host "  Saved location: $outputDir" -ForegroundColor White
Write-Host "==============================================================================" -ForegroundColor Cyan
Write-Host ""

try { Invoke-Item $outputDir } catch {}
if (-not [Console]::IsInputRedirected) {
    try { Read-Host "Press Enter to exit..." } catch {}
}

