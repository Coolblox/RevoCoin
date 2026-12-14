# From a fair-launch chain to a real market price

RevoCoin (RVC) is mined on its own proof-of-work chain. That makes it a real
digital asset with real keys, signatures, blocks, and scarcity rules. It does
**not** make it liquid, widely accepted, or valuable. A market price is created
by buyers and sellers meeting at a venue, not by a wallet, a website, or a
release note.

This document is the honest route from "a chain exists" to "a market exists."
It is a plan, not a promise. RVC has no exchange listing, no market maker, no
liquidity, and no reliable price today. Nothing here should be read as an
investment recommendation or a guarantee that a market will ever form.

## Current status

| Question | Answer |
| --- | --- |
| Is there a real chain? | Yes. Separate genesis, addresses, ports, and consensus. |
| Is there a premine or founder allocation? | No. The genesis output is zero and unspendable. |
| Is there a token sale? | No. |
| Is RVC listed on an exchange? | No. |
| Is there a market maker or liquidity pool? | No. |
| Is there a reliable market price? | No. The wallet displays `—` until its owner configures a real feed. |
| Can the Qt wallet show a price? | Yes, from one optional external JSON feed. It never invents one. |
| Is RVC an investment? | No. It is experimental currency software with no audit and no price guarantee. |

## What a "real price" actually requires

A price is not a number in a database. It requires all of the following:

1. **A venue.** An exchange, a broker/OTC desk, an escrow marketplace, or a
   merchant that quotes RVC against another asset.
2. **A two-sided market.** At least one willing buyer and one willing seller
   who agree on a price. One side alone is not a market.
3. **Price discovery.** Repeated trades or firm quotes, published with size,
   timestamp, and fees. A single private trade is not a public price.
4. **Liquidity.** Enough resting bids and asks that a small trade does not move
   the price wildly. Depth matters more than a headline last price.
5. **Custody and settlement.** A safe way to hold RVC and transfer it against
   payment. RevoCoin has no smart contracts, bridges, or atomic swaps today, so
   any venue must handle deposit, withdrawal, and custody itself.
6. **Operations and compliance.** KYC/AML, sanctions screening, tax reporting,
   market conduct rules, and local securities law apply differently in every
   jurisdiction. Get local legal advice before operating a venue or selling RVC
   commercially.
7. **Distribution and demand.** People must want to hold, spend, or mine RVC.
   Code alone does not create demand.

## Possible routes, in order of realism

### 1. Direct community trading with escrow (lowest barrier)

Two people agree on a price, one sends RVC, the other sends the counter-asset.
This is how early Bitcoin acquired a price. It is also where most fraud
happens.

- Publish a clear offer format: asset, amount, price, minimum size, expiry,
  settlement method, and who pays fees.
- Use a reputable escrow service or a face-to-face trade for anything material.
- Never rely on a screenshot, a chat message, or a "trust me" escrow.
- Treat a single OTC trade as a private transaction, not a market price. Label
  it as OTC and keep it out of public price feeds unless the feed says so.

### 2. A merchant or service accepts RVC

A business that prices a real product in RVC creates organic demand and a
recurring reference point. This is more durable than a paid listing.

- Start with something the operator already sells: hosting, design, mining
  consulting, a digital download, or a local service.
- Quote a fiat price and convert at the day's reference rate; do not hold
  speculative inventory you cannot afford to lose.
- Publish the address, invoice flow, refund policy, and tax treatment.
- Accept small amounts first and reconcile manually until volume justifies
  tooling.

### 3. A small exchange listing

An exchange can provide custody, order books, and price discovery, but listing
is a business relationship, not a technical event.

Typical requirements:

- a legal entity or at least a verified operator, with KYC/AML procedures;
- a reproducible build, clear genesis and consensus documentation, and an
  active maintainer;
- a security review, node operations, and a deposit/withdrawal integration;
- a market maker or sufficient organic volume;
- listing fees, integration fees, or a liquidity commitment;
- ongoing reporting and delisting-risk management.

Questions to ask before paying anyone:

- Is the exchange regulated where it operates? Who holds customer funds?
- What are the exact listing, market-making, and withdrawal requirements?
- Are fees refundable? What happens on delisting?
- Will the exchange publish real volume, or will it rely on wash trading?
- Can the exchange demonstrate cold-wallet and withdrawal controls?

A paid listing does not create demand. An empty order book with a listed ticker
is still an empty order book.

### 4. A market maker or liquidity provider

A professional market maker can quote both sides and narrow the spread. That
requires capital, inventory, risk limits, and a venue. It also creates a
conflict of interest if the same operator controls supply and price. Be
transparent about who provides liquidity and on what terms.

Do not:

- pay for fake volume or wash trades;
- promise a minimum price or "price protection";
- run a pump, a paid group, or a "buy now" campaign;
- borrow money to defend a price;
- describe RVC as an investment, a security, or a guaranteed return.

### 5. Wrapped assets, bridges, and DeFi (not available today)

RevoCoin has no scripting language, no smart contracts, no multisig, and no
atomic swaps. Wrapping RVC on another chain would require a custodian or a new
bridge, both of which add counterparty and smart-contract risk. Do not claim
that a bridge exists until it is built, audited, and operated.

## The wallet's market feed

The Qt wallet reads at most one optional HTTPS JSON feed. It is a display
feature, not an exchange, a price oracle, or a trading interface. If no feed
is configured, the wallet shows no price. If a feed is configured but
unavailable, the wallet says so; it does not fall back to a made-up number.

Supported response shapes:

Direct quote:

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

CoinGecko-style single-coin response:

```json
{
  "revocoin": {
    "usd": 0.0123,
    "usd_24h_change": 1.5,
    "usd_24h_vol": 1000
  }
}
```

Configure the feed in **Settings → Market price feed**. The URL must be HTTPS
(HTTP is allowed only for localhost testing). The wallet sets a ten-second
timeout, refreshes every five minutes, and never sends a wallet address, key,
or transaction to the feed.

A feed operator should publish:

- the venue and instrument behind the quote;
- whether the price is a last trade, a mid, or an indicative quote;
- the quote currency and timestamp;
- 24-hour volume and how it is calculated;
- whether the feed is delayed, sampled, or real-time;
- a contact and an incident policy for stale or bad data.

If no venue exists, leave the field empty. `—` is the honest answer.

## A staged launch and listing plan

### Phase 0 — credibility before promotion

- Keep the chain, wallet, and tests reproducible and green.
- Publish the genesis, consensus rules, wallet format, and release checksums.
- Run at least one public relay with a stable hostname, HTTPS, and monitoring.
- Keep a public changelog and a security contact.
- Do not promise a price, a listing date, or a return.

### Phase 1 — real usage

- Get independent people to run nodes, mine, and send payments.
- Publish a "first five minutes" guide and a demo wallet.
- Collect real bug reports and fix them in public.
- Encourage small merchant experiments and OTC trades with clear labeling.
- Track honest metrics: active addresses, transactions, nodes, miners, and
  merchant acceptance. Do not count wash trades or self-transfers.

### Phase 2 — market infrastructure

- Write a listing package: project summary, legal entity, maintainers, node
  operations, wallet integration, security posture, supply schedule, and
  community channels.
- Apply to small, reputable exchanges that fit the project's jurisdiction and
  risk profile. Expect rejection and due diligence.
- Line up a market maker only if there is a real venue and real demand.
- Publish a market-making policy and any conflicts of interest.

### Phase 3 — liquidity and price discovery

- Start with small size, a visible spread, and published fees.
- Publish daily or weekly volume and depth reports from the venue.
- Separate OTC trades, merchant volume, and exchange volume in reporting.
- Never use wash trading, spoofing, or paid "volume boosts."
- Treat a price as a market observation, not an achievement.

### Phase 4 — durability

- Keep development funded without hidden premine or insider sales.
- Publish treasury and operator addresses if any exist, with movement logs.
- Maintain the relay, wallet, and release process through quiet periods.
- Revisit legal, tax, and custody arrangements as volume grows.

## Legal and ethical boundaries

- **Securities law:** In many jurisdictions, selling a token with a promise of
  profit from a common enterprise can be a securities offering. Do not make
  those promises. Get local counsel.
- **Money transmission:** Operating an exchange or custodial service can require
  licenses, capital, KYC/AML, and reporting. Do not run one informally.
- **Tax:** Mining, trading, and spending can create taxable events. Keep records.
- **Sanctions and fraud:** Screen counterparties where required and never
  knowingly facilitate fraud, theft, or sanctions evasion.
- **Consumer protection:** Publish risks in plain language. Do not target people
  who cannot afford to lose the money.
- **Privacy:** Do not publish anyone's home address, IP address, wallet seed, or
  private key. A public relay should be operated behind a reverse proxy or
  outbound tunnel, never from a home connection with a writable node exposed.

## Metrics worth tracking

| Metric | Why it matters | How not to fake it |
| --- | --- | --- |
| Active addresses | Real usage | Exclude self-transfers and change outputs where possible |
| Transactions per day | Utility | Count confirmed transactions, not spam |
| Independent nodes/relays | Resilience | Publish operational contact and uptime |
| Miners | Security and distribution | Count distinct payout addresses, not hashpromised |
| Merchant volume | Organic demand | Publish invoices and refunds, with consent |
| Exchange depth | Liquidity | Publish bid/ask size from the venue |
| Holder concentration | Fairness | Publish top-address distribution without personal data |

## Bottom line

RevoCoin can become a currency with a real market price only if real people
choose to use it and real venues choose to trade it. The software can make that
possible; it cannot make it true. Build the usage, publish the evidence, follow
the law, and let a real market form on its own terms.

If you are asked to pay for a guaranteed listing, guaranteed volume, or a
guaranteed price, treat it as a red flag.

For the concrete operator sequence, listing package requirements, and
ready-to-send outreach templates, see [`OUTREACH.md`](OUTREACH.md). For the
zero-cost hosting and launch path, see [`FREE.md`](FREE.md).
