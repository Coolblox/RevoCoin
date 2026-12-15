@echo off
rem Stops the local RevoCoin relay, the read-only explorer, and their watchdog.
rem No Administrator needed. Tailscale Funnel stays configured but has nothing to
rem proxy until the watchdog or free-relay.cmd starts them again.
setlocal
powershell -NoProfile -Command "$w = Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'powershell.exe' -and $_.CommandLine -match 'relay-watchdog\.ps1' }; foreach ($p in $w) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }; $r = Get-NetTCPConnection -LocalPort 28446 -State Listen -ErrorAction SilentlyContinue; if ($r) { Stop-Process -Id ($r | Select-Object -First 1).OwningProcess -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin relay stopped.' } else { Write-Host 'RevoCoin relay is not running.' }; $e = Get-NetTCPConnection -LocalPort 28445 -State Listen -ErrorAction SilentlyContinue; if ($e) { Stop-Process -Id ($e | Select-Object -First 1).OwningProcess -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin explorer stopped.' } else { Write-Host 'RevoCoin explorer is not running.' }"
echo.
pause
