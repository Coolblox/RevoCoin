@echo off
rem Registers the free RevoCoin relay watchdog to start at every sign-in.
rem No Administrator prompt; this is a per-user Scheduled Task.
rem Re-run any time; it replaces and re-enables the existing task.
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install-relay-task.ps1"
if %errorlevel% neq 0 (
    echo.
    echo Could not register the task. Run this file from the repository's scripts folder.
)
echo.
pause
