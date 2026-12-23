# Start a wallet-free RevoCoin public relay and optionally publish it with
# Tailscale Funnel. This is the zero-cost path: no VPS, domain, or card.
#
#   .\scripts\free-relay.ps1
#   .\scripts\free-relay.ps1 -Funnel
#   .\scripts\free-relay.ps1 -Funnel -NoStart
#   .\scripts\free-relay.ps1 -Peer http://127.0.0.1:28444
#
# The relay validates signed transactions and finished blocks with per-client
# rate limits; /mine stays local-only. It holds no wallet and must stay on
# loopback. See docs/FREE.md.

[CmdletBinding()]
param(
    [int]$Port = 28446,
    [string]$DataDir,
    [string]$Exe,
    [string]$Peer,
    [switch]$Funnel,
    [switch]$NoStart
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $DataDir) { $DataDir = Join-Path $root 'data\free-relay' }
if (-not $Exe) { $Exe = Join-Path $root 'build\Release\revocoin.exe' }

if (-not (Test-Path $Exe)) {
    throw "Relay executable not found: $Exe`nBuild it with: cmake -S . -B build -A x64; cmake --build build --config Release"
}

New-Item -ItemType Directory -Force -Path $DataDir | Out-Null

foreach ($name in 'wallet.dat', 'hd-wallet.dat', 'addressbook.json') {
    if (Test-Path (Join-Path $DataDir $name)) {
        throw "Refusing to run a public relay in a wallet profile ($DataDir contains $name). Use a dedicated data directory."
    }
}

$chain = Join-Path $DataDir 'relay-chain.dat'

try {
    $inUse = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction Stop
} catch {
    $inUse = $null
}
if ($inUse) {
    throw "Port $Port is already in use. Stop the other process or pass -Port <port>."
}

if ($Peer -and $Peer -notmatch '^https?://') {
    throw "Peer must start with http:// or https://"
}

function Find-Tailscale {
    $command = Get-Command tailscale.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $candidates = @(
        (Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe'),
        (Join-Path ${env:ProgramFiles(x86)} 'Tailscale\tailscale.exe')
    )
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) { return $candidate }
    }
    return $null
}

Write-Host ''
Write-Host 'RevoCoin free public relay' -ForegroundColor Cyan
Write-Host "  data:  $chain"
Write-Host "  local: http://127.0.0.1:$Port"
if ($Peer) { Write-Host "  peer:  $Peer" }
Write-Host '  mode:  public relay (no wallet, no /mine; validated /transactions and /blocks rate limited per client)'
Write-Host ''

$funnelConfigured = $false
if ($Funnel) {
    $tailscale = Find-Tailscale
    if (-not $tailscale) {
        throw 'Tailscale CLI not found. Install it from https://tailscale.com/download, or run without -Funnel.'
    }
    Write-Host 'Publishing with Tailscale Funnel...' -ForegroundColor Yellow
    & $tailscale funnel --bg $Port
    if ($LASTEXITCODE -ne 0) {
        throw 'tailscale funnel failed. Run "tailscale up" first, then approve Funnel in the browser.'
    }
    $funnelConfigured = $true
    & $tailscale funnel status
    Write-Host ''
    Write-Host 'Copy the https://*.ts.net URL from the status above.' -ForegroundColor Green
    Write-Host 'Check it from another network with:'
    Write-Host "  curl.exe https://<machine>.<tailnet>.ts.net/status"
    Write-Host ''
} else {
    Write-Host 'To publish this relay for $0 with Tailscale Funnel:'
    Write-Host "  tailscale funnel --bg $Port"
    Write-Host '  tailscale funnel status'
    Write-Host 'See docs/FREE.md. Do not forward a router port.'
    Write-Host ''
}

if ($NoStart) {
    if ($funnelConfigured) {
        Write-Host 'Funnel configured. Relay start skipped (-NoStart).'
    } else {
        Write-Host 'Relay start skipped (-NoStart).'
    }
    exit 0
}

Write-Host 'Starting relay. Press Ctrl+C to stop.' -ForegroundColor Cyan
Write-Host ''

$arguments = @(
    'start',
    '--public',
    '--host', '127.0.0.1',
    '--port', "$Port",
    '--data', $chain
)
if ($Peer) {
    $arguments += @('--peer', $Peer)
}

# A hidden relay has nowhere to print, so keep its output next to the chain
# file. If the process ever exits on its own, the reason survives in relay.log.
$relayLog = Join-Path $DataDir 'relay.log'
"{0:o}  starting relay on {1} (pid will follow)" -f (Get-Date), $Port |
    Tee-Object -FilePath $relayLog -Append
& $Exe @arguments 2>&1 | Tee-Object -FilePath $relayLog -Append
$code = $LASTEXITCODE
"{0:o}  relay exited with code {1}" -f (Get-Date), $code |
    Tee-Object -FilePath $relayLog -Append
exit $code
