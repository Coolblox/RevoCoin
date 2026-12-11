# RevoCoin

**A separate, educational Bitcoin-whitepaper-style chain.**

RevoCoin is not Bitcoin. It has its own genesis block, address version, ports,
and data files, and it never connects to the Bitcoin network or uses BTC. It
exists to make the ideas in Satoshi Nakamoto's whitepaper readable and runnable:
signed transactions, UTXOs, a hash-linked timestamp server, proof-of-work,
Merkle commitments, halving issuance, fees, wallets, a block explorer, and a
small peer network.

- [Whitepaper](docs/WHITEPAPER.md)
- [Roadmap](docs/ROADMAP.md)
- [Launch kit](docs/LAUNCH.md)
- [GitHub listing kit](docs/GITHUB.md)
- [Changelog](CHANGELOG.md)
- [Contributing](CONTRIBUTING.md)
- [License](LICENSE)

> RVC has no monetary value. Do not use this software to custody assets.

## Why this project

- **Fair launch:** the genesis output is zero and unspendable. There is no
  premine, founder allocation, or initial sale. Every spendable coin is mined.
- **Two implementations:** a C++20 node using Bitcoin Core's audited
  `libsecp256k1`, and a readable JavaScript reference implementation.
- **Byte-level parity:** genesis, addresses, deterministic low-S signatures,
  signature hashes, transaction ids, and Merkle roots agree across both.
- **A real explorer:** blocks, transactions, addresses, UTXOs, mempool, and
  search are served locally without a database.
- **Bitcoin-style fork choice:** the JavaScript node follows the branch with the
  most cumulative proof-of-work and reorganizes when a better branch arrives.
- **Honest limits:** no scripting language, no SPV wallet, no production P2P
  discovery, no audit, and no real-world value.

## Quick start

### Desktop wallet

```powershell
.\build-qt\Release\revocoin-qt.exe
```

Create a wallet, mine 100 blocks so the first coinbase rewards mature, then send
a payment and mine a block to confirm it. The GUI stores state under Qt's
per-user `AppDataLocation` (typically `%APPDATA%\RevoCoin\RevoCoin`).

### First transaction demo

```powershell
node src/cli.js demo
```

This runs entirely in memory: it mines 101 blocks, pays a second wallet
10 RVC, confirms the payment, checks the chain, and prints the addresses, txid,
block hash, and balances. It touches no persisted wallet or chain file.

### Build the C++ node

Requirements: CMake 3.24+, Visual Studio C++ build tools, Git, and an internet
connection on first configure so CMake can fetch the pinned `libsecp256k1`
v0.7.1 source.

Use the generator installed on your machine. The examples use the Visual Studio
2026 generator; substitute `Visual Studio 17 2022` if that is what you have.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
```

CMake may print a non-fatal warning and return a nonzero exit code after
building. Check that `build\Release\revocoin.exe` and `revocoin_tests.exe` exist
and run.

### Qt desktop wallet

```powershell
cmake -S . -B build-qt -G "Visual Studio 18 2026" -A x64 -DREVOCoin_BUILD_GUI=ON
cmake --build build-qt --config Release
.\build-qt\Release\revocoin-qt.exe
```

`Mine 100` matures the first coinbase rewards. `Mine block` confirms a payment
that is waiting in the mempool.

## Explorer and node

Start the JavaScript node:

```powershell
node src/cli.js start
```

Then open:

```text
http://127.0.0.1:28444/
```

The default port `28444` is outside Bitcoin's mainnet, testnet, signet, and
regtest port ranges. The server binds only to `127.0.0.1`.

HTML pages:

- `/` and `/explorer` — dashboard, latest blocks, mempool
- `/block/:height` or `/block/:hash` — block detail
- `/tx/:txid` — transaction detail, inputs, outputs, fee
- `/address/:address` — balance, spendable balance, UTXOs, activity
- `/search?q=...` — block, transaction, or address search

JSON endpoints:

- `GET /status`, `GET /chain`, `GET /mempool`
- `GET /balance/:address`, `GET /utxos/:address`
- `GET /api/block/:id`, `GET /api/tx/:id`, `GET /api/address/:address`
- `GET /api/peers`
- `POST /transactions`, `POST /blocks`, `POST /mine`

The explorer derives address activity by scanning the chain and mempool; there
is no separate address index yet.

## Peer network

Start two local nodes with a static peer relationship:

```powershell
node src/cli.js start --port 28444 --data data/node-a.json
node src/cli.js start --port 28445 --peer http://127.0.0.1:28444 --data data/node-b.json
```

The JavaScript node:

- pulls `/chain` from each configured peer;
- validates the candidate chain from genesis;
- switches to it only when it has more cumulative proof-of-work;
- revalidates pending transactions against the winning branch;
- broadcasts new transactions and blocks with `POST`.

This is enough to demonstrate Bitcoin's network and fork-choice rules. Peers are
static; there is no automatic discovery, NAT traversal, TLS, authentication, or
public-network hardening. The C++ node and Qt wallet currently extend their own
best chain and do not yet implement peer sync or reorganization. That work is on
the [roadmap](docs/ROADMAP.md).

## Consensus parameters

| Parameter | Value |
| --- | --- |
| Genesis hash | `00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0` |
| Genesis timestamp | `1735689600` (2025-01-01 UTC) |
| Genesis message | `RevoCoin genesis: peer-to-peer electronic cash` |
| Address version byte | `0x52` |
| Address encoding | Base58Check over `version || HASH160(compressed pubkey) || checksum` |
| Hashing | SHA-256d; HASH160 = RIPEMD-160(SHA-256(x)) |
| Serialization | Little-endian fixed-width integers; length-prefixed keys and signatures |
| Curve | secp256k1, compressed keys, low-S ECDSA |
| Block target spacing | 600 seconds |
| Retarget interval | 2,016 blocks |
| Retarget clamp | 4x maximum adjustment per retarget |
| Proof-of-work limit | compact `0x1f00ffff` (easy, so a desktop can mine) |
| Coinbase maturity | 100 blocks |
| Block size limit | 1,000,000 bytes |
| Transaction size limit | 100,000 bytes |
| Block transaction limit | 10,000 |
| Mempool limits | 5,000 transactions / 10,000,000 bytes |
| Median-time-past window | last 11 blocks |
| Future timestamp tolerance | 2 hours |
| Initial subsidy | 50 RVC |
| Halving interval | 210,000 blocks |
| Maximum supply | 21,000,000 RVC |
| Smallest unit | 0.00000001 RVC |

A coinbase commits to its height through `previous_output.index`. Its output is
unspendable for 100 blocks. A genesis output has amount 0 and is not added to
the UTXO set.

## C++ CLI

Defaults: `--data data/revocoin-chain.dat`, `--wallet data/wallet.dat`.

```powershell
.\build\Release\revocoin.exe init --data data/revocoin-chain.dat
.\build\Release\revocoin.exe wallet create --wallet data/alice.dat
.\build\Release\revocoin.exe wallet info --wallet data/alice.dat --data data/revocoin-chain.dat

# Mine 101 blocks so the first coinbase rewards mature.
.\build\Release\revocoin.exe mine --address ADDR --blocks 101 --data data/revocoin-chain.dat

.\build\Release\revocoin.exe balance ADDR --data data/revocoin-chain.dat
.\build\Release\revocoin.exe send --wallet data/alice.dat --to ADDR --amount 12.5 --fee 0.001 --data data/revocoin-chain.dat
.\build\Release\revocoin.exe mine --address ADDR --data data/revocoin-chain.dat
.\build\Release\revocoin.exe status --data data/revocoin-chain.dat
.\build\Release\revocoin.exe validate --data data/revocoin-chain.dat
```

Other commands:

- `selftest` runs crypto, mining, maturity, spending, and persistence checks.
- `compat` prints fixed vectors for the JavaScript parity test and can verify a
  supplied signature:
  `revocoin compat --digest HEX [--check-signature HEX --check-public-key HEX]`.

The chain file stores the full block history and mempool in a versioned binary
format (`RVCC`). Loading replays and validates every block before accepting the
file.

## JavaScript CLI

Defaults: `--data data/revocoin-node.json`, `--wallet data/wallet.json`.

```powershell
node src/cli.js init
node src/cli.js wallet create --wallet data/alice.json
node src/cli.js wallet create --wallet data/bob.json
node src/cli.js demo

node src/cli.js mine --address ADDR --blocks 101 --data data/revocoin-node.json
node src/cli.js balance ADDR --data data/revocoin-node.json
node src/cli.js send --wallet data/alice.json --to ADDR --amount 12.5 --fee 0.001 --data data/revocoin-node.json
node src/cli.js mine --address ADDR --data data/revocoin-node.json
node src/cli.js status --data data/revocoin-node.json
node src/cli.js validate --data data/revocoin-node.json
node src/cli.js start --port 28444
```

`--peer URL` may be repeated when starting a node.

## Tests and C++/JavaScript parity

```powershell
# C++ self-test and unit suite
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
ctest --test-dir build -C Release --output-on-failure

# JavaScript suite, including the C++ parity test when the binary is built
npm.cmd test
```

`test/compat.test.js` invokes `revocoin compat` when
`build\Release\revocoin.exe` exists. It checks that both implementations agree on:

- the pinned genesis hash;
- secret key `1` → compressed public key and address;
- RFC 6979 deterministic low-S ECDSA signature bytes;
- a fixed transaction's signature hash, unsigned txid, signature, and signed
  txid.

The JavaScript suite also covers the explorer, peer sync, gossip, cumulative-work
fork choice, and chain reorganization. If the C++ binary is not present, the
parity test is skipped and the rest of the suite still runs.

## Data formats

The two implementations do not share storage files:

- **C++ chain:** binary `RVCC` file with block history and mempool. Loading
  replays all blocks.
- **C++ wallet:** text file `RevoCoin wallet v1`, `secret=<hex>`,
  `address=<base58>`.
- **JavaScript node:** JSON with the block array and mempool.
- **JavaScript wallet:** JSON with the address, compressed public key, and
  PKCS#8 PEM private key.

Private keys are stored unencrypted. The files are permission-restricted where
the platform supports it, but this is not a hardware wallet or secure key store.

## Source layout

- `cpp/include/revocoin/` — C++ interfaces.
- `cpp/src/crypto.cpp` — SHA-256, RIPEMD-160, Base58Check, HASH160, secp256k1.
- `cpp/src/chain.cpp` — serialization, signatures, blocks, Merkle roots,
  proof-of-work, retargeting, UTXO set, mempool, mining, validation, persistence.
- `cpp/src/wallet.cpp` — wallet files, coin selection, transaction construction.
- `cpp/src/main.cpp` — C++ CLI, self-test, compatibility vectors.
- `cpp/gui/` — Qt 6 desktop wallet.
- `cpp/tests/core_tests.cpp` — C++ test suite.
- `src/core.js` — JavaScript consensus and cryptography.
- `src/node.js` — JavaScript chain, UTXO set, mempool, reorgs, explorer lookups.
- `src/server.js` — local HTTP transport, explorer, peer sync.
- `src/cli.js` — JavaScript CLI and launch demo.
- `docs/` — whitepaper, roadmap, and launch kit.
- `test/` — Node test runner tests, including cross-implementation parity.
- `.github/workflows/ci.yml` — Windows C++ and JavaScript CI.

## Security boundary

This is a learning project, not a currency:

- No independent security audit, fuzzing, or formal verification.
- No wallet encryption, hardware signing, or key backup flow.
- No automatic peer discovery, block relay incentives, eclipse/DoS defenses, or
  public-network hardening.
- The C++ node does not yet reorganize or sync from peers.
- The HTTP node is a local development transport with no authentication or TLS.
- Proof-of-work is intentionally easy; the chain has no market scarcity.
- Only compressed single-key P2PKH-style ownership is implemented. There is no
  script language, multisig, SegWit, or Taproot.
- Consensus changes can invalidate stored development chains. Delete your local
  data after pulling incompatible changes.

Do not assign real monetary value to RVC and do not use this software to custody
assets.
