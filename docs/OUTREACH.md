# Launch, listing, and liquidity execution plan

This is the operator-facing checklist for turning the v0.7.6 release into real
usage and, eventually, a real market price. It contains no promises and no
growth hacks. Every step below can be done honestly, and every template is
written to be safe to send as-is.

Read [`MARKET.md`](MARKET.md) first. This document assumes its rules: no fake
volume, no wash trading, no paid pumps, no promised price, no implied investment
return, and no home-IP exposure.

## The honest sequence

```text
release + stable relay -> real miners and users -> listing readiness package
  -> applications and due diligence -> venue + voluntary market maker
  -> published trades and depth -> real price observation (if it ever happens)
```

Skipping straight to "get it listed" produces an empty order book. Skipping
straight to "make a price" produces a manipulated number that attracts
regulators and scammers. The order matters.

## Phase 0 — what must exist before any outreach (this week)

- [x] v0.7.6 is tagged and published with Windows binaries, the portable Qt ZIP,
      and SHA-256 checksums (pending payments lock their inputs out of
      spendable balance; coin selection caps a payment at 670 inputs / 33,500
      RVC with 50 RVC coins including fee; Qt Send shows Spendable, Locked, and
      Max one payment; relay/explorer/site lookups report pending locks;
      `--fee 0` works in the C++ CLI and Qt). Earlier patch releases:
      v0.7.0–v0.7.5.
- [ ] The portable Qt ZIP has been smoke-tested on a clean Windows machine. It
      has been verified on the maintainer PC only.
- [x] GitHub description, topics, and homepage are set
      (`https://coolblox.github.io/RevoCoin/`).
- [ ] Social preview image is uploaded (`site/social-card.png`). GitHub has no
      REST or GraphQL endpoint for this; it needs a signed-in web upload under
      Settings → Social preview. As of 2026-12-17 the repository still uses
      GitHub's generated OpenGraph card.
- [x] `https://coolblox.github.io/RevoCoin/` is live and `npm run check:site`
      passes.
- [x] A **stable public relay** is reachable over HTTPS. This is the first real
      infrastructure gap: the site's live panel needs one URL, and wallets and
      miners need a seed. The $0 route is [`FREE.md`](FREE.md): Tailscale Funnel
      on a machine you already own. Live:
      `https://desktop-b5l3vi2.tail1fad98.ts.net`.
- [x] The relay is deployed per [`MINING.md`](MINING.md) and [`DEPLOY.md`](DEPLOY.md):
      public mode, bound to `127.0.0.1`, behind a TLS reverse proxy or named
      outbound tunnel, no wallet files; validated `POST /transactions` and
      `POST /blocks` with separate per-client rate limits, and `POST /mine`
      returns `403`.
- [x] The Funnel URL is shared as a `?relay=` link or in the launch post. The
      committed `site/config.js` keeps an empty `relay`; never bake a personal
      tunnel hostname into the public site.
- [x] Uptime and disk monitoring are configured: the hourly `RevoCoin Relay
      Health` task logs relay, explorer, and disk status to
      `data/free-relay/relay-health.log` and keeps 14 days of daily local copies
      of `relay-chain.dat` in `data/free-relay/backups/`. The backup is on the
      same PC; copy it elsewhere too if the chain matters.
- [x] Issues are enabled on GitHub, and the pinned `START HERE` issue (#2)
      explains how to mine and report bugs.
- [x] Public contact exists: GitHub issues and `revocoin.rvc@gmail.com`.

Rough cash cost: **$0** with [`FREE.md`](FREE.md) on a machine you already own.
Tailscale Funnel provides the stable HTTPS URL and TLS; GitHub Pages and Releases
are free. A VPS, domain, or paid listing is optional, not required. Do not buy
"marketing," "volume," or "guaranteed listing" services during this phase.

## Phase 1 — real usage (days 1–21)

Goal: prove other people can run the software, not that crypto Twitter saw a
ticker.

1. **Publish the launch post** (template below) on GitHub Releases, the project
   site or a linked blog post, and one or two communities whose rules allow
   project announcements. Bitcoin Talk's Announcements (Altcoins) board is the
   traditional venue; read each community's self-promotion rules first.
2. **Recruit miners, not buyers.** Ask people to point
   `revocoin mine --node <relay>` at the relay or run their own node. Twenty
   independent payout addresses are more credible than twenty thousand
   followers.
3. **Publish a weekly public log** in a GitHub Discussion or issue:
   confirmed transactions, independent payout addresses, relays observed, bugs
   fixed, PRs merged. No price, no speculation. Logs so far: 2026-12-17
   (https://github.com/Coolblox/RevoCoin/discussions/4) and 2026-12-23
   (https://github.com/Coolblox/RevoCoin/discussions/7) - indexed in
   [`STATUS.md`](STATUS.md).
4. **Fix friction fast.** The first ten users will find onboarding bugs. Ship
   small patch releases (v0.7.2, v0.7.3, v0.7.4, v0.7.5, v0.7.6, …) rather than
   sitting on fixes.
5. **Reach small merchant experiments.** Ask someone who already sells a small
   service or digital product to quote it in fiat and accept RVC at the day's
   reference rate. A real invoice is worth more than a logo wall.
6. **Keep a public OTC thread format** (below) for voluntary person-to-person
   trades with escrow. Label every such trade "OTC" and never report it as an
   exchange price.

**Status on 2026-12-26:** v0.7.6 is live with release notes, Windows binaries,
the portable Qt ZIP, and SHA-256 checksums; pinned issue #2 was refreshed to
v0.7.6 with the pending-lock and transaction-size-cap changes and the shipping
snapshot (34,388 blocks, 1,719,400 RVC, mempool 15; unchanged and re-checked
2026-12-26 09:34 UTC; refresh `/status` before quoting). The maintainer relay
and explorer restarted on v0.7.6 with the same 15 pending mempool transactions.
The 2026-12-23 weekly log is
[Discussion #7](https://github.com/Coolblox/RevoCoin/discussions/7). X update
post 1 was published 2026-12-25 10:47 UTC:
https://x.com/RevoCoinRVC/status/2136413523844460926 (single-paragraph copy;
279 weighted characters, release link and card, maintainer disclosure, full
limits line). X update post 2 was published 2026-12-26 09:43 UTC:
https://x.com/RevoCoinRVC/status/2136759766940516664 (single-paragraph
snapshot post; 279 weighted characters, explorer and mirror links, maintainer
disclosure, full limits line). A Bitcoin Talk update reply is still pending:
the account owner signed in and cleared the Bitcoin Talk hCaptcha on
2026-12-25, but the 60-minute forum session expired overnight and the login
page's hCaptcha then returned "Rate limited or network error. Please retry."
on 2026-12-26. The owner needs to sign in again and complete the human check;
never bypass it. Live `/status` at 2026-12-26 09:42 UTC was unchanged: 34,388
blocks, 1,719,400 RVC, mempool 15. The
second-relay peer test with independent operator `GriZZtheBiRd`
(Christoph Gergen) continues: their HTTPS relay, received by email on
2026-12-22, is attached as the maintainer relay's outbound `--peer` through
commit `24adffc` without storing the URL in the repo. Because v0.7.5 publishes
configured outbound peers at `GET /api/peers`, the peer URL is publicly
visible there; it was not posted in Discussion #3 or email. On 2026-12-26 the
maintainer posted the reply to the operator's go-ahead:
https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764257
(09:52:45 UTC). Read-only checks at 09:51 UTC passed: both relays at height
34,388 with the same tip and genesis, matching blocks at heights 33,775,
34,378, 34,387, and 34,388 (same hashes and raw JSON), peer `/health` 200, and
external refusal checks as expected (peer `POST /mine` 403, `POST /transactions`
403 on v0.7.3, `POST /blocks` 400). A temporary loopback Node instance seeded
from a copy of the explorer state truncated to height 34,188 caught up from
the second relay to height 34,388 with the same tip and genesis (temp instance
stopped and removed; live relays untouched). The reply answered the shared-host
question: the `NODES.md` warning is about attack surface and unrelated
services, not a hard registry rule; the separate loopback-bound,
resource-limited, wallet-free relay does not block the peer test, and any
registry entry must disclose the shared host and best-effort uptime through
the end of January 2027 (probably longer), no uptime guarantee. Live next-block
propagation remains pending: at the current target (`nextBits` 453050367, about
2^48 expected hashes), the JavaScript miner benchmarks around 150k H/s
(decades) and single-threaded C++ is years, so the next block must come from
external mining hashpower. A follow-up reply posted 2026-12-26 10:23:45 UTC:
https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764935
asked `GriZZtheBiRd` whether they can submit the next block(s) for both
directions and repeated the registry wording for confirmation. The registry
still lists only the single maintainer relay. The peer test is an independent
community relay arrangement, not a partnership, endorsement, funding, or
listing/price claim. The Reddit community
and launch post remain deferred until `u/RevoCoinRVC` is old enough - do not
retry in a loop. An inbound directory pitch (Chainquiry, issue #1) was answered
2026-12-17: no paid listing or sponsored package; the issue was closed. For
usage numbers read [`STATUS.md`](STATUS.md) and refresh `/status` before quoting
them: the latest weekly log (2026-12-23, height 32,740) showed 1 listed relay
(0 independent relays live), 15 confirmed non-coinbase transactions, and 6
mining payout addresses: 1 maintainer
(`aMXAqyxWH3mGRJJwSpW5aXbhEXNXeReKCm`), 1 publicly confirmed independent
(`aD8HqWnZdjaRJsY4VQ7dTX9RtSn1ebjbAT`, `GriZZtheBiRd`, confirmed in issue #5 on
2026-12-20), and 4 with unverified/unattributed owners
(`a3HaW6PkF462BU1NchJk59g2Vmc4A6TQmt`, `aALiFmRDfcqRYNLxVtWYFboceoER3xXG4g`,
`aByaHKFVs4wa6CfzmEkSXNnpaFsFqBj3tP`, `a3m7Cb8zcoF7c1rVvvYX5fhnqGUrymPrrG`).
The next weekly log is due around 2026-12-30. Release update details are in
[`ACCOUNTS.md`](ACCOUNTS.md).

Exit criteria for Phase 2: at least 10 distinct mining payout addresses, at
least one independent node or relay besides yours, 50+ confirmed transactions
(excluding self-transfers), no open critical bugs, and a week of clean relay
uptime.

## Phase 2 — listing readiness (days 22–60)

Build one **listing package** as a GitHub release asset or a single page linked
from the repository. Exchanges and data aggregators ask for the same facts:

- Project name, ticker (RVC), launch date, website, repository, explorer/relay.
- Consensus summary: SHA-256d proof-of-work, 21,000,000 RVC cap, 210,000-block
  halving, 2,016-block difficulty retarget, 100-block coinbase maturity.
- Supply: no premine, no founder allocation, no sale; genesis output zero; all
  coins mined. Include the genesis hash and a short verification command.
- Address format and wallet/CLI notes for integration (below).
- Maintainer identity and contact, jurisdiction, legal entity status (or an
  honest "none yet").
- Known limitations: no audit, no scripting/SPV, easy-to-attack proof-of-work
  target, experimental software.

**Budget rule:** this plan assumes **$0**. Apply only to venues with transparent
terms. Do not pay a listing fee, a market-making deposit, or a "volume
guarantee." If a venue requires payment you cannot afford, skip it. Free
aggregator applications, community OTC, and merchant acceptance are the path;
see [`FREE.md`](FREE.md).

### Integration notes to give a venue

- Addresses are RevoCoin P2PKH-style Base58 addresses (own version byte, not
  Bitcoin); there is no memo/tag field.
- One confirmation is typical; exchanges should require more and test reorgs.
  Coinbase outputs mature after 100 blocks.
- A venue should run its own private node and wallet: `revocoin node` (writable
  mode) behind localhost only, or use the wallet CLI in cold storage for
  withdrawals. Do **not** point a venue at the public relay for wallet
  operations.
- Deposit detection can read the venue's private node via `revocoin address
  <addr> --data-dir <path>` or the local explorer JSON. Withdrawals are signed
  locally by the venue's own wallet; keys never leave the venue.
- There is no JSON-RPC, no multi-address wallet API, and no fee estimation or
  inclusion guarantee. Nodes have an optional minimum fee rate and
  replacement-by-fee rules, but the venue still needs a small integration shim
  or manual operations. State that plainly rather than overstating readiness.

### Where to apply, in order

1. **Data aggregators** — CoinGecko, CoinMarketCap, LiveCoinWatch. They
   generally want a listed venue with real trades or clear community/usage
   evidence; expect "not listed" until a venue exists. Submit the truthful
   package and wait.
2. **Small, transparent exchanges** — prioritize venues that publish listing
   criteria, fees, custody arrangements, and jurisdiction. Avoid anonymous
   "guaranteed listing" brokers.
3. **Mining pools / mining directories** — a pool listing (once someone builds
   a pool; RevoCoin has no share protocol yet) or an honest mining guide
   submission can bring real hash power and distribution.
4. **Wallets/portfolio trackers** — submit the chain parameters and public
   relay for read-only tracking once a venue exists.

### Questions to ask every venue before paying anything

- Which regulator and jurisdiction apply to you? Who holds customer funds?
- What exactly is the listing fee, market-making requirement, and integration
  work? Is any of it refundable?
- Will the venue publish real order-book depth and trades, or rely on
  wash trading?
- What are the delisting triggers and withdrawal guarantees?
- Can you provide references from two other listed projects?

If a venue guarantees a price, "volume support," or a listing date before due
diligence, walk away. Never borrow money or use user funds to pay a listing
fee.

## Phase 3 — liquidity and price discovery (days 60+)

Only after a real venue exists:

1. **Start thin and honest.** Publish the market, pair, tick size, fees, and
   spread. Small real trades at a wide spread are a legitimate start.
2. **Market maker with disclosure.** If you or a third party provide liquidity,
   publish who, how much, and on what terms. Use separate, disclosed addresses.
   Never promise a floor price or "price protection."
3. **Never manufacture volume.** No wash trading, no self-trades between your
   own accounts, no paid volume bots, no spoofing. This is both unethical and,
   in most jurisdictions, illegal market manipulation.
4. **Configure the wallet feed only when real.** Once a venue publishes firm
   quotes or trades, point **Settings → Market price feed** at a real feed that
   follows the schema in [`MARKET.md`](MARKET.md). Include source, timestamp,
   currency, and volume. Label stale or indicative quotes in your own status
   posts.
5. **Report depth, not hope.** Weekly: bid/ask depth within 5% of mid, realised
   volume by venue, OTC trades separately, merchant volume separately.
6. **Keep building usefulness.** Merchant acceptance, tipping, mining payouts,
   and actual payments are what make a currency durable after the listing
   novelty fades.

## Outreach templates

Edit placeholders in `<angle brackets>`. Keep every claim verifiable.

### 1. Exchange listing inquiry

```text
Subject: Listing inquiry — RevoCoin (RVC), fair-launch proof-of-work currency

Hello <venue> listings team,

I maintain RevoCoin (RVC), an independent proof-of-work currency on its own
chain (SHA-256d, 21,000,000 RVC cap, 210,000-block halving, no premine, no
token sale).

- Website:   https://coolblox.github.io/RevoCoin/
- Source:    https://github.com/Coolblox/RevoCoin
- Release:   https://github.com/Coolblox/RevoCoin/releases/latest
- Explorer:  <stable public relay URL>
- Genesis:   <genesis hash>

Current facts: RVC is not listed anywhere yet, has no market maker, and the
software has not been independently audited. It is experimental. We are looking
for a transparent exchange that can handle custody, deposit/withdrawal
integration, and compliance itself; we can supply integration notes, a JSON
status endpoint, and a maintainer contact.

Could you send your listing requirements, fees, timeline, and delisting policy?
We are not asking for a guaranteed price or guaranteed volume.

Thank you,
<name>
<public contact>
```

### 2. Bitcoin Talk announcement thread (opening post)

```text
[ANN] RevoCoin (RVC) — independent fair-launch proof-of-work currency
(C++20 node, JS reference, Qt wallet, explorer)

RevoCoin is its own peer-to-peer electronic cash system, not a Bitcoin fork or
token. Separate genesis, address version, ports, and storage. SHA-256d
proof-of-work, 21,000,000 RVC cap, 210,000-block halving.

No premine. No founder allocation. No token sale. The genesis output is zero and
unspendable; every spendable coin is mined.

What exists today:
- C++20 node and a byte-compatible JavaScript reference implementation
- Qt 6 desktop wallet (Windows portable ZIP): payment requests, HD address
  rotation, contacts, mining, peer sync, CSV export, optional market feed
- Built-in block explorer with read-only and public relay modes
- Public relay: <URL> (GET explorer/API; validated POST /transactions and
  POST /blocks with per-client rate limits; POST /mine stays local-only)
- C++ and JavaScript test suites, including C++/JS parity and live node sync

Honest limits: experimental, unaudited, no exchange listing, no market maker,
no reliable market price today. Proof-of-work is intentionally easy. Treat RVC
as experimental currency software, not an investment.

Repo: https://github.com/Coolblox/RevoCoin
Site: https://coolblox.github.io/RevoCoin/

Miners: `revocoin mine --node <relay> --address <your RVC address>`. You can
also run your own node and submit blocks. Feedback and bug reports welcome.
```

### 2b. Bitcoin Talk update reply (v0.7.6)

```text
RevoCoin v0.7.6 update (maintainer post)

v0.7.6 is out: https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.6

- Pending payments now lock their inputs out of Spendable in both wallets. A
mempool payment is pending, not failed; the confirmed balance stays the same
until a block includes it.
- Coin selection is capped to one 100,000-byte transaction: 670 inputs, or
33,500 RVC including fee with 50 RVC coinbase outputs. The Qt Send page shows
Spendable, Locked, and Max one payment (incl. fee), with separate errors for not
enough spendable vs too large.
- Relay, explorer, and site lookups now report balance, spendable,
pendingLocked, and immature, and mark pending-spent UTXOs.
- The C++ CLI and Qt accept --fee 0 or an omitted fee.

The live relay and read-only explorer restarted on v0.7.6 with the 15 pending
mempool transactions preserved. No chain, consensus, address, wallet, or
chain-file migration is required. Snapshot at posting: block 34,388, supply
1,719,400 RVC, mempool 15.

Relay: https://desktop-b5l3vi2.tail1fad98.ts.net
Explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
Static mirror: https://desktop-b5l3vi2.tail1fad98.ts.net:10000/
Windows binaries, portable Qt ZIP, and SHA-256 checksums:
https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.6

No premine, no founder allocation, no token sale. No exchange listing, no
reliable price, unaudited software, intentionally easy proof-of-work,
experimental currency, not an investment.
```

### 3. X / short announcement thread

Two standalone posts (279 weighted characters each). Each carries the
maintainer disclosure and the full limits line, so the second does not depend
on the first being read as a thread. Both were published as single paragraphs.
Refresh the height, supply, and mempool from `/status` before reusing the
snapshot post.

Published post 1 (2026-12-25 10:47 UTC):
https://x.com/RevoCoinRVC/status/2136413523844460926

```text
Maintainer: RevoCoin v0.7.6: pending payments lock coins out of Spendable. 1 tx: 670 inputs, 33,500 RVC (50 RVC coins). https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.6 No exchange listing, no reliable price, unaudited software, intentionally easy proof-of-work, experimental currency, not an investment.
```

Published post 2 (2026-12-26 09:43 UTC; snapshot 34,388 blocks, 1,719,400 RVC,
mempool 15):
https://x.com/RevoCoinRVC/status/2136759766940516664

```text
Maintainer: block 34,388, supply 1,719,400 RVC, 15 pending txs. Read-only explorer + $0 mirror: https://desktop-b5l3vi2.tail1fad98.ts.net:8443 https://desktop-b5l3vi2.tail1fad98.ts.net:10000/ No exchange listing, no reliable price, unaudited software, intentionally easy proof-of-work, experimental currency, not an investment.
```

### 4. Merchant note

```text
Hi <name> — I run RevoCoin, an experimental proof-of-work currency. I'm looking
for a few small merchants to test accepting it for a real product or service.
You would quote in <local currency>, convert at the day's reference rate (or
your own price), and receive RVC directly to your own wallet. No processor, no
custody, no exclusivity. I can set up the wallet and invoice flow with you and
publish the results honestly. If volume is zero, we'll say so.
```

### 5. OTC post format (only in communities that allow trading)

```text
[OTC] <BUY|SELL> <amount> RVC @ <price> <currency> — <venue/method>, max
<size>, offer expires <date/time UTC>. Escrow: <escrow service or "face to
face">, fee paid by <buyer/seller>. This is a private OTC offer, not an
exchange price.
```

Never post wallet keys, a home address, or "guaranteed returns." Meet
counterparties only through escrow or in person, and report completed trades
truthfully as OTC.

## Operating cadence

- **Daily:** answer issues and listing emails; check relay uptime and disk.
- **Weekly:** publish the usage log; release fixes; review open PRs.
- **Monthly:** re-check venue due diligence, actual volume, and spend; update
  the site, README, and `MARKET.md` whenever facts change.
- **Whenever a fact changes** (listing, feed, audit, bug found): update the
  copy everywhere the same day. Stale claims are how honest projects lose trust.

## Red flags — stop and reassess

- Anyone promising a listing, price, or volume for an upfront payment without
  due diligence, or asking for RVC to "market make" on your behalf.
- "Volume bots," "signal groups," paid pumps, or requests to buy your own
  order book.
- A venue that wants your wallet seed, KYC documents by chat, or remote access
  to your machine.
- Requests to change the supply, add a premine, or "treasury" to pay for
  listings. Those break the fair launch; if you ever change tokenomics, that is
  a different project and must be announced as one.
- Your own impulse to report a single trade or a screenshot as "the price."

## Bottom line

Code can make RevoCoin usable. The market requires other people choosing to
use it. Do the boring work: stable relay, real miners, clear docs, honest
answers, transparent books. A real price may follow; it is not owed.
