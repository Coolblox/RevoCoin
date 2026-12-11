# Changelog

All notable changes to RevoCoin are documented here.

## [0.2.0] — 2026-12-11

### Added

- RevoCoin whitepaper in Bitcoin's section structure (`docs/WHITEPAPER.md`).
- Bitcoin-style roadmap and launch checklist (`docs/ROADMAP.md`).
- Built-in HTML block explorer with block, transaction, address, and search
  pages.
- JSON explorer endpoints: `/api/block/:id`, `/api/tx/:id`,
  `/api/address/:address`, and `/api/peers`.
- JavaScript peer synchronization: static peers, full-chain pull, transaction
  and block gossip, cumulative-work fork choice, and chain reorganization.
- `demo` command that mines a mature reward, makes the first payment, confirms
  it, and verifies the chain without touching persisted data.
- Multiple `--peer` support for the JavaScript node.
- MIT license, contribution guide, and changelog.

### Changed

- The JavaScript node now revalidates pending transactions after a
  reorganization and drops conflicts.
- Explorer lookups accept block heights, both hash display orders, both
  transaction-id display orders, and RevoCoin addresses.
- The local HTTP body limit remains 8,000,000 bytes to accommodate maximum-size
  blocks encoded as JSON hex.
- README now covers the whitepaper, explorer, demo, peer sync, and honest
  limitations.

### Fixed

- Coinbase maturity checks cannot underflow on malformed UTXO heights.
- Base58 encoding and decoding round-trip empty and leading-zero byte strings.
- Pure-BigInt secp256k1 signing and verification match the C++ libsecp256k1
  implementation byte for byte.
- Duplicate transactions are rejected instead of silently accepted.
- Mempool mining fees are counted correctly when transactions are selected.

## [0.1.0] — 2026-12-11

### Added

- C++20 node with SHA-256, RIPEMD-160, Base58Check, secp256k1 keys, and
  low-S deterministic ECDSA.
- UTXO chain, proof-of-work, Merkle roots, retargeting, halving issuance,
  fees, and coinbase maturity.
- C++ CLI, self-test, unit tests, and Qt desktop wallet.
- JavaScript reference implementation with byte-compatible consensus.
- Local HTTP JSON transport and CLI.
- C++/JavaScript compatibility tests.
