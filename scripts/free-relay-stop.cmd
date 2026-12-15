@echo off
rem Stops the local RevoCoin relay and its watchdog. No Administrator needed.
rem Tailscale Funnel stays configured but has nothing to proxy until the relay
rem is started again with free-relay.cmd, the watchdog, or at sign-in.
setlocal
powershell -NoProfile -Command "$w = Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'powershell.exe' -and $_.CommandLine -match 'relay-watchdog\.ps1' }; foreach ($p in $w) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }; $c = Get-NetTCPConnection -LocalPort 28446 -State Listen -ErrorAction SilentlyContinue; if ($c) { Stop-Process -Id ($c | Select-Object -First 1).OwningProcess -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin relay stopped.' } else { Write-Host 'RevoCoin relay is not running.' }"
echo.
pause
