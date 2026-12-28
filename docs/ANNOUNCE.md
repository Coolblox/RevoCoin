# Launch announcement pack

Copy-paste drafts for the first public posts about RevoCoin. Every draft states
the same facts: no premine, no listing, no reliable price, unaudited, easy
proof-of-work. Do not add claims that are not here.

These are launch-day drafts kept for the record. Height, supply, and mining
expectations in them are launch snapshots; live difficulty has retargeted far
above the launch target since then, so check
[`MINING.md`](MINING.md#current-difficulty-and-expected-time) before reusing any
mining text or numbers.

**Before posting, read the venue's rules.** Some communities ban self-promotion
or require a minimum account age. Follow them; do not argue with moderators.

## Rules for every post

- Disclose that you are the maintainer in the first lines.
- Never claim a price, a return, a listing, a partnership, or "audited".
- Never say "investment", "guaranteed", "100x", "next Bitcoin", or "safe".
- Link the repository, release, relay, and docs. Do not hide the limits.
- Do not buy upvotes, paid promotion, or "volume". Do not mass-DM anyone.
- Answer questions in plain language, including the uncomfortable ones.

## Canonical facts block

Refresh **height** and **supply** from
`https://desktop-b5l3vi2.tail1fad98.ts.net/status` immediately before posting;
the values below are a snapshot from launch day.

Use these numbers and links consistently:

```text
Name:        RevoCoin
Ticker:      RVC
Consensus:   SHA-256d proof-of-work, Bitcoin-whitepaper style UTXO chain
Supply cap:  21,000,000 RVC
Subsidy:     50 RVC per block, halving every 210,000 blocks
Maturity:    100 confirmations for coinbase outputs
Decimals:    8
Genesis:     00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0
Supply now:  15,550 RVC at height 311 (all mined, no premine)
Wallet:      https://github.com/Coolblox/RevoCoin/releases/latest
Source:      https://github.com/Coolblox/RevoCoin
Site:        https://coolblox.github.io/RevoCoin/
Relay:       https://desktop-b5l3vi2.tail1fad98.ts.net
Live panel:  https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net
Explorer:    https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
Docs:        https://github.com/Coolblox/RevoCoin/blob/main/docs/START-HERE.md
```

Status line that must appear in every announcement:

> RVC has no exchange listing and no reliable market price. The software is
> unaudited and the proof-of-work target is intentionally easy. It is
> experimental currency, not an investment.

---

## Bitcoin Talk — Announcements (Altcoins)

Post as a new topic. Replace nothing except your own contact preference.

**Subject**

```text
[ANN][RVC] RevoCoin - independent SHA-256d PoW, no premine, live relay
```

**Body (BBCode)**

```text
[b]RevoCoin (RVC)[/b] is an independent, fair-launch proof-of-work currency built
from first principles. It has its own genesis block, address format, ports, and
data files, and it never connects to the Bitcoin network.

[b]Status:[/b] early, experimental, unaudited. There is no exchange listing and no
reliable market price. The proof-of-work target is intentionally easy, so the
chain is cheap to test and easy to attack. Treat RVC as experimental currency,
not an investment or a store of value.

[b]Specifications[/b]
[list]
[*]Consensus: SHA-256d proof-of-work, signed UTXO transactions, Merkle commitments
[*]Supply cap: 21,000,000 RVC
[*]Subsidy: 50 RVC per block, halving every 210,000 blocks
[*]Coinbase maturity: 100 blocks
[*]Decimals: 8
[*]Genesis: 00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0
[/list]

[b]No premine.[/b] The genesis output is zero and unspendable. There was no founder
allocation, token sale, or company reserve. Every spendable coin is created by
proof-of-work. Current supply is about 15,550 RVC at block 311.

[b]What exists today[/b]
[list]
[*]C++20 node, CLI wallet, miner, and relay
[*]JavaScript reference implementation with byte-level parity tests
[*]Portable Qt 6 desktop wallet for Windows x64: HD wallets, encryption, seed
backup, payment requests, contacts, peer sync, CSV export
[*]Built-in explorer, read-only mode, and a wallet-free public relay
[*]Whitepaper, tests, CI, and documentation
[/list]

[b]Live network[/b]
Public relay: https://desktop-b5l3vi2.tail1fad98.ts.net
Live panel: https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net
Read-only explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
The relay serves the chain, validates signed transactions at POST /transactions,
and validates finished blocks at POST /blocks, with separate per-client rate
limits. It holds no wallet and rejects POST /mine, so mining stays local.
Wallets and miners validate the full chain locally. The explorer is a separate
read-only node: every POST is rejected, and it syncs from the relay.

[b]Get started[/b]
Wallet and checksums: https://github.com/Coolblox/RevoCoin/releases/latest
Newcomer guide: https://github.com/Coolblox/RevoCoin/blob/main/docs/START-HERE.md
Source: https://github.com/Coolblox/RevoCoin
Whitepaper: https://github.com/Coolblox/RevoCoin/blob/main/docs/WHITEPAPER.md

[b]Mine a block[/b]
[code]
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 1
[/code]

The miner downloads and validates the chain, performs proof-of-work locally, and
submits only the finished block. You can also mine from the wallet's Mining page
after syncing to the relay.

[b]What this is not[/b]
No exchange listing, no market maker, no reliable price, no audit, no mobile
wallet, no SPV, and no DNS seeds or DHT-based peer discovery. A price requires
real buyers and sellers at a real venue; code alone cannot create one.

I am the maintainer. Questions and bug reports belong in the repository issue
tracker: https://github.com/Coolblox/RevoCoin/issues
```

---

## Reddit

Only post in subreddits whose rules allow project announcements. Do not post the
same text in many subreddits on the same day.

**Title**

```text
RevoCoin (RVC): an independent SHA-256d proof-of-work currency with no premine and a live public relay
```

**Body (Markdown)**

```text
I maintain RevoCoin, an experimental proof-of-work currency built from first
principles. It has its own genesis, addresses, ports, and files, and it does not
connect to Bitcoin.

**What exists:** a C++20 node, a JavaScript reference implementation with parity
tests, a portable Qt desktop wallet, a built-in explorer, and a wallet-free public
relay. The wallet has HD addresses, encryption, seed backup, payment requests,
contacts, peer sync, and CSV export.

**Fair launch:** no premine, no founder allocation, no token sale. The genesis
output is zero and unspendable. Every coin is mined under a fixed schedule: 50 RVC
per block, halving every 210,000 blocks, capped at 21,000,000 RVC.

**Live now:**
- Relay: https://desktop-b5l3vi2.tail1fad98.ts.net
- Read-only explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
- Height 311, supply 15,550 RVC
- Wallet: https://github.com/Coolblox/RevoCoin/releases/latest
- Start here: https://github.com/Coolblox/RevoCoin/blob/main/docs/START-HERE.md

**Honest limits:** there is no exchange listing and no reliable market price. The
code is unaudited and the proof-of-work target is intentionally easy, so the
chain is cheap to test and easy to attack. Treat it as experimental currency, not
an investment. A price needs real buyers and sellers at a venue; software cannot
manufacture demand.

Mining is one command after installing Node 22:
`node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 1`

I will answer questions here and in the issue tracker. I will not DM anyone first
and I will never ask for a seed phrase.
```

---

## X / Twitter thread

Post as a thread from the project or maintainer account.

```text
1/ RevoCoin (RVC) is live: an independent proof-of-work currency with no premine,
its own genesis, and a public relay. It does not connect to Bitcoin.

Status: experimental, unaudited, no exchange listing, no reliable price.
```

```text
2/ Fair launch: genesis output is zero and unspendable. No founder allocation, no
token sale. Every coin is mined.

50 RVC per block. Halving every 210,000 blocks. Cap 21,000,000 RVC.
```

```text
3/ The stack: C++20 node, JavaScript reference with parity tests, portable Qt
desktop wallet, built-in explorer, and a wallet-free public relay.

The relay validates signed transactions and finished blocks. Wallets and miners
validate the full chain locally, and the relay never sees a private key.
```

```text
4/ Live network:
https://desktop-b5l3vi2.tail1fad98.ts.net

Read-only explorer:
https://desktop-b5l3vi2.tail1fad98.ts.net:8443/

Wallet:
https://github.com/Coolblox/RevoCoin/releases/latest

Start here:
https://github.com/Coolblox/RevoCoin/blob/main/docs/START-HERE.md
```

```text
5/ Mine a block in one command (Node 22):
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 1

Proof-of-work runs on your machine. Only the finished block is submitted.
```

```text
6/ What it is not: no listing, no market maker, no price guarantee, no audit.
Proof-of-work is intentionally easy, so the chain is easy to attack.

Experimental currency, not an investment. Source and docs:
https://github.com/Coolblox/RevoCoin
```

---

## Discord / Telegram / forum short version

```text
RevoCoin (RVC) is an independent proof-of-work currency with no premine and a
live public relay. C++ node, JS reference, Qt wallet, explorer, tests.

Relay: https://desktop-b5l3vi2.tail1fad98.ts.net
Explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
Wallet: https://github.com/Coolblox/RevoCoin/releases/latest
Start: https://github.com/Coolblox/RevoCoin/blob/main/docs/START-HERE.md

No exchange listing, no reliable price, unaudited, easy proof-of-work.
Experimental currency, not an investment.
```

---

## GitHub announcement (Discussion or issue)

**Title**

```text
RevoCoin is live: v0.7.1 wallet, public relay, and how to start
```

**Body**

```markdown
The project now has a stable public relay and a complete newcomer path.

- Relay: https://desktop-b5l3vi2.tail1fad98.ts.net
- Read-only explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
- Live panel: https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net
- Height 311, supply 15,550 RVC, no premine
- Wallet: https://github.com/Coolblox/RevoCoin/releases/latest
- Guide: [docs/START-HERE.md](START-HERE.md)

The relay is a wallet-free public relay: it serves chain data, validates signed
transactions at `POST /transactions` and finished blocks at `POST /blocks` with
separate per-client rate limits, and rejects `/mine`. The explorer is a
separate read-only node: every POST route is rejected and it syncs from the
relay. Both run on hardware the maintainer already owns through Tailscale Funnel,
so hosting costs $0 and no router port is open.

There is still no exchange listing and no reliable price. The software is
unaudited and proof-of-work is intentionally easy. Use the issue tracker for bugs
and questions.
```

---

## Miner-focused post

For mining sections and communities that allow it.

```text
RevoCoin (RVC) is an easy SHA-256d chain looking for independent miners. It is
experimental and unaudited; mine it to test the software, not to earn income.

Relay: https://desktop-b5l3vi2.tail1fad98.ts.net
Explorer: https://desktop-b5l3vi2.tail1fad98.ts.net:8443/
Height: 311. Subsidy: 50 RVC. Maturity: 100 blocks. Cap: 21,000,000 RVC.

Node 22, one command:
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 10 --interval 2

The miner validates the whole chain locally and submits only finished blocks.
The relay applies per-client rate limits: 240 requests/minute, 30 block
submissions per minute, and 60 transaction submissions per minute. Through the
Funnel every client shares one bucket, so heavy mining should use your own node
or relay: docs/FREE.md.
```

---

## Weekly update template

Post once a week, not once a day. Use only numbers you can verify.

```text
RevoCoin weekly update - <date>

- Height: <n> (was <n>)
- Supply: <n> RVC
- Distinct mining payout addresses: <n>
- Confirmed non-coinbase transactions: <n>
- Independent nodes/relays: <n>
- Relay uptime this week: <n>%
- Merged fixes: <links>
- Open issues: <n>

Still no exchange listing and no reliable price. No paid volume, no market maker.
```

Track the numbers from the explorer or `/status`; do not estimate.

## Do not say

| Don't say | Why |
| --- | --- |
| "investment", "returns", "guaranteed" | It is experimental software with no price. |
| "next Bitcoin", "100x", "moonshot" | False and it attracts the wrong audience. |
| "audited" | Nobody has audited it. |
| "listed on <exchange>" | There is no listing. |
| "partnership" | Only claim a signed, public agreement. |
| "fair launch means safe" | Fair launch says nothing about code quality. |
| "just buy and hold" | There is no venue and no reliable price. |
| "DM me for allocation" | There is no allocation and it looks like a scam. |

## Post checklist

- [ ] Relay `/status` returns 200 and the height in the post is current.
- [ ] Wallet download link and checksums work.
- [ ] `docs/START-HERE.md` renders and its commands are correct.
- [ ] The status line about no listing, no price, no audit is included.
- [ ] You disclosed that you are the maintainer.
- [ ] The venue allows project announcements.
- [ ] You will answer questions for at least the next 48 hours.
- [ ] No paid promotion, upvotes, volume, or mass DMs are involved.
