# Run a node, not a VPS

RevoCoin has no company, foundation, premine, or founder allocation. Its weakest
point is not the code. It is that one home PC is currently the only public relay.
The fix is not a paid server. It is more independent nodes run by people who
already have a computer.

A node makes the currency harder to fake or silence. Every node keeps its own
copy of the chain, checks every block from genesis, and refuses a branch with
less cumulative proof-of-work. Your wallet validates what it downloads, so a
relay is a source, not an authority.

## What counts as a node

A RevoCoin node is one process with one chain file. It can:

- serve `/status`, `/chain`, `/mempool`, `/balance/:address` (`balance`,
  `spendable`, `pendingLocked`, `immature`), and `/utxos/:address` (each coin
  includes `pendingSpent`);
- validate and store blocks mined anywhere;
- apply an optional mempool admission policy: minimum fee rate, replacement by
  fee for conflicting transactions and their descendants, and fee-rate eviction
  of leaves when the mempool is full;
- sync from peers with `--peer`.

A **relay** is a node in `--public` mode. It also accepts validated signed
transactions over `POST /transactions` and finished blocks over `POST /blocks`,
with separate per-client rate limits. It rejects `POST /mine`, holds no wallet,
and never receives a private key.

Three honest ways to run one:

| Setup | Cost | Public? | Good for |
| --- | --- | --- | --- |
| Home PC + Tailscale Funnel | $0 | Yes, HTTPS URL | A real public relay without touching the router |
| Home PC, LAN only | $0 | No | Mining and wallets on your own network |
| A server you already pay for | Already paid | Yes | Operators who already have one |

You do not need a VPS to make RevoCoin work. You need a machine that stays on
sometimes and a tunnel that does not require inbound ports.

## Windows: a public relay in about ten minutes

Build the C++ node:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

Option A — seed from an existing chain file. Copying a chain is safe because the
node revalidates every block on load:

```powershell
Copy-Item data\free-relay\relay-chain.dat data\public-relay.dat
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28446 --data data\public-relay.dat
```

Option B — sync from the current relay first, then keep running:

```powershell
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28446 `
  --peer https://desktop-b5l3vi2.tail1fad98.ts.net --data data\public-relay.dat
```

The node binds to loopback only. Publish it without a router change:

```powershell
tailscale funnel --bg 28446
tailscale funnel status
```

That prints an HTTPS URL such as `https://your-machine.your-tailnet.ts.net`.
Use that URL. Do not forward a port on the router.

Add `--min-fee-rate N` (or `REVOCOIN_MIN_FEE_RATE=N`, default `0`) to reject
new transactions below `N` atoms per serialized byte. Replacement by fee and
fee-rate eviction apply whenever a conflicting transaction arrives or the
mempool is full; see [mempool admission
policy](MINING.md#mempool-admission-policy). Saved mempool entries bypass the
policy on load, so raising the minimum later does not prevent startup.

Linux is the same binary and flags:

```bash
cmake -S . -B build && cmake --build build --config Release
./build/revocoin start --public --host 127.0.0.1 --port 28446 --data data/public-relay.dat
tailscale funnel --bg 28446
```

For a systemd unit and a watchdog, see [`FREE.md`](FREE.md). On Windows,
`scripts/install-relay-task.ps1` registers per-user Scheduled Tasks that start
the watchdog at sign-in (checking every minute) and log an hourly relay,
explorer, and disk health sample with a daily local chain backup. Neither needs
an Administrator prompt.

## Prove your node is on the right chain

```powershell
curl.exe http://127.0.0.1:28446/status
```

A healthy public relay reports:

- `"mode":"public"`;
- `"genesisDisplay":"00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0"`;
- a `height` close to other nodes (small differences are normal while blocks are in flight);
- `POST /mine` returns `403`; `POST /transactions` and `POST /blocks` validate
  submissions and apply per-client rate limits.

Then check it from outside, through the tunnel:

```powershell
curl.exe https://your-machine.your-tailnet.ts.net/status
node scripts/check-relays.mjs
```

The checker reads `docs/relays.json`, fetches every `/status`, and compares the
genesis hash. Structural mistakes and wrong-chain relays fail. An offline relay
is a warning; `--strict` turns warnings into a failure for CI or a release check.

## Add your relay to the registry

Edit [`relays.json`](relays.json) and add one entry:

```json
{
  "name": "Your relay name",
  "url": "https://your-machine.your-tailnet.ts.net",
  "operator": "your handle or organization",
  "note": "Where it runs and when it is usually online."
}
```

Rules:

- The URL must be a bare base URL: HTTPS, no path, no query, no credentials.
- The node must be in `public` or `read-only` mode and report the pinned genesis.
- The note must be honest about uptime. "Online most evenings, CET" is useful.
  "99.99% uptime" is not, unless you can prove it.
- Run `node scripts/check-relays.mjs --strict` before opening a pull request.
- Entries that stay offline are marked or removed. The registry is not a
  promise, a listing, or a price feed.

## What not to do

- **Do not forward a router port.** Bind loopback and use a tunnel. This project's
  own relay does not accept inbound connections.
- **Do not put a wallet on a public relay.** It needs the chain, not your keys.
- **Do not run `--public` on a machine with unrelated services.** The relay is
  small, but a public endpoint is still an attack surface.
- **Do not invent volume, liquidity, uptime, or a price.** The project has none
  of those things to advertise yet.
- **Do not connect RevoCoin to Bitcoin** or another chain. It has its own genesis
  and its own rules.

## Limits, stated plainly

- Peers are static. There are no DNS seeds or automatic discovery yet, so this
  registry is a stopgap. A relay that disappears is a relay your wallet must
  remove by hand.
- The node has no built-in TLS or authentication. Terminate TLS at Tailscale
  Funnel, Cloudflare Tunnel, or a reverse proxy you control.
- Two independent relays is progress. Ten is a network. One is still a single
  machine that can be switched off.
- Proof-of-work is intentionally easy compared with Bitcoin, though live
  difficulty is higher. More nodes make the chain harder to rewrite quietly;
  they do not make RVC scarce, valuable, or audited.

## Registry

| Relay | Operator | Mode | Note |
| --- | --- | --- | --- |
| <https://desktop-b5l3vi2.tail1fad98.ts.net> | Coolblox (maintainer) | public | Home PC relay; online while the machine is powered on and signed in |

This table mirrors [`relays.json`](relays.json). The script is the source of
truth; the table is for reading.
