# Official accounts and profile kit

Status on 2026-12-25. This file records public account information only. Passwords,
authenticator secrets, and backup codes are **not** stored in this repository.

## Created accounts

| Service | Identity | Status | 2FA |
| --- | --- | --- | --- |
| Email | `revocoin.rvc@gmail.com` | Created and signed in. Display name `RevoCoin RVC`; birth date 1990-01-01; gender rather not say. Recovery email and phone not added yet. | Google account protections left at defaults; recovery setup incomplete. |
| X | [`@RevoCoinRVC`](https://x.com/RevoCoinRVC) | Created, email verified, profile and artwork live. | Authenticator app enabled; backup code saved privately. |
| Reddit | [`u/RevoCoinRVC`](https://www.reddit.com/user/RevoCoinRVC/) | Created, email verified, profile and artwork live. | Authenticator app enabled; 10 backup codes saved privately. |
| Bitcoin Talk | [`RevoCoinRVC`](https://bitcointalk.org/index.php?action=profile;u=3778060) (user ID 3778060) | Created and signed in. Profile fields saved; launch thread posted in Announcements (Altcoins). | Authenticator app enabled and verified on the account settings page. Secret saved privately. |

Handles were chosen to match across platforms. Never buy followers, engagement,
volume, or promotion; never mass-DM; never ask for a seed phrase or private key.
Do not run signup or posting bots.

## Live profiles

### X

- **Handle:** `@RevoCoinRVC`
- **Display name:** `RevoCoin (RVC)`
- **Location:** `Independent`
- **Website:** `https://coolblox.github.io/RevoCoin/`
- **Bio (153 characters):**

  ```text
  Independent proof-of-work currency. Fair launch: no premine, no founder allocation, no token sale. Experimental, unaudited, no listing or reliable price.
  ```

- **Artwork:** `site/social/avatar-400.png` uploaded as avatar;
  `site/social/banner-1500x500.png` uploaded as header. Both were checked live
  on the public profile.
- **2FA:** authenticator app enabled and verified. The backup code is kept only
  in the private credential file.

### Reddit

- **Username:** `u/RevoCoinRVC`
- **Display name:** `RevoCoin (RVC)`
- **About (200 characters, the profile maximum):**

  ```text
  Maintainer account for RevoCoin (RVC), independent SHA-256d PoW currency. No premine, no founder allocation, no token sale. Experimental, unaudited, no listing or reliable price. Relay may be offline.
  ```

- **Artwork:** the RevoCoin avatar and banner were rendered into Reddit's upload
  inputs. Reddit serves the profile avatar at 256x256 and crops the banner to
  1280x384; both were checked visually after saving.
- **2FA:** authenticator app enabled and verified. Ten backup codes are kept
  only in the private credential file.

## Pending steps

### Reddit community

`r/RevoCoin` does not exist: a Reddit community search returned no matching
subreddit, and opening the subreddit redirected to search results. Two creation
attempts from the brand-new `u/RevoCoinRVC` account were rejected with Reddit's
generic "please wait a few seconds and try again" and "That was a tricky one"
messages. Do not retry in a loop or try to work around the limit. Wait for the
account to age, then try `r/RevoCoin` again with the copy below; use
`r/RevoCoinRVC` only if the first choice is taken.

**Status 2026-12-17:** the account is less than one day old, so community
creation and the Reddit launch post remain deferred. Check account age before
any retry; do not attempt creation repeatedly.

**Proposed title:** `RevoCoin (RVC) — independent proof-of-work currency`

**Proposed description:**

```text
Official updates for RevoCoin (RVC): an independent SHA-256d proof-of-work currency with its own genesis, addresses, ports, and files. Fair launch: no premine, no founder allocation, no token sale. Experimental, unaudited, no exchange listing, no reliable price. Maintainer-run: u/RevoCoinRVC. Relay and explorer may be offline.
```

Use the community only for release notes, network updates, and technical
questions from `docs/ANNOUNCE.md`, never for price talk.

### Bitcoin Talk

- **Account:** `RevoCoinRVC`, user ID `3778060`
- **Profile:** https://bitcointalk.org/index.php?action=profile;u=3778060
- **Location:** `Independent`
- **Website title:** `RevoCoin (RVC)`
- **Website URL:** `https://coolblox.github.io/RevoCoin/`
- **Hide email:** checked
- **2FA:** authenticator app enabled and verified on 2026-12-17. The TOTP
  secret is kept only in the private credential file.
- **Launch thread:** https://bitcointalk.org/index.php?topic=5603230.0
  (`[ANN][RVC] RevoCoin - independent SHA-256d PoW, no premine, live relay`),
  posted in **Announcements (Altcoins)** at height 311, supply 15,550 RVC.

New Bitcoin Talk accounts are often restricted at first. Follow the forum's
prompts and rules; do not pad posts to raise activity.

**Status 2026-12-19:** the v0.7.2 reply was posted as post #3 on the launch
thread (URL and snapshot under "Release updates" below). The login form needs
the password, the 2FA code, and a human hCaptcha check; the account owner must
complete the hCaptcha check — never bypass it. New accounts may still have
posting limits.

## Profile assets

Rendered from the existing RevoCoin logo; no stock artwork.

| File | Size | Use |
| --- | --- | --- |
| `site/social/avatar-400.png` | 400x400 | X avatar, Reddit avatar, Bitcoin Talk avatar |
| `site/social/banner-1500x500.png` | 1500x500 | X header, Reddit profile banner |

## Launch posts

Use `docs/ANNOUNCE.md` for the canonical facts block and drafts. Before every
post, refresh the live values:

```powershell
Invoke-RestMethod https://desktop-b5l3vi2.tail1fad98.ts.net/status
```

Use `height` for the block height and divide `unspent` by `100000000` for the
supply in RVC. A snapshot from launch day is height 311, supply 15,550 RVC.

Published launch posts:

1. **Bitcoin Talk thread** in Announcements (Altcoins):
   https://bitcointalk.org/index.php?topic=5603230.0
   (height 311, supply 15,550 RVC at posting time).
2. **X thread** from `@RevoCoinRVC`, six posts:
   - https://x.com/RevoCoinRVC/status/2133580035068162087
   - https://x.com/RevoCoinRVC/status/2133580131117445214
   - https://x.com/RevoCoinRVC/status/2133580329285751239
   - https://x.com/RevoCoinRVC/status/2133580405379154199
   - https://x.com/RevoCoinRVC/status/2133580475818184841
   - https://x.com/RevoCoinRVC/status/2133580569963352233
3. **Reddit post** only where rules allow it, starting with the project
   community once subreddit creation succeeds. Do not cross-post the same text
   to many communities on the same day. Deferred until the account has some age.
4. **Weekly status log:** logs posted in Announcements and indexed in
   [`STATUS.md`](STATUS.md): 2026-12-17 (Discussion #4,
   https://github.com/Coolblox/RevoCoin/discussions/4) and 2026-12-23
   (Discussion #7, https://github.com/Coolblox/RevoCoin/discussions/7).

Every post must disclose that the poster is the maintainer and include the
status line: no exchange listing, no reliable price, unaudited software,
intentionally easy proof-of-work, experimental currency and not an investment.

## Release updates

- **Peer discovery via bootstrap seeds and address gossip (2026-12-28):**
  commit `08b3440` ("feat: add peer discovery via bootstrap seeds and address
  gossip") added `--bootstrap URL` (repeatable) and `--bootstrap-file FILE` to
  both nodes, normalized and validated peer URLs, the `GET /api/peers`
  `{ peers, configured, discovered }` response with `cache-control: no-store`,
  and bounded in-memory address gossip (public HTTPS hostnames from any peer;
  plain-HTTP local addresses only from a plain-HTTP local advertiser; at most 8
  learned peers from the first 64 candidates; polled at most once per minute
  per peer; sync and broadcasts include learned peers; configured and bootstrap
  peers are never evicted). Added `src/peers.js`, `test/peers.test.js`
  (5 tests), C++ helpers/server state and 3 tests in
  `cpp/tests/core_tests.cpp`, and updated `README.md`, `SECURITY.md`,
  `docs/NODES.md`, `docs/MINING.md`, `docs/WHITEPAPER.md`, `docs/ROADMAP.md`
  (new unreleased v0.7.8 section), `docs/ANNOUNCE.md`, `site/index.html`, and
  `CHANGELOG.md` `[Unreleased]`. Commit `3ef42d1` ("test: match address CSV
  filename to the generated wallet address") fixed a pre-existing flaky CSV
  filename assertion (wallet addresses start with `a` about 99% of the time and
  `Z` about 1%). Local checks: `node --test` (95/95, temporary `REVOCOIN_BIN`),
  C++ `revocoin_tests.exe` and `ctest` (1/1), `selftest`, `node
  scripts/check-site.mjs`, `node scripts/check-relays.mjs --strict` (1 entry,
  height 34,388, public, accepts blocks), and `git diff --check`. CI runs
  `52289015748` (`08b3440`) and `52289328385` (`3ef42d1`) completed success;
  the Pages run `52289015674` for `08b3440` also succeeded. No version bump,
  tag, release asset, announcement, or live-service change; the running relay
  and explorer remain on v0.7.6 and the registry remains at 1 relay. Maintainer
  update; RVC has no exchange listing, no reliable price, unaudited software,
  intentionally easy proof-of-work, and is experimental currency, not an
  investment.
- **v0.7.7 release prep (2026-12-28):** commit `c0d1320` ("release: prepare
  v0.7.7 mempool policy, wallet coin inspection, and mining progress") bumped
  `package.json`, `CMakeLists.txt`, and the C++ CLI/Qt version fallbacks to
  `0.7.7`; finalized `CHANGELOG.md` `[0.7.7] - 2026-12-28`; added
  `docs/releases/v0.7.7.md` ("v0.7.7 - Mempool admission policy, wallet coin
  inspection, and mining progress", including a validated illustrative
  `wallet coins --json` sample); and updated `docs/GITHUB.md` ("Prepared
  release: v0.7.7 (not yet published)"; latest published release remains
  v0.7.6; publishing checklist item unchecked), `docs/ROADMAP.md`,
  `docs/WHITEPAPER.md` (version 0.7.7 and a local mempool admission policy
  paragraph), and `docs/LAUNCH.md` (announcement template). Local checks with
  the rebuilt 0.7.7 binary: `revocoin.exe help` prints `RevoCoin 0.7.7`,
  `node --test` (90/90, temporary `REVOCOIN_BIN`), C++ `ctest` (1/1),
  `selftest`, `node scripts/check-site.mjs`, `node scripts/check-relays.mjs
  --strict` (1 entry, height 34,388, public, accepts blocks), and
  `git diff --check`. CI run `52283217673` for `c0d1320` completed success at
  2026-12-28T11:23:48Z. No tag, GitHub release, asset upload, announcement, or
  live-service change; the running relay and explorer remain on v0.7.6 and the
  registry remains at 1 relay. Tagging, publishing, and announcements await
  explicit maintainer approval. Maintainer update; RVC has no exchange listing,
  no reliable price, unaudited software, intentionally easy proof-of-work, and
  is experimental currency, not an investment.
- **Wallet coin inspection (2026-12-28):** commit `4907c4b` ("feat: add wallet
  coin inspection") added `wallet coins` (alias `wallet utxos`) to the
  JavaScript and C++ CLIs: confirmed UTXOs listed with state `spendable`,
  `pending-spent`, or `immature`, amount, coinbase/regular type, mined height,
  confirmations, outpoint, and (immature only) `maturesAt`; coins spent by a
  pending mempool transaction are reported as `pending-spent` rather than
  hidden, and pending mempool outputs are not listed until confirmed. HD
  reports scan receive indices `0..nextIndex+19` and add `addressIndex` and
  `path`; `--json` emits
  `{ wallet, height, summary: { balance, spendable, pendingSpent, immature }, coins }`.
  Updated `README.md`, `docs/MINING.md`, `docs/START-HERE.md`,
  `docs/ROADMAP.md`, and `CHANGELOG.md` `[Unreleased]`. Local checks:
  `node --test` (90/90, temporary `REVOCOIN_BIN`), C++ `ctest` (1/1),
  `selftest`, `node scripts/check-site.mjs`, `node scripts/check-relays.mjs
  --strict` (1 entry, height 34,388, public, accepts blocks), and
  `git diff --check`. CI run `52282218336` for `4907c4b` passed the C++ steps
  but failed the JavaScript test step (88/90) on two pre-existing flaky tests:
  the wallet tamper test wrote `00` as the tampered last ciphertext byte (a
  no-op when the ciphertext already ended in `00`) and a mining-progress
  assertion expected a line from a fast C++ block that solved inside the 1 ms
  throttle window. Commit `8ff1df3` ("test: make wallet tamper and mining
  progress checks reliable") flips the last ciphertext byte with XOR `0xff` and
  changes the CLI progress tests to mine five blocks and accept any throttled
  progress line; targeted local tests passed (19/19), the full local
  `node --test` passed 90/90 after the fixes, and CI run `52284937836` for
  `8ff1df3` completed success at 2026-12-28T11:32:53Z with all steps green. No
  version bump, tag, release asset, consensus, wallet-file format, chain-file
  format, or live service change.
  Maintainer update; RVC has no exchange listing, no reliable price, unaudited
  software, intentionally easy proof-of-work, and is experimental currency, not
  an investment.
- **Mempool admission policy (2026-12-27):** commit `72cc501` ("feat: add
  mempool admission policy") added an optional minimum fee rate
  (`--min-fee-rate N` / `REVOCOIN_MIN_FEE_RATE`, atoms per serialized byte,
  default `0`), replacement by fee for conflicting transactions and all
  descendants (strictly higher total fee and strictly higher fee rate than each
  replaced transaction), and fee-rate eviction of childless leaves when the
  mempool would exceed 5,000 transactions or 10,000,000 bytes (oldest first on
  ties; incoming ancestors never evicted; incoming fee rate must strictly exceed
  every evicted leaf's rate; removals committed only if every check passes).
  Saved mempool entries and reorganization rechecks bypass admission; rejected
  `POST /transactions` and peer submissions return `400` with the reason.
  Updated `README.md`, `docs/MINING.md`, `docs/NODES.md`, `docs/DEPLOY.md`,
  `docs/OUTREACH.md`, `docs/GITHUB.md`, `docs/releases/v0.7.6.md` (noting v0.7.6
  itself has no replacement policy), and `CHANGELOG.md` `[Unreleased]`. Local
  checks: `node --test` (85/85). CI run `52124948631` for `72cc501` completed
  success at 2026-12-27T14:54:04Z. No version bump, tag, release asset,
  consensus, wallet, or live service change; the running relay and explorer
  remained on v0.7.6. Maintainer update; RVC has no exchange listing, no
  reliable price, unaudited software, intentionally easy proof-of-work, and is
  experimental currency, not an investment.
- **Pinned issue #2 mining guidance (2026-12-27):** edited pinned issue #2
  (https://github.com/Coolblox/RevoCoin/issues/2) at 2026-12-27T14:16:18Z;
  only lines 22 and 24 changed. Step 4 keeps **Mine 1 block**, live progress,
  and **Stop mining**, and adds the live-difficulty caveat (`0x1b00ffff`, about
  2^48 hashes per block, roughly 2^32 times the launch target, so one PC
  normally takes years per block). The CLI miner lead notes progress prints
  every 5 seconds by default and `--progress-interval 0` disables it. Text-only
  issue edit; no code, release, relay, wallet, or live service change. Maintainer
  update; RVC has no exchange listing, no reliable price, unaudited software,
  intentionally easy proof-of-work, and is experimental currency, not an
  investment.
- **CLI mining progress (2026-12-27):** commit `2f03ae2` ("feat: add live
  mining progress to CLI miners") added optional progress callbacks to
  JavaScript `mineBlock`, `RevoNode.mine`, and `mineRemote` (called every
  8,192 hashes and at solve) and wired throttled stderr progress into both
  the JavaScript and C++ `mine` commands for local and `--node` mining.
  Progress prints every 5 seconds by default (`Mining block 1 of 2: height
  ..., ... hashes tried, ... kH/s`); `--progress-interval SECONDS` changes the
  cadence (fractions allowed) and `0` disables it. Stdout keeps the existing
  start, `Mined`, and `Accepted` lines. Updated `README.md`,
  `docs/START-HERE.md`, `docs/MINING.md`, and `CHANGELOG.md` `[Unreleased]`;
  no version bump, tag, release asset, consensus, relay policy, wallet, or
  live service change. Local checks: `node --test` (80/80, with
  `REVOCOIN_BIN` pointing to a fresh C++ build in a temporary directory
  because the running relay holds `build\Release\revocoin.exe`), C++ `selftest`
  and `ctest` (1/1), `node scripts/check-site.mjs`, and
  `node scripts/check-relays.mjs --strict` (1 entry, main relay height 34,388,
  public, accepts blocks). CI run `52118575451` for `2f03ae2` completed
  success at 2026-12-27T14:02:25Z. Maintainer update; RVC has no exchange
  listing, no reliable price, unaudited software, intentionally easy
  proof-of-work, and is experimental currency, not an investment.
- **Mining guidance docs correction (2026-12-26):** commit `2e5047a`
  ("docs: correct current mining difficulty guidance") updated `README.md`,
  `docs/START-HERE.md`, `docs/MINING.md` (new "Current difficulty and expected
  time" section), `docs/WHITEPAPER.md`, `docs/ANNOUNCE.md` (launch-snapshot
  warning), and `site/index.html`. Follow-up edits in this commit qualified
  proof-of-work wording in `SECURITY.md`, `docs/NODES.md`, and `docs/LAUNCH.md`,
  and fixed a broken relative link in `docs/ANNOUNCE.md` (`docs/START-HERE.md`
  to `START-HERE.md`). Verified from `data/explorer/explorer-node.json`: the
  launch target `0x1f00ffff` expects about 2^16 hashes per block; bits stayed at
  the launch limit at block 2,016 and then changed at every retarget from block
  4,032 through 34,272 (16 retargets, 4x clamp each), reaching `0x1b00ffff`
  (`453050367`), about 2^48 expected hashes per block or 2^32 times the launch
  work; the last completed epoch (ending 34,272) averaged 90.5 seconds per
  block. The docs state the measured rates (JavaScript CLI about 150k H/s,
  decades expected; single-threaded C++ about 1.5–1.9 MH/s, years expected),
  that the Qt Network page shows block number, hashes tried, hash rate, and
  **Stop mining**, and that CLI/remote miners print only start and
  accepted/failed blocks with no live progress. Local checks passed:
  `node scripts/check-site.mjs` (2 pages, 7 local assets, social card, 404,
  manifest, sitemap, CSP, no inline scripts, no ephemeral hosts),
  `node scripts/check-relays.mjs --strict` (1 entry, main relay height 34,388,
  public, accepts blocks), `node --test` (73/73 passing), markdown link checks
  across the 10 docs (0 issues), and `git diff --check`. Pages run
  `51937920035` completed success at 2026-12-26T10:58:50Z; the public Pages site
  and static mirror returned HTTP 200 with the new wording (`try mining`, `easy
  launch limit`, `raised live difficulty`) and without the old wording. CI run
  `51937920127` for `2e5047a` completed success at 2026-12-26T11:03:55Z. No
  source code, consensus rule, relay policy, wallet, or live service changed.
  Pinned issue #2 step 4 still carries the old mining wording; editing that
  public issue awaits the maintainer's decision. Registry remains at 1 relay;
  the peer URL is not recorded here.
- **v0.7.6 (2026-12-25):** GitHub release published:
  https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.6 (tag `v0.7.6`,
  commit `f5f7684`; assets `revocoin.exe`, `revocoin_tests.exe`,
  `revocoin-qt-windows-x64.zip`, and `SHA256SUMS.txt`; published 10:14:45 UTC;
  remote checksums match `dist/SHA256SUMS.txt`). The release covers pending
  payments locking their inputs out of spendable balance, the 100,000-byte
  transaction size cap (670 inputs / 33,500 RVC including fee with 50 RVC
  coinbase outputs), pending-aware relay/explorer/site lookups, clearer Qt
  Send/Overview/Activity wording, and `--fee 0` in the C++ CLI and Qt. Pinned
  issue #2 was updated to v0.7.6 (https://github.com/Coolblox/RevoCoin/issues/2)
  with the shipping snapshot: 34,388 blocks, 1,719,400 RVC, mempool 15. The live
  relay and explorer restarted on v0.7.6 with the same 15 pending mempool
  transactions and the configured outbound peer preserved.
  - X update post 1 published 2026-12-25 10:47 UTC:
    https://x.com/RevoCoinRVC/status/2136413523844460926 (single-paragraph
    version; 279 weighted characters, release link with preview card,
    maintainer disclosure, and the full limits line). An earlier 10:46 UTC
    post that rendered only the limits line was deleted immediately.
  - X update post 2 published 2026-12-26 09:43 UTC:
    https://x.com/RevoCoinRVC/status/2136759766940516664 (single-paragraph
    snapshot post; 279 weighted characters, explorer and mirror links,
    maintainer disclosure, and the full limits line; snapshot 34,388 blocks,
    1,719,400 RVC, mempool 15, unchanged since release).
  - A Bitcoin Talk update reply is not posted yet: the owner completed the
    human hCaptcha/login on 2026-12-25, but the 60-minute forum session expired
    overnight. On 2026-12-26 the login page's hCaptcha returned "Rate limited
    or network error. Please retry." This is a human check and must not be
    bypassed. Retry after the rate limit clears (or from another network), sign
    in with "Always stay logged in" checked, and post the draft in
    [`OUTREACH.md`](OUTREACH.md) section 2b. Live `/status` at 2026-12-26 09:42
    UTC was unchanged: 34,388 blocks, 1,719,400 RVC, mempool 15.
  - Peer test: read-only checks passed on 2026-12-26 at 09:51 UTC: both relays
    returned `GET /status` 200 at height 34,388 with the same tip
    (`00000000000063269b630abc8a1619d2c3eafd1175df6b931190bef6cb14d0a5`),
    pinned genesis, and 1,719,400 RVC unspent; maintainer mempool 15, peer
    mempool 0. Blocks at heights 34,388, 34,387, 34,378, and 33,775 matched
    (identical hashes and raw JSON); peer `/health` returned 200 `ok:true`;
    peer `/api/peers` returned 200. Catch-up check: a temporary loopback Node
    instance seeded from a copy of the explorer state truncated to height
    34,188 caught up from the second relay to height 34,388 with the same tip
    and genesis (temp instance stopped and removed; live relays untouched).
    External refusal checks: peer `POST /mine` 403,
    `POST /transactions {}` 403 (expected for v0.7.3),
    `POST /blocks {}` 400 (Node `Buffer` TypeError body on v0.7.3; v0.7.6
    returns `"a block needs a previousHash"`). The reply to the operator's
    go-ahead and shared-host question was posted at 09:52:45 UTC:
    https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764257
    (no peer URL in the reply; it remains public only at `GET /api/peers` and
    is not recorded in the repo). Shared-host answer: the `NODES.md` warning is
    about attack surface and unrelated services, not a hard registry rule; the
    separate loopback-bound, resource-limited, wallet-free relay does not block
    the peer test, and any registry entry must disclose the shared host and
    best-effort uptime through the end of January 2027 (probably longer), no
    uptime guarantee; wording sent for operator confirmation. A follow-up reply
    was posted at 10:23:45 UTC
    (https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764935)
    explaining that local mining at the current target (about 2^48 expected
    hashes) is not practical and asking the operator whether they can supply
    the next block(s) for the live propagation check; live next-block
    propagation remains pending and the registry remains at 1 relay. The peer
    test is an independent community relay arrangement, not a partnership,
    endorsement, funding, or listing/price claim.
- **Second-relay peer test (2026-12-26 Discussion #3 + read-only checks):**
  posted the reply to `GriZZtheBiRd`'s 2026-12-24 go-ahead:
  https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764257
  (09:52:45 UTC). Reported the read-only check results above, answered the
  shared-host question, proposed the registry note disclosing the shared host
  and best-effort uptime through the end of January 2027 with no uptime
  guarantee, and noted that live next-block propagation remains pending.
  Registry stays at 1 relay pending that check and wording confirmation.
- **Second-relay peer test follow-up (2026-12-26 Discussion #3):** posted
  https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20764935
  (10:23:45 UTC) with no peer URL. Reported that at the current target
  (`nextBits` 453050367, about 2^48 expected hashes per block) the JavaScript
  miner benchmarks around 150k H/s (decades expected) and the single-threaded
  C++ miner is years, so the next block must come from a miner with external
  hashpower. Asked `GriZZtheBiRd` whether they can submit the next block(s) for
  both propagation directions, or whether we should both watch for the next
  externally mined block, and repeated the proposed registry wording for
  confirmation. Both relays were still at height 34,388 with mempool 15/0 and
  no new block since 2026-12-25 09:16 UTC; registry remains at 1 relay.
- **v0.7.5 (2026-12-23):** GitHub release published:
  https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.5 (tag `v0.7.5`,
  commit `527bbd3`; assets `revocoin.exe`, `revocoin_tests.exe`,
  `revocoin-qt-windows-x64.zip`, and `SHA256SUMS.txt`; published 16:47:39 UTC;
  remote checksums match `dist/SHA256SUMS.txt`). The release covers public relay
  `POST /transactions` validation with a separate transaction rate limit, the Qt
  Send-page **Node** selector, remote-mining stale-pending handling, and the CLI
  help banner now reporting `0.7.5`. Pinned issue #2 was updated to v0.7.5
  (https://github.com/Coolblox/RevoCoin/issues/2) with the shipping snapshot:
  32,731 blocks, 1,636,550 RVC, mempool 0.
  - No X update posts yet: the in-app browser is signed out of `@RevoCoinRVC`;
    the account owner needs to sign in before posting. Draft copy is in
    [`OUTREACH.md`](OUTREACH.md) under the short announcement thread.
  - A Bitcoin Talk update reply is not posted yet: signing in requires the
    account owner to complete the human hCaptcha check. Do not bypass it.
  - Peer test: the planned HTTPS relay address from `GriZZtheBiRd` arrived by
    email on 2026-12-22 and was attached as the maintainer relay's outbound
    `--peer` on 2026-12-24; v0.7.5 publishes configured outbound peers at
    `GET /api/peers`, so the URL is now publicly visible there. The operator's
    relay was still offline at posting, so the registry remains at 1 relay. See
    the 2026-12-24 peer-test entry below.
- **v0.7.4 (2026-12-22):** GitHub release published:
  https://github.com/Coolblox/RevoCoin/releases/tag/v0.7.4 (tag `v0.7.4`,
  commit `d715eca`; assets `revocoin.exe`, `revocoin_tests.exe`,
  `revocoin-qt-windows-x64.zip`, and `SHA256SUMS.txt`). Pinned issue #2 was
  updated to v0.7.4 (https://github.com/Coolblox/RevoCoin/issues/2) with the
  Send-page wording change and the shipping snapshot: 31,163 blocks,
  1,558,150 RVC, mempool 0.
  - No X update posts yet: the in-app browser is signed out of `@RevoCoinRVC`;
    the account owner needs to sign in before posting. Draft copy is in
    [`OUTREACH.md`](OUTREACH.md) under the short announcement thread.
  - A Bitcoin Talk update reply is not posted yet: signing in requires the
    account owner to complete the human hCaptcha check. Do not bypass it.
  - The second-relay peer test reply was posted earlier today (see below);
    waiting on the operator's HTTPS URL, uptime wording, handle, and test
    windows.
- **v0.7.3 (2026-12-21):** two standalone X posts from `@RevoCoinRVC` - each
  carries the maintainer disclosure and the full limits line, so the second
  does not depend on the first being read as a thread:
  - https://x.com/RevoCoinRVC/status/2134927523867713747 - release notes and
    link to v0.7.3: 409 active-chain replies, wallet mining fix, faster sync,
    and a $0 static site mirror (posted 08:22:41 UTC; 278 weighted characters).
  - https://x.com/RevoCoinRVC/status/2134927709948231715 - live snapshot at
    posting: block 30,285, supply 1,514,250 RVC, mempool 0; read-only explorer
    and static site mirror links (posted 08:23:25 UTC; 275 weighted
    characters).
  - A Bitcoin Talk update reply is not posted yet: signing in requires the
    account owner to complete the human hCaptcha check. Do not bypass it.
- **Second-relay peer test (2026-12-24 email + Discussion #3):** attached
  `GriZZtheBiRd`'s planned HTTPS relay address from their 2026-12-22 email as
  the maintainer relay's outbound `--peer` and restarted the relay. Commit
  `24adffc` added optional `-Peer` forwarding to `scripts/relay-watchdog.ps1`;
  the local scheduled task passes the URL, which is kept out of the repo.
  Because v0.7.5 publishes configured outbound peers at `GET /api/peers`, the
  URL is now publicly visible there (it was not posted in Discussion #3 or
  email). Confirmed without the URL in Discussion #3:
  https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20693230
  (2026-12-24 11:32:08 UTC) and by email reply to `GriZZtheBiRd`
  (`ch.gergen@gmail.com`) around 11:35 UTC. Snapshot at posting: height 33,117,
  mempool 2, wallet-free `--public` mode; local and public `/api/peers` each
  list 1 peer; `POST /mine` returns `403` and `POST /transactions` validates
  signed transactions (`400` on empty JSON). The peer hostname did not resolve
  from the maintainer machine when probed just before posting, so the relays
  have not synced yet; the relay retries configured peers automatically. The
  registry [`relays.json`](relays.json) remains at 1 relay until the second
  relay is live and verified. The peer test is an independent community relay
  arrangement, not a partnership, endorsement, funding, or listing/price claim.
- **Second-relay peer test (2026-12-23 email + Discussion #3):** replied by email
  to `GriZZtheBiRd`'s 2026-12-22 message (URL kept private) and posted a status
  note in Discussion #3:
  https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20666626
  (16:52:11 UTC). Explained that a v0.7.5 public relay publishes its configured
  outbound peers at `GET /api/peers`, so the URL was not attached yet to honor
  the privacy request until the operator verifies HTTPS and sends a go-ahead (or
  accepts that `/api/peers` shows it earlier). Also noted that v0.7.5 validates
  `POST /transactions` (`201`/`400`/`429`, default 60/min) while `POST /mine`
  stays `403`, and that the operator's v0.7.3 relay returning `403` on
  `POST /transactions` does not block block peering through `POST /blocks`.
  Registry stays at 1 relay and the URL stays private. (Superseded on 2026-12-24:
  the peer address was attached and is now publicly visible at `/api/peers`;
  the registry remains at 1 relay.)
- **Second-relay peer test (2026-12-22):** replied to `GriZZtheBiRd`'s
  independent relay offer in Discussion #3:
  https://github.com/Coolblox/RevoCoin/discussions/3#discussioncomment-20622438
  (posted 10:24:04 UTC). Asked for the HTTPS base URL, uptime wording, operator
  handle, and test windows by email to the project address; the URL is not
  published yet and the relay is still the single maintainer relay. The peer
  test is an independent community relay arrangement, not a partnership,
  endorsement, funding, or listing/price claim.
- **Second-relay peer test (2026-12-22 email):** `GriZZtheBiRd`
  (Christoph Gergen) emailed the planned HTTPS `--peer` address to the project
  address with the relay still offline and asked that the URL stay private
  until the operator brings it online, verifies HTTPS from outside, and sends a
  go-ahead. The operator configured RevoCoin v0.7.3 on Linux in wallet-free
  `--public` mode on loopback + Tailscale Funnel, where `POST /transactions`
  returns `403`; our v0.7.5 validates signed transactions (`201`/`400`) and
  keeps `POST /mine` at `403`. Registry stays at 1 relay and the URL stays
  private until the peer is live and verified.
- **v0.7.2 (2026-12-19):** two standalone X posts and a Bitcoin Talk reply.
  - X posts from `@RevoCoinRVC` — each carries the maintainer disclosure and
    the full limits line, so the second does not depend on the first being read
    as a thread:
    - https://x.com/RevoCoinRVC/status/2134207891716370835 — release notes and
      link to v0.7.2 (posted 08:43:07 UTC; 274 weighted characters).
    - https://x.com/RevoCoinRVC/status/2134208251634094475 — live snapshot at
      posting: block 657, supply 32,850 RVC; explorer, live panel, and site
      links (posted 08:44:33 UTC; 278 weighted characters).
  - Bitcoin Talk reply #3 on the launch thread:
    https://bitcointalk.org/index.php?topic=5603230.msg67459484#msg67459484
    (posted 2026-12-19 09:49:12 UTC from `RevoCoinRVC`; snapshot at posting:
    block 1871, supply 93,550 RVC, mempool 0; notes that RVC is also used by
    ReservistenCoin and that RevoCoin claims no exclusive ticker).

## Credentials and security

- Account passwords, X, Reddit, and Bitcoin Talk authenticator secrets, and
  backup codes were moved into a Windows DPAPI-encrypted bundle under the
  user's `Documents` folder, outside the repository. A helper script there opens
  it in Notepad for the signed-in Windows user. Plaintext temporary copies were
  deleted.
- The bundle can only be decrypted by the same Windows user on this PC. Move
  the secrets into a password manager and keep offline recovery codes so a
  Windows profile loss does not lock the accounts out.
- The project email is the single point of failure. Add a recovery email or
  phone and save the account passwords offline. Never commit credentials.
- Never post wallet seed phrases, private keys, or wallet files anywhere.

## Status checklist

- [x] Project email `revocoin.rvc@gmail.com` created
- [x] X `@RevoCoinRVC` created, email verified, 2FA on, profile complete
- [x] Reddit `u/RevoCoinRVC` created, email verified, 2FA on, profile complete
- [x] Bitcoin Talk `RevoCoinRVC` created, profile set, 2FA on, launch thread posted
- [ ] Reddit community `r/RevoCoin` created after the account is old enough
- [x] X launch thread posted with refreshed height and supply
- [ ] Reddit launch post in a venue that allows it
- [ ] Move secrets into the user's password manager and store recovery codes offline
- [x] Credentials encrypted with Windows DPAPI outside the repo; plaintext temp copies removed
