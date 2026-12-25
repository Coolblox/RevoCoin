import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { INITIAL_SUBSIDY, createWallet, parseAmount } from '../src/core.js';
import { RevoNode } from '../src/node.js';
import {
  DEFAULT_HD_PATH, createHdPayment, createHdWallet, deriveReceiveWallet, deriveWallet,
  hdWalletSummary, masterNode, parsePath, readHdWallet, receivePath, writeHdWallet,
} from '../src/hd.js';

test('HD derivation is deterministic and separates receive indexes', () => {
  const seed = Buffer.alloc(32, 7);
  const first = deriveReceiveWallet(seed, 0);
  const again = deriveReceiveWallet(seed, 0);
  const second = deriveReceiveWallet(seed, 1);

  assert.equal(first.address, again.address);
  assert.equal(first.publicKey, again.publicKey);
  assert.notEqual(first.address, second.address);
  assert.equal(first.path, `${receivePath(0)}`);

  const master = masterNode(seed);
  assert.equal(typeof master.publicKey, 'string');
  assert.equal(master.publicKey.length, 66);
});

test('HD paths are validated and hardened segments are supported', () => {
  assert.deepEqual(parsePath("m/44'/82'/0'/0/0"), [
    44 + 0x80000000,
    82 + 0x80000000,
    0x80000000,
    0,
    0,
  ]);
  assert.deepEqual(parsePath('m/0/1h/2'), [0, 0x80000001, 2]);
  assert.throws(() => parsePath('n/0'), /invalid derivation path/);
  assert.throws(() => parsePath("m/2147483648'"), /invalid path segment/);
  assert.throws(() => parsePath('m//0'), /invalid derivation path/);
  assert.equal(DEFAULT_HD_PATH, "m/44'/82'/0'/0/0");
  assert.equal(deriveWallet(Buffer.alloc(32, 1)).path, DEFAULT_HD_PATH);
});

test('HD derivation matches the fixed C++ cross-language vector', () => {
  const seed = Buffer.from('000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f', 'hex');
  const first = deriveReceiveWallet(seed, 0);
  assert.equal(first.address, 'aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY');
  assert.equal(first.publicKey, '035af2c1e1c9ae42d618a6ec5a95287576aff5ad844a67ce536d742a67d94f2b9d');
  assert.equal(deriveReceiveWallet(seed, 1).address, 'aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi');
  assert.equal(deriveReceiveWallet(seed, 2).address, 'aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU');
});

test('an encrypted HD wallet stores no plaintext seed and requires its passphrase', () => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-hd-'));
  const file = path.join(directory, 'hd.json');
  const { seed, data } = createHdWallet('hd secret');
  try {
    writeHdWallet(file, data);
    const raw = JSON.parse(fs.readFileSync(file, 'utf8'));
    assert.equal(raw.type, 'hd');
    assert.equal(raw.seed, undefined);
    assert.equal(typeof raw.crypto.ciphertext, 'string');
    assert.throws(() => readHdWallet(file, undefined), /encrypted/);
    assert.throws(() => readHdWallet(file, 'wrong'), /incorrect|corrupted/);

    const loaded = readHdWallet(file, 'hd secret');
    assert.deepEqual(loaded.seed, seed);
    assert.equal(deriveReceiveWallet(loaded.seed, 0).address, data.address);
  } finally {
    fs.rmSync(directory, { recursive: true, force: true });
  }
});

test('an HD wallet can spend coins received across derived addresses', () => {
  const seed = Buffer.alloc(32, 9);
  const receive = deriveReceiveWallet(seed, 0);
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(receive.address);
  assert.equal(node.balance(receive.address), 101 * INITIAL_SUBSIDY);

  const bob = createWallet();
  const payment = createHdPayment(node, seed, { nextIndex: 0 }, bob.address, parseAmount('10'), parseAmount('0.001'));
  node.addTransaction(payment.transaction);
  const block = node.mine(receive.address);

  assert.equal(block.height, 102);
  assert.equal(payment.nextIndex, 1);
  assert.equal(payment.changeAddress, receive.address);
  assert.equal(node.balance(bob.address), parseAmount('10'));
  // The miner collects the fee in block 102 as well as the subsidy, so the
  // wallet's balance falls by exactly the payment amount.
  assert.equal(node.balance(receive.address), 102 * INITIAL_SUBSIDY - parseAmount('10'));
  assert.equal(node.validateChain(), true);
  assert.equal(node.height, 102);
});

test('HD pending spends leave spendable coins and report payment limits', () => {
  const seed = Buffer.alloc(32, 11);
  const receive = deriveReceiveWallet(seed, 0);
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(receive.address);
  assert.equal(node.spendableBalance(receive.address), 2 * INITIAL_SUBSIDY);

  const bob = createWallet();
  const first = createHdPayment(
    node, seed, { nextIndex: 0 }, bob.address, parseAmount('10'), parseAmount('0.001'),
  );
  assert.equal(first.nextIndex, 1);
  assert.equal(first.changeAddress, receive.address);
  node.addTransaction(first.transaction);

  const pending = hdWalletSummary(node, seed, { nextIndex: 1 });
  assert.equal(pending.balance, 101 * INITIAL_SUBSIDY);
  assert.equal(pending.spendable, INITIAL_SUBSIDY);
  assert.equal(pending.maxSingle, INITIAL_SUBSIDY);
  assert.throws(
    () => createHdPayment(node, seed, { nextIndex: 1 }, bob.address, parseAmount('60'), parseAmount('0.001')),
    /not enough spendable balance: 50\.00000000 RVC is spendable/,
  );

  const second = createHdPayment(
    node, seed, { nextIndex: 1 }, bob.address, parseAmount('20'), parseAmount('0.002'),
  );
  assert.equal(second.nextIndex, 2);
  assert.equal(second.changeAddress, deriveReceiveWallet(seed, 1).address);
  assert.equal(first.transaction.inputs.length, 1);
  assert.equal(second.transaction.inputs.length, 1);
  assert.notEqual(
    `${first.transaction.inputs[0].txId}:${first.transaction.inputs[0].outputIndex}`,
    `${second.transaction.inputs[0].txId}:${second.transaction.inputs[0].outputIndex}`,
  );
  node.addTransaction(second.transaction);

  const noCoins = hdWalletSummary(node, seed, { nextIndex: 2 });
  assert.equal(noCoins.balance, 101 * INITIAL_SUBSIDY);
  assert.equal(noCoins.spendable, 0);
  assert.equal(noCoins.maxSingle, 0);
  assert.throws(
    () => createHdPayment(node, seed, { nextIndex: 2 }, bob.address, parseAmount('1'), 0),
    /not enough spendable balance: 0\.00000000 RVC is spendable/,
  );

  const block = node.mine(receive.address);
  assert.equal(block.transactions.length, 3);
  assert.equal(node.mempool.size, 0);
  assert.equal(node.balance(bob.address), parseAmount('30'));
  assert.equal(node.balance(deriveReceiveWallet(seed, 1).address), parseAmount('29.998'));
  const confirmed = hdWalletSummary(node, seed, { nextIndex: 2 });
  assert.equal(confirmed.balance, parseAmount('5070'));
  assert.equal(confirmed.spendable, parseAmount('119.997'));
  assert.equal(confirmed.maxSingle, parseAmount('119.997'));
  assert.equal(node.validateChain(), true);
});
