# Register the RevoCoin relay watchdog as a per-user Scheduled Task.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1 -Uninstall
#
# No Administrator rights are required. The task starts at sign-in and repeats
# every minute; MultipleInstances=IgnoreNew means the repeat only replaces a
# watchdog that is no longer running. Stop everything with
# scripts\free-relay-stop.cmd, which also disables the task.

[CmdletBinding()]
param(
    [switch]$Uninstall,
    [ValidateRange(1, 60)][int]$IntervalMinutes = 1
)

$ErrorActionPreference = 'Stop'
$taskName = 'RevoCoin Relay Watchdog'
$watchdog = Join-Path $PSScriptRoot 'relay-watchdog.ps1'

if ($Uninstall) {
    $existing = Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
    if ($existing) {
        Stop-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
        Unregister-ScheduledTask -TaskName $taskName -Confirm:$false
        Write-Host "Removed scheduled task '$taskName'."
    } else {
        Write-Host "No scheduled task named '$taskName'."
    }
    exit 0
}

if (-not (Test-Path $watchdog)) {
    throw "Watchdog not found: $watchdog"
}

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
    -Description 'Keeps the RevoCoin public relay and read-only explorer running at sign-in. The repetition replaces a watchdog that was killed.' | Out-Null
Enable-ScheduledTask -TaskName $taskName | Out-Null
Start-ScheduledTask -TaskName $taskName

Write-Host "Registered '$taskName'."
Write-Host "It runs at sign-in and checks every $IntervalMinutes minute(s)."
Write-Host 'No Administrator rights and no router change are needed.'
Write-Host 'Stop it with scripts\free-relay-stop.cmd.'
