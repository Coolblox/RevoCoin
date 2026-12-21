# Mining RVC and running a public relay

RevoCoin has two public-facing modes:

| Mode | GET explorer/API | `POST /blocks` | `POST /mine` | `POST /transactions` |
| --- | --- | --- | --- | --- |
| Writable (default, local) | yes | yes | yes | yes |
| Read-only explorer | yes | no | no | no |
| Public block relay | yes | yes | no | no |

A **public block relay** is the safe way to give other people a stable seed and a
place to submit mined blocks. It does not hold a wallet, does not mine for other
people, and does not accept unsigned transactions or private keys. Miners fetch
the chain, validate it themselves, mine locally, and submit only the finished
block.

Read-only mode is stricter and is still the right choice when you only want an
explorer. Public mode exists because a chain where nobody can submit a block is
not a network. The live project runs both: a public relay on 443 and a separate
read-only explorer on 8443, synced from that relay.

The HTML explorer is the **JavaScript** node. The C++ binary serves the JSON API
routes listed above; it does not render pages.

> RVC is experimental currency software, not an investment or a production
> payment network. There is no exchange listing or reliable market price today.
> The proof-of-work target is intentionally easy.

## Why a relay protects your home IP

Do not forward a port from your router to the node, and do not expose a writable
node. Run the public relay on `127.0.0.1` and publish it through an **outbound**
Cloudflare Tunnel, Tailscale Funnel, or a VPS reverse proxy. The tunnel/proxy
terminates TLS and keeps your home IP out of the chain's public surface.

A Cloudflare quick tunnel is enough for a temporary test:

```powershell
# Terminal 1: public relay on loopback only.
node src/cli.js start --public --host 127.0.0.1 --port 28446 --data data/public-relay.json

# Terminal 2: outbound tunnel.
cloudflared tunnel --url http://127.0.0.1:28446
```

Cloudflare prints a `https://<random>.trycloudflare.com` URL. It changes each run.
Use a named tunnel and a domain for a stable address, or use **Tailscale Funnel**
for a stable free `https://<machine>.<tailnet>.ts.net` URL with no domain purchase.
Keep the relay bound to `127.0.0.1`; the tunnel is the only public listener.

```powershell
# $0 path on a machine you own; see docs/FREE.md.
.\scripts\free-relay.cmd
# In another terminal, after `tailscale up`:
tailscale funnel --bg 28446
tailscale funnel status
```

Funnel only works over HTTPS and applies bandwidth limits; it is in beta. Do not
add `--trust-proxy` for Funnel; use it only behind Cloudflare or a reverse proxy
that overwrites incoming forwarding headers.

A public or read-only relay sends `Access-Control-Allow-Origin: *` on `GET`
responses, so the static project site can read `/status` from another origin.
`POST` responses do not carry the header. The site does not submit blocks; miners
use the command below.

When the relay is behind a trusted tunnel or reverse proxy, add `--trust-proxy`
so per-IP limits use `CF-Connecting-IP` or the first `X-Forwarded-For` entry:

```powershell
node src/cli.js start --public --trust-proxy --host 127.0.0.1 --port 28446 --data data/public-relay.json
```

Only enable `--trust-proxy` when the origin cannot be reached directly. Otherwise
a client can spoof the header and choose its own rate-limit bucket.

## Run the relay

JavaScript:

```powershell
node src/cli.js start --public --host 127.0.0.1 --port 28446 --data data/public-relay.json
```

C++:

```powershell
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28447 --data data/public-relay.dat
```

Equivalent environment variables work for containers and service managers:

```text
REVOCOIN_PUBLIC=1
REVOCOIN_TRUST_PROXY=1
REVOCOIN_RATE_LIMIT=240
REVOCOIN_BLOCK_RATE_LIMIT=30
```

`REVOCOIN_READ_ONLY=1` and `REVOCOIN_PUBLIC=1` are mutually exclusive. If both are
set, startup fails rather than silently choosing one.

The relay starts at genesis when its data file does not exist. To seed it from an
existing chain, stop the writable node or copy its data file, then start the
relay on the copy. The relay can also pull from another node with `--peer`, so a
small VPS relay can follow a home node without exposing the home node.

To advertise a stable relay from the project website, set `relay` in
`site/config.js` to its public HTTPS origin. Leave it empty while no stable relay
exists; a temporary quick-tunnel URL should not be committed.

## Mine from anywhere

The standalone JavaScript miner is the recommended client. It fetches the
relay's chain, replays and validates it locally, performs proof-of-work on your
machine, and submits the finished block:

```powershell
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --blocks 1
```

Mine several blocks with a pause between them:

```powershell
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --blocks 10 --interval 30
```

Mine continuously until interrupted:

```powershell
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --blocks 0
```

If another miner finds a block first, the relay rejects the stale block. The
miner automatically fetches the new tip and tries again, up to three times per
block. A `429` response is retried after the relay's `Retry-After` delay.

The C++ build includes the same remote-mining command over plain HTTP:

```powershell
.\build\Release\revocoin.exe mine --node http://127.0.0.1:28446 --address YOUR_RVC_ADDRESS --blocks 1
```

Add `--data data/local.dat` to carry a local C++ mempool onto the relay's tip.
The default C++ build does not link TLS, so use the JavaScript miner for an
`https://` relay, or point the C++ miner at a local `http://` relay. C++ peer sync
has the same HTTPS limitation.

### Where do the coins go?

The miner receives the coinbase reward at `--address`. The relay never sees a
private key. Create and back up the wallet separately:

```powershell
node src/cli.js wallet create --wallet data/miner.json --passphrase "a long unique passphrase"
node src/cli.js wallet info --wallet data/miner.json --passphrase "a long unique passphrase"
```

Coinbase rewards mature after 100 blocks. A miner that finds one block cannot
spend the reward until 100 more blocks have been added.

## Sending a transaction on a public-relay network

Public mode deliberately refuses `POST /transactions`, so the relay's mempool
cannot be filled by anonymous spam. To send a payment, keep a local writable
chain and let the remote miner carry its pending transactions into the block it
submits:

```powershell
# Create the transaction in a local chain file.
node src/cli.js send --wallet data/miner.json --to RECIPIENT --amount 1 --data data/local.json

# Mine on the public relay's tip, include the local pending payment, submit the
# finished block, and save the updated local chain.
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --data data/local.json
```

The miner fetches and validates the relay's chain, loads the local chain file,
adds only pending local transactions that are still valid on the relay's tip,
mines a full block, submits it, and saves the resulting chain back to the local
file. The public host never receives a private key or an unsigned transaction
endpoint.

A local writable node with `--peer https://your-relay.example.com` can also follow
the public tip. Its own `POST /mine` endpoint mines locally and broadcasts the
finished block to the relay through `POST /blocks`.

This is intentionally less convenient than a custodial web wallet. The public
host has no keys to steal and no wallet RPC to abuse.

## Rate limits and abuse controls

Public mode enables two in-memory token buckets per client IP:

- `--rate-limit N` (default `240` requests/minute) covers all requests.
- `--block-rate-limit N` (default `30` block submissions/minute) covers `POST`.

Set either to `0` to disable that limiter. Rate-limit state is per process and is
lost on restart; it is an abuse brake, not a distributed denial-of-service
defense. Put Cloudflare, a VPS firewall, or another proxy in front of a serious
deployment.

The relay also bounds request bodies at 8 MB, sets request and keep-alive
timeouts, sends security headers, and treats a repeated known block as success
instead of an error. `POST /mine` and `POST /transactions` return `403`; unknown POST routes on
the JavaScript relay also return `403`.

`POST /blocks` only accepts the next block on the active tip. Every chain
decision carries a `RevoCoin-Active-Chain` response header: `true` on `201
Created` (accepted as the new tip) and on `200 OK` (an already-known active
block, including an earlier block that has since been extended), and `false` on
`409 Conflict` (a stale block, a side-branch block, or a known non-active
block). Conflicting blocks are not stored as side branches. The header is a
snapshot taken while the relay holds its chain lock; a later reorganization or
peer chain import can still change the active chain, so on `409` fetch
`GET /blocks?from=N&limit=M` (or `GET /chain`) and rebuild on the new tip.

## Operating checklist

- [ ] Run the relay as an unprivileged user on a host with no wallet files.
- [ ] Bind to `127.0.0.1` and publish it through an outbound tunnel or VPS proxy.
- [ ] Terminate TLS at the tunnel/proxy and keep the origin port closed.
- [ ] Add `--trust-proxy` only when the proxy is the sole path to the origin.
- [ ] Keep the chain data file on persistent storage and back it up if it matters.
- [ ] Monitor disk space and `/health`; the chain only grows.
- [ ] State clearly that RVC has no exchange listing or reliable market price today.
- [ ] Keep a separate writable node for wallet and transaction work.

## Limits

- No mining pool, payout accounting, or share protocol. Each miner mines a full
  block and keeps its own coinbase reward.
- No automatic peer discovery. Miners need the relay URL; relays need explicit
  `--peer` URLs if they follow another node.
- No SPV or header-only sync. The miner downloads and validates the full chain.
- No authentication or accounts. The relay is a public read service plus a
  block-submission endpoint.
- No formal audit, fuzzing, or production hardening. Treat this as an
  experimental network, not a place to custody value you cannot afford to lose.
