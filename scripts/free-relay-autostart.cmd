@echo off
rem Double-click this file and click Yes on the UAC prompt.
rem Registers the free RevoCoin relay to start hidden at every sign-in.
rem Re-run any time; it replaces the existing task.
setlocal
net session >nul 2>&1
if %errorlevel% neq 0 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
set "RELAY=%~dp0relay-watchdog.ps1"
schtasks /Create /TN "RevoCoin Free Relay" /TR "powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"%RELAY%\"" /SC ONLOGON /RL LIMITED /F
if %errorlevel%==0 (
    echo.
    echo Task "RevoCoin Free Relay" created. It starts at your next sign-in.
    echo The watchdog restarts the relay if the node ever exits.
    echo Keep Tailscale signed in; Funnel settings persist across reboots.
) else (
    echo.
    echo Could not create the task. Right-click this file and choose "Run as administrator".
)
echo.
pause
