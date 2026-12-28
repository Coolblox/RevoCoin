# Changelog

All notable changes to RevoCoin are documented here.

## [Unreleased]

### Added

- Peer discovery via bootstrap seeds and address gossip in both the JavaScript
  and C++ nodes:
  - `--bootstrap URL` (repeatable) and `--bootstrap-file FILE` (one peer base
    URL per line; blank lines and `#` comments are ignored) seed peer
    discovery. Static `--peer` and bootstrap URLs are validated and normalized
    to `http://host[:port]` or `https://host[:port]` with no credentials, path,
    query, or fragment; invalid values fail before the node starts listening.
  - `GET /api/peers` now returns `{ peers, configured, discovered }` with
    `cache-control: no-store`, listing configured and bootstrap peers first,
    followed by learned peers.
  - Reachable peers are asked for `GET /api/peers` at most once per minute.
    Public HTTPS hostnames are learned from any peer; plain-HTTP local-network
    addresses (`localhost`, `[::1]`, `*.localhost`, `*.local`, and loopback or
    private `10/8`, `172.16/12`, `192.168/16` IPv4) only from an advertising
    peer that is itself plain-HTTP local. IP literals, public plain-HTTP
    addresses, and `.internal`, `.lan`, `.home`, and `.arpa` names are never
    learned through gossip.
  - Learned peers are kept in memory only and capped at 8 (at most the first
    64 candidates in a response are considered). They are deduplicated against
    configured and bootstrap peers, never displace them, and are forgotten on
    restart. Sync, block and transaction broadcasts, and the peer count include
    learned peers.

## [0.7.7] - 2026-12-28

### Added

- Live proof-of-work progress for the JavaScript and C++ command-line miners.
  `mine` (local and `--node`) prints throttled progress to stderr every 5
  seconds by default with block ordinal, height, hashes tried, and hash rate;
  stdout keeps the existing start, `Mined`, and `Accepted` lines.
  `--progress-interval SECONDS` changes the cadence (fractions are allowed) and
  `0` disables it. `mineBlock`, `RevoNode.mine`, and `mineRemote` accept
  optional progress callbacks (reported every 8,192 hashes and at solve); the
  Qt wallet's existing progress behavior is unchanged.
- Mempool admission policy in the JavaScript and C++ nodes:
  - an optional minimum fee rate, `--min-fee-rate N` or
    `REVOCOIN_MIN_FEE_RATE`, in atoms per serialized byte (integer `0` to
    `2100000000000000`, default `0`, so zero-fee transactions are still
    accepted while there is room);
  - replacement by fee: a transaction spending an outpoint already spent by a
    pending transaction replaces that transaction and all of its descendants
    only when its total fee strictly exceeds their combined fees and its fee
    rate strictly exceeds each replaced transaction's fee rate;
  - fee-rate eviction when the 5,000-transaction or 10,000,000-byte limit
    would be exceeded: lowest-fee-rate childless leaves are evicted first
    (oldest first on a tie), ancestors of the incoming transaction are never
    evicted, the new fee rate must strictly exceed every evicted leaf's rate,
    and all removals are committed only if every check passes.

  Saved mempool entries and transactions rechecked after a chain
  reorganization bypass these admission checks so a strict policy never blocks
  startup or a valid reorganization. `RevoNode` accepts `minFeeRate`,
  `maxMempoolTransactions`, and `maxMempoolBytes`; C++ adds `MempoolPolicy` to
  `Blockchain` construction and `Blockchain::load`.
- Wallet coin inspection in both CLIs: `wallet coins` (alias `wallet utxos`)
  lists confirmed UTXOs owned by a wallet with state `spendable`,
  `pending-spent`, or `immature`, plus amount, coinbase/regular type, mined
  height, confirmations, transaction outpoint, and maturity height for
  immature rewards. HD reports scan the same receive window as `wallet info`
  and spending (indices `0..nextIndex+19`) and add each coin's receive index
  and derivation path. `--json` emits
  `{ wallet, height, summary: { balance, spendable, pendingSpent, immature }, coins }`.
  Coins already used by a mempool transaction are shown as `pending-spent`;
  pending mempool outputs are not confirmed coins and are not listed. Adds
  `inspectWalletCoins`, `hdWalletCoins`, and `formatWalletCoinReport` in
  JavaScript and `inspect_wallet_coins`, `hd_wallet_coins`,
  `wallet_account_json`, and `format_wallet_account` in C++.

## [0.7.6] - 2026-12-25

### Added

- Pending-aware wallet accounting in the C++ and JavaScript implementations:
  `spendable` balance now excludes coins already used as inputs by a mempool
  transaction, in addition to immature coinbase rewards. The confirmed balance
  and pending transaction are unchanged; the inputs stay locked until a block
  includes the payment.
- Conservative transaction size budgeting for coin selection. A signed input is
  budgeted at 149 bytes (including a 72-byte signature ceiling) under the
  100,000-byte transaction limit, so one payment output plus change fits at most
  670 inputs. With 50 RVC coinbase outputs the largest single payment is
  33,500 RVC including fee. C++ adds `max_transaction_inputs` and
  `max_single_transaction_value`; JavaScript adds the matching
  `maxTransactionInputs` and `maxSingleTransactionValue` helpers.
- Pending-lock fields on relay and explorer JSON: `GET /balance` and
  `GET /balance/:address` return `balance`, `spendable`, `pendingLocked`, and
  `immature`; each `GET /utxos/:address` coin includes `pendingSpent`; and
  `GET /api/address/:address` returns the same summary with annotated UTXOs. The
  JavaScript explorer address page and the static site lookup display the
  pending lock.
- **Locked by pending** stat and `pending spend · locked` pill in the static
  site's address lookup. The lookup prefers the relay's pending-aware fields and
  falls back to maturity-only spendable against older relays.
- C++ `parse_fee` helper: `--fee 0`, `--fee 0.0`, and an omitted `--fee` are
  accepted as a zero fee in the CLI and Qt Send page, matching the JavaScript
  CLI. Payment amounts still must be positive.

### Changed

- Coin selection stops at the size-capped input count and reports insufficient
  `spendable` balance separately from a payment that does not fit in one
  transaction. Errors name the spendable amount or the maximum single payment
  (including fee) instead of failing only after signing with a raw size error.
- The Qt Send page shows `Spendable`, `Max one payment (incl. fee)`, and a
  `Locked` line for pending payments or immature coinbase rewards. **Max** fills
  the amount from the size-capped total minus the fee, and the send precheck
  blocks amounts over either limit before broadcast.
- Qt Overview and Activity distinguish pending inputs from spendable coins.
  Pending payment status reads `Pending, not confirmed yet` and explains that
  the inputs are already deducted from `Spendable`; it confirms only when a
  miner includes the payment in a block. Transaction details label pending
  entries as `Pending in mempool — not confirmed; inputs locked out of
  Spendable`.
- The C++ CLI `wallet info` and `balance` commands print
  `Max single payment (incl. fee)`, and the JavaScript CLI's `wallet info`
  summary prints the same size-capped maximum for single-key and HD wallets.
- `src/core.js` and `cpp/include/revocoin/wallet.hpp` share the same size budget
  constants (`TX_BASE_BYTES = 16`, `TX_OUTPUT_BYTES = 28`,
  `MAX_SIGNED_INPUT_BYTES = 149`).

### Fixed

- Fixed the stuck send state where pending payments' inputs were still counted
  as spendable, letting a new payment reuse locked coins or try to build a
  transaction over the 100,000-byte limit.
- Pending payments no longer produce a misleading spendable balance: the wallet
  keeps showing the confirmed balance, deducts pending-spent inputs from
  Spendable, and keeps the payment pending until a block includes it.
- The C++ CLI no longer rejects an explicit zero fee with
  `amount is out of range`.
- Version bumped to 0.7.6 in `CMakeLists.txt`, `package.json`, and the C++/Qt
  version strings.

### Tests

- C++ `core_tests.cpp` covers pending-spend locking and recovery, HD pending
  locking, the 670-input/33,500 RVC size cap, exact maximum payments, distinct
  insufficient-balance and too-large errors, zero-fee parsing, and pending-aware
  `/balance/:address` and `/utxos/:address` responses from a public relay.
- JavaScript `test/core.test.js` and `test/hd.test.js` cover pending-spend
  locking, no reuse of locked inputs, recovery after confirmation, size-capped
  selection, and HD wallet summaries. `test/server.test.js` and
  `test/public.test.js` cover pending-lock API fields and endpoint shapes in
  both the JavaScript and C++ relays.
- `site/app.js` lookup logic was syntax-checked and `node scripts/check-site.mjs`
  passes with the fifth lookup stat.

## [0.7.5] - 2026-12-23

### Added

- Public relays accept validated signed transactions at `POST /transactions`
  in both the C++ and JavaScript implementations. A valid transaction returns
  `201` with `txId` and `txIdDisplay`, enters the mempool, and is broadcast to
  peers; invalid or duplicate transactions return `400`.
- A separate per-client transaction rate limiter on public relays:
  `--tx-rate-limit` / `REVOCOIN_TX_RATE_LIMIT` (default `60` per minute),
  returning `429` with `Retry-After`. The request (`240/min`) and block
  (`30/min`) buckets remain independent.
- A **Node** selector on the Qt wallet's Send page. The selected peer is the
  only recipient of the signed transaction; the list labels writable nodes and
  public relays as accepting transactions and read-only nodes as unable to.
- `RemoteMineResult::pending_dropped` and `RemoteMineResult::dropped` list local
  pending transactions that are invalid on the relay's chain and were left out
  of the accepted candidate.

### Changed

- Public relays now validate `POST /transactions` instead of returning `403`;
  `POST /mine` remains local-only (`403`), and read-only explorers still reject
  every `POST`.
- The Qt Send page no longer says "Public relays do not accept raw transactions."
  or tells users to mine a block to confirm a payment. Public relays are labeled
  as accepting transactions, and a payment waits in the selected relay's mempool
  until a miner includes it.
- Before the user picks a Send node, the wallet prefers a writable node, then a
  public relay, then another non-read-only node. An explicit selection is kept
  across refreshes and sends.
- Remote mining skips and reports stale or conflicting local pending payments
  instead of aborting with "Mining failed ... pending transaction ... input is
  missing or already spent". The accepted candidate drops those payments from
  the local mempool only after the relay accepts the block; failed or cancelled
  attempts leave the local chain untouched.
- Qt mining results warn which pending txids were dropped and why.
- Version bumped to 0.7.5 in `CMakeLists.txt`, `package.json`, and the Qt
  version strings.

### Fixed

- The C++ CLI help banner now reports the release version (`0.7.5`) instead
  of the stale `0.5.0` literal.
- Mining against a relay no longer fails because a local pending payment became
  invalid on the relay's chain (for example, after a conflicting spend was
  confirmed elsewhere).
- Sending from Qt no longer broadcasts a transaction to every configured peer;
  only the selected node receives it.

### Tests

- C++ `core_tests.cpp` covers public `POST /transactions` validation,
  `201`/`400`/`429`, independent rate-limit buckets, `/mine` rejection, and
  remote mining dropping a conflicting pending transaction while leaving the
  caller's local chain untouched.
- JavaScript `test/public.test.js` covers public transaction validation and
  rate limits, the public banner wording, C++ relay transaction broadcast to a
  JavaScript peer, and confirmation plus remote mining afterward.
- Verified with Windows UI Automation: the default writable node sent only to
  the writable node; an explicitly selected public relay sent only to the public
  relay; both were labeled as accepting transactions; no stale blocks-only or
  mine-to-confirm text remained.

## [0.7.4] - 2026-12-22

### Added

- Optional cancellation and progress reporting on `Blockchain::mine`: it accepts
  an atomic cancel flag and a progress callback, checks cancellation every
  8,192 hashes, and throws `MiningCancelled` without modifying the chain.
  Existing calls with only a miner address keep working.
- Optional cancellation and progress reporting on `mine_remote_block`:
  `RemoteMineResult::cancelled` is set when the flag is tripped between
  attempts, during retry sleeps, or inside proof-of-work, and the caller's
  chain stays untouched.
- Qt wallet **Stop mining** button and a live progress line showing the block
  number, hashes tried, hash rate, and peer.
- C++ tests `cancellable mining` and `coinbase fast path keeps validation` in
  `cpp/tests/core_tests.cpp`.

### Changed

- Qt wallet startup loads and validates the chain, loads the wallet, and
  prepares the demo chain on a background `StartupJob` worker. The window opens
  immediately with loading placeholders, and chain-mutating actions stay
  disabled until the real chain is in place.
- Qt peer sync runs one background `SyncJob` per peer: paginated
  `GET /blocks?from=N&limit=500` suffix fetch plus `/mempool` merge, with the
  full `/chain` decoder as fallback for forks and older relays. Results are
  applied on the GUI thread against a chain epoch, and stale results are
  discarded instead of overwriting newer state.
- Qt mining runs on a background `MineJob` worker. Starting mining cancels any
  sync in flight; Sync, Check peers, the miner buttons, and sending are
  disabled while mining. Closing the window cancels and waits for the worker,
  then saves all blocks already accepted.
- The Qt Send page no longer tells users to "open Network and click Mine 1
  block" to confirm a payment. If no relay is configured or no peer accepts
  the transaction, the status says the payment stays in the local mempool and
  that public relays do not accept raw transactions.
- `Blockchain::connect_block` applies coinbase-only blocks directly instead of
  copying the whole UTXO map per block, and `Blockchain::prune_mempool` returns
  immediately when the mempool is empty.
- Version bumped to 0.7.4 in `CMakeLists.txt`, `package.json`, and the Qt
  version strings.

### Fixed

- The Qt wallet no longer stops responding during startup chain load, wallet
  unlock, demo preparation, peer sync, or mining.
- Stopping mining before any block is accepted leaves the chain and pending
  payments unchanged and reports "Mining stopped" instead of an error dialog;
  stopping after some blocks were accepted keeps those blocks.
- Closing the Qt wallet while mining no longer loses blocks that were already
  accepted.

### Tests

- C++ `core_tests.cpp` covers progress callbacks, pre-set and mid-search
  cancellation, leaving the chain untouched on cancel, cancelling remote
  mining, and validation of the coinbase fast path.
- Verified on the maintainer PC with Windows UI Automation: startup auto-sync
  from height 30,288 updated and matched the relay; live mining showed updating
  progress while the process stayed responsive; **Stop mining** stopped within
  0.4 s with height unchanged; demo **Mine 1 block** completed in about 0.25 s
  with the "Block mined" dialog; closing while block 10 of 100 was in progress
  saved exactly the 9 accepted blocks (height 204 → 213).

## [0.7.3] - 2026-12-21

### Added

- `RevoCoin-Active-Chain` response header on `POST /blocks`: `true` on
  `201 Created` (new active tip) and `200 OK` (known active block, including an
  earlier block that has since been extended), and `false` on `409 Conflict`
  (stale, side-branch, or known non-active block). Other error responses do not
  carry the header.
- Paginated `GET /blocks?from=N&limit=M` on the C++ relay, matching the
  JavaScript relay's JSON shape. The JSON relay syncs peer suffixes through it
  and falls back to `/chain` for forks and older relays.
- `src/static-site.js` and `test/static-site.test.js`: a zero-dependency
  loopback static server for `site/` (GET/HEAD only, strict CSP header, no
  directory listing, traversal, encoded-separator, or symlink escape). The
  watchdog mirrors it through Tailscale Funnel port `10000`.
- `src/saver.js` and `test/saver.test.js`: compact node-state snapshots with
  batched scheduled writes and a synchronous shutdown flush.
- C++ `remote_mine` helper and tests for mining against a live peer without
  losing pending local payments.

### Changed

- `POST /blocks` on both relays now accepts only the next block on the active
  tip. A block naming another parent, or a known block that is not active, is
  rejected with `409 Conflict` and `"block does not extend the best chain"` and
  is not stored as a side branch. The JavaScript relay now also reports a known
  non-active block as `409`.
- Qt wallet remote mining builds on the configured peer's freshest tip, carries
  local pending payments into the mined block, retries `400`/`409` races and
  `429` rate limits, and commits its candidate chain only after the peer accepts
  the block. The UI reports how many pending payments the accepted block
  confirmed.
- Explorer/relay peer sync polls `/status`, fetches only missing suffix blocks,
  updates statistics incrementally, and pages busy address tables at 100 rows
  per page while CSV/JSON exports keep every entry.
- JavaScript secp256k1 verification uses Jacobian coordinates and fixed-window
  tables, and coinbase-only blocks validate in place without copying the full
  UTXO map.
- The relay watchdog checks relay, explorer, and static site every 30 seconds
  and polls for listeners with `Wait-Port` (90s, 45s, 15s) instead of fixed
  sleeps, avoiding duplicate launches after a slow chain load. Health logs now
  include `site=up|down`, and the stop script also stops the static site mirror.
- `docs/FREE.md`, `README.md`, and `docs/MINING.md` document the site mirror and
  the `POST /blocks` conflict/header behavior.

### Fixed

- A pending wallet payment is no longer dropped when remote mining races another
  miner's block: stale-tip responses are retried from a fresh copy and the local
  chain stays intact if no peer accepts the block.
- A known non-active block submitted to either relay is no longer reported as
  accepted; it is rejected as a conflict with `RevoCoin-Active-Chain: false`.
- The watchdog no longer logs a false "relay did not come up" warning or starts
  a duplicate relay when loading the chain takes longer than 20 seconds.

### Tests

- New `test/static-site.test.js` (9 tests) and `test/saver.test.js`; expanded
  `test/public.test.js`, `test/p2p.test.js`, `test/server.test.js`,
  `test/explorer.test.js`, and C++ `core_tests.cpp` coverage for active-chain
  headers, stale/side-branch conflicts, active ancestors, suffix sync, batched
  saves, and remote mining with pending payments.

## [0.7.2] - 2026-12-18

### Added

- A relay registry at `docs/relays.json`, a Node-only checker at
  `scripts/check-relays.mjs`, and an offline test in `test/relays.test.js`. The
  checker fetches every relay's `/status`, compares the genesis hash, and
  reports height, mode, and mempool; `--strict` turns an offline relay into a
  failure.
- `docs/NODES.md`: how to run a node instead of renting a VPS, verify it against
  the pinned genesis, announce it in the registry, and what not to do.
- `scripts/install-relay-task.ps1`: per-user Scheduled Tasks that start the
  relay watchdog at sign-in, repeat every minute, and need no Administrator
  prompt. It also registers the hourly health task; `-HealthOnly` adds just the
  health task without touching a running watchdog, and `-Uninstall` removes both.
- `scripts/relay-health.ps1` and the `RevoCoin Relay Health` task: an hourly
  loopback check of the relay's `/status`, the explorer index, and free disk
  space, logged to `data/free-relay/relay-health.log`. It keeps one local copy
  per day of `relay-chain.dat` in `data/free-relay/backups/` for 14 days.
- `docs/STATUS.md`: an index of the weekly public status logs published in
  GitHub Discussions (first log: Discussion #4, 2026-12-17).
- Built-in explorer upgrade (`src/explorer.js`, `src/qr.js`): `/stats` and
  `/api/mempool` JSON, server-rendered SVG issuance and activity charts,
  mempool fee visibility, coinbase maturity pills, dependency-free address QR
  codes, richer block and transaction JSON, and CSV exports at
  `/export/blocks.csv`, `/export/block/<height>.csv`, and
  `/export/address/<address>.csv`.
- GET-only CORS headers on read-only and public nodes so the static site and
  other read-only clients can fetch explorer data.
- Static site additions: protocol facts strip, four-step explainer with a labeled
  illustrative diagram, live era and supply progress, schedule chart, issuance
  calculator with presets and a 33-era table, address checksum validator and
  UTXO lookup, and copy buttons.
- Qt wallet **Node view** with a clear fork notice and an explicit **Use node
  chain** action, plus a hidden `--screenshot` mode used to verify pages on
  copied profiles.

### Changed

- `free-relay.ps1` keeps the relay's output in `data/free-relay/relay.log` and
  logs the exit code, so a hidden relay that stops leaves evidence.
- `free-relay-stop.cmd` now disables both Scheduled Tasks before stopping the
  processes, so the watchdog does not start them again a minute later.
- Qt wallet: when the local chain is behind or forked from the connected node,
  balances, spendable amount, receive rows, activity, height, and network status
  show the node's chain and are marked **Node view**. The local chain file is
  never discarded silently; sending and mining are disabled until the user
  confirms **Use node chain**, which writes a timestamped
  `revocoin-chain.dat.backup-*` copy first and rolls back on save failure.
- Qt wallet mining now queues every block the node is missing, broadcasts them
  in order, waits for peers per block, stops if no peer accepts, and re-syncs.
- Demo mode no longer syncs with peers or starts sync timers; it labels network
  sync as disabled and shows peers as Off.
- Static site status fetch now times out after 15 seconds, shows a
  **Connecting...** state, retries after 2 seconds and then 5 seconds, and
  refreshes when the tab becomes visible or the browser reconnects.
- The site's issuance calculator now counts block 0 as paying zero, matching the
  node: era 0 pays 209,999 blocks and total spendable issuance is
  20,999,949.9769 RVC.

### Fixed

- The Qt wallet no longer shows coins from a forked or stale local chain as if
  they existed on the node.

### Tests

- New `test/explorer.test.js` and `test/qr.test.js`, and expanded
  `test/server.test.js` coverage for stats, mempool, charts, QR codes, CSV
  exports, and GET-only CORS on public and read-only nodes.

## [0.7.1] — 2026-12-15

### Added

- `docs/FREE.md` and `scripts/free-relay.ps1` / `scripts/free-relay.cmd`: a
  zero-cost public relay path using Tailscale Funnel on hardware you already
  own, plus Oracle Always Free and other no-cost options.
- `scripts/free-relay-autostart.cmd` and `scripts/free-relay-stop.cmd`: one-time
  Task Scheduler setup so the Windows relay starts at sign-in, and a clean way
  to stop it.
- `scripts/relay-watchdog.ps1`: a $0 supervisor that checks the relay and the
  read-only explorer every 30 seconds and restarts whatever exits, logging to
  `data/free-relay/relay-watchdog.log`.
- A public read-only HTML explorer: the JavaScript node in `--read-only` mode on
  loopback `28445`, synced from the relay and published on Funnel port 8443.
  Every POST route returns 403. `docs/FREE.md` documents the setup and the
  watchdog keeps both processes alive from one sign-in entry.
- `docs/START-HERE.md`: the newcomer path from wallet download to a first mined
  block, with the live relay, the public explorer, seed-backup rules, coinbase
  maturity, and honest limits.
- `docs/ANNOUNCE.md`: ready-to-post launch copy for Bitcoin Talk, Reddit, X,
  Discord, and GitHub, plus a weekly update template and a "do not say" list.
- The website now links the wallet download, the start-here guide, and the live
  network panel from the hero, navigation, and documentation grid. The README
  carries a Shields.io chain-height badge that reads the public relay.
- A $0 launch and listing budget rule in `docs/OUTREACH.md`; no paid listing,
  market-making deposit, or guaranteed volume is required to start.
- A **Use public relay** button on the Qt wallet's Network page. It adds the
  maintainer's relay as a convenience seed in one click; the relay remains
  removable and replaceable.

### Changed

- The Qt Send page now reports what actually happened to a transaction. If every
  configured peer rejects it — as a public relay does for raw transactions — the
  wallet says the payment is in the local mempool and tells the user to mine one
  block, instead of claiming it was broadcast.
- The README, website, mining guide, deployment guide, and market plan now point
  to the free relay path and explain its limits.

## [0.7.0] — 2026-12-14

### Added

- A rebuilt Qt 6 desktop wallet with a dark/orange theme, sidebar navigation,
  and Overview, Send, Receive, Activity, Address book, Network, and Settings
  pages. Empty profiles get a create-or-import onboarding banner.
- HD and single-key wallet flows in the wallet: create, import a seed, back up
  the seed or private key, set or remove a passphrase, and rotate receive
  addresses.
- Payment request URIs in `revocoin:<address>?amount=…&label=…` form, with
  `parse_payment_request` and `make_payment_request` in the C++ core and a
  matching Receive page.
- Contacts, payment confirmation, fee control, spendable-balance checks,
  activity details, and activity CSV export.
- Peer sync, best-work chain import, and transaction and block broadcast from the
  wallet, using the new `p2p::import_chain` / `ChainImport` core API. The wallet
  only makes outbound requests.
- An optional market price feed in Settings. It reads one HTTPS JSON quote,
  accepts direct or CoinGecko-style responses through `parse_market_quote`,
  refreshes every five minutes, and shows `—` when no feed is configured. It
  never synthesizes a price or volume.
- `docs/MARKET.md`: the honest route to a real price, covering venues, two-sided
  markets, liquidity, custody, compliance, listing requirements, metrics, and
  red flags.
- `docs/OUTREACH.md`: the operator's launch, listing, and liquidity execution
  plan, with exchange, announcement, merchant, and OTC templates.
- A portable Windows Qt ZIP built with `windeployqt` by the release publisher,
  with checksums for every uploaded asset.
- `--demo`, `--page`, `--data-dir`, `--screenshot`, and `--screenshot-delay`
  command-line options for isolated profiles, documentation screenshots, and
  repeatable UI checks.

### Changed

- The project is now described as an independent, fair-launch proof-of-work
  currency rather than an educational chain with no monetary value. The copy is
  explicit that there is no exchange listing, market maker, or reliable market
  price today, and that the software has not been audited.
- The README, website, 404 page, whitepaper, roadmap, launch kit, mining guide,
  deployment guide, GitHub listing kit, and package metadata were reconciled with
  that positioning.
- The website adds wallet and market documentation cards, a desktop-wallet
  feature, a market-feed feature, and a refreshed social card.
- The release publisher builds the Qt wallet when Qt is available, updates the
  repository description and topics, and uploads the portable ZIP instead of a
  bare Qt executable.
- Version bumped to `0.7.0`. No genesis, consensus, address, wire-protocol, or
  wallet-format changes.

## [0.6.2] — 2026-12-14

### Added

- A branded 1200×630 social card at `site/social-card.png`, wired into Open
  Graph and Twitter `summary_large_image` metadata with dimensions and alt text.
- A branded `site/404.html` with `noindex`, a lookup terminal, and links back to
  the homepage, run instructions, whitepaper, and releases.
- `site/sitemap.xml`, `site/manifest.webmanifest`, and a sitemap reference in
  `site/robots.txt`.
- `npm run assets`, an optional headless-browser renderer for the social card
  and the README screenshot. The generated PNGs are committed, so CI needs no
  browser.
- CI, Pages, latest-release, and license badges plus a website screenshot in
  `README.md`.

### Changed

- `scripts/check-site.mjs` now checks both pages, the social image and its PNG
  dimensions, the 404 page, manifest, sitemap, robots metadata, inline style
  attributes, third-party resources, and the existing CSP and relay guarantees.
- The homepage description and social copy are tighter, and the page links to
  its web manifest.
- `docs/GITHUB.md` points at the generated social card for the repository's
  social preview.

### Version

- Version bumped to `0.6.2`. No chain, wallet, address, or protocol changes.

## [0.6.1] — 2026-12-13

### Fixed

- The C++ public relay now enforces mutation rate limits inside its route
  handlers, after cpp-httplib has read the POST body. Sending a 429 from the
  pre-routing handler closed the socket with unread data, and Windows could
  reset the connection before the client read the response. Rate-limited
  miners now reliably receive `429` with `Retry-After`.
- The C++ public-relay test pins a forwarded client identity, uses a fresh
  connection for each submission, and reports the transport error and relay
  state if a response is lost.

### Changed

- Version bumped to `0.6.1`.

## [0.6.0] — 2026-12-12

### Added

- A stable static website in `site/`, deployed to GitHub Pages by
  `.github/workflows/pages.yml`: quick start, consensus parameters, live-network
  panel, documentation links, and an honest no-value disclaimer. It loads no
  third-party resources and needs no build step.
- An optional live-network panel. Set `relay` in `site/config.js` (or append
  `?relay=https://relay.example.com`) to read a public relay's `GET /status`.
  With no relay configured, the page stays explicitly static.
- GET-only CORS on read-only and public nodes in both implementations:
  `Access-Control-Allow-Origin: *` is sent on GET responses so a static explorer
  can read chain data. Mutation responses do not carry the header.
- `Cache-Control: no-store` on `/health` and `/status` in both implementations.
- `scripts/check-site.mjs` and an `npm run check:site` script: verifies local
  assets, anchors, IDs used by the live panel, the meta CSP, no inline scripts,
  no ephemeral tunnel hosts, and an empty default relay.
- Static-site checks in CI.

### Changed

- The explorer is mode-aware: public, read-only, and writable nodes show a
  matching banner, node-policy metadata, and a mode-specific mining or safety
  callout. Public relays show a ready-to-run remote-mining command.
- Explorer tables are horizontally scrollable on small screens, with clearer
  hover states, focus styles, an inline favicon, and a stable footer.
- The explorer links to the project website, GitHub, whitepaper, mining guide,
  and security policy.
- The GitHub publisher now defaults the repository homepage to the project's
  GitHub Pages URL (`https://<owner>.github.io/<repo>/`) and supports
  `--no-homepage`. `REVOCOIN_HOMEPAGE` remains an override.
- README, deployment, mining, and GitHub listing docs describe the static site,
  Pages deployment, CORS behavior, and the publisher's homepage default.
- Version bumped to `0.6.0`.

### Security

- CORS is limited to GET. Public and read-only nodes still accept no
  cross-origin mutations, hold no wallet, and send no credentials.
- The site's Content Security Policy allows scripts and styles only from its own
  origin and network reads only over HTTPS (plus loopback HTTP for development).
- A static page cannot expose a node: there is no server-side component, no
  wallet connection, and no writable endpoint.

## [0.5.0] — 2026-12-12

### Added

- Public block relay mode in both implementations: `--public` /
  `REVOCOIN_PUBLIC=1` serves the explorer and JSON API, accepts validated
  `POST /blocks`, and returns `403` for `POST /mine` and `POST /transactions`.
  The relay host holds no wallet or private key.
- Per-client-IP token buckets in public mode: 240 requests/minute and 30 block
  submissions/minute by default, with `--rate-limit`, `--block-rate-limit`, and
  `0` to disable. Bucket tables are bounded in memory.
- `--trust-proxy` / `REVOCOIN_TRUST_PROXY=1` for `CF-Connecting-IP` and
  `X-Forwarded-For` rate-limit keys behind a tunnel or reverse proxy.
- Security headers, an 8 MB request body limit, request and keep-alive
  timeouts, and idempotent duplicate block submissions on the public relay.
- Standalone JavaScript miner: `mine --node URL --address ADDR [--blocks N]
  [--interval S]`. It fetches `/chain`, replays and validates it locally, mines,
  and submits only the finished block. Stale-tip and `429` responses retry with
  a fresh chain.
- C++ remote miner: `mine --node URL` over plain HTTP with the same retry
  behavior, plus explicit guidance when an `https://` relay is requested from a
  build without TLS.
- Optional `--data FILE` on both remote miners: pending transactions from a
  local chain are carried onto the relay's tip, and the accepted chain is saved
  back to the local file.
- `/health` and `/status` now report `mode`, `public`, and `readOnly` in both
  implementations.
- `docs/MINING.md` with relay operation, remote mining, transaction workflow,
  Cloudflare Tunnel setup, and limits; `docs/DEPLOY.md` rewritten for the
  read-only and public-relay deployment policies.
- Tests for public-route policy, rate limiting, proxy headers, duplicate blocks,
  remote mining, local mempool carry-over, CLI mining, and the C++ relay.

### Changed

- `POST /blocks` treats a known block as success (`200`, `known: true`) instead
  of a validation error.
- Docker documentation now distinguishes the default read-only image from an
  opt-in public relay (`REVOCOIN_READ_ONLY=0` plus `REVOCOIN_PUBLIC=1`).
- Version bumped to `0.5.0`.

### Security

- Public mode never exposes a writable node: mining and transaction submission
  remain local, and only finished blocks cross the public boundary.
- Rate limiting and proxy handling are documented as an abuse brake, not a
  complete denial-of-service defense.

## [0.4.0] — 2026-12-12

### Added

- C++ HD wallets using the same domain-separated, BIP32-style derivation as the
  JavaScript implementation: `m/44'/82'/0'/0/index`, coin type `0x52`.
- `wallet create --hd [--seed HEX]`, `wallet seed`, HD-aware `wallet info`, and
  HD spending that selects coins across the receive chain and rotates change to
  a fresh address.
- Passphrase-encrypted HD seed storage using PBKDF2-HMAC-SHA256 and
  AES-256-GCM, with the same atomic replacement and legacy-file handling as the
  single-key wallet.
- Qt wallet support for creating HD wallets, deriving new receive addresses with
  a button, aggregating balances across the receive chain, and spending from any
  derived address.
- HMAC-SHA512, secp256k1 tweak-add, and OS randomness helpers in the C++ crypto
  layer, plus a fixed C++/JavaScript HD derivation vector and a multi-address
  spending test.

### Changed

- Single-key and HD wallet files now share one audited encryption module.
- Version bumped to `0.4.0`.

## [0.3.0] — 2026-12-11

### Added

- C++ peer transport over HTTP/JSON with the same routes as the JavaScript node:
  `/status`, `/chain`, `/mempool`, `/balance/:address`, `/utxos/:address`, and
  `POST /transactions`, `/blocks`, and `/mine`.
- `revocoin start` command with `--host`, `--port`, repeatable `--peer`, and
  `--read-only`.
- C++ chain pull, block and transaction gossip, cumulative-work fork choice, and
  reorganization. The winning branch is fully replayed before the active state
  is replaced; validated side branches are retained in memory.
- Shared C++/JavaScript wire codec for blocks and transactions and an automated
  two-node cross-language sync test (`test/p2p.test.js`).
- Read-only public explorer mode: `--read-only`, `REVOCOIN_READ_ONLY=1`,
  `GET /health`, `--host`, and `HOST`/`PORT` environment variables.
- Dockerfile, `.dockerignore`, `render.yaml`, and `docs/DEPLOY.md` with Docker,
  Render, TLS reverse-proxy, and Cloudflare Tunnel guidance.
- Passphrase-encrypted JavaScript wallets using scrypt
  (`N=32768, r=8, p=1`) and AES-256-GCM, with legacy plaintext wallets still
  readable. New `wallet encrypt` command.
- Passphrase-encrypted C++ wallets using PBKDF2-HMAC-SHA256 (600,000
  iterations), a 128-bit salt, and AES-256-GCM with a 128-bit tag. Wallet files
  are replaced atomically, `wallet encrypt` upgrades v1 files, and the Qt wallet
  prompts for the passphrase. Legacy v1 plaintext files remain readable.
- BIP32-style HD wallets with a RevoCoin-specific seed domain and coin type
  `0x52` (`m/44'/82'/0'/0`), encrypted seed storage, address rotation, and
  `wallet hd-create`, `derive`, and `addresses` commands.
- `demo --out FILE` to save a fresh demo chain for the explorer.
- C++ tests for the JSON wire format, two-node HTTP synchronization, gossip, and
  read-only enforcement.

### Changed

- The C++ node now uses `cpp-httplib` v0.18.3, `nlohmann/json` v3.11.3, and
  `mbedTLS` v3.6.8 (wallet cryptography only) in addition to `libsecp256k1`
  v0.7.1.
- Equal-work side branches no longer replace the active tip; only strictly more
  cumulative work triggers a reorganization.
- HD payments derive change on the next receive index and update `nextIndex`
  after a successful send.
- Version bumped to `0.3.0` across CMake, `package.json`, the whitepaper, and the
  documentation.

### Fixed

- The JavaScript node's read-only mode rejects every POST route before parsing
  or mutating state.
- Read-only explorer deployments never expose mining or transaction submission.
- HD spending works across coins received at multiple derived addresses.

## [0.2.0] — 2026-12-11

### Added

- RevoCoin whitepaper in Bitcoin's section structure (`docs/WHITEPAPER.md`).
- Bitcoin-style roadmap and launch checklist (`docs/ROADMAP.md`).
- Built-in HTML block explorer with block, transaction, address, and search
  pages.
- JSON explorer endpoints: `/api/block/:id`, `/api/tx/:id`,
  `/api/address/:address`, and `/api/peers`.
- JavaScript peer synchronization: static peers, full-chain pull, transaction
  and block gossip, cumulative-work fork choice, and chain reorganization.
- `demo` command that mines a mature reward, makes the first payment, confirms
  it, and verifies the chain without touching persisted data.
- Multiple `--peer` support for the JavaScript node.
- MIT license, contribution guide, and changelog.

### Changed

- The JavaScript node now revalidates pending transactions after a
  reorganization and drops conflicts.
- Explorer lookups accept block heights, both hash display orders, both
  transaction-id display orders, and RevoCoin addresses.
- The local HTTP body limit remains 8,000,000 bytes to accommodate maximum-size
  blocks encoded as JSON hex.
- README now covers the whitepaper, explorer, demo, peer sync, and honest
  limitations.

### Fixed

- Coinbase maturity checks cannot underflow on malformed UTXO heights.
- Base58 encoding and decoding round-trip empty and leading-zero byte strings.
- Pure-BigInt secp256k1 signing and verification match the C++ libsecp256k1
  implementation byte for byte.
- Duplicate transactions are rejected instead of silently accepted.
- Mempool mining fees are counted correctly when transactions are selected.

## [0.1.0] — 2026-12-11

### Added

- C++20 node with SHA-256, RIPEMD-160, Base58Check, secp256k1 keys, and
  low-S deterministic ECDSA.
- UTXO chain, proof-of-work, Merkle roots, retargeting, halving issuance,
  fees, and coinbase maturity.
- C++ CLI, self-test, unit tests, and Qt desktop wallet.
- JavaScript reference implementation with byte-compatible consensus.
- Local HTTP JSON transport and CLI.
- C++/JavaScript compatibility tests.
