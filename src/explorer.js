// Read-only analytics and server-rendered SVG charts for the RevoCoin
// explorer.  Everything here is derived from the node's own chain, mempool,
// and consensus constants: no synthetic activity, prices, or volumes.
import {
  HALVING_INTERVAL, MAX_MONEY, blockHash, formatAmount, hashToDisplay,
  isCoinbase, nextBits, serializeBlock, serializeTransaction, subsidy,
  txId, txIdDisplay,
} from './core.js';

export const RECENT_BLOCKS = 60;

const outpointId = (id, index) => `${id}:${index}`;
const sumOutputs = (transaction) => transaction.outputs.reduce((total, output) => total + output.amount, 0);

// ---------------------------------------------------------------------------
// Formatting helpers shared by the explorer templates.
// ---------------------------------------------------------------------------

// Shortest exact RVC decimal (up to 8 places) for summary cards.
export function formatRvc(atoms) {
  return formatAmount(atoms).replace(/(\.\d*?)0+$/, '$1').replace(/\.$/, '');
}

// A ratio such as 0.00074 becomes "0.074%"; precision grows as values shrink.
export function formatShare(ratio) {
  if (!Number.isFinite(ratio)) return '—';
  const percent = ratio * 100;
  if (percent === 0) return '0%';
  if (percent < 0.01) return `${percent.toFixed(4)}%`;
  if (percent < 1) return `${percent.toFixed(3)}%`;
  if (percent < 10) return `${percent.toFixed(2)}%`;
  return `${percent.toFixed(1)}%`;
}

export function formatBytes(bytes) {
  if (!Number.isFinite(bytes)) return '—';
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(bytes < 10240 ? 1 : 0)} kB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatDuration(seconds) {
  if (seconds === null || !Number.isFinite(seconds)) return '—';
  if (seconds < 60) return `${seconds.toFixed(seconds < 10 ? 2 : 1)} s`;
  const whole = Math.round(seconds);
  const hours = Math.floor(whole / 3600);
  const minutes = Math.floor((whole % 3600) / 60);
  if (hours > 0) return `${hours}h ${minutes}m`;
  return `${minutes}m ${whole % 60}s`;
}

export function formatFeeRate(rate) {
  if (rate === null || !Number.isFinite(rate)) return '—';
  return `${rate.toLocaleString('en-US', { maximumFractionDigits: 2 })} atoms/B`;
}

// ---------------------------------------------------------------------------
// Issuance schedule.
// ---------------------------------------------------------------------------

// One entry per non-empty halving era.  `share` is the fraction of the
// 21,000,000 RVC cap issued during that era.
export function issuanceEras() {
  const eras = [];
  let cumulative = 0;
  for (let era = 0; era < 64; era += 1) {
    const perBlock = subsidy(era * HALVING_INTERVAL);
    if (perBlock === 0) break;
    const coins = perBlock * HALVING_INTERVAL;
    eras.push({
      era,
      startHeight: era * HALVING_INTERVAL,
      endHeight: (era + 1) * HALVING_INTERVAL - 1,
      subsidy: perBlock,
      coins,
      cumulativeBefore: cumulative,
      cumulativeAfter: cumulative + coins,
      share: coins / MAX_MONEY,
    });
    cumulative += coins;
  }
  return eras;
}

// ---------------------------------------------------------------------------
// Transaction and block summaries (used for pages, stats, and CSV exports).
// ---------------------------------------------------------------------------

export function buildOutputs(node) {
  const outputs = new Map();
  const add = (transaction) => {
    const id = txId(transaction);
    transaction.outputs.forEach((output, index) => outputs.set(outpointId(id, index), output));
  };
  for (const block of node.chain) for (const transaction of block.transactions) add(transaction);
  // Pending outputs let a chained unconfirmed spend resolve its fee too.
  for (const id of node.mempoolOrder) add(node.mempool.get(id));
  return outputs;
}

export function summarizeTransaction(transaction, outputs) {
  const coinbase = isCoinbase(transaction);
  const size = serializeTransaction(transaction).length;
  const outputTotal = sumOutputs(transaction);
  let inputTotal = 0;
  let complete = false;
  let fee = null;
  if (coinbase) {
    fee = null;
  } else {
    complete = true;
    for (const input of transaction.inputs) {
      const previous = outputs.get(outpointId(input.txId, input.outputIndex));
      if (!previous) {
        complete = false;
        break;
      }
      inputTotal += previous.amount;
    }
    if (complete) fee = Math.max(0, inputTotal - outputTotal);
  }
  return {
    coinbase,
    size,
    outputTotal,
    inputTotal: coinbase || !complete ? null : inputTotal,
    complete: !coinbase && complete,
    fee,
    feeRate: fee === null || size === 0 ? null : fee / size,
  };
}

export function summarizeBlock(block, outputs) {
  const summaries = block.transactions.map((transaction) => ({
    transaction,
    id: txIdDisplay(transaction),
    ...summarizeTransaction(transaction, outputs),
  }));
  const coinbase = summaries.find((summary) => summary.coinbase);
  return {
    summaries,
    fees: summaries.reduce((total, summary) => total + (summary.fee ?? 0), 0),
    transfers: summaries.filter((summary) => !summary.coinbase).length,
    reward: coinbase ? coinbase.outputTotal : 0,
    size: serializeBlock(block).length,
  };
}

// Incremental stats tracker.  It keeps the confirmed-output lookup and the
// running totals between calls, so an explorer that syncs one block at a time
// only processes each new block once.  If the chain is replaced or reorganized
// (the last processed block object no longer sits at the same height), the
// tracker resets and replays from genesis.
export function createStatsTracker() {
  const state = {
    outputs: new Map(),
    profile: [],
    processed: 0,
    lastBlock: null,
    transactions: 0,
    transferTransactions: 0,
    totalOutputs: 0,
    totalFees: 0,
    totalBytes: 0,
  };

  const reset = () => {
    state.outputs = new Map();
    state.profile = [];
    state.processed = 0;
    state.lastBlock = null;
    state.transactions = 0;
    state.transferTransactions = 0;
    state.totalOutputs = 0;
    state.totalFees = 0;
    state.totalBytes = 0;
  };

  const processBlock = (block) => {
    let blockFees = 0;
    let blockTransfers = 0;
    let coinbaseTotal = 0;
    for (const transaction of block.transactions) {
      const id = txId(transaction);
      const coinbase = isCoinbase(transaction);
      const outputTotal = sumOutputs(transaction);
      state.transactions += 1;
      state.totalOutputs += transaction.outputs.length;
      if (coinbase) {
        coinbaseTotal += outputTotal;
      } else {
        state.transferTransactions += 1;
        blockTransfers += 1;
        let inputTotal = 0;
        let complete = true;
        for (const input of transaction.inputs) {
          const previous = state.outputs.get(outpointId(input.txId, input.outputIndex));
          if (!previous) {
            complete = false;
            break;
          }
          inputTotal += previous.amount;
        }
        if (complete) {
          const fee = Math.max(0, inputTotal - outputTotal);
          blockFees += fee;
          state.totalFees += fee;
        }
      }
      transaction.outputs.forEach((output, index) => state.outputs.set(outpointId(id, index), output));
    }
    const size = serializeBlock(block).length;
    state.totalBytes += size;
    const hash = blockHash(block);
    state.profile.push({
      height: block.height,
      hash,
      hashDisplay: hashToDisplay(hash),
      timestamp: block.timestamp,
      transactions: block.transactions.length,
      transfers: blockTransfers,
      size,
      fees: blockFees,
      reward: coinbaseTotal,
    });
  };

  const update = (node) => {
    const chain = node.chain;
    const canExtend = state.processed > 0 &&
      state.lastBlock !== null &&
      chain[state.processed - 1] === state.lastBlock &&
      chain.length >= state.processed;
    if (!canExtend) reset();
    for (let index = state.processed; index < chain.length; index += 1) {
      processBlock(chain[index]);
      state.processed = index + 1;
      state.lastBlock = chain[index];
    }

    // Mempool transactions are in dependency order, so adding each one's
    // outputs as we go resolves chained unconfirmed spends too.  Their outputs
    // are only present in the lookup map while this pass runs.
    const pendingKeys = [];
    const pending = [];
    let mempoolBytes = 0;
    let mempoolFees = 0;
    try {
      for (const id of node.mempoolOrder) {
        const transaction = node.mempool.get(id);
        const size = serializeTransaction(transaction).length;
        const outputTotal = sumOutputs(transaction);
        let inputTotal = 0;
        let complete = true;
        for (const input of transaction.inputs) {
          const previous = state.outputs.get(outpointId(input.txId, input.outputIndex));
          if (!previous) {
            complete = false;
            break;
          }
          inputTotal += previous.amount;
        }
        const fee = complete ? Math.max(0, inputTotal - outputTotal) : null;
        const feeRate = fee === null ? null : fee / size;
        if (fee !== null) mempoolFees += fee;
        mempoolBytes += size;
        pending.push({
          txId: id,
          txIdDisplay: txIdDisplay(transaction),
          size,
          inputs: transaction.inputs.length,
          outputs: transaction.outputs.length,
          outputTotal,
          fee,
          feeRate,
        });
        transaction.outputs.forEach((output, index) => {
          const key = outpointId(id, index);
          pendingKeys.push(key);
          state.outputs.set(key, output);
        });
      }
    } finally {
      for (const key of pendingKeys) state.outputs.delete(key);
    }
    const feeRates = pending.map((entry) => entry.feeRate).filter((rate) => rate !== null);

    const tipHash = blockHash(node.tip);
    const supply = node.totalUnspent();
    const era = Math.floor(node.height / HALVING_INTERVAL);
    const nextHalvingHeight = (era + 1) * HALVING_INTERVAL;
    const eraStartHeight = era * HALVING_INTERVAL;
    const averageInterval = node.height >= 2
      ? (node.chain[node.height].timestamp - node.chain[1].timestamp) / (node.height - 1)
      : null;

    return {
      height: node.height,
      blocks: node.chain.length,
      tip: tipHash,
      tipDisplay: hashToDisplay(tipHash),
      genesis: blockHash(node.chain[0]),
      genesisDisplay: hashToDisplay(blockHash(node.chain[0])),
      supply,
      mempool: pending.length,
      utxos: node.utxos.size,
      nextBits: nextBits(node.chain),
      issuance: {
        era,
        eraStartHeight,
        eraEndHeight: nextHalvingHeight - 1,
        subsidy: subsidy(node.height),
        nextSubsidy: subsidy(node.height + 1),
        halvingInterval: HALVING_INTERVAL,
        nextHalvingHeight,
        blocksUntilHalving: nextHalvingHeight - node.height,
        eraProgress: (node.height - eraStartHeight) / HALVING_INTERVAL,
        cap: MAX_MONEY,
        percentIssued: MAX_MONEY > 0 ? supply / MAX_MONEY : 0,
      },
      totals: {
        transactions: state.transactions,
        transferTransactions: state.transferTransactions,
        outputs: state.totalOutputs,
        fees: state.totalFees,
        bytes: state.totalBytes,
        averageBlockIntervalSeconds: averageInterval,
      },
      mempoolStats: {
        count: pending.length,
        bytes: mempoolBytes,
        totalFees: mempoolFees,
        minFeeRate: feeRates.length ? Math.min(...feeRates) : null,
        maxFeeRate: feeRates.length ? Math.max(...feeRates) : null,
      },
      pending,
      profile: state.profile,
      recent: state.profile.slice(-RECENT_BLOCKS),
    };
  };

  return { update, reset };
}

// One pass over the chain produces the dashboard cards, the recent-block
// series, full per-block profile rows for CSV export, and mempool fee data.
export function computeStats(node) {
  return createStatsTracker().update(node);
}

// ---------------------------------------------------------------------------
// CSV export.
// ---------------------------------------------------------------------------

const csvCell = (value) => {
  const text = String(value ?? '');
  return /[",\r\n]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
};

export function toCsv(rows) {
  return `${rows.map((row) => row.map(csvCell).join(',')).join('\r\n')}\r\n`;
}

// ---------------------------------------------------------------------------
// Server-rendered SVG charts.  They use viewBox scaling, CSS classes defined
// in the page stylesheet, and no scripts.
// ---------------------------------------------------------------------------

const escapeXml = (value) => String(value).replace(/[&<>"']/g, (character) => ({
  '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
}[character]));

const formatCount = (value) => Number(value).toLocaleString('en-US');

function emptyChart(message) {
  return `<div class="empty">${escapeXml(message)}</div>`;
}

export function renderActivityChart(recent) {
  if (!recent.length) return emptyChart('No blocks have been mined yet.');
  const width = 760;
  const height = 250;
  const pad = { left: 42, right: 14, top: 18, bottom: 34 };
  const plotWidth = width - pad.left - pad.right;
  const plotHeight = height - pad.top - pad.bottom;
  const baseY = pad.top + plotHeight;
  const maxTx = Math.max(1, ...recent.map((block) => block.transactions));
  const axisMax = maxTx <= 4 ? maxTx : Math.ceil(maxTx / 4) * 4;
  const tickCount = axisMax <= 4 ? axisMax : 4;
  const y = (value) => baseY - (value / axisMax) * plotHeight;
  const step = plotWidth / recent.length;
  const barWidth = Math.max(1.5, Math.min(20, step * 0.7));

  let grid = '';
  for (let i = 0; i <= tickCount; i += 1) {
    const value = (axisMax * i) / tickCount;
    const yPos = y(value);
    grid += `<line class="${i === 0 ? 'axis-line' : 'grid-line'}" x1="${pad.left}" y1="${yPos.toFixed(1)}" x2="${width - pad.right}" y2="${yPos.toFixed(1)}"/>`;
    grid += `<text x="${pad.left - 8}" y="${(yPos + 4).toFixed(1)}" text-anchor="end">${escapeXml(formatCount(value))}</text>`;
  }

  const bars = recent.map((block, index) => {
    const coinbaseCount = block.transactions - block.transfers;
    const x = pad.left + index * step + (step - barWidth) / 2;
    const totalHeight = (block.transactions / axisMax) * plotHeight;
    const transferHeight = (block.transfers / axisMax) * plotHeight;
    const coinbaseHeight = totalHeight - transferHeight;
    const tooltip = `Block #${block.height} · ${formatCount(block.transactions)} tx (${formatCount(coinbaseCount)} coinbase, ${formatCount(block.transfers)} transfer) · ${formatBytes(block.size)}`;
    let rects = '';
    if (coinbaseHeight > 0) {
      rects += `<rect class="bar-coinbase" x="${x.toFixed(2)}" y="${(baseY - coinbaseHeight).toFixed(2)}" width="${barWidth.toFixed(2)}" height="${coinbaseHeight.toFixed(2)}" rx="1.5"/>`;
    }
    if (transferHeight > 0) {
      rects += `<rect class="bar-transfer" x="${x.toFixed(2)}" y="${(baseY - totalHeight).toFixed(2)}" width="${barWidth.toFixed(2)}" height="${transferHeight.toFixed(2)}" rx="1.5"/>`;
    }
    return `<g><title>${escapeXml(tooltip)}</title>${rects}</g>`;
  }).join('');

  const first = recent[0].height;
  const last = recent[recent.length - 1].height;
  const middle = recent[Math.floor((recent.length - 1) / 2)].height;
  const labelY = height - 10;
  const xLabels = recent.length === 1
    ? `<text x="${pad.left + plotWidth / 2}" y="${labelY}" text-anchor="middle">Block #${first}</text>`
    : `<text x="${pad.left}" y="${labelY}" text-anchor="start">#${first}</text>
       <text x="${pad.left + plotWidth / 2}" y="${labelY}" text-anchor="middle">#${middle}</text>
       <text x="${width - pad.right}" y="${labelY}" text-anchor="end">#${last}</text>`;

  const totalTransfers = recent.reduce((total, block) => total + block.transfers, 0);
  const label = `Transactions per block for blocks ${first} to ${last}: ${totalTransfers} transfer transactions across ${recent.length} blocks.`;
  return `<svg class="chart" viewBox="0 0 ${width} ${height}" role="img" aria-label="${escapeXml(label)}">${grid}${bars}${xLabels}</svg>`;
}

export function renderSupplyCurveChart(currentHeight, currentSupply) {
  const eras = issuanceEras();
  if (!eras.length) return emptyChart('No issuance schedule available.');
  const width = 760;
  const height = 250;
  const pad = { left: 50, right: 16, top: 22, bottom: 34 };
  const plotWidth = width - pad.left - pad.right;
  const plotHeight = height - pad.top - pad.bottom;
  const baseY = pad.top + plotHeight;
  const maxHeight = eras[eras.length - 1].endHeight + 1;
  const x = (blockHeight) => pad.left + (Math.min(Math.max(blockHeight, 0), maxHeight) / maxHeight) * plotWidth;
  const y = (atoms) => baseY - (Math.min(Math.max(atoms, 0), MAX_MONEY) / MAX_MONEY) * plotHeight;

  const points = [];
  for (const era of eras) {
    points.push([era.startHeight, era.cumulativeBefore]);
    points.push([era.endHeight + 1, era.cumulativeAfter]);
  }
  const line = points.map(([blockHeight, atoms], index) => `${index === 0 ? 'M' : 'L'}${x(blockHeight).toFixed(2)} ${y(atoms).toFixed(2)}`).join(' ');
  const area = `${line} L${x(maxHeight).toFixed(2)} ${baseY} L${x(0).toFixed(2)} ${baseY} Z`;

  let grid = '';
  for (let i = 0; i <= 3; i += 1) {
    const atoms = (MAX_MONEY * i) / 3;
    const yPos = y(atoms);
    grid += `<line class="${i === 0 ? 'axis-line' : 'grid-line'}" x1="${pad.left}" y1="${yPos.toFixed(1)}" x2="${width - pad.right}" y2="${yPos.toFixed(1)}"/>`;
    const label = i === 0 ? '0' : `${(atoms / 100_000_000 / 1_000_000).toFixed(0)}M`;
    grid += `<text x="${pad.left - 8}" y="${(yPos + 4).toFixed(1)}" text-anchor="end">${label}</text>`;
  }
  const xTicks = [0, 0.5, 1];
  for (const fraction of xTicks) {
    const blockHeight = maxHeight * fraction;
    const anchor = fraction === 0 ? 'start' : fraction === 1 ? 'end' : 'middle';
    const text = fraction === 0 ? '0' : `${(blockHeight / 1_000_000).toFixed(fraction === 1 ? 2 : 1)}M`;
    grid += `<text x="${x(blockHeight).toFixed(1)}" y="${height - 10}" text-anchor="${anchor}">${text}</text>`;
  }
  const nowX = x(currentHeight);
  const nowY = y(currentSupply);
  const labelOnRight = nowX < width - pad.right - 170;
  const labelX = labelOnRight ? Math.min(nowX + 10, width - pad.right - 4) : Math.max(nowX - 10, pad.left + 4);
  const labelAnchor = labelOnRight ? 'start' : 'end';
  const nowLabel = `Now: ${formatRvc(currentSupply)} RVC`;
  const marker = `<circle class="now-dot" cx="${nowX.toFixed(2)}" cy="${nowY.toFixed(2)}" r="4.5"><title>${escapeXml(`Block #${currentHeight}: ${formatRvc(currentSupply)} RVC issued (${formatShare(currentSupply / MAX_MONEY)} of cap)`)}</title></circle>
    <text class="now-label" x="${labelX.toFixed(2)}" y="${Math.max(nowY - 10, pad.top + 12).toFixed(2)}" text-anchor="${labelAnchor}">${escapeXml(nowLabel)}</text>`;

  const label = `Supply curve: cumulative RVC issued across block height 0 to ${formatCount(maxHeight)}, approaching the 21,000,000 RVC cap. Current supply ${formatRvc(currentSupply)} RVC at block ${currentHeight}.`;
  return `<svg class="chart" viewBox="0 0 ${width} ${height}" role="img" aria-label="${escapeXml(label)}">
    <defs><linearGradient id="supply-fill" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f7931a" stop-opacity="0.34"/><stop offset="1" stop-color="#f7931a" stop-opacity="0"/></linearGradient></defs>
    ${grid}<path class="area" d="${area}"/><path class="curve" d="${line}"/>${marker}
  </svg>`;
}

export function renderEraChart(currentEra) {
  const eras = issuanceEras().slice(0, 12);
  if (!eras.length) return emptyChart('No issuance schedule available.');
  const width = 760;
  const height = 250;
  const pad = { left: 48, right: 14, top: 30, bottom: 34 };
  const plotWidth = width - pad.left - pad.right;
  const plotHeight = height - pad.top - pad.bottom;
  const baseY = pad.top + plotHeight;
  const maxShare = eras[0].share;
  const y = (share) => baseY - (share / maxShare) * plotHeight;
  const step = plotWidth / eras.length;
  const barWidth = Math.min(46, step * 0.64);
  const formatPercentLabel = (share) => {
    const percent = share * 100;
    if (percent >= 10) return `${Number(percent.toFixed(1))}%`;
    return `${percent.toFixed(2)}%`;
  };

  let grid = '';
  for (const fraction of [0, 0.5, 1]) {
    const yPos = y(maxShare * fraction);
    grid += `<line class="${fraction === 0 ? 'axis-line' : 'grid-line'}" x1="${pad.left}" y1="${yPos.toFixed(1)}" x2="${width - pad.right}" y2="${yPos.toFixed(1)}"/>`;
    grid += `<text x="${pad.left - 8}" y="${(yPos + 4).toFixed(1)}" text-anchor="end">${Math.round(fraction * maxShare * 100)}%</text>`;
  }

  const bars = eras.map((era, index) => {
    const x = pad.left + index * step + (step - barWidth) / 2;
    const barHeight = (era.share / maxShare) * plotHeight;
    const current = era.era === currentEra;
    const tooltip = `Era ${era.era}: blocks ${formatCount(era.startHeight)}–${formatCount(era.endHeight)} · ${formatRvc(era.subsidy)} RVC per block · ${formatRvc(era.coins)} RVC (${formatShare(era.share)} of cap)${current ? ' · current era' : ''}`;
    return `<g><title>${escapeXml(tooltip)}</title>
      <rect class="era-bar${current ? ' current' : ''}" x="${x.toFixed(2)}" y="${(baseY - barHeight).toFixed(2)}" width="${barWidth.toFixed(2)}" height="${Math.max(barHeight, 1).toFixed(2)}" rx="2"/>
      <text class="era-label${current ? ' current' : ''}" x="${(x + barWidth / 2).toFixed(2)}" y="${(baseY - barHeight - 6).toFixed(2)}" text-anchor="middle">${escapeXml(formatPercentLabel(era.share))}</text>
      <text x="${(x + barWidth / 2).toFixed(2)}" y="${height - 10}" text-anchor="middle">${era.era}</text>
    </g>`;
  }).join('');

  const label = `Share of the 21,000,000 RVC supply cap mined in each halving era 0 to 11. Era 0 contributes 50%, era 1 25%, and each later era halves again.`;
  return `<svg class="chart" viewBox="0 0 ${width} ${height}" role="img" aria-label="${escapeXml(label)}">${grid}${bars}</svg>`;
}
