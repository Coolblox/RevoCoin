# Hourly health sample and daily local chain backup for the free public relay.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\relay-health.ps1
#
# One line is appended to data\free-relay\relay-health.log per run with the
# relay height/supply, explorer status, static site mirror status, free disk
# space, and backup state.
# The first run each day copies data\free-relay\relay-chain.dat to
# data\free-relay\backups\relay-chain-YYYYMMDD.dat and keeps the last 14 days.
#
# Everything is loopback-only and needs no Administrator rights. The script
# writes the sample and exits 0 even when a check fails; read the log for the
# result. The watchdog task is what restarts a stopped relay, explorer, or site.

[CmdletBinding()]
param(
    [int]$Port = 28446,
    [int]$ExplorerPort = 28445,
    [int]$SitePort = 8081,
    [int]$KeepDays = 14,
    [double]$MinFreeGb = 2.0
)

$ErrorActionPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$dataDir = Join-Path $root 'data\free-relay'
$log = Join-Path $dataDir 'relay-health.log'
$chain = Join-Path $dataDir 'relay-chain.dat'
$backupDir = Join-Path $dataDir 'backups'

New-Item -ItemType Directory -Force -Path $dataDir | Out-Null
New-Item -ItemType Directory -Force -Path $backupDir | Out-Null

function Write-Health([string]$Message) {
    $line = "{0:o}  {1}" -f (Get-Date), $Message
    try {
        Add-Content -Path $log -Value $line
        $item = Get-Item $log
        if ($item.Length -gt 1MB) {
            $tail = Get-Content $log -Tail 200
            Set-Content -Path $log -Value $tail
        }
    } catch {
        # Logging must never make the scheduled task fail.
    }
}

$relayOk = $false
$height = '?'
$supply = '?'
try {
    $status = Invoke-RestMethod -Uri "http://127.0.0.1:$Port/status" -TimeoutSec 10
    if ($null -ne $status.height) {
        $relayOk = $true
        $height = $status.height
        $supply = [decimal]$status.unspent / 100000000
    }
} catch { }

$explorerOk = $false
try {
    $page = Invoke-WebRequest -Uri "http://127.0.0.1:$ExplorerPort/" -UseBasicParsing -TimeoutSec 10
    if ($page.StatusCode -eq 200) { $explorerOk = $true }
} catch { }

$siteOk = $false
try {
    $sitePage = Invoke-WebRequest -Uri "http://127.0.0.1:$SitePort/" -UseBasicParsing -TimeoutSec 10
    if ($sitePage.StatusCode -eq 200 -and $sitePage.Content -match 'RevoCoin') { $siteOk = $true }
} catch { }

$diskFreeGb = $null
$diskOk = $false
try {
    $drive = (Get-Item $root).PSDrive
    $diskFreeGb = [math]::Round((Get-PSDrive -Name $drive.Name).Free / 1GB, 2)
    $diskOk = $diskFreeGb -ge $MinFreeGb
} catch { }

$backupState = 'missing-chain'
if (Test-Path $chain) {
    $stamp = Get-Date -Format 'yyyyMMdd'
    $dest = Join-Path $backupDir "relay-chain-$stamp.dat"
    try {
        if (Test-Path $dest) {
            $backupState = 'current'
        } else {
            Copy-Item -Path $chain -Destination $dest -Force
            # Retention is by backup date, not the chain file's last-write time.
            (Get-Item $dest).LastWriteTime = Get-Date
            $backupState = 'created'
        }
        if ((Get-Item $chain).Length -ne (Get-Item $dest).Length) {
            $backupState = 'size-mismatch'
        }
        $cutoff = (Get-Date).AddDays(-$KeepDays)
        Get-ChildItem -Path $backupDir -Filter 'relay-chain-*.dat' |
            Where-Object { $_.LastWriteTime -lt $cutoff } |
            Remove-Item -Force -ErrorAction SilentlyContinue
    } catch {
        $backupState = 'error'
    }
}

$relayText = if ($relayOk) { "up height=$height supply=$supply" } else { 'down' }
$explorerText = if ($explorerOk) { 'up' } else { 'down' }
$siteText = if ($siteOk) { 'up' } else { 'down' }
$diskFreeText = if ($null -ne $diskFreeGb) { "$diskFreeGb" } else { 'unknown' }
$diskState = 'unknown'
if ($null -ne $diskFreeGb) {
    if ($diskOk) { $diskState = 'ok' } else { $diskState = 'low' }
}
$state = 'ok'
if (-not ($relayOk -and $explorerOk -and $siteOk -and $diskOk)) { $state = 'degraded' }

Write-Health "health=$state relay=$relayText explorer=$explorerText site=$siteText disk_free_gb=$diskFreeText disk=$diskState backup=$backupState"
exit 0
