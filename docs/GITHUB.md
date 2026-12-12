# GitHub listing kit

Copy-paste text for the repository page. Everything here is written to be
accurate about what exists today: a real C++/JavaScript chain, a local explorer,
peer sync in both implementations, encrypted and HD wallets, and a read-only
public explorer mode. It never claims RVC has value.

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

Leave this blank for now. The explorer runs locally at `http://127.0.0.1:28444/`,
and GitHub would show that as a dead public link. Set it only after the explorer
is hosted at a real address.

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

## Social preview text

GitHub renders the repo name plus description in link cards. If you upload a
custom social preview image, put this text on it:

```text
RevoCoin
A Bitcoin-whitepaper-style chain you can read, run, and test.
C++ · JavaScript · Explorer · Peer sync
No premine. No real value.
```

Image guidance: 1280×640 PNG, dark background (`#0c0f14`), orange accent
(`#f7931a`), the wordmark `RevoCoin`, and the line
`Educational chain · No monetary value`.

## Latest release: v0.3.0

Release title:

```text
v0.3.0 — C++ peer sync, encrypted/HD wallets, public explorer mode
```

Release notes:

```markdown
RevoCoin v0.3.0 is an educational Bitcoin-whitepaper-style chain with two
implementations that can sync with each other.

## Highlights

- C++ peer transport over HTTP/JSON: chain pull, block and transaction gossip,
  cumulative-work fork choice, and reorganization
- JavaScript node and C++ node interoperate directly; `test/p2p.test.js` runs
  both and checks cross-language sync
- Read-only public explorer mode (`--read-only`, `/health`, Dockerfile,
  Render blueprint, and deployment guide)
- Passphrase-encrypted JavaScript wallets using scrypt and AES-256-GCM
- Passphrase-encrypted C++ wallets using PBKDF2-HMAC-SHA256 and AES-256-GCM,
  with atomic file replacement, `wallet encrypt`, and Qt passphrase prompts
- BIP32-style HD wallets with a RevoCoin-specific seed domain and coin type
  `0x52`, encrypted seed storage, and address rotation
- Built-in HTML block explorer with block, transaction, address, and search
  pages plus JSON endpoints
- Fair launch: zero-value, unspendable genesis output; no premine, founder
  allocation, or token sale
- `npm run demo` mines, pays a second wallet, confirms, and verifies in one
  command

## Limitations

- RVC has no monetary value and this software has not been audited.
- Peers are static; there is no automatic discovery, NAT traversal, TLS, or
  authentication. The HTTP transport is for local development.
- Wallet encryption protects a wallet file at rest; it does not protect a
  compromised machine, malware, or an attacker who knows the passphrase.
- No scripting language, multisig, SegWit, Taproot, or SPV wallet.

## Verify

```powershell
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
npm.cmd test
node src/cli.js demo
```

v0.2.0 was an internal foundation release and does not need to be published
separately if v0.3.0 is the first public tag.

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
topics, creates or updates the release from `docs/releases/v0.3.0.md`, uploads
the binaries and checksums, and triggers `RENDER_DEPLOY_HOOK_URL` if it is set.
A classic token needs `repo`; a fine-grained token needs Contents read/write and
Administration read/write. Create a classic token with the
[`repo` scope prefilled](https://github.com/settings/tokens/new?scopes=repo&description=RevoCoin%20publisher).
No `gh` CLI or third-party npm packages are used. The publisher refuses to run
on a dirty working tree; commit and push first, or pass `--allow-dirty`.

Pass `--skip-build`, `--skip-metadata`, `--skip-release`, `--no-qt`,
`--allow-dirty`, `--repo owner/name`, `--tag vX.Y.Z`, `--notes path`,
`--title text`, `--homepage URL`, or `--version X.Y.Z` to change individual
steps. With npm, put flags after `--`, for example
`npm.cmd run publish:github -- --skip-build`.

## Pinned repository blurb

```markdown
**RevoCoin** is a small, readable implementation of the ideas in Bitcoin's
whitepaper — its own genesis, addresses, and network. Start with
`node src/cli.js demo`, then open the explorer at `http://127.0.0.1:28444/`.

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
- a built-in block explorer with a read-only public mode
- peer sync in both implementations: chain pull, block and transaction gossip,
  cumulative-work fork choice, and reorganization
- encrypted and HD wallets in the JavaScript implementation

There is no premine. The genesis output is zero and unspendable, and every
spendable coin is mined. The proof-of-work target is intentionally easy so a
desktop can run it.

RVC has no monetary value and this is not an investment. It is a learning
project: clone it, run the demo, break it, and open issues.

Repo: <link>
```

## Repository settings checklist

Items marked automated are handled by `npm run publish:github`.

- [ ] Description pasted from the short description above. (automated)
- [ ] Topics added (all 19 above). (automated)
- [ ] Website left blank until the explorer is hosted. (or set
      `REVOCOIN_HOMEPAGE` before publishing)
- [ ] Social preview image uploaded (1280×640). (manual)
- [ ] Releases → Draft a new release → tag `v0.3.0`. (automated)
- [ ] Attach Windows Release binaries: `revocoin.exe`,
      `revocoin_tests.exe`, `revocoin-qt.exe`. (automated)
- [ ] Add SHA-256 checksums for each binary. (automated)
- [ ] Confirm the release notes repeat the no-value disclaimer. (automated)
- [ ] Pin the repository blurb or a "Start here" issue. (manual)
- [ ] Enable Issues and Discussions if you want feedback channels. (manual)
- [ ] Do not enable Sponsors or present RVC as an investment. (manual)
