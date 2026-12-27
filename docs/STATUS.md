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
