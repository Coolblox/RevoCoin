# GitHub listing kit

Copy-paste text for the repository page. Everything here is written to be
accurate about what exists today: a real C++/JavaScript chain, a local explorer,
peer sync in both implementations, encrypted and HD wallets, a public block
relay, and a remote miner. It never claims RVC has value.

## Repository name

```text
revocoin
```

## About / short description

GitHub allows 350 characters. Use:

```text
A separate, educational Bitcoin-whitepaper-style chain: C++20 node, JavaScript reference implementation, Qt wallet, block explorer, and peer sync with cumulative-work fork choice. No premine. No real monetary value.
```

Shorter alternative (fits in one line):

```text
An educational Bitcoin-whitepaper-style chain with a C++ node, JS reference implementation, explorer, and peer sync. No premine, no real value.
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
bitcoin
blockchain
cryptocurrency
cpp
cpp20
javascript
nodejs
education
proof-of-work
utxo
block-explorer
peer-to-peer
qt
cryptography
secp256k1
whitepaper
blockchain-demo
learning-project
revocoin
```

## README first paragraph (already in README.md)

```markdown
**A separate, educational Bitcoin-whitepaper-style chain.**

RevoCoin is not Bitcoin. It has its own genesis block, address version, ports,
and data files, and it never connects to the Bitcoin network or uses BTC. It
exists to make the ideas in Satoshi Nakamoto's whitepaper readable and runnable:
signed transactions, UTXOs, a hash-linked timestamp server, proof-of-work,
Merkle commitments, halving issuance, fees, wallets, a block explorer, and a
small peer network.
```

## Social preview

The repository card uses the same generated image as the website:
[`site/social-card.png`](../site/social-card.png), a 1200×630 PNG. Upload it
under **Settings → Social preview**. GitHub may center-crop it to 2:1; the text
sits inside the safe area. Regenerate it with `npm run assets`.

The card reads:

```text
RevoCoin
A blockchain you can read, run, and break.
C++20 · JavaScript · Qt wallet · Explorer
No premine. No founder allocation. No token sale. No real value.
```

## Latest release: v0.6.2

Release title:

```text
v0.6.2 — A sharper public front door
```

Release notes: use [`docs/releases/v0.6.2.md`](releases/v0.6.2.md). The publisher
reads that file automatically. The short version:

```markdown
RevoCoin v0.6.2 is a presentation release for the static project website. The
chain, consensus rules, genesis, addresses, wallet formats, and wire protocol
are unchanged.

## Added

- A branded 1200×630 social card with Open Graph and Twitter
  `summary_large_image` metadata.
- A branded 404 page marked `noindex`, plus a sitemap, web manifest, and
  `robots.txt` sitemap reference.
- README badges and a screenshot, and an optional `npm run assets` renderer.
  The generated PNGs are committed, so CI needs no browser.

## Compatibility

- No chain, wallet, address, wire-protocol, or configuration migration is
  required.
- v0.6.1 remains the latest node change: reliable C++ rate-limit responses.
  See [`docs/releases/v0.6.1.md`](releases/v0.6.1.md).

## Limitations

- RVC has no monetary value and this software has not been audited.
- GitHub Pages cannot host a node; the live panel reads a relay only when
  configured.
```

## One-command publish

`scripts/publish-github.mjs` performs the mechanical parts of this kit:

```powershell
copy .env.example .env
# edit .env and set GITHUB_TOKEN
npm.cmd run publish:github:dry
npm.cmd run publish:github
```

It builds the Release binaries (the Qt wallet is included when it has already
been built), writes `dist/SHA256SUMS.txt`, sets the description and all 19
topics, creates or updates the release from `docs/releases/v0.6.2.md`, uploads
the binaries and checksums, and triggers `RENDER_DEPLOY_HOOK_URL` if it is set.
A classic token needs `repo`; a fine-grained token needs Contents read/write and
Administration read/write. Create a classic token with the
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
**RevoCoin** is a small, readable implementation of the ideas in Bitcoin's
whitepaper — its own genesis, addresses, and network. Start with
`node src/cli.js demo`, then open the explorer at `http://127.0.0.1:28444/`.

Project site: https://coolblox.github.io/RevoCoin/

It is educational software. RVC has no monetary value.
```

## Announcement post (short)

```text
I built RevoCoin, an educational Bitcoin-whitepaper-style chain that is not
Bitcoin and does not connect to it.

It has:
- a C++20 node and a byte-compatible JavaScript reference implementation
- signed UTXO transactions, SHA-256d proof-of-work, Merkle roots, halving
  issuance, fees, and coinbase maturity
- a Qt desktop wallet
- a built-in block explorer with read-only and public block-relay modes
- peer sync in both implementations: chain pull, block and transaction gossip,
  cumulative-work fork choice, and reorganization
- encrypted and HD wallets in both implementations, with rotating receive
  addresses in the C++ and Qt wallets
- a remote miner that validates the chain locally and submits only finished
  blocks, so a public relay never needs a wallet or a writable node

There is no premine. The genesis output is zero and unspendable, and every
spendable coin is mined. The proof-of-work target is intentionally easy so a
desktop can run it.

RVC has no monetary value and this is not an investment. It is a learning
project: clone it, run the demo, break it, and open issues.

Website: https://coolblox.github.io/RevoCoin/
Repo: https://github.com/Coolblox/RevoCoin
```

## Repository settings checklist

Items marked automated are handled by `npm run publish:github`.

- [ ] Description pasted from the short description above. (automated)
- [ ] Topics added (all 19 above). (automated)
- [ ] Website set to `https://coolblox.github.io/RevoCoin/`. (automated by the
      publisher default; use `--no-homepage` to skip)
- [ ] GitHub Pages enabled with GitHub Actions as the source. (manual/one-time;
      the Pages workflow deploys `site/`)
- [ ] Social preview image uploaded: `site/social-card.png` (1200×630). (manual)
- [ ] Releases → Draft a new release → tag `v0.6.2`. (automated)
- [ ] Attach Windows Release binaries: `revocoin.exe`,
      `revocoin_tests.exe`, `revocoin-qt.exe`. (automated)
- [ ] Add SHA-256 checksums for each binary. (automated)
- [ ] Confirm the release notes repeat the no-value disclaimer. (automated)
- [ ] Confirm `npm run check:site` passes before pushing site changes. (automated
      in CI and the Pages workflow)
- [ ] Pin the repository blurb or a "Start here" issue. (manual)
- [ ] Enable Issues and Discussions if you want feedback channels. (manual)
- [ ] Do not enable Sponsors or present RVC as an investment. (manual)
