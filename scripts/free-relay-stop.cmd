@echo off
rem Stops the local RevoCoin relay. No Administrator needed.
rem Tailscale Funnel stays configured but has nothing to proxy until the relay
rem is started again with free-relay.cmd or the "RevoCoin Free Relay" task.
setlocal
powershell -NoProfile -Command "$c = Get-NetTCPConnection -LocalPort 28446 -State Listen -ErrorAction SilentlyContinue; if ($c) { $procId = ($c | Select-Object -First 1).OwningProcess; Stop-Process -Id $procId -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin relay stopped.' } else { Write-Host 'RevoCoin relay is not running.' }"
echo.
pause
