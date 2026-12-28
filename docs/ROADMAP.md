# RevoCoin roadmap

Bitcoin did not become useful through one release. It combined a published
design, a fair genesis, a runnable node, an open network, wallets, an explorer,
and years of careful maintenance. This roadmap follows the same sequence for
RevoCoin, with one important difference: RevoCoin is early and experimental. It
does not claim a market price, adoption, or an audit.

## What is already implemented

| Bitcoin milestone | RevoCoin status |
| --- | --- |
| Published design paper | [`docs/WHITEPAPER.md`](WHITEPAPER.md) |
| Genesis block | Pinned: `00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0` |
| Reference node | C++20 CLI, C++ test suite, Qt desktop wallet |
| Second implementation | JavaScript Node.js reference with byte-compatible consensus |
| First transaction demo | `npm run demo` mines, pays, confirms, and verifies |
| Fair launch | Genesis output is zero and unspendable; no premine or founder allocation |
| Wallets | Create, receive, balance, send, history, coin selection, change, and coin inspection; encrypted wallets and HD wallets with address rotation in both implementations |
| Mining | SHA-256d proof-of-work, nonce search, coinbase subsidy and fees |
| Difficulty | 2,016-block retarget with 4x clamp and median-time-past rules |
| Halving | 210,000-block interval, 21,000,000 RVC cap |
| Block explorer | Built-in HTML explorer, JSON API, read-only mode, and public relay mode |
| Peer sync | Static/bootstrap peers, chain pull, bounded address gossip discovery, gossip POST, cumulative-work fork choice, and reorganization in both C++ and JavaScript |
| Remote mining | Standalone JavaScript miner and C++ `mine --node`: fetch, validate, mine locally, submit a finished block |
| Persistence | Binary C++ chain/wallet files; JSON JavaScript chain/wallet files |
| Compatibility tests | Genesis, addresses, deterministic signatures, sighash, txids, block JSON, and live cross-language sync |

## Bitcoin upgrades mapped to RevoCoin

| Bitcoin upgrade | Why it mattered | RevoCoin plan |
| --- | --- | --- |
| Peer-to-peer network (2009) | Removed the central server | Implemented: C++ and JavaScript nodes sync over HTTP with cumulative-work fork choice |
| Wallet encryption (2010) | Protected keys at rest | Implemented in both implementations: JavaScript scrypt + AES-256-GCM; C++ PBKDF2-HMAC-SHA256 + AES-256-GCM; legacy v1 plaintext wallets remain readable |
| Deterministic/HD wallets (2011–2013) | One backup for many addresses | Implemented as a domain-separated BIP32-style scheme with encrypted seed storage |
| P2SH and multisig (2012) | Shared control and escrow | Add a minimal script or explicit multisig output type |
| SegWit (2017) | Fixed malleability and increased capacity | Not applicable until RevoCoin has scripts; revisit with witness commitments |
| Taproot (2021) | Flexible signatures and privacy | A future research milestone, not a near-term goal |
| Lightning (2018+) | Off-chain fast payments | Out of scope until the base chain has a mature script and peer layer |

## Release sequence

### v0.2.0 — Foundation and public surface

- Whitepaper in Bitcoin's section structure.
- Fair-launch audit: no premine, zero-value genesis output.
- Built-in block explorer with block, transaction, address, and search pages.
- JavaScript peer pull, gossip, cumulative-work fork choice, and reorganization.
- Launch demo that performs the first payment in a fresh chain.
- Documentation, license, contribution guide, and CI.

### v0.3.0 — Network and wallet maturity

- C++ peer transport with block and transaction relay.
- Chain reorganization in the C++ node using cumulative work.
- Encrypted wallets and passphrase handling in both implementations.
- JavaScript HD wallet derivation, encrypted seed storage, and address rotation.
- Read-only public explorer mode and deployment files.

### v0.4.0 — HD wallets in C++

- Domain-separated BIP32-style HD wallets in C++ with the same
  `m/44'/82'/0'/0/index` path as JavaScript.
- Passphrase-encrypted 32-byte seed storage with PBKDF2-HMAC-SHA256 and
  AES-256-GCM, plus a shared C++ wallet-encryption module.
- CLI creation, seed backup, HD-aware balance reporting, and spending across
  derived addresses with change-address rotation.
- Qt HD wallet creation, a one-click new receive address, aggregated balances,
  and HD payments.
- Fixed cross-language derivation vectors and a multi-address spend test.

### v0.5.0 — Public block relay and remote mining

- Public relay mode (`--public`, `REVOCOIN_PUBLIC=1`) in JavaScript and C++:
  GET routes and `POST /blocks` only; `POST /mine` and `POST /transactions`
  return 403.
- Per-client-IP token buckets for requests and block submissions, proxy-aware
  keys behind `--trust-proxy`, security headers, body limits, and timeouts.
- Idempotent duplicate block submission so a timed-out miner can retry safely.
- Standalone JavaScript miner (`mine --node URL`) that fetches and validates the
  chain, mines locally, retries stale tips and rate limits, and submits only the
  finished block.
- C++ remote mining over `http://` with the same retry behavior.
- Optional `--data FILE` on both miners to carry a local wallet's pending
  transactions onto the relay tip and save the updated chain.
- Deployment and mining guides covering read-only vs public relay, Cloudflare
  Tunnel, VPS reverse proxies, Docker, and operational limits.

### v0.6.0 — Public website and explorer polish

- Static GitHub Pages site in `site/` with quick start, consensus parameters,
  documentation, and an optional live `/status` panel. No third-party resources
  and no build step.
- GitHub Pages deployment workflow and a `check:site` CI guard for local assets,
  anchors, CSP, inline scripts, and ephemeral tunnel URLs.
- GET-only CORS on read-only and public nodes so a static explorer can read chain
  data; mutation responses remain outside cross-origin reads.
- Mode-aware explorer UI for public relays, read-only explorers, and local
  writable nodes, with a matching policy panel and mining or safety callout.
- Publisher defaults the repository homepage to the project's Pages URL.

### v0.6.2 — Public front door polish

- Branded 1200×630 social card and Open Graph/Twitter `summary_large_image`
  metadata with dimensions and alt text.
- Branded 404 page, sitemap, web manifest, and `robots.txt` sitemap reference.
- README badges and a live site screenshot; optional headless-browser renderer
  for both generated PNGs.
- Expanded site checks covering two pages, social metadata, PNG dimensions,
  manifest icons, sitemap, crawler rules, inline styles, and third-party assets.
- v0.6.1 was a C++ relay rate-limit reliability patch; v0.6.2 changes no chain
  or wallet behavior.

### v0.7.0 — Desktop wallet and market honesty

- A rebuilt Qt 6 wallet with Overview, Send, Receive, Activity, Address book,
  Network, and Settings pages, a dark/orange theme, and empty-wallet onboarding.
- HD and single-key wallets with passphrase management, seed backup, address
  rotation, spendable-balance checks, and payment-request URIs.
- Contact book, payment confirmation, activity details, and CSV export.
- Peer sync, best-work chain import, and transaction and block broadcast from the
  wallet. The wallet only makes outbound requests.
- An optional HTTPS market quote feed with strict parsing, a timeout, and a
  refresh interval. No feed means `—`, never a synthetic price.
- A portable Windows release ZIP built with `windeployqt`, plus updated website,
  repository metadata, and `docs/MARKET.md` with a truthful listing plan.
- Core additions: `parse_payment_request`, `make_payment_request`,
  `parse_market_quote`, and `p2p::import_chain`, with shared tests.

### v0.7.1 — One-click relay and honest payment status

- **Use public relay** button on the Qt wallet's Network page, adding the
  maintainer relay as a removable, outbound-only seed.
- Send page reports how many peers accepted a transaction, or that every peer
  rejected it and the payment stays in the local mempool until mined.
- A "New here?" block on the release page with the relay, explorer, live panel,
  and checksum warning.

### v0.7.2 — Node-view wallet fix, explorer charts, and site upgrade

- Qt wallet **Node view**: if the local chain is behind or forked from the
  connected node, balances, receive rows, activity, height, and network status
  show the node's chain, and the local chain file stays untouched.
- Explicit **Use node chain** action with an old-versus-new confirmation, a
  timestamped backup (`revocoin-chain.dat.backup-*`), and rollback on save
  failure.
- Sending and mining are disabled while Node view is active. Mining broadcasts
  every block the node is missing in order, waits for peers per block, stops if
  no peer accepts, and re-syncs.
- Demo mode no longer syncs with peers or starts sync timers.
- Explorer: server-rendered SVG charts, `/stats`, `/api/mempool`, mempool fee
  visibility, coinbase maturity pills, dependency-free QR codes, and CSV exports
  for blocks and addresses, with GET-only CORS on public and read-only nodes.
- Static site: protocol facts, explainer, live era/supply progress, issuance
  calculator and 33-era table (with the correct zero-paying genesis block),
  address lookup, copy buttons, and a 15-second status timeout with automatic
  retries and refresh on tab focus or reconnect.
- Relay operations: relay registry and checker, run-a-node guide, per-user
  scheduled watchdog and hourly health/backup tasks, and a weekly status log
  index.

### v0.7.3 - Active-chain block responses, faster sync, and a $0 site mirror

- `POST /blocks` on both relays accepts only the next block on the active tip;
  stale, side-branch, and known non-active blocks get `409 Conflict` and are not
  stored. `RevoCoin-Active-Chain` is `true` on `201` (new tip) and `200` (known
  active block), `false` on `409`, and omitted on `400`/`403`/`429`.
- Qt remote mining keeps pending local payments, builds on the peer's freshest
  tip, retries fresh-tip races and `429` rate limits, and commits the candidate
  chain only after the peer accepts the block.
- Explorer/relay peer sync polls `/status` and paginated `GET /blocks` suffix
  pages with `/chain` fallback; incremental stats, 100-row address pagination
  with full CSV/JSON exports, batched state saves, and faster secp256k1
  verification.
- Zero-dependency static site mirror (`src/static-site.js`) on loopback behind
  Funnel port `10000` (GET/HEAD only, strict CSP); the watchdog supervises
  relay, explorer, and site and polls for slow chain loads instead of using
  fixed sleeps.

### v0.7.4 - Responsive Qt wallet, cancellable mining, and faster chain replay

- Qt wallet startup loads the chain, wallet, and demo chain on a background
  worker; the window opens immediately with loading placeholders and
  chain-mutating actions stay disabled until the real chain is ready.
- Peer sync runs per-peer on background workers with paginated `GET /blocks`
  suffix pages and `/mempool` merge (`/chain` fallback), applying results
  against a chain epoch so stale snapshots are discarded.
- Mining runs on a background worker with live progress (block, hashes tried,
  hash rate, peer) and a **Stop mining** button. Stopping before a block is
  accepted leaves the chain and pending payments untouched; closing mid-mining
  saves all blocks already accepted.
- `Blockchain::mine` and `mine_remote_block` accept optional cancel and
  progress arguments (`MiningCancelled`, `RemoteMineResult::cancelled`).
  Coinbase-only blocks connect without copying the UTXO map and empty-mempool
  pruning returns early (30k-block replay measured 16.9 s to 0.35 s).
- The Qt Send page stops telling users to "open Network and click Mine 1
  block" to confirm a payment; after broadcasting it reports only whether the
  payment was broadcast or stays in the local mempool (no relay configured, or
  public relays do not accept raw transactions).

### v0.7.5 — Choose a Send node and public relay transactions

- Public relays in both implementations validate signed transactions at
  `POST /transactions`: a valid transaction returns `201`, enters the mempool,
  and is broadcast to peers; invalid or duplicate transactions return `400`.
  `POST /mine` remains local-only (`403`), and read-only explorers reject every
  `POST`.
- A separate per-client transaction rate limiter (`--tx-rate-limit`,
  `REVOCOIN_TX_RATE_LIMIT`, default `60/min`) returns `429` with `Retry-After`,
  independent of the request (`240/min`) and block (`30/min`) buckets.
- The Qt Send page adds a **Node** selector that lists every peer with its mode
  (writable node, public relay accepting transactions, or read-only). Only the
  selected node receives the signed transaction; an explicit choice is kept
  across refreshes and sends, with writable → public → other non-read-only
  preference before the user chooses. The old "Public relays do not accept raw
  transactions." message is removed; **Mine 1 block** stays on Network as an
  optional mining tool.
- Remote mining skips and reports local pending payments that are invalid on
  the relay's chain instead of aborting with "Mining failed ... pending
  transaction ... input is missing or already spent". The accepted candidate
  drops those payments from the local mempool only after the relay accepts the
  block; failed or cancelled attempts leave the caller's chain untouched. The
  Qt mining result lists each dropped txid and reason.

### v0.7.6 — Pending-locked balances and transaction size cap

- C++ and JavaScript wallets exclude coins spent by mempool transactions from
  `spendable` balance and coin selection, alongside immature coinbase rewards.
  Confirmed balances stay unchanged until a block includes the pending payment.
- Coin selection budgets 149 bytes per signed input under the 100,000-byte
  transaction limit, so one payment output plus change fits at most 670 inputs
  (33,500 RVC including fee when spending 50 RVC coinbase outputs). Insufficient
  spendable balance and too-large payments report distinct messages.
- The Qt Send page shows `Spendable`, `Locked`, and `Max one payment (incl.
  fee)`; **Max** and send prechecks respect the size cap; pending status says it
  confirms only when a block includes it, and Overview/Activity label locked
  inputs.
- Relay and explorer reads report pending locks: `GET /balance` and
  `/balance/:address` return `balance`, `spendable`, `pendingLocked`, and
  `immature`; `GET /utxos/:address` marks each coin with `pendingSpent`;
  `GET /api/address/:address` returns the same summary and annotated UTXOs. The
  static site lookup adds **Locked by pending** and a `pending spend · locked`
  pill, with a maturity-only fallback for older relays.
- C++ CLI and Qt accept `--fee 0` or an omitted fee through `parse_fee`.

### v0.7.7 — Mempool admission policy, wallet coin inspection, and mining progress

- Live proof-of-work progress for the JavaScript and C++ command-line miners:
  `mine` prints throttled progress to stderr every 5 seconds by default with
  block ordinal, height, hashes tried, and hash rate; `--progress-interval
  SECONDS` changes the cadence (fractions are allowed) and `0` disables it.
  Start, `Mined`, and `Accepted` lines stay on stdout; `mineBlock`,
  `RevoNode.mine`, and `mineRemote` accept optional progress callbacks.
- Mempool admission policy in both nodes: optional minimum fee rate
  (`--min-fee-rate N` / `REVOCOIN_MIN_FEE_RATE`, atoms per serialized byte,
  default 0); replacement by fee only when the replacement pays strictly more
  total fee than the replaced transaction and all descendants and a strictly
  higher fee rate than each; fee-rate leaf eviction at the 5,000-transaction or
  10,000,000-byte limits with transaction ancestors protected. Saved mempool
  entries and reorg rechecks bypass admission so a strict policy never blocks
  startup or a valid reorganization.
- Wallet coin inspection in both CLIs: `wallet coins` (alias `wallet utxos`)
  lists confirmed UTXOs classified `spendable`, `pending-spent`, or `immature`
  with amount, coinbase/regular type, mined height, confirmations, maturity
  height, and outpoint. HD reports scan receive indices `0..nextIndex+19` and
  add `addressIndex` and `path`. `--json` emits
  `{ wallet, height, summary: { balance, spendable, pendingSpent, immature }, coins }`.
  Pending mempool outputs are not confirmed coins and are not listed.

### v0.7.8 — Peer discovery via bootstrap seeds and address gossip (unreleased)

- Bootstrap peer lists and address gossip in both nodes: repeatable
  `--bootstrap URL` and `--bootstrap-file FILE` (one URL per line; blank lines
  and `#` comments ignored) seed peer discovery; static and bootstrap peer URLs
  are normalized and validated before listening.
- `GET /api/peers` returns `{ peers, configured, discovered }` with
  `cache-control: no-store`. Each reachable peer is asked for its peers at most
  once per minute; public HTTPS hostnames are accepted from any peer and
  plain-HTTP local-network peers only from an advertising plain-HTTP local peer.
  Learned peers stay in memory, are capped at 8 (first 64 candidates examined
  per response), deduplicate against configured/bootstrap peers, and are never
  evicted by new discoveries. Sync, broadcasts, and the peer count include
  learned peers.

Next up:

- SPV wallet using the existing Merkle proof helpers.
- Header-first synchronization and checkpoint support.
- Chain pruning and compact storage.
- Reproducible release builds and signed binaries.

### Future research

- A small, deliberately limited script system.
- Multisignature and time-locked outputs.
- Privacy experiments that are clearly labeled as experimental.
- A public test network with separate genesis and address prefix.

## Launch checklist

Code alone does not create adoption. Bitcoin's growth also required publishing,
distribution, documentation, and a community. A credible RevoCoin launch should
include:

1. Publish the repository and whitepaper under an open-source license.
2. Tag a release and attach reproducible Windows binaries.
3. Host a stable project site and link it from the repository; host any live
   explorer separately behind a read-only or public relay deployment.
4. Publish the demo command and a short "first five minutes" guide.
5. State clearly that RVC has no exchange listing or reliable market price today
   and that the software is not audited.
6. Recruit independent builders to run nodes, report bugs, and review consensus
   changes.
7. Keep consensus changes behind compatibility tests and release notes.
8. Publish the market and listing plan. Do not claim a price until a real venue,
   real depth, and real trades exist.

Popularity is not something software can guarantee. It depends on real users,
maintainers, distribution, and time. RevoCoin can be built in Bitcoin's style,
but it should not imitate Bitcoin's speculative excesses or make promises it
cannot keep. See [`LAUNCH.md`](LAUNCH.md) for a responsible release checklist,
[`MARKET.md`](MARKET.md) for the route to a real price, and
[`OUTREACH.md`](OUTREACH.md) for the operator's launch, listing, and liquidity
execution plan with outreach templates.
