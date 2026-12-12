import http from 'node:http';
import {
  blockHash,
  formatAmount,
  hashToDisplay,
  isAddress,
  isCoinbase,
  serializeBlock,
  serializeTransaction,
  txId,
  txIdDisplay,
} from './core.js';

// JSON hex encoding roughly doubles binary sizes; keep enough headroom for a
// maximum-size block while still bounding request memory.
const MAX_BODY_BYTES = 8_000_000;
const PEER_SYNC_INTERVAL_MS = 15_000;
const PEER_TIMEOUT_MS = 3_000;
const RATE_BUCKET_LIMIT = 10_000;

// The explorer renders no JavaScript and loads no third-party resources.  These
// headers are safe for every route and make a public deployment less useful as
// a phishing frame or content-sniffing target.
const SECURITY_HEADERS = {
  'content-security-policy': "default-src 'self'; base-uri 'none'; connect-src 'self'; " +
    "form-action 'self'; frame-ancestors 'none'; img-src 'self' data:; " +
    "script-src 'none'; style-src 'self' 'unsafe-inline'",
  'permissions-policy': 'camera=(), geolocation=(), microphone=()',
  'referrer-policy': 'no-referrer',
  'x-content-type-options': 'nosniff',
  'x-frame-options': 'DENY',
};

const json = (response, status, body, headers = {}) => {
  response.writeHead(status, {
    ...SECURITY_HEADERS,
    'content-type': 'application/json; charset=utf-8',
    ...headers,
  });
  response.end(JSON.stringify(body));
};

const sendHtml = (response, status, body) => {
  response.writeHead(status, {
    ...SECURITY_HEADERS,
    'content-type': 'text/html; charset=utf-8',
  });
  response.end(body);
};

const readJson = async (request) => {
  const chunks = [];
  let bytes = 0;
  for await (const chunk of request) {
    bytes += chunk.length;
    if (bytes > MAX_BODY_BYTES) throw new Error('request body is too large');
    chunks.push(chunk);
  }
  return JSON.parse(Buffer.concat(chunks).toString('utf8') || '{}');
};

// A small token bucket.  It bounds memory by evicting the oldest key when the
// table is full, so a spoofed proxy header cannot grow it without limit.
const createRateLimiter = (perMinute, burst = Math.max(1, Math.ceil(perMinute / 2))) => {
  if (!Number.isFinite(perMinute) || perMinute <= 0) return null;
  const buckets = new Map();
  const refillPerMs = perMinute / 60_000;

  return (key) => {
    const timestamp = Date.now();
    if (!buckets.has(key) && buckets.size >= RATE_BUCKET_LIMIT) {
      const oldest = buckets.keys().next().value;
      if (oldest !== undefined) buckets.delete(oldest);
    }
    let bucket = buckets.get(key);
    if (!bucket) {
      bucket = { tokens: burst, updated: timestamp };
      buckets.set(key, bucket);
    } else {
      bucket.tokens = Math.min(burst, bucket.tokens + (timestamp - bucket.updated) * refillPerMs);
      bucket.updated = timestamp;
    }
    if (bucket.tokens >= 1) {
      bucket.tokens -= 1;
      return { allowed: true, retryAfter: 0 };
    }
    return {
      allowed: false,
      retryAfter: Math.max(1, Math.ceil((1 - bucket.tokens) / refillPerMs / 1000)),
    };
  };
};

const normalizedIp = (value) => String(value ?? '').trim().replace(/^::ffff:/i, '');

// Proxy headers are trusted only when the operator explicitly enables
// --trust-proxy.  Cloudflare Tunnel supplies CF-Connecting-IP; conventional
// reverse proxies use the first X-Forwarded-For entry.
const clientIp = (request, trustProxy) => {
  if (trustProxy) {
    const cloudflare = request.headers['cf-connecting-ip'];
    if (typeof cloudflare === 'string' && cloudflare.trim()) return normalizedIp(cloudflare);
    const forwarded = request.headers['x-forwarded-for'];
    if (typeof forwarded === 'string' && forwarded.trim()) {
      return normalizedIp(forwarded.split(',')[0]);
    }
  }
  return normalizedIp(request.socket.remoteAddress) || 'unknown';
};

const tooManyRequests = (response, retryAfter, message) => json(
  response,
  429,
  { error: message, retryAfter },
  { 'retry-after': String(retryAfter) },
);

const escapeHtml = (value) => String(value).replace(/[&<>"']/g, (character) => ({
  '&': '&amp;',
  '<': '&lt;',
  '>': '&gt;',
  '"': '&quot;',
  "'": '&#39;',
}[character]));

const shortHash = (hash) => `${hash.slice(0, 12)}…${hash.slice(-8)}`;
const formatTimestamp = (seconds) => new Date(seconds * 1000).toISOString().replace('.000Z', 'Z');
const formatBits = (bits) => `0x${(bits >>> 0).toString(16).padStart(8, '0')}`;

const page = (title, content) => `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escapeHtml(title)} · RevoCoin Explorer</title>
<style>
  :root { color-scheme: dark; --bg:#0c0f14; --panel:#141a22; --line:#24303d; --text:#e8edf4; --muted:#94a3b8; --accent:#f7931a; --green:#4ade80; }
  * { box-sizing: border-box; }
  body { margin:0; background:var(--bg); color:var(--text); font:15px/1.55 system-ui,-apple-system,Segoe UI,Roboto,sans-serif; }
  a { color:var(--accent); text-decoration:none; }
  a:hover { text-decoration:underline; }
  .top { display:flex; align-items:center; justify-content:space-between; gap:16px; padding:16px 24px; border-bottom:1px solid var(--line); background:rgba(12,15,20,.94); position:sticky; top:0; backdrop-filter:blur(8px); }
  .brand { font-weight:800; font-size:22px; letter-spacing:-.02em; color:var(--text); }
  .brand span { color:var(--accent); }
  nav { display:flex; gap:18px; flex-wrap:wrap; font-weight:600; }
  main { max-width:1120px; margin:0 auto; padding:28px 24px 56px; }
  h1 { margin:.2em 0 .3em; font-size:34px; letter-spacing:-.03em; }
  h2 { margin:32px 0 12px; font-size:21px; letter-spacing:-.02em; }
  p { color:var(--muted); }
  .hero { padding:24px 0 6px; }
  .hero p { max-width:760px; font-size:17px; }
  .search { display:flex; gap:10px; margin:20px 0 4px; max-width:720px; }
  .search input { flex:1; padding:12px 14px; border-radius:8px; border:1px solid var(--line); background:var(--panel); color:var(--text); font:inherit; }
  .search button { padding:12px 18px; border:0; border-radius:8px; background:var(--accent); color:#111; font-weight:800; cursor:pointer; }
  .cards { display:grid; grid-template-columns:repeat(auto-fit,minmax(170px,1fr)); gap:12px; margin:22px 0; }
  .card { background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:14px 16px; }
  .card .label { color:var(--muted); font-size:12px; text-transform:uppercase; letter-spacing:.08em; }
  .card .value { font-size:21px; font-weight:750; margin-top:4px; font-variant-numeric:tabular-nums; }
  table { width:100%; border-collapse:collapse; background:var(--panel); border:1px solid var(--line); border-radius:10px; overflow:hidden; }
  th, td { text-align:left; padding:11px 14px; border-bottom:1px solid var(--line); vertical-align:top; }
  th { color:var(--muted); font-size:12px; text-transform:uppercase; letter-spacing:.07em; background:#10151c; }
  tr:last-child td { border-bottom:0; }
  .mono { font-family:ui-monospace,SFMono-Regular,Consolas,monospace; font-size:13px; word-break:break-all; }
  .muted { color:var(--muted); }
  .pill { display:inline-block; padding:2px 8px; border-radius:999px; font-size:12px; font-weight:700; background:#1d2836; color:var(--muted); }
  .pill.confirmed { background:#12321f; color:var(--green); }
  .kv { display:grid; grid-template-columns:190px 1fr; gap:8px 18px; background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:18px; }
  .kv dt { color:var(--muted); }
  .kv dd { margin:0; word-break:break-all; }
  pre { background:#0a0d12; border:1px solid var(--line); border-radius:10px; padding:14px; overflow:auto; font-size:12px; }
  details { margin-top:18px; }
  summary { cursor:pointer; color:var(--muted); }
  .empty { background:var(--panel); border:1px dashed var(--line); border-radius:10px; padding:18px; color:var(--muted); }
  footer { border-top:1px solid var(--line); color:var(--muted); text-align:center; padding:20px; font-size:13px; }
  @media (max-width:640px) { .top { align-items:flex-start; flex-direction:column; } h1 { font-size:28px; } .kv { grid-template-columns:1fr; } }
</style>
</head>
<body>
<header class="top">
  <a class="brand" href="/">Revo<span>Coin</span></a>
  <nav><a href="/">Explorer</a><a href="/chain">Chain JSON</a><a href="/status">Status JSON</a><a href="/api/peers">Peers</a></nav>
</header>
<main>${content}</main>
<footer>RevoCoin is an educational Bitcoin-style chain. It is not Bitcoin and has no monetary value.</footer>
</body>
</html>`;

const notFound = (response, message) => sendHtml(response, 404, page('Not found', `
  <h1>Not found</h1>
  <p>${escapeHtml(message)}</p>
  <p><a href="/">Back to the explorer</a></p>
`));

function renderDashboard(node) {
  const status = node.status();
  const latest = node.chain.slice(-15).reverse();
  const mempool = node.mempoolOrder.map((id) => node.mempool.get(id));
  const blockRows = latest.map((block) => {
    const hash = hashToDisplay(blockHash(block));
    return `<tr>
      <td><a href="/block/${block.height}">#${block.height}</a></td>
      <td class="mono"><a href="/block/${block.height}">${shortHash(hash)}</a></td>
      <td>${formatTimestamp(block.timestamp)}</td>
      <td>${block.transactions.length}</td>
    </tr>`;
  }).join('');
  const mempoolRows = mempool.map((transaction) => {
    const id = txIdDisplay(transaction);
    return `<tr>
      <td class="mono"><a href="/tx/${id}">${shortHash(id)}</a></td>
      <td>${transaction.inputs.length}</td>
      <td>${transaction.outputs.length}</td>
      <td>${formatAmount(transaction.outputs.reduce((total, output) => total + output.amount, 0))} RVC</td>
    </tr>`;
  }).join('');

  return page('Explorer', `
    <section class="hero">
      <h1>RevoCoin Explorer</h1>
      <p>A live view of a Bitcoin-whitepaper-style chain: hash-linked blocks, proof-of-work, UTXOs, and signed transactions. Search by block height, block hash, transaction id, or address.</p>
      <form class="search" action="/search" method="get">
        <input name="q" placeholder="Block height, hash, transaction id, or address" autocomplete="off" spellcheck="false">
        <button type="submit">Search</button>
      </form>
    </section>
    <section class="cards">
      <div class="card"><div class="label">Height</div><div class="value">${status.height}</div></div>
      <div class="card"><div class="label">Unspent</div><div class="value">${formatAmount(status.unspent)} RVC</div></div>
      <div class="card"><div class="label">Mempool</div><div class="value">${status.mempool}</div></div>
      <div class="card"><div class="label">UTXOs</div><div class="value">${status.utxos}</div></div>
      <div class="card"><div class="label">Next target</div><div class="value mono">${formatBits(status.nextBits)}</div></div>
    </section>
    <section>
      <h2>Latest blocks</h2>
      <table>
        <thead><tr><th>Height</th><th>Hash</th><th>Timestamp</th><th>Transactions</th></tr></thead>
        <tbody>${blockRows}</tbody>
      </table>
    </section>
    <section>
      <h2>Mempool</h2>
      ${mempool.length === 0
        ? '<div class="empty">No pending transactions.</div>'
        : `<table>
            <thead><tr><th>Transaction</th><th>Inputs</th><th>Outputs</th><th>Output total</th></tr></thead>
            <tbody>${mempoolRows}</tbody>
          </table>`}
    </section>
    <section>
      <h2>Chain parameters</h2>
      <dl class="kv">
        <dt>Genesis</dt><dd class="mono"><a href="/block/0">${hashToDisplay(status.genesis)}</a></dd>
        <dt>Best block</dt><dd class="mono"><a href="/block/${status.height}">${hashToDisplay(status.tip)}</a></dd>
        <dt>Supply cap</dt><dd>21,000,000 RVC</dd>
        <dt>Address version</dt><dd class="mono">0x52</dd>
        <dt>Hash function</dt><dd>SHA-256d with secp256k1 signatures</dd>
      </dl>
    </section>
  `);
}

function renderBlock(node, identifier) {
  const block = node.findBlock(identifier);
  if (!block) return null;
  const hash = hashToDisplay(blockHash(block));
  const rows = block.transactions.map((transaction, index) => {
    const id = txIdDisplay(transaction);
    const total = transaction.outputs.reduce((sum, output) => sum + output.amount, 0);
    return `<tr>
      <td>${index}</td>
      <td class="mono"><a href="/tx/${id}">${shortHash(id)}</a> ${isCoinbase(transaction) ? '<span class="pill">coinbase</span>' : ''}</td>
      <td>${transaction.inputs.length}</td>
      <td>${transaction.outputs.length}</td>
      <td>${formatAmount(total)} RVC</td>
    </tr>`;
  }).join('');
  const previous = block.height === 0
    ? '<span class="muted">none</span>'
    : `<a class="mono" href="/block/${block.height - 1}">#${block.height - 1}</a>`;
  const next = block.height < node.height
    ? `<a class="mono" href="/block/${block.height + 1}">#${block.height + 1}</a>`
    : '<span class="muted">tip</span>';
  return page(`Block ${block.height}`, `
    <h1>Block #${block.height}</h1>
    <dl class="kv">
      <dt>Hash</dt><dd class="mono">${hash}</dd>
      <dt>Previous</dt><dd>${previous}</dd>
      <dt>Next</dt><dd>${next}</dd>
      <dt>Timestamp</dt><dd>${formatTimestamp(block.timestamp)}</dd>
      <dt>Merkle root</dt><dd class="mono">${hashToDisplay(block.merkleRoot)}</dd>
      <dt>Target</dt><dd class="mono">${formatBits(block.bits)}</dd>
      <dt>Nonce</dt><dd class="mono">${block.nonce}</dd>
      <dt>Serialized size</dt><dd>${serializeBlock(block).length} bytes</dd>
      <dt>Transactions</dt><dd>${block.transactions.length}</dd>
    </dl>
    <h2>Transactions</h2>
    <table>
      <thead><tr><th>#</th><th>Transaction</th><th>Inputs</th><th>Outputs</th><th>Output total</th></tr></thead>
      <tbody>${rows}</tbody>
    </table>
  `);
}

function renderTransaction(node, identifier) {
  const found = node.findTransaction(identifier);
  if (!found) return null;
  const { transaction } = found;
  const id = txIdDisplay(transaction);
  const coinbase = isCoinbase(transaction);
  const previousOutputs = transaction.inputs.map((input) => node.outputFor(input.txId, input.outputIndex));
  const inputTotal = previousOutputs.reduce((total, output) => total + (output?.amount ?? 0), 0);
  const outputTotal = transaction.outputs.reduce((total, output) => total + output.amount, 0);
  const complete = previousOutputs.every((output) => output !== null);
  const inputRows = transaction.inputs.map((input, index) => {
    const previous = previousOutputs[index];
    const previousId = hashToDisplay(input.txId);
    return `<tr>
      <td>${index}</td>
      <td class="mono">${input.txId === '00'.repeat(32)
        ? '<span class="pill">coinbase</span>'
        : `<a href="/tx/${previousId}">${shortHash(previousId)}</a>`}</td>
      <td class="mono">${input.outputIndex}</td>
      <td>${previous ? `<a class="mono" href="/address/${previous.address}">${shortHash(previous.address)}</a><br>${formatAmount(previous.amount)} RVC` : '<span class="muted">unknown</span>'}</td>
      <td class="mono">${input.signature ? shortHash(input.signature) : '<span class="muted">unsigned</span>'}</td>
    </tr>`;
  }).join('');
  const outputRows = transaction.outputs.map((output, index) => `<tr>
    <td>${index}</td>
    <td class="mono"><a href="/address/${output.address}">${escapeHtml(output.address)}</a></td>
    <td>${formatAmount(output.amount)} RVC</td>
  </tr>`).join('');
  const status = found.confirmed
    ? `<span class="pill confirmed">confirmed</span> in block <a href="/block/${found.height}">#${found.height}</a>`
    : '<span class="pill">mempool</span> unconfirmed';
  return page(`Transaction ${shortHash(id)}`, `
    <h1>Transaction</h1>
    <p class="mono">${id}</p>
    <p>${status}${coinbase ? ' · coinbase' : ''}</p>
    <dl class="kv">
      <dt>Inputs</dt><dd>${transaction.inputs.length}</dd>
      <dt>Outputs</dt><dd>${transaction.outputs.length}</dd>
      <dt>Input total</dt><dd>${complete ? `${formatAmount(inputTotal)} RVC` : '<span class="muted">unknown</span>'}</dd>
      <dt>Output total</dt><dd>${formatAmount(outputTotal)} RVC</dd>
      <dt>Fee</dt><dd>${!coinbase && complete ? `${formatAmount(inputTotal - outputTotal)} RVC` : '<span class="muted">not applicable</span>'}</dd>
    </dl>
    <h2>Inputs</h2>
    <table>
      <thead><tr><th>#</th><th>Previous transaction</th><th>Index</th><th>Previous output</th><th>Signature</th></tr></thead>
      <tbody>${inputRows}</tbody>
    </table>
    <h2>Outputs</h2>
    <table>
      <thead><tr><th>#</th><th>Address</th><th>Amount</th></tr></thead>
      <tbody>${outputRows}</tbody>
    </table>
    <details><summary>Raw transaction hex</summary><pre>${escapeHtml(serializeTransaction(transaction).toString('hex'))}</pre></details>
  `);
}

function renderAddress(node, address) {
  if (!isAddress(address)) return null;
  const utxos = node.getUtxos(address);
  const history = node.addressHistory(address);
  const utxoRows = utxos.map((coin) => `<tr>
    <td class="mono"><a href="/tx/${hashToDisplay(coin.txId)}">${shortHash(hashToDisplay(coin.txId))}</a></td>
    <td>${coin.outputIndex}</td>
    <td>${formatAmount(coin.amount)} RVC</td>
    <td>${coin.coinbase ? '<span class="pill">coinbase</span>' : 'regular'}</td>
    <td>${coin.height}</td>
  </tr>`).join('');
  const historyRows = history.map((entry) => {
    const id = txIdDisplay(entry.transaction);
    return `<tr>
      <td class="mono"><a href="/tx/${id}">${shortHash(id)}</a></td>
      <td>${entry.block ? `<a href="/block/${entry.height}">#${entry.height}</a>` : '<span class="pill">mempool</span>'}</td>
      <td>${entry.received ? `${formatAmount(entry.received)} RVC` : '<span class="muted">—</span>'}</td>
      <td>${entry.spent ? `${formatAmount(entry.spent)} RVC` : '<span class="muted">—</span>'}</td>
    </tr>`;
  }).join('');
  return page(`Address ${shortHash(address)}`, `
    <h1>Address</h1>
    <p class="mono">${escapeHtml(address)}</p>
    <section class="cards">
      <div class="card"><div class="label">Balance</div><div class="value">${formatAmount(node.balance(address))} RVC</div></div>
      <div class="card"><div class="label">Spendable</div><div class="value">${formatAmount(node.spendableBalance(address))} RVC</div></div>
      <div class="card"><div class="label">UTXOs</div><div class="value">${utxos.length}</div></div>
    </section>
    <h2>Unspent outputs</h2>
    ${utxos.length === 0
      ? '<div class="empty">No unspent outputs.</div>'
      : `<table>
          <thead><tr><th>Transaction</th><th>Index</th><th>Amount</th><th>Type</th><th>Height</th></tr></thead>
          <tbody>${utxoRows}</tbody>
        </table>`}
    <h2>Activity</h2>
    ${history.length === 0
      ? '<div class="empty">No activity found.</div>'
      : `<table>
          <thead><tr><th>Transaction</th><th>Status</th><th>Received</th><th>Spent</th></tr></thead>
          <tbody>${historyRows}</tbody>
        </table>`}
    <p class="muted">Activity is derived by scanning the chain and mempool; there is no separate address index yet.</p>
  `);
}

// Minimal HTTP transport for local nodes and tests.  Consensus lives in
// RevoNode; this layer only accepts, validates, serves, and gossips data.
export function startServer(node, {
  port = 28444,
  host = '127.0.0.1',
  peers = [],
  readOnly = false,
  publicMode = false,
  trustProxy = false,
  // Rate limits are per client IP and per minute.  Zero disables a limiter.
  requestRateLimit = 240,
  blockRateLimit = 30,
  onChange = () => {},
} = {}) {
  if (readOnly && publicMode) throw new Error('read-only and public relay modes are mutually exclusive');
  const peerList = [...new Set(peers.map((peer) => peer.replace(/\/+$/, '')))];
  const mode = readOnly ? 'read-only' : publicMode ? 'public' : 'writable';
  const requestLimiter = publicMode ? createRateLimiter(requestRateLimit) : null;
  const blockLimiter = publicMode ? createRateLimiter(blockRateLimit) : null;
  const broadcast = async (path, body) => Promise.allSettled(
    peerList.map((peer) => fetch(`${peer}${path}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify(body),
      signal: AbortSignal.timeout(PEER_TIMEOUT_MS),
    })),
  );

  // A deliberately small peer protocol: pull the peer's full chain and import
  // it when it has more cumulative proof-of-work.  This is enough to converge
  // two local nodes and to exercise the same fork-choice rule Bitcoin uses.
  const syncPeers = async () => {
    let changed = false;
    for (const peer of peerList) {
      try {
        const response = await fetch(`${peer}/chain`, { signal: AbortSignal.timeout(PEER_TIMEOUT_MS) });
        if (!response.ok) continue;
        const state = await response.json();
        if (Array.isArray(state.chain) && node.syncChain(state.chain)) changed = true;
        for (const transaction of state.mempool ?? []) {
          try {
            node.addTransaction(transaction);
            changed = true;
          } catch {
            // Already known or no longer valid against this branch.
          }
        }
      } catch {
        // A peer being offline is normal; try again on the next interval.
      }
    }
    if (changed) onChange();
  };

  const server = http.createServer(async (request, response) => {
    try {
      const url = new URL(request.url, `http://${request.headers.host ?? '127.0.0.1'}`);
      const path = url.pathname;

      if (publicMode) {
        const client = clientIp(request, trustProxy);
        const requestLimit = requestLimiter?.(client);
        if (requestLimit && !requestLimit.allowed) {
          return tooManyRequests(response, requestLimit.retryAfter, 'request rate limit exceeded');
        }
        if (request.method === 'POST') {
          const limit = blockLimiter?.(client);
          if (limit && !limit.allowed) {
            return tooManyRequests(response, limit.retryAfter, 'block submission rate limit exceeded');
          }
        }
      }

      if (request.method === 'GET' && (path === '/' || path === '/explorer')) {
        return sendHtml(response, 200, renderDashboard(node));
      }
      if (request.method === 'GET' && path === '/search') {
        const query = (url.searchParams.get('q') ?? '').trim();
        let location = null;
        if (/^\d+$/.test(query)) {
          location = `/block/${query}`;
        } else if (isAddress(query)) {
          location = `/address/${encodeURIComponent(query)}`;
        } else if (/^[0-9a-fA-F]{64}$/.test(query)) {
          const block = node.findBlock(query);
          if (block) location = `/block/${block.height}`;
          else {
            const transaction = node.findTransaction(query);
            if (transaction) location = `/tx/${txIdDisplay(transaction.transaction)}`;
          }
        }
        if (location) {
          response.writeHead(302, { ...SECURITY_HEADERS, location });
          return response.end();
        }
        return notFound(response, `No block, transaction, or address matches “${query}”.`);
      }
      if (request.method === 'GET' && path.startsWith('/block/')) {
        const body = renderBlock(node, decodeURIComponent(path.slice(7)));
        return body ? sendHtml(response, 200, body) : notFound(response, 'That block does not exist.');
      }
      if (request.method === 'GET' && path.startsWith('/tx/')) {
        const body = renderTransaction(node, decodeURIComponent(path.slice(4)));
        return body ? sendHtml(response, 200, body) : notFound(response, 'That transaction does not exist.');
      }
      if (request.method === 'GET' && path.startsWith('/address/')) {
        const body = renderAddress(node, decodeURIComponent(path.slice(9)));
        return body ? sendHtml(response, 200, body) : notFound(response, 'That address is not a valid RevoCoin address.');
      }

      if (request.method === 'GET' && path === '/health') {
        return json(response, 200, {
          ok: true,
          height: node.height,
          tip: hashToDisplay(blockHash(node.tip)),
          mode,
          public: publicMode,
          readOnly,
        });
      }
      if (request.method === 'GET' && path === '/status') {
        const status = node.status();
        return json(response, 200, {
          ...status,
          tipDisplay: hashToDisplay(status.tip),
          genesisDisplay: hashToDisplay(status.genesis),
          mode,
          public: publicMode,
          readOnly,
        });
      }
      if (request.method === 'GET' && path === '/chain') return json(response, 200, node.toJSON());
      if (request.method === 'GET' && path === '/mempool') {
        return json(response, 200, node.mempoolOrder.map((id) => node.mempool.get(id)));
      }
      if (request.method === 'GET' && path === '/balance') {
        const address = url.searchParams.get('address') ?? '';
        return json(response, 200, { balance: node.balance(address) });
      }
      if (request.method === 'GET' && path.startsWith('/balance/')) {
        return json(response, 200, { balance: node.balance(decodeURIComponent(path.slice(9))) });
      }
      if (request.method === 'GET' && path.startsWith('/utxos/')) {
        return json(response, 200, node.getUtxos(decodeURIComponent(path.slice(7))));
      }
      if (request.method === 'GET' && path.startsWith('/api/block/')) {
        const block = node.findBlock(decodeURIComponent(path.slice(11)));
        if (!block) return json(response, 404, { error: 'block not found' });
        const hash = blockHash(block);
        return json(response, 200, {
          height: block.height,
          hash,
          hashDisplay: hashToDisplay(hash),
          size: serializeBlock(block).length,
          block,
        });
      }
      if (request.method === 'GET' && path.startsWith('/api/tx/')) {
        const found = node.findTransaction(decodeURIComponent(path.slice(8)));
        if (!found) return json(response, 404, { error: 'transaction not found' });
        const id = txIdDisplay(found.transaction);
        return json(response, 200, {
          txId: txId(found.transaction),
          txIdDisplay: id,
          confirmed: found.confirmed,
          height: found.height,
          blockHash: found.block ? blockHash(found.block) : null,
          blockHashDisplay: found.block ? hashToDisplay(blockHash(found.block)) : null,
          transaction: found.transaction,
        });
      }
      if (request.method === 'GET' && path.startsWith('/api/address/')) {
        const address = decodeURIComponent(path.slice(13));
        if (!isAddress(address)) return json(response, 400, { error: 'invalid address' });
        return json(response, 200, {
          address,
          balance: node.balance(address),
          spendable: node.spendableBalance(address),
          utxos: node.getUtxos(address),
          history: node.addressHistory(address).map((entry) => ({
            txId: txIdDisplay(entry.transaction),
            height: entry.height,
            confirmed: entry.block !== null,
            received: entry.received,
            spent: entry.spent,
          })),
        });
      }
      if (request.method === 'GET' && path === '/api/peers') return json(response, 200, { peers: peerList });

      if (request.method === 'POST') {
        if (readOnly) return json(response, 403, { error: 'this explorer is read-only' });
        if (publicMode && path !== '/blocks') {
          if (path === '/mine') {
            return json(response, 403, {
              error: 'mining is local-only on a public relay; run the miner with --node <relay>',
            });
          }
          if (path === '/transactions') {
            return json(response, 403, {
              error: 'transaction submission is disabled on this public block relay',
            });
          }
          return json(response, 403, {
            error: 'this public node accepts only block submissions at POST /blocks',
          });
        }
      }
      if (request.method === 'POST' && path === '/transactions') {
        const transaction = await readJson(request);
        const id = node.addTransaction(transaction);
        onChange();
        await broadcast('/transactions', transaction);
        return json(response, 201, { txId: id, txIdDisplay: txIdDisplay(transaction) });
      }
      if (request.method === 'POST' && path === '/blocks') {
        const block = await readJson(request);
        const hash = blockHash(block);
        // A miner may retry after a timeout even though the relay already
        // accepted the block.  Treat an exact duplicate as success instead of
        // replaying validation and returning an error.
        if (node.findBlock(hash)) {
          return json(response, 200, {
            hash,
            hashDisplay: hashToDisplay(hash),
            known: true,
          });
        }
        node.addBlock(block);
        onChange();
        await broadcast('/blocks', block);
        return json(response, 201, { hash, hashDisplay: hashToDisplay(hash) });
      }
      if (request.method === 'POST' && path === '/mine') {
        const { address } = await readJson(request);
        const block = node.mine(address);
        onChange();
        await broadcast('/blocks', block);
        return json(response, 201, {
          hash: blockHash(block),
          hashDisplay: hashToDisplay(blockHash(block)),
          block,
        });
      }
      return json(response, 404, { error: 'not found' });
    } catch (error) {
      return json(response, 400, { error: error.message });
    }
  });

  // Bound slow or stalled clients even when the process is behind a proxy.
  server.headersTimeout = 10_000;
  server.requestTimeout = 20_000;
  server.keepAliveTimeout = 5_000;
  server.maxHeadersCount = 100;

  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, host, () => {
      const timer = setInterval(() => { void syncPeers(); }, PEER_SYNC_INTERVAL_MS);
      timer.unref();
      server.on('close', () => clearInterval(timer));
      server.syncPeers = syncPeers;
      void syncPeers();
      resolve(server);
    });
  });
}
