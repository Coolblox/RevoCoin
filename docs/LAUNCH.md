# RevoCoin launch kit

Bitcoin's early growth came from a clear paper, a fair genesis, runnable
software, and people who could verify the rules themselves. This kit is a
responsible way to publish RevoCoin in the same spirit.

**RevoCoin is an early, experimental proof-of-work currency. RVC has no exchange
listing and no reliable market price today. It is not an investment or a
security, and the software has not been audited.**

## The one-line description

> RevoCoin is an independent, fair-launch proof-of-work currency with a C++20
> node, a JavaScript reference implementation, a Qt desktop wallet, an explorer,
> and a small peer network.

## The fair-launch statement

Use language close to this:

> RevoCoin has no premine, no founder allocation, no token sale, and no company
> reserve. The genesis output is zero and unspendable. Every spendable coin is
> created by proof-of-work under a fixed halving schedule capped at 21,000,000
> RVC. The proof-of-work target is intentionally easy compared with Bitcoin, so
> the chain is cheap to test and easy to attack; treat it as experimental
> currency, not a store of value.

## What to publish

1. **The repository** with source, tests, license, and contribution guide.
2. **The whitepaper** at `docs/WHITEPAPER.md`.
3. **A tagged release** with Windows binaries, a portable Qt ZIP, and checksums.
4. **The static project site** at `https://coolblox.github.io/RevoCoin/`, with a
   live-network panel only when a stable relay is configured.
5. **The explorer** running locally, or hosted separately behind a read-only
   explorer or public relay deployment.
6. **A short quick-start page** based on the README; the project site includes it.
7. **The market plan** at `docs/MARKET.md`, so the project states what a real
   price would require before anyone asks for one.

## Five-minute demo script

```powershell
git clone <repository>
cd RevoCoin
node src/cli.js demo
npm.cmd test
node src/cli.js start
```

Then open `http://127.0.0.1:28444/` and search for the demo block or transaction
shown by the command.

To try the desktop wallet without touching an existing profile:

```powershell
.\build-qt\Release\revocoin-qt.exe --demo
```

## Announcement template

> RevoCoin v0.7.7 is an independent, fair-launch proof-of-work currency built
> from first principles: signed UTXO transactions, SHA-256d proof-of-work,
> Merkle commitments, halving issuance, fees, a rebuilt Qt desktop wallet, a
> C++20 node, a JavaScript reference implementation, a built-in explorer,
> encrypted and HD wallets, peer sync, payment requests, a wallet-free public
> relay that accepts validated signed transactions and finished blocks,
> pending-aware wallet balances that lock pending payments' inputs until a block
> includes them, coin-level wallet inspection, live command-line mining
> progress, and a configurable mempool admission policy with replacement by fee
> and fee-rate eviction.
>
> It is a separate chain with its own genesis and address format. It does not
> connect to Bitcoin. There was no premine: the genesis output is unspendable,
> and every spendable coin is mined.
>
> RVC has no exchange listing or reliable market price today, and this software
> has not been audited. It is not an investment. The code, tests, whitepaper, and
> demo are available here: <link>.

## What to measure

Track things that indicate a healthy currency project:

- independent people running a node or relay;
- distinct mining payout addresses, not hashpromised hashrate;
- confirmed transactions and active addresses, excluding self-transfers where
  possible;
- contributors reviewing consensus changes;
- bug reports and reproduced fixes;
- merchant acceptance and repeat usage;
- documentation improvements and test coverage.

Only report a price when a real venue publishes real trades or firm quotes with
size, timestamp, and fees. Label OTC trades as OTC. Never present a screenshot, a
single private trade, wash volume, or a self-reported number as a market price.

## What not to do

- Do not call RVC an investment, a security, or "the next Bitcoin".
- Do not promise returns, a price, liquidity, a listing date, partnerships, or
  adoption.
- Do not fabricate volume, depth, holders, or demand.
- Do not run a presale, airdrop, founder allocation, or paid pump.
- Do not hide the lack of audit, script support, SPV, or production-grade peer
  hardening.
- Do not expose a writable HTTP node directly to the public internet. Publish a
  read-only explorer or a public relay through TLS and a tunnel or reverse
  proxy.
- Do not ask people to custody assets they cannot afford to lose with this
  software.

## Release checklist

- [ ] All tests pass: `revocoin_tests.exe`, `ctest`, `npm.cmd test`.
- [ ] C++/JavaScript parity test runs against the built binary.
- [ ] README, whitepaper, roadmap, and changelog are current.
- [ ] `npm run demo` succeeds on a clean machine.
- [ ] Explorer pages load for a block, transaction, and address.
- [ ] Two nodes converge through `--peer`, including one JavaScript and one C++
      node.
- [ ] The Qt wallet opens with `--demo`, sends a payment, syncs from a peer, and
      exports activity.
- [ ] The market feed is empty by default and shows `—`, not a synthetic price.
- [ ] A public relay rejects `POST /mine` (`403`), validates `POST /transactions`
      and `POST /blocks` with per-client rate limits, and a read-only explorer
      rejects every `POST`.
- [ ] Binaries are built in Release mode and checksummed; the Qt ZIP includes its
      runtime DLLs.
- [ ] The release notes repeat the no-listing, no-reliable-price, and no-audit
      statements.
- [ ] License and contribution guide are present.
