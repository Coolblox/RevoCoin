@echo off
rem Stops the local RevoCoin relay, the read-only explorer, and their watchdog.
rem No Administrator needed. It also disables the per-user Scheduled Task so the
rem watchdog is not restarted a minute later. Re-enable it with
rem scripts\free-relay-autostart.cmd.
setlocal
powershell -NoProfile -Command "$t = Get-ScheduledTask -TaskName 'RevoCoin Relay Watchdog' -ErrorAction SilentlyContinue; if ($t) { Stop-ScheduledTask -TaskName 'RevoCoin Relay Watchdog' -ErrorAction SilentlyContinue; Disable-ScheduledTask -TaskName 'RevoCoin Relay Watchdog' | Out-Null; Write-Host 'Scheduled task disabled.' }; $w = Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'powershell.exe' -and $_.CommandLine -match 'relay-watchdog\.ps1' }; foreach ($p in $w) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }; $r = Get-NetTCPConnection -LocalPort 28446 -State Listen -ErrorAction SilentlyContinue; if ($r) { Stop-Process -Id ($r | Select-Object -First 1).OwningProcess -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin relay stopped.' } else { Write-Host 'RevoCoin relay is not running.' }; $e = Get-NetTCPConnection -LocalPort 28445 -State Listen -ErrorAction SilentlyContinue; if ($e) { Stop-Process -Id ($e | Select-Object -First 1).OwningProcess -Force -ErrorAction SilentlyContinue; Write-Host 'RevoCoin explorer stopped.' } else { Write-Host 'RevoCoin explorer is not running.' }"
echo.
echo Re-enable the relay with scripts\free-relay-autostart.cmd.
pause
