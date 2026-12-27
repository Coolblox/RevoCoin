import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  COIN, MAX_MONEY, blockHash, createWallet, serializeTransaction, signTransaction, txId,
} from '../src/core.js';
import { RevoNode } from '../src/node.js';

// Shared chain for mempool-policy tests: 101 coinbase blocks make two 50 RVC
// rewards mature, and one split transaction turns one reward into small
// independent coins so tests do not each repeat 100 slow JavaScript blocks.
let fundedCache = null;
function fundedFixture() {
  if (fundedCache !== null) return fundedCache;
  const alice = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(alice.address);
  const coin = node.spendableUtxos(alice.address).sort((left, right) => right.amount - left.amount)[0];
  const outputs = Array.from({ length: 8 }, () => ({ address: alice.address, amount: 5 * COIN }));
  outputs.push({ address: alice.address, amount: coin.amount - 8 * 5 * COIN - 1_000 });
  const split = signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: alice.publicKey, signature: '' }],
    outputs,
  }, alice.privateKey);
  node.addTransaction(split);
  node.mine(alice.address);
  fundedCache = { alice, node };
  return fundedCache;
}

function policyNode(policy = {}, mempool = []) {
  const { node } = fundedFixture();
  const state = JSON.parse(JSON.stringify(node.toJSON()));
  return new RevoNode({ chain: state.chain, mempool, ...policy });
}

function spendableCoins(node, wallet) {
  return node.spendableUtxos(wallet.address).sort((left, right) => right.amount - left.amount);
}

function paymentFrom(wallet, coin, to, amount, fee) {
  const change = coin.amount - amount - fee;
  assert.ok(change >= 0, 'test payment spends more than its coin');
  const outputs = [{ address: to, amount }];
  if (change > 0) outputs.push({ address: wallet.address, amount: change });
  return signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: wallet.publicKey, signature: '' }],
    outputs,
  }, wallet.privateKey);
}

test('mempool minimum fee rate rejects low-fee transactions and reload bypasses it', () => {
  const { alice } = fundedFixture();
  const bob = createWallet();
  const plain = policyNode();
  const [coin] = spendableCoins(plain, alice);
  const fee = 12_345;
  const payment = paymentFrom(alice, coin, bob.address, 1 * COIN, fee);
  const size = serializeTransaction(payment).length;
  const floorRate = Math.floor(fee / size);
  assert.ok(floorRate > 0);

  const strict = policyNode({ minFeeRate: floorRate + 1 });
  assert.throws(
    () => strict.addTransaction(payment),
    new RegExp(`transaction fee rate is below the minimum of ${floorRate + 1} atoms per byte`),
  );
  assert.equal(strict.mempool.size, 0);

  const threshold = policyNode({ minFeeRate: floorRate });
  assert.equal(threshold.addTransaction(payment), txId(payment));
  assert.deepEqual(threshold.mempoolOrder, [txId(payment)]);

  // The default policy (minimum 0) still accepts a zero-fee transaction.
  const zeroFeeCoin = spendableCoins(plain, alice)[1];
  const zeroFee = paymentFrom(alice, zeroFeeCoin, bob.address, 1 * COIN, 0);
  assert.equal(plain.addTransaction(zeroFee), txId(zeroFee));

  // Saved mempool entries bypass the admission policy, even when both the
  // fee-rate floor and the size caps are stricter than the saved entries.
  const reloaded = policyNode(
    { minFeeRate: 1_000_000, maxMempoolTransactions: 1, maxMempoolBytes: 1 },
    [payment],
  );
  assert.equal(reloaded.mempool.has(txId(payment)), true);
  assert.deepEqual(reloaded.mempoolOrder, [txId(payment)]);
  assert.equal(reloaded.validateChain(), true);
  assert.throws(() => reloaded.addTransaction(zeroFee), /below the minimum/);
  assert.equal(reloaded.mempool.size, 1);

  assert.throws(() => new RevoNode({ minFeeRate: -1 }), /minFeeRate/);
  assert.throws(() => new RevoNode({ minFeeRate: 1.5 }), /minFeeRate/);
  assert.throws(() => new RevoNode({ minFeeRate: MAX_MONEY + 1 }), /minFeeRate/);
  assert.throws(() => new RevoNode({ maxMempoolTransactions: 0 }), /maxMempoolTransactions/);
  assert.throws(() => new RevoNode({ maxMempoolBytes: 0 }), /maxMempoolBytes/);
});

test('replacement by fee removes conflicting transactions and their descendants', () => {
  const { alice } = fundedFixture();
  const bob = createWallet();
  const carol = createWallet();

  // Single conflict: fee and fee rate must both strictly improve.
  {
    const node = policyNode();
    const [coin] = spendableCoins(node, alice);
    const original = paymentFrom(alice, coin, bob.address, 1 * COIN, 2_000);
    const originalId = node.addTransaction(original);

    // One output gives a higher fee rate with a lower total fee.
    const smaller = paymentFrom(alice, coin, bob.address, coin.amount - 1_990, 1_990);
    assert.ok(
      1_990 * serializeTransaction(original).length >
      2_000 * serializeTransaction(smaller).length,
      'test setup: smaller should have the higher fee rate',
    );
    assert.throws(
      () => node.addTransaction(smaller),
      /replacement fee must exceed the combined fee of replaced transactions/,
    );
    assert.deepEqual(node.mempoolOrder, [originalId]);

    // A higher total fee spread over many more bytes loses on fee rate.
    const bulkyOutputs = [{ address: carol.address, amount: 1 * COIN }];
    for (let index = 0; index < 20; index += 1) bulkyOutputs.push({ address: bob.address, amount: 1_000 });
    bulkyOutputs.push({ address: alice.address, amount: coin.amount - 1 * COIN - 20 * 1_000 - 2_500 });
    const bulky = signTransaction({
      version: 1,
      lockTime: 0,
      inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: alice.publicKey, signature: '' }],
      outputs: bulkyOutputs,
    }, alice.privateKey);
    assert.ok(
      2_500 * serializeTransaction(original).length <
      2_000 * serializeTransaction(bulky).length,
      'test setup: bulky should have the lower fee rate',
    );
    assert.throws(
      () => node.addTransaction(bulky),
      /replacement fee rate must exceed every replaced transaction's fee rate/,
    );
    assert.deepEqual(node.mempoolOrder, [originalId]);

    const better = paymentFrom(alice, coin, carol.address, 2 * COIN, 3_000);
    const betterId = node.addTransaction(better);
    assert.deepEqual(node.mempoolOrder, [betterId]);
    assert.equal(node.mempool.has(originalId), false);
    assert.equal(node.mempool.has(txId(smaller)), false);
    const block = node.mine(alice.address);
    assert.equal(block.transactions.length, 2);
    assert.equal(node.balance(carol.address), 2 * COIN);
    assert.equal(node.balance(bob.address), 0);
    assert.equal(node.validateChain(), true);
  }

  // Conflict with a parent also replaces every descendant, and the combined
  // fee plus each replaced transaction's fee rate must be beaten.
  {
    const node = policyNode();
    const [funding] = spendableCoins(node, alice);
    const parent = paymentFrom(alice, funding, bob.address, 1 * COIN, 1_000);
    const parentId = node.addTransaction(parent);
    const parentChange = { txId: parentId, outputIndex: 1, amount: funding.amount - 1 * COIN - 1_000 };
    const child = paymentFrom(alice, parentChange, carol.address, 2 * COIN, 20_000);
    const childId = node.addTransaction(child);
    assert.deepEqual(node.mempoolOrder, [parentId, childId]);
    const parentSize = serializeTransaction(parent).length;
    const childSize = serializeTransaction(child).length;
    const combined = 21_000;

    // Beats each individual fee rate and the parent's fee, but not their sum.
    const almost = paymentFrom(alice, funding, carol.address, 2 * COIN, combined - 100);
    const almostSize = serializeTransaction(almost).length;
    assert.ok((combined - 100) * parentSize > 1_000 * almostSize);
    assert.ok((combined - 100) * childSize > 20_000 * almostSize);
    assert.throws(
      () => node.addTransaction(almost),
      /replacement fee must exceed the combined fee of replaced transactions/,
    );
    assert.deepEqual(node.mempoolOrder, [parentId, childId]);

    // Beats the combined fee, but its bulky size drops the rate below the
    // high-rate child: rejected without removing anything.
    const bulkyOutputs = [{ address: carol.address, amount: 2 * COIN }];
    for (let index = 0; index < 24; index += 1) bulkyOutputs.push({ address: bob.address, amount: 1_000 });
    bulkyOutputs.push({ address: alice.address, amount: funding.amount - 2 * COIN - 24 * 1_000 - 25_000 });
    const lowRate = signTransaction({
      version: 1,
      lockTime: 0,
      inputs: [{ txId: funding.txId, outputIndex: funding.outputIndex, publicKey: alice.publicKey, signature: '' }],
      outputs: bulkyOutputs,
    }, alice.privateKey);
    assert.ok(25_000 > combined);
    assert.ok(25_000 * childSize < 20_000 * serializeTransaction(lowRate).length);
    assert.throws(
      () => node.addTransaction(lowRate),
      /replacement fee rate must exceed every replaced transaction's fee rate/,
    );
    assert.deepEqual(node.mempoolOrder, [parentId, childId]);

    const replacement = paymentFrom(alice, funding, carol.address, 3 * COIN, combined + 500);
    const replacementId = node.addTransaction(replacement);
    assert.deepEqual(node.mempoolOrder, [replacementId]);
    assert.equal(node.mempool.has(parentId), false);
    assert.equal(node.mempool.has(childId), false);
    const block = node.mine(alice.address);
    assert.equal(block.transactions.length, 2);
    assert.equal(node.balance(bob.address), 0);
    assert.equal(node.balance(carol.address), 3 * COIN);
    assert.equal(node.validateChain(), true);
  }
});

test('mempool limits evict lowest-fee-rate leaves atomically and protect ancestors', () => {
  const { alice } = fundedFixture();
  const bob = createWallet();

  // Transaction-count limit: a fee rate that cannot beat the lowest leaf is
  // rejected; a higher one evicts just that leaf.
  {
    const node = policyNode({ maxMempoolTransactions: 2 });
    const [coinLow, coinMedium, coinHigh] = spendableCoins(node, alice);
    const low = paymentFrom(alice, coinLow, bob.address, 1 * COIN, 100);
    const medium = paymentFrom(alice, coinMedium, bob.address, 1 * COIN, 2_000);
    const lowId = node.addTransaction(low);
    const mediumId = node.addTransaction(medium);
    assert.deepEqual(node.mempoolOrder, [lowId, mediumId]);

    const tooLow = paymentFrom(alice, coinHigh, bob.address, 1 * COIN, 50);
    assert.ok(50 * serializeTransaction(low).length < 100 * serializeTransaction(tooLow).length);
    assert.throws(() => node.addTransaction(tooLow), /mempool is full: fee rate is too low/);
    assert.deepEqual(node.mempoolOrder, [lowId, mediumId]);

    const high = paymentFrom(alice, coinHigh, bob.address, 1 * COIN, 5_000);
    const highId = node.addTransaction(high);
    assert.deepEqual(node.mempoolOrder, [mediumId, highId]);
    assert.equal(node.mempool.has(lowId), false);
    assert.equal(node.mempool.size, 2);
  }

  // Equal fee rates evict the oldest leaf first.
  {
    const node = policyNode({ maxMempoolTransactions: 2 });
    const coins = spendableCoins(node, alice);
    const tieCoins = coins.slice(0, 4);
    const fee = 10_000;
    const groups = new Map();
    let first;
    let second;
    for (let offset = 0; offset < 400 && second === undefined; offset += 1) {
      const coin = tieCoins[offset % tieCoins.length];
      const transaction = paymentFrom(alice, coin, bob.address, 1 * COIN + offset, fee);
      const size = serializeTransaction(transaction).length;
      const group = groups.get(size) ?? [];
      const match = group.find((entry) => entry.coin.txId !== coin.txId || entry.coin.outputIndex !== coin.outputIndex);
      if (match !== undefined) {
        first = match.transaction;
        second = transaction;
        break;
      }
      group.push({ coin, transaction });
      groups.set(size, group);
    }
    assert.ok(first !== undefined && second !== undefined, 'could not build equal-size test payments');
    assert.equal(serializeTransaction(first).length, serializeTransaction(second).length);

    const firstId = node.addTransaction(first);
    const secondId = node.addTransaction(second);
    const higher = paymentFrom(alice, coins.at(-1), bob.address, 1 * COIN, 30_000);
    assert.ok(
      30_000 * serializeTransaction(second).length >
      fee * serializeTransaction(higher).length,
    );
    const higherId = node.addTransaction(higher);
    assert.deepEqual(node.mempoolOrder, [secondId, higherId]);
    assert.equal(node.mempool.has(firstId), false);
  }

  // Byte limit: evicts the lowest-fee-rate leaf when the new transaction does
  // not fit in the remaining byte budget.
  {
    const scratch = policyNode();
    const [coinA, coinB, coinC] = spendableCoins(scratch, alice);
    const txA = paymentFrom(alice, coinA, bob.address, 1 * COIN, 100);
    const txB = paymentFrom(alice, coinB, bob.address, 1 * COIN, 5_000);
    const txC = paymentFrom(alice, coinC, bob.address, 1 * COIN, 2_000);
    const sizeA = serializeTransaction(txA).length;
    const sizeB = serializeTransaction(txB).length;
    const sizeC = serializeTransaction(txC).length;
    const node = policyNode({ maxMempoolBytes: sizeA + sizeB + 10 }, [txA, txB]);
    assert.deepEqual(node.mempoolOrder, [txId(txA), txId(txB)]);
    assert.ok(sizeC > 10);
    assert.ok(2_000 * sizeA > 100 * sizeC);
    assert.ok(2_000 * sizeB < 5_000 * sizeC);
    const idC = node.addTransaction(txC);
    assert.deepEqual(node.mempoolOrder, [txId(txB), idC]);
    assert.equal(node.mempool.has(txId(txA)), false);
  }

  // Evictions are staged: if a later required eviction fails the fee-rate
  // check, removing the earlier leaf is not committed.
  {
    const scratch = policyNode();
    const [coinA, coinB, coinC] = spendableCoins(scratch, alice);
    const txA = paymentFrom(alice, coinA, bob.address, 1 * COIN, 100);
    const txB = paymentFrom(alice, coinB, bob.address, 1 * COIN, 20_000);
    const txC = paymentFrom(alice, coinC, bob.address, 1 * COIN, 2_000);
    const node = policyNode({ maxMempoolTransactions: 1 }, [txA, txB]);
    assert.deepEqual(node.mempoolOrder, [txId(txA), txId(txB)]);
    assert.throws(() => node.addTransaction(txC), /mempool is full: fee rate is too low/);
    assert.deepEqual(node.mempoolOrder, [txId(txA), txId(txB)]);
    assert.equal(node.mempool.has(txId(txC)), false);
  }

  // Ancestors of the new transaction cannot be evicted, even though they are
  // leaves with lower fee rates than the independent leaf.
  {
    const node = policyNode({ maxMempoolTransactions: 3 });
    const [coinParent, coinLeaf] = spendableCoins(node, alice);
    const parent = paymentFrom(alice, coinParent, bob.address, 1 * COIN, 1_000);
    const parentId = node.addTransaction(parent);
    const parentChange = { txId: parentId, outputIndex: 1, amount: coinParent.amount - 1 * COIN - 1_000 };
    const middle = paymentFrom(alice, parentChange, bob.address, 1 * COIN, 1_000);
    const middleId = node.addTransaction(middle);
    const middleChange = { txId: middleId, outputIndex: 1, amount: parentChange.amount - 1 * COIN - 1_000 };
    const leaf = paymentFrom(alice, coinLeaf, bob.address, 1 * COIN, 12_000);
    const leafId = node.addTransaction(leaf);
    assert.deepEqual(node.mempoolOrder, [parentId, middleId, leafId]);

    const lowChild = paymentFrom(alice, middleChange, bob.address, 1 * COIN, 5_000);
    assert.ok(5_000 * serializeTransaction(leaf).length < 12_000 * serializeTransaction(lowChild).length);
    assert.throws(() => node.addTransaction(lowChild), /mempool is full: fee rate is too low/);
    assert.deepEqual(node.mempoolOrder, [parentId, middleId, leafId]);

    const goodChild = paymentFrom(alice, middleChange, bob.address, 1 * COIN, 20_000);
    assert.ok(20_000 * serializeTransaction(leaf).length > 12_000 * serializeTransaction(goodChild).length);
    const goodId = node.addTransaction(goodChild);
    assert.deepEqual(node.mempoolOrder, [parentId, middleId, goodId]);
    assert.equal(node.mempool.has(leafId), false);
    assert.equal(node.mempool.has(parentId), true);
    assert.equal(node.mempool.has(middleId), true);
    const block = node.mine(alice.address);
    assert.equal(block.transactions.length, 4);
    assert.equal(node.balance(bob.address), 3 * COIN);
    assert.equal(node.validateChain(), true);
  }
});

test('reorganization re-admits valid pending transactions even below the fee policy', () => {
  const { alice } = fundedFixture();
  const bob = createWallet();
  const plain = policyNode();
  const [coin] = spendableCoins(plain, alice);
  const payment = paymentFrom(alice, coin, bob.address, 1 * COIN, 0);
  const paymentId = txId(payment);
  assert.equal(plain.addTransaction(payment), paymentId);
  assert.equal(plain.height, 102);

  const strict = new RevoNode({
    chain: plain.chain,
    mempool: [payment],
    minFeeRate: 1_000_000,
    maxMempoolTransactions: 1,
  });
  assert.equal(strict.height, 102);
  assert.equal(strict.mempool.has(paymentId), true);

  // A competing branch that forks before the last blocks has more cumulative
  // work and leaves the pending payment's input untouched.
  const branch = new RevoNode({ chain: strict.chain.slice(0, 100) });
  for (let block = 0; block < 4; block += 1) branch.mine(bob.address);
  assert.equal(branch.height, 103);
  assert.notEqual(blockHash(branch.chain[100]), blockHash(strict.chain[100]));
  assert.equal(strict.syncChain(branch.chain), true);
  assert.equal(strict.height, 103);
  assert.equal(strict.mempool.has(paymentId), true);
  assert.deepEqual(strict.mempoolOrder, [paymentId]);
  assert.equal(strict.mempoolPolicy.minFeeRate, 1_000_000);

  // New admissions on the reorganized node still enforce the strict policy.
  const [otherCoin] = spendableCoins(strict, alice);
  const cheap = paymentFrom(alice, otherCoin, bob.address, 1 * COIN, 0);
  assert.throws(() => strict.addTransaction(cheap), /below the minimum/);
  assert.equal(strict.mempool.size, 1);
  assert.equal(strict.validateChain(), true);
});

test('CLI start validates --min-fee-rate and REVOCOIN_MIN_FEE_RATE before binding', () => {
  const cli = fileURLToPath(new URL('../src/cli.js', import.meta.url));
  const tempData = path.join(os.tmpdir(), `revocoin-min-fee-cli-${process.pid}.json`);
  const cases = [
    [['--min-fee-rate', '-1'], {}],
    [['--min-fee-rate', '1.5'], {}],
    [['--min-fee-rate', 'abc'], {}],
    [['--min-fee-rate', String(MAX_MONEY + 1)], {}],
    [[], { REVOCOIN_MIN_FEE_RATE: 'nope' }],
  ];
  for (const [args, env] of cases) {
    const result = spawnSync(process.execPath, [cli, 'start', '--data', tempData, ...args], {
      encoding: 'utf8',
      env: { ...process.env, REVOCOIN_MIN_FEE_RATE: '', ...env },
      timeout: 10_000,
    });
    assert.equal(result.status, 1);
    assert.match(result.stderr, /--min-fee-rate must be zero or a positive integer in atoms per byte/);
  }
});
