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
C++ · JavaScript · Explorer · Peer sync · Remote mining
No premine. No real value.
```

Image guidance: 1280×640 PNG, dark background (`#0c0f14`), orange accent
(`#f7931a`), the wordmark `RevoCoin`, and the line
`Educational chain · No monetary value`.

## Latest release: v0.5.0

Release title:

```text
v0.5.0 — Public block relay and remote mining
```

Release notes:

````markdown
RevoCoin v0.5.0 is an educational Bitcoin-whitepaper-style chain with two
implementations that can sync with each other. This release makes the chain
usable by more than its operator: a public node can serve the explorer and accept
finished blocks without holding a wallet, and anyone can mine against it.

## Highlights

- Public block relay mode in JavaScript and C++: `--public` (or
  `REVOCOIN_PUBLIC=1`) serves GET routes and accepts validated `POST /blocks`;
  `POST /mine` and `POST /transactions` return `403`
- The relay holds no wallet and never receives a private key. Miners fetch
  `/chain`, validate it locally, mine locally, and submit only the finished block
- Per-client-IP token buckets: 240 requests/minute and 30 block submissions/minute
  by default, tunable with `--rate-limit` and `--block-rate-limit`, with `0` to
  disable
- `--trust-proxy` uses `CF-Connecting-IP` or the first `X-Forwarded-For` entry
  when the origin sits behind a trusted tunnel or reverse proxy
- Security headers, an 8 MB body cap, request and keep-alive timeouts, bounded
  bucket tables, and idempotent duplicate block submissions
- Standalone JavaScript miner: `mine --node URL --address ADDR [--blocks N]
  [--interval S]`, with `--blocks 0` for continuous mining and automatic retries
  when the tip moves or the relay returns `429`
- C++ remote miner over `http://` with the same retry behavior
- Optional `--data FILE` on both miners: pending local transactions are carried
  onto the relay's tip, and the accepted chain is saved back to the local file
- `/health` and `/status` report `mode`, `public`, and `readOnly`
- New `docs/MINING.md`, a rewritten `docs/DEPLOY.md`, and tests for policy,
  rate limits, proxy headers, remote mining, and local mempool carry-over

## Safe public setup

Run the relay on loopback and publish it through an outbound Cloudflare Tunnel or
a VPS reverse proxy. Do not forward a router port to your home machine and do not
expose the writable node.

```powershell
# Relay host: no wallet, no mining endpoint.
node src/cli.js start --public --trust-proxy --port 28446 --data data/public-relay.json

# Any miner: validate the chain locally, mine locally, submit the block.
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --blocks 1
```

Read-only mode (`--read-only`) still exists for a pure explorer and rejects every
POST route. The two modes are mutually exclusive.

## Transaction workflow

Public relays deliberately reject `POST /transactions`, so the public mempool
cannot be filled anonymously. Keep a local chain file for wallet work, then let
the remote miner carry its pending payments into the block it submits:

```powershell
node src/cli.js send --wallet data/miner.json --to RECIPIENT --amount 1 --data data/local.json
node src/cli.js mine --node https://your-relay.example.com --address YOUR_RVC_ADDRESS --data data/local.json
```

## Verify

```powershell
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
npm.cmd test
node src/cli.js demo
```

## Limitations

- RVC has no monetary value and this software has not been audited.
- A public relay is a convenience seed and block-submission endpoint, not a
  trusted service or the whole network. Run your own node if you need one.
- Rate limits are in-memory, reset on restart, and are an abuse brake, not a
  complete denial-of-service defense. Put a tunnel or proxy with its own limits
  in front of a serious deployment.
- There is no mining pool, share accounting, or payout protocol. Each miner mines
  a full block and keeps its own coinbase reward.
- The default C++ build has no TLS. Use the JavaScript miner for an `https://`
  relay, or point the C++ miner at a local `http://` relay.
- Peers are still static; there is no automatic discovery, SPV sync, or NAT
  traversal. Miners download and validate the full chain.
- No scripting language, multisig, SegWit, Taproot, or SPV wallet.
````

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
topics, creates or updates the release from `docs/releases/v0.5.0.md`, uploads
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

Repo: <link>
```

## Repository settings checklist

Items marked automated are handled by `npm run publish:github`.

- [ ] Description pasted from the short description above. (automated)
- [ ] Topics added (all 19 above). (automated)
- [ ] Website left blank until the explorer is hosted. (or set
      `REVOCOIN_HOMEPAGE` before publishing)
- [ ] Social preview image uploaded (1280×640). (manual)
- [ ] Releases → Draft a new release → tag `v0.5.0`. (automated)
- [ ] Attach Windows Release binaries: `revocoin.exe`,
      `revocoin_tests.exe`, `revocoin-qt.exe`. (automated)
- [ ] Add SHA-256 checksums for each binary. (automated)
- [ ] Confirm the release notes repeat the no-value disclaimer. (automated)
- [ ] Pin the repository blurb or a "Start here" issue. (manual)
- [ ] Enable Issues and Discussions if you want feedback channels. (manual)
- [ ] Do not enable Sponsors or present RVC as an investment. (manual)
