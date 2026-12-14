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

// Public project links.  The explorer is usually served from a tunnel with a
// changing hostname, so the footer points at the stable project pages instead.
const PROJECT_URL = 'https://github.com/Coolblox/RevoCoin';
const WEBSITE_URL = 'https://coolblox.github.io/RevoCoin/';

const MODE_TITLES = {
  public: 'Public relay',
  'read-only': 'Read-only',
  writable: 'Local node',
};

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
const formatInteger = (value) => Number(value).toLocaleString('en-US');

const page = (title, content, context = {}) => {
  const mode = context.mode ?? 'writable';
  const modeTitle = MODE_TITLES[mode] ?? 'Node';
  const documentTitle = title === 'Explorer' ? 'RevoCoin Explorer' : `${title} · RevoCoin Explorer`;
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="description" content="RevoCoin ${escapeHtml(title)}: an independent proof-of-work currency explorer.">
<meta name="theme-color" content="#0b0e13">
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Ccircle cx='32' cy='32' r='30' fill='%23f7931a'/%3E%3Ctext x='32' y='45' font-family='Arial' font-size='38' font-weight='700' text-anchor='middle' fill='%230b0e13'%3ER%3C/text%3E%3C/svg%3E">
<title>${escapeHtml(documentTitle)}</title>
<style>
  :root {
    color-scheme: dark;
    --bg:#0b0e13; --panel:#121821; --panel-2:#0f141c; --line:#26313f; --line-soft:#1b2430;
    --text:#e9eef5; --muted:#93a1b5; --accent:#f7931a; --accent-soft:#3a2a13;
    --green:#4ade80; --green-soft:#12321f; --blue:#60a5fa; --blue-soft:#16283f;
    --red:#f87171; --red-soft:#3a1d1d;
  }
  * { box-sizing:border-box; }
  html { scroll-behavior:smooth; }
  body { margin:0; background:radial-gradient(900px 500px at 50% -10%, rgba(247,147,26,.09), transparent 65%), var(--bg); color:var(--text); font:15px/1.6 ui-sans-serif,system-ui,-apple-system,"Segoe UI",Roboto,sans-serif; -webkit-font-smoothing:antialiased; }
  a { color:var(--accent); text-decoration:none; }
  a:hover { text-decoration:underline; }
  code { font-family:ui-monospace,SFMono-Regular,Consolas,"Liberation Mono",monospace; font-size:.92em; }
  .skip { position:absolute; left:-9999px; }
  .skip:focus { left:16px; top:12px; z-index:10; padding:8px 12px; background:var(--accent); color:#171006; border-radius:6px; }
  .top { display:flex; align-items:center; justify-content:space-between; gap:18px; padding:14px 24px; border-bottom:1px solid var(--line-soft); background:rgba(11,14,19,.88); position:sticky; top:0; z-index:5; backdrop-filter:blur(10px); }
  .brand { display:inline-flex; align-items:center; gap:10px; font-weight:850; font-size:21px; letter-spacing:-.03em; color:var(--text); white-space:nowrap; }
  .brand:hover { text-decoration:none; }
  .brand .mark { display:grid; place-items:center; width:30px; height:30px; border-radius:50%; background:linear-gradient(145deg,#ffb347,var(--accent)); color:#171006; font-size:17px; font-weight:900; box-shadow:0 0 0 1px rgba(247,147,26,.35),0 8px 24px rgba(247,147,26,.2); }
  .brand .accent { color:var(--accent); }
  nav { display:flex; align-items:center; gap:18px; flex-wrap:wrap; font-weight:600; font-size:14px; }
  nav a { color:var(--muted); }
  nav a:hover { color:var(--text); text-decoration:none; }
  .mode { display:inline-flex; align-items:center; gap:7px; padding:5px 10px; border-radius:999px; font-size:11px; font-weight:800; letter-spacing:.06em; text-transform:uppercase; border:1px solid var(--line); color:var(--muted); background:var(--panel-2); }
  .mode-dot { width:7px; height:7px; border-radius:50%; background:var(--muted); box-shadow:0 0 8px currentColor; }
  .mode.public { color:#ffc477; background:var(--accent-soft); border-color:#5a3a12; }
  .mode.public .mode-dot { background:var(--accent); }
  .mode.read-only { color:#9cc7ff; background:var(--blue-soft); border-color:#28456d; }
  .mode.read-only .mode-dot { background:var(--blue); }
  .mode.writable { color:#fca5a5; background:var(--red-soft); border-color:#5a2a2a; }
  .mode.writable .mode-dot { background:var(--red); }
  main { max-width:1120px; margin:0 auto; padding:30px 24px 64px; }
  h1 { margin:.15em 0 .3em; font-size:clamp(30px,4.4vw,44px); line-height:1.08; letter-spacing:-.035em; }
  h2 { margin:36px 0 12px; font-size:20px; letter-spacing:-.02em; }
  h3 { margin:0 0 6px; font-size:16px; }
  p { color:var(--muted); }
  .hero { padding:18px 0 4px; }
  .hero p { max-width:800px; font-size:16.5px; }
  .eyebrow { color:var(--accent); font-size:11px; font-weight:800; letter-spacing:.14em; text-transform:uppercase; }
  .banner { display:flex; gap:12px; align-items:flex-start; margin:20px 0 4px; padding:13px 15px; border:1px solid var(--line); border-radius:10px; background:var(--panel); }
  .banner .mode-dot { margin-top:7px; flex:none; }
  .banner strong { color:var(--text); }
  .banner span { color:var(--muted); }
  .banner.public { border-color:#4a3418; background:linear-gradient(135deg,rgba(247,147,26,.08),var(--panel)); }
  .banner.read-only { border-color:#283f5f; background:linear-gradient(135deg,rgba(96,165,250,.07),var(--panel)); }
  .banner.writable { border-color:#4a2a2a; background:linear-gradient(135deg,rgba(248,113,113,.08),var(--panel)); }
  .search { display:flex; gap:6px; margin:20px 0 4px; max-width:760px; padding:5px; border:1px solid var(--line); border-radius:11px; background:var(--panel); }
  .search input { flex:1; min-width:0; padding:10px 12px; border:0; border-radius:7px; background:transparent; color:var(--text); font:inherit; outline:none; }
  .search input:focus { box-shadow:0 0 0 2px rgba(247,147,26,.35); }
  .search button { padding:10px 18px; border:0; border-radius:7px; background:var(--accent); color:#171006; font:inherit; font-weight:800; cursor:pointer; }
  .search button:hover { background:#ffa733; }
  .cards { display:grid; grid-template-columns:repeat(auto-fit,minmax(165px,1fr)); gap:12px; margin:22px 0; }
  .card { position:relative; overflow:hidden; background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:14px 16px; }
  .card::before { content:""; position:absolute; inset:0 0 auto; height:2px; background:linear-gradient(90deg,rgba(247,147,26,.65),transparent 70%); }
  .card .label { color:var(--muted); font-size:11px; text-transform:uppercase; letter-spacing:.09em; font-weight:700; }
  .card .value { font-size:21px; font-weight:750; margin-top:4px; font-variant-numeric:tabular-nums; overflow-wrap:anywhere; }
  .table-wrap { overflow-x:auto; border:1px solid var(--line); border-radius:10px; background:var(--panel); }
  table { width:100%; border-collapse:collapse; }
  th, td { text-align:left; padding:11px 14px; border-bottom:1px solid var(--line-soft); vertical-align:top; }
  th { color:var(--muted); font-size:11px; text-transform:uppercase; letter-spacing:.08em; background:var(--panel-2); white-space:nowrap; }
  tbody tr:hover { background:#161d27; }
  tr:last-child td { border-bottom:0; }
  .mono { font-family:ui-monospace,SFMono-Regular,Consolas,"Liberation Mono",monospace; font-size:12.5px; word-break:break-all; }
  .muted { color:var(--muted); }
  .pill { display:inline-block; padding:2px 8px; border-radius:999px; font-size:11px; font-weight:800; letter-spacing:.03em; background:#1d2836; color:var(--muted); }
  .pill.confirmed { background:var(--green-soft); color:var(--green); }
  .pill.coinbase { background:var(--accent-soft); color:#ffc477; }
  .pill.public { background:var(--accent-soft); color:#ffc477; }
  .kv { display:grid; grid-template-columns:210px 1fr; gap:9px 20px; background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:18px; }
  .kv dt { color:var(--muted); }
  .kv dd { margin:0; word-break:break-all; }
  pre { background:#080b10; border:1px solid var(--line); border-radius:9px; padding:14px; overflow:auto; font-size:12.5px; line-height:1.55; }
  pre code { font-size:inherit; }
  .callout { margin:28px 0; padding:18px 20px; border:1px solid var(--line); border-radius:11px; background:linear-gradient(135deg,#151c26,var(--panel-2)); }
  .callout.warn { border-color:#4a2a2a; background:linear-gradient(135deg,rgba(248,113,113,.07),var(--panel-2)); }
  .callout h2 { margin:2px 0 6px; }
  .callout p { margin:8px 0; }
  .callout pre { margin:12px 0 8px; }
  .callout-head { display:flex; align-items:flex-start; justify-content:space-between; gap:12px; }
  .empty { background:var(--panel); border:1px dashed var(--line); border-radius:10px; padding:18px; color:var(--muted); }
  details { margin-top:18px; }
  summary { cursor:pointer; color:var(--muted); }
  footer { border-top:1px solid var(--line-soft); color:var(--muted); padding:24px; text-align:center; font-size:13px; }
  footer p { margin:4px 0; }
  .footer-links { display:flex; justify-content:center; gap:16px; flex-wrap:wrap; margin-top:8px !important; }
  .footer-links a { color:var(--muted); }
  .footer-links a:hover { color:var(--accent); }
  @media (max-width:700px) {
    .top { align-items:flex-start; flex-direction:column; padding:14px 18px; }
    nav { gap:12px; }
    main { padding:24px 18px 48px; }
    .kv { grid-template-columns:1fr; }
    .search { flex-direction:column; }
    .search button { width:100%; }
    .callout-head { flex-direction:column; }
  }
  @media (prefers-reduced-motion:reduce) { html { scroll-behavior:auto; } }
</style>
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<header class="top">
  <a class="brand" href="/"><span class="mark" aria-hidden="true">R</span>Revo<span class="accent">Coin</span></a>
  <nav aria-label="Explorer">
    <a href="/">Explorer</a>
    <a href="/chain">Chain JSON</a>
    <a href="/status">Status JSON</a>
    <a href="/api/peers">Peers</a>
    <a href="${PROJECT_URL}" rel="noreferrer">GitHub</a>
    <span class="mode ${mode}" title="This explorer is running in ${escapeHtml(modeTitle.toLowerCase())} mode."><span class="mode-dot" aria-hidden="true"></span>${escapeHtml(modeTitle)}</span>
  </nav>
</header>
<main id="main">${content}</main>
<footer>
  <p>RevoCoin is an independent, fair-launch proof-of-work currency. It is not Bitcoin; there is no exchange listing or reliable market price today.</p>
  <p class="footer-links">
    <a href="${WEBSITE_URL}">Website</a>
    <a href="${PROJECT_URL}">GitHub</a>
    <a href="${PROJECT_URL}/blob/main/docs/WHITEPAPER.md">Whitepaper</a>
    <a href="${PROJECT_URL}/blob/main/docs/MINING.md">Mining</a>
    <a href="${PROJECT_URL}/blob/main/SECURITY.md">Security</a>
  </p>
</footer>
</body>
</html>`;
};

const notFound = (response, message, context = {}) => sendHtml(response, 404, page('Not found', `
  <h1>Not found</h1>
  <p>${escapeHtml(message)}</p>
  <p><a href="/">Back to the explorer</a></p>
`, context));

function renderDashboard(node, context = {}) {
  const status = node.status();
  const mode = context.mode ?? 'writable';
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

  const [bannerTitle, bannerText] = mode === 'public'
    ? ['Public block relay', 'Reads are open. The only mutation is a validated <code>POST /blocks</code>; mining and transaction submission stay local.']
    : mode === 'read-only'
      ? ['Read-only explorer', 'Every <code>POST</code> route is disabled. This process only serves chain data.']
      : ['Local writable node', 'Mining and transaction submission are enabled. Keep this node on loopback or behind a tunnel; never expose it directly.'];
  const publicReads = context.publicMode || context.readOnly
    ? 'Open on GET (<code>Access-Control-Allow-Origin: *</code>)'
    : 'Local only';

  const callout = mode === 'public' ? `
    <section class="callout">
      <div class="callout-head">
        <div><div class="eyebrow">Remote mining</div><h2>Mine against this relay</h2></div>
        <span class="pill public">Public relay</span>
      </div>
      <p>Fetch and validate the chain locally, mine on your own machine, and submit only the finished block. This relay never receives a private key.</p>
      <pre><code>node src/cli.js mine --node ${escapeHtml(context.origin ?? 'https://your-relay.example.com')} --address YOUR_RVC_ADDRESS --blocks 1</code></pre>
      <p class="muted">Continuous mining: <code>--blocks 0 --interval 30</code>. <a href="${PROJECT_URL}/blob/main/docs/MINING.md">Mining guide</a></p>
    </section>` : mode === 'read-only' ? `
    <section class="callout">
      <div class="callout-head">
        <div><div class="eyebrow">Explorer policy</div><h2>This explorer is read-only</h2></div>
        <span class="pill">Read-only</span>
      </div>
      <p>Every <code>POST</code> route is disabled, including block submission. To let other people mine, run the chain as a public block relay behind a tunnel or reverse proxy.</p>
      <pre><code>node src/cli.js start --public --port 28446 --data data/public-relay.json</code></pre>
      <p class="muted">The relay accepts only validated blocks. <a href="${PROJECT_URL}/blob/main/docs/DEPLOY.md">Deployment guide</a></p>
    </section>` : `
    <section class="callout warn">
      <div class="callout-head">
        <div><div class="eyebrow">Local safety</div><h2>Writable node</h2></div>
        <span class="pill">Local only</span>
      </div>
      <p>This node accepts mining and transaction requests. Keep it on loopback. To publish an explorer, use <code>--read-only</code>; to let others mine, use <code>--public</code> behind a tunnel or reverse proxy.</p>
      <p class="muted"><a href="${PROJECT_URL}/blob/main/docs/DEPLOY.md">Deployment guide</a> · <a href="${PROJECT_URL}/blob/main/docs/MINING.md">Mining guide</a></p>
    </section>`;

  return page('Explorer', `
    <section class="hero">
      <div class="eyebrow">Independent proof-of-work currency</div>
      <h1>RevoCoin Explorer</h1>
      <p>A live view of an independent proof-of-work currency: hash-linked blocks, UTXOs, and signed transactions. Search by block height, block hash, transaction id, or address.</p>
      <div class="banner ${mode}">
        <span class="mode-dot" aria-hidden="true"></span>
        <div><strong>${bannerTitle}</strong> <span>${bannerText}</span></div>
      </div>
      <form class="search" action="/search" method="get">
        <input name="q" aria-label="Search block height, block hash, transaction id, or address" placeholder="Block height, hash, transaction id, or address" autocomplete="off" spellcheck="false">
        <button type="submit">Search</button>
      </form>
    </section>
    <section class="cards" aria-label="Network summary">
      <div class="card"><div class="label">Height</div><div class="value">${formatInteger(status.height)}</div></div>
      <div class="card"><div class="label">Unspent</div><div class="value">${formatAmount(status.unspent)} RVC</div></div>
      <div class="card"><div class="label">Mempool</div><div class="value">${formatInteger(status.mempool)}</div></div>
      <div class="card"><div class="label">UTXOs</div><div class="value">${formatInteger(status.utxos)}</div></div>
      <div class="card"><div class="label">Next target</div><div class="value mono">${formatBits(status.nextBits)}</div></div>
    </section>
    ${callout}
    <section>
      <h2>Node policy</h2>
      <dl class="kv">
        <dt>Mode</dt><dd><span class="pill ${mode}">${MODE_TITLES[mode] ?? 'Node'}</span></dd>
        <dt>Public reads</dt><dd>${publicReads}</dd>
        <dt>Configured peers</dt><dd>${formatInteger(context.peers ?? 0)}</dd>
        <dt>Explorer</dt><dd>Server-rendered HTML with no JavaScript or third-party assets.</dd>
      </dl>
    </section>
    <section>
      <h2>Latest blocks</h2>
      <div class="table-wrap">
        <table>
          <thead><tr><th scope="col">Height</th><th scope="col">Hash</th><th scope="col">Timestamp</th><th scope="col">Transactions</th></tr></thead>
          <tbody>${blockRows}</tbody>
        </table>
      </div>
    </section>
    <section>
      <h2>Mempool</h2>
      ${mempool.length === 0
        ? '<div class="empty">No pending transactions.</div>'
        : `<div class="table-wrap">
            <table>
              <thead><tr><th scope="col">Transaction</th><th scope="col">Inputs</th><th scope="col">Outputs</th><th scope="col">Output total</th></tr></thead>
              <tbody>${mempoolRows}</tbody>
            </table>
          </div>`}
    </section>
    <section>
      <h2>Chain parameters</h2>
      <dl class="kv">
        <dt>Genesis</dt><dd class="mono"><a href="/block/0">${hashToDisplay(status.genesis)}</a></dd>
        <dt>Best block</dt><dd class="mono"><a href="/block/${status.height}">${hashToDisplay(status.tip)}</a></dd>
        <dt>Supply cap</dt><dd>21,000,000 RVC</dd>
        <dt>Address version</dt><dd class="mono">0x52</dd>
        <dt>Hash function</dt><dd>SHA-256d with secp256k1 signatures</dd>
        <dt>Target spacing</dt><dd>600 seconds · retarget every 2,016 blocks</dd>
        <dt>Coinbase maturity</dt><dd>100 blocks</dd>
      </dl>
    </section>
  `, context);
}

function renderBlock(node, identifier, context = {}) {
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
    <div class="table-wrap">
      <table>
        <thead><tr><th scope="col">#</th><th scope="col">Transaction</th><th scope="col">Inputs</th><th scope="col">Outputs</th><th scope="col">Output total</th></tr></thead>
        <tbody>${rows}</tbody>
      </table>
    </div>
  `, context);
}

function renderTransaction(node, identifier, context = {}) {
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
    <div class="table-wrap">
      <table>
        <thead><tr><th scope="col">#</th><th scope="col">Previous transaction</th><th scope="col">Index</th><th scope="col">Previous output</th><th scope="col">Signature</th></tr></thead>
        <tbody>${inputRows}</tbody>
      </table>
    </div>
    <h2>Outputs</h2>
    <div class="table-wrap">
      <table>
        <thead><tr><th scope="col">#</th><th scope="col">Address</th><th scope="col">Amount</th></tr></thead>
        <tbody>${outputRows}</tbody>
      </table>
    </div>
    <details><summary>Raw transaction hex</summary><pre>${escapeHtml(serializeTransaction(transaction).toString('hex'))}</pre></details>
  `, context);
}

function renderAddress(node, address, context = {}) {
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
      : `<div class="table-wrap">
          <table>
            <thead><tr><th scope="col">Transaction</th><th scope="col">Index</th><th scope="col">Amount</th><th scope="col">Type</th><th scope="col">Height</th></tr></thead>
            <tbody>${utxoRows}</tbody>
          </table>
        </div>`}
    <h2>Activity</h2>
    ${history.length === 0
      ? '<div class="empty">No activity found.</div>'
      : `<div class="table-wrap">
          <table>
            <thead><tr><th scope="col">Transaction</th><th scope="col">Status</th><th scope="col">Received</th><th scope="col">Spent</th></tr></thead>
            <tbody>${historyRows}</tbody>
          </table>
        </div>`}
    <p class="muted">Activity is derived by scanning the chain and mempool; there is no separate address index yet.</p>
  `, context);
}

const requestContext = (request, { mode, publicMode, readOnly, peers, trustProxy }) => {
  const host = request.headers.host ?? '127.0.0.1';
  const forwarded = request.headers['x-forwarded-proto'];
  const forwardedProtocol = trustProxy && typeof forwarded === 'string'
    ? forwarded.split(',')[0].trim()
    : '';
  const protocol = forwardedProtocol === 'https' || request.socket.encrypted ? 'https' : 'http';
  return {
    mode,
    publicMode,
    readOnly,
    peers,
    origin: `${protocol}://${host}`,
  };
};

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

      // A static explorer on another origin may read public chain data.  Only
      // GET responses carry the wildcard, so a browser cannot read mutation
      // results and no credentials are ever involved.
      if ((publicMode || readOnly) && request.method === 'GET') {
        response.setHeader('access-control-allow-origin', '*');
      }
      const context = requestContext(request, {
        mode,
        publicMode,
        readOnly,
        peers: peerList.length,
        trustProxy,
      });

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
        return sendHtml(response, 200, renderDashboard(node, context));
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
        return notFound(response, `No block, transaction, or address matches “${query}”.`, context);
      }
      if (request.method === 'GET' && path.startsWith('/block/')) {
        const body = renderBlock(node, decodeURIComponent(path.slice(7)), context);
        return body ? sendHtml(response, 200, body) : notFound(response, 'That block does not exist.', context);
      }
      if (request.method === 'GET' && path.startsWith('/tx/')) {
        const body = renderTransaction(node, decodeURIComponent(path.slice(4)), context);
        return body ? sendHtml(response, 200, body) : notFound(response, 'That transaction does not exist.', context);
      }
      if (request.method === 'GET' && path.startsWith('/address/')) {
        const body = renderAddress(node, decodeURIComponent(path.slice(9)), context);
        return body ? sendHtml(response, 200, body) : notFound(response, 'That address is not a valid RevoCoin address.', context);
      }

      if (request.method === 'GET' && path === '/health') {
        return json(response, 200, {
          ok: true,
          height: node.height,
          tip: hashToDisplay(blockHash(node.tip)),
          mode,
          public: publicMode,
          readOnly,
        }, { 'cache-control': 'no-store' });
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
        }, { 'cache-control': 'no-store' });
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
