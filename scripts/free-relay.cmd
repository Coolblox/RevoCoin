@echo off
rem Zero-cost RevoCoin relay launcher. See docs/FREE.md.
rem This wrapper avoids PowerShell's default script execution policy.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0free-relay.ps1" %*
exit /b %ERRORLEVEL%
