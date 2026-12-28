# RevoCoin

[![CI](https://github.com/Coolblox/RevoCoin/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Coolblox/RevoCoin/actions/workflows/ci.yml)
[![Pages](https://github.com/Coolblox/RevoCoin/actions/workflows/pages.yml/badge.svg?branch=main)](https://github.com/Coolblox/RevoCoin/actions/workflows/pages.yml)
[![Latest release](https://img.shields.io/github/v/release/Coolblox/RevoCoin?label=release&sort=semver)](https://github.com/Coolblox/RevoCoin/releases/latest)
[![Chain height](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fdesktop-b5l3vi2.tail1fad98.ts.net%2Fstatus&query=%24.height&label=chain%20height&color=f7931a)](https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**An independent, fair-launch proof-of-work currency.**

RevoCoin (RVC) is its own peer-to-peer electronic cash system. It has a separate
genesis block, address version, ports, data files, and a 21,000,000 RVC supply
cap, and it never connects to the Bitcoin network or uses BTC. The code makes the
full stack readable and runnable: signed UTXOs, proof-of-work, Merkle
commitments, halving issuance, fees, encrypted and HD wallets, a Qt desktop
wallet, a block explorer, and a small peer network.

RevoCoin is early and experimental. There is no exchange listing, market maker,
or reliable market price today, and the software has not been audited. Fair
launch is unchanged: the genesis output is zero and unspendable, and every
spendable coin is mined.

[![Screenshot of the RevoCoin project website](docs/assets/site-preview.png)](https://coolblox.github.io/RevoCoin/)

**Website:** [coolblox.github.io/RevoCoin](https://coolblox.github.io/RevoCoin/)
— the stable project page, with quick start, network status, parameters, and
documentation links.

**Live network**

- **Block explorer:** https://desktop-b5l3vi2.tail1fad98.ts.net:8443/ — read-only HTML; every POST route is rejected
- **Public relay:** https://desktop-b5l3vi2.tail1fad98.ts.net — JSON API; accepts validated signed transactions and finished blocks with per-client rate limits
- **Live status panel:** https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net

The relay is a wallet-free convenience seed run on maintainer hardware. It starts
at sign-in and can be offline during reboots or power loss, so check `/status`
before relying on it. **New to RevoCoin? [Start here](docs/START-HERE.md)** for the
wallet download, seed backup, and a first mined block. **Own a computer? [Run a
node, not a VPS](docs/NODES.md)** and add it to the relay registry.

- [Start here](docs/START-HERE.md)
- [Run a node](docs/NODES.md)
- [Relay registry](docs/relays.json)
- [Website](https://coolblox.github.io/RevoCoin/)
- [Public explorer](https://desktop-b5l3vi2.tail1fad98.ts.net:8443/)
- [Latest release](https://github.com/Coolblox/RevoCoin/releases/latest)
- [Announcement drafts](docs/ANNOUNCE.md)
- [Social accounts and profile kit](docs/ACCOUNTS.md)
- [Announcements and questions](https://github.com/Coolblox/RevoCoin/discussions)
- [Weekly status logs](docs/STATUS.md)
- [Whitepaper](docs/WHITEPAPER.md)
- [Roadmap](docs/ROADMAP.md)
- [Launch kit](docs/LAUNCH.md)
- [Market and listing plan](docs/MARKET.md)
- [Launch, listing, and liquidity execution plan](docs/OUTREACH.md)
- [Run RevoCoin for $0](docs/FREE.md)
- [Deploy the explorer](docs/DEPLOY.md)
- [Mine RVC and run a public relay](docs/MINING.md)
- [Security policy](SECURITY.md)
- [GitHub listing kit](docs/GITHUB.md)
- [Changelog](CHANGELOG.md)
- [Contributing](CONTRIBUTING.md)
- [License](LICENSE)

> RVC is experimental currency software, not an investment. There is no exchange
> listing or reliable market price today, and no audit. Do not use this software
> to custody assets you cannot afford to lose.

## Why this project

- **Fair launch:** the genesis output is zero and unspendable. There is no
  premine, founder allocation, or initial sale. Every spendable coin is mined.
- **Two implementations:** a C++20 node using Bitcoin Core's audited
  `libsecp256k1`, and a readable JavaScript reference implementation. Both speak
  the same HTTP/JSON peer protocol.
- **Byte-level parity:** genesis, addresses, deterministic low-S signatures,
  signature hashes, transaction ids, Merkle roots, block JSON, and HD key
  derivation agree across both implementations.
- **A real explorer:** blocks, transactions, addresses, UTXOs, mempool, and
  search are served locally without a database.
- **Bitcoin-style fork choice:** both nodes follow the branch with the most
  cumulative proof-of-work and reorganize when a better branch arrives.
- **Mempool admission policy:** an optional minimum fee rate, replacement by
  fee for conflicting transactions and their descendants, and fee-rate eviction
  when the mempool is full.
- **A desktop wallet that can do the work:** send and receive with payment
  requests, rotate HD addresses, manage contacts, mine, sync with peers, export
  activity, and configure an optional real market feed.
- **Bounded peer discovery:** static `--peer` and bootstrap
  `--bootstrap`/`--bootstrap-file` seeds can exchange addresses through
  `GET /api/peers`, learning at most 8 extra peers in memory.
- **Honest limits:** no scripting language, no SPV wallet, no DNS seeds, no
  production hardening, no audit, no exchange listing, and no reliable market
  price.

## Quick start

### Desktop wallet

```powershell
.\build-qt\Release\revocoin-qt.exe
```

The Qt 6 wallet is a full local client, not a mockup:

- Overview, Send, Receive, Activity, Address book, Network, and Settings pages.
- HD or single-key wallets with optional passphrase encryption, seed backup, and
  one-click receive-address rotation.
- Payment requests (`revocoin:<address>?amount=…&label=…`) that the Send page
  parses directly.
- Contacts, payment confirmation, fee control, and spendable-balance checks that
  explain coinbase maturity and pending-payment locks.
- Local mining, peer sync, block and transaction broadcast over HTTP, and
  activity export to CSV.
- Size-capped coin selection: one payment fits in a single transaction, and the
  Send page shows `Spendable`, `Locked`, and `Max one payment (incl. fee)`.
- An optional market feed. It is off by default and shows `—` until you configure
  a real HTTPS JSON quote; the wallet never invents a price.

Create a wallet, get 100 blocks added after a coinbase reward so the first
rewards mature, then send a payment and wait for a miner to include it. Fresh
local, demo, and test chains mine quickly, but the live chain has retargeted far
above the launch target; at the current difficulty one PC is unlikely to find a
live block quickly (see [current difficulty and expected
time](docs/MINING.md#current-difficulty-and-expected-time)). The Send page has
a **Node** selector that broadcasts the signed transaction only to the chosen
peer; public relays accept transactions into their mempool. A pending payment
locks the coins it spends: they are subtracted from `Spendable` and listed
under `Locked` until a block includes the payment, while the confirmed balance
stays the same. Coin selection is capped to fit the 100,000-byte transaction
limit, so `Max one payment (incl. fee)` can be less than `Spendable`; with 50
RVC coinbase outputs one transaction carries at most 670 inputs, or 33,500 RVC
including fee. Send blocks an amount over either limit before broadcast.
**Mine 1 block** on the Network page stays available as a mining tool, with
hashes-tried and hash-rate progress while it works. You can set a passphrase
when creating the wallet; the GUI asks for it whenever it opens an encrypted
wallet. The GUI stores state under Qt's per-user `AppDataLocation` (typically
`%APPDATA%\RevoCoin\RevoCoin`). Pass `--demo` for an isolated test profile or
`--data-dir PATH` to choose a profile directory.

[![RevoCoin desktop wallet overview](docs/assets/wallet.png)](docs/assets/wallet.png)

### First transaction demo

```powershell
node src/cli.js demo
```

This runs entirely in memory: it mines 101 blocks, pays a second wallet
10 RVC, confirms the payment, checks the chain, and prints the addresses, txid,
block hash, and balances. It touches no persisted wallet or chain file.

### Mine through a public relay

A public relay serves the chain, accepts validated signed transactions, and
accepts finished blocks without holding a wallet or mining for anyone:

```powershell
# On the relay host (behind an outbound tunnel).
node src/cli.js start --public --port 28446 --data data/public-relay.json
```

```powershell
# On a miner's machine. The chain is fetched and validated locally; proof-of-work
# runs locally; only the finished block is submitted.
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --blocks 1
```

See [docs/MINING.md](docs/MINING.md) for current difficulty and expected time,
continuous mining, local transaction workflow, rate limits, and tunnel setup.
For a stable relay with **no VPS,
domain, or card**, use [docs/FREE.md](docs/FREE.md) and
`scripts/free-relay.cmd` with Tailscale Funnel.

### Build the C++ node

Requirements: CMake 3.24+, Visual Studio C++ build tools, Git, and an internet
connection on first configure so CMake can fetch the pinned `libsecp256k1`
v0.7.1, `cpp-httplib` v0.18.3, `nlohmann/json` v3.11.3, and `mbedTLS` v3.6.8
sources.

Use the generator installed on your machine. The examples use the Visual Studio
2026 generator; substitute `Visual Studio 17 2022` if that is what you have.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
```

CMake may print a non-fatal warning and return a nonzero exit code after
building. Check that `build\Release\revocoin.exe` and `revocoin_tests.exe` exist
and run.

### Qt desktop wallet

```powershell
cmake -S . -B build-qt -G "Visual Studio 18 2026" -A x64 -DREVOCoin_BUILD_GUI=ON
cmake --build build-qt --config Release
.\build-qt\Release\revocoin-qt.exe
```

`Mine 100 blocks` matures the first coinbase rewards when those blocks are
found; at live difficulty that is slow on one PC, while a fresh local chain
mines quickly (see [current difficulty and expected
time](docs/MINING.md#current-difficulty-and-expected-time)). The Send page's
**Node** selector sends a signed transaction only to the chosen peer, including
a public relay; **Mine 1 block** on Network remains available to try to include
pending payments when you mine yourself. Releases include a portable Windows ZIP
built with `windeployqt`, so the desktop wallet runs without a separate Qt
install.

## Explorer and node

Start the JavaScript node:

```powershell
node src/cli.js start
```

Then open:

```text
http://127.0.0.1:28444/
```

The default port `28444` is outside Bitcoin's mainnet, testnet, signet, and
regtest port ranges. The server binds only to `127.0.0.1`.

HTML pages:

- `/` and `/explorer` — dashboard, latest blocks, mempool
- `/block/:height` or `/block/:hash` — block detail
- `/tx/:txid` — transaction detail, inputs, outputs, fee
- `/address/:address` — balance, spendable balance, pending lock, immature
  value, UTXOs, activity
- `/search?q=...` — block, transaction, or address search

JSON endpoints:

- `GET /status`, `GET /chain`, `GET /mempool`, `GET /health`
- `GET /balance/:address` — `balance`, `spendable`, `pendingLocked`, `immature`
- `GET /utxos/:address` — confirmed coins, each with `pendingSpent`
- `GET /api/block/:id`, `GET /api/tx/:id`, `GET /api/address/:address`
- `GET /api/peers` — `{ peers, configured, discovered }`; configured and
  bootstrap peers first, then learned peers; `cache-control: no-store`
- `POST /transactions`, `POST /blocks`, `POST /mine` (writable only; a public
  relay accepts validated `POST /transactions` and `POST /blocks` with per-client
  rate limits and rejects `POST /mine`)

For a public explorer, run with `--read-only` (or `REVOCOIN_READ_ONLY=1`),
which disables every POST endpoint:

```powershell
node src/cli.js start --host 0.0.0.0 --port 8080 --read-only --data data/public.json
```

To let other people send transactions and mine against your node, use public
relay mode instead. It keeps `POST /mine` local-only but validates signed
transactions at `POST /transactions` and finished blocks at `POST /blocks`:

```powershell
node src/cli.js start --public --host 127.0.0.1 --port 28446 --data data/public-relay.json
```

Public mode applies per-client-IP rate limits, sends security headers, and only
trusts proxy headers when `--trust-proxy` is enabled. Bind it to loopback and
publish it through an outbound Cloudflare Tunnel or a VPS reverse proxy; never
expose the writable node. See [docs/DEPLOY.md](docs/DEPLOY.md) and
[docs/MINING.md](docs/MINING.md).

Valid `POST /transactions` submissions return `201` with `txId` and
`txIdDisplay`, enter the relay's mempool, and are broadcast to peers. Invalid or
duplicate transactions, and transactions rejected by the node's optional
minimum fee rate or replacement/eviction policy, return `400`. Public relays
apply a separate per-client transaction limit (`--tx-rate-limit` /
`REVOCOIN_TX_RATE_LIMIT`, default `60` per minute) and return `429` with
`Retry-After` when exceeded. The request limit (default `240/min`) and
block-submission limit (default `30/min`) are separate buckets. See [mempool
admission policy](docs/MINING.md#mempool-admission-policy) for
`--min-fee-rate` / `REVOCOIN_MIN_FEE_RATE`. `POST /mine` returns `403`: mining
stays local, and a miner still
submits only the finished block.

`POST /blocks` only accepts the next block on the relay's active tip. A block
that names another parent is stale and gets `409 Conflict` with `"block does
not extend the best chain"`; it is not stored as a side branch. The response
carries a `RevoCoin-Active-Chain` header: `true` on `201 Created` (accepted as
the new tip) and on `200 OK` (an already-known active block, including an
earlier block that has since been extended), and `false` on `409 Conflict`.
The header is a snapshot taken while the relay holds its chain lock and can
change after a reorganization or peer chain import. Other error responses
(`400`, `403`, `429`) do not carry it.

Read-only and public nodes send `Access-Control-Allow-Origin: *` on `GET`
responses, so the static project site can read `/status` and other public chain
data from another origin. Mutation responses do not carry the header. CORS is a
read convenience, not authentication; it never grants access to a wallet or a
write route.

The explorer derives address activity by scanning the chain and mempool; there
is no separate address index yet.

## Website

The stable project site is [coolblox.github.io/RevoCoin](https://coolblox.github.io/RevoCoin/),
built from [`site/`](site/) and deployed by
[`.github/workflows/pages.yml`](.github/workflows/pages.yml). It is static HTML,
CSS, and JavaScript with no third-party dependencies and no build step. The
deployment includes a branded 404 page, a sitemap, a web manifest, and a
1200×630 social card used by Open Graph and Twitter previews.

The page is static by design: GitHub Pages cannot host a node. To show live
network data without baking a personal hostname into the repository, append
`?relay=https://your-relay.example.com` to the URL. The live panel calls
`GET /status`; the optional address lookup calls `GET /balance/<address>` and
`GET /utxos/<address>` and shows the pending lock as a **Locked by pending**
stat and a `pending spend · locked` pill. Against an older relay without the
pending fields it falls back to maturity-only spendable. The committed
[`site/config.js`](site/config.js) keeps an empty `relay`; use a named tunnel
such as Tailscale Funnel or a stable VPS relay for the permanent link. See
[docs/FREE.md](docs/FREE.md) for the $0 relay path.

To regenerate the social card and the README screenshot after editing the site,
run `npm run assets`. It uses a locally installed Edge or Chrome in headless
mode; the generated PNGs are committed, so CI and normal checkouts need no
browser.

## Market price feed

The wallet can display a price, but it does not create one. Leave **Settings →
Market price feed** empty and the wallet shows `—`. Configure an HTTPS JSON
endpoint and the wallet polls it every five minutes with a ten-second timeout,
without sending any address, key, or transaction.

Direct quote shape:

```json
{
  "price": 0.0123,
  "currency": "USD",
  "change24h": 1.5,
  "volume24h": 1000,
  "source": "Example venue",
  "updatedAt": "2026-12-14T12:00:00Z"
}
```

A CoinGecko-style single-coin object (`{"revocoin":{"usd":…}}`) is also accepted.
HTTP is allowed only for localhost testing.

RVC has no exchange listing or market maker today, so there is no live feed to
point at. [`docs/MARKET.md`](docs/MARKET.md) explains what a real venue,
two-sided market, liquidity, custody, and compliance would require, and why a
paid listing or wash volume is not a market.

## Peer network

Start two local nodes with a static peer relationship:

```powershell
node src/cli.js start --port 28444 --data data/node-a.json
node src/cli.js start --port 28445 --peer http://127.0.0.1:28444 --data data/node-b.json
```

The C++ node speaks the same HTTP/JSON protocol and defaults to port `28447`:

```powershell
# Node A: JavaScript
node src/cli.js start --port 28444 --data data/node-a.json

# Node B: C++, pointed at node A
.\build\Release\revocoin.exe start --port 28447 --peer http://127.0.0.1:28444 --data data/cpp-node.dat
```

Point either implementation at the other and they converge. Both nodes:

- pull `/chain` from each known peer (configured, bootstrap, and learned);
- validate the candidate chain from genesis;
- switch to it only when it has more cumulative proof-of-work;
- revalidate pending transactions against the winning branch;
- broadcast new transactions and blocks with `POST`.

`test/p2p.test.js` starts both implementations, checks cross-language chain
import, and verifies that a block mined on the C++ node is accepted by the
JavaScript node.

### Bootstrap seeds and address gossip

Static `--peer URL` entries are not the only way to find peers. Both nodes also
accept repeatable `--bootstrap URL` flags and `--bootstrap-file FILE` (one peer
base URL per line; blank lines and lines starting with `#` are ignored). Every
peer URL is normalized to `http://host[:port]` or `https://host[:port]` with no
credentials, path, query, or fragment, and an invalid URL stops the node before
it starts listening:

```powershell
node src/cli.js start --port 28444 --bootstrap https://seed.example.com --bootstrap-file peers.txt --data data/node-a.json
```

A node that can reach a peer asks it for `GET /api/peers`, which now returns
`{ peers, configured, discovered }` with `cache-control: no-store`:

- **Public HTTPS hostnames** may be introduced by any peer.
- **Plain-HTTP local addresses** (`http://localhost`, `http://[::1]`,
  `http://*.localhost`, `http://*.local`, and loopback or private `10/8`,
  `172.16/12`, `192.168/16` IPv4) are learned only when the advertising peer is
  itself a plain-HTTP local peer, so a public relay cannot introduce a LAN or
  loopback target to a local node.
- IP literals, public plain-HTTP addresses, and `.internal`, `.lan`, `.home`,
  and `.arpa` names are never learned through gossip. Public IP-literal relays
  and private LAN peers can still be configured explicitly with `--peer` or
  `--bootstrap`.
- At most 8 learned peers are kept, in memory only, and at most the first 64
  candidates in a response are considered. Configured and bootstrap peers are
  never evicted. Learned peers are forgotten on restart.
- Gossip is polled per peer at most once per minute and is skipped when the
  chain request fails, so an offline peer does not double its timeout. Sync and
  broadcasts include learned peers.

Peer discovery is deliberately small: there are no DNS seeds, DHT, NAT
traversal, TLS termination, authentication, or public-network hardening. A
public relay is a convenience seed and transaction/block submission endpoint,
not a trusted service: wallets validate the chain they download, and miners
fetch and validate the chain locally before submitting only their finished
block. The Qt wallet can pull `/chain` from the same peers, import the
best-work branch, and broadcast locally signed transactions and blocks to the
node selected on Send. It only makes outbound requests.

One relay is a single machine that can be switched off. More independent
operators are the only real fix, and a paid VPS is not required:
[`docs/NODES.md`](docs/NODES.md) covers a home-PC relay behind an outbound
tunnel, a LAN-only node, and how to add an entry to
[`docs/relays.json`](docs/relays.json). `node scripts/check-relays.mjs` verifies
every registered relay against the pinned genesis.

## Consensus parameters

| Parameter | Value |
| --- | --- |
| Genesis hash | `00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0` |
| Genesis timestamp | `1735689600` (2025-01-01 UTC) |
| Genesis message | `RevoCoin genesis: peer-to-peer electronic cash` |
| Address version byte | `0x52` |
| Address encoding | Base58Check over `version || HASH160(compressed pubkey) || checksum` |
| Hashing | SHA-256d; HASH160 = RIPEMD-160(SHA-256(x)) |
| Serialization | Little-endian fixed-width integers; length-prefixed keys and signatures |
| Curve | secp256k1, compressed keys, low-S ECDSA |
| Block target spacing | 600 seconds |
| Retarget interval | 2,016 blocks |
| Retarget clamp | 4x maximum adjustment per retarget |
| Proof-of-work limit | compact `0x1f00ffff` launch target; retargets every 2,016 blocks (live difficulty is higher — see [current difficulty](docs/MINING.md#current-difficulty-and-expected-time)) |
| Coinbase maturity | 100 blocks |
| Block size limit | 1,000,000 bytes |
| Transaction size limit | 100,000 bytes |
| Block transaction limit | 10,000 |
| Mempool limits | 5,000 transactions / 10,000,000 bytes |
| Mempool admission policy | Optional minimum fee rate (`--min-fee-rate` / `REVOCOIN_MIN_FEE_RATE`, default 0 atoms/byte); replacement by fee; fee-rate leaf eviction |
| Median-time-past window | last 11 blocks |
| Future timestamp tolerance | 2 hours |
| Initial subsidy | 50 RVC |
| Halving interval | 210,000 blocks |
| Maximum supply | 21,000,000 RVC |
| Smallest unit | 0.00000001 RVC |

A coinbase commits to its height through `previous_output.index`. Its output is
unspendable for 100 blocks. A genesis output has amount 0 and is not added to
the UTXO set.

## C++ CLI

Defaults: `--data data/revocoin-chain.dat`, `--wallet data/wallet.dat`.

```powershell
.\build\Release\revocoin.exe init --data data/revocoin-chain.dat
.\build\Release\revocoin.exe wallet create --wallet data/alice.dat
.\build\Release\revocoin.exe wallet info --wallet data/alice.dat --data data/revocoin-chain.dat

# Encrypted wallet: create one with a passphrase, or upgrade an existing wallet.
.\build\Release\revocoin.exe wallet create --wallet data/alice.dat --passphrase "correct horse"
.\build\Release\revocoin.exe wallet encrypt --wallet data/alice.dat --passphrase "correct horse"
.\build\Release\revocoin.exe wallet info --wallet data/alice.dat --passphrase "correct horse"

# HD wallet: seed-derived receive chain m/44'/82'/0'/0/index.
.\build\Release\revocoin.exe wallet create --wallet data/hd.dat --hd --passphrase "correct horse"
.\build\Release\revocoin.exe wallet create --wallet data/restored.dat --hd --seed HEX --passphrase "correct horse"
.\build\Release\revocoin.exe wallet seed --wallet data/hd.dat --passphrase "correct horse"
.\build\Release\revocoin.exe wallet info --wallet data/hd.dat --passphrase "correct horse" --data data/revocoin-chain.dat

# List confirmed coins with their spendable / pending-spent / immature state.
.\build\Release\revocoin.exe wallet coins --wallet data/hd.dat --passphrase "correct horse" --data data/revocoin-chain.dat
.\build\Release\revocoin.exe wallet coins --wallet data/hd.dat --passphrase "correct horse" --data data/revocoin-chain.dat --json

# Serve the node, optionally pulling from one or more peers.
.\build\Release\revocoin.exe start --port 28447 --peer http://127.0.0.1:28444 --data data/revocoin-chain.dat

# Public relay: read routes plus validated POST /transactions and POST /blocks; /mine stays local-only.
.\build\Release\revocoin.exe start --public --host 127.0.0.1 --port 28447 --data data/public-relay.dat

# Mine locally, then submit the finished block to a relay over HTTP.
.\build\Release\revocoin.exe mine --node http://127.0.0.1:28447 --address ADDR --blocks 1

# Mine 101 blocks on a fresh local chain so the first coinbase rewards mature.
.\build\Release\revocoin.exe mine --address ADDR --blocks 101 --data data/revocoin-chain.dat

.\build\Release\revocoin.exe balance ADDR --data data/revocoin-chain.dat
.\build\Release\revocoin.exe send --wallet data/alice.dat --passphrase "correct horse" --to ADDR --amount 12.5 --fee 0.001 --data data/revocoin-chain.dat
.\build\Release\revocoin.exe mine --address ADDR --data data/revocoin-chain.dat
.\build\Release\revocoin.exe status --data data/revocoin-chain.dat
.\build\Release\revocoin.exe validate --data data/revocoin-chain.dat
```

Set `REVOCOIN_PASSPHRASE` instead of passing `--passphrase` to keep the
passphrase out of shell history.

C++ HD wallets derive `m/44'/82'/0'/0/index`, the same domain-separated scheme
the JavaScript implementation uses. `wallet info` scans the receive chain with a
20-address gap limit and reports the aggregated balance. `send` selects coins
from any derived address and sends change to the next receive address, so the
wallet advances its receive index after every payment. `wallet seed` prints the
32-byte seed that restores the whole chain; treat it like the wallet itself.

`wallet coins` (alias `wallet utxos`) lists the wallet's confirmed coins and
marks each one `spendable`, `pending-spent` (locked by a mempool payment), or
`immature` (coinbase reward that has not reached 100 confirmations, with its
maturity height). `--json` prints
`{ wallet, height, summary: { balance, spendable, pendingSpent, immature }, coins }`;
HD reports include `addressIndex` and `path` for each coin and scan receive
indices `0..nextIndex+19`. Pending mempool outputs are not confirmed coins and
are not listed.

Spending uses only mature coins that are not already locked by a pending
payment. Coin selection is capped so the signed transaction fits the
100,000-byte limit: 670 inputs with one payment output plus change (33,500 RVC
including fee when spending 50 RVC coinbase outputs). `wallet info` and
`balance` print `Spendable` and `Max single payment (incl. fee)`; `--fee` may be
omitted or set to `0`.

Other commands:

- `selftest` runs crypto, mining, maturity, spending, and persistence checks.
- `mine` prints live proof-of-work progress to stderr every 5 seconds by
  default for both local and `--node` mining: `Mining block 1 of 2: height
  34389, 1,638,400 hashes tried, 136.5 kH/s`. Pass `--progress-interval
  SECONDS` to change the interval (fractions are allowed) or `0` to disable
  it. Start, `Mined`, and `Accepted` lines remain on stdout.
- `start` serves `/status`, `/chain`, `/mempool`, `/balance/:address` (with
  `spendable`, `pendingLocked`, and `immature`), `/utxos/:address` (with
  `pendingSpent` per coin), and `/api/peers`, plus `POST /transactions`,
  `/blocks`, and `/mine`. It binds to `127.0.0.1` by default; use `--read-only`
  to disable every mutation, or `--public` to accept validated transactions and finished blocks
  with per-client rate limits while keeping `/mine` local-only.
  `--trust-proxy` enables `CF-Connecting-IP`/`X-Forwarded-For` rate-limit keys;
  `--rate-limit`, `--block-rate-limit`, and `--tx-rate-limit` tune the public
  request, block, and transaction limits. `--min-fee-rate N` (or
  `REVOCOIN_MIN_FEE_RATE`) rejects new transactions below `N` atoms per
  serialized byte (default `0`) and enables the replacement and eviction rules
  described under [mempool admission
  policy](docs/MINING.md#mempool-admission-policy). `--peer URL` may be
  repeated; `--bootstrap URL` (repeatable) and `--bootstrap-file FILE` add
  discovery seeds described under [bootstrap seeds and address
  gossip](#bootstrap-seeds-and-address-gossip).
- `compat` prints fixed vectors for the JavaScript parity test and can verify a
  supplied signature:
  `revocoin compat --digest HEX [--check-signature HEX --check-public-key HEX]`.
- `wallet encrypt` upgrades a plaintext v1 wallet to an encrypted v2 wallet and
  refuses to overwrite an already encrypted file. It works for both single-key
  and HD wallet files.
- `wallet seed` prints an HD wallet's raw 32-byte backup seed after
  authentication. Single-key wallets have no seed and are backed up as files.
- `wallet coins` (alias `wallet utxos`) lists confirmed UTXOs with state,
  amount, type, mined height, confirmations, outpoint, and maturity; `--json`
  emits the machine-readable report. Coins locked by a pending payment are
  reported as `pending-spent` rather than hidden, and incoming pending outputs
  are not included until a block confirms them.

The chain file stores the full block history and mempool in a versioned binary
format (`RVCC`). Loading replays and validates every block before accepting the
file.

## JavaScript CLI

Defaults: `--data data/revocoin-node.json`, `--wallet data/wallet.json`.

```powershell
node src/cli.js init
node src/cli.js wallet create --wallet data/alice.json
node src/cli.js wallet create --wallet data/bob.json
node src/cli.js wallet coins --wallet data/alice.json --data data/revocoin-node.json
node src/cli.js demo

node src/cli.js mine --address ADDR --blocks 101 --data data/revocoin-node.json
node src/cli.js mine --node https://your-relay.example.com --address ADDR --blocks 1
node src/cli.js mine --node https://your-relay.example.com --address ADDR --blocks 0 --interval 30
node src/cli.js balance ADDR --data data/revocoin-node.json
node src/cli.js send --wallet data/alice.json --to ADDR --amount 12.5 --fee 0.001 --data data/revocoin-node.json
node src/cli.js mine --node https://your-relay.example.com --address ADDR --data data/revocoin-node.json
node src/cli.js status --data data/revocoin-node.json
node src/cli.js validate --data data/revocoin-node.json
node src/cli.js start --port 28444
node src/cli.js start --public --port 28446 --data data/public-relay.json
```

`--peer URL` may be repeated when starting a node; repeatable `--bootstrap URL`
and `--bootstrap-file FILE` add discovery seeds. `--min-fee-rate N` (or
`REVOCOIN_MIN_FEE_RATE`, default `0`) sets the minimum atoms per serialized
byte for new mempool transactions; conflicting spends and full-mempool
admission follow the [mempool admission
policy](docs/MINING.md#mempool-admission-policy). `--passphrase` (or
`REVOCOIN_PASSPHRASE`) encrypts a wallet with scrypt and AES-256-GCM.
`send` uses the same pending-aware, size-capped coin selection as C++:
pending payments lock their inputs out of `spendable`, and `wallet info` prints
`Spendable` and `Max single payment (incl. fee)` for single-key and HD wallets.
`wallet coins` (alias `wallet utxos`) prints the same confirmed coin list and
summary as C++ (`spendable`, `pending-spent`, `immature`); add `--json` for the
structured report. HD wallets scan receive indices `0..nextIndex+19`.

`mine --node URL` fetches and validates the relay's chain, mines locally, and
submits only the finished block. `--blocks 0` mines until interrupted, and
`--interval S` pauses between blocks. Both local and `--node` mining print live
hash progress to stderr every 5 seconds by default (`Mining block 1 of 2:
height ..., ... hashes tried, ... kH/s`); `--progress-interval SECONDS` changes
the interval (fractions are allowed) and `0` disables it. Start, `Mined`, and
`Accepted` lines stay on stdout. If `--data FILE` is supplied, the miner also
carries that local chain file's valid pending transactions onto the relay's tip,
skips and reports any that are invalid on the relay chain, and saves the
resulting chain after acceptance.

HD wallets use a domain-separated BIP32-style scheme with coin type `82`:

```powershell
node src/cli.js wallet hd-create --wallet data/hd.json --passphrase "correct horse"
node src/cli.js wallet addresses --wallet data/hd.json --count 5 --passphrase "correct horse"
node src/cli.js wallet coins --wallet data/hd.json --passphrase "correct horse" --data data/revocoin-node.json --json
node src/cli.js send --wallet data/hd.json --passphrase "correct horse" --to ADDR --amount 10
```

The seed is encrypted in the wallet file. Back up the file: it controls every
derived receive address.

## Tests and C++/JavaScript parity

```powershell
# C++ self-test and unit suite
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
ctest --test-dir build -C Release --output-on-failure

# JavaScript suite, including the C++ parity test when the binary is built
npm.cmd test
```

`test/compat.test.js` invokes `revocoin compat` when
`build\Release\revocoin.exe` exists. It checks that both implementations agree on:

- the pinned genesis hash;
- secret key `1` → compressed public key and address;
- RFC 6979 deterministic low-S ECDSA signature bytes;
- a fixed transaction's signature hash, unsigned txid, signature, and signed
  txid.

The JavaScript suite also covers the explorer, peer sync, gossip, bootstrap peer
lists, address-gossip discovery and filtering, cumulative-work fork choice,
chain reorganization, encrypted/HD wallets, public-relay policy, per-IP rate
limiting, proxy-header handling, CORS, and remote mining.
`npm.cmd run check:site` verifies the static site's local assets, anchors, CSP,
social metadata, 404 page, manifest, sitemap, and relay configuration. Both suites
contain the same fixed HD derivation vector, so a change that breaks
cross-language key derivation fails in C++ and JavaScript. `test/p2p.test.js` and
`test/public.test.js` run real JavaScript and C++ nodes together and check
cross-language chain import, block gossip, public-mode enforcement, and remote
mining. If the C++ binary is not present, the C++ tests are skipped and the rest
of the suite still runs.

## One-command GitHub release

`scripts/publish-github.mjs` builds the C++ release binaries and the Qt wallet
(when Qt is available), packages a portable `revocoin-qt-windows-x64.zip` with
`windeployqt`, writes SHA-256 checksums, updates the repository description and
topics, creates or updates the release for the version in `package.json`, uploads
the assets, and optionally triggers a Render deploy. It uses only Node built-ins
and system tools, so no `gh` CLI or npm packages are needed.

Create a GitHub token (classic token with `repo`, or fine-grained token with
Contents read/write and Administration read/write). The quickest option is a
[classic token prefilled with the `repo` scope](https://github.com/settings/tokens/new?scopes=repo&description=RevoCoin%20publisher).
Then:

```powershell
copy .env.example .env
# edit .env and set GITHUB_TOKEN
npm.cmd run publish:github:dry
npm.cmd run publish:github
```

The dry run prints every action without calling GitHub. The real run reads the
release notes from `docs/releases/v<version>.md`, so bump the file and version
before publishing a new release. Set `QTDIR` (or install Qt at the default
location) if `windeployqt` is not on `PATH`; pass `--no-qt` to skip the desktop
wallet.

The publisher defaults the repository homepage to the project's GitHub Pages URL
(`https://<owner>.github.io/<repo>/`) so the public link stays stable. Override
it with `REVOCOIN_HOMEPAGE` or `--homepage`, or pass `--no-homepage` to leave the
field unchanged.

Optional `.env` values:

- `REVOCOIN_HOMEPAGE` — override the repository website.
- `RENDER_DEPLOY_HOOK_URL` — Render deploy hook to trigger after publishing.

Useful flags: `--skip-build`, `--skip-metadata`, `--skip-release`, `--no-qt`,
`--allow-dirty`, `--repo owner/name`, `--tag vX.Y.Z`, `--notes path`,
`--title text`, `--homepage URL`, `--no-homepage`, and `--version X.Y.Z`. With
npm, put flags after `--`, for example
`npm.cmd run publish:github -- --skip-build`.

Do not commit `.env`; it is gitignored.

## Data formats

The two implementations do not share storage files:

- **C++ chain:** binary `RVCC` file with block history and mempool. Loading
  replays all blocks.
- **C++ wallet:** `RevoCoin wallet v1` text with `secret=<hex>` and
  `address=<base58>`, or `RevoCoin wallet v2` with PBKDF2-HMAC-SHA256
  (600,000 iterations) and AES-256-GCM ciphertext.
- **C++ HD wallet:** `RevoCoin HD wallet v1` with a plaintext `seed=<hex>` or an
  AES-256-GCM-encrypted 32-byte seed, a default address, and the next receive
  index. The authenticated data binds the file to its default address.
- **JavaScript node:** JSON with the block array and mempool.
- **JavaScript wallet:** JSON v1 with the address, compressed public key, and
  PKCS#8 PEM private key, or v2 with the private key encrypted by scrypt and
  AES-256-GCM. HD wallets use a v2 `type: "hd"` file containing an encrypted
  32-byte seed.

Both implementations support passphrase encryption with `wallet create
--passphrase`, `wallet encrypt --passphrase`, or `REVOCOIN_PASSPHRASE`. Legacy
plaintext wallets are still readable and can be upgraded in place. HD backups are
raw 32-byte seeds, not BIP39 mnemonics; anyone with the seed can spend every
derived address. Wallet files are permission-restricted where the platform
supports it, but this is not a hardware wallet or secure key store.

## Source layout

- `cpp/include/revocoin/` — C++ interfaces.
- `cpp/src/crypto.cpp` — SHA-256, RIPEMD-160, Base58Check, HASH160, secp256k1.
- `cpp/src/chain.cpp` — serialization, signatures, blocks, Merkle roots,
  proof-of-work, retargeting, UTXO set, mempool, mining, validation, persistence,
  cumulative-work fork choice, and reorganization.
- `cpp/src/p2p.cpp` — HTTP/JSON peer transport, chain pull, block/transaction
  gossip, and bounded peer discovery.
- `cpp/src/wallet.cpp` — single-key wallet files, coin inspection, coin
  selection, transaction construction.
- `cpp/src/wallet_crypto.cpp` — shared PBKDF2 + AES-256-GCM wallet encryption
  and atomic file replacement.
- `cpp/src/hd.cpp` — domain-separated HD derivation, encrypted seed storage,
  receive-chain balances, and multi-address spending.
- `cpp/src/market.cpp` — strict parsing for the optional market quote feed.
- `cpp/src/payment_uri.cpp` — `revocoin:` payment request encoding and parsing.
- `cpp/src/main.cpp` — C++ CLI, self-test, compatibility vectors.
- `cpp/gui/` — Qt 6 desktop wallet, theme, and screenshot/demo entry points.
- `cpp/tests/core_tests.cpp` — C++ test suite.
- `src/core.js` — JavaScript consensus and cryptography.
- `src/node.js` — JavaScript chain, UTXO set, mempool, reorgs, explorer lookups.
- `src/peers.js` — peer URL normalization, address-gossip policy, and bootstrap
  list parsing shared by the JavaScript node and CLI.
- `src/server.js` — local HTTP transport, explorer, public relay, peer sync, and
  address gossip.
- `src/miner.js` — standalone remote miner: fetch, validate, mine, submit.
- `src/wallet.js` — scrypt/AES-256-GCM wallet encryption.
- `src/wallet-inspect.js` — confirmed coin classification, ordering, and report
  formatting shared by `wallet coins` and HD coin reports.
- `src/hd.js` — BIP32-style HD derivation and HD payments.
- `src/cli.js` — JavaScript CLI and launch demo.
- `site/` — static GitHub Pages site: HTML, CSS, optional live-status client,
  branded 404 page, sitemap, manifest, and social card.
- `scripts/check-site.mjs` — static-site checks used by CI.
- `scripts/free-relay.ps1` and `scripts/free-relay.cmd` — start a wallet-free
  public relay and publish it for $0 with Tailscale Funnel.
- `scripts/render-assets.mjs` — optional headless-browser renderer for the social
  card and README screenshot.
- `scripts/publish-github.mjs` — release builder, Qt portable ZIP packager, and
  GitHub publisher.
- `docs/assets/` — site and wallet screenshots used in this README.
- `docs/` — whitepaper, roadmap, launch kit, market plan, zero-cost hosting,
  deployment, and mining guides.
- `test/` — Node test runner tests, including cross-implementation parity.
- `.github/workflows/ci.yml` — Windows C++ and JavaScript CI.
- `.github/workflows/pages.yml` — GitHub Pages deployment from `site/`.

## Security boundary

This is experimental currency software, not an audited payment network:

- No independent security audit, fuzzing, or formal verification.
- No hardware signing or mnemonic backup flow. Both implementations support
  passphrase encryption; HD backups are seed files.
- Peer discovery is bounded and seed-based: there are no DNS seeds, DHT,
  block submission incentives, eclipse/DoS defenses, or public-network
  hardening. Peers come from `--peer`, `--bootstrap`/`--bootstrap-file`, and up
  to 8 in-memory gossip-learned peers; learned peers never displace configured
  or bootstrap peers.
- Both HTTP nodes are local development transports with no authentication or TLS.
  Publish a read-only explorer or a public relay behind a reverse proxy. Public
  mode rate limits are per process and are not a complete DoS defense.
- Proof-of-work is intentionally easy compared with Bitcoin, though live
  retargeting has raised difficulty well above the launch target and one PC is
  unlikely to find a block. The supply schedule is fixed, but there is no
  market, liquidity, or price guarantee.
- Only compressed single-key P2PKH-style ownership is implemented. There is no
  script language, multisig, SegWit, or Taproot.
- Consensus changes can invalidate stored development chains. Delete your local
  data after pulling incompatible changes.

Do not treat RVC as an investment, and do not use this software to custody assets
you cannot afford to lose.
