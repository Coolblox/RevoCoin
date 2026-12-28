import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';

import {
  COINBASE_MATURITY, MAX_MONEY, MAX_TX_BYTES, blockHashDisplay, createWallet, formatAmount,
  hashToDisplay, isAddress, maxSingleTransactionValue, parseAmount, selectSpendableCoins,
  serializeTransaction, signTransaction, txIdDisplay,
} from './core.js';
import { RevoNode } from './node.js';
import { mineRemote } from './miner.js';
import { DEFAULT_PROGRESS_INTERVAL_SECONDS, createProgressReporter } from './miner-progress.js';
import { startServer } from './server.js';
import { createBatchedSaver, saveNodeFile } from './saver.js';
import { isEncryptedWallet, readWalletFile, writeWalletFile } from './wallet.js';
import {
  DEFAULT_HD_PATH, createHdPayment, createHdWallet, deriveReceiveWallet, deriveWallet,
  encryptHdData, hdWalletCoins, hdWalletSummary, isHdWallet, readHdWallet, receivePath, writeHdWallet,
} from './hd.js';
import { formatWalletCoinReport, inspectWalletCoins } from './wallet-inspect.js';
import { loadBootstrapPeers } from './peers.js';

const [command, ...args] = process.argv.slice(2);
const option = (name, fallback) => {
  const index = args.indexOf(name);
  return index >= 0 && index + 1 < args.length ? args[index + 1] : fallback;
};
const positional = (offset) => {
  let seen = 0;
  for (const argument of args) {
    if (argument.startsWith('--')) continue;
    if (seen === offset) return argument;
    seen += 1;
  }
  return undefined;
};
const options = (name) => {
  const values = [];
  for (let index = 0; index < args.length - 1; index += 1) {
    if (args[index] === name) values.push(args[index + 1]);
  }
  return values;
};
const envFlag = (name) => ['1', 'true', 'yes', 'on'].includes(String(process.env[name] ?? '').toLowerCase());
const dataFile = option('--data', process.env.REVOCOIN_DATA ?? 'data/revocoin-node.json');
const walletFile = option('--wallet', process.env.REVOCOIN_WALLET ?? 'data/wallet.json');

const ensureParent = (file) => fs.mkdirSync(path.dirname(path.resolve(file)), { recursive: true });

function loadNode({ minFeeRate = 0 } = {}) {
  if (!fs.existsSync(dataFile)) return new RevoNode({ minFeeRate });
  return new RevoNode({ ...JSON.parse(fs.readFileSync(dataFile, 'utf8')), minFeeRate });
}

function saveNode(node) {
  saveNodeFile(dataFile, node);
}

function loadWallet(file = walletFile) {
  if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
  return readWalletFile(file, option('--passphrase', process.env.REVOCOIN_PASSPHRASE)).wallet;
}

function createPayment(node, wallet, to, amount, fee) {
  if (!isAddress(to)) throw new Error('invalid destination address');
  if (!Number.isSafeInteger(amount) || amount <= 0 || amount > MAX_MONEY) throw new Error('amount is out of range');
  if (!Number.isSafeInteger(fee) || fee < 0 || fee > MAX_MONEY) throw new Error('fee is out of range');
  const target = amount + fee;
  if (!Number.isSafeInteger(target) || target > MAX_MONEY) throw new Error('payment is too large');

  // Pending spends lock their inputs and immature coinbase rewards cannot move
  // yet; the node's spendableUtxos excludes both.  Selection is capped by the
  // conservative wire-size budget so the signed transaction always fits.
  const coins = node.spendableUtxos(wallet.address);
  const { selected, available } = selectSpendableCoins(coins, target, 1);

  const transaction = {
    version: 1,
    lockTime: 0,
    inputs: selected.map((coin) => ({
      txId: coin.txId,
      outputIndex: coin.outputIndex,
      publicKey: wallet.publicKey,
      signature: '',
    })),
    outputs: [{ address: to, amount }],
  };
  const change = available - target;
  if (change > 0) transaction.outputs.push({ address: wallet.address, amount: change });
  const signed = signTransaction(transaction, wallet.privateKey);
  if (serializeTransaction(signed).length > MAX_TX_BYTES) {
    throw new Error('transaction is too large after signing; send a smaller amount');
  }
  return signed;
}

function printStatus(node) {
  const status = node.status();
  console.log('RevoCoin status');
  console.log(`  height:        ${status.height}`);
  console.log(`  best block:    ${hashToDisplay(status.tip)}`);
  console.log(`  genesis:       ${hashToDisplay(status.genesis)}`);
  console.log(`  next bits:     0x${status.nextBits.toString(16)}`);
  console.log(`  mempool:       ${status.mempool} transaction(s)`);
  console.log(`  UTXOs:         ${status.utxos}`);
  console.log(`  unspent total: ${formatAmount(status.unspent)} RVC`);
}

if (command === 'init') {
  const node = new RevoNode();
  saveNode(node);
  console.log(`Initialized RevoCoin chain at ${dataFile}`);
  console.log(`Genesis: ${blockHashDisplay(node.chain[0])}`);
} else if (command === 'status') {
  printStatus(loadNode());
} else if (command === 'validate') {
  const node = loadNode();
  node.validateChain();
  console.log(`Chain is valid: ${blockHashDisplay(node.tip)} at height ${node.height}`);
} else if (command === 'wallet') {
  const subcommand = positional(0);
  if (subcommand === 'create') {
    const file = option('--wallet', positional(1) ?? 'data/wallet.json');
    const wallet = createWallet();
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    ensureParent(file);
    writeWalletFile(file, wallet, passphrase);
    console.log(`Created wallet: ${file}`);
    console.log(`Address: ${wallet.address}`);
    console.log(`Encrypted: ${passphrase ? 'yes (scrypt + AES-256-GCM)' : 'no'}`);
    if (!passphrase) console.log('Tip: pass --passphrase or set REVOCOIN_PASSPHRASE to encrypt the key at rest.');
  } else if (subcommand === 'info') {
    const file = option('--wallet', positional(1) ?? walletFile);
    if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    const stored = JSON.parse(fs.readFileSync(file, 'utf8'));
    if (isHdWallet(stored)) {
      const { seed, data } = readHdWallet(file, passphrase);
      console.log('Type: HD (BIP32-style)');
      console.log(`Address: ${data.address}`);
      console.log(`Path: ${data.path}`);
      console.log(`Next receive index: ${data.nextIndex}`);
      console.log(`Encrypted: ${data.crypto ? 'yes' : 'no'}`);
      if (fs.existsSync(dataFile)) {
        const node = loadNode();
        const summary = hdWalletSummary(node, seed, data);
        console.log(`Balance (first ${summary.addresses} addresses): ${formatAmount(summary.balance)} RVC`);
        console.log(`Spendable (first ${summary.addresses} addresses): ${formatAmount(summary.spendable)} RVC`);
        console.log(`Max single payment (incl. fee): ${formatAmount(summary.maxSingle)} RVC`);
      } else {
        console.log('Balance: 0.00000000 RVC (no chain file yet)');
      }
    } else {
      const { data, wallet } = readWalletFile(file, passphrase);
      console.log(`Address: ${wallet.address}`);
      console.log(`Type: single-key`);
      console.log(`Encrypted: ${isEncryptedWallet(data) ? 'yes' : 'no'}`);
      if (fs.existsSync(dataFile)) {
        const node = loadNode();
        console.log(`Balance: ${formatAmount(node.balance(wallet.address))} RVC`);
        console.log(`Spendable: ${formatAmount(node.spendableBalance(wallet.address))} RVC`);
        console.log(`Max single payment (incl. fee): ${formatAmount(maxSingleTransactionValue(node.spendableUtxos(wallet.address)))} RVC`);
      } else {
        console.log('Balance: 0.00000000 RVC (no chain file yet)');
      }
    }
  } else if (subcommand === 'hd-create') {
    const file = option('--wallet', positional(1) ?? 'data/hd-wallet.json');
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    ensureParent(file);
    const { data } = createHdWallet(passphrase);
    writeHdWallet(file, data);
    console.log(`Created HD wallet: ${file}`);
    console.log(`Address (index 0): ${data.address}`);
    console.log(`Path: ${data.path}`);
    console.log(`Encrypted: ${passphrase ? 'yes (scrypt + AES-256-GCM)' : 'no'}`);
    console.log('Back up this file: the seed controls every derived address.');
  } else if (subcommand === 'derive') {
    const file = option('--wallet', positional(1) ?? 'data/hd-wallet.json');
    if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    const { seed, data } = readHdWallet(file, passphrase);
    const indexText = option('--index');
    const path = option('--path', indexText !== undefined ? receivePath(Number(indexText)) : data.path);
    const wallet = deriveWallet(seed, path);
    console.log(`Path: ${path}`);
    console.log(`Address: ${wallet.address}`);
    console.log(`Public key: ${wallet.publicKey}`);
  } else if (subcommand === 'addresses') {
    const file = option('--wallet', positional(1) ?? 'data/hd-wallet.json');
    if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    const count = Number(option('--count', '10'));
    if (!Number.isInteger(count) || count < 1 || count > 1000) throw new Error('--count is out of range');
    const { seed } = readHdWallet(file, passphrase);
    for (let index = 0; index < count; index += 1) {
      const wallet = deriveReceiveWallet(seed, index);
      console.log(`${index}\t${wallet.address}\t${receivePath(index)}`);
    }
  } else if (subcommand === 'coins' || subcommand === 'utxos') {
    const file = option('--wallet', positional(1) ?? walletFile);
    if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
    if (!fs.existsSync(dataFile)) throw new Error('chain file does not exist; mine first');
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    const node = loadNode();
    const stored = JSON.parse(fs.readFileSync(file, 'utf8'));
    let report;
    if (isHdWallet(stored)) {
      const { seed, data } = readHdWallet(file, passphrase);
      report = hdWalletCoins(node, seed, data);
    } else {
      const { wallet } = readWalletFile(file, passphrase);
      report = {
        wallet: { type: 'single-key', address: wallet.address },
        ...inspectWalletCoins(node, [{ address: wallet.address }]),
      };
    }
    if (args.includes('--json')) console.log(JSON.stringify(report, null, 2));
    else process.stdout.write(formatWalletCoinReport(report, file));
  } else if (subcommand === 'encrypt') {
    const file = option('--wallet', positional(1) ?? walletFile);
    const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
    if (!passphrase) throw new Error('--passphrase or REVOCOIN_PASSPHRASE is required');
    const stored = JSON.parse(fs.readFileSync(file, 'utf8'));
    if (isHdWallet(stored)) {
      const { seed, data } = readHdWallet(file, stored.crypto ? passphrase : undefined);
      if (data.crypto) {
        console.log(`Wallet is already encrypted: ${file}`);
      } else {
        writeHdWallet(file, encryptHdData(data, seed, passphrase));
        console.log(`Encrypted HD wallet: ${file}`);
      }
    } else {
      const { data, wallet } = readWalletFile(file, passphrase);
      if (isEncryptedWallet(data)) {
        console.log(`Wallet is already encrypted: ${file}`);
      } else {
        writeWalletFile(file, wallet, passphrase);
        console.log(`Encrypted wallet: ${file}`);
      }
    }
  } else {
    console.log('Usage: revocoin wallet <create|hd-create|info|derive|addresses|coins|encrypt> [file] [--passphrase PASS]');
    process.exitCode = 1;
  }
} else if (command === 'mine') {
  const address = option('--address');
  if (!isAddress(address)) throw new Error('--address is required and must be a RevoCoin address');
  const nodeUrl = option('--node');
  const count = Number(option('--blocks', '1'));
  const minimum = nodeUrl ? 0 : 1;
  if (!Number.isInteger(count) || count < minimum || count > 1_000_000) {
    throw new Error(nodeUrl
      ? '--blocks must be 0 (mine continuously) or a positive integer'
      : '--blocks is out of range');
  }
  const progressInterval = Number(option('--progress-interval', String(DEFAULT_PROGRESS_INTERVAL_SECONDS)));
  if (!Number.isFinite(progressInterval) || progressInterval < 0 || progressInterval > 86_400) {
    throw new Error('--progress-interval must be between 0 and 86400 seconds');
  }
  const reporter = createProgressReporter({ intervalSeconds: progressInterval });
  const reportProgress = reporter.enabled;
  if (nodeUrl) {
    const interval = Number(option('--interval', '0'));
    if (!Number.isFinite(interval) || interval < 0) throw new Error('--interval must be zero or a positive number of seconds');
    const useLocalData = args.includes('--data') || process.env.REVOCOIN_DATA !== undefined;
    let accepted = 0;
    console.log(`Mining ${count === 0 ? 'continuously' : `${count} block(s)`} against ${nodeUrl}`);
    if (useLocalData) console.log(`Carrying local mempool from ${dataFile}`);
    await mineRemote({
      node: nodeUrl,
      address,
      blocks: count,
      interval,
      dataFile: useLocalData ? dataFile : undefined,
      onProgress: reportProgress ? (tries, info) => reporter.progress(tries, info) : undefined,
      onMined: (block) => {
        accepted += 1;
        console.log(`Mined ${block.height}: ${blockHashDisplay(block)} (accepted)`);
      },
    });
    console.log(`Accepted ${accepted} block(s) by ${nodeUrl}`);
  } else {
    const node = loadNode();
    for (let i = 0; i < count; i += 1) {
      if (reportProgress) reporter.begin({ block: i + 1, blocks: count, height: node.height + 1 });
      const block = node.mine(address, {
        onProgress: reportProgress ? (tries) => reporter.progress(tries) : undefined,
      });
      console.log(`Mined ${block.height}: ${blockHashDisplay(block)}`);
    }
    saveNode(node);
    console.log(`Saved chain to ${dataFile} at height ${node.height}`);
  }
} else if (command === 'send') {
  if (!fs.existsSync(dataFile)) throw new Error('chain file does not exist; mine first');
  const walletPath = option('--wallet', walletFile);
  if (!fs.existsSync(walletPath)) throw new Error(`wallet does not exist: ${walletPath}`);
  const passphrase = option('--passphrase', process.env.REVOCOIN_PASSPHRASE);
  const to = option('--to');
  const amount = parseAmount(option('--amount'));
  const feeText = option('--fee', '0');
  const fee = feeText === '0' ? 0 : parseAmount(feeText);
  const node = loadNode();
  const stored = JSON.parse(fs.readFileSync(walletPath, 'utf8'));
  let transaction;
  let changeAddress = null;
  if (isHdWallet(stored)) {
    const { seed, data } = readHdWallet(walletPath, passphrase);
    const payment = createHdPayment(node, seed, data, to, amount, fee);
    transaction = payment.transaction;
    changeAddress = payment.changeAddress;
    node.addTransaction(transaction);
    data.nextIndex = payment.nextIndex;
    writeHdWallet(walletPath, data);
  } else {
    const wallet = loadWallet(walletPath);
    transaction = createPayment(node, wallet, to, amount, fee);
    node.addTransaction(transaction);
  }
  saveNode(node);
  console.log('Transaction accepted into the mempool');
  console.log(`  txid:   ${txIdDisplay(transaction)}`);
  console.log(`  to:     ${to}`);
  console.log(`  amount: ${formatAmount(amount)} RVC`);
  console.log(`  fee:    ${formatAmount(fee)} RVC`);
  if (changeAddress) console.log(`  change: ${changeAddress}`);
  console.log('Mine a block to confirm it.');
} else if (command === 'balance') {
  const address = positional(0) ?? option('--address');
  if (!isAddress(address)) throw new Error('a valid address is required');
  const node = loadNode();
  console.log(`Balance:   ${formatAmount(node.balance(address))} RVC`);
  console.log(`Spendable: ${formatAmount(node.spendableBalance(address))} RVC`);
} else if (command === 'demo') {
  // Bitcoin's first transaction was a small payment between two early
  // participants.  This reproducible local demo does the same thing without
  // touching the user's chain file: mine enough blocks to mature a reward,
  // pay a second wallet, and confirm the payment.
  const miner = createWallet();
  const recipient = createWallet();
  const node = new RevoNode();
  for (let block = 0; block <= COINBASE_MATURITY; block += 1) node.mine(miner.address);
  const amount = parseAmount('10');
  const fee = parseAmount('0.001');
  const payment = createPayment(node, miner, recipient.address, amount, fee);
  node.addTransaction(payment);
  const block = node.mine(miner.address);
  console.log('RevoCoin launch demo');
  console.log(`  genesis:          ${blockHashDisplay(node.chain[0])}`);
  console.log(`  miner:            ${miner.address}`);
  console.log(`  recipient:        ${recipient.address}`);
  console.log(`  blocks mined:     ${COINBASE_MATURITY + 2}`);
  console.log(`  first payment:    ${txIdDisplay(payment)}`);
  console.log(`  amount:           ${formatAmount(amount)} RVC`);
  console.log(`  fee:              ${formatAmount(fee)} RVC`);
  console.log(`  confirmed in:     #${block.height} ${blockHashDisplay(block)}`);
  console.log(`  miner balance:    ${formatAmount(node.balance(miner.address))} RVC`);
  console.log(`  recipient balance: ${formatAmount(node.balance(recipient.address))} RVC`);
  console.log(`  chain valid:      ${node.validateChain() ? 'yes' : 'no'}`);
  console.log('Genesis rewards are unspendable; this demo uses temporary wallets and is not a premine.');
  const out = option('--out');
  if (out) {
    ensureParent(out);
    fs.writeFileSync(out, JSON.stringify(node.toJSON(), null, 2));
    console.log(`  saved demo chain:  ${out}`);
  }
} else if (command === 'start') {
  const flagText = option('--min-fee-rate');
  const envText = process.env.REVOCOIN_MIN_FEE_RATE;
  const minFeeRateText = String(flagText ?? (envText !== undefined && envText !== '' ? envText : '0')).trim();
  const minFeeRate = /^\d+$/.test(minFeeRateText) ? Number(minFeeRateText) : NaN;
  if (!Number.isSafeInteger(minFeeRate) || minFeeRate > MAX_MONEY) {
    throw new Error('--min-fee-rate must be zero or a positive integer in atoms per byte (maximum 2100000000000000)');
  }
  const node = loadNode({ minFeeRate });
  const port = Number(option('--port', process.env.PORT ?? '28444'));
  const host = option('--host', process.env.HOST ?? '127.0.0.1');
  const peers = options('--peer').map((peer) => peer.replace(/\/+$/, ''));
  const bootstrapPeers = loadBootstrapPeers(options('--bootstrap'), option('--bootstrap-file'));
  const readOnly = args.includes('--read-only') || envFlag('REVOCOIN_READ_ONLY');
  const publicMode = args.includes('--public') || envFlag('REVOCOIN_PUBLIC');
  if (readOnly && publicMode) throw new Error('--read-only and --public cannot be combined');
  const trustProxy = args.includes('--trust-proxy') || envFlag('REVOCOIN_TRUST_PROXY');
  const requestRateLimit = Number(option('--rate-limit', process.env.REVOCOIN_RATE_LIMIT ?? '240'));
  const blockRateLimit = Number(option('--block-rate-limit', process.env.REVOCOIN_BLOCK_RATE_LIMIT ?? '30'));
  const txRateLimit = Number(option('--tx-rate-limit', process.env.REVOCOIN_TX_RATE_LIMIT ?? '60'));
  if (!Number.isFinite(requestRateLimit) || requestRateLimit < 0) throw new Error('--rate-limit must be zero or a positive number');
  if (!Number.isFinite(blockRateLimit) || blockRateLimit < 0) throw new Error('--block-rate-limit must be zero or a positive number');
  if (!Number.isFinite(txRateLimit) || txRateLimit < 0) throw new Error('--tx-rate-limit must be zero or a positive number');
  const saver = createBatchedSaver(dataFile, node);
  const shutdown = () => {
    saver.flush();
    process.exit(0);
  };
  process.once('SIGINT', shutdown);
  process.once('SIGTERM', shutdown);
  process.once('exit', () => saver.flush());
  await startServer(node, {
    port,
    host,
    peers,
    bootstrapPeers,
    readOnly,
    publicMode,
    trustProxy,
    requestRateLimit,
    blockRateLimit,
    txRateLimit,
    onChange: () => saver.schedule(),
  });
  const mode = readOnly ? ' (read-only)' : publicMode ? ' (public relay)' : '';
  console.log(`RevoCoin node listening on http://${host === '0.0.0.0' ? '127.0.0.1' : host}:${port}${mode}`);
  if (host === '0.0.0.0' && publicMode) {
    console.log('Public relay bound to all interfaces: POST /mine is disabled; POST /transactions and POST /blocks are rate limited per client. Use TLS and a rate-limiting proxy.');
  } else if (host === '0.0.0.0' && readOnly) {
    console.log('Bound to all interfaces in read-only mode; use a firewall or reverse proxy in front of it.');
  } else if (host === '0.0.0.0') {
    console.log('Bound to all interfaces with mutation endpoints enabled; use a firewall or reverse proxy in front of it.');
  }
} else {
  console.log('Usage: revocoin <init|start|demo|mine|send|balance|status|validate|wallet> [options]');
  console.log('  wallet create [file] [--passphrase PASS]');
  console.log('  wallet hd-create [file] [--passphrase PASS]');
  console.log('  wallet info [file] [--passphrase PASS]');
  console.log('  wallet derive [file] [--index N] [--path PATH] [--passphrase PASS]');
  console.log('  wallet addresses [file] [--count N] [--passphrase PASS]');
  console.log('  wallet coins [file] [--passphrase PASS] [--data FILE] [--json]');
  console.log('  wallet utxos is an alias of wallet coins');
  console.log('  wallet encrypt [file] [--passphrase PASS]');
  console.log('  demo [--out FILE]');
  console.log('  mine --address ADDR [--blocks N] [--progress-interval S]');
  console.log('  mine --node URL --address ADDR [--blocks N] [--interval S] [--data FILE] [--progress-interval S]');
  console.log('  send --wallet FILE --to ADDR --amount RVC [--fee RVC]');
  console.log('  start [--port PORT] [--host HOST] [--peer URL]... [--bootstrap URL]... [--bootstrap-file FILE] [--read-only | --public] [--trust-proxy] [--rate-limit N] [--block-rate-limit N] [--tx-rate-limit N] [--min-fee-rate N]');
  console.log('  --min-fee-rate N (or REVOCOIN_MIN_FEE_RATE): minimum atoms per serialized byte for new transactions (default 0)');
  console.log('  --bootstrap / --bootstrap-file seed peer discovery; peers exchange addresses via GET /api/peers, learned peers are in-memory only');
  process.exitCode = 1;
}
