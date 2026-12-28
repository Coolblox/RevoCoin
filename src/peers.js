// Peer address rules shared with the C++ node.  A peer address is a base URL
// (`http://host:port` or `https://host`) with no credentials, path, query, or
// fragment.  Static peers come from --peer; bootstrap peers come from
// --bootstrap / --bootstrap-file; discovered peers arrive through address
// gossip (`GET /api/peers`).
import fs from 'node:fs';

// Learned peers are kept in memory only and never displace configured or
// bootstrap peers.
export const MAX_DISCOVERED_PEERS = 8;
export const MAX_GOSSIP_CANDIDATES = 64;

const IPV4 = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/;
const LABEL = /^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/;
const BLOCKED_PUBLIC_SUFFIXES = ['.localhost', '.local', '.internal', '.lan', '.home', '.arpa'];

function ipv4Octets(hostname) {
  const match = IPV4.exec(hostname);
  if (!match) return null;
  const octets = match.slice(1).map((part) => Number(part));
  return octets.every((part) => part <= 255) ? octets : null;
}

function isPrivateIPv4(octets) {
  const [a, b] = octets;
  return a === 10 || a === 127 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168);
}

function isLocalHost(hostname) {
  if (hostname === 'localhost' || hostname === '[::1]') return true;
  if (hostname.endsWith('.localhost') || hostname.endsWith('.local')) return true;
  const octets = ipv4Octets(hostname);
  return octets !== null && isPrivateIPv4(octets);
}

// Gossip only learns domain names, never IP literals or local names.  Public
// IP-literal relays can still be configured explicitly with --peer or
// --bootstrap.
function isPublicHost(hostname) {
  if (hostname.startsWith('[')) return false;
  if (ipv4Octets(hostname) !== null) return false;
  if (!hostname.includes('.') || hostname.length > 253) return false;
  const labels = hostname.split('.');
  if (!labels.every((label) => LABEL.test(label))) return false;
  if (labels.every((label) => /^\d+$/.test(label))) return false;
  return !BLOCKED_PUBLIC_SUFFIXES.some((suffix) => hostname.endsWith(suffix));
}

function parsePeer(value) {
  if (typeof value !== 'string') return null;
  let raw = value.trim();
  while (raw.endsWith('/')) raw = raw.slice(0, -1);
  if (!raw || raw.length > 512 || /[\s?#]/.test(raw)) return null;
  let url;
  try {
    url = new URL(raw);
  } catch {
    return null;
  }
  if (url.protocol !== 'http:' && url.protocol !== 'https:') return null;
  if (url.username || url.password) return null;
  if (url.pathname !== '/' && url.pathname !== '') return null;
  if (url.search || url.hash || !url.hostname) return null;
  return { href: url.origin, protocol: url.protocol, hostname: url.hostname };
}

// Returns the normalized base URL, or an empty string when the value is not a
// valid peer address.
export function normalizePeerUrl(value) {
  return parsePeer(value)?.href ?? '';
}

// Returns the normalized gossip candidate when `advertiser` may introduce it.
// Public HTTPS hostnames are accepted from any peer.  Plain-HTTP local-network
// peers are accepted only when the advertising peer is itself a plain-HTTP
// local-network peer, so a public relay never learns loopback or LAN targets.
export function gossipPeerAllowed(candidate, advertiser) {
  const peer = parsePeer(candidate);
  if (!peer) return '';
  if (peer.protocol === 'https:' && isPublicHost(peer.hostname)) return peer.href;
  if (peer.protocol !== 'http:' || !isLocalHost(peer.hostname)) return '';
  const source = parsePeer(advertiser);
  if (source && source.protocol === 'http:' && isLocalHost(source.hostname)) return peer.href;
  return '';
}

// One peer base URL per line; blank lines and lines starting with # are
// ignored.
export function parseBootstrapLines(text) {
  const peers = [];
  for (const line of String(text).split(/\r?\n/)) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith('#')) continue;
    peers.push(trimmed);
  }
  return peers;
}

// Normalizes and deduplicates --bootstrap values and an optional
// --bootstrap-file.  Operator-supplied bootstrap peers may be HTTP or HTTPS,
// including loopback and LAN addresses for local nodes.
export function loadBootstrapPeers(values = [], file = null) {
  const entries = [];
  for (const value of values) entries.push({ source: '--bootstrap', value });
  if (file) {
    let text;
    try {
      text = fs.readFileSync(file, 'utf8');
    } catch (error) {
      throw new Error(`cannot read bootstrap file ${file}: ${error.message}`);
    }
    for (const value of parseBootstrapLines(text)) entries.push({ source: file, value });
  }
  const peers = [];
  for (const { source, value } of entries) {
    const normalized = normalizePeerUrl(value);
    if (!normalized) throw new Error(`invalid bootstrap peer URL (${source}): ${value}`);
    if (!peers.includes(normalized)) peers.push(normalized);
  }
  return peers;
}
