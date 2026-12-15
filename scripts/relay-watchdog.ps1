# Keep the RevoCoin public relay and the read-only block explorer running.
# This is the process the Windows Startup entry launches at sign-in: it checks
# both loopback ports every 30 seconds and restarts whatever is missing.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\relay-watchdog.ps1
#
# The relay holds no wallet and binds 127.0.0.1:28446. The explorer is the
# JavaScript node in read-only mode on 127.0.0.1:28445; every POST route is
# disabled. Tailscale Funnel publishes 443 -> relay and 8443 -> explorer.
# Stop both with scripts\free-relay-stop.cmd.

[CmdletBinding()]
param(
    [int]$Port = 28446,
    [int]$ExplorerPort = 28445,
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

function Test-Port([int]$PortNumber) {
    return [bool](Get-NetTCPConnection -LocalPort $PortNumber -State Listen -ErrorAction SilentlyContinue)
}

function Ensure-Relay {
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
        Write-Log "relay start failed: $($_.Exception.Message)"
    }
}

function Ensure-Explorer {
    $node = (Get-Command node.exe -ErrorAction SilentlyContinue).Source
    if (-not $node) { $node = Join-Path $env:ProgramFiles 'nodejs\node.exe' }
    if (-not (Test-Path $node)) {
        Write-Log 'explorer: node.exe not found; skipping'
        return
    }
    $cli = Join-Path $root 'src\cli.js'
    if (-not (Test-Path $cli)) {
        Write-Log 'explorer: src/cli.js not found; skipping'
        return
    }
    $dataDir = Join-Path $root 'data\explorer'
    New-Item -ItemType Directory -Force -Path $dataDir | Out-Null
    $dataFile = Join-Path $dataDir 'explorer-node.json'

    Write-Log 'explorer not listening; starting it'
    $tailscale = Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe'
    if (Test-Path $tailscale) {
        & $tailscale funnel --bg --https=8443 $ExplorerPort 2>&1 | Out-Null
    }

    try {
        Start-Process -FilePath $node `
            -ArgumentList @("`"$cli`"", 'start', '--port', "$ExplorerPort", '--host', '127.0.0.1',
                '--read-only', '--peer', "http://127.0.0.1:$Port", '--data', "`"$dataFile`"") `
            -WorkingDirectory $root -WindowStyle Hidden
        Start-Sleep -Seconds 12
        $listening = Get-NetTCPConnection -LocalPort $ExplorerPort -State Listen -ErrorAction SilentlyContinue
        if ($listening) {
            Write-Log "explorer listening on $ExplorerPort (pid $($listening[0].OwningProcess))"
        } else {
            Write-Log 'explorer did not come up; will retry'
        }
    } catch {
        Write-Log "explorer start failed: $($_.Exception.Message)"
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

Write-Log "watchdog started (relay $Port, explorer $ExplorerPort, interval ${IntervalSeconds}s)"

while ($true) {
    if (-not (Test-Port $Port)) { Ensure-Relay }
    if (-not (Test-Port $ExplorerPort)) { Ensure-Explorer }
    Start-Sleep -Seconds $IntervalSeconds
}
