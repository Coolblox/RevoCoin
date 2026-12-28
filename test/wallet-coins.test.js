import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  COIN, INITIAL_SUBSIDY, createWallet, parseAmount,
} from '../src/core.js';
import {
  DEFAULT_HD_PATH, createHdPayment, deriveReceiveWallet, encryptHdData, hdWalletCoins,
  hdWalletSummary, receivePath, writeHdWallet,
} from '../src/hd.js';
import { RevoNode } from '../src/node.js';
import { compareWalletCoins, formatWalletCoinReport, inspectWalletCoins } from '../src/wallet-inspect.js';
import { writeWalletFile } from '../src/wallet.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const cli = path.join(root, 'src', 'cli.js');
const binary = [
  process.env.REVOCOIN_BIN,
  path.join(root, 'build', 'Release', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin'),
].filter(Boolean).find((candidate) => fs.existsSync(candidate));

const SEED = Buffer.alloc(32, 21);
const RECEIVE0 = deriveReceiveWallet(SEED, 0);
const CLEAN_ENV = Object.fromEntries(
  Object.entries(process.env).filter(([name]) => !name.startsWith('REVOCOIN_')),
);

// 101 blocks mined to receive index 0 give two mature 50 RVC rewards and 99
// immature rewards.  Every test starts from a clone so each can add its own
// pending payments without repeating the slow JavaScript mining loop.
let baseCache = null;
function baseNode() {
  if (baseCache !== null) return baseCache;
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(RECEIVE0.address);
  baseCache = node;
  return baseCache;
}
const cloneBase = () => new RevoNode(JSON.parse(JSON.stringify(baseNode().toJSON())));

function run(command, args, options = {}) {
  const result = spawnSync(command, args, { encoding: 'utf8', env: CLEAN_ENV, ...options });
  return { code: result.status, stdout: result.stdout, stderr: result.stderr };
}
const runJs = (args, options = {}) => run(process.execPath, [cli, ...args], options);

function hdWalletData(nextIndex, passphrase) {
  const base = {
    version: 2,
    type: 'hd',
    address: RECEIVE0.address,
    publicKey: RECEIVE0.publicKey,
    path: DEFAULT_HD_PATH,
    nextIndex,
    createdAt: '2026-01-01T00:00:00.000Z',
  };
  return passphrase ? encryptHdData(base, SEED, passphrase) : { ...base, seed: SEED.toString('hex') };
}

test('wallet coin inspection classifies confirmed coins and ignores pending outputs', () => {
  const node = cloneBase();
  assert.equal(node.pendingSpentOutpoints().size, 0);
  const report = inspectWalletCoins(node, [{ address: RECEIVE0.address }]);
  assert.equal(report.height, 101);
  assert.deepEqual(report.summary, {
    balance: 101 * INITIAL_SUBSIDY,
    spendable: 2 * INITIAL_SUBSIDY,
    pendingSpent: 0,
    immature: 99 * INITIAL_SUBSIDY,
  });
  assert.equal(report.coins.length, 101);
  const [first, second, third] = report.coins;
  assert.equal(first.state, 'spendable');
  assert.equal(first.amount, 50 * COIN);
  assert.equal(first.coinbase, true);
  assert.equal(first.pendingSpent, false);
  assert.equal(first.height, 2);
  assert.equal(first.confirmations, 100);
  assert.equal(first.address, RECEIVE0.address);
  assert.equal(first.outputIndex, 0);
  assert.match(first.txId, /^[0-9a-f]{64}$/);
  assert.equal(first.maturesAt, undefined);
  assert.equal('addressIndex' in first, false);
  assert.equal('path' in first, false);
  assert.equal(second.state, 'spendable');
  assert.equal(second.height, 1);
  assert.equal(second.confirmations, 101);
  assert.equal(third.state, 'immature');
  assert.equal(third.height, 101);
  assert.equal(third.confirmations, 1);
  assert.equal(third.maturesAt, 201);
  assert.equal(report.coins.at(-1).height, 3);
  assert.equal(report.coins.at(-1).maturesAt, 103);
  for (let index = 2; index < report.coins.length; index += 1) {
    assert.equal(report.coins[index].state, 'immature');
    assert.equal(report.coins[index].height, 103 - index);
    assert.equal(report.coins[index].maturesAt, report.coins[index].height + 100);
  }
  for (let index = 1; index < report.coins.length; index += 1) {
    assert.ok(compareWalletCoins(report.coins[index - 1], report.coins[index]) <= 0);
  }
  const counts = { spendable: 0, 'pending-spent': 0, immature: 0 };
  const totals = { balance: 0, spendable: 0, pendingSpent: 0, immature: 0 };
  for (const coin of report.coins) {
    counts[coin.state] += 1;
    totals.balance += coin.amount;
    if (coin.state === 'spendable') totals.spendable += coin.amount;
    else if (coin.state === 'pending-spent') totals.pendingSpent += coin.amount;
    else totals.immature += coin.amount;
  }
  assert.deepEqual(counts, { spendable: 2, 'pending-spent': 0, immature: 99 });
  assert.deepEqual(totals, report.summary);

  const bob = createWallet();
  assert.deepEqual(inspectWalletCoins(node, [{ address: bob.address }]), {
    height: 101,
    summary: { balance: 0, spendable: 0, pendingSpent: 0, immature: 0 },
    coins: [],
  });

  const payment = createHdPayment(
    node, SEED, { nextIndex: 0 }, bob.address, parseAmount('10'), parseAmount('0.001'),
  );
  node.addTransaction(payment.transaction);

  const locked = inspectWalletCoins(node, [{ address: RECEIVE0.address }]);
  assert.deepEqual(locked.summary, {
    balance: 101 * INITIAL_SUBSIDY,
    spendable: INITIAL_SUBSIDY,
    pendingSpent: INITIAL_SUBSIDY,
    immature: 99 * INITIAL_SUBSIDY,
  });
  assert.equal(locked.coins.length, 101);
  assert.equal(locked.coins[0].state, 'spendable');
  assert.equal(locked.coins[0].pendingSpent, false);
  assert.equal(locked.coins[0].height + locked.coins[1].height, 3);
  assert.equal(locked.coins[1].state, 'pending-spent');
  assert.equal(locked.coins[1].pendingSpent, true);
  assert.equal(locked.coins[1].maturesAt, undefined);
  assert.equal(locked.coins[1].confirmations, 102 - locked.coins[1].height);
  assert.equal(locked.summary.spendable, node.spendableBalance(RECEIVE0.address));
  assert.equal(locked.summary.balance, node.balance(RECEIVE0.address));
  // The recipient's incoming payment is still in the mempool, so it is not a confirmed coin.
  const bobReport = inspectWalletCoins(node, [{ address: bob.address }]);
  assert.equal(bobReport.coins.length, 0);
  assert.equal(bobReport.summary.balance, 0);
});

test('HD coin inspection scans the receive window and reports pending spends', () => {
  const node = cloneBase();
  const initial = hdWalletCoins(node, SEED, { nextIndex: 0 });
  assert.deepEqual(initial.wallet, { type: 'hd', nextIndex: 0, addresses: 20 });
  assert.equal(initial.coins.length, 101);
  for (const coin of initial.coins) {
    assert.equal(coin.address, RECEIVE0.address);
    assert.equal(coin.addressIndex, 0);
    assert.equal(coin.path, receivePath(0));
  }
  assert.equal(initial.summary.balance, node.balance(RECEIVE0.address));
  assert.equal(initial.summary.spendable, node.spendableBalance(RECEIVE0.address));

  const bob = createWallet();
  const first = createHdPayment(
    node, SEED, { nextIndex: 0 }, bob.address, parseAmount('10'), parseAmount('0.001'),
  );
  node.addTransaction(first.transaction);
  const pending = hdWalletCoins(node, SEED, { nextIndex: first.nextIndex });
  assert.deepEqual(pending.wallet, { type: 'hd', nextIndex: 1, addresses: 21 });
  assert.equal(pending.coins.length, 101);
  assert.equal(pending.coins[0].state, 'spendable');
  assert.equal(pending.coins[1].state, 'pending-spent');
  assert.equal(pending.coins[1].pendingSpent, true);
  assert.equal(pending.coins[1].path, receivePath(0));
  assert.equal(pending.summary.spendable, INITIAL_SUBSIDY);
  assert.equal(pending.summary.pendingSpent, INITIAL_SUBSIDY);
  const pendingView = hdWalletSummary(node, SEED, { nextIndex: 1 });
  assert.equal(pending.summary.balance, pendingView.balance);
  assert.equal(pending.summary.spendable, pendingView.spendable);

  node.mine(RECEIVE0.address);
  const confirmed = hdWalletCoins(node, SEED, { nextIndex: 1 });
  assert.equal(confirmed.height, 102);
  const change = confirmed.coins.find((coin) => !coin.coinbase);
  assert.ok(change, 'confirmed HD change output should be listed');
  assert.equal(change.address, RECEIVE0.address);
  assert.equal(change.addressIndex, 0);
  assert.equal(change.state, 'spendable');
  assert.equal(change.amount, 50 * COIN - parseAmount('10') - parseAmount('0.001'));
  assert.equal(change.height, 102);
  assert.equal(change.confirmations, 1);
  assert.equal(change.maturesAt, undefined);

  const second = createHdPayment(
    node, SEED, { nextIndex: 1 }, bob.address, parseAmount('20'), parseAmount('0.0002'),
  );
  assert.equal(second.nextIndex, 2);
  assert.equal(second.changeAddress, deriveReceiveWallet(SEED, 1).address);
  node.addTransaction(second.transaction);
  node.mine(RECEIVE0.address);
  const final = hdWalletCoins(node, SEED, { nextIndex: 2 });
  assert.deepEqual(final.wallet, { type: 'hd', nextIndex: 2, addresses: 22 });
  const indexOne = final.coins.filter((coin) => coin.addressIndex === 1);
  assert.equal(indexOne.length, 1);
  assert.equal(indexOne[0].address, deriveReceiveWallet(SEED, 1).address);
  assert.equal(indexOne[0].path, receivePath(1));
  assert.equal(indexOne[0].amount, 50 * COIN - parseAmount('20') - parseAmount('0.0002'));
  assert.equal(indexOne[0].state, 'spendable');
  assert.equal(indexOne[0].coinbase, false);
  assert.equal(indexOne[0].height, 103);
  const finalView = hdWalletSummary(node, SEED, { nextIndex: 2 });
  assert.equal(final.summary.balance, finalView.balance);
  assert.equal(final.summary.spendable, finalView.spendable);
  assert.equal(final.coins.reduce((total, coin) => total + coin.amount, 0), final.summary.balance);
  for (const coin of final.coins.filter((entry) => entry.state === 'immature')) {
    assert.equal(coin.maturesAt, coin.height + 100);
    assert.equal(coin.pendingSpent, false);
  }
  assert.equal(node.validateChain(), true);
});

test('wallet coin reports format identical human-readable text for both wallet types', () => {
  const hdReport = {
    wallet: { type: 'hd', nextIndex: 1, addresses: 21 },
    height: 101,
    summary: { balance: 6_000_000_500, spendable: 5_000_000_000, pendingSpent: 1_000_000_000, immature: 500 },
    coins: [
      {
        txId: 'ab'.repeat(32),
        outputIndex: 0,
        amount: 5_000_000_000,
        address: 'aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY',
        addressIndex: 0,
        path: "m/44'/82'/0'/0/0",
        height: 5,
        confirmations: 97,
        coinbase: true,
        pendingSpent: false,
        state: 'spendable',
      },
      {
        txId: 'cd'.repeat(32),
        outputIndex: 1,
        amount: 1_000_000_000,
        address: 'aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi',
        addressIndex: 1,
        path: "m/44'/82'/0'/0/1",
        height: 4,
        confirmations: 98,
        coinbase: false,
        pendingSpent: true,
        state: 'pending-spent',
      },
      {
        txId: 'ef'.repeat(32),
        outputIndex: 2,
        amount: 500,
        address: 'aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU',
        addressIndex: 2,
        path: "m/44'/82'/0'/0/2",
        height: 100,
        confirmations: 2,
        coinbase: true,
        pendingSpent: false,
        state: 'immature',
        maturesAt: 200,
      },
    ],
  };
  const expectedHd = [
    'Wallet: data/hd.dat (HD, next receive index 1)',
    'Chain height: 101',
    'Addresses scanned: 21 (receive indices 0..20)',
    'Coins: 3 (1 spendable, 1 pending-spent, 1 immature)',
    '',
    `  spendable          50.00000000 RVC  coinbase  mined #5  index 0 aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY  ${'ab'.repeat(32)}:0`,
    `  pending-spent      10.00000000 RVC  regular   mined #4  index 1 aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi  ${'cd'.repeat(32)}:1  (locked by a pending payment)`,
    `  immature            0.00000500 RVC  coinbase  mined #100  index 2 aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU  ${'ef'.repeat(32)}:2  (matures at #200)`,
    '',
    'Summary:',
    '  balance:           60.00000500 RVC',
    '  spendable:         50.00000000 RVC',
    '  pending-spent:     10.00000000 RVC',
    '  immature:           0.00000500 RVC',
    '',
  ].join('\n');
  assert.equal(formatWalletCoinReport(hdReport, 'data/hd.dat'), expectedHd);

  const singleReport = {
    wallet: { type: 'single-key', address: 'aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY' },
    height: 3,
    summary: { balance: 0, spendable: 0, pendingSpent: 0, immature: 0 },
    coins: [],
  };
  const expectedSingle = [
    'Wallet: data/wallet.dat (single-key)',
    'Address: aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY',
    'Chain height: 3',
    'Coins: 0 (0 spendable, 0 pending-spent, 0 immature)',
    '',
    'Summary:',
    '  balance:            0.00000000 RVC',
    '  spendable:          0.00000000 RVC',
    '  pending-spent:      0.00000000 RVC',
    '  immature:           0.00000000 RVC',
    '',
  ].join('\n');
  assert.equal(formatWalletCoinReport(singleReport, 'data/wallet.dat'), expectedSingle);
});

test('wallet coins CLI prints text, JSON, aliases, and errors', (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-wallet-coins-js-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const chainFile = path.join(directory, 'chain.json');
  fs.writeFileSync(chainFile, JSON.stringify(baseNode().toJSON()));
  const singleFile = path.join(directory, 'single.json');
  writeWalletFile(singleFile, {
    address: RECEIVE0.address,
    publicKey: RECEIVE0.publicKey,
    privateKey: RECEIVE0.privateKey,
  });

  const expectedSingle = {
    wallet: { type: 'single-key', address: RECEIVE0.address },
    ...inspectWalletCoins(cloneBase(), [{ address: RECEIVE0.address }]),
  };
  const singleText = runJs(['wallet', 'coins', singleFile, '--data', chainFile]);
  assert.equal(singleText.code, 0, singleText.stderr);
  assert.equal(singleText.stdout, formatWalletCoinReport(expectedSingle, singleFile));
  const singleLines = singleText.stdout.split('\n');
  assert.equal(singleLines[0], `Wallet: ${singleFile} (single-key)`);
  assert.equal(singleLines[1], `Address: ${RECEIVE0.address}`);
  assert.equal(singleLines[2], 'Chain height: 101');
  assert.equal(singleLines[3], 'Coins: 101 (2 spendable, 0 pending-spent, 99 immature)');

  const singleJson = runJs(['wallet', 'coins', singleFile, '--data', chainFile, '--json']);
  assert.equal(singleJson.code, 0, singleJson.stderr);
  assert.deepEqual(JSON.parse(singleJson.stdout), expectedSingle);

  const aliasText = runJs(['wallet', 'utxos', singleFile, '--data', chainFile]);
  assert.equal(aliasText.code, 0, aliasText.stderr);
  assert.equal(aliasText.stdout, singleText.stdout);
  const aliasJson = runJs(['wallet', 'utxos', '--wallet', singleFile, '--data', chainFile, '--json']);
  assert.equal(aliasJson.code, 0, aliasJson.stderr);
  assert.deepEqual(JSON.parse(aliasJson.stdout), expectedSingle);

  const noWallet = runJs(['wallet', 'coins', path.join(directory, 'missing.json'), '--data', chainFile]);
  assert.notEqual(noWallet.code, 0);
  assert.match(noWallet.stderr, /wallet does not exist:/);
  const noChain = runJs([
    'wallet', 'coins', singleFile, '--data', path.join(directory, 'missing-chain.json'),
  ]);
  assert.notEqual(noChain.code, 0);
  assert.match(noChain.stderr, /chain file does not exist; mine first/);

  const hdFile = path.join(directory, 'hd.json');
  writeHdWallet(hdFile, hdWalletData(0));
  const hdText = runJs(['wallet', 'coins', '--wallet', hdFile, '--data', chainFile]);
  assert.equal(hdText.code, 0, hdText.stderr);
  const hdLines = hdText.stdout.split('\n');
  assert.equal(hdLines[0], `Wallet: ${hdFile} (HD, next receive index 0)`);
  assert.equal(hdLines[1], 'Chain height: 101');
  assert.equal(hdLines[2], 'Addresses scanned: 20 (receive indices 0..19)');
  assert.equal(hdLines[3], 'Coins: 101 (2 spendable, 0 pending-spent, 99 immature)');
  const hdJsonRun = runJs(['wallet', 'coins', '--wallet', hdFile, '--data', chainFile, '--json']);
  assert.equal(hdJsonRun.code, 0, hdJsonRun.stderr);
  const hdJson = JSON.parse(hdJsonRun.stdout);
  assert.deepEqual(hdJson.wallet, { type: 'hd', nextIndex: 0, addresses: 20 });
  assert.equal(hdJson.coins[0].addressIndex, 0);
  assert.equal(hdJson.coins[0].path, receivePath(0));
  assert.equal(hdJson.summary.balance, 101 * INITIAL_SUBSIDY);
  assert.equal(hdText.stdout, formatWalletCoinReport(hdJson, hdFile));

  const bob = createWallet();
  const pendingNode = cloneBase();
  const payment = createHdPayment(
    pendingNode, SEED, { nextIndex: 0 }, bob.address, parseAmount('10'), parseAmount('0.001'),
  );
  pendingNode.addTransaction(payment.transaction);
  const pendingChain = path.join(directory, 'pending-chain.json');
  fs.writeFileSync(pendingChain, JSON.stringify(pendingNode.toJSON()));
  const pendingHdFile = path.join(directory, 'hd-pending.json');
  writeHdWallet(pendingHdFile, hdWalletData(1));
  const pendingRun = runJs([
    'wallet', 'coins', '--wallet', pendingHdFile, '--data', pendingChain, '--json',
  ]);
  assert.equal(pendingRun.code, 0, pendingRun.stderr);
  const pending = JSON.parse(pendingRun.stdout);
  assert.deepEqual(pending.wallet, { type: 'hd', nextIndex: 1, addresses: 21 });
  assert.equal(pending.coins[0].state, 'spendable');
  assert.equal(pending.coins[1].state, 'pending-spent');
  assert.equal(pending.coins[1].pendingSpent, true);
  assert.equal(pending.summary.spendable, INITIAL_SUBSIDY);
  assert.equal(pending.summary.pendingSpent, INITIAL_SUBSIDY);

  const bobFile = path.join(directory, 'bob.json');
  writeWalletFile(bobFile, {
    address: bob.address, publicKey: bob.publicKey, privateKey: bob.privateKey,
  });
  const bobRun = runJs(['wallet', 'coins', bobFile, '--data', pendingChain, '--json']);
  assert.equal(bobRun.code, 0, bobRun.stderr);
  const bobReport = JSON.parse(bobRun.stdout);
  assert.equal(bobReport.coins.length, 0);
  assert.equal(bobReport.summary.balance, 0);

  const encryptedFile = path.join(directory, 'hd-encrypted.json');
  writeHdWallet(encryptedFile, hdWalletData(0, 'correct horse'));
  const locked = runJs(['wallet', 'coins', '--wallet', encryptedFile, '--data', chainFile]);
  assert.notEqual(locked.code, 0);
  assert.match(locked.stderr, /wallet is encrypted; supply --passphrase/);
  const unlocked = runJs(
    ['wallet', 'coins', '--wallet', encryptedFile, '--data', chainFile, '--json'],
    { env: { ...CLEAN_ENV, REVOCOIN_PASSPHRASE: 'correct horse' } },
  );
  assert.equal(unlocked.code, 0, unlocked.stderr);
  assert.deepEqual(JSON.parse(unlocked.stdout).wallet, { type: 'hd', nextIndex: 0, addresses: 20 });
  const wrong = runJs([
    'wallet', 'coins', '--wallet', encryptedFile, '--data', chainFile, '--passphrase', 'wrong',
  ]);
  assert.notEqual(wrong.code, 0);
  assert.match(wrong.stderr, /incorrect|corrupted/);
});

test('the C++ wallet coins command matches the JavaScript JSON report and text format', {
  skip: binary ? false : 'C++ binary not built (run cmake --build build --config Release)',
}, (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-wallet-coins-cpp-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const chainFile = path.join(directory, 'chain.dat');
  const walletFile = path.join(directory, 'hd.dat');
  const seed = '000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f';
  const created = run(binary, ['wallet', 'create', '--hd', '--seed', seed, '--wallet', walletFile]);
  assert.equal(created.code, 0, created.stderr);
  const address = /^Address: (\S+)$/m.exec(created.stdout)?.[1];
  assert.ok(address);
  const mined = run(binary, [
    'mine', '--address', address, '--blocks', '101', '--data', chainFile, '--progress-interval', '0',
  ]);
  assert.equal(mined.code, 0, mined.stderr);

  // The Windows C runtime writes CRLF for C++ stdout; normalize it before
  // comparing against the JavaScript formatter's LF output.
  const text = run(binary, ['wallet', 'coins', '--wallet', walletFile, '--data', chainFile]);
  assert.equal(text.code, 0, text.stderr);
  const textOutput = text.stdout.replace(/\r\n/g, '\n');
  const lines = textOutput.split('\n');
  assert.equal(lines[0], `Wallet: ${walletFile} (HD, next receive index 0)`);
  assert.equal(lines[1], 'Chain height: 101');
  assert.equal(lines[2], 'Addresses scanned: 20 (receive indices 0..19)');
  assert.equal(lines[3], 'Coins: 101 (2 spendable, 0 pending-spent, 99 immature)');
  const alias = run(binary, ['wallet', 'utxos', '--wallet', walletFile, '--data', chainFile]);
  assert.equal(alias.code, 0, alias.stderr);
  assert.equal(alias.stdout, text.stdout);

  const jsonRun = run(binary, ['wallet', 'coins', '--wallet', walletFile, '--data', chainFile, '--json']);
  assert.equal(jsonRun.code, 0, jsonRun.stderr);
  const report = JSON.parse(jsonRun.stdout);
  assert.deepEqual(report.wallet, { type: 'hd', nextIndex: 0, addresses: 20 });
  assert.equal(report.height, 101);
  assert.deepEqual(report.summary, {
    balance: 101 * INITIAL_SUBSIDY,
    spendable: 2 * INITIAL_SUBSIDY,
    pendingSpent: 0,
    immature: 99 * INITIAL_SUBSIDY,
  });
  assert.equal(report.coins.length, 101);
  assert.equal(report.coins[0].state, 'spendable');
  assert.equal(report.coins[0].addressIndex, 0);
  assert.equal(report.coins[0].path, "m/44'/82'/0'/0/0");
  assert.equal(report.coins[0].amount, 50 * COIN);
  assert.equal(report.coins[0].height, 2);
  assert.equal(report.coins[0].confirmations, 100);
  assert.equal(report.coins[0].coinbase, true);
  assert.equal('maturesAt' in report.coins[0], false);
  assert.equal(report.coins[2].state, 'immature');
  assert.equal(report.coins[2].maturesAt, 201);
  // The human text from C++ must be identical (apart from Windows CRLF) to the
  // JavaScript formatter fed the same JSON report.
  assert.equal(textOutput, formatWalletCoinReport(report, walletFile));

  const bobFile = path.join(directory, 'bob.dat');
  const bobCreated = run(binary, ['wallet', 'create', '--wallet', bobFile]);
  assert.equal(bobCreated.code, 0, bobCreated.stderr);
  const bobAddress = /^Address: (\S+)$/m.exec(bobCreated.stdout)?.[1];
  assert.ok(bobAddress);
  const sent = run(binary, [
    'send', '--wallet', walletFile, '--to', bobAddress, '--amount', '10', '--fee', '0.001', '--data', chainFile,
  ]);
  assert.equal(sent.code, 0, sent.stderr);
  const pendingJsonRun = run(binary, [
    'wallet', 'coins', '--wallet', walletFile, '--data', chainFile, '--json',
  ]);
  assert.equal(pendingJsonRun.code, 0, pendingJsonRun.stderr);
  const pending = JSON.parse(pendingJsonRun.stdout);
  assert.deepEqual(pending.wallet, { type: 'hd', nextIndex: 1, addresses: 21 });
  assert.equal(pending.coins[0].state, 'spendable');
  assert.equal(pending.coins[1].state, 'pending-spent');
  assert.equal(pending.coins[1].pendingSpent, true);
  assert.equal(pending.summary.spendable, INITIAL_SUBSIDY);
  assert.equal(pending.summary.pendingSpent, INITIAL_SUBSIDY);
  assert.equal(pending.summary.immature, 99 * INITIAL_SUBSIDY);
  const pendingText = run(binary, ['wallet', 'utxos', '--wallet', walletFile, '--data', chainFile]);
  assert.equal(pendingText.code, 0, pendingText.stderr);
  assert.equal(
    pendingText.stdout.replace(/\r\n/g, '\n'),
    formatWalletCoinReport(pending, walletFile),
  );

  const singleFile = path.join(directory, 'single.dat');
  const singleCreated = run(binary, ['wallet', 'create', '--wallet', singleFile]);
  assert.equal(singleCreated.code, 0, singleCreated.stderr);
  const singleJson = run(binary, [
    'wallet', 'coins', '--wallet', singleFile, '--data', chainFile, '--json',
  ]);
  assert.equal(singleJson.code, 0, singleJson.stderr);
  const singleReport = JSON.parse(singleJson.stdout);
  assert.equal(singleReport.wallet.type, 'single-key');
  assert.equal(singleReport.coins.length, 0);
  const singleText = run(binary, ['wallet', 'coins', '--wallet', singleFile, '--data', chainFile]);
  assert.equal(singleText.code, 0, singleText.stderr);
  assert.equal(
    singleText.stdout.replace(/\r\n/g, '\n'),
    formatWalletCoinReport(singleReport, singleFile),
  );

  const missingWallet = run(binary, [
    'wallet', 'coins', '--wallet', path.join(directory, 'missing.dat'), '--data', chainFile,
  ]);
  assert.notEqual(missingWallet.code, 0);
  assert.match(missingWallet.stderr, /wallet file does not exist:/);
  const missingChain = run(binary, [
    'wallet', 'coins', '--wallet', walletFile, '--data', path.join(directory, 'missing.dat'),
  ]);
  assert.notEqual(missingChain.code, 0);
  assert.match(missingChain.stderr, /chain file does not exist; mine first/);
});
