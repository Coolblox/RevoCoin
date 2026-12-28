import { COINBASE_MATURITY, formatAmount, outpointKey } from './core.js';

export const WALLET_COIN_STATES = Object.freeze(['spendable', 'pending-spent', 'immature']);

const STATE_ORDER = Object.freeze({ spendable: 0, 'pending-spent': 1, immature: 2 });
const STATE_WIDTH = 13;
const AMOUNT_WIDTH = 15;

const compareText = (left, right) => (left < right ? -1 : left > right ? 1 : 0);

// Confirmed coins sorted spendable first, then pending-spent, then immature;
// within a state the largest and newest coins come first.
export function compareWalletCoins(left, right) {
  return (STATE_ORDER[left.state] - STATE_ORDER[right.state]) ||
    (right.amount - left.amount) ||
    (right.height - left.height) ||
    ((left.addressIndex ?? 0) - (right.addressIndex ?? 0)) ||
    compareText(left.address, right.address) ||
    compareText(left.txId, right.txId) ||
    (left.outputIndex - right.outputIndex);
}

// Confirmed UTXOs owned by each target address, classified with the same rules
// as RevoNode.spendableUtxos: a coin spent by a mempool transaction is
// "pending-spent", an immature coinbase reward is "immature", and everything
// else is "spendable".  Mempool outputs are not confirmed UTXOs yet, so
// incoming pending payments are not included.  Targets are
// `{ address, index?, path? }`; HD targets add addressIndex and path.
export function inspectWalletCoins(node, targets) {
  const pendingSpent = node.pendingSpentOutpoints();
  const nextHeight = node.height + 1;
  const coins = [];
  const summary = { balance: 0, spendable: 0, pendingSpent: 0, immature: 0 };
  for (const target of targets) {
    for (const coin of node.getUtxos(target.address)) {
      const pending = pendingSpent.has(outpointKey(coin.txId, coin.outputIndex));
      const immature = coin.coinbase && nextHeight < coin.height + COINBASE_MATURITY;
      const state = pending ? 'pending-spent' : immature ? 'immature' : 'spendable';
      const entry = {
        txId: coin.txId,
        outputIndex: coin.outputIndex,
        amount: coin.amount,
        address: target.address,
      };
      if (target.index !== undefined) {
        entry.addressIndex = target.index;
        entry.path = target.path;
      }
      entry.height = coin.height;
      entry.confirmations = node.height - coin.height + 1;
      entry.coinbase = coin.coinbase;
      entry.pendingSpent = pending;
      entry.state = state;
      if (state === 'immature') entry.maturesAt = coin.height + COINBASE_MATURITY;
      coins.push(entry);
      summary.balance += coin.amount;
      if (state === 'spendable') summary.spendable += coin.amount;
      else if (state === 'pending-spent') summary.pendingSpent += coin.amount;
      else summary.immature += coin.amount;
    }
  }
  coins.sort(compareWalletCoins);
  return { height: node.height, summary, coins };
}

// Human-readable report for `wallet coins`.  `report.wallet` is
// `{ type: 'single-key', address }` or `{ type: 'hd', nextIndex, addresses }`.
export function formatWalletCoinReport(report, file = '') {
  const { wallet, height, summary, coins } = report;
  const counts = { spendable: 0, 'pending-spent': 0, immature: 0 };
  for (const coin of coins) counts[coin.state] += 1;
  const hd = wallet.type === 'hd';
  const lines = [];
  if (hd) {
    lines.push(`Wallet: ${file} (HD, next receive index ${wallet.nextIndex})`);
    lines.push(`Chain height: ${height}`);
    lines.push(`Addresses scanned: ${wallet.addresses} (receive indices 0..${wallet.addresses - 1})`);
  } else {
    lines.push(`Wallet: ${file} (single-key)`);
    lines.push(`Address: ${wallet.address}`);
    lines.push(`Chain height: ${height}`);
  }
  lines.push(`Coins: ${coins.length} (${counts.spendable} spendable, ${counts['pending-spent']} pending-spent, ${counts.immature} immature)`);
  if (coins.length > 0) {
    lines.push('');
    for (const coin of coins) {
      let line = `  ${coin.state.padEnd(STATE_WIDTH)}  ${formatAmount(coin.amount).padStart(AMOUNT_WIDTH)} RVC  `
        + `${(coin.coinbase ? 'coinbase' : 'regular').padEnd(8)}  mined #${coin.height}  `;
      if (hd) line += `index ${coin.addressIndex} ${coin.address}  `;
      line += `${coin.txId}:${coin.outputIndex}`;
      if (coin.state === 'pending-spent') line += '  (locked by a pending payment)';
      else if (coin.state === 'immature') line += `  (matures at #${coin.maturesAt})`;
      lines.push(line);
    }
  }
  lines.push('');
  lines.push('Summary:');
  for (const [label, amount] of [
    ['balance:', summary.balance],
    ['spendable:', summary.spendable],
    ['pending-spent:', summary.pendingSpent],
    ['immature:', summary.immature],
  ]) {
    lines.push(`  ${label.padEnd(14)} ${formatAmount(amount).padStart(AMOUNT_WIDTH)} RVC`);
  }
  return `${lines.join('\n')}\n`;
}
