# Public status log index

Weekly usage logs are published in GitHub Discussions (Announcements) and
indexed here for convenience. Each log is written at posting time from the live
relay and explorer. No price, no speculation, no estimates.

| Date | Log | Height | Supply (RVC) | Payout addresses (independent) | Non-coinbase txs | Independent relays |
| --- | --- | --- | --- | --- | --- | --- |
| 2026-12-17 | [Discussion #4](https://github.com/Coolblox/RevoCoin/discussions/4) | 311 | 15,550 | 1 maintainer + 1 unverified (0 confirmed independent) | 0 | 0 |
| 2026-12-23 | [Discussion #7](https://github.com/Coolblox/RevoCoin/discussions/7) | 32,740 | 1,637,000 | 1 maintainer + 1 confirmed independent + 4 unverified/unattributed | 15 | 0 |

The next log is due one week after the previous one. Use the template in
[`ANNOUNCE.md`](ANNOUNCE.md) and refresh the numbers from the relay's `/status`
and `/chain` first. Report only what the data shows; if nothing changed, say so.

**Peer discovery via bootstrap seeds and address gossip (2026-12-28):** The
maintainer added bounded peer discovery to the JavaScript and C++ nodes in
commit `08b3440` ("feat: add peer discovery via bootstrap seeds and address
gossip"): repeatable `--bootstrap URL` and `--bootstrap-file FILE` (one base
URL per line; blank lines and `#` comments ignored) seed discovery; static and
bootstrap peer URLs are validated and normalized to an `http://`/`https://`
origin with no credentials, path, query, or fragment before listening;
`GET /api/peers` now returns `{ peers, configured, discovered }` with
`cache-control: no-store`; reachable peers are asked for `/api/peers` at most
once per minute; gossip learns public HTTPS hostnames from any peer and
plain-HTTP local-network addresses (`localhost`, `[::1]`, `*.localhost`,
`*.local`, loopback and private `10/8`, `172.16/12`, `192.168/16` IPv4) only
from a plain-HTTP local advertiser, rejects IP literals, public plain-HTTP,
and `.internal`/`.lan`/`.home`/`.arpa` names, deduplicates against
configured/bootstrap peers, and keeps at most 8 learned peers in memory (first
64 candidates per response) without evicting configured peers. Sync,
broadcasts, and the peer count include learned peers. `src/peers.js` holds the
JavaScript rules; C++ adds matching helpers and server state in
`cpp/include/revocoin/p2p.hpp` and `cpp/src/p2p.cpp`; tests were added in
`test/peers.test.js` (5 tests) and `cpp/tests/core_tests.cpp` (3 tests).
`README.md`, `SECURITY.md`, `docs/NODES.md`, `docs/MINING.md`,
`docs/WHITEPAPER.md`, `docs/ROADMAP.md` (new unreleased v0.7.8 section),
`docs/ANNOUNCE.md`, `site/index.html`, and `CHANGELOG.md` `[Unreleased]` were
updated. Commit `3ef42d1` ("test: match address CSV filename to the generated
wallet address") fixed the pre-existing explorer CSV test, which assumed every
wallet address starts with `a` (about 1% start with `Z`); the docs-only CI run
`52286344528` for `7525398` failed on that flake (1/95). Local checks on the
rebuilt temporary 0.7.7 binary: `node --test` (95/95 with `REVOCOIN_BIN`), C++
`revocoin_tests.exe` and `ctest` (1/1), `selftest`, `node
scripts/check-site.mjs`, `node scripts/check-relays.mjs --strict` (1 entry,
height 34,388, public, accepts blocks), and `git diff --check`. CI run
`52289015748` for `08b3440` and run `52289328385` for `3ef42d1` completed
success (the latter at 2026-12-28T12:03:44Z), and the Pages run `52289015674`
for `08b3440` also succeeded. No version bump, tag, release asset,
announcement, consensus, chain/wallet-file format, or live-service change was
made; the running relay and explorer remain on v0.7.6, the registry remains at
1 relay, the operator peer URL stays out of the repository, and
`docs/relays.json` still has 1 entry. RVC has no exchange listing, no reliable
price, unaudited software, intentionally easy proof-of-work, and is
experimental currency, not an investment.

**Wallet coin inspection (2026-12-28):** The maintainer added coin-level wallet
inspection to the JavaScript and C++ command-line tools in commit `4907c4b`
("feat: add wallet coin inspection"). `wallet coins` (alias `wallet utxos`)
lists the wallet's confirmed coins with state `spendable`, `pending-spent`
(spent by a pending mempool payment), or `immature`, plus amount,
`coinbase`/`regular` type, mined height, confirmations, transaction outpoint,
and for immature coinbase rewards the maturity height. Coins locked by a
pending payment are shown as `pending-spent` rather than hidden; pending mempool
outputs are not confirmed UTXOs and are not listed until a block confirms them.
HD reports scan the same receive window as `wallet info` and spending (indices
`0..nextIndex+19`) and add `addressIndex` and `path`; `--json` emits
`{ wallet, height, summary: { balance, spendable, pendingSpent, immature }, coins }`.
`README.md`, `docs/MINING.md`, `docs/START-HERE.md`, `docs/ROADMAP.md`, and
`CHANGELOG.md` `[Unreleased]` were updated. Local checks passed: `node --test`
(90/90, with `REVOCOIN_BIN` pointing to a fresh C++ build in a temporary
directory because the running relay holds `build\Release\revocoin.exe`), C++
`ctest` (1/1), `revocoin.exe selftest`, `node scripts/check-site.mjs`,
`node scripts/check-relays.mjs --strict` (1 entry, height 34,388, public,
accepts blocks), and `git diff --check`. CI run `52282218336` for `4907c4b`
passed the C++ build, self-test, and unit suite but failed the JavaScript test
step (88/90) on two pre-existing flaky tests: the wallet tamper test wrote `00`
as the tampered last ciphertext byte (a no-op when the ciphertext already ended
in `00`, 1/256 of runs), and a mining-progress assertion expected a line from a
fast C++ block that solved inside the 1 ms throttle interval. Both were fixed in
commit `8ff1df3` ("test: make wallet tamper and mining progress checks
reliable"): the tamper test now flips the last ciphertext byte with XOR `0xff`,
and the CLI progress tests mine five blocks and accept any throttled progress
line. CI run `52284937836` for `8ff1df3` completed success at
2026-12-28T11:32:53Z with all steps green; the full local `node --test` also
passed 90/90 after the fixes. The wallet coin change was committed before the
v0.7.7 version bump; no tag, release asset,
consensus, wallet-file format, chain-file format, or live service changed, and
the running relay and explorer remained on v0.7.6. RVC has no exchange listing,
no reliable price, unaudited software, intentionally easy proof-of-work, and is
experimental currency, not an investment.

**v0.7.7 release prep (2026-12-28):** The maintainer prepared v0.7.7 for
approval in commit `c0d1320` ("release: prepare v0.7.7 mempool policy, wallet
coin inspection, and mining progress"): `package.json`, `CMakeLists.txt`, and
the C++ CLI and Qt version fallbacks were bumped to `0.7.7`; `CHANGELOG.md` was
finalized as `[0.7.7] - 2026-12-28`; new release notes were added at
`docs/releases/v0.7.7.md`; and `docs/GITHUB.md`, `docs/ROADMAP.md`,
`docs/WHITEPAPER.md` (version 0.7.7 plus a paragraph on the local mempool
admission policy), and `docs/LAUNCH.md` (announcement template) were updated.
`docs/GITHUB.md` labels v0.7.7 as "Prepared release: v0.7.7 (not yet
published)", notes that the latest published release remains v0.7.6, and leaves
the tag/publish checklist item unchecked pending maintainer approval. Local
checks on the rebuilt 0.7.7 binary passed: `revocoin.exe help` prints
"RevoCoin 0.7.7"; `node --test` (90/90), C++ `ctest` (1/1), `selftest`,
`node scripts/check-site.mjs`, `node scripts/check-relays.mjs --strict`
(1 entry, height 34,388, public, accepts blocks), and `git diff --check`. CI run
`52283217673` for `c0d1320` completed success at 2026-12-28T11:23:48Z with all
steps green. No tag, GitHub release, asset upload, announcement, or live-service
restart was made; the running relay and explorer remain on v0.7.6 and the
registry remains at 1 relay. Tagging, publishing, and announcements await
explicit maintainer approval. RVC has no exchange listing, no reliable price,
unaudited software, intentionally easy proof-of-work, and is experimental
currency, not an investment.

**Mempool admission policy (2026-12-27):** The maintainer added a local mempool
admission policy to both nodes in commit `72cc501` ("feat: add mempool admission
policy"). New transactions can be held to an optional minimum fee rate
(`--min-fee-rate N` or `REVOCOIN_MIN_FEE_RATE`, in atoms per serialized byte,
default `0`, so zero-fee transactions remain accepted while there is room); a
conflicting transaction replaces a pending transaction and all of its
descendants only when its total fee strictly exceeds the sum of their fees and
its fee rate strictly exceeds every replaced transaction's rate; and when the
5,000-transaction or 10,000,000-byte limit would be exceeded, the node evicts
childless leaves with the lowest fee rate (oldest first on a tie), never evicts
ancestors of the incoming transaction, requires the incoming fee rate to
strictly exceed every evicted leaf's rate, and commits removals only if every
check passes. Saved mempool entries and transactions rechecked after a
reorganization bypass admission, and rejected transactions return `400` with
the reason. These are local node policies, not consensus rules. `README.md`,
`docs/MINING.md`, `docs/NODES.md`, `docs/DEPLOY.md`, `docs/OUTREACH.md`,
`docs/GITHUB.md`, `docs/releases/v0.7.6.md` (noting that v0.7.6 itself has no
replacement policy), and `CHANGELOG.md` `[Unreleased]` were updated. Local
checks passed: `node --test` (85/85). CI run `52124948631` for `72cc501`
completed success at 2026-12-27T14:54:04Z with all steps green. This was an
unreleased change: no version bump, tag, release asset, consensus, wallet, or
live service changed; the running relay and explorer remained on v0.7.6. RVC
has no exchange listing, no reliable price, unaudited software, intentionally
easy proof-of-work, and is experimental currency, not an investment.

**Pinned issue #2 mining guidance (2026-12-27):** The maintainer edited pinned
issue #2 (https://github.com/Coolblox/RevoCoin/issues/2) at 14:16:18 UTC; only
lines 22 and 24 changed. Step 4 now keeps **Mine 1 block**, live progress, and
**Stop mining**, and adds: "**Live-difficulty caveat:** keep mining for testing
only. The current target is `0x1b00ffff`, about 2^48 hashes per block (roughly
2^32 times the launch target), so one PC normally takes years to find a block,
not minutes." The CLI miner lead now notes that progress prints every 5 seconds
by default and `--progress-interval 0` disables it. This was a pinned-issue text
update only; no code, consensus, relay policy, wallet, or live service changed.
RVC has no exchange listing, no reliable price, unaudited software, intentionally
easy proof-of-work, and is experimental currency, not an investment.

**CLI mining progress (2026-12-27):** The maintainer added live hash progress
to the JavaScript and C++ command-line miners in commit `2f03ae2`
("feat: add live mining progress to CLI miners"). Local and `--node` mining
now print throttled lines to stderr every 5 seconds by default
(`Mining block 1 of 2: height ..., ... hashes tried, ... kH/s`), with
`--progress-interval SECONDS` to change the cadence (fractions allowed) and
`0` to disable it; stdout keeps the existing start, `Mined`, and `Accepted`
lines. JavaScript `mineBlock`, `RevoNode.mine`, and `mineRemote` accept
optional progress callbacks every 8,192 hashes and at solve; the C++ CLI uses
the existing `Blockchain::mine` callback. `README.md`, `docs/START-HERE.md`,
`docs/MINING.md`, and `CHANGELOG.md` `[Unreleased]` were updated. This is an
unreleased change: it does not bump the version, move any tag, alter release
assets, or change consensus, mining difficulty, relay policy, wallets, or the
live services (the running relay and explorer remain on v0.7.6). Local checks
passed: `node --test` (80/80, with `REVOCOIN_BIN` pointing to a fresh C++
build in a temporary directory because the running relay holds
`build\Release\revocoin.exe`), C++ `selftest` and `ctest` (1/1),
`node scripts/check-site.mjs`, and `node scripts/check-relays.mjs --strict`
(1 entry, main relay height 34,388, public, accepts blocks). Read-only checks
during this work showed relay and explorer at height 34,388, tip
`00000000000063269b630abc8a1619d2c3eafd1175df6b931190bef6cb14d0a5`, mempool
15, and `nextBits` 453050367. CI run `52118575451` for `2f03ae2` completed
success at 14:02:25 UTC with all steps green. No live process was stopped or
restarted, and the registry remains at 1 relay. RVC has no exchange listing,
no reliable price, unaudited software, intentionally easy proof-of-work, and
is experimental currency, not an investment.

**Status (2026-12-26):** the maintainer posted the reply to `GriZZtheBiRd`'s
peer-test go-ahead in Discussion #3:
https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764257
(09:52:45 UTC). Read-only peer checks at 09:51 UTC passed: both relays at
height 34,388 with the same tip and genesis, matching blocks at sampled heights
33,775, 34,378, 34,387, and 34,388, peer `/health` 200, and external refusal
checks at `POST /mine`, `/transactions`, and `/blocks`. A temporary loopback
Node instance seeded from a copy of the explorer state truncated to height
34,188 caught up from the second relay to height 34,388 with the same tip and
genesis (temp instance stopped and removed; live relays untouched). Snapshot
at 09:51 UTC: 34,388 blocks, 1,719,400 RVC, mempool 15 on the maintainer relay
(0 on the peer relay), wallet-free public mode. The reply answered the
operator's shared-host question: the `NODES.md` guidance is a caution about
attack surface and unrelated services, not a hard registry rule; the separate
loopback-bound, resource-limited, wallet-free relay does not block the peer
test, and any registry entry must disclose the shared host and best-effort
uptime through the end of January 2027 (probably longer), no uptime guarantee.
Live next-block propagation is still pending: at the current target (`nextBits`
453050367, about 2^48 expected hashes), the JavaScript miner benchmarks around
150k H/s (decades) and single-threaded C++ is years, so the next block must
come from external hashpower. A follow-up reply posted at 10:23:45 UTC
(https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764935)
asked `GriZZtheBiRd` whether they can submit the next block(s) for both
directions and repeated the registry wording for confirmation. The registry
stays at 1 relay and the peer URL remains out of the repository (public at
`/api/peers` only).
The peer test is an independent community relay arrangement, not a
partnership, endorsement, funding, or listing/price claim. RVC has no
exchange listing, no reliable price, unaudited software, intentionally easy
proof-of-work, and is experimental currency, not an investment.

**Docs correction (2026-12-26):** The maintainer corrected stale public mining
guidance in commit `2e5047a` (README, START-HERE, MINING, WHITEPAPER,
launch-day ANNOUNCE drafts with a snapshot warning, and the static site), with
follow-up wording in `SECURITY.md`, `docs/NODES.md`, and `docs/LAUNCH.md` and a
broken relative link fix in `docs/ANNOUNCE.md`. Verified from the explorer
chain state: the launch target `0x1f00ffff` expects about 2^16 hashes per
block; the 2,016-block retarget with a 4x clamp raised difficulty 4x at each
of 16 consecutive retargets from block 4,032 through block 34,272, reaching
`0x1b00ffff` (`453050367`), about 2^48 expected hashes per block or 2^32 times
the launch work. The last completed epoch averaged 90.5 seconds per block.
Measured single-machine rates put expected time per block at decades for the
JavaScript miner (about 150k H/s) and years for single-threaded C++ (about
1.5–1.9 MH/s); the Qt Network page shows hashes tried, hash rate, and **Stop
mining**, while CLI miners print no live hash progress. Local checks passed:
`node scripts/check-site.mjs`, `node scripts/check-relays.mjs --strict`
(1 entry, height 34,388, public, accepts blocks), `node --test` (73/73), and
`git diff --check`. Pages run `51937920035` succeeded at 10:58:50 UTC and both
the public Pages site and static mirror returned HTTP 200 with the new wording;
CI run `51937920127` for `2e5047a` succeeded at 11:03:55 UTC. No code,
consensus rule, relay policy, or live service changed; the registry remains at
1 relay. RVC has no exchange listing, no reliable price, unaudited software,
intentionally easy proof-of-work, and is experimental currency, not an
investment.

**Status (2026-12-25):** v0.7.6 is published with pending-locked wallet balances
and the single-transaction size cap. The maintainer relay and explorer restarted
on v0.7.6 with the same 15 pending mempool transactions, and relay, explorer,
and site lookups now report pending-locked coins. Snapshot at writing: height
34,388, supply 1,719,400 RVC, mempool 15, wallet-free public relay, 1 listed
relay and 0 independent relays in the registry. The configured peer relay's
read endpoints answered with the same height and tip but a mempool of 0; formal
peer checks and the operator's go-ahead are still pending, so the peer URL stays
out of the repository and the registry stays at 1. The peer test is an
independent community relay arrangement, not a partnership, endorsement,
funding, or listing/price claim. RVC has no exchange listing, no reliable price,
unaudited software, intentionally easy proof-of-work, and is experimental
currency, not an investment.

**Status (2026-12-24):** The maintainer relay attached the independent operator
`GriZZtheBiRd`'s planned HTTPS relay as its outbound `--peer` (commit `24adffc`),
restarted with the peer preserved by the local watchdog task, and confirmed the
attachment in Discussion #3
(https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20693230)
and by email. Because v0.7.5 publishes configured outbound peers at
`GET /api/peers`, the peer URL is publicly visible there; it is not recorded in
this repository. Snapshot at posting: height 33,117, mempool 2, wallet-free
public relay; the second relay was still offline and its hostname did not
resolve from the maintainer machine, so the registry remains at 1 relay and no
peer sync had run yet. The peer test is an independent community relay
arrangement, not a partnership, endorsement, funding, or listing/price claim.

**Status (2026-12-23):** second weekly log posted as
[Discussion #7](https://github.com/Coolblox/RevoCoin/discussions/7) with the
snapshot 32,740 blocks, 1,637,000 RVC, 15 confirmed non-coinbase transactions,
6 mining payout addresses (1 maintainer, 1 publicly confirmed independent
`aD8HqWnZdjaRJsY4VQ7dTX9RtSn1ebjbAT` belonging to `GriZZtheBiRd`, and 4 with
unverified/unattributed owners), 1 listed relay and 0 independent relays live.
The independent second-relay peer test is still in preparation. The next log is
due around 2026-12-30; refresh `/status` and `/chain` before writing it.

**Correction (2026-12-21):** in the 2026-12-17 log, `aMXAqyxWH3mGRJJwSpW5aXbhEXNXeReKCm`
is the maintainer's address, while `a3m7Cb8zcoF7c1rVvvYX5fhnqGUrymPrrG` is not a
confirmed maintainer address and its owner is unverified. The original log
incorrectly listed both as controlled by the maintainer. Separately,
`aD8HqWnZdjaRJsY4VQ7dTX9RtSn1ebjbAT` was not in the height-311 snapshot; its
owner, `GriZZtheBiRd`, publicly confirmed in issue #5 on 2026-12-20 that it is
their mining/test address. It is an independent community miner address, not a
maintainer address and not an endorsement or partnership.
