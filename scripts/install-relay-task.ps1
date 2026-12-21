# Register the RevoCoin relay watchdog and hourly health/backup check as
# per-user Scheduled Tasks.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1 -HealthOnly
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1 -Uninstall
#
# No Administrator rights are required. The watchdog task starts at sign-in and
# repeats every minute; MultipleInstances=IgnoreNew means the repeat only
# replaces a watchdog that is no longer running. The watchdog keeps the relay
# (443), read-only explorer (8443), and static site mirror (10000 -> 8081)
# alive. The health task samples the relay, explorer, static site mirror, and
# disk space hourly and keeps one local chain backup per day under
# data\free-relay\backups. -HealthOnly registers just the health task without
# touching a running watchdog. Stop everything with scripts\free-relay-stop.cmd,
# which also disables both tasks.

[CmdletBinding()]
param(
    [switch]$Uninstall,
    [switch]$HealthOnly,
    [ValidateRange(1, 60)][int]$IntervalMinutes = 1
)

$ErrorActionPreference = 'Stop'
$taskName = 'RevoCoin Relay Watchdog'
$healthTaskName = 'RevoCoin Relay Health'
$watchdog = Join-Path $PSScriptRoot 'relay-watchdog.ps1'
$health = Join-Path $PSScriptRoot 'relay-health.ps1'

if ($Uninstall) {
    foreach ($name in @($taskName, $healthTaskName)) {
        $existing = Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue
        if ($existing) {
            Stop-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue
            Unregister-ScheduledTask -TaskName $name -Confirm:$false
            Write-Host "Removed scheduled task '$name'."
        } else {
            Write-Host "No scheduled task named '$name'."
        }
    }
    exit 0
}

if (-not (Test-Path $watchdog)) {
    throw "Watchdog not found: $watchdog"
}
if (-not (Test-Path $health)) {
    throw "Health check not found: $health"
}

if (-not $HealthOnly) {
    $wasRunning = (Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue).State -eq 'Running'
    $action = New-ScheduledTaskAction -Execute 'powershell.exe' `
        -Argument ('-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "{0}"' -f $watchdog)
    $atLogon = New-ScheduledTaskTrigger -AtLogOn -User "$env:USERDOMAIN\$env:USERNAME"
    $repeat = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes($IntervalMinutes) `
        -RepetitionInterval (New-TimeSpan -Minutes $IntervalMinutes) `
        -RepetitionDuration (New-TimeSpan -Days 3650)
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -StartWhenAvailable -MultipleInstances IgnoreNew -ExecutionTimeLimit ([TimeSpan]::Zero)

    Register-ScheduledTask -TaskName $taskName -Action $action -Trigger @($atLogon, $repeat) `
        -Settings $settings -Force `
        -Description 'Keeps the RevoCoin public relay, read-only explorer, and static site mirror (ports 28446, 28445, 8081) running at sign-in. The repetition replaces a watchdog that was killed.' | Out-Null
    Enable-ScheduledTask -TaskName $taskName | Out-Null
    if (-not $wasRunning -and (Get-ScheduledTask -TaskName $taskName).State -ne 'Running') {
        Start-ScheduledTask -TaskName $taskName
    }
    Write-Host "Registered '$taskName'."
    Write-Host "It runs at sign-in and checks every $IntervalMinutes minute(s)."
}

$healthAction = New-ScheduledTaskAction -Execute 'powershell.exe' `
    -Argument ('-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "{0}"' -f $health)
$healthLogon = New-ScheduledTaskTrigger -AtLogOn -User "$env:USERDOMAIN\$env:USERNAME"
$healthRepeat = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(2) `
    -RepetitionInterval (New-TimeSpan -Hours 1) `
    -RepetitionDuration (New-TimeSpan -Days 3650)
$healthSettings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
    -StartWhenAvailable -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Minutes 5)

Register-ScheduledTask -TaskName $healthTaskName -Action $healthAction -Trigger @($healthLogon, $healthRepeat) `
    -Settings $healthSettings -Force `
    -Description 'Logs RevoCoin relay, explorer, and static site mirror health, disk free space, and keeps a daily local copy of the relay chain file.' | Out-Null
Enable-ScheduledTask -TaskName $healthTaskName | Out-Null
if ((Get-ScheduledTask -TaskName $healthTaskName).State -ne 'Running') {
    Start-ScheduledTask -TaskName $healthTaskName
}
Write-Host "Registered '$healthTaskName'."
Write-Host 'It runs at sign-in and hourly; the log is data\free-relay\relay-health.log.'

Write-Host 'No Administrator rights and no router change are needed.'
Write-Host 'Stop everything with scripts\free-relay-stop.cmd.'
