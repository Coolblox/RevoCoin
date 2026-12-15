# Keep the RevoCoin public relay running. This is the process the Windows
# Startup entry launches at sign-in: it checks the loopback port every 30
# seconds and restarts the relay through free-relay.ps1 if the node ever exits.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\relay-watchdog.ps1
#
# It holds no wallet, binds 127.0.0.1 only, and keeps Tailscale Funnel pointed
# at the relay port on each restart. Stop it with scripts\free-relay-stop.cmd.

[CmdletBinding()]
param(
    [int]$Port = 28446,
    [int]$IntervalSeconds = 30
)

$ErrorActionPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$relay = Join-Path $PSScriptRoot 'free-relay.ps1'
$logDir = Join-Path $root 'data\free-relay'
$log = Join-Path $logDir 'relay-watchdog.log'

New-Item -ItemType Directory -Force -Path $logDir | Out-Null

function Write-Log([string]$Message) {
    $line = "{0:o}  {1}" -f (Get-Date), $Message
    try {
        Add-Content -Path $log -Value $line
        $item = Get-Item $log
        if ($item.Length -gt 1MB) {
            $tail = Get-Content $log -Tail 200
            Set-Content -Path $log -Value $tail
        }
    } catch {
        # Logging must never stop the watchdog.
    }
}

# Only one watchdog at a time. A session-local mutex is reliable even when the
# launching shell's command line mentions this script.
$mutex = New-Object System.Threading.Mutex($false, 'Local\RevoCoinRelayWatchdog')
try {
    $acquired = $mutex.WaitOne(0)
} catch [System.Threading.AbandonedMutexException] {
    $acquired = $true
}
if (-not $acquired) {
    Write-Log 'watchdog already running in this session; exiting'
    exit 0
}

Write-Log "watchdog started (port $Port, interval ${IntervalSeconds}s)"

while ($true) {
    $listening = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue
    if (-not $listening) {
        Write-Log 'relay not listening; starting it'
        try {
            Start-Process -FilePath 'powershell.exe' `
                -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden',
                    '-File', "`"$relay`"", '-Funnel') `
                -WindowStyle Hidden
            Start-Sleep -Seconds 20
            $listening = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue
            if ($listening) {
                Write-Log "relay listening on $Port (pid $($listening[0].OwningProcess))"
            } else {
                Write-Log 'relay did not come up; will retry'
            }
        } catch {
            Write-Log "start failed: $($_.Exception.Message)"
        }
        Start-Sleep -Seconds $IntervalSeconds
    } else {
        Start-Sleep -Seconds $IntervalSeconds
    }
}
