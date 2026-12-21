import test from 'node:test';
import assert from 'node:assert/strict';

import {
  COINBASE_MATURITY, INITIAL_SUBSIDY, MAX_MONEY, createWallet, parseAmount,
  signTransaction, subsidy,
} from '../src/core.js';
import {
  buildOutputs, computeStats, createStatsTracker, formatBytes, formatDuration,
  formatFeeRate, formatRvc, formatShare, issuanceEras, renderActivityChart,
  renderEraChart, renderSupplyCurveChart, summarizeBlock, summarizeTransaction,
  toCsv,
} from '../src/explorer.js';
import { RevoNode } from '../src/node.js';

test('formatting helpers render exact amounts and readable units', () => {
  assert.equal(formatRvc(0), '0');
  assert.equal(formatRvc(1), '0.00000001');
  assert.equal(formatRvc(123_456_789), '1.23456789');
  assert.equal(formatRvc(5_000_000_000), '50');
  assert.equal(formatRvc(MAX_MONEY), '21000000');

  assert.equal(formatShare(0), '0%');
  assert.equal(formatShare(0.5), '50.0%');
  assert.equal(formatShare(0.00074), '0.074%');
  assert.equal(formatShare(0.00005), '0.0050%');
  assert.equal(formatShare(Number.NaN), '—');

  assert.equal(formatBytes(999), '999 B');
  assert.equal(formatBytes(2048), '2.0 kB');
  assert.equal(formatBytes(10240), '10 kB');
  assert.equal(formatBytes(1024 * 1024), '1.00 MB');

  assert.equal(formatDuration(9.5), '9.50 s');
  assert.equal(formatDuration(75), '1m 15s');
  assert.equal(formatDuration(3661), '1h 1m');
  assert.equal(formatDuration(null), '—');

  assert.equal(formatFeeRate(456.62), '456.62 atoms/B');
  assert.equal(formatFeeRate(null), '—');
});

test('the halving schedule has 33 non-empty eras and approaches the cap', () => {
  const eras = issuanceEras();
  assert.equal(eras.length, 33);
  assert.equal(eras[0].startHeight, 0);
  assert.equal(eras[0].endHeight, 209_999);
  assert.equal(eras[0].subsidy, INITIAL_SUBSIDY);
  assert.equal(eras[0].share, 0.5);
  assert.equal(eras[1].share, 0.25);
  assert.equal(eras[1].startHeight, 210_000);
  assert.equal(eras.at(-1).subsidy, 1);
  assert.equal(eras.at(-1).startHeight, 32 * 210_000);

  let cumulative = 0;
  for (const era of eras) {
    assert.equal(era.cumulativeBefore, cumulative);
    assert.equal(era.coins, era.subsidy * 210_000);
    cumulative = era.cumulativeAfter;
  }
  // The floor division leaves a few atoms unmined, exactly like Bitcoin's
  // schedule: 20,999,999.9769 RVC.
  assert.equal(cumulative, 2_099_999_997_690_000);
  const shares = eras.reduce((total, era) => total + era.share, 0);
  assert.ok(Math.abs(shares - 1) < 1e-6);
});

test('CSV export quotes commas, quotes, and newlines', () => {
  const csv = toCsv([
    ['height', 'memo'],
    [1, 'plain'],
    [2, 'a,b'],
    [3, 'say "hi"'],
    [4, 'line\nbreak'],
    [5, null],
  ]);
  assert.equal(csv, 'height,memo\r\n1,plain\r\n2,"a,b"\r\n3,"say ""hi"""\r\n4,"line\nbreak"\r\n5,\r\n');
});

const makeTransfer = (node, from, to, amount, fee) => {
  const coin = node.getUtxos(from.address).find((candidate) =>
    !candidate.coinbase || node.height + 1 - candidate.height >= COINBASE_MATURITY);
  const change = coin.amount - amount - fee;
  const outputs = [{ address: to.address, amount }];
  if (change > 0) outputs.push({ address: from.address, amount: change });
  return signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: from.publicKey, signature: '' }],
    outputs,
  }, from.privateKey);
};

test('transaction and block summaries report real sizes, fees, and rewards', () => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(alice.address);

  const amount = parseAmount('10');
  const fee = parseAmount('0.001');
  const payment = makeTransfer(node, alice, bob, amount, fee);
  node.addTransaction(payment);

  const outputs = buildOutputs(node);
  const summary = summarizeTransaction(payment, outputs);
  assert.equal(summary.coinbase, false);
  assert.equal(summary.complete, true);
  assert.equal(summary.fee, fee);
  assert.equal(summary.inputTotal, INITIAL_SUBSIDY);
  assert.equal(summary.outputTotal, INITIAL_SUBSIDY - fee);
  assert.ok(summary.size > 0);
  assert.ok(Math.abs(summary.feeRate - fee / summary.size) < 1e-12);

  const coinbase = summarizeTransaction(node.chain[1].transactions[0], outputs);
  assert.equal(coinbase.coinbase, true);
  assert.equal(coinbase.fee, null);
  assert.equal(coinbase.feeRate, null);

  const block = summarizeBlock(node.chain[1], outputs);
  assert.equal(block.transfers, 0);
  assert.equal(block.fees, 0);
  assert.equal(block.reward, subsidy(1));
  assert.equal(block.summaries[0].id, block.summaries[0].id.toLowerCase());
});

test('computeStats derives supply, mempool fees, and recent series from the chain', () => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(alice.address);

  const amount = parseAmount('10');
  const fee = parseAmount('0.001');
  node.addTransaction(makeTransfer(node, alice, bob, amount, fee));

  const stats = computeStats(node);
  assert.equal(stats.height, 101);
  assert.equal(stats.blocks, 102);
  assert.equal(stats.supply, 101 * INITIAL_SUBSIDY);
  assert.equal(stats.issuance.era, 0);
  assert.equal(stats.issuance.nextHalvingHeight, 210_000);
  assert.equal(stats.issuance.blocksUntilHalving, 210_000 - 101);
  assert.equal(stats.issuance.cap, MAX_MONEY);
  assert.equal(stats.totals.transactions, 102);
  assert.equal(stats.totals.transferTransactions, 0);
  assert.equal(stats.totals.fees, 0);
  assert.equal(stats.mempoolStats.count, 1);
  assert.equal(stats.mempoolStats.totalFees, fee);
  assert.ok(stats.mempoolStats.minFeeRate > 0);
  assert.equal(stats.mempoolStats.minFeeRate, stats.mempoolStats.maxFeeRate);
  assert.equal(stats.pending.length, 1);
  assert.equal(stats.pending[0].fee, fee);
  assert.equal(stats.profile.length, 102);
  assert.equal(stats.recent.length, 60);
  assert.equal(stats.recent.at(-1).height, 101);

  node.mine(alice.address);
  const updated = computeStats(node);
  assert.equal(updated.height, 102);
  assert.equal(updated.mempoolStats.count, 0);
  assert.equal(updated.totals.transferTransactions, 1);
  assert.equal(updated.totals.fees, fee);
  assert.equal(updated.profile.at(-1).transfers, 1);
  assert.equal(updated.profile.at(-1).fees, fee);
});

test('the incremental stats tracker matches computeStats across extensions and reorgs', () => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  const tracker = createStatsTracker();

  const first = tracker.update(node);
  assert.deepEqual(first, computeStats(node));
  assert.equal(first.height, 1);

  node.mine(alice.address);
  const second = tracker.update(node);
  assert.deepEqual(second, computeStats(node));
  assert.equal(second.height, 2);
  assert.equal(second.totals.transactions, 3);
  assert.equal(second.totals.transferTransactions, 0);

  // Replacing the active chain with a longer branch makes the tracker reset
  // and replay the new chain from genesis.
  const other = new RevoNode();
  other.mine(bob.address);
  other.mine(bob.address);
  other.mine(bob.address);
  assert.equal(node.syncChain(other.chain), true);
  const afterReorg = tracker.update(node);
  assert.deepEqual(afterReorg, computeStats(node));
  assert.equal(afterReorg.height, 3);
  assert.equal(afterReorg.profile.length, 4);
  assert.equal(afterReorg.supply, 3 * INITIAL_SUBSIDY);
  assert.equal(afterReorg.totals.transactions, 4);
  assert.equal(afterReorg.recent.at(-1).height, 3);
});

test('charts are server-rendered SVG with accessible labels and no scripts', () => {
  const node = new RevoNode();
  const alice = createWallet();
  for (let block = 0; block < 5; block += 1) node.mine(alice.address);
  const stats = computeStats(node);

  const activity = renderActivityChart(stats.recent);
  assert.match(activity, /^<svg class="chart" viewBox="0 0 760 250" role="img" aria-label="/);
  assert.match(activity, /bar-coinbase/);
  assert.match(activity, /Block #/);
  assert.doesNotMatch(activity, /<script/i);

  const curve = renderSupplyCurveChart(stats.height, stats.supply);
  assert.match(curve, /class="area"/);
  assert.match(curve, /class="curve"/);
  assert.match(curve, /class="now-dot"/);
  assert.match(curve, /Now: 250 RVC/);
  assert.doesNotMatch(curve, /<text[^>]*><\/text>/);

  const eras = renderEraChart(0);
  assert.match(eras, /era-bar current/);
  assert.match(eras, />12\.5%</);
  assert.match(eras, />6\.25%</);

  assert.match(renderActivityChart([]), /No blocks have been mined yet/);
});
