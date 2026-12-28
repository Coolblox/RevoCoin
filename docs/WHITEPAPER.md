# RevoCoin: A Peer-to-Peer Electronic Cash System

**Version 0.7.7 — December 2026**

> RevoCoin is an independent, experimental peer-to-peer currency inspired by the
> design of Bitcoin. It is not Bitcoin, does not connect to the Bitcoin network,
> and has no exchange listing or reliable market price today. This paper
> describes the rules implemented by this repository; it is not an investment
> document, and the software has not been audited.

## Abstract

RevoCoin is a deliberately small peer-to-peer electronic cash system. It follows
the structure of Satoshi Nakamoto's Bitcoin whitepaper: coins are transferred
with digital signatures, transactions are committed into a hash-linked chain of
blocks, proof-of-work makes rewriting history expensive, and miners are paid a
subsidy plus transaction fees. The project exists to make those ideas readable,
testable, and runnable on an ordinary desktop.

RevoCoin has its own genesis block, address version, ports, and data formats. It
never connects to Bitcoin and cannot spend BTC. The C++ node and the JavaScript
reference implementation share the same serialization, hashing, address, and
signature rules, so they can validate each other's data byte for byte.

## 1. Introduction

A payment system normally depends on a trusted third party to prevent double
spending. The trusted party maintains the ledger, decides which transactions are
final, and can reverse or censor payments. A peer-to-peer system replaces that
trust with public verification: every participant can check the same history and
reach the same conclusion about which coins exist and who may spend them.

The core question is ordering. A digital signature proves that a key authorized a
transfer, but it does not prove that the same coin was not signed to two
different recipients. RevoCoin orders transactions into blocks, links each block
to the previous one with a cryptographic hash, and requires proof-of-work for
each block. A participant accepts the branch with the most cumulative
proof-of-work. Changing a confirmed transaction would require redoing the work
for that block and every block after it.

This paper describes the rules RevoCoin actually implements. It also states
plainly what is missing. RevoCoin is not a production payment network, has not
been audited, and intentionally uses an easy proof-of-work target compared with
Bitcoin. Retargeting can still make live blocks slow for one desktop; see
[current difficulty and expected
time](MINING.md#current-difficulty-and-expected-time).

## 2. Transactions

Coins are not account balances. They are outputs of previous transactions. Each
output contains an amount and the HASH160 of a compressed secp256k1 public key.
To spend an output, a transaction input references the previous transaction id
and output index, supplies the compressed public key, and carries a
DER-encoded ECDSA signature.

Signatures use deterministic nonces (RFC 6979) and are normalized to low-S form.
The signature hash commits to a domain separator, the transaction version, lock
time, every input's previous outpoint, the index being signed, and every output's
amount and address hash. This prevents signatures from being moved between
inputs, transactions, or chains.

An address is Base58Check over:

```
version byte (0x52) || HASH160(compressed public key) || first 4 bytes of SHA-256d
```

The transaction id is SHA-256d of the canonical binary serialization. Integers
are little-endian and fixed-width; public keys and signatures are length
prefixed. The C++ and JavaScript implementations produce identical bytes for
these operations, and the test suite pins a shared vector.

A coinbase transaction has exactly one input whose previous transaction id is
zero and whose output index is the block height. This commits the coinbase to
its height. The coinbase is unsigned. A genesis output has amount zero and is
never added to the spendable UTXO set.

## 3. Timestamp Server

Each block header is 80 bytes:

```
version (4) || previous hash (32) || Merkle root (32) ||
timestamp (4) || compact target (4) || nonce (4)
```

The block hash is SHA-256d of those 80 bytes. Hashes are displayed in Bitcoin's
reversed byte order, so a hash beginning with zero characters in display order
corresponds to a numerically small value.

The Merkle root commits to every transaction in the block. RevoCoin uses the
Bitcoin construction: pair adjacent hashes, duplicate the final hash when a level
has an odd count, and repeat until one root remains. The JavaScript core can
build and verify inclusion proofs for a transaction.

## 4. Proof-of-Work

A block is valid only if its hash, interpreted as a 256-bit little-endian
integer, is less than or equal to the target encoded in its header. Miners vary
the nonce until this condition holds. The initial compact target is
`0x1f00ffff`, which is intentionally easy to mine on a desktop. The live target
is different: retargeting has raised difficulty since launch, so a desktop is
unlikely to find a live block quickly. See [current difficulty and expected
time](MINING.md#current-difficulty-and-expected-time).

The target is retargeted every 2,016 blocks so that blocks average one every 600
seconds. The elapsed time is clamped to between one quarter and four times the
target timespan, then the target is scaled proportionally. The target is capped
at the chain's proof-of-work limit.

Additional timestamp rules:

- A block timestamp must be greater than the median of the previous 11 blocks.
- A block timestamp may not be more than two hours in the future.
- Both nodes accept valid side branches and reorganize to the branch with more
  cumulative proof-of-work.

The pinned genesis block is:

```
00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0
```

Its timestamp is `1735689600` (2025-01-01 UTC), and its coinbase message is
`RevoCoin genesis: peer-to-peer electronic cash`.

## 5. Network

The whitepaper's network steps are:

1. New transactions are broadcast to all nodes.
2. Each node collects valid transactions into a block.
3. Each node works on finding a proof-of-work for its block.
4. When a node finds a proof-of-work, it broadcasts the block.
5. Nodes accept the block only if all transactions are valid and unspent.
6. Nodes express acceptance by working on the next block, using the accepted
   block's hash as the previous hash.
7. Nodes always follow the branch with the most cumulative proof-of-work, and
   fetch missing blocks when a branch is longer.

RevoCoin implements this in both implementations with a small HTTP transport. A
node pulls `/chain` from each known peer, imports a branch only when it has more
cumulative work, and broadcasts new transactions and blocks with `POST`.
Operator-supplied peers come from `--peer` and from bootstrap seeds
(`--bootstrap` / `--bootstrap-file`). Nodes may also exchange addresses through
`GET /api/peers`: public HTTPS hostnames can be learned from any peer, while
plain-HTTP local-network addresses are learned only from plain-HTTP local peers.
At most 8 learned peers are kept in memory, and configured or bootstrap peers
are never evicted. There are no DNS seeds, NAT traversal, or authentication. The
transport is local-development software, not a public internet protocol.

A public relay can expose the read routes, validate signed transactions at
`POST /transactions`, and accept finished blocks at `POST /blocks`, while
refusing `POST /mine` so mining stays local. It is a convenience seed and
transaction/block relay, not a trusted service: wallets and miners validate the
chain they download, and miners submit a block only after doing their own
proof-of-work. The relay host holds no wallet or private key. Separate per-client
rate limits cover all requests, transaction submissions, and block submissions;
they are an abuse brake, not a complete denial-of-service defense.

Both node implementations apply a local mempool admission policy to new
transactions: an optional minimum fee rate in atoms per serialized byte
(default 0), replacement by fee for conflicts and their descendants, and
fee-rate eviction of childless leaves when the mempool limits are reached.
These are local node policies, not consensus rules; two nodes with different
settings may accept or reject different transactions. Saved mempool entries
and transactions rechecked after a reorganization bypass admission so a strict
policy does not block startup or a valid reorganization. See
[`MINING.md`](MINING.md#mempool-admission-policy) for the exact rules.

The C++ node and the JavaScript node use the same route names and the same block
and transaction JSON, so they can sync with each other directly. The Qt wallet
validates and extends its own local chain and does not join the peer network.
That limitation is documented rather than hidden.

## 6. Incentive

The first block in a halving period pays 50 RVC. The subsidy halves every
210,000 blocks and becomes zero after 63 halvings, keeping the total supply below
21,000,000 RVC. A miner may claim the subsidy plus the sum of fees from included
transactions. A coinbase may not claim more than that amount.

Coinbase outputs mature after 100 blocks. A transaction that spends a coinbase
earlier is invalid, even if it is otherwise signed correctly. Transaction fees
are the difference between the total value of the inputs and the total value of
the outputs.

There is no premine, founder allocation, or initial coin sale. The genesis
output is unspendable, and every spendable coin in a fresh chain is created by
proof-of-work.

## 7. Reclaiming Disk Space

The Merkle root allows a block header to commit to all of its transactions in 32
bytes. A verifier that trusts the chain's proof-of-work can authenticate a
transaction with a short Merkle branch instead of the full block.

RevoCoin does not yet implement block pruning or a header-only mode. The C++
node stores full block history in an `RVCC` binary file; the JavaScript node
stores a JSON block array. Removing old transaction data while keeping headers
is a future upgrade.

## 8. Simplified Payment Verification

The JavaScript core exposes Merkle proof helpers. A lightweight client can
check that a transaction is included in a block whose header is part of the
best-work chain without replaying every transaction.

There is no separate SPV wallet application. A production SPV client would also
need header synchronization, a Sybil-resistant discovery layer, and a clear
trust model for unconfirmed transactions. RevoCoin does not claim those features
yet.

## 9. Combining and Splitting Value

A transaction may have multiple inputs and multiple outputs. Wallets select
unspent outputs, create one or more payment outputs, and return change to an
address controlled by the wallet. This is the same UTXO model used by Bitcoin,
implemented without a scripting language.

Only compressed single-key public-key-hash ownership is supported. There is no
multisignature, P2SH, SegWit, Taproot, or arbitrary script interpreter. Those
features are future work, not implied by the address format.

## 10. Privacy

Addresses keep public keys off the face of a payment, but the chain is public.
The JavaScript HD wallet rotates receive addresses and returns change to a fresh
derived address, which reduces accidental reuse. RevoCoin does not implement coin
joins, confidential amounts, or network-layer privacy. A determined observer can
still cluster addresses and trace flows. Privacy is a research area, not a
guarantee of this project.

## 11. Calculations

The whitepaper models an attacker who controls a fraction `q` of hash power and
tries to catch up with the honest chain. The probability of success falls
exponentially as the attacker falls further behind. RevoCoin uses SHA-256d and
the same proof-of-work comparison, so the mathematical structure is familiar.

However, RevoCoin's proof-of-work target is deliberately easy compared with
Bitcoin, and the network's total hash rate is small. An attacker with modest
specialized hardware or rented hash power could rewrite a short chain, and
there is no market price or independent hash power protecting it. The
calculations explain the mechanism; they do not make this chain secure against a
determined attacker.

## 12. Conclusion

RevoCoin implements the central mechanics of the Bitcoin whitepaper in a small,
auditable codebase: digital signatures, UTXOs, a timestamp server, Merkle
commitments, proof-of-work, difficulty adjustment, halving issuance, fees,
coinbase maturity, wallets, encrypted and HD keys, a GUI, a JSON node, an
explorer, and two peer implementations that sync and reorganize using cumulative
work.

It is deliberately not Bitcoin. It has a different genesis block, address
version, ports, data files, and threat model. It has no exchange listing, market
maker, or reliable market price today, and no security audit. Its value is as
working currency software: every rule can be read, run, broken, and tested.

## References

1. S. Nakamoto, *Bitcoin: A Peer-to-Peer Electronic Cash System*, 2008.
   <https://bitcoin.org/bitcoin.pdf>
2. Bitcoin Core, `libsecp256k1`.
   <https://github.com/bitcoin-core/secp256k1>
3. RFC 6979, *Deterministic Usage of the Digital Signature Algorithm (DSA) and
   Elliptic Curve Digital Signature Algorithm (ECDSA)*.
4. Base58Check encoding, as used by Bitcoin addresses.

## Appendix: Consensus parameters

| Parameter | Value |
| --- | --- |
| Genesis hash | `00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0` |
| Genesis timestamp | `1735689600` |
| Address version | `0x52` |
| Hash function | SHA-256d; HASH160 = RIPEMD-160(SHA-256(x)) |
| Curve | secp256k1, compressed keys, low-S ECDSA |
| Target spacing | 600 seconds |
| Retarget interval | 2,016 blocks |
| Retarget clamp | 4x per retarget |
| Initial target | compact `0x1f00ffff` |
| Block size limit | 1,000,000 bytes |
| Transaction size limit | 100,000 bytes |
| Coinbase maturity | 100 blocks |
| Initial subsidy | 50 RVC |
| Halving interval | 210,000 blocks |
| Maximum supply | 21,000,000 RVC |
| Smallest unit | 0.00000001 RVC |
| Median-time-past window | 11 blocks |
| Future timestamp tolerance | 2 hours |
