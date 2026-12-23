# Run RevoCoin for $0

RevoCoin is free software under the MIT license. There is no account, subscription,
token sale, or operator fee. This guide is the zero-cost path to a stable public
relay, a live project site, and a launch. It requires no paid VPS, no purchased
domain, no paid listing, and no market-maker deposit.

A real market price is still not guaranteed. A price needs voluntary buyers and
sellers at a venue; this guide removes the hosting bill, not the need for demand.

## What $0 covers

| Item | $0 option | Honest limit |
| --- | --- | --- |
| Software | MIT-licensed release and source | Experimental, unaudited |
| Website | GitHub Pages | Static only; cannot run a node |
| Static site mirror | `src/static-site.js` on loopback + Funnel `:10000` | Static files, GET/HEAD only, no node API |
| Releases | GitHub Releases | Public repository |
| Relay host | A computer you already own, or Oracle Always Free | Must stay online |
| Public URL + TLS | Tailscale Funnel (`*.ts.net`) | Free plan, beta, bandwidth limits |
| Launch posts | GitHub, Bitcoin Talk, communities that allow it | Follow each community's rules |
| Listing applications | Free applications and due diligence | Many venues charge or reject |
| Market maker | Voluntary, disclosed third party only | No guaranteed price or volume |

If the machine would otherwise be off, you are paying for its electricity and
internet. That is the only unavoidable cost of this path.

## Option A — Tailscale Funnel on a machine you own (no card)

This is the recommended $0 route. Tailscale Funnel creates an outbound-only
WireGuard tunnel to a stable `https://<machine>.<tailnet>.ts.net` URL with a real
TLS certificate. It hides your home IP, needs no router port forwarding, and works
on Windows, Linux, and macOS.

Tailscale Funnel is available on all Tailscale plans, including the free plan. It
is in beta and Tailscale applies non-configurable bandwidth limits, so it is a
good fit for a small relay and not for high-volume traffic.

### 1. Start a wallet-free relay

From the repository root on the machine that will host the relay:

```powershell
.\scripts\free-relay.ps1
```

Or run the node directly:

```powershell
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28446 --data data\free-relay\relay-chain.dat
```

The relay has no wallet, accepts validated signed transactions and finished
blocks, and binds to loopback. Do not put a wallet file in `data\free-relay`.
The launcher refuses to start if it finds one.

If you already have a C++ chain file, stop the writable node first and copy it to
`data\free-relay\relay-chain.dat`. The relay can also mirror another node:

```powershell
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28446 --peer http://127.0.0.1:28444 --data data\free-relay\relay-chain.dat
```

### 2. Install Tailscale and publish the port

Install Tailscale from <https://tailscale.com/download>, sign in with a free
account, and run:

```powershell
tailscale up
tailscale funnel --bg 28446
tailscale funnel status
```

`--bg` keeps the Funnel configured across reboots and sign-outs. Port forwarding
does not need an Administrator console; Tailscale may open a browser to approve
Funnel the first time. The status output shows the public URL:

```text
https://<machine>.<tailnet>.ts.net
```

Funnel listens on HTTPS port 443 and proxies to your local `127.0.0.1:28446`.
Keep the node bound to loopback. Do not add `--trust-proxy` for Funnel; the node
cannot reliably distinguish client IPs through the tunnel, so the per-IP limits
act as a global limit. The defaults are intentionally small.

Verify from a different network:

```powershell
curl.exe https://<machine>.<tailnet>.ts.net/status
curl.exe https://<machine>.<tailnet>.ts.net/health
curl.exe -i -X POST https://<machine>.<tailnet>.ts.net/transactions -H "content-type: application/json" -d "{}"
curl.exe -i -X POST https://<machine>.<tailnet>.ts.net/mine -H "content-type: application/json" -d "{}"
```

The relay's `POST /transactions` must validate the empty body and return `400`,
and `POST /mine` must stay local-only and return `403`. A valid signed
transaction gets `201` and waits in the mempool until a miner includes it.

### 3. Keep it running

The relay must be running whenever you want the URL to serve the chain. On
Windows, double-click `scripts/free-relay-autostart.cmd`. It registers two
per-user Scheduled Tasks with no Administrator prompt:

- **RevoCoin Relay Watchdog** starts at every sign-in and checks every minute;
  the watchdog checks the relay (28446), explorer (28445), and static site
  mirror (8081) every 30 seconds and restarts whichever has exited. It logs to
  `data/free-relay/relay-watchdog.log`, the relay's own output is kept in
  `data/free-relay/relay.log`, and the static site output in
  `data/free-relay/site.log` and `site-error.log`.
- **RevoCoin Relay Health** runs at sign-in and hourly. It checks the relay's
  `/status`, the explorer's index, and the static site's index on loopback,
  records free disk space, and keeps one local copy per day of
  `data/free-relay/relay-chain.dat` in `data/free-relay/backups/` (14 days
  retained). The log is `data/free-relay/relay-health.log`. It needs no wallet
  and makes no external requests.

`scripts/free-relay-stop.cmd` disables both tasks and stops the watchdog, relay,
explorer, and static site mirror, and `scripts/free-relay.cmd` runs the relay in
the foreground for debugging.

To do it by hand, run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1
```

It creates a logon trigger plus a one-minute repetition for the watchdog, with
`MultipleInstances=IgnoreNew` so the repeat only replaces a watchdog that is no
longer running, and adds the health task with a logon trigger and an hourly
repetition. Pass `-HealthOnly` to register just the health task without touching
a running watchdog. Remove both with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install-relay-task.ps1 -Uninstall
```

The health backup stays on the same PC; copy `data\free-relay\backups\`
somewhere else too if the chain matters to you.

Use `free-relay.ps1` instead of the watchdog if you want a single process with
no automatic restarts.

If you have an existing wallet chain file, stop the writable node and copy the
chain (not the wallet) into the relay data folder before starting the relay:

```powershell
Copy-Item "$env:APPDATA\RevoCoin\RevoCoin\revocoin-chain.dat" "data\free-relay\relay-chain.dat"
```

The relay validates the chain on load and serves it read-only to everyone.

If you prefer not to use Task Scheduler, the Startup folder also works without
UAC: create `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\RevoCoin
Relay.vbs` containing

```vbscript
Set shell = CreateObject("WScript.Shell")
shell.Run "powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File ""C:\path\to\RevoCoin\scripts\relay-watchdog.ps1""", 0, False
```

It starts the watchdog hidden at every sign-in. The watchdog keeps Tailscale
Funnel pointed at the relay, explorer, and static site ports and restarts any of
the three if it exits.

### 4. Publish a read-only explorer (optional, same $0)

The relay speaks JSON only. A human-readable explorer is a second node in
`--read-only` mode; every POST route returns 403, so it can be public safely.
The HTML explorer is the JavaScript node, not the C++ relay:

```powershell
node src/cli.js start --port 28445 --host 127.0.0.1 --read-only `
  --peer http://127.0.0.1:28446 --data data\explorer\explorer-node.json
tailscale funnel --bg --https=8443 28445
tailscale funnel status
```

The explorer syncs from the relay, so it never needs its own miner or wallet. It
appears at:

```text
https://<machine>.<tailnet>.ts.net:8443/
```

Funnel supports 443, 8443, and 10000 only; the first is already the relay. The
bundled `scripts\relay-watchdog.ps1` starts and supervises all three processes,
so a single Startup entry keeps the relay on 443, the explorer on 8443, and the
static site mirror on 10000. Verify that writes are closed before sharing:

```powershell
curl.exe -i -X POST https://<machine>.<tailnet>.ts.net:8443/blocks -d "{}"
```

That must return `403`. Never publish the writable node.

### 5. Mirror the static site over Funnel (optional, same $0)

The repository's `site/` folder is plain HTML, CSS, and JavaScript with an
empty `relay` in `site/config.js`. The zero-dependency server in
`src/static-site.js` mirrors it on loopback. It serves `GET` and `HEAD` only,
sends the site's strict CSP as an HTTP header, refuses path traversal, encoded
separators, and symlinks outside `site/`, and never lists directories:

```powershell
node src/static-site.js --host 127.0.0.1 --port 8081 --root site
tailscale funnel --bg --https=10000 8081
tailscale funnel status
```

The mirror then appears at:

```text
https://<machine>.<tailnet>.ts.net:10000/
```

Funnel's third allowed HTTPS port is 10000, so the relay, explorer, and static
mirror fit on one machine with no paid host. The mirror has no API and no
wallet. Leave `site/config.js`'s `relay` empty so the mirror stays fully static;
a one-off `?relay=https://<machine>.<tailnet>.ts.net` link against the GitHub
Pages site remains the way to show live numbers. The watchdog starts and
supervises the mirror automatically. Check that it is read-only:

```powershell
curl.exe -I https://<machine>.<tailnet>.ts.net:10000/
curl.exe -i -X POST https://<machine>.<tailnet>.ts.net:10000/ -d "x"
```

That must answer `200` for `HEAD` with a `content-security-policy` header, and
`405` for `POST`.

On Linux, use a user service and enable lingering so it starts without a login:

```ini
# ~/.config/systemd/user/revocoin-relay.service
[Unit]
Description=RevoCoin public relay
After=network-online.target

[Service]
WorkingDirectory=%h/RevoCoin
ExecStart=%h/RevoCoin/build/Release/revocoin start --public --host 127.0.0.1 --port 28446 --data %h/RevoCoin/data/free-relay/relay-chain.dat
Restart=always
RestartSec=5

[Install]
WantedBy=default.target
```

```bash
systemctl --user daemon-reload
systemctl --user enable --now revocoin-relay
loginctl enable-linger "$USER"
```

Do not run the relay as root. Keep the data file on disk; it only grows.

### 6. Share the URL honestly

Use a one-off live panel link:

```text
https://coolblox.github.io/RevoCoin/?relay=https://<machine>.<tailnet>.ts.net
```

The repository's `site/config.js` must keep an empty `relay` so the public site
never hard-codes a personal tunnel. Share the link in your launch post. Do not
call the relay a trusted service or an exchange.

## Option B — Oracle Cloud Always Free (card verification)

If no computer can stay online, Oracle Cloud's Always Free tier can host the relay
for $0 within its limits. Signup requires a credit card for identity verification;
you are not charged if you stay inside the free limits. Availability and limits
vary by region.

1. Create an Always Free compute instance (Ampere A1 or AMD micro).
2. Install the C++ build dependencies or the Node 22 runtime, clone the repo, and
   build or download the release.
3. Run the relay on `127.0.0.1:28446` with a dedicated data file and no wallet.
4. Install Tailscale on the instance and use Funnel as in Option A, or put Caddy
   in front with a free `sslip.io` or DuckDNS name. Funnel is simpler and needs no
   domain.

Do not open the node port directly. Do not store a wallet on the public host. If
you outgrow the free limits, a paid VPS is optional, not required to start.

## What not to use

- **Cloudflare quick tunnels** (`trycloudflare.com`): the URL changes on restart
  and the site check rejects it as an ephemeral host.
- **Home router port forwarding**: exposes your home IP and the writable node.
- **Free app hosts that sleep or have no persistent disk**: the chain resets and
  the relay is not a reliable seed.
- **Free ngrok**: the browser interstitial and limits make it a poor public API
  and explorer host.
- **Paid "guaranteed listing" brokers**: a listing is not a market.

## The $0 launch and listing path

1. Publish the GitHub release and the static site. Both are free.
2. Run the Funnel relay above and share the URL.
3. Post the announcement on GitHub and on communities that allow project posts.
   Bitcoin Talk's Announcements (Altcoins) board is the traditional venue; read
   each community's self-promotion rules first.
4. Recruit miners and node operators, not buyers. Publish honest weekly usage
   numbers.
5. Apply to data aggregators and small exchanges with transparent terms. Many
   will reject a project with no venue; that is normal. Do not pay a listing fee
   you cannot afford, and never pay for "volume support."
6. Use voluntary OTC trades with escrow and small merchant acceptance to create
   real usage. Label OTC trades as OTC, not as an exchange price.
7. Configure the wallet's market feed only after a real venue publishes real
   quotes or trades.

A paid listing, paid market maker, or paid volume campaign is not required to
start, and none of them creates demand by itself. The free path is slower and
more honest. See [`MARKET.md`](MARKET.md) and [`OUTREACH.md`](OUTREACH.md).

## $0 checklist

- [ ] Relay runs in public mode on loopback with no wallet, accepts validated
      transactions and blocks, rejects `/mine`, and rate limits both submission
      routes.
- [ ] Tailscale Funnel shows a `https://*.ts.net` URL and `/status` responds.
- [ ] The static site mirror answers on Funnel port 10000 (`HEAD` is 200, `POST` is 405).
- [ ] The relay restarts automatically after a reboot.
- [ ] `site/config.js` still has an empty `relay`.
- [ ] Launch post uses the Funnel URL and states the no-listing/no-price limits.
- [ ] No paid listing, volume, or market-making contract has been signed.
- [ ] Uptime and disk use are checked at least weekly (on Windows the hourly
      `RevoCoin Relay Health` task logs both to `data/free-relay/relay-health.log`
      and keeps daily local chain backups).
