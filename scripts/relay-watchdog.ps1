# Keep the RevoCoin public relay, read-only block explorer, and static site
# mirror running. This is the process the Windows Startup entry launches at
# sign-in: it checks all three loopback ports every 30 seconds and restarts
# whatever is missing.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\relay-watchdog.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\relay-watchdog.ps1 -Peer https://relay.example
#
# The relay holds no wallet and binds 127.0.0.1:28446. The explorer is the
# JavaScript node in read-only mode on 127.0.0.1:28445; every POST route is
# disabled. The static site mirror serves site/ on 127.0.0.1:8081 (GET/HEAD
# only). Tailscale Funnel publishes 443 -> relay, 8443 -> explorer, and
# 10000 -> static site. Stop all three with scripts\free-relay-stop.cmd.

[CmdletBinding()]
param(
    [int]$Port = 28446,
    [int]$ExplorerPort = 28445,
    [int]$SitePort = 8081,
    [int]$IntervalSeconds = 30,
    [string]$Peer = ''
)

$ErrorActionPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$relay = Join-Path $PSScriptRoot 'free-relay.ps1'
$logDir = Join-Path $root 'data\free-relay'
$log = Join-Path $logDir 'relay-watchdog.log'

New-Item -ItemType Directory -Force -Path $logDir | Out-Null

function Find-Node {
    $node = (Get-Command node.exe -ErrorAction SilentlyContinue).Source
    if (-not $node) { $node = Join-Path $env:ProgramFiles 'nodejs\node.exe' }
    if (Test-Path $node) { return $node }
    return $null
}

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

function Wait-Port([int]$PortNumber, [int]$TimeoutSeconds) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ($true) {
        $listening = Get-NetTCPConnection -LocalPort $PortNumber -State Listen -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($listening) { return $listening }
        if ((Get-Date) -ge $deadline) { return $null }
        Start-Sleep -Milliseconds 500
    }
}

function Ensure-Relay {
    Write-Log 'relay not listening; starting it'
    try {
        $relayArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden',
            '-File', "`"$relay`"", '-Funnel')
        if ($Peer) { $relayArgs += @('-Peer', $Peer) }
        Start-Process -FilePath 'powershell.exe' `
            -ArgumentList $relayArgs `
            -WindowStyle Hidden
        # Loading the chain now takes longer than the old fixed 20s sleep, so
        # poll for the listener instead of launching a second relay next loop.
        $listening = Wait-Port $Port 90
        if ($listening) {
            Write-Log "relay listening on $Port (pid $($listening.OwningProcess))"
        } else {
            Write-Log 'relay did not come up within 90s; will retry'
        }
    } catch {
        Write-Log "relay start failed: $($_.Exception.Message)"
    }
}

function Ensure-Explorer {
    $node = Find-Node
    if (-not $node) {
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
        $listening = Wait-Port $ExplorerPort 45
        if ($listening) {
            Write-Log "explorer listening on $ExplorerPort (pid $($listening.OwningProcess))"
        } else {
            Write-Log 'explorer did not come up within 45s; will retry'
        }
    } catch {
        Write-Log "explorer start failed: $($_.Exception.Message)"
    }
}

function Ensure-Site {
    $node = Find-Node
    if (-not $node) {
        Write-Log 'site: node.exe not found; skipping'
        return
    }
    $server = Join-Path $root 'src\static-site.js'
    if (-not (Test-Path $server)) {
        Write-Log 'site: src/static-site.js not found; skipping'
        return
    }
    $siteDir = Join-Path $root 'site'
    if (-not (Test-Path $siteDir)) {
        Write-Log 'site: site/ folder not found; skipping'
        return
    }

    Write-Log 'static site not listening; starting it'
    $tailscale = Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe'
    if (Test-Path $tailscale) {
        & $tailscale funnel --bg --https=10000 $SitePort 2>&1 | Out-Null
    }

    $outLog = Join-Path $logDir 'site.log'
    $errLog = Join-Path $logDir 'site-error.log'
    try {
        Start-Process -FilePath $node `
            -ArgumentList @("`"$server`"", '--port', "$SitePort", '--host', '127.0.0.1',
                '--root', "`"$siteDir`"") `
            -WorkingDirectory $root -WindowStyle Hidden `
            -RedirectStandardOutput $outLog -RedirectStandardError $errLog
        $listening = Wait-Port $SitePort 15
        if ($listening) {
            Write-Log "static site listening on $SitePort (pid $($listening.OwningProcess))"
        } else {
            Write-Log 'static site did not come up within 15s; will retry'
        }
    } catch {
        Write-Log "static site start failed: $($_.Exception.Message)"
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

Write-Log "watchdog started (relay $Port, explorer $ExplorerPort, site $SitePort, interval ${IntervalSeconds}s)"

while ($true) {
    if (-not (Test-Port $Port)) { Ensure-Relay }
    if (-not (Test-Port $ExplorerPort)) { Ensure-Explorer }
    if (-not (Test-Port $SitePort)) { Ensure-Site }
    Start-Sleep -Seconds $IntervalSeconds
}
