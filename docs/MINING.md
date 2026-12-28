# Mining RVC and running a public relay

RevoCoin has two public-facing modes:

| Mode | GET explorer/API | `POST /transactions` | `POST /blocks` | `POST /mine` |
| --- | --- | --- | --- | --- |
| Writable (default, local) | yes | yes | yes | yes |
| Read-only explorer | yes | no | no | no |
| Public relay | yes | validated | validated | no |

A **public relay** is the safe way to give other people a stable seed, a place
to send signed transactions, and a place to submit mined blocks. It does not
hold a wallet, does not mine for other people, and never accepts private keys or
unsigned transactions. Wallets validate the chain they download; miners fetch
the chain, validate it themselves, mine locally, and submit only the finished
block. Both submission routes are validated and rate limited per client.

Read-only mode is stricter and is still the right choice when you only want an
explorer. Public mode exists because a chain where nobody can submit a block or
a transaction is not a network. The live project runs both: a public relay on
443 and a separate read-only explorer on 8443, synced from that relay.

The HTML explorer is the **JavaScript** node. The C++ binary serves the JSON API
routes listed above; it does not render pages.

> RVC is experimental currency software, not an investment or a production
> payment network. There is no exchange listing or reliable market price today.
> The proof-of-work target is intentionally easy compared with Bitcoin.
> Retargeting has raised live difficulty, so one PC can be slow; see
> [Current difficulty and expected time](#current-difficulty-and-expected-time).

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
REVOCOIN_TX_RATE_LIMIT=60
REVOCOIN_MIN_FEE_RATE=0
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
machine, and submits the finished block. Check [Current difficulty and expected
time](#current-difficulty-and-expected-time) before planning a run: proof-of-work
is easy compared with Bitcoin, but one PC is slow at the live target.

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

### Current difficulty and expected time

The proof-of-work target is intentionally easy compared with Bitcoin, but the
live chain is not easy for one PC. The initial target is `0x1f00ffff` (about
2^16 expected hashes per block). The target retargets every 2,016 blocks with a
4x maximum adjustment. Because every completed 2,016-block epoch since block
2,016 has produced blocks faster than the 600-second target, each of the 16
retargets from block 4,032 through block 34,272 hit the 4x clamp and raised
difficulty. Block 34,272 has compact bits `0x1b00ffff` (`453050367`), about 2^48
expected hashes per block: 2^32 times more work than the launch target.

At that target, a single machine is slow:

| Miner | Approximate rate | Expected time for one block at 2^48 hashes |
| --- | --- | --- |
| JavaScript (`node src/cli.js mine`) | about 150,000 H/s | decades |
| C++ CLI or Qt wallet, single-threaded | about 1.5–1.9 MH/s | years |

These are expected values, not guarantees: a lucky nonce can find a block early,
and the next retarget changes the work. The Qt wallet's Network page shows the
block number, hashes tried, hash rate, and a **Stop mining** button while it
works. The command-line miners also print live progress to stderr every 5
seconds by default (`Mining block 1 of 2: height ..., ... hashes tried, ...
kH/s`), and print when a block is accepted or an attempt fails. Pass
`--progress-interval SECONDS` to change the interval (fractions are allowed) or
`--progress-interval 0` to disable it; both CLIs use the same format.

Treat local mining as a way to test the software, not as income. Live blocks are
found intermittently by miners with more hashpower than a single PC has, so
pending transactions wait for whichever miner finds the next block. Check the
live target before planning a run: `GET /status` on the relay or explorer
includes `nextBits`, and the explorer shows the current height, supply, and
mempool.

### Where do the coins go?

The miner receives the coinbase reward at `--address`. The relay never sees a
private key. Create and back up the wallet separately:

```powershell
node src/cli.js wallet create --wallet data/miner.json --passphrase "a long unique passphrase"
node src/cli.js wallet info --wallet data/miner.json --passphrase "a long unique passphrase"
```

Once you have a local chain file (for example the `--data` file written by a
local `mine` or accepted remote block), list the wallet's confirmed coins with
`node src/cli.js wallet coins --wallet data/miner.json --passphrase "a long unique passphrase" --data data/miner-chain.json`.
`wallet coins` (alias `wallet utxos`) marks each coin `spendable`,
`pending-spent`, or `immature`; add `--json` for machine-readable output.
Coinbase rewards mature after 100 blocks. A miner that finds one block cannot
spend the reward until 100 more blocks have been added. At the current
difficulty those 100 blocks depend on other miners adding blocks; see [Current
difficulty and expected time](#current-difficulty-and-expected-time).

## Sending a transaction on a public-relay network

Public relays accept signed transactions at `POST /transactions`. A valid
transaction enters the relay's mempool, is broadcast to peers, and waits there
until a miner includes it in a block. The relay still refuses `POST /mine` and
never receives your private key or an unsigned transaction.

The Qt wallet's **Send** page has a **Node** selector. With a public relay
selected, the payment is broadcast only to that relay; the summary, confirmation
dialog, and status line show which node was used. The wallet accepts transactions
on writable nodes and public relays and marks read-only explorers as unable to
accept them. Selecting a node does not mine; the payment is confirmed when a
miner includes it. **Mine 1 block** on the Network page remains available if you
want to mine that block yourself, but at the current difficulty a single PC is
unlikely to find it quickly; a pending payment usually confirms when another
miner includes it. See [Current difficulty and expected
time](#current-difficulty-and-expected-time).

The CLI and a local writable node can also carry pending transactions into a
block:

```powershell
# Create the transaction in a local chain file.
node src/cli.js send --wallet data/miner.json --to RECIPIENT --amount 1 --data data/local.json

# Mine on the public relay's tip, include valid local pending payments, submit
# the finished block, and save the updated local chain.
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --data data/local.json
```

The miner fetches and validates the relay's chain, loads the local chain file,
adds pending local transactions that are still valid on the relay's tip, mines a
full block, submits it, and saves the resulting chain back to the local file. If
a local pending transaction is already invalid on the relay's chain (for
example, a conflicting spend was confirmed), the miner skips it and reports its
txid and reason instead of aborting; the local file changes only when the relay
accepts the block. The payment is confirmed only if this command actually finds
a block; at the current difficulty it normally waits for another miner to find
one.

A local writable node with `--peer https://your-relay.example.com` can also follow
the public tip. Its own `POST /mine` endpoint mines locally and broadcasts the
finished block to the relay through `POST /blocks`.

The public host still has no keys to steal and no wallet RPC to abuse, and
transactions wait for a miner just as they do on any node. There is no fee
market or inclusion guarantee, and relay rate limits apply per client.

## Mempool admission policy

Both nodes check each new transaction against a local admission policy before
adding it to the mempool. Saved mempool entries and transactions rechecked after
a chain reorganization bypass these checks, so a stricter policy never prevents
startup or drops a valid pending transaction during a reorganization.

- **Minimum fee rate:** `--min-fee-rate N` (or `REVOCOIN_MIN_FEE_RATE`) rejects a
  new transaction whose fee divided by its serialized size, rounded down, is
  below `N` atoms per byte. `N` is an integer from `0` to `2100000000000000`;
  the default is `0`, so zero-fee transactions remain accepted while there is
  room.
- **Replacement by fee:** a new transaction may spend an outpoint that a pending
  transaction already spends. It replaces that transaction and all of its
  descendants only when its total fee strictly exceeds the sum of their fees
  and its fee rate strictly exceeds every replaced transaction's fee rate. If
  either check fails, the new transaction is rejected and nothing is removed.
- **Fee-rate eviction:** the mempool limits remain 5,000 transactions and
  10,000,000 bytes. When a new transaction would exceed either limit, the node
  evicts the lowest-fee-rate transactions that have no children in the mempool
  (leaves), oldest first on a tie. Ancestors of the new transaction are never
  evicted. The new transaction's fee rate must strictly exceed every evicted
  leaf's fee rate; otherwise it is rejected and no evictions are applied. All
  removals are staged and committed only if every check passes.

The policy is enforced by both `POST /transactions` and peer transaction
submission; a rejected transaction gets `400` with the reason. There is still
no fee estimation service, fee market, or guarantee that a miner will include a
pending transaction. The default policy keeps the earlier behavior of accepting
zero-fee transactions while there is room, except that conflicting transactions
and full-mempool admission now follow the replacement and eviction rules above.

## Rate limits and abuse controls

Public mode enables three in-memory token buckets per client IP:

- `--rate-limit N` (default `240` requests/minute) covers all requests.
- `--block-rate-limit N` (default `30` block submissions/minute) covers
  `POST /blocks`.
- `--tx-rate-limit N` (default `60` transaction submissions/minute) covers
  `POST /transactions`.

Set any limiter to `0` to disable it. A rate-limited transaction or block gets
`429` with a `Retry-After` header. Rate-limit state is per process and is lost
on restart; it is an abuse brake, not a distributed denial-of-service defense.
Put Cloudflare, a VPS firewall, or another proxy in front of a serious
deployment.

The relay also bounds request bodies at 8 MB, sets request and keep-alive
timeouts, sends security headers, and treats a repeated known block as success
instead of an error. `POST /mine` returns `403`; unknown POST routes on the
JavaScript public relay also return `403`. Invalid or duplicate transactions on
`POST /transactions` return `400`; a valid transaction returns `201` with
`txId` and `txIdDisplay`, enters the mempool, and is broadcast to peers.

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
- Peer discovery is limited to explicit `--peer` and `--bootstrap` /
  `--bootstrap-file` seeds plus bounded address gossip (at most 8 learned peers,
  in memory only). Miners still need a relay URL; there are no DNS seeds or DHT.
- No SPV or header-only sync. The miner downloads and validates the full chain.
- No authentication or accounts. The relay is a public read service plus
  validated transaction and block submission with per-client rate limits.
- No formal audit, fuzzing, or production hardening. Treat this as an
  experimental network, not a place to custody value you cannot afford to lose.
