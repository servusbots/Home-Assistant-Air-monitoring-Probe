@echo off
setlocal
title Servus Bots Air Quality Probe - MicroSD Log Downloader
cd /d "%~dp0"
color 0B

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0offload_logs.ps1"
if %errorlevel% neq 0 (
    echo.
    echo Press any key to exit...
    pause >nul
)
