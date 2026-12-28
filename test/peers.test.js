import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { blockHash, createWallet, hashToDisplay } from '../src/core.js';
import { RevoNode } from '../src/node.js';
import {
  MAX_DISCOVERED_PEERS,
  gossipPeerAllowed,
  loadBootstrapPeers,
  normalizePeerUrl,
  parseBootstrapLines,
} from '../src/peers.js';
import { startServer } from '../src/server.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const cli = path.join(root, 'src', 'cli.js');

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const close = (server) => new Promise((resolve) => server.close(resolve));
const baseUrl = (server) => `http://127.0.0.1:${server.address().port}`;

async function getJson(url) {
  const response = await fetch(url, { signal: AbortSignal.timeout(5_000) });
  if (!response.ok) throw new Error(`${url} returned ${response.status}`);
  return response.json();
}

async function waitFor(predicate, message, timeout = 15_000) {
  const deadline = Date.now() + timeout;
  let lastError = null;
  while (Date.now() < deadline) {
    try {
      if (await predicate()) return;
    } catch (error) {
      lastError = error;
    }
    await sleep(100);
  }
  throw new Error(`${message}${lastError ? `: ${lastError.message}` : ''}`);
}

test('peer URLs normalize and gossip accepts only public HTTPS or local HTTP from local peers', () => {
  assert.equal(normalizePeerUrl(' https://relay.example/ '), 'https://relay.example');
  assert.equal(normalizePeerUrl('https://Relay.Example:443//'), 'https://relay.example');
  assert.equal(normalizePeerUrl('http://127.0.0.1:28444/'), 'http://127.0.0.1:28444');
  assert.equal(normalizePeerUrl('http://[::1]:28444'), 'http://[::1]:28444');
  for (const bad of [
    'ftp://relay.example', 'https://relay.example/path', 'https://relay.example?x=1',
    'https://user:pass@relay.example', 'https://relay.example#frag', 'relay.example', '', 'not a url',
  ]) {
    assert.equal(normalizePeerUrl(bad), '', bad);
  }

  // Public HTTPS hostnames are accepted from any peer.
  assert.equal(gossipPeerAllowed('https://other.example', 'https://relay.example'), 'https://other.example');
  assert.equal(
    gossipPeerAllowed('https://sub.other.example:8443/', 'http://127.0.0.1:28444'),
    'https://sub.other.example:8443',
  );
  // A public HTTPS peer never introduces HTTP, loopback, LAN, or IP-literal peers.
  for (const candidate of [
    'http://other.example', 'http://127.0.0.1:28444', 'http://localhost:28444', 'https://127.0.0.1',
    'https://localhost', 'https://box.local', 'https://node.internal', 'https://intranet',
    'https://[::1]', 'https://169.254.169.254', 'https://10.0.0.5', 'https://224.0.0.1',
  ]) {
    assert.equal(gossipPeerAllowed(candidate, 'https://relay.example'), '', candidate);
  }

  // Plain-HTTP local candidates are learned only from plain-HTTP local peers.
  const local = 'http://127.0.0.1:28444';
  for (const candidate of [
    'http://127.0.0.1:28445', 'http://localhost:28445', 'http://192.168.1.9:28445',
    'http://10.1.2.3:28445', 'http://172.20.1.1:28445', 'http://[::1]:28445', 'http://node.local:28444',
  ]) {
    assert.equal(gossipPeerAllowed(candidate, local), normalizePeerUrl(candidate), candidate);
  }
  for (const candidate of [
    'http://169.254.169.254:80', 'http://8.8.8.8:80', 'http://example.com', 'https://127.0.0.1:28444',
    'ftp://127.0.0.1:28444', 'http://127.0.0.1:28444/path',
  ]) {
    assert.equal(gossipPeerAllowed(candidate, local), '', candidate);
  }
});

test('bootstrap lists accept flags and files and reject invalid peers', (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-bootstrap-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const file = path.join(directory, 'bootstrap.txt');
  fs.writeFileSync(file, [
    '# seeds',
    '',
    '  https://seed-a.example/  ',
    'http://127.0.0.1:28444',
    'https://seed-a.example',
    'https://seed-b.example',
  ].join('\r\n'));

  assert.deepEqual(
    loadBootstrapPeers(['https://seed-b.example', 'https://seed-c.example/'], file),
    ['https://seed-b.example', 'https://seed-c.example', 'https://seed-a.example', 'http://127.0.0.1:28444'],
  );
  assert.deepEqual(parseBootstrapLines('# only comments\n\n'), []);
  assert.throws(
    () => loadBootstrapPeers([], path.join(directory, 'missing.txt')),
    /cannot read bootstrap file/,
  );
  const badFile = path.join(directory, 'bad.txt');
  fs.writeFileSync(badFile, 'https://ok.example\nhttps://ok.example/path\n');
  assert.throws(() => loadBootstrapPeers([], badFile), /invalid bootstrap peer URL/);
  assert.throws(
    () => loadBootstrapPeers(['ftp://seed.example']),
    /invalid bootstrap peer URL \(--bootstrap\)/,
  );
});

test('the CLI validates bootstrap flags before listening', (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-cli-bootstrap-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const data = path.join(directory, 'node.json');

  const invalid = spawnSync(process.execPath, [
    cli, 'start', '--port', '0', '--data', data, '--bootstrap', 'not-a-url',
  ], { encoding: 'utf8', timeout: 15_000 });
  assert.notEqual(invalid.status, 0);
  assert.match(invalid.stderr, /invalid bootstrap peer URL \(--bootstrap\): not-a-url/);

  const missing = spawnSync(process.execPath, [
    cli, 'start', '--port', '0', '--data', data, '--bootstrap-file', path.join(directory, 'nope.txt'),
  ], { encoding: 'utf8', timeout: 15_000 });
  assert.notEqual(missing.status, 0);
  assert.match(missing.stderr, /cannot read bootstrap file/);

  const help = spawnSync(process.execPath, [cli], { encoding: 'utf8', timeout: 15_000 });
  assert.match(help.stdout, /--bootstrap URL\]\.\.\. \[--bootstrap-file FILE\]/);
  assert.match(help.stdout, /--bootstrap \/ --bootstrap-file seed peer discovery/);
});

test('address gossip discovers peers from bootstrap seeds and broadcasts to them', async (t) => {
  const alice = createWallet();
  const origin = new RevoNode();
  origin.mine(alice.address);
  origin.mine(alice.address);
  const originServer = await startServer(origin, { port: 0 });
  t.after(() => close(originServer));

  // The middle node has the origin as a configured peer, so its GET /api/peers
  // names the origin.  It never learns anything from the discovery node.
  const middle = new RevoNode();
  const middleServer = await startServer(middle, { port: 0, peers: [baseUrl(originServer)] });
  t.after(() => close(middleServer));

  // The discovery node is seeded only with the middle node and must reach the
  // origin through address gossip.
  const discovery = new RevoNode();
  const discoveryServer = await startServer(discovery, {
    port: 0,
    bootstrapPeers: [baseUrl(middleServer)],
  });
  t.after(() => close(discoveryServer));

  await discoveryServer.syncPeers();
  await waitFor(() => discovery.height === 2, 'discovery node did not sync the gossip-learned peer');

  const listed = await getJson(`${baseUrl(discoveryServer)}/api/peers`);
  assert.equal(listed.configured, 1);
  assert.equal(listed.discovered, 1);
  assert.deepEqual(listed.peers, [baseUrl(middleServer), baseUrl(originServer)]);

  const middleListed = await getJson(`${baseUrl(middleServer)}/api/peers`);
  assert.equal(middleListed.configured, 1);
  assert.equal(middleListed.discovered, 0);
  assert.deepEqual(middleListed.peers, [baseUrl(originServer)]);
  assert.equal(discovery.validateChain(), true);

  // Broadcasts include learned peers, not only configured and bootstrap ones.
  const mined = await fetch(`${baseUrl(discoveryServer)}/mine`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ address: alice.address }),
    signal: AbortSignal.timeout(10_000),
  });
  assert.equal(mined.status, 201);
  await waitFor(() => origin.height === 3, 'block broadcast did not reach the gossip-learned peer');
});

test('address gossip rejects unsafe candidates, deduplicates, and caps learned peers', async (t) => {
  const node = new RevoNode();
  const learned = Array.from({ length: 12 }, (_, index) => `http://127.0.0.1:${31000 + index}`);
  const candidates = [
    'https://127.0.0.1:443',
    'http://169.254.169.254:80',
    'http://example.com',
    'https://localhost',
    'https://[::1]',
    'not a peer url',
    42,
    learned[0],
    learned[0],
    ...learned.slice(1),
  ];
  const tip = blockHash(node.tip);
  const peer = http.createServer((request, response) => {
    const pathname = new URL(request.url, 'http://127.0.0.1').pathname;
    const send = (status, body) => {
      response.writeHead(status, { 'content-type': 'application/json' });
      response.end(JSON.stringify(body));
    };
    if (pathname === '/status') {
      return send(200, { height: 0, tip, tipDisplay: hashToDisplay(tip), mempool: 0 });
    }
    if (pathname === '/api/peers') return send(200, { peers: candidates });
    return send(404, { error: 'not found' });
  });
  await new Promise((resolve) => peer.listen(0, '127.0.0.1', resolve));
  t.after(() => close(peer));
  const peerUrl = `http://127.0.0.1:${peer.address().port}`;

  const local = new RevoNode();
  const server = await startServer(local, { port: 0, bootstrapPeers: [peerUrl] });
  t.after(() => close(server));
  await server.syncPeers();

  const listed = await getJson(`${baseUrl(server)}/api/peers`);
  assert.equal(listed.configured, 1);
  assert.equal(listed.discovered, MAX_DISCOVERED_PEERS);
  assert.deepEqual(listed.peers, [peerUrl, ...learned.slice(0, MAX_DISCOVERED_PEERS)]);
});
