# RevoCoin launch kit

Bitcoin's early growth came from a clear paper, a fair genesis, runnable
software, and people who could verify the rules themselves. This kit is a
responsible way to publish RevoCoin in the same spirit.

**RevoCoin is an educational project. RVC has no monetary value. It is not an
investment, a security, or a claim on any asset.**

## The one-line description

> RevoCoin is a readable, separate Bitcoin-whitepaper-style chain with a C++
> node, a JavaScript reference implementation, a desktop wallet, an explorer,
> and a small peer network.

## The fair-launch statement

Use language close to this:

> RevoCoin has no premine, no founder allocation, no token sale, and no company
> reserve. The genesis output is zero and unspendable. Every spendable coin is
> created by proof-of-work. The proof-of-work target is intentionally easy, so
> the chain is for education and experimentation, not for storing value.

## What to publish

1. **The repository** with source, tests, license, and contribution guide.
2. **The whitepaper** at `docs/WHITEPAPER.md`.
3. **A tagged release** with Windows binaries and checksums.
4. **The static project site** at `https://coolblox.github.io/RevoCoin/`, with a
   live-network panel only when a stable relay is configured.
5. **The explorer** running locally, or hosted separately behind a read-only
   explorer or public relay deployment.
6. **A short quick-start page** based on the README; the project site includes it.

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

## Announcement template

> RevoCoin v0.3.0 is an educational Bitcoin-style chain built from the
> whitepaper's ideas: signed UTXO transactions, SHA-256 proof-of-work, Merkle
> commitments, halving issuance, fees, a Qt wallet, a C++ node, a JavaScript
> reference implementation, a built-in explorer, encrypted/HD wallets, and peer
> sync in both implementations.
>
> It is a separate chain with its own genesis and address format. It does not
> connect to Bitcoin. There was no premine: the genesis output is unspendable.
>
> This is a learning project. RVC has no monetary value and is not an
> investment. The code, tests, whitepaper, and demo are available here: <link>.

## What to measure

Track things that indicate a healthy educational project:

- independent people running a node;
- contributors reviewing consensus changes;
- bug reports and reproduced fixes;
- documentation improvements;
- test coverage and compatibility vectors.

Do not measure success by price, market capitalization, or trading volume.
RevoCoin has no market and should not be presented as one.

## What not to do

- Do not call RVC an investment, a security, or "the next Bitcoin".
- Do not promise returns, scarcity, listings, partnerships, or adoption.
- Do not run a presale, airdrop, or founder allocation.
- Do not hide the lack of audit, script support, SPV, or production-grade peer
  hardening.
- Do not expose a writable HTTP node directly to the public internet. Publish a
  read-only explorer or a block-only public relay through TLS and a tunnel or
  reverse proxy.
- Do not ask people to custody real assets with this software.

## Release checklist

- [ ] All tests pass: `revocoin_tests.exe`, `ctest`, `npm.cmd test`.
- [ ] C++/JavaScript parity test runs against the built binary.
- [ ] README, whitepaper, roadmap, and changelog are current.
- [ ] `npm run demo` succeeds on a clean machine.
- [ ] Explorer pages load for a block, transaction, and address.
- [ ] Two nodes converge through `--peer`, including one JavaScript and one C++
      node.
- [ ] A public relay rejects `POST /mine` and `POST /transactions` and accepts a
      finished block at `POST /blocks`.
- [ ] Binaries are built in Release mode and checksummed.
- [ ] The release notes repeat the "no monetary value" statement.
- [ ] License and contribution guide are present.
