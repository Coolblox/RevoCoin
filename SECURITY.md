# Security policy

RevoCoin is experimental currency software. It has no exchange listing or
reliable market price today, and this project has not been independently audited.
Do not use it to custody assets you cannot afford to lose, and do not treat any
wallet file as a substitute for a hardware wallet.

## Supported versions

Security fixes are applied to the latest release on `main`. Older tags are kept
for reproducibility but are not maintained.

## Reporting a vulnerability

Please report security issues privately through GitHub's private vulnerability
reporting:

<https://github.com/Coolblox/RevoCoin/security/advisories/new>

If advisories are unavailable, open a normal issue asking for a private contact
channel without disclosing the vulnerability details. Do not publish a working
exploit before a fix is available.

Include the affected version or commit, the component (consensus, wallet,
peer transport, explorer, or GUI), reproduction steps, and the impact you
believe the issue has. This is a volunteer open-source project, so there is no
bug bounty and no guaranteed response time.

## Security model

### Keys and wallet encryption

- JavaScript wallets use scrypt (`N=32768, r=8, p=1`) with a 128-bit salt and
  AES-256-GCM. The address is bound as associated data.
- C++ wallet files can be encrypted with PBKDF2-HMAC-SHA256 (600,000
  iterations), a 128-bit salt, and AES-256-GCM with a 128-bit tag. Single-key
  files bind the address as associated data; HD files bind the default receive
  address. Both use the same audited encryption module and atomic replacement.
- C++ HD wallets store a 32-byte seed. That seed derives every address in the
  receive chain, so compromising the file or seed compromises the whole wallet,
  not just one address.
- C++ and JavaScript wallet files use different formats. Neither implementation
  can open the other's wallet file directly. HD keys agree when the same seed is
  imported into either implementation.
- Legacy C++ `RevoCoin wallet v1` and JavaScript v1 wallets are plaintext. They
  remain readable so existing users are not locked out. Use
  `wallet encrypt --passphrase ...` (JavaScript or C++) to upgrade a wallet.
- Encryption protects a wallet file at rest if it is copied or stolen. It does
  not protect against malware, keyloggers, memory scraping, a compromised
  operating system, or an attacker who knows the passphrase.
- C++ passphrases can be supplied with `--passphrase` or
  `REVOCOIN_PASSPHRASE`. Environment variables keep the passphrase out of shell
  history, but they are still visible to the same user's processes.
- Wallet files are written through a temporary file and renamed into place, and
  C++ files are restricted to the owner where the platform supports it.
- Back up HD seeds and wallet files. Losing the file or passphrase loses the
  keys; there is no recovery service.

### Consensus

- RevoCoin uses its own genesis block, address version, ports, and data files.
  It never connects to Bitcoin.
- Blocks use SHA-256d proof-of-work, a 2,016-block retarget with a 4x clamp, and
  cumulative-work fork choice. A branch is activated only after it has been
  fully replayed and validated.
- The proof-of-work target is intentionally easy compared with Bitcoin. Live
  difficulty has retargeted well above the launch target, and this is not a
  secure public mining network.
- The genesis output is zero and unspendable. There is no premine, founder
  allocation, or token sale.

### Network and explorer

- Peer transport is plain HTTP with JSON. There is no TLS, authentication, peer
  discovery, NAT traversal, eclipse defense, or production DoS hardening.
  Peers are configured explicitly with `--peer`.
- Two public policies exist. Read-only mode (`--read-only` or
  `REVOCOIN_READ_ONLY=1`) rejects every mutation endpoint with HTTP 403. Public
  relay mode (`--public` or `REVOCOIN_PUBLIC=1`) accepts GET routes and
  `POST /blocks`, but rejects `POST /mine` and `POST /transactions`. A public
  relay host must not hold a wallet or private key.
- Public mode applies per-client-IP token buckets (240 requests/minute and 30
  block submissions/minute by default), an 8 MB body limit, request and
  keep-alive timeouts, and security headers. These are abuse brakes, not a
  distributed denial-of-service defense; keep the origin behind a tunnel or
  proxy with its own limits.
- `--trust-proxy` (or `REVOCOIN_TRUST_PROXY=1`) makes rate limits use
  `CF-Connecting-IP` or the first `X-Forwarded-For` entry. Enable it only when the
  origin cannot be reached directly; otherwise clients can spoof the header and
  choose their own bucket. Rate-limit state is in memory and resets on restart.
- Public mode never solicits a private key. Miners fetch `/chain`, validate it
  locally, mine locally, and submit only a finished block. The relay validates
  the block against its own chain before accepting it.
- Read-only mode does not make GET endpoints cheap: address lookups scan the
  chain and can be expensive. Use rate limits and a caching proxy for a busy
  explorer.
- The explorer has no accounts, cookies, or server-side secrets.

### Desktop wallet

- The Qt wallet prompts for the passphrase when opening an encrypted C++ wallet
  and keeps the passphrase in memory while the wallet is unlocked.
- The Qt wallet can create HD wallets and derive new receive addresses. The
  decrypted seed stays in process memory while the wallet is unlocked; there is
  no separate seed export screen in the GUI. Use the CLI `wallet seed` command
  for an explicit backup.
- There is no auto-lock, idle timeout, hardware signing, or secure enclave
  integration. Close the application when finished.
- The Qt wallet stores its chain and wallet under the platform application data
  directory.

## Known limitations

- No independent security audit, fuzzing, or formal verification.
- No scripting language, multisig, SegWit, Taproot, or SPV wallet.
- No hardware wallet or mnemonic recovery flow. HD backups are seed files.
- Peer discovery is bounded and seed-based: explicit `--peer` and
  `--bootstrap` / `--bootstrap-file` entries plus in-memory address gossip
  capped at 8 learned peers. There are no DNS seeds, DHT, NAT traversal, or
  eclipse resistance. A public relay is one seed, not the whole network.
- No mining pool, share accounting, or payout service. A public relay does not
  mine for clients and never receives a private key.
- No persistent or distributed rate-limit state. Public-mode limits reset on
  restart and do not stop a determined distributed denial-of-service attack.
- No TLS in either node or in the C++ remote miner. Terminate TLS at a tunnel or
  reverse proxy, and use the JavaScript miner for `https://` relays.
- No signed release binaries yet; releases include SHA-256 checksums.
- Consensus changes can invalidate stored development chains. Delete local data
  after pulling incompatible changes.

## Safe operation checklist

1. Encrypt wallet files with a unique passphrase.
2. Keep offline backups of wallet files and HD seeds.
3. Run the writable node only on a trusted local network.
4. To publish an explorer, use `--read-only` behind TLS. To let others mine,
   use `--public`, which accepts only finished blocks.
5. Bind a public relay to `127.0.0.1` and expose it through an outbound
   Cloudflare Tunnel or a VPS reverse proxy. Do not forward a router port.
6. Add `--trust-proxy` only when the tunnel or proxy is the sole path to the
   origin. Otherwise clients can spoof `CF-Connecting-IP`/`X-Forwarded-For`.
7. Keep the public host free of wallets, private keys, and wallet RPC.
8. Keep the rate limits enabled and add the proxy's own abuse controls.
9. Verify SHA-256 checksums before running release binaries.
10. Treat RVC as an experiment: no listing, no reliable price, and no audit.
