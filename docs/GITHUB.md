# GitHub listing kit

Copy-paste text for the repository page. Everything here is written to be
accurate about what exists today: a real C++/JavaScript proof-of-work chain, a
rebuilt Qt desktop wallet, a local explorer, peer sync in both implementations,
encrypted and HD wallets, a public relay, and a remote miner. It states
plainly that RVC has no exchange listing or reliable market price yet.

## Repository name

```text
revocoin
```

## About / short description

GitHub allows 350 characters. Use:

```text
An independent, fair-launch proof-of-work currency: C++20 node, JavaScript reference, Qt desktop wallet, live public relay, explorer, and peer sync. No premine. No exchange listing or reliable market price yet.
```

Shorter alternative (fits in one line):

```text
An independent, fair-launch proof-of-work currency with a C++20 node, JavaScript reference, Qt wallet, and explorer. No premine. No listing yet.
```

## Website

Set it to the stable GitHub Pages project site:

```text
https://coolblox.github.io/RevoCoin/
```

The site is built from `site/` by `.github/workflows/pages.yml`. It is a static
front door, not a node: the live panel reads a relay only when `site/config.js`
has one configured. Do not use a temporary `trycloudflare.com` URL as the
repository homepage; it changes whenever the tunnel restarts. The publisher sets
the Pages URL by default and supports `--no-homepage` when Pages is not enabled.

## Topics

GitHub allows up to 20, lowercase, hyphenated:

```text
cryptocurrency
proof-of-work
cpp
cpp20
javascript
nodejs
qt
wallet
blockchain
utxo
block-explorer
peer-to-peer
p2p
secp256k1
cryptography
desktop-wallet
fair-launch
open-source
sha256d
revocoin
```

## README first paragraph (already in README.md)

```markdown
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
```

## Social preview

The repository card uses the same generated image as the website:
[`site/social-card.png`](../site/social-card.png), a 1200×630 PNG. Upload it
under **Settings → Social preview**. GitHub may center-crop it to 2:1; the text
sits inside the safe area. Regenerate it with `npm run assets`.

The card reads:

```text
RevoCoin
A currency you can read, run, and verify.
C++20 · JavaScript · Qt wallet · Explorer
No premine. No founder allocation. No token sale. No Bitcoin connection.
Experimental software. No listing or reliable price yet.
```

## Latest release: v0.7.5

Release title:

```text
v0.7.5 - Choose a Send node and public relay transactions
```

Release notes: use [`docs/releases/v0.7.5.md`](releases/v0.7.5.md). The publisher
reads that file automatically. The short version:

```markdown
RevoCoin v0.7.5 lets public relays accept validated, signed transactions and adds
a Node selector to the Qt wallet's Send page. A payment can now be sent through a
public relay without mining a block first, and only the node selected on Send
receives the transaction. Remote mining also stops failing when a stale local
pending payment conflicts with the relay's chain: the invalid payment is skipped
and reported, and removed from the local mempool only when an accepted block
replaces the local chain. The chain, genesis, consensus rules, address format,
wallet, and chain-file formats are unchanged.

## Highlights

- Public relays in both implementations validate POST /transactions: a valid
  transaction returns 201, enters the mempool, and is broadcast to peers;
  invalid or duplicate transactions return 400. POST /mine stays local-only (403),
  and read-only explorers still reject every POST.
- A separate per-client transaction rate limit (--tx-rate-limit /
  REVOCOIN_TX_RATE_LIMIT, default 60/min) returns 429 with Retry-After,
  independent of the request (240/min) and block (30/min) buckets.
- The Qt Send page's Node selector lists every peer with its mode (writable node,
  public relay accepting transactions, or read-only) and broadcasts only to the
  selected node. An explicit selection is kept across refreshes and sends.
- Remote mining skips and reports local pending payments that are invalid on the
  relay's chain instead of aborting with "Mining failed ... pending
  transaction ... input is missing or already spent"; the Qt result lists each
  dropped txid and reason.

## Compatibility

- No chain, consensus, address, wire-protocol, wallet, or chain-file migration
  is required.
- Existing Qt profiles keep their wallet, chain, address book, and preferences.
- POST /blocks keeps the v0.7.3 active-chain response header behavior and the
  v0.7.4 remote-mining retry behavior.

## Limitations

- RVC has no exchange listing, market maker, or reliable market price today.
- The software has not been audited. Proof-of-work is intentionally easy compared
  with Bitcoin and is not a store of value.
- A transaction accepted by a public relay waits in its mempool until a miner
  includes it; there is no replacement policy, fee market, or inclusion
  guarantee.
- Older public relays (v0.7.4 and earlier) still reject POST /transactions. A
  v0.7.5 wallet can select them, but the payment stays in the local mempool with
  a clear rejection message until the relay is upgraded.
```

## One-command publish

`scripts/publish-github.mjs` performs the mechanical parts of this kit:

```powershell
copy .env.example .env
# edit .env and set GITHUB_TOKEN
npm.cmd run publish:github:dry
npm.cmd run publish:github
```

It builds the Release binaries, builds the Qt wallet when Qt is available,
packages a portable `revocoin-qt-windows-x64.zip` with `windeployqt`, writes
`dist/SHA256SUMS.txt`, sets the description and all 20 topics, creates or updates
the release from `docs/releases/<tag>.md` (`docs/releases/v0.7.5.md` for the
current version),
uploads the assets, and triggers
`RENDER_DEPLOY_HOOK_URL` if it is set. A classic token needs `repo`; a fine-grained
token needs Contents read/write and Administration read/write. Create a classic
token with the
[`repo` scope prefilled](https://github.com/settings/tokens/new?scopes=repo&description=RevoCoin%20publisher).
No `gh` CLI or third-party npm packages are used. The publisher refuses to run
on a dirty working tree; commit and push first, or pass `--allow-dirty`.

The publisher sets the repository homepage to the project's GitHub Pages URL by
default:

```text
https://<owner>.github.io/<repo>/
```

That keeps the public link stable across tunnel restarts. Set
`REVOCOIN_HOMEPAGE` or pass `--homepage URL` to override it, or pass
`--no-homepage` to leave the field unchanged.

Pass `--skip-build`, `--skip-metadata`, `--skip-release`, `--no-qt`,
`--allow-dirty`, `--repo owner/name`, `--tag vX.Y.Z`, `--notes path`,
`--title text`, `--homepage URL`, `--no-homepage`, or `--version X.Y.Z` to
change individual steps. With npm, put flags after `--`, for example
`npm.cmd run publish:github -- --skip-build`.

## Pinned repository blurb

```markdown
**RevoCoin** is an independent, fair-launch proof-of-work currency: its own
genesis, addresses, ports, supply cap, wallet, explorer, and peer network. Start
with `node src/cli.js demo`, or open the Qt wallet in demo mode.

Project site: https://coolblox.github.io/RevoCoin/

It is early, experimental software. There is no exchange listing or reliable
market price today, and it has not been audited.
```

## Announcement post (short)

```text
I built RevoCoin, an independent proof-of-work currency that is not Bitcoin and
does not connect to it.

It has:
- a C++20 node and a byte-compatible JavaScript reference implementation
- signed UTXO transactions, SHA-256d proof-of-work, Merkle roots, halving
  issuance, fees, and coinbase maturity
- a rebuilt Qt desktop wallet with payment requests, contacts, HD address
  rotation, mining, peer sync, and CSV export
- a built-in block explorer with read-only and public relay modes
- peer sync in both implementations: chain pull, block and transaction gossip,
  cumulative-work fork choice, and reorganization
- encrypted and HD wallets in both implementations
- a remote miner that validates the chain locally and submits only finished
  blocks, so a public relay never needs a wallet or a writable node

There is no premine. The genesis output is zero and unspendable, and every
spendable coin is mined under a fixed 21M cap.

RVC has no exchange listing or reliable market price today, and this software
has not been audited. It is not an investment. Clone it, run the demo, break it,
and open issues.

Website: https://coolblox.github.io/RevoCoin/
Repo: https://github.com/Coolblox/RevoCoin
```

## Repository settings checklist

Items marked automated are handled by `npm run publish:github`.

- [x] Description set from the short description above. (automated)
- [x] Topics added (all 20 above). (automated)
- [x] Website set to `https://coolblox.github.io/RevoCoin/`. (automated by the
      publisher default; use `--no-homepage` to skip)
- [x] GitHub Pages enabled with GitHub Actions as the source; the site is live
      at `https://coolblox.github.io/RevoCoin/`. (manual/one-time; the Pages
      workflow deploys `site/`)
- [ ] Social preview image uploaded: `site/social-card.png` (1200×630). Still
      GitHub's generated OpenGraph card as of 2026-12-17. This cannot be set by
      the REST or GraphQL API; upload it manually while signed in to GitHub under
      **Settings → Social preview**.
- [x] Releases → tag `v0.7.5` published (previous releases: `v0.7.0`–`v0.7.4`).
      (automated)
- [x] Attach Windows Release binaries: `revocoin.exe`,
      `revocoin_tests.exe`, and the portable Qt ZIP. (automated)
- [x] Add SHA-256 checksums for each asset. (automated)
- [x] Confirm the release notes state the no-listing, no-reliable-price, and
      no-audit limits. (automated)
- [x] Confirm `npm run check:site` passes before pushing site changes. (automated
      in CI and the Pages workflow)
- [x] Pin the repository blurb or a "Start here" issue: pinned issue #2,
      https://github.com/Coolblox/RevoCoin/issues/2. (manual)
- [x] Enable Issues and Discussions: both enabled; weekly status logs are
      Discussion #4 (2026-12-17) and Discussion #7 (2026-12-23), indexed in
      [`STATUS.md`](STATUS.md). (manual)
- [x] Do not enable Sponsors or present RVC as an investment. (manual)
