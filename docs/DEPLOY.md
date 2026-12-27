# Deploying the RevoCoin explorer and public relay

The explorer is served by the JavaScript node (`src/server.js`) or the C++ node
(`cpp/src/p2p.cpp`). By default both bind to `127.0.0.1` and allow local mining
and transaction submission. Public deployments should use one of two policies:

| Policy | Use it for | Mutation endpoints |
| --- | --- | --- |
| Read-only | A pure explorer or demo | All `POST` routes return `403` |
| Public relay | Letting other people send transactions and mine | Validated `POST /transactions` and `POST /blocks`; `POST /mine` returns `403` |
| Writable | Local wallet and mining | All routes are open; never expose it |

Read-only mode is the safest choice when nobody needs to submit transactions or
blocks. Public relay mode is the safe way to run a real seed node: it holds no
wallet, does not mine for other people, rejects `POST /mine`, and validates
`POST /transactions` and `POST /blocks` with separate per-client rate limits.

## Static website (GitHub Pages)

The stable project front door is a static site in `site/`, deployed by
`.github/workflows/pages.yml` to:

```text
https://coolblox.github.io/RevoCoin/
```

It is not a node. GitHub Pages cannot run the chain, hold a wallet, or accept a
block. The site is deliberately static and loads no third-party resources.

To show live network data, set `relay` in `site/config.js` to a public relay, or
append `?relay=https://relay.example.com` to the page URL for a one-off demo. The
page calls only `GET /status`. With no relay configured it says so instead of
showing an error. The committed config ships with an empty relay; do not commit a
temporary tunnel URL. Use a named tunnel (such as Tailscale Funnel) or a stable
VPS relay for a permanent link.

## $0 relay with Tailscale Funnel

You do not need a VPS or a purchased domain to start. Tailscale Funnel publishes a
loopback relay at a stable `https://<machine>.<tailnet>.ts.net` URL with TLS and
an outbound-only connection. It is free on all Tailscale plans, currently in beta,
and subject to bandwidth limits. The host machine must stay online.

```powershell
# Terminal 1: wallet-free public relay on loopback.
.\scripts\free-relay.cmd

# Terminal 2: publish it. No router port or Administrator console needed for
# port forwarding; approve Funnel in the browser the first time.
tailscale funnel --bg 28446
tailscale funnel status
```

Do not add `--trust-proxy` when using Funnel: the node cannot reliably
distinguish client IPs through the tunnel, so the per-IP buckets act as a global
limit. The free relay launcher refuses to run in a directory that contains a
wallet. Full setup, Windows Task Scheduler, Linux systemd, and alternatives are
in [`FREE.md`](FREE.md).

## Read-only explorer

```powershell
node src/cli.js start --host 0.0.0.0 --port 8080 --read-only --data data/public.json
```

`--read-only` returns `403` for `POST /mine`, `POST /transactions`, and
`POST /blocks`. All HTML pages and JSON reads continue to work. `/health`
returns a small readiness document for load balancers.

Equivalent environment variables (used by the default Docker image):

```text
HOST=0.0.0.0
PORT=8080
REVOCOIN_READ_ONLY=1
REVOCOIN_DATA=/data/revocoin-node.json
```

C++ equivalent:

```powershell
.\build\Release\revocoin.exe start --host 0.0.0.0 --port 28447 --read-only --data data/public.dat
```

## Public relay

Run the relay on loopback and publish it through an outbound tunnel or a VPS
reverse proxy. Do not forward a router port to your home machine.

```powershell
node src/cli.js start --public --host 127.0.0.1 --port 28446 --data data/public-relay.json
```

`--public` allows `GET` routes, validates signed transactions at
`POST /transactions`, validates finished blocks at `POST /blocks`, rejects
`POST /mine`, and applies per-client-IP token buckets. The defaults are 240
requests/minute, 30 block submissions/minute, and 60 transaction
submissions/minute:

```text
REVOCOIN_PUBLIC=1
REVOCOIN_RATE_LIMIT=240
REVOCOIN_BLOCK_RATE_LIMIT=30
REVOCOIN_TX_RATE_LIMIT=60
REVOCOIN_MIN_FEE_RATE=0
```

Set any limit to `0` to disable it. When a trusted proxy is the only path to
the origin, add `--trust-proxy` (or `REVOCOIN_TRUST_PROXY=1`) so limits use
`CF-Connecting-IP` or the first `X-Forwarded-For` entry. Never enable it on an
origin that clients can reach directly; they could spoof the header. Do not
enable it for Tailscale Funnel, which is not a Cloudflare proxy.

A valid `POST /transactions` returns `201` with `txId` and `txIdDisplay`, adds
the transaction to the mempool, and broadcasts it to peers. Invalid or duplicate
transactions, and transactions rejected by the node's optional minimum fee rate
or replacement/eviction policy, return `400`. Exceeding the transaction limit
returns `429` with `Retry-After`. `POST /mine` returns `403`: mining stays
local, and a miner still submits only the finished block.

Set an optional minimum fee rate with `--min-fee-rate N` or
`REVOCOIN_MIN_FEE_RATE=N` (integer `0` to `2100000000000000` atoms per
serialized byte; default `0`). Conflicting transactions can replace pending
transactions and their descendants, and a full mempool evicts the lowest-fee-rate
childless leaves, under the rules in [mempool admission
policy](MINING.md#mempool-admission-policy). Saved mempool entries bypass
admission policy on load and after a chain reorganization, so a stricter policy
never prevents startup. There is no fee market or inclusion guarantee.

Read-only and public nodes send `Access-Control-Allow-Origin: *` on `GET`
responses. That lets a static explorer on another origin read `/status`,
`/chain`, and the rest of the read API. The header is not sent on `POST`
responses, so a browser cannot read mutation results cross-origin. CORS is an
access-control convenience, not authentication.

`/health` and `/status` send `Cache-Control: no-store` so the website's live
panel and readiness checks see current data.

C++ equivalent:

```powershell
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28447 --trust-proxy --data data/public-relay.dat
```

A public relay starts at genesis when its data file is missing. To seed it from a
chain you already mined, stop the writable node or copy its data file, then point
the relay at the copy. A relay can also follow another node with `--peer URL`, so
a small VPS can mirror a home chain without exposing the home machine.

See [`MINING.md`](MINING.md) for the miner commands, transaction workflow, and
rate-limit behavior.

## What data will the explorer show?

The node starts at genesis if the data file does not exist. For a public demo,
create a small chain file first:

```powershell
node src/cli.js demo --out data/public-demo.json
```

That file contains 102 blocks and one confirmed payment. The demo wallets are
generated in memory and thrown away, so the mined coins are unspendable. This is
a labeled demo chain, not a premine or a token distribution.

To show a real chain you already mined, stop the writable node or copy its data
file, then point the public process at the copy:

```powershell
Copy-Item data/revocoin-node.json data/public.json
node src/cli.js start --host 0.0.0.0 --port 8080 --read-only --data data/public.json
```

## Docker

```powershell
docker build -t revocoin-explorer .
docker run --rm -p 8080:8080 -v revocoin-data:/data revocoin-explorer
```

Then open `http://127.0.0.1:8080/`.

The image defaults to read-only mode, binds `0.0.0.0`, and stores chain data in
the `/data` volume. A volume without a chain file starts at genesis.

To run a public relay instead, override the image's read-only default:

```powershell
docker run --rm -p 8080:8080 `
  -e REVOCOIN_READ_ONLY=0 `
  -e REVOCOIN_PUBLIC=1 `
  -e REVOCOIN_TRUST_PROXY=1 `
  -e REVOCOIN_DATA=/data/revocoin-node.json `
  -v revocoin-data:/data `
  revocoin-explorer
```

The container has no wallet. `POST /mine` stays local-only (`403`), while
`POST /transactions` and `POST /blocks` are validated and rate limited. Put TLS
and any additional rate limiting in front of it; do not publish the container
port directly to the internet on a home connection.

## Render

The repository includes `render.yaml` for a read-only explorer:

1. Push the repository to GitHub.
2. In Render, choose **New → Blueprint** and select the repository.
3. Render builds the `Dockerfile` and sets `REVOCOIN_READ_ONLY=1`.
4. Open the generated `https://<name>.onrender.com` URL.

Render's free plan has no persistent disk, so the chain resets on deploy or
restart. That is acceptable for a demo explorer but not for a persistent public
relay. Add a paid disk and set `REVOCOIN_DATA` to a path on that disk when you
need persistence.

## Any Docker host or VPS

The container is self-contained. Put a TLS reverse proxy in front of it. A
minimal Caddy configuration:

```text
explorer.example.com {
    reverse_proxy 127.0.0.1:8080
}
```

Caddy obtains and renews the certificate automatically. Run the node on loopback
(or bind the container only to loopback), open only ports 80/443 on the VPS, and
set `REVOCOIN_TRUST_PROXY=1` when Caddy is the only path to the node.

Do not expose the Node or C++ process directly to the internet without TLS and
rate limiting. Public mode helps with mutation safety, but it is not a complete
denial-of-service defense.

## Cloudflare Tunnel from your own machine

A tunnel is outbound-only: it hides your home IP and needs no router port
forwarding. This is the recommended home setup.

```powershell
# Read-only explorer on loopback.
Copy-Item data/revocoin-node.json data/public.json
node src/cli.js start --port 28446 --read-only --data data/public.json

# Or a public relay on loopback.
node src/cli.js start --public --trust-proxy --port 28447 --data data/public-relay.json

# In another terminal, with cloudflared installed.  Point the tunnel at the
# process you started: 28446 for read-only, 28447 for a public relay.
cloudflared tunnel --url http://127.0.0.1:28446
```

Cloudflare prints a `https://<random>.trycloudflare.com` URL. The URL changes
each run and the PC must stay awake. Use a named tunnel and your own domain for
a stable address. Keep the node bound to `127.0.0.1`, not `0.0.0.0`, when the
tunnel is the only public path.

A quick-tunnel URL is for testing only. Do not put it in the repository homepage
or `site/config.js`; both should point at a stable address. The GitHub Pages site
is the permanent front door even while no public relay is advertised.

Do **not** tunnel the writable node: its `POST /mine`, `/transactions`, and
`/blocks` endpoints are unauthenticated.

## Security checklist

- [ ] The node is bound to `127.0.0.1` behind the tunnel/proxy, or firewalled.
- [ ] TLS terminates at a reverse proxy or tunnel.
- [ ] `REVOCOIN_READ_ONLY=1` or `REVOCOIN_PUBLIC=1` is set.
- [ ] If public, `POST /mine` returns `403` while `POST /transactions` and
      `POST /blocks` are validated and rate limited; a read-only explorer rejects
      every `POST`.
- [ ] `REVOCOIN_TRUST_PROXY=1` is set only when the origin is unreachable directly.
- [ ] Rate limits are enabled and the proxy has its own abuse controls.
- [ ] Wallet files and private keys are never copied into the image or repo.
- [ ] The public host has no wallet and no wallet RPC.
- [ ] The data file is a copy or a public relay file, not your only wallet backup.
- [ ] The deployment states that RVC has no exchange listing or reliable market price today.
- [ ] `/health` is used for readiness checks.
- [ ] CORS is GET-only; `POST` responses do not carry `Access-Control-Allow-Origin`.
- [ ] The static site contains no temporary tunnel URL or wallet data.
