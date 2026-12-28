import http from 'node:http';
import {
  COINBASE_MATURITY,
  blockHash,
  formatAmount,
  hashToDisplay,
  isAddress,
  isCoinbase,
  outpointKey,
  serializeBlock,
  serializeTransaction,
  txId,
  txIdDisplay,
} from './core.js';
import {
  computeStats, createStatsTracker, formatBytes, formatDuration, formatFeeRate,
  formatRvc, formatShare, renderActivityChart, renderEraChart,
  renderSupplyCurveChart, summarizeBlock, summarizeTransaction, toCsv,
} from './explorer.js';
import { qrSvg } from './qr.js';
import {
  MAX_DISCOVERED_PEERS,
  MAX_GOSSIP_CANDIDATES,
  gossipPeerAllowed,
  normalizePeerUrl,
} from './peers.js';

// JSON hex encoding roughly doubles binary sizes; keep enough headroom for a
// maximum-size block while still bounding request memory.
const MAX_BODY_BYTES = 8_000_000;
// Peers are polled through the tiny /status document; only new blocks travel
// over /blocks.  The legacy full-chain interval is still used for relays that
// do not implement /blocks, and as the fallback for forks and reorgs.
const PEER_STATUS_INTERVAL_MS = 2_000;
const PEER_SYNC_INTERVAL_MS = 15_000;
const PEER_TIMEOUT_MS = 3_000;
const PEER_BLOCKS_TIMEOUT_MS = 15_000;
const PEER_CHAIN_TIMEOUT_MS = 30_000;
const PEER_BLOCKS_LIMIT = 1_000;
const PEER_BLOCKS_RETRY_MS = 60_000;
const PEER_GOSSIP_INTERVAL_MS = 60_000;
const BLOCKS_DEFAULT_LIMIT = 500;
const MAX_BLOCKS_LIMIT = 2_000;
const ADDRESS_PAGE_SIZE = 100;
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

const sendJsonText = (response, status, text, headers = {}) => {
  response.writeHead(status, {
    ...SECURITY_HEADERS,
    'content-type': 'application/json; charset=utf-8',
    ...headers,
  });
  response.end(text);
};

const sendHtml = (response, status, body) => {
  response.writeHead(status, {
    ...SECURITY_HEADERS,
    'content-type': 'text/html; charset=utf-8',
  });
  response.end(body);
};

const sendCsv = (response, filename, rows) => {
  response.writeHead(200, {
    ...SECURITY_HEADERS,
    'content-type': 'text/csv; charset=utf-8',
    'content-disposition': `attachment; filename="${filename}"`,
    'cache-control': 'no-store',
  });
  response.end(toCsv(rows));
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

// Block and transaction pages only need the outputs their own inputs spend.
// Ask the node's transaction index instead of rebuilding a full-chain map.
const outputView = (node) => ({
  get: (key) => {
    const split = key.lastIndexOf(':');
    if (split <= 0) return undefined;
    return node.outputFor(key.slice(0, split), Number(key.slice(split + 1))) ?? undefined;
  },
});

const parsePageNumber = (value, totalPages) => {
  const text = String(value ?? '');
  if (!/^\d+$/.test(text)) return 1;
  const page = Number(text);
  if (!Number.isSafeInteger(page) || page < 1) return 1;
  return Math.min(page, totalPages);
};

const pageWindow = (total, page, size) => {
  const start = (page - 1) * size;
  return { start, end: Math.min(total, start + size) };
};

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
  .card .value.mono { font-size:15px; padding-top:4px; }
  .card .sub { margin-top:2px; color:var(--muted); font-size:11.5px; font-variant-numeric:tabular-nums; }
  .section-head-row { display:flex; align-items:baseline; justify-content:space-between; gap:10px 16px; flex-wrap:wrap; margin:36px 0 12px; }
  .section-head-row h2 { margin:0; }
  .section-head-row .muted { font-size:12.5px; }
  .section-actions { display:flex; align-items:center; gap:8px; flex-wrap:wrap; }
  .grid-2 { display:grid; grid-template-columns:repeat(2,minmax(0,1fr)); gap:14px; }
  .grid-2 .kv { grid-template-columns:132px 1fr; }
  .panel { background:var(--panel); border:1px solid var(--line); border-radius:12px; padding:18px 20px; }
  .panel h2, .panel h3 { margin-top:0; }
  .panel .eyebrow { margin-bottom:6px; }
  .chart-card.wide { grid-column:1 / -1; }
  .chart { width:100%; height:auto; display:block; margin-top:8px; overflow:visible; }
  .chart text { font-family:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Roboto,sans-serif; font-size:11px; fill:var(--muted); }
  .chart .grid-line { stroke:var(--line-soft); stroke-width:1; }
  .chart .axis-line { stroke:var(--line); stroke-width:1; }
  .chart .bar-coinbase { fill:#35516f; }
  .chart .bar-transfer { fill:var(--accent); }
  .chart .curve { fill:none; stroke:var(--accent); stroke-width:2.5; stroke-linejoin:round; stroke-linecap:round; }
  .chart .area { fill:url(#supply-fill); }
  .chart .now-dot { fill:var(--green); stroke:#0b0e13; stroke-width:2; }
  .chart .now-label { fill:var(--green); font-weight:700; }
  .chart .era-bar { fill:#6b4a20; }
  .chart .era-bar.current { fill:var(--accent); }
  .chart .era-label { font-size:10px; }
  .chart .era-label.current { fill:#ffc477; font-weight:700; }
  .legend { display:flex; gap:16px; flex-wrap:wrap; margin:10px 0 0; color:var(--muted); font-size:12.5px; }
  .legend-item { display:inline-flex; align-items:center; gap:6px; }
  .swatch { display:inline-block; width:10px; height:10px; border-radius:2px; }
  .swatch.coinbase { background:#35516f; }
  .swatch.transfer { background:var(--accent); }
  .chart-note { margin:8px 0 0; font-size:12.5px; color:var(--muted); }
  details.data-table { margin-top:12px; }
  details.data-table summary { font-size:13px; color:var(--muted); cursor:pointer; }
  details.data-table .table-scroll { max-height:320px; overflow:auto; margin-top:10px; border:1px solid var(--line); border-radius:9px; }
  .table-scroll .table-wrap { border:0; border-radius:0; }
  .table-wrap.tight th, .table-wrap.tight td { padding:8px 12px; }
  .meter-row { display:flex; justify-content:space-between; gap:12px; font-size:12.5px; color:var(--muted); margin:14px 0 6px; }
  .meter-row strong { color:var(--text); font-variant-numeric:tabular-nums; }
  .meter { height:9px; border-radius:999px; background:#0a0f16; border:1px solid var(--line); overflow:hidden; }
  .meter-fill { display:block; height:100%; min-width:3px; border-radius:999px; background:linear-gradient(90deg,#c46a0c,var(--accent-2)); }
  .meter-fill.supply { background:linear-gradient(90deg,#1f7a4d,var(--green)); }
  .meter-grid { display:grid; grid-template-columns:repeat(2,minmax(0,1fr)); gap:24px; }
  .mini-facts { display:grid; grid-template-columns:repeat(4,minmax(0,1fr)); gap:10px; margin-top:18px; }
  .mini-fact { padding:11px 12px; border:1px solid var(--line-soft); border-radius:9px; background:var(--panel-2); }
  .mini-fact .k { color:var(--muted); font-size:10.5px; text-transform:uppercase; letter-spacing:.08em; font-weight:750; }
  .mini-fact .v { margin-top:3px; font-weight:720; font-size:14px; font-variant-numeric:tabular-nums; overflow-wrap:anywhere; }
  .chip-row { display:flex; gap:8px; flex-wrap:wrap; margin:0 0 14px; }
  .chip { display:inline-flex; align-items:center; gap:6px; padding:6px 11px; border:1px solid var(--line); border-radius:999px; background:var(--panel-2); color:var(--muted); font-size:12.5px; }
  .chip strong { color:var(--text); font-weight:720; font-variant-numeric:tabular-nums; }
  .btn { display:inline-flex; align-items:center; gap:6px; padding:8px 12px; border:1px solid var(--line); border-radius:8px; background:var(--panel); color:var(--text); font-size:12.5px; font-weight:650; line-height:1.2; }
  .btn:hover { border-color:var(--accent); color:var(--accent); text-decoration:none; }
  .page-actions { display:flex; flex-wrap:wrap; gap:8px; margin:18px 0 22px; }
  .pager { display:flex; align-items:center; justify-content:space-between; gap:10px 14px; flex-wrap:wrap; margin:12px 0 0; }
  .pager-info { color:var(--muted); font-size:12.5px; font-variant-numeric:tabular-nums; }
  .btn.disabled { opacity:.45; pointer-events:none; }
  h2[id], section[id] { scroll-margin-top:72px; }
  .section-actions .btn { background:var(--panel-2); }
  .address-head { display:flex; justify-content:space-between; align-items:flex-start; gap:24px; flex-wrap:wrap; }
  .address-head > div:first-child { min-width:0; flex:1 1 420px; }
  .qr-card { flex:none; padding:12px 12px 10px; border-radius:12px; background:#fff; text-align:center; box-shadow:0 14px 34px rgba(0,0,0,.35); }
  .qr-card svg { display:block; width:142px; height:142px; }
  .qr-card span { display:block; margin-top:7px; color:#334155; font-size:10.5px; font-weight:700; letter-spacing:.04em; text-transform:uppercase; }
  .pill.mempool { background:var(--blue-soft); color:#9cc7ff; }
  .pill.pending { background:var(--blue-soft); color:#9cc7ff; }
  .pill.spendable { background:var(--green-soft); color:var(--green); }
  .pill.immature { background:var(--accent-soft); color:#ffc477; }
  .pos { color:var(--green); }
  .neg { color:var(--red); }
  @media (max-width:860px) {
    .grid-2, .meter-grid { grid-template-columns:1fr; }
    .mini-facts { grid-template-columns:repeat(2,minmax(0,1fr)); }
    .grid-2 .kv { grid-template-columns:150px 1fr; }
  }
  @media (max-width:700px) {
    .top { align-items:flex-start; flex-direction:column; padding:14px 18px; }
    nav { gap:12px; }
    main { padding:24px 18px 48px; }
    .kv, .grid-2 .kv { grid-template-columns:1fr; }
    .search { flex-direction:column; }
    .search button { width:100%; }
    .callout-head { flex-direction:column; }
    .address-head { flex-direction:column-reverse; }
    .qr-card { align-self:flex-start; }
  }
  @media (max-width:460px) { .mini-facts { grid-template-columns:1fr; } }
  @media (prefers-reduced-motion:reduce) { html { scroll-behavior:auto; } }
</style>
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<header class="top">
  <a class="brand" href="/"><span class="mark" aria-hidden="true">R</span>Revo<span class="accent">Coin</span></a>
  <nav aria-label="Explorer">
    <a href="/">Explorer</a>
    <a href="/#charts">Charts</a>
    <a href="/stats">Stats JSON</a>
    <a href="/status">Status JSON</a>
    <a href="/chain">Chain JSON</a>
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

function renderDashboard(node, context = {}, stats = computeStats(node)) {
  const status = node.status();
  const mode = context.mode ?? 'writable';
  const { issuance, totals, mempoolStats, pending } = stats;
  const latest = node.chain.slice(-15).reverse();
  const blockRows = latest.map((block) => {
    const hash = hashToDisplay(blockHash(block));
    const transfers = block.transactions.filter((transaction) => !isCoinbase(transaction)).length;
    return `<tr>
      <td><a href="/block/${block.height}">#${block.height}</a></td>
      <td class="mono"><a href="/block/${block.height}">${shortHash(hash)}</a></td>
      <td>${formatTimestamp(block.timestamp)}</td>
      <td>${formatInteger(block.transactions.length)}</td>
      <td>${formatBytes(serializeBlock(block).length)}</td>
      <td>${transfers === 0 ? '<span class="muted">0</span>' : formatInteger(transfers)}</td>
    </tr>`;
  }).join('');
  const recentRows = [...stats.recent].reverse().map((block) => `<tr>
      <td><a href="/block/${block.height}">#${block.height}</a></td>
      <td>${formatTimestamp(block.timestamp)}</td>
      <td>${formatInteger(block.transactions)}</td>
      <td>${formatInteger(block.transfers)}</td>
      <td>${formatBytes(block.size)}</td>
      <td>${block.fees === 0 ? '<span class="muted">0</span>' : `${formatAmount(block.fees)} RVC`}</td>
    </tr>`).join('');
  const mempoolRows = pending.map((entry) => `<tr>
      <td class="mono"><a href="/tx/${entry.txIdDisplay}">${shortHash(entry.txIdDisplay)}</a></td>
      <td>${formatBytes(entry.size)}</td>
      <td>${entry.inputs}</td>
      <td>${entry.outputs}</td>
      <td>${formatAmount(entry.outputTotal)} RVC</td>
      <td>${entry.fee === null ? '<span class="muted">—</span>' : `${formatAmount(entry.fee)} RVC`}</td>
      <td>${formatFeeRate(entry.feeRate)}</td>
    </tr>`).join('');

  const [bannerTitle, bannerText] = mode === 'public'
    ? ['Public relay', 'Reads are open, including stats, charts, QR codes, and CSV exports. Validated <code>POST /transactions</code> and <code>POST /blocks</code> submissions are accepted with per-client rate limits; mining stays local.']
    : mode === 'read-only'
      ? ['Read-only explorer', 'Every <code>POST</code> route is disabled. This process only serves chain data, stats, charts, QR codes, and CSV exports.']
      : ['Local writable node', 'Mining and transaction submission are enabled. Keep this node on loopback or behind a tunnel; never expose it directly.'];
  const publicReads = context.publicMode || context.readOnly
    ? 'Open on GET (<code>Access-Control-Allow-Origin: *</code>)'
    : 'Local only';

  const supplyPercent = Math.min(100, issuance.percentIssued * 100);
  const eraPercent = Math.min(100, issuance.eraProgress * 100);
  const feeRateSummary = mempoolStats.count === 0
    ? '—'
    : mempoolStats.minFeeRate === null
      ? 'unknown'
      : mempoolStats.minFeeRate === mempoolStats.maxFeeRate
        ? formatFeeRate(mempoolStats.minFeeRate)
        : `${formatFeeRate(mempoolStats.minFeeRate)} – ${formatFeeRate(mempoolStats.maxFeeRate)}`;
  const recentTransferTotal = stats.recent.reduce((total, block) => total + block.transfers, 0);
  const activityNote = totals.transferTransactions === 0
    ? 'No transfer transactions have been mined yet, so every bar is the coinbase reward. Bars stack higher as peer-to-peer transfers appear.'
    : `${formatInteger(totals.transferTransactions)} transfer transactions across the whole chain (${formatInteger(totals.transactions)} transactions including coinbases).`;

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
      <p>Every <code>POST</code> route is disabled, including block submission. To let other people send transactions and mine, run the chain as a public relay behind a tunnel or reverse proxy.</p>
      <pre><code>node src/cli.js start --public --port 28446 --data data/public-relay.json</code></pre>
      <p class="muted">A public relay accepts validated transactions and blocks with per-client rate limits. <a href="${PROJECT_URL}/blob/main/docs/DEPLOY.md">Deployment guide</a></p>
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
      <div class="card"><div class="label">Height</div><div class="value">${formatInteger(status.height)}</div><div class="sub">best block #${formatInteger(status.height)}</div></div>
      <div class="card"><div class="label">Supply issued</div><div class="value">${formatRvc(status.unspent)} RVC</div><div class="sub">${formatShare(issuance.percentIssued)} of the 21M cap</div></div>
      <div class="card"><div class="label">Next subsidy</div><div class="value">${formatRvc(issuance.nextSubsidy)} RVC</div><div class="sub">halves at block #${formatInteger(issuance.nextHalvingHeight)}</div></div>
      <div class="card"><div class="label">Mempool</div><div class="value">${formatInteger(status.mempool)}</div><div class="sub">${pending.length === 0 ? 'no pending transactions' : `${formatRvc(mempoolStats.totalFees)} RVC in fees`}</div></div>
      <div class="card"><div class="label">UTXOs</div><div class="value">${formatInteger(status.utxos)}</div><div class="sub">unspent outputs</div></div>
      <div class="card"><div class="label">Next target</div><div class="value mono">${formatBits(status.nextBits)}</div><div class="sub">retarget every 2,016 blocks</div></div>
    </section>

    <section id="charts">
      <div class="section-head-row">
        <h2>Chain at a glance</h2>
        <span class="muted">Computed from this node's blocks and consensus constants · no synthetic data</span>
      </div>
      <div class="grid-2">
        <div class="panel chart-card wide">
          <div class="eyebrow">Activity</div>
          <h3>Transactions per block · last ${formatInteger(stats.recent.length)} block${stats.recent.length === 1 ? '' : 's'}</h3>
          ${renderActivityChart(stats.recent)}
          <div class="legend">
            <span class="legend-item"><i class="swatch coinbase"></i>Coinbase</span>
            <span class="legend-item"><i class="swatch transfer"></i>Transfer transactions</span>
          </div>
          <p class="chart-note">${activityNote} ${recentTransferTotal === 0 ? '' : `Recent window: ${formatInteger(recentTransferTotal)} transfer transactions. `}Observed average spacing between mined blocks: ${formatDuration(totals.averageBlockIntervalSeconds)}.</p>
          <details class="data-table">
            <summary>Recent block data (table)</summary>
            <div class="table-scroll">
              <div class="table-wrap tight">
                <table>
                  <thead><tr><th scope="col">Height</th><th scope="col">Timestamp</th><th scope="col">Txs</th><th scope="col">Transfers</th><th scope="col">Size</th><th scope="col">Fees</th></tr></thead>
                  <tbody>${recentRows}</tbody>
                </table>
              </div>
            </div>
          </details>
        </div>
        <div class="panel chart-card">
          <div class="eyebrow">Issuance</div>
          <h3>Supply curve to the 21,000,000 RVC cap</h3>
          ${renderSupplyCurveChart(stats.height, stats.supply)}
          <p class="chart-note">Every spendable coin is mined. The curve is the exact block subsidy schedule; the green dot marks this chain at block #${formatInteger(stats.height)} (${formatRvc(stats.supply)} RVC).</p>
        </div>
        <div class="panel chart-card">
          <div class="eyebrow">Halving</div>
          <h3>Share of the cap mined in each era</h3>
          ${renderEraChart(issuance.era)}
          <p class="chart-note">Each era lasts 210,000 blocks. Era 0 pays 50 RVC per block and the subsidy halves every era; eras 12 and later add the remaining 0.02%. Current era ${issuance.era} is highlighted.</p>
        </div>
        <div class="panel chart-card wide">
          <div class="eyebrow">Issuance progress</div>
          <h3>Era ${issuance.era} and the long road to 21,000,000 RVC</h3>
          <div class="meter-grid">
            <div>
              <div class="meter-row"><span>Halving era progress · blocks ${formatInteger(issuance.eraStartHeight)}–${formatInteger(issuance.eraEndHeight)}</span><strong>${formatShare(issuance.eraProgress)}</strong></div>
              <div class="meter" role="img" aria-label="${formatShare(issuance.eraProgress)} of the current halving era mined"><span class="meter-fill" style="width:${Math.max(eraPercent, 0.4).toFixed(2)}%"></span></div>
            </div>
            <div>
              <div class="meter-row"><span>Supply issued vs 21,000,000 RVC cap</span><strong>${formatShare(issuance.percentIssued)}</strong></div>
              <div class="meter" role="img" aria-label="${formatShare(issuance.percentIssued)} of the supply cap issued"><span class="meter-fill supply" style="width:${Math.max(supplyPercent, 0.4).toFixed(2)}%"></span></div>
            </div>
          </div>
          <div class="mini-facts">
            <div class="mini-fact"><div class="k">Current era</div><div class="v">Era ${issuance.era}</div></div>
            <div class="mini-fact"><div class="k">Era subsidy</div><div class="v">${formatRvc(issuance.subsidy)} RVC / block</div></div>
            <div class="mini-fact"><div class="k">Next halving</div><div class="v">Block #${formatInteger(issuance.nextHalvingHeight)}</div></div>
            <div class="mini-fact"><div class="k">Blocks to halving</div><div class="v">${formatInteger(issuance.blocksUntilHalving)}</div></div>
          </div>
        </div>
      </div>
    </section>

    ${callout}

    <section>
      <div class="section-head-row">
        <h2>Latest blocks</h2>
        <div class="section-actions">
          <a class="btn" href="/export/blocks.csv">Blocks CSV</a>
          <a class="btn" href="/stats">Stats JSON</a>
        </div>
      </div>
      <div class="table-wrap">
        <table>
          <thead><tr><th scope="col">Height</th><th scope="col">Hash</th><th scope="col">Timestamp</th><th scope="col">Transactions</th><th scope="col">Size</th><th scope="col">Transfer txs</th></tr></thead>
          <tbody>${blockRows}</tbody>
        </table>
      </div>
    </section>
    <section>
      <div class="section-head-row">
        <h2>Mempool</h2>
        <div class="section-actions">
          <a class="btn" href="/api/mempool">Mempool JSON</a>
        </div>
      </div>
      <div class="chip-row">
        <span class="chip"><strong>${formatInteger(mempoolStats.count)}</strong> pending</span>
        <span class="chip"><strong>${formatRvc(mempoolStats.totalFees)} RVC</strong> total fees</span>
        <span class="chip"><strong>${formatBytes(mempoolStats.bytes)}</strong> serialized size</span>
        <span class="chip"><strong>${feeRateSummary}</strong> fee rate</span>
      </div>
      ${pending.length === 0
        ? '<div class="empty">No pending transactions. When one arrives, its size, fee, and fee rate (atoms per serialized byte) appear here.</div>'
        : `<div class="table-wrap">
            <table>
              <thead><tr><th scope="col">Transaction</th><th scope="col">Size</th><th scope="col">Inputs</th><th scope="col">Outputs</th><th scope="col">Output total</th><th scope="col">Fee</th><th scope="col">Fee rate</th></tr></thead>
              <tbody>${mempoolRows}</tbody>
            </table>
          </div>`}
      <p class="chart-note">1 RVC = 100,000,000 atoms. Fee rate is the fee divided by serialized transaction size in bytes; miners order pending transactions by fee.</p>
    </section>
    <div class="grid-2">
      <section>
        <h2>Node policy</h2>
        <dl class="kv">
          <dt>Mode</dt><dd><span class="pill ${mode}">${MODE_TITLES[mode] ?? 'Node'}</span></dd>
          <dt>Public reads</dt><dd>${publicReads}</dd>
          <dt>Known peers</dt><dd>${formatInteger(context.peers ?? 0)}</dd>
          <dt>Explorer</dt><dd>Server-rendered HTML with no JavaScript or third-party assets. Charts, QR codes, and CSV exports are generated on the server.</dd>
        </dl>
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
    </div>
  `, context);
}

function renderBlock(node, identifier, context = {}) {
  const block = node.findBlock(identifier);
  if (!block) return null;
  const hash = hashToDisplay(blockHash(block));
  const details = summarizeBlock(block, outputView(node));
  const rows = details.summaries.map((summary, index) => `<tr>
      <td>${index}</td>
      <td class="mono"><a href="/tx/${summary.id}">${shortHash(summary.id)}</a> ${summary.coinbase ? '<span class="pill coinbase">coinbase</span>' : ''}</td>
      <td>${summary.transaction.inputs.length}</td>
      <td>${summary.transaction.outputs.length}</td>
      <td>${formatBytes(summary.size)}</td>
      <td>${summary.fee === null ? '<span class="muted">—</span>' : `${formatAmount(summary.fee)} RVC`}</td>
      <td>${formatAmount(summary.outputTotal)} RVC</td>
    </tr>`).join('');
  const previousLink = block.height === 0
    ? '<span class="muted">none</span>'
    : `<a class="mono" href="/block/${block.height - 1}">#${block.height - 1}</a>`;
  const nextLink = block.height < node.height
    ? `<a class="mono" href="/block/${block.height + 1}">#${block.height + 1}</a>`
    : '<span class="muted">tip</span>';
  const previousButton = block.height === 0 ? '' : `<a class="btn" href="/block/${block.height - 1}">← Block #${block.height - 1}</a>`;
  const nextButton = block.height < node.height ? `<a class="btn" href="/block/${block.height + 1}">Block #${block.height + 1} →</a>` : '';
  return page(`Block ${block.height}`, `
    <h1>Block #${block.height}</h1>
    <div class="page-actions">
      ${previousButton}
      ${nextButton}
      <a class="btn" href="/export/block/${block.height}.csv">Block CSV</a>
      <a class="btn" href="/api/block/${block.height}">Block JSON</a>
    </div>
    <section class="cards" aria-label="Block summary">
      <div class="card"><div class="label">Height</div><div class="value">${formatInteger(block.height)}</div></div>
      <div class="card"><div class="label">Transactions</div><div class="value">${formatInteger(block.transactions.length)}</div><div class="sub">${details.transfers} transfer${details.transfers === 1 ? '' : 's'}</div></div>
      <div class="card"><div class="label">Size</div><div class="value">${formatBytes(details.size)}</div></div>
      <div class="card"><div class="label">Block reward</div><div class="value">${formatRvc(details.reward)} RVC</div><div class="sub">subsidy + fees</div></div>
      <div class="card"><div class="label">Fees</div><div class="value">${formatRvc(details.fees)} RVC</div></div>
    </section>
    <dl class="kv">
      <dt>Hash</dt><dd class="mono">${hash}</dd>
      <dt>Previous</dt><dd>${previousLink}</dd>
      <dt>Next</dt><dd>${nextLink}</dd>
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
        <thead><tr><th scope="col">#</th><th scope="col">Transaction</th><th scope="col">Inputs</th><th scope="col">Outputs</th><th scope="col">Size</th><th scope="col">Fee</th><th scope="col">Output total</th></tr></thead>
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
  const size = serializeTransaction(transaction).length;
  const status = found.confirmed
    ? `<span class="pill confirmed">confirmed</span> in block <a href="/block/${found.height}">#${found.height}</a>`
    : '<span class="pill mempool">mempool</span> unconfirmed';
  const fee = !coinbase && complete ? Math.max(0, inputTotal - outputTotal) : null;
  const feeRate = fee === null || size === 0 ? null : fee / size;
  const feeNote = coinbase
    ? '<span class="muted">not applicable (coinbase)</span>'
    : complete
      ? `${formatAmount(fee)} RVC`
      : '<span class="muted">unknown</span>';
  return page(`Transaction ${shortHash(id)}`, `
    <h1>Transaction</h1>
    <p class="mono">${id}</p>
    <p>${status}${coinbase ? ' · <span class="pill coinbase">coinbase</span>' : ''}${!found.confirmed && fee !== null ? ` · <span class="muted">the miner of the next block collects this fee</span>` : ''}</p>
    <section class="cards" aria-label="Transaction summary">
      <div class="card"><div class="label">Size</div><div class="value">${formatBytes(size)}</div></div>
      <div class="card"><div class="label">Fee</div><div class="value">${fee === null ? '—' : `${formatRvc(fee)} RVC`}</div><div class="sub">${coinbase ? 'coinbase transactions pay no fee' : found.confirmed ? 'paid to the block miner' : 'pending in mempool'}</div></div>
      <div class="card"><div class="label">Fee rate</div><div class="value">${formatFeeRate(feeRate)}</div><div class="sub">1 RVC = 100,000,000 atoms</div></div>
      <div class="card"><div class="label">Output total</div><div class="value">${formatRvc(outputTotal)} RVC</div></div>
    </section>
    <dl class="kv">
      <dt>Status</dt><dd>${status}</dd>
      <dt>Inputs</dt><dd>${transaction.inputs.length}</dd>
      <dt>Outputs</dt><dd>${transaction.outputs.length}</dd>
      <dt>Size</dt><dd>${size} bytes</dd>
      <dt>Input total</dt><dd>${complete ? `${formatAmount(inputTotal)} RVC` : '<span class="muted">unknown</span>'}</dd>
      <dt>Output total</dt><dd>${formatAmount(outputTotal)} RVC</dd>
      <dt>Fee</dt><dd>${feeNote}</dd>
      <dt>Fee rate</dt><dd>${formatFeeRate(feeRate)}</dd>
      ${found.block ? `<dt>Block timestamp</dt><dd>${formatTimestamp(found.block.timestamp)}</dd>` : ''}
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

// Confirmed coins stay in the UTXO set until a block confirms a mempool spend,
// so balance endpoints report both the locked inputs and what is actually
// spendable now.  A coin is pending-spent when any mempool transaction uses it.
function addressBalanceSummary(node, address) {
  const utxos = node.getUtxos(address);
  const pendingSpent = node.pendingSpentOutpoints();
  const entries = utxos.map((coin) => ({
    ...coin,
    pendingSpent: pendingSpent.has(outpointKey(coin.txId, coin.outputIndex)),
  }));
  let pendingLocked = 0;
  let pendingCount = 0;
  for (const coin of entries) {
    if (!coin.pendingSpent) continue;
    pendingLocked += coin.amount;
    pendingCount += 1;
  }
  const balance = node.balance(address);
  const spendable = node.spendableBalance(address);
  return {
    balance,
    spendable,
    pendingLocked,
    pendingCount,
    immature: Math.max(0, balance - spendable - pendingLocked),
    utxos: entries,
  };
}

function renderAddress(node, address, context = {}, params = new URLSearchParams()) {
  if (!isAddress(address)) return null;
  const summary = addressBalanceSummary(node, address);
  const {
    balance, spendable, pendingLocked, pendingCount, immature, utxos,
  } = summary;
  const pendingSpent = node.pendingSpentOutpoints();
  const history = node.addressHistory(address);
  const nextHeight = node.height + 1;
  const totalReceived = history.reduce((total, entry) => total + entry.received, 0);
  const totalSpent = history.reduce((total, entry) => total + entry.spent, 0);

  // Busy mining addresses can have thousands of UTXOs and activity entries.
  // Each table pages through ADDRESS_PAGE_SIZE rows so the HTML stays small;
  // the summary cards, CSV, and JSON exports still cover every entry.
  const sortedUtxos = [...utxos].sort((left, right) =>
    right.height - left.height || right.amount - left.amount);
  const historyPages = Math.max(1, Math.ceil(history.length / ADDRESS_PAGE_SIZE));
  const utxoPages = Math.max(1, Math.ceil(sortedUtxos.length / ADDRESS_PAGE_SIZE));
  const historyPage = parsePageNumber(params.get('page'), historyPages);
  const utxoPage = parsePageNumber(params.get('upage'), utxoPages);
  const historyWindow = pageWindow(history.length, historyPage, ADDRESS_PAGE_SIZE);
  const utxoWindow = pageWindow(sortedUtxos.length, utxoPage, ADDRESS_PAGE_SIZE);
  const addressHref = (page, upage) => {
    const query = new URLSearchParams();
    if (page > 1) query.set('page', String(page));
    if (upage > 1) query.set('upage', String(upage));
    const search = query.toString();
    return `/address/${encodeURIComponent(address)}${search ? `?${search}` : ''}`;
  };
  const renderPager = ({ page, pages, window, total, noun, previousHref, nextHref, anchor }) => {
    if (total === 0) return '';
    const previous = page > 1
      ? `<a class="btn" href="${previousHref}#${anchor}" rel="prev">← Previous</a>`
      : '<span class="btn disabled" aria-disabled="true">← Previous</span>';
    const next = page < pages
      ? `<a class="btn" href="${nextHref}#${anchor}" rel="next">Next →</a>`
      : '<span class="btn disabled" aria-disabled="true">Next →</span>';
    return `<div class="pager">
      <span class="pager-info">Showing ${formatInteger(window.start + 1)}–${formatInteger(window.end)} of ${formatInteger(total)} ${noun} · page ${formatInteger(page)} of ${formatInteger(pages)}</span>
      <span class="section-actions">${previous}${next}</span>
    </div>`;
  };
  const utxoPager = renderPager({
    page: utxoPage,
    pages: utxoPages,
    window: utxoWindow,
    total: sortedUtxos.length,
    noun: `UTXO${sortedUtxos.length === 1 ? '' : 's'}`,
    previousHref: addressHref(historyPage, utxoPage - 1),
    nextHref: addressHref(historyPage, utxoPage + 1),
    anchor: 'utxos',
  });
  const historyPager = renderPager({
    page: historyPage,
    pages: historyPages,
    window: historyWindow,
    total: history.length,
    noun: history.length === 1 ? 'entry' : 'entries',
    previousHref: addressHref(historyPage - 1, utxoPage),
    nextHref: addressHref(historyPage + 1, utxoPage),
    anchor: 'activity',
  });

  let qr = '';
  try {
    qr = `<div class="qr-card">${qrSvg(address, { margin: 4, label: `QR code for RevoCoin address ${address}` })}<span>Address QR</span></div>`;
  } catch {
    qr = '';
  }

  const utxoRows = sortedUtxos
    .slice(utxoWindow.start, utxoWindow.end)
    .map((coin) => {
      const matureAt = coin.height + COINBASE_MATURITY;
      const pending = pendingSpent.has(outpointKey(coin.txId, coin.outputIndex));
      const usable = !coin.coinbase || nextHeight >= matureAt;
      const state = pending
        ? '<span class="pill pending">pending spend · locked</span>'
        : usable
          ? (coin.coinbase ? '<span class="pill spendable">mature</span>' : '<span class="pill spendable">spendable</span>')
          : `<span class="pill immature">immature · matures at #${matureAt}</span>`;
      return `<tr>
        <td class="mono"><a href="/tx/${hashToDisplay(coin.txId)}">${shortHash(hashToDisplay(coin.txId))}</a></td>
        <td>${coin.outputIndex}</td>
        <td>${formatAmount(coin.amount)} RVC</td>
        <td>${coin.coinbase ? '<span class="pill coinbase">coinbase</span>' : 'regular'}</td>
        <td><a href="/block/${coin.height}">#${coin.height}</a></td>
        <td>${state}</td>
      </tr>`;
    }).join('');
  const historyRows = history.slice(historyWindow.start, historyWindow.end).map((entry) => {
    const id = txIdDisplay(entry.transaction);
    const net = entry.received - entry.spent;
    const netCell = net === 0
      ? '<span class="muted">—</span>'
      : `<span class="${net > 0 ? 'pos' : 'neg'}">${net > 0 ? '+' : ''}${formatAmount(net)} RVC</span>`;
    return `<tr>
      <td class="mono"><a href="/tx/${id}">${shortHash(id)}</a></td>
      <td>${entry.block ? `<a href="/block/${entry.height}">#${entry.height}</a>` : '<span class="pill mempool">mempool</span>'}</td>
      <td>${entry.block ? formatTimestamp(entry.block.timestamp) : '<span class="muted">pending</span>'}</td>
      <td>${entry.received ? `${formatAmount(entry.received)} RVC` : '<span class="muted">—</span>'}</td>
      <td>${entry.spent ? `${formatAmount(entry.spent)} RVC` : '<span class="muted">—</span>'}</td>
      <td>${netCell}</td>
    </tr>`;
  }).join('');
  return page(`Address ${shortHash(address)}`, `
    <div class="address-head">
      <div>
        <div class="eyebrow">Address</div>
        <h1>Address</h1>
        <p class="mono">${escapeHtml(address)}</p>
        <div class="page-actions">
          <a class="btn" href="/export/address/${encodeURIComponent(address)}.csv">Activity CSV</a>
          <a class="btn" href="/api/address/${encodeURIComponent(address)}">Address JSON</a>
        </div>
      </div>
      ${qr}
    </div>
    <section class="cards" aria-label="Address summary">
      <div class="card"><div class="label">Balance</div><div class="value">${formatRvc(balance)} RVC</div><div class="sub">${utxos.length} UTXO${utxos.length === 1 ? '' : 's'}</div></div>
      <div class="card"><div class="label">Spendable</div><div class="value">${formatRvc(spendable)} RVC</div><div class="sub">${[
        pendingLocked > 0 ? `${formatRvc(pendingLocked)} RVC locked by pending` : '',
        immature > 0 ? `${formatRvc(immature)} RVC immature` : '',
      ].filter(Boolean).join(' · ') || 'all coins spendable'}</div></div>
      <div class="card"><div class="label">UTXOs</div><div class="value">${formatInteger(utxos.length)}</div><div class="sub">${pendingCount > 0 ? `${formatInteger(pendingCount)} locked by pending spends` : 'unspent outputs'}</div></div>
      <div class="card"><div class="label">Received</div><div class="value">${formatRvc(totalReceived)} RVC</div><div class="sub">all time, incl. pending</div></div>
      <div class="card"><div class="label">Spent</div><div class="value">${formatRvc(totalSpent)} RVC</div><div class="sub">all time</div></div>
    </section>
    <h2 id="utxos">Unspent outputs</h2>
    ${sortedUtxos.length === 0
      ? '<div class="empty">No unspent outputs.</div>'
      : `<div class="table-wrap">
          <table>
            <thead><tr><th scope="col">Transaction</th><th scope="col">Index</th><th scope="col">Amount</th><th scope="col">Type</th><th scope="col">Height</th><th scope="col">Status</th></tr></thead>
            <tbody>${utxoRows}</tbody>
          </table>
        </div>
        ${utxoPager}`}
    <h2 id="activity">Activity</h2>
    ${history.length === 0
      ? '<div class="empty">No activity found.</div>'
      : `<div class="table-wrap">
          <table>
            <thead><tr><th scope="col">Transaction</th><th scope="col">Status</th><th scope="col">Timestamp</th><th scope="col">Received</th><th scope="col">Spent</th><th scope="col">Net</th></tr></thead>
            <tbody>${historyRows}</tbody>
          </table>
        </div>
        ${historyPager}`}
    <p class="muted">Activity is derived by scanning the chain and mempool; there is no separate address index yet. Tables page through ${ADDRESS_PAGE_SIZE} rows at a time; the CSV and JSON exports include every entry. Coinbase outputs mature after ${COINBASE_MATURITY} blocks. Pending payments lock their inputs until a block includes them, so those inputs are not spendable yet. The QR code encodes this address text only.</p>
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
  bootstrapPeers = [],
  readOnly = false,
  publicMode = false,
  trustProxy = false,
  // Rate limits are per client IP and per minute.  Zero disables a limiter.
  requestRateLimit = 240,
  blockRateLimit = 30,
  txRateLimit = 60,
  onChange = () => {},
} = {}) {
  if (readOnly && publicMode) throw new Error('read-only and public relay modes are mutually exclusive');
  // Static and bootstrap peers are operator-supplied.  Gossip adds a bounded,
  // in-memory set of learned peers on top of them and never evicts these.
  const configuredPeers = [];
  for (const peer of [...peers, ...bootstrapPeers]) {
    const normalized = normalizePeerUrl(peer);
    if (!normalized) throw new Error(`invalid peer URL: ${String(peer)}`);
    if (!configuredPeers.includes(normalized)) configuredPeers.push(normalized);
  }
  const discoveredPeers = [];
  const knownPeers = () => [...configuredPeers, ...discoveredPeers];
  const mode = readOnly ? 'read-only' : publicMode ? 'public' : 'writable';
  const requestLimiter = publicMode ? createRateLimiter(requestRateLimit) : null;
  const blockLimiter = publicMode ? createRateLimiter(blockRateLimit) : null;
  const txLimiter = publicMode ? createRateLimiter(txRateLimit) : null;
  const broadcast = async (path, body) => Promise.allSettled(
    knownPeers().map((peer) => fetch(`${peer}${path}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify(body),
      signal: AbortSignal.timeout(PEER_TIMEOUT_MS),
    })),
  );

  // A deliberately small peer protocol:
  //   1. Poll the peer's tiny /status document.
  //   2. When the peer is ahead, fetch only the missing suffix through
  //      GET /blocks?from=N&limit=M and validate it as a chain extension.
  //   3. Fall back to the full /chain document for forks and reorganizations,
  //      and for older relays that do not implement /blocks (kept at the
  //      original full-copy cadence so they are not polled every two seconds).
  const peerStates = new Map();
  const peerState = (peer) => {
    let state = peerStates.get(peer);
    if (!state) {
      state = { blocksUnsupportedUntil: 0, lastFullSync: 0, lastGossipAt: 0 };
      peerStates.set(peer, state);
    }
    return state;
  };

  // Address gossip: a reachable peer's GET /api/peers names peers it knows.
  // Candidates are validated, bounded, and kept in memory only; failures retry
  // after the gossip interval and never affect block or transaction sync.
  const learnPeers = (fromPeer, candidates) => {
    if (!Array.isArray(candidates)) return 0;
    let added = 0;
    for (const candidate of candidates.slice(0, MAX_GOSSIP_CANDIDATES)) {
      if (discoveredPeers.length >= MAX_DISCOVERED_PEERS) break;
      const allowed = gossipPeerAllowed(candidate, fromPeer);
      if (!allowed || configuredPeers.includes(allowed) || discoveredPeers.includes(allowed)) continue;
      discoveredPeers.push(allowed);
      peerState(allowed);
      added += 1;
    }
    return added;
  };

  const gossipPeers = async (peer, state) => {
    const nowMs = Date.now();
    if (nowMs - state.lastGossipAt < PEER_GOSSIP_INTERVAL_MS) return;
    state.lastGossipAt = nowMs;
    try {
      const response = await fetch(`${peer}/api/peers`, { signal: AbortSignal.timeout(PEER_TIMEOUT_MS) });
      if (!response.ok) return;
      const body = await response.json();
      learnPeers(peer, body?.peers);
    } catch {
      // The next gossip interval retries.
    }
  };

  const importMempool = (transactions) => {
    let changed = false;
    for (const transaction of transactions ?? []) {
      try {
        node.addTransaction(transaction);
        changed = true;
      } catch {
        // Already known or no longer valid against this branch.
      }
    }
    return changed;
  };

  const fetchMempool = async (peer) => {
    const response = await fetch(`${peer}/mempool`, { signal: AbortSignal.timeout(PEER_TIMEOUT_MS) });
    if (!response.ok) return false;
    const pending = await response.json();
    return importMempool(Array.isArray(pending) ? pending : []);
  };

  const fullSyncPeer = async (peer, state) => {
    const response = await fetch(`${peer}/chain`, { signal: AbortSignal.timeout(PEER_CHAIN_TIMEOUT_MS) });
    if (!response.ok) return false;
    const remote = await response.json();
    state.lastFullSync = Date.now();
    let changed = false;
    if (Array.isArray(remote.chain) && node.syncChain(remote.chain)) changed = true;
    if (importMempool(remote.mempool)) changed = true;
    return changed;
  };

  const syncPeerData = async (peer) => {
    const state = peerState(peer);
    const nowMs = Date.now();
    if (nowMs < state.blocksUnsupportedUntil) {
      if (nowMs - state.lastFullSync < PEER_SYNC_INTERVAL_MS) return false;
      return fullSyncPeer(peer, state);
    }

    const statusResponse = await fetch(`${peer}/status`, { signal: AbortSignal.timeout(PEER_TIMEOUT_MS) });
    if (!statusResponse.ok) {
      if (statusResponse.status === 404) {
        if (nowMs - state.lastFullSync < PEER_SYNC_INTERVAL_MS) return false;
        return fullSyncPeer(peer, state);
      }
      return false;
    }
    const status = await statusResponse.json();
    if (!Number.isInteger(status.height) || status.height < 0) {
      if (nowMs - state.lastFullSync < PEER_SYNC_INTERVAL_MS) return false;
      return fullSyncPeer(peer, state);
    }

    const localTip = blockHash(node.tip);
    const localTipDisplay = hashToDisplay(localTip);
    const remoteTip = typeof status.tipDisplay === 'string'
      ? status.tipDisplay
      : typeof status.tip === 'string' ? status.tip : null;
    const remoteTipMatches = remoteTip === localTip || remoteTip === localTipDisplay;

    if (status.height < node.height) return false;
    if (status.height === node.height) {
      if (remoteTip !== null && !remoteTipMatches) {
        // Same height, different tip: a fork or reorganization.  Only replaying
        // the full chain lets cumulative proof-of-work pick the winner.
        return fullSyncPeer(peer, state);
      }
      if (Number.isInteger(status.mempool) && status.mempool > 0) {
        try {
          return await fetchMempool(peer);
        } catch {
          // Retry on the next poll.
        }
      }
      return false;
    }

    // The peer reports more blocks.  Fetch only the missing suffix.
    let from = node.height + 1;
    const fetched = [];
    let unsupported = false;
    while (from <= status.height) {
      const remaining = status.height - from + 1;
      const limit = Math.min(PEER_BLOCKS_LIMIT, remaining);
      const blocksResponse = await fetch(`${peer}/blocks?from=${from}&limit=${limit}`, {
        signal: AbortSignal.timeout(PEER_BLOCKS_TIMEOUT_MS),
      });
      if ([400, 404, 405, 501].includes(blocksResponse.status)) {
        unsupported = true;
        break;
      }
      if (!blocksResponse.ok) return false;
      const page = await blocksResponse.json();
      if (!Array.isArray(page.blocks) || page.blocks.length === 0) break;
      fetched.push(...page.blocks);
      from += page.blocks.length;
      if (page.blocks.length < limit) break;
    }

    if (unsupported) {
      state.blocksUnsupportedUntil = Date.now() + PEER_BLOCKS_RETRY_MS;
      return fullSyncPeer(peer, state);
    }

    let changed = false;
    if (fetched.length > 0) {
      // A suffix must link directly to our tip; otherwise the peer is on a
      // different branch and the full chain is needed to compare work.
      if (fetched[0].previousHash !== localTip) {
        return fullSyncPeer(peer, state);
      }
      if (node.syncChain([...node.chain, ...fetched])) {
        changed = true;
      } else {
        // The suffix did not validate as an extension.  Try the full chain in
        // case the peer reorganized while the pages were being fetched.
        return fullSyncPeer(peer, state);
      }
    }
    if (Number.isInteger(status.mempool) && status.mempool > 0) {
      try {
        if (await fetchMempool(peer)) changed = true;
      } catch {
        // The chain suffix was still applied; pending transactions retry later.
      }
    }
    return changed;
  };

  // An exception here means the peer is unreachable or timed out; gossip is
  // skipped for that peer so one offline peer does not double its timeout on
  // every pass.
  const syncPeer = async (peer) => {
    const state = peerState(peer);
    const changed = await syncPeerData(peer, state);
    await gossipPeers(peer, state);
    return changed;
  };

  const runSync = async () => {
    let changed = false;
    for (const peer of knownPeers()) {
      try {
        if (await syncPeer(peer)) changed = true;
      } catch {
        // A peer being offline is normal; try again on the next interval.
      }
    }
    if (changed) onChange();
  };

  let syncInFlight = null;
  const syncPeers = () => {
    if (syncInFlight) return syncInFlight;
    syncInFlight = runSync().finally(() => { syncInFlight = null; });
    return syncInFlight;
  };

  // Charts, /stats, and CSV exports share one incremental chain pass.  Only
  // blocks appended since the previous call are processed; the snapshot is
  // recomputed when the tip or the mempool changes.
  const statsTracker = createStatsTracker();
  let statsCache = { key: '', value: null };
  const stateKey = () => `${blockHash(node.tip)}:${node.height}:${node.mempoolOrder.join(',')}`;
  const getStats = () => {
    const key = stateKey();
    if (statsCache.key !== key) statsCache = { key, value: statsTracker.update(node) };
    return statsCache.value;
  };

  // /chain is a multi-megabyte document once the chain is large.  Serialize it
  // only when the tip or the mempool changes so repeated GETs reuse the string.
  let chainCache = { key: '', text: '' };
  const getChainJson = () => {
    const key = stateKey();
    if (chainCache.key !== key) chainCache = { key, text: JSON.stringify(node.toJSON()) };
    return chainCache.text;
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
        peers: knownPeers().length,
        trustProxy,
      });

      if (publicMode) {
        const client = clientIp(request, trustProxy);
        const requestLimit = requestLimiter?.(client);
        if (requestLimit && !requestLimit.allowed) {
          return tooManyRequests(response, requestLimit.retryAfter, 'request rate limit exceeded');
        }
        if (request.method === 'POST') {
          if (path === '/blocks') {
            const limit = blockLimiter?.(client);
            if (limit && !limit.allowed) {
              return tooManyRequests(response, limit.retryAfter, 'block submission rate limit exceeded');
            }
          } else if (path === '/transactions') {
            const limit = txLimiter?.(client);
            if (limit && !limit.allowed) {
              return tooManyRequests(response, limit.retryAfter, 'transaction submission rate limit exceeded');
            }
          }
        }
      }

      if (request.method === 'GET' && (path === '/' || path === '/explorer')) {
        return sendHtml(response, 200, renderDashboard(node, context, getStats()));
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
        const body = renderAddress(node, decodeURIComponent(path.slice(9)), context, url.searchParams);
        return body ? sendHtml(response, 200, body) : notFound(response, 'That address is not a valid RevoCoin address.', context);
      }

      if (request.method === 'GET' && path === '/export/blocks.csv') {
        const rows = [['height', 'hash', 'timestamp', 'utc_time', 'transactions', 'transfer_transactions', 'size_bytes', 'fees_atoms', 'fees_rvc', 'reward_atoms', 'reward_rvc']];
        for (const block of getStats().profile) {
          rows.push([
            block.height, block.hashDisplay, block.timestamp, formatTimestamp(block.timestamp),
            block.transactions, block.transfers, block.size,
            block.fees, formatAmount(block.fees), block.reward, formatAmount(block.reward),
          ]);
        }
        return sendCsv(response, 'revocoin-blocks.csv', rows);
      }
      if (request.method === 'GET' && path.startsWith('/export/block/') && path.endsWith('.csv')) {
        const identifier = decodeURIComponent(path.slice('/export/block/'.length, -4));
        const block = node.findBlock(identifier);
        if (!block) return json(response, 404, { error: 'block not found' });
        const details = summarizeBlock(block, outputView(node));
        const rows = [['index', 'txid', 'coinbase', 'inputs', 'outputs', 'size_bytes', 'output_total_atoms', 'output_total_rvc', 'fee_atoms', 'fee_rvc', 'fee_rate_atoms_per_byte']];
        details.summaries.forEach((summary, index) => {
          rows.push([
            index, summary.id, summary.coinbase ? 'true' : 'false',
            summary.transaction.inputs.length, summary.transaction.outputs.length, summary.size,
            summary.outputTotal, formatAmount(summary.outputTotal),
            summary.fee === null ? '' : summary.fee,
            summary.fee === null ? '' : formatAmount(summary.fee),
            summary.feeRate === null ? '' : summary.feeRate.toFixed(4),
          ]);
        });
        return sendCsv(response, `revocoin-block-${block.height}.csv`, rows);
      }
      if (request.method === 'GET' && path.startsWith('/export/address/') && path.endsWith('.csv')) {
        const address = decodeURIComponent(path.slice('/export/address/'.length, -4));
        if (!isAddress(address)) return json(response, 400, { error: 'invalid address' });
        const rows = [['txid', 'status', 'block_height', 'timestamp', 'utc_time', 'received_atoms', 'received_rvc', 'spent_atoms', 'spent_rvc', 'net_atoms', 'net_rvc']];
        for (const entry of node.addressHistory(address)) {
          const timestamp = entry.block ? entry.block.timestamp : '';
          rows.push([
            txIdDisplay(entry.transaction), entry.block ? 'confirmed' : 'mempool', entry.height ?? '',
            timestamp, timestamp === '' ? '' : formatTimestamp(timestamp),
            entry.received, formatAmount(entry.received), entry.spent, formatAmount(entry.spent),
            entry.received - entry.spent, formatAmount(entry.received - entry.spent),
          ]);
        }
        return sendCsv(response, `revocoin-address-${address.slice(0, 12)}.csv`, rows);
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
      if (request.method === 'GET' && path === '/stats') {
        const { profile: _profile, pending: _pending, ...summary } = getStats();
        return json(response, 200, {
          ...summary,
          mode,
          public: publicMode,
          readOnly,
        }, { 'cache-control': 'no-store' });
      }
      if (request.method === 'GET' && path === '/blocks') {
        const readInteger = (name, fallback) => {
          const raw = url.searchParams.get(name);
          if (raw === null || raw === '') return fallback;
          if (!/^\d+$/.test(raw)) return null;
          const value = Number(raw);
          return Number.isSafeInteger(value) ? value : null;
        };
        const from = readInteger('from', 0);
        if (from === null) return json(response, 400, { error: 'from must be a non-negative integer' });
        const limit = readInteger('limit', BLOCKS_DEFAULT_LIMIT);
        if (limit === null || limit < 1 || limit > MAX_BLOCKS_LIMIT) {
          return json(response, 400, { error: `limit must be an integer between 1 and ${MAX_BLOCKS_LIMIT}` });
        }
        const tip = blockHash(node.tip);
        return json(response, 200, {
          from,
          limit,
          height: node.height,
          tipDisplay: hashToDisplay(tip),
          blocks: node.chain.slice(from, from + limit),
        }, { 'cache-control': 'no-store' });
      }
      if (request.method === 'GET' && path === '/chain') {
        return sendJsonText(response, 200, getChainJson());
      }
      if (request.method === 'GET' && path === '/mempool') {
        return json(response, 200, node.mempoolOrder.map((id) => node.mempool.get(id)));
      }
      if (request.method === 'GET' && path === '/api/mempool') {
        const stats = getStats();
        return json(response, 200, {
          ...stats.mempoolStats,
          transactions: stats.pending,
        }, { 'cache-control': 'no-store' });
      }
      if (request.method === 'GET' && path === '/balance') {
        const address = url.searchParams.get('address') ?? '';
        const { balance, spendable, pendingLocked, immature } = addressBalanceSummary(node, address);
        return json(response, 200, { balance, spendable, pendingLocked, immature });
      }
      if (request.method === 'GET' && path.startsWith('/balance/')) {
        const address = decodeURIComponent(path.slice(9));
        const { balance, spendable, pendingLocked, immature } = addressBalanceSummary(node, address);
        return json(response, 200, { balance, spendable, pendingLocked, immature });
      }
      if (request.method === 'GET' && path.startsWith('/utxos/')) {
        const address = decodeURIComponent(path.slice(7));
        return json(response, 200, addressBalanceSummary(node, address).utxos);
      }
      if (request.method === 'GET' && path.startsWith('/api/block/')) {
        const block = node.findBlock(decodeURIComponent(path.slice(11)));
        if (!block) return json(response, 404, { error: 'block not found' });
        const hash = blockHash(block);
        const details = summarizeBlock(block, outputView(node));
        return json(response, 200, {
          height: block.height,
          hash,
          hashDisplay: hashToDisplay(hash),
          size: details.size,
          transactions: block.transactions.length,
          transfers: details.transfers,
          fees: details.fees,
          reward: details.reward,
          block,
        });
      }
      if (request.method === 'GET' && path.startsWith('/api/tx/')) {
        const found = node.findTransaction(decodeURIComponent(path.slice(8)));
        if (!found) return json(response, 404, { error: 'transaction not found' });
        const id = txIdDisplay(found.transaction);
        const summary = summarizeTransaction(found.transaction, outputView(node));
        return json(response, 200, {
          txId: txId(found.transaction),
          txIdDisplay: id,
          confirmed: found.confirmed,
          height: found.height,
          blockHash: found.block ? blockHash(found.block) : null,
          blockHashDisplay: found.block ? hashToDisplay(blockHash(found.block)) : null,
          coinbase: summary.coinbase,
          size: summary.size,
          fee: summary.fee,
          feeRate: summary.feeRate,
          transaction: found.transaction,
        });
      }
      if (request.method === 'GET' && path.startsWith('/api/address/')) {
        const address = decodeURIComponent(path.slice(13));
        if (!isAddress(address)) return json(response, 400, { error: 'invalid address' });
        const summary = addressBalanceSummary(node, address);
        return json(response, 200, {
          address,
          balance: summary.balance,
          spendable: summary.spendable,
          pendingLocked: summary.pendingLocked,
          immature: summary.immature,
          utxos: summary.utxos,
          history: node.addressHistory(address).map((entry) => ({
            txId: txIdDisplay(entry.transaction),
            height: entry.height,
            confirmed: entry.block !== null,
            received: entry.received,
            spent: entry.spent,
          })),
        });
      }
      if (request.method === 'GET' && path === '/api/peers') {
        return json(response, 200, {
          peers: knownPeers(),
          configured: configuredPeers.length,
          discovered: discoveredPeers.length,
        }, { 'cache-control': 'no-store' });
      }

      if (request.method === 'POST') {
        if (readOnly) return json(response, 403, { error: 'this explorer is read-only' });
        if (publicMode) {
          if (path === '/mine') {
            return json(response, 403, {
              error: 'mining is local-only on a public relay; run the miner with --node <relay>',
            });
          }
          if (path !== '/blocks' && path !== '/transactions') {
            return json(response, 403, {
              error: 'this public node accepts only transaction and block submissions at POST /transactions and POST /blocks',
            });
          }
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
          }, { 'RevoCoin-Active-Chain': 'true' });
        }
        // A block that names another parent is stale, not malformed: another
        // miner extended the tip first.  Answer 409 so the miner fetches the
        // new tip and rebuilds instead of treating the block as invalid.
        if (
          typeof block?.previousHash === 'string' &&
          /^[0-9a-f]{64}$/.test(block.previousHash) &&
          block.previousHash !== blockHash(node.tip)
        ) {
          return json(
            response,
            409,
            { error: 'block does not extend the best chain' },
            { 'RevoCoin-Active-Chain': 'false' },
          );
        }
        node.addBlock(block);
        onChange();
        await broadcast('/blocks', block);
        return json(
          response,
          201,
          { hash, hashDisplay: hashToDisplay(hash) },
          { 'RevoCoin-Active-Chain': 'true' },
        );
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
      const timer = setInterval(() => { void syncPeers(); }, PEER_STATUS_INTERVAL_MS);
      timer.unref();
      server.on('close', () => clearInterval(timer));
      server.syncPeers = syncPeers;
      void syncPeers();
      resolve(server);
    });
  });
}
