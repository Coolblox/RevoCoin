# GitHub listing kit

Copy-paste text for the repository page. Everything here is written to be
accurate about what exists today: a real C++/JavaScript chain, a local explorer,
and JavaScript peer sync. It never claims RVC has value.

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

## First release: v0.2.0

Release title:

```text
v0.2.0 — Foundation, explorer, and peer sync
```

Release notes:

```markdown
RevoCoin v0.2.0 is the first public-facing release of an educational
Bitcoin-whitepaper-style chain.

## Highlights

- Whitepaper in Bitcoin's section structure: `docs/WHITEPAPER.md`
- Fair launch: zero-value, unspendable genesis output; no premine, founder
  allocation, or token sale
- C++20 node with SHA-256d proof-of-work, UTXOs, Merkle roots, retargeting,
  halving issuance, fees, and coinbase maturity
- JavaScript reference implementation with byte-compatible consensus
- Qt desktop wallet
- Built-in HTML block explorer with block, transaction, address, and search
  pages plus JSON endpoints
- JavaScript peer sync: chain pull, transaction and block gossip,
  cumulative-work fork choice, and reorganization
- `npm run demo` — mines, pays a second wallet, confirms, and verifies in one
  command

## Limitations

- RVC has no monetary value and this software has not been audited.
- The C++ node does not yet sync from peers or reorganize; that is
  JavaScript-only in this release.
- No scripting language, multisig, SegWit, Taproot, SPV wallet, or automatic
  peer discovery.
- The HTTP node is a local development transport with no TLS or authentication.

## Verify

```powershell
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
npm.cmd test
node src/cli.js demo
```
```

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
- a built-in block explorer
- JavaScript peer sync with cumulative-work fork choice and reorganization

There is no premine. The genesis output is zero and unspendable, and every
spendable coin is mined. The proof-of-work target is intentionally easy so a
desktop can run it.

RVC has no monetary value and this is not an investment. It is a learning
project: clone it, run the demo, break it, and open issues.

Repo: <link>
```

## Repository settings checklist

- [ ] Description pasted from the short description above.
- [ ] Topics added (all 19 above).
- [ ] Website left blank until the explorer is hosted.
- [ ] Social preview image uploaded (1280×640).
- [ ] Releases → Draft a new release → tag `v0.2.0`.
- [ ] Attach Windows Release binaries: `revocoin.exe`,
      `revocoin_tests.exe`, `revocoin-qt.exe`.
- [ ] Add SHA-256 checksums for each binary.
- [ ] Confirm the release notes repeat the no-value disclaimer.
- [ ] Pin the repository blurb or a "Start here" issue.
- [ ] Enable Issues and Discussions if you want feedback channels.
- [ ] Do not enable Sponsors or present RVC as an investment.
```
