import fs from 'node:fs';
import path from 'node:path';

import { isAddress } from './core.js';
import { RevoNode } from './node.js';

const DEFAULT_TIMEOUT_MS = 30_000;
const STALE_ATTEMPTS = 3;

const sleep = (milliseconds, signal) => new Promise((resolve, reject) => {
  if (milliseconds <= 0) return resolve();
  const timer = setTimeout(resolve, milliseconds);
  if (!signal) return;
  if (signal.aborted) {
    clearTimeout(timer);
    reject(signal.reason ?? new Error('aborted'));
    return;
  }
  signal.addEventListener('abort', () => {
    clearTimeout(timer);
    reject(signal.reason ?? new Error('aborted'));
  }, { once: true });
});

const timeoutSignal = (milliseconds, signal) => (signal
  ? AbortSignal.any([signal, AbortSignal.timeout(milliseconds)])
  : AbortSignal.timeout(milliseconds));

export function normalizeNodeUrl(value) {
  let url;
  try {
    url = new URL(String(value));
  } catch {
    throw new Error('--node must be an http:// or https:// URL');
  }
  if (url.protocol !== 'http:' && url.protocol !== 'https:') {
    throw new Error('--node must be an http:// or https:// URL');
  }
  url.search = '';
  url.hash = '';
  return url.href.replace(/\/+$/, '');
}

const parseBody = async (response) => {
  const text = await response.text();
  if (!text) return null;
  try {
    return JSON.parse(text);
  } catch {
    return null;
  }
};

const loadLocalNode = (file) => {
  if (!file || !fs.existsSync(file)) return null;
  try {
    return new RevoNode(JSON.parse(fs.readFileSync(file, 'utf8')));
  } catch (error) {
    throw new Error(`cannot read local chain ${file}: ${error.message}`);
  }
};

const saveLocalNode = (file, node) => {
  if (!file) return;
  fs.mkdirSync(path.dirname(path.resolve(file)), { recursive: true });
  fs.writeFileSync(file, JSON.stringify(node.toJSON(), null, 2));
};

async function fetchChain(base, signal) {  const response = await fetch(`${base}/chain`, {
    headers: { accept: 'application/json' },
    signal: timeoutSignal(DEFAULT_TIMEOUT_MS, signal),
  });
  const body = await parseBody(response);
  if (!response.ok) {
    throw new Error(`cannot fetch ${base}/chain: ${body?.error ?? `HTTP ${response.status}`}`);
  }
  if (!body || !Array.isArray(body.chain)) throw new Error(`${base}/chain did not return a blockchain`);
  return body;
}

async function submitBlock(base, block, signal) {
  const response = await fetch(`${base}/blocks`, {
    method: 'POST',
    headers: {
      accept: 'application/json',
      'content-type': 'application/json',
      'user-agent': 'revocoin-miner',
    },
    body: JSON.stringify(block),
    signal: timeoutSignal(DEFAULT_TIMEOUT_MS, signal),
  });
  return { response, body: await parseBody(response) };
}

async function mineOne(base, address, signal, dataFile, onProgress, blockOrdinal, blockCount) {
  const pending = [];
  const stored = loadLocalNode(dataFile);
  if (stored) {
    for (const id of stored.mempoolOrder) pending.push(stored.mempool.get(id));
  }

  let lastError = null;
  for (let attempt = 1; attempt <= STALE_ATTEMPTS; attempt += 1) {
    const state = await fetchChain(base, signal);
    let local;
    try {
      local = new RevoNode({ chain: state.chain });
    } catch (error) {
      throw new Error(`node returned an invalid chain: ${error.message}`);
    }
    // Build on the relay's tip, but carry local pending payments into the
    // candidate block.  This is what lets a local wallet transact while still
    // submitting only a finished block to a public relay.
    for (const transaction of [...(Array.isArray(state.mempool) ? state.mempool : []), ...pending]) {
      try {
        local.addTransaction(transaction);
      } catch {
        // Already known, confirmed, or no longer valid against this branch.
      }
    }

    const height = local.height + 1;
    const context = { block: blockOrdinal, blocks: blockCount, height, attempt };
    if (onProgress) onProgress(0, context);
    const block = local.mine(address, {
      onProgress: onProgress ? (tries) => onProgress(tries, context) : undefined,
    });
    const { response, body } = await submitBlock(base, block, signal);
    if (response.ok) {
      saveLocalNode(dataFile, local);
      return block;
    }

    if (response.status === 403) {
      throw new Error(body?.error ?? 'node does not accept block submissions');
    }
    if (response.status === 429) {
      const retryAfter = Number(body?.retryAfter ?? response.headers.get('retry-after') ?? 5);
      lastError = body?.error ?? 'rate limited';
      if (attempt === STALE_ATTEMPTS) break;
      await sleep(Math.max(1, Number.isFinite(retryAfter) ? retryAfter : 5) * 1000, signal);
      continue;
    }
    if (response.status === 400 || response.status === 409) {
      // The tip usually moved while this miner was working.  Pull the new
      // chain and build a fresh block instead of retrying stale proof-of-work.
      lastError = body?.error ?? `HTTP ${response.status}`;
      if (attempt < STALE_ATTEMPTS) {
        await sleep(250 * attempt, signal);
        continue;
      }
      break;
    }
    throw new Error(`node rejected block: ${body?.error ?? `HTTP ${response.status}`}`);
  }
  throw new Error(`could not submit a block after ${STALE_ATTEMPTS} attempts: ${lastError}`);
}

// Fetches a node's chain, mines locally, and submits only the finished block.
// The private key never leaves this process; the relay never receives a wallet
// or an address to mine for.
export async function mineRemote({
  node,
  address,
  blocks = 1,
  interval = 0,
  dataFile,
  onMined = () => {},
  onProgress = null,
  signal,
} = {}) {
  if (!isAddress(address)) throw new Error('--address is required and must be a RevoCoin address');
  if (!Number.isInteger(blocks) || blocks < 0 || blocks > 1_000_000) throw new Error('--blocks is out of range');
  if (!Number.isFinite(interval) || interval < 0) throw new Error('--interval must be zero or a positive number of seconds');
  if (onProgress !== null && onProgress !== undefined && typeof onProgress !== 'function') {
    throw new TypeError('onProgress must be a function');
  }
  const base = normalizeNodeUrl(node);
  const mined = [];
  for (let index = 0; blocks === 0 || index < blocks; index += 1) {
    const block = await mineOne(base, address, signal, dataFile, onProgress, index + 1, blocks);
    mined.push(block);
    onMined(block, { node: base });
    if (blocks !== 0 && index + 1 >= blocks) break;
    if (interval > 0) await sleep(interval * 1000, signal);
  }
  return mined;
}
