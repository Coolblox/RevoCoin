#!/usr/bin/env node
// Zero-dependency static file server for the project site in site/.
//
// The site is plain HTML, CSS, and JavaScript.  This server exists so the same
// files can be mirrored on loopback (default 127.0.0.1:8081) behind an
// outbound tunnel without exposing a writable node or adding a third-party web
// server.  It serves GET and HEAD only, applies the site's strict CSP as an
// HTTP header as well as the in-page meta tag, and never lists directories.
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
export const DEFAULT_SITE_ROOT = path.resolve(here, '..', 'site');
export const DEFAULT_HOST = '127.0.0.1';
export const DEFAULT_PORT = 8081;
export const SITE_CSP = [
  "default-src 'self'",
  "base-uri 'none'",
  "form-action 'none'",
  "frame-ancestors 'none'",
  "object-src 'none'",
  "script-src 'self'",
  "style-src 'self'",
  "img-src 'self' data:",
  "connect-src 'self' https: http://127.0.0.1:* http://localhost:*",
].join('; ');

const MIME_TYPES = new Map(Object.entries({
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.webmanifest': 'application/manifest+json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.txt': 'text/plain; charset=utf-8',
  '.xml': 'application/xml; charset=utf-8',
  '.webp': 'image/webp',
  '.woff2': 'font/woff2',
}));

const COMMON_HEADERS = {
  'content-security-policy': SITE_CSP,
  'cross-origin-opener-policy': 'same-origin',
  'permissions-policy': 'camera=(), geolocation=(), microphone=()',
  'referrer-policy': 'no-referrer',
  'x-content-type-options': 'nosniff',
};

function isLoopbackHost(host) {
  return host === '127.0.0.1' || host === '::1' || host === 'localhost';
}

function sendText(response, status, text, extraHeaders = {}, head = false) {
  const body = Buffer.from(text, 'utf8');
  response.writeHead(status, {
    ...COMMON_HEADERS,
    'cache-control': 'no-store',
    'content-type': 'text/plain; charset=utf-8',
    'content-length': String(body.length),
    ...extraHeaders,
  });
  response.end(head ? undefined : body);
}

function withinRoot(root, candidate) {
  const prefix = root.endsWith(path.sep) ? root : root + path.sep;
  return candidate === root || candidate.startsWith(prefix);
}

// Maps a URL pathname to a file under root.  Encoded separators, backslashes,
// NUL bytes, and traversal segments are rejected before touching the disk.
function resolveRequestPath(rootReal, pathname) {
  if (/%2f|%5c/i.test(pathname)) return { status: 400 };
  let decoded;
  try {
    decoded = decodeURIComponent(pathname);
  } catch {
    return { status: 400 };
  }
  if (decoded.includes('\0') || decoded.includes('\\')) return { status: 400 };
  const trailingSlash = decoded.endsWith('/');
  const segments = decoded.split('/').filter((segment) => segment !== '');
  if (segments.some((segment) => segment === '.' || segment === '..' || segment.includes(':'))) {
    return { status: 400 };
  }
  if (segments.length === 0) {
    return { file: path.join(rootReal, 'index.html'), trailingSlash: true };
  }
  let candidate = path.resolve(rootReal, ...segments);
  if (!withinRoot(rootReal, candidate)) return { status: 400 };
  if (trailingSlash) candidate = path.join(candidate, 'index.html');
  return { file: candidate, trailingSlash };
}

async function handleRequest(request, response, rootReal) {
  const head = request.method === 'HEAD';
  if (request.method !== 'GET' && request.method !== 'HEAD') {
    sendText(response, 405, 'Method Not Allowed\n', { allow: 'GET, HEAD' }, head);
    return;
  }

  let url;
  try {
    url = new URL(request.url ?? '/', 'http://127.0.0.1');
  } catch {
    sendText(response, 400, 'Bad Request\n', {}, head);
    return;
  }

  const resolved = resolveRequestPath(rootReal, url.pathname);
  if (resolved.status) {
    sendText(response, resolved.status, resolved.status === 400 ? 'Bad Request\n' : 'Not Found\n', {}, head);
    return;
  }

  let file = resolved.file;
  let info;
  try {
    info = await fs.promises.stat(file);
    if (info.isDirectory()) {
      // Directories are only served through a trailing slash and index.html;
      // there is no generated listing.
      if (!resolved.trailingSlash) {
        response.writeHead(301, {
          ...COMMON_HEADERS,
          location: `${url.pathname}/${url.search}`,
          'cache-control': 'no-store',
          'content-length': '0',
        });
        response.end();
        return;
      }
      file = path.join(file, 'index.html');
      info = await fs.promises.stat(file);
    }
    if (!info.isFile()) {
      sendText(response, 404, 'Not Found\n', {}, head);
      return;
    }
    // Refuse symlinks that point outside the site directory.
    const realFile = await fs.promises.realpath(file);
    if (!withinRoot(rootReal, realFile)) {
      sendText(response, 404, 'Not Found\n', {}, head);
      return;
    }
    file = realFile;
  } catch {
    sendText(response, 404, 'Not Found\n', {}, head);
    return;
  }

  const body = await fs.promises.readFile(file);
  const type = MIME_TYPES.get(path.extname(file).toLowerCase()) ?? 'application/octet-stream';
  response.writeHead(200, {
    ...COMMON_HEADERS,
    'cache-control': 'no-cache',
    'content-type': type,
    'content-length': String(body.length),
  });
  response.end(head ? undefined : body);
}

export function createSiteServer({ root = DEFAULT_SITE_ROOT } = {}) {
  const rootPath = path.resolve(root);
  // Resolve through the native realpath used by fs.promises.realpath below, so
  // Windows 8.3 short names expand to the same long path at request time.
  const rootReal = fs.realpathSync.native(rootPath);
  if (!fs.statSync(rootReal).isDirectory()) throw new Error(`site root is not a directory: ${rootPath}`);
  return http.createServer((request, response) => {
    handleRequest(request, response, rootReal).catch(() => {
      if (!response.headersSent) sendText(response, 500, 'Internal Server Error\n');
      else response.destroy();
    });
  });
}

export function startSiteServer({ root = DEFAULT_SITE_ROOT, host = DEFAULT_HOST, port = DEFAULT_PORT } = {}) {
  if (!isLoopbackHost(host)) {
    return Promise.reject(new Error('the static site server must bind to a loopback address'));
  }
  if (!Number.isInteger(port) || port < 0 || port > 65535) {
    return Promise.reject(new Error('port must be an integer between 0 and 65535'));
  }
  const server = createSiteServer({ root });
  return new Promise((resolve, reject) => {
    const onError = (error) => {
      server.removeListener('listening', onListening);
      reject(error);
    };
    const onListening = () => {
      server.removeListener('error', onError);
      const address = server.address();
      resolve({
        server,
        host,
        port: address.port,
        url: `http://${host === '::1' ? '[::1]' : host}:${address.port}/`,
      });
    };
    server.once('error', onError);
    server.once('listening', onListening);
    server.listen(port, host);
  });
}

function argumentValue(args, name, fallback) {
  const index = args.indexOf(name);
  if (index < 0) return fallback;
  if (index + 1 >= args.length) throw new Error(`${name} needs a value`);
  return args[index + 1];
}

async function main() {
  const args = process.argv.slice(2);
  if (args.includes('--help') || args.includes('-h')) {
    process.stdout.write(
      'Usage: node src/static-site.js [--root DIR] [--host 127.0.0.1] [--port 8081]\n' +
      'Serves the static RevoCoin site on a loopback address (GET and HEAD only).\n',
    );
    return;
  }
  const root = argumentValue(args, '--root', DEFAULT_SITE_ROOT);
  const host = argumentValue(args, '--host', DEFAULT_HOST);
  const portText = argumentValue(args, '--port', String(DEFAULT_PORT));
  if (!/^\d+$/.test(portText)) throw new Error('port must be an integer between 0 and 65535');
  const port = Number(portText);
  const started = await startSiteServer({ root, host, port });
  process.stdout.write(`RevoCoin static site: ${started.url} (root: ${path.resolve(root)})\n`);
  const shutdown = () => {
    started.server.close(() => process.exit(0));
    setTimeout(() => process.exit(0), 2000).unref();
  };
  process.on('SIGINT', shutdown);
  process.on('SIGTERM', shutdown);
}

function isMainModule() {
  const entry = process.argv[1];
  if (!entry) return false;
  const current = fileURLToPath(import.meta.url);
  const left = path.resolve(entry);
  const right = path.resolve(current);
  return process.platform === 'win32' ? left.toLowerCase() === right.toLowerCase() : left === right;
}

if (isMainModule()) {
  main().catch((error) => {
    process.stderr.write(`static site server: ${error.message}\n`);
    process.exit(1);
  });
}
