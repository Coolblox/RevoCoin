# Start here

RevoCoin (RVC) is an independent, fair-launch proof-of-work currency. It has its
own genesis block, address format, ports, and data files, and it never connects
to Bitcoin. The whole stack is readable and runnable: a C++20 node, a JavaScript
reference implementation, a Qt desktop wallet, a built-in explorer, and a public
relay.

> **Read this first.** RVC has no exchange listing and no reliable market price.
> The software is unaudited and proof-of-work is intentionally easy compared
> with Bitcoin, though live difficulty can make finding a block slow on one PC.
> The chain is easy to test and easy to attack. It is experimental currency,
> not an investment or a store of value.

## The live network right now

| Item | Value |
| --- | --- |
| Public relay | `https://desktop-b5l3vi2.tail1fad98.ts.net` |
| Live panel | `https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net` |
| Public explorer | `https://desktop-b5l3vi2.tail1fad98.ts.net:8443/` — read-only HTML and JSON; every POST is rejected |
| Mode | Public relay: reads plus validated `POST /transactions` and `POST /blocks`; `/mine` stays local-only. No wallet. |
| Height at writing | 34,388 blocks (2026-12-25) |
| Supply at writing | 1,719,400 RVC (all mined, no premine) |
| Genesis | `00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0` |

Check the current values yourself:

```powershell
curl.exe https://desktop-b5l3vi2.tail1fad98.ts.net/status
curl.exe https://desktop-b5l3vi2.tail1fad98.ts.net/health
```

The relay is run by the maintainer on a home machine through Tailscale Funnel. It
is a convenience seed, not a trusted service: your wallet fetches the chain and
validates it locally. It starts at sign-in on that machine, so it can be offline
during reboots, updates, or a power outage. If it is offline, run your own node
([`FREE.md`](FREE.md)) or ask in the issue tracker for the current relay.

## 1. Get the wallet

Download the latest Windows wallet from
[the releases page](https://github.com/Coolblox/RevoCoin/releases/latest):

| Asset | What it is |
| --- | --- |
| `revocoin-qt-windows-x64.zip` | Portable Qt 6 desktop wallet; unzip and run `revocoin-qt.exe`. No installer. |
| `revocoin.exe` | Command-line node, miner, wallet, and relay. |
| `SHA256SUMS.txt` | Checksums for every asset. |

Verify before running:

```powershell
Get-FileHash .\revocoin-qt-windows-x64.zip -Algorithm SHA256
Get-Content .\SHA256SUMS.txt
```

The two hashes must match. If they do not, delete the file and download it again.

Linux and macOS users can build from source; see the
[README](../README.md#build-the-c-node) and
[`DEPLOY.md`](DEPLOY.md). There is no mobile wallet.

## 2. Create your wallet

1. Unzip the portable wallet anywhere you can write, for example `C:\RevoCoin`.
   The archive contains a folder named `revocoin-qt-windows-x64`.
2. Open that folder and run `revocoin-qt.exe`.
3. Choose **Create HD wallet**.
4. Optional: set a passphrase. There is no password reset. Without the seed
   backup, a lost passphrase means lost coins.
5. Click **Backup seed** and write down the **64-character hex seed** on paper.
   RevoCoin HD wallets use a 32-byte hex seed, not BIP39 words. Anyone with that
   seed controls every address and every coin in the wallet.
6. Keep the seed offline. Never type it into a website, chat, or support message.
   No maintainer will ever ask for it.

The wallet stores its files in `%APPDATA%\RevoCoin\RevoCoin` and only makes
outbound network connections.

## 3. Connect to the live network

1. Open the **Network** page.
2. Click **Use public relay**. It adds
   `https://desktop-b5l3vi2.tail1fad98.ts.net` in one click. On a build older
   than v0.7.1, paste that URL and click **Add** instead.
3. Click **Check peers**. It should report mode `public` and the current height.
4. Click **Sync now** and wait for the wallet height to match the relay height.

The wallet pulls `/chain`, validates the proof-of-work and signatures locally,
and imports the best-work branch. It never accepts inbound connections.

If your local chain is behind or has forked away from the relay, the wallet
switches to **Node view**: Overview, Receive, Activity, and balances show the
node's coins, marked as the node chain, while the local chain file stays on
disk untouched. Sending and mining are disabled in Node view. To switch the
wallet to the node's chain, click **Use node chain**, read the confirmation
comparing the old and new balances, and confirm. The wallet first saves a
backup named `revocoin-chain.dat.backup-<timestamp>` next to your chain file.

## 4. Get RVC

There is no exchange to buy from. Coins are mined, received from another person,
or earned for work.

### Mine one block with the wallet

1. Sync to the current relay height first (step 3). Mining on a stale chain
   creates a fork that the network will reject.
2. Open the **Network** page and find the **LOCAL MINER** card.
3. Click **Mine 1 block** (or **Mine 100 blocks**). Each block reward is
   **50 RVC** and is credited to your current receive address. While mining,
   the card shows the block number, hashes tried, hash rate, and a **Stop
   mining** button.
4. The wallet queues and broadcasts every block the node is missing, waits for
   peers after each block, and stops if no peer accepts. Confirm the height
   increased, both locally and on the relay.

Mining is easy compared with Bitcoin, but live difficulty is higher than the
launch target. As of 2026-12-26 the chain's `nextBits` is `453050367`
(`0x1b00ffff`), about 2^48 expected hashes per block. The JavaScript miner
measured around 150,000 hashes/s on one test PC (decades expected) and
single-threaded C++ around 1.5–1.9 million hashes/s (years expected), so one PC
should not expect to find a live block quickly. Live blocks currently arrive
intermittently from miners with more hashpower than a single PC has. Test and
demo chains starting from genesis stay at the easy launch target and are fast.
See [current difficulty and expected
time](MINING.md#current-difficulty-and-expected-time).

Mined coins are **coinbase outputs** and mature after **100 blocks**. They show
as mining rewards immediately but are not spendable until then. That means 100
more blocks found by the network after the reward block, not 100 blocks you
personally have to mine, and not minutes on one PC at the current difficulty.

### Mine with the CLI (more control)

You need [Node.js 22+](https://nodejs.org/). Clone the repository and run:

```powershell
git clone https://github.com/Coolblox/RevoCoin.git
cd RevoCoin
node src/cli.js wallet hd-create my-wallet.json
node src/cli.js wallet addresses my-wallet.json
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 1
```

The miner downloads the chain, replays and validates every block, mines locally,
and submits only the finished block. It keeps its own chain copy in
`data/miner.json` unless you pass `--data`. The command prints a start line,
live progress to stderr every 5 seconds while it searches (`Mining block 1 of
1: height ..., ... hashes tried, ... kH/s`), and then the accepted block on
stdout. Pass `--progress-interval 0` to silence progress or
`--progress-interval 0.5` for half-second updates. At the current difficulty
that search can take years on one PC, so use the wallet's Network page when you
want a **Stop mining** button. See [current difficulty and expected
time](MINING.md#current-difficulty-and-expected-time).

The `revocoin.exe` in the current release is built without TLS, so its
`mine --node` option cannot talk to an `https://` relay. Use the JavaScript miner
above for the public relay, or point the C++ miner at a local `http://` node.

Because the relay is published through a tunnel, every client shares one
rate-limit bucket: the defaults are 240 requests, 30 block submissions, and 60
transaction submissions per minute. For continuous mining or transaction-heavy
use, run your own node or relay; see [`FREE.md`](FREE.md).

Useful variations:

```powershell
# Mine 10 blocks with a pause between them.
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 10 --interval 2

# Keep mining until you stop it.
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 0
```

See [`MINING.md`](MINING.md) for rate limits, running your own relay, and
protecting your home IP.

### Receive from another person

The **Receive** page creates a `revocoin:<address>?amount=...&label=...` request.
Only trade with people you trust, and label any person-to-person trade **OTC**.
An OTC trade is not an exchange price and does not create a market.

### Pay someone when the relay is your only peer

The public relay accepts signed transactions, but it does not mine. A payment
accepted by the relay waits in its mempool until a miner includes it in a block.
In the desktop wallet, open **Send**, choose the public relay in the **Node**
selector, and send: only that selected peer receives the signed transaction. Do
not resend it; its inputs stay locked while it is pending. You can try to
confirm it yourself with **Mine 1 block** on the **Network** page: the wallet
mines against the relay's tip, carries valid local pending payments into the
block, and warns about any pending payment that is no longer valid on the
relay's chain. That only confirms the payment if your machine actually finds
the block; at the current difficulty one PC is unlikely to find it quickly (see
[current difficulty and expected
time](MINING.md#current-difficulty-and-expected-time)). Otherwise the payment
waits for a miner with enough hashpower.

The CLI can do the same through a local chain file:

```powershell
# Sender: the transaction enters the local mempool and is saved to data/miner.json.
node src/cli.js send --wallet my-wallet.json --to RECIPIENT_ADDRESS --amount 5 --fee 0.01 --data data/miner.json

# Mine on the relay's tip, include the pending payment, submit the finished
# block, and save the updated local chain.
node src/cli.js mine --node https://desktop-b5l3vi2.tail1fad98.ts.net --address YOUR_ADDRESS --blocks 1 --data data/miner.json
```

The second command fetches and validates the relay's chain, carries valid
pending transactions into the block it mines, and submits the finished block. A
pending transaction that already conflicts with the relay's chain is skipped
and reported instead of blocking mining. The block confirms the payment only if
this command actually finds it; at the current difficulty a single PC may wait
years, so pending payments normally confirm when a miner with more hashpower
finds the next block. The recipient syncs and can spend the output immediately
after confirmation; only coinbase rewards have the 100-block maturity. The fee
goes to the miner. For ordinary mempool propagation without mining yourself,
connect a writable node and the public relay; see [`MINING.md`](MINING.md). To
see which confirmed coins a wallet owns in a local chain file, including any
coins locked by an unconfirmed payment or still maturing, run
`node src/cli.js wallet coins my-wallet.json --data data/miner.json` (add
`--json` for machine-readable output).

### Pending payments lock their inputs

A payment that has been accepted into a mempool is **pending**, not failed. The
wallet may say "It confirms when a block includes it" or "Pending, not confirmed
yet": that is a status, not an error. You do not need to resend it, and sending
it again would only create a second payment from different coins.

While a payment is pending, the coins it spends are locked for new payments:

- **Confirmed balance** stays the same until a block includes the payment.
- **Spendable** subtracts the pending coins (and immature coinbase rewards), so
  it is lower than the confirmed balance while payments wait.
- **Locked** shows that pending or immature value. The explorer and the project
  site's address lookup also show **Locked by pending** and label those UTXOs
  `pending spend · locked`.

The Send page also shows **Max one payment (incl. fee)**. A single transaction
must fit the 100,000-byte limit, and coin selection budgets 149 bytes per signed
input, so one payment with change can use at most **670 inputs**. With 50 RVC
coinbase outputs that is **33,500 RVC including fee** in one payment, even if
`Spendable` is larger because it also includes change still locked by pending
payments. If Send reports that the payment is too large for one transaction,
send a smaller amount or wait for a miner to include the pending payments in a
block. No consensus rule changed, and existing pending transactions need no
recovery step.

## 5. Verify the chain yourself

Start with the public read-only explorer:
**https://desktop-b5l3vi2.tail1fad98.ts.net:8443/** — it serves blocks,
transactions, addresses, and UTXOs from a node that rejects every POST. Do not
trust the relay, the explorer, or this document; verify locally:

```powershell
# Consensus self-test.
.\build\Release\revocoin.exe selftest

# Full C++ test suite.
.\build\Release\revocoin_tests.exe

# JavaScript reference tests.
npm.cmd test
```

Run your own writable node and compare heights:

```powershell
node src/cli.js start --port 28444
```

Then open `http://127.0.0.1:28444/` for the explorer. If your height differs from
the relay, check whether you are behind, not whether the relay is "official".

## Safety and honest limits

- **No price.** There is no listing, no market maker, and no reliable quote. Any
  number you see is unofficial or OTC. Do not buy RVC expecting a return.
- **No audit.** The code is readable and tested, but nobody has audited it.
- **Easy proof-of-work.** The target is intentionally easy compared with
  Bitcoin and the chain is cheap to attack, even though retargeting has raised
  live difficulty enough that one PC is unlikely to find a block. Treat the
  chain as a testbed for a currency, not a vault.
- **No recovery service.** Your seed is the only backup. Nobody can restore a
  lost wallet.
- **No official chat.** The project communicates through GitHub issues and
  Discussions. Anyone who DMs you first claiming to be support is a scammer.
- **No premine.** The genesis output is zero and unspendable. Every spendable
  coin comes from proof-of-work under a fixed halving schedule capped at
  21,000,000 RVC.

## Questions people ask

| Question | Answer |
| --- | --- |
| Where can I buy RVC? | Nowhere official. There is no exchange listing. |
| What is RVC worth? | There is no reliable market price. A price needs real buyers and sellers at a venue. |
| How do I send RVC through the relay? | Send from the wallet, then wait for a miner to include it. You can also try mining one block yourself, but at the current difficulty one PC is unlikely to find it quickly. Until then the payment is pending and its inputs stay locked. See [paying with the relay as your only peer](#pay-someone-when-the-relay-is-your-only-peer). |
| How long does one block take? | The retarget rule targets 600 seconds between blocks, but actual arrivals are irregular and depend on other miners. At the 2026-12-26 target (`nextBits` `453050367`), one PC can expect years to decades for a block. See [current difficulty and expected time](MINING.md#current-difficulty-and-expected-time). |
| Why is it "pending" and why did Spendable drop? | A pending payment's inputs are locked until a block includes it; the confirmed balance does not change. "It confirms when a block includes it" is status, not an error. See [pending payments lock their inputs](#pending-payments-lock-their-inputs). |
| Why does Send say the payment is too large? | One transaction fits at most 670 inputs (33,500 RVC with 50 RVC coins, including fee). Send a smaller amount or wait for pending payments to confirm. |
| Is this Bitcoin? | No. Separate genesis, addresses, ports, and files. It never connects to Bitcoin. |
| Is there a premine or team allocation? | No. Genesis output is zero; all coins are mined. |
| Why is mining so easy? | The target is intentionally easy compared with Bitcoin, which also makes the chain cheap to attack. Retargeting every 2,016 blocks has raised live difficulty well above the launch target, so one PC is now unlikely to find a block. See [current difficulty and expected time](MINING.md#current-difficulty-and-expected-time). |
| How many coins exist? | 50 RVC per block, halving every 210,000 blocks, capped at 21,000,000 RVC. |
| When can I spend mined coins? | After 100 more blocks are added after the reward block (coinbase maturity). |
| Can I run a node or relay? | Yes. See [`FREE.md`](FREE.md) for the $0 path and [`DEPLOY.md`](DEPLOY.md) for deployment. |
| Where do I report a bug? | [GitHub issues](https://github.com/Coolblox/RevoCoin/issues). Include your OS, version, and steps. |

## Next

- [Mine RVC and run a public relay](MINING.md)
- [Run a node, not a VPS](NODES.md) and add it to the [relay registry](relays.json)
- [Run the whole project for $0](FREE.md)
- [Read the whitepaper](WHITEPAPER.md)
- [Market and listing reality](MARKET.md)
- [Contribute](../CONTRIBUTING.md)
