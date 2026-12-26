import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  DEFAULT_HOST,
  DEFAULT_PORT,
  SITE_CSP,
  createSiteServer,
  startSiteServer,
} from '../src/static-site.js';

const repoRoot = fileURLToPath(new URL('..', import.meta.url));
const siteRoot = path.join(repoRoot, 'site');
const cli = path.join(repoRoot, 'src', 'static-site.js');

function request(port, requestPath, { method = 'GET', headers = {} } = {}) {
  return new Promise((resolve, reject) => {
    const req = http.request({ host: '127.0.0.1', port, path: requestPath, method, headers }, (res) => {
      const chunks = [];
      res.on('data', (chunk) => chunks.push(chunk));
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks) }));
    });
    req.on('error', reject);
    req.end();
  });
}

async function withServer(root, run) {
  const started = await startSiteServer({ root, host: '127.0.0.1', port: 0 });
  try {
    await run(started);
  } finally {
    await new Promise((resolve) => started.server.close(resolve));
  }
}

function tempDir(t, prefix = 'revocoin-site-') {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), prefix));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  return directory;
}

test('static site defaults target loopback 8081 and export the strict CSP', () => {
  assert.equal(DEFAULT_HOST, '127.0.0.1');
  assert.equal(DEFAULT_PORT, 8081);
  for (const directive of [
    "default-src 'self'",
    "base-uri 'none'",
    "form-action 'none'",
    "frame-ancestors 'none'",
    "object-src 'none'",
    "script-src 'self'",
    "style-src 'self'",
  ]) {
    assert.ok(SITE_CSP.split('; ').includes(directive), `CSP includes ${directive}`);
  }
  assert.ok(!SITE_CSP.includes('unsafe-inline'));
  assert.ok(!SITE_CSP.includes('unsafe-eval'));
});

test('the site server serves index.html and assets with strict headers', async (t) => {
  await withServer(siteRoot, async ({ server, port, url }) => {
    assert.equal(url, `http://127.0.0.1:${port}/`);
    assert.equal(server.address().address, '127.0.0.1');

    const index = await request(port, '/');
    assert.equal(index.status, 200);
    assert.equal(index.headers['content-type'], 'text/html; charset=utf-8');
    assert.equal(index.headers['content-security-policy'], SITE_CSP);
    assert.equal(index.headers['x-content-type-options'], 'nosniff');
    assert.equal(index.headers['referrer-policy'], 'no-referrer');
    assert.equal(index.headers['cross-origin-opener-policy'], 'same-origin');
    assert.match(index.headers['permissions-policy'], /camera=\(\)/);
    assert.equal(index.headers['cache-control'], 'no-cache');
    assert.equal(index.headers['content-length'], String(index.body.length));
    assert.match(index.body.toString('utf8'), /<title>RevoCoin/);
    assert.ok(!('x-powered-by' in index.headers));

    // Query strings never change which file is served.
    const withQuery = await request(port, '/?utm_source=test');
    assert.equal(withQuery.status, 200);
    assert.deepEqual(withQuery.body, index.body);

    const expectedTypes = new Map([
      ['/styles.css', 'text/css; charset=utf-8'],
      ['/app.js', 'text/javascript; charset=utf-8'],
      ['/favicon.svg', 'image/svg+xml'],
      ['/social-card.png', 'image/png'],
      ['/manifest.webmanifest', 'application/manifest+json; charset=utf-8'],
      ['/robots.txt', 'text/plain; charset=utf-8'],
      ['/sitemap.xml', 'application/xml; charset=utf-8'],
    ]);
    for (const [asset, type] of expectedTypes) {
      const response = await request(port, asset);
      assert.equal(response.status, 200, asset);
      assert.equal(response.headers['content-type'], type, asset);
      assert.equal(response.headers['content-security-policy'], SITE_CSP, asset);
      assert.ok(response.body.length > 0, asset);
      const local = fs.readFileSync(path.join(siteRoot, ...asset.split('/').filter(Boolean)));
      assert.deepEqual(response.body, local, asset);
    }

    const css = await request(port, '/styles.css?v=3');
    assert.equal(css.status, 200);
    assert.equal(css.headers['content-type'], 'text/css; charset=utf-8');
  });
});

test('the mirrored config.js keeps the relay empty for a fully static site', async () => {
  await withServer(siteRoot, async ({ port }) => {
    const response = await request(port, '/config.js');
    assert.equal(response.status, 200);
    assert.equal(response.headers['content-type'], 'text/javascript; charset=utf-8');
    const text = response.body.toString('utf8');
    assert.match(text, /relay:\s*''/);
    assert.doesNotMatch(text, /relay:\s*['"]https?:/);
  });
});

test('HEAD returns headers without a body and errors are plain text', async (t) => {
  await withServer(siteRoot, async ({ port }) => {
    const get = await request(port, '/index.html');
    const head = await request(port, '/index.html', { method: 'HEAD' });
    assert.equal(head.status, 200);
    assert.equal(head.headers['content-length'], String(get.body.length));
    assert.equal(head.headers['content-type'], 'text/html; charset=utf-8');
    assert.equal(head.headers['content-security-policy'], SITE_CSP);
    assert.equal(head.body.length, 0);

    const missingHead = await request(port, '/missing.html', { method: 'HEAD' });
    assert.equal(missingHead.status, 404);
    assert.equal(missingHead.body.length, 0);
    assert.ok(Number(missingHead.headers['content-length']) > 0);

    for (const method of ['POST', 'PUT', 'DELETE', 'PATCH', 'OPTIONS']) {
      const response = await request(port, '/', { method });
      assert.equal(response.status, 405, method);
      assert.equal(response.headers.allow, 'GET, HEAD');
      assert.equal(response.headers['content-type'], 'text/plain; charset=utf-8');
      assert.equal(response.headers['content-security-policy'], SITE_CSP);
      assert.equal(response.body.toString('utf8'), 'Method Not Allowed\n');
    }

    const missing = await request(port, '/does-not-exist.html');
    assert.equal(missing.status, 404);
    assert.equal(missing.headers['content-type'], 'text/plain; charset=utf-8');
    assert.equal(missing.headers['content-security-policy'], SITE_CSP);
    assert.equal(missing.body.toString('utf8'), 'Not Found\n');
  });
});

test('directories redirect once, then 404 without a listing or an index', async () => {
  await withServer(siteRoot, async ({ port }) => {
    const bare = await request(port, '/social');
    assert.equal(bare.status, 301);
    assert.equal(bare.headers.location, '/social/');
    assert.equal(bare.headers['content-security-policy'], SITE_CSP);
    assert.equal(bare.body.length, 0);

    const withQuery = await request(port, '/social?ref=test');
    assert.equal(withQuery.status, 301);
    assert.equal(withQuery.headers.location, '/social/?ref=test');

    const directory = await request(port, '/social/');
    assert.equal(directory.status, 404);
    assert.equal(directory.body.toString('utf8'), 'Not Found\n');
    assert.doesNotMatch(directory.body.toString('utf8'), /avatar-400|banner-1500/);

    const fileWithSlash = await request(port, '/index.html/');
    assert.equal(fileWithSlash.status, 404);
  });
});

test('malformed and traversal requests are rejected and never escape the root', async (t) => {
  const parent = tempDir(t);
  const root = path.join(parent, 'site');
  fs.mkdirSync(root);
  fs.writeFileSync(path.join(root, 'index.html'), '<!doctype html><title>safe root</title>\n');
  fs.writeFileSync(path.join(parent, 'secret.txt'), 'TOP SECRET OUTSIDE ROOT\n');
  fs.writeFileSync(path.join(root, 'blob.bin'), Buffer.from([0, 1, 2, 3]));
  fs.mkdirSync(path.join(root, 'empty'));

  await withServer(root, async ({ port }) => {
    const index = await request(port, '/');
    assert.equal(index.status, 200);
    assert.match(index.body.toString('utf8'), /safe root/);

    const unknownType = await request(port, '/blob.bin');
    assert.equal(unknownType.status, 200);
    assert.equal(unknownType.headers['content-type'], 'application/octet-stream');
    assert.deepEqual(unknownType.body, Buffer.from([0, 1, 2, 3]));

    const badRequests = [
      '/%E0%A4%A',
      '/%ZZ',
      '/..%2fsecret.txt',
      '/..%2Fsecret.txt',
      '/%2e%2e%2fsecret.txt',
      '/..%5csecret.txt',
      '/%2e%2e%5csecret.txt',
      '/sub%2f..%2fsecret.txt',
      '/%00index.html',
      '/C:/Windows/win.ini',
      '/empty/..%2f..%2fsecret.txt',
    ];
    for (const bad of badRequests) {
      const response = await request(port, bad);
      assert.equal(response.status, 400, bad);
      assert.equal(response.headers['content-type'], 'text/plain; charset=utf-8', bad);
      assert.equal(response.body.toString('utf8'), 'Bad Request\n', bad);
      assert.doesNotMatch(response.body.toString('utf8'), /TOP SECRET/, bad);
    }

    // WHATWG URL parsing collapses literal dot segments before routing; such
    // requests can only land on a missing file inside the root, never outside.
    for (const sneaky of ['/../secret.txt', '/%2e%2e/secret.txt', '/..\\secret.txt', '/empty/../../secret.txt']) {
      const response = await request(port, sneaky);
      assert.ok(response.status === 400 || response.status === 404 || response.status === 301, `${sneaky} -> ${response.status}`);
      assert.doesNotMatch(response.body.toString('utf8'), /TOP SECRET/, sneaky);
    }
  });
});

test('symlinks that point outside the site root are not served', async (t) => {
  const parent = tempDir(t);
  const root = path.join(parent, 'site');
  const outside = path.join(parent, 'outside');
  fs.mkdirSync(root);
  fs.mkdirSync(outside);
  fs.writeFileSync(path.join(root, 'index.html'), '<!doctype html><title>inside</title>\n');
  fs.writeFileSync(path.join(outside, 'secret.txt'), 'TOP SECRET OUTSIDE ROOT\n');
  fs.writeFileSync(path.join(outside, 'index.html'), 'TOP SECRET INDEX\n');

  let linked = false;
  try {
    fs.symlinkSync(path.join(outside, 'secret.txt'), path.join(root, 'leak.txt'), 'file');
    fs.symlinkSync(outside, path.join(root, 'leakdir'), 'junction');
    linked = true;
  } catch {
    linked = false;
  }
  if (!linked) {
    t.skip('creating symlinks is not permitted on this machine');
    return;
  }

  await withServer(root, async ({ port }) => {
    const file = await request(port, '/leak.txt');
    assert.equal(file.status, 404);
    assert.doesNotMatch(file.body.toString('utf8'), /TOP SECRET/);

    const directory = await request(port, '/leakdir/');
    assert.equal(directory.status, 404);
    assert.doesNotMatch(directory.body.toString('utf8'), /TOP SECRET/);

    const directoryFile = await request(port, '/leakdir/secret.txt');
    assert.equal(directoryFile.status, 404);
    assert.doesNotMatch(directoryFile.body.toString('utf8'), /TOP SECRET/);

    const redirect = await request(port, '/leakdir');
    assert.equal(redirect.status, 301);
  });
});

test('a site root reached through a Windows 8.3 short path is canonicalized', async (t) => {
  if (process.platform !== 'win32') {
    t.skip('8.3 short paths are a Windows filesystem feature');
    return;
  }
  const parent = tempDir(t);
  const longRoot = path.join(parent, 'revocoin long site directory');
  fs.mkdirSync(longRoot);
  fs.writeFileSync(path.join(longRoot, 'index.html'), '<!doctype html><title>short path root</title>\n');
  fs.writeFileSync(path.join(longRoot, 'blob.bin'), Buffer.from([4, 5, 6]));

  const alias = spawnSync('cmd.exe', ['/d', '/c', `for %I in ("${longRoot}") do @echo %~sI`], {
    encoding: 'utf8',
    windowsVerbatimArguments: true,
  });
  const shortRoot = alias.status === 0 ? alias.stdout.trim() : '';
  if (!shortRoot || shortRoot === longRoot) {
    t.skip('this volume has no 8.3 short-name alias for the test directory');
    return;
  }

  await withServer(shortRoot, async ({ port }) => {
    const index = await request(port, '/');
    assert.equal(index.status, 200);
    assert.match(index.body.toString('utf8'), /short path root/);
    const blob = await request(port, '/blob.bin');
    assert.equal(blob.status, 200);
    assert.deepEqual(blob.body, Buffer.from([4, 5, 6]));
  });
});

test('the server refuses non-loopback hosts, bad ports, and missing roots', async (t) => {
  for (const host of ['0.0.0.0', '::', '192.168.1.10', 'example.com', '']) {
    await assert.rejects(() => startSiteServer({ root: siteRoot, host, port: 0 }), /loopback/);
  }
  for (const port of [-1, 65536, 1.5, Number.NaN, '8081']) {
    await assert.rejects(() => startSiteServer({ root: siteRoot, host: '127.0.0.1', port }), /port/);
  }
  const empty = tempDir(t);
  assert.throws(() => createSiteServer({ root: path.join(empty, 'missing') }), /ENOENT|no such file/i);
  const file = path.join(empty, 'file.txt');
  fs.writeFileSync(file, 'not a directory');
  assert.throws(() => createSiteServer({ root: file }), /not a directory/);
});

test('the CLI prints usage and rejects a non-loopback bind host', () => {
  const help = spawnSync(process.execPath, [cli, '--help'], { encoding: 'utf8' });
  assert.equal(help.status, 0);
  assert.match(help.stdout, /--host 127\.0\.0\.1/);
  assert.match(help.stdout, /--port 8081/);

  const badHost = spawnSync(process.execPath, [cli, '--host', '0.0.0.0', '--port', '0'], { encoding: 'utf8' });
  assert.notEqual(badHost.status, 0);
  assert.match(badHost.stderr, /loopback/);

  const badPort = spawnSync(process.execPath, [cli, '--port', 'abc'], { encoding: 'utf8' });
  assert.notEqual(badPort.status, 0);
  assert.match(badPort.stderr, /port must be an integer/);

  const hugePort = spawnSync(process.execPath, [cli, '--port', '70000'], { encoding: 'utf8' });
  assert.notEqual(hugePort.status, 0);
  assert.match(hugePort.stderr, /port must be an integer/);
});
