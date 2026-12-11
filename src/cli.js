import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';

import {
  COINBASE_MATURITY, MAX_MONEY, blockHashDisplay, createWallet, formatAmount,
  hashToDisplay, isAddress, parseAmount, signTransaction, txIdDisplay, walletFromPrivateKey,
} from './core.js';
import { RevoNode } from './node.js';
import { startServer } from './server.js';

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
const dataFile = option('--data', 'data/revocoin-node.json');
const walletFile = option('--wallet', 'data/wallet.json');

const ensureParent = (file) => fs.mkdirSync(path.dirname(path.resolve(file)), { recursive: true });

function loadNode() {
  if (!fs.existsSync(dataFile)) return new RevoNode();
  return new RevoNode(JSON.parse(fs.readFileSync(dataFile, 'utf8')));
}

function saveNode(node) {
  ensureParent(dataFile);
  fs.writeFileSync(dataFile, JSON.stringify(node.toJSON(), null, 2));
}

function loadWallet(file = walletFile) {
  if (!fs.existsSync(file)) throw new Error(`wallet does not exist: ${file}`);
  const data = JSON.parse(fs.readFileSync(file, 'utf8'));
  if (!data.privateKey) throw new Error('wallet has no private key');
  return walletFromPrivateKey(data.privateKey);
}

function createPayment(node, wallet, to, amount, fee) {
  if (!isAddress(to)) throw new Error('invalid destination address');
  if (!Number.isSafeInteger(amount) || amount <= 0 || amount > MAX_MONEY) throw new Error('amount is out of range');
  if (!Number.isSafeInteger(fee) || fee < 0 || fee > MAX_MONEY) throw new Error('fee is out of range');
  const target = amount + fee;
  if (!Number.isSafeInteger(target) || target > MAX_MONEY) throw new Error('payment is too large');

  const spent = new Set();
  for (const transaction of node.mempool.values())
    for (const input of transaction.inputs) spent.add(`${input.txId}:${input.outputIndex}`);

  const coins = node.getUtxos(wallet.address)
    .filter((coin) => !coin.coinbase ||
      (node.height + 1 >= coin.height && node.height + 1 - coin.height >= COINBASE_MATURITY))
    .filter((coin) => !spent.has(`${coin.txId}:${coin.outputIndex}`))
    .sort((left, right) => right.amount - left.amount);

  const selected = [];
  let available = 0;
  for (const coin of coins) {
    selected.push(coin);
    available += coin.amount;
    if (available >= target) break;
  }
  if (available < target) throw new Error('not enough spendable balance (coinbase rewards mature after 100 blocks)');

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
  return signTransaction(transaction, wallet.privateKey);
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
    ensureParent(file);
    fs.writeFileSync(file, JSON.stringify(wallet, null, 2), { mode: 0o600 });
    console.log(`Created wallet: ${file}`);
    console.log(`Address: ${wallet.address}`);
  } else if (subcommand === 'info') {
    const wallet = loadWallet(option('--wallet', positional(1) ?? walletFile));
    console.log(`Address: ${wallet.address}`);
    if (fs.existsSync(dataFile)) {
      const node = loadNode();
      console.log(`Balance: ${formatAmount(node.balance(wallet.address))} RVC`);
      console.log(`Spendable: ${formatAmount(node.spendableBalance(wallet.address))} RVC`);
    } else {
      console.log('Balance: 0.00000000 RVC (no chain file yet)');
    }
  } else {
    console.log('Usage: revocoin wallet <create|info> [file]');
    process.exitCode = 1;
  }
} else if (command === 'mine') {
  const address = option('--address');
  if (!isAddress(address)) throw new Error('--address is required and must be a RevoCoin address');
  const count = Number(option('--blocks', '1'));
  if (!Number.isInteger(count) || count < 1 || count > 1_000_000) throw new Error('--blocks is out of range');
  const node = loadNode();
  for (let i = 0; i < count; i += 1) {
    const block = node.mine(address);
    console.log(`Mined ${block.height}: ${blockHashDisplay(block)}`);
  }
  saveNode(node);
  console.log(`Saved chain to ${dataFile} at height ${node.height}`);
} else if (command === 'send') {
  if (!fs.existsSync(dataFile)) throw new Error('chain file does not exist; mine first');
  const wallet = loadWallet();
  const to = option('--to');
  const amount = parseAmount(option('--amount'));
  const feeText = option('--fee', '0');
  const fee = feeText === '0' ? 0 : parseAmount(feeText);
  const node = loadNode();
  const transaction = createPayment(node, wallet, to, amount, fee);
  node.addTransaction(transaction);
  saveNode(node);
  console.log('Transaction accepted into the mempool');
  console.log(`  txid:   ${txIdDisplay(transaction)}`);
  console.log(`  to:     ${to}`);
  console.log(`  amount: ${formatAmount(amount)} RVC`);
  console.log(`  fee:    ${formatAmount(fee)} RVC`);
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
} else if (command === 'start') {
  const node = loadNode();
  const port = Number(option('--port', '28444'));
  const peers = options('--peer').map((peer) => peer.replace(/\/+$/, ''));
  await startServer(node, { port, peers, onChange: () => saveNode(node) });
  console.log(`RevoCoin node listening on http://127.0.0.1:${port}`);
} else {
  console.log('Usage: revocoin <init|start|demo|mine|send|balance|status|validate|wallet> [options]');
  console.log('  wallet create [file]');
  console.log('  wallet info [file]');
  console.log('  demo');
  console.log('  mine --address ADDR [--blocks N]');
  console.log('  send --wallet FILE --to ADDR --amount RVC [--fee RVC]');
  console.log('  start [--port PORT] [--peer URL]...');
  process.exitCode = 1;
}
