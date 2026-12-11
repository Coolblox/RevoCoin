import test from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  GENESIS_HASH, INITIAL_SUBSIDY, blockHash, createWallet, hashToDisplay,
} from '../src/core.js';
import { RevoNode } from '../src/node.js';
import { startServer } from '../src/server.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const binary = [
  process.env.REVOCOIN_BIN,
  path.join(root, 'build', 'Release', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin'),
].filter(Boolean).find((candidate) => fs.existsSync(candidate));

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function freePort() {
  const server = net.createServer();
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const { port } = server.address();
  await new Promise((resolve) => server.close(resolve));
  return port;
}

async function waitFor(predicate, message, timeout = 25_000) {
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

async function getJson(url) {
  const response = await fetch(url, { signal: AbortSignal.timeout(3_000) });
  if (!response.ok) throw new Error(`${url} returned ${response.status}`);
  return response.json();
}

test('JavaScript and C++ nodes sync and gossip over HTTP', {
  skip: binary ? false : 'C++ binary not built (run cmake --build build --config Release)',
}, async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  node.mine(alice.address);

  const server = await startServer(node, { port: 0 });
  t.after(() => new Promise((resolve) => server.close(resolve)));
  const javascriptUrl = `http://127.0.0.1:${server.address().port}`;

  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-p2p-'));
  const cppPort = await freePort();
  const child = spawn(binary, [
    'start',
    '--host', '127.0.0.1',
    '--port', String(cppPort),
    '--peer', javascriptUrl,
    '--data', path.join(directory, 'chain.dat'),
  ], { stdio: ['ignore', 'ignore', 'pipe'] });
  let stderr = '';
  child.stderr.on('data', (chunk) => { stderr += chunk.toString(); });
  t.after(async () => {
    if (child.exitCode === null && child.signalCode === null) {
      child.kill();
      await new Promise((resolve) => child.once('exit', resolve));
    }
    fs.rmSync(directory, { recursive: true, force: true });
  });

  const cppUrl = `http://127.0.0.1:${cppPort}`;
  await waitFor(async () => {
    const status = await getJson(`${cppUrl}/status`);
    return status.height === 2;
  }, `C++ node did not import the JavaScript chain${stderr ? ` (${stderr.trim()})` : ''}`);

  let status = await getJson(`${cppUrl}/status`);
  assert.equal(status.genesisDisplay, GENESIS_HASH);
  assert.equal(status.tip, blockHash(node.tip));
  assert.equal(status.tipDisplay, hashToDisplay(blockHash(node.tip)));
  assert.equal(status.readOnly, false);

  // Mining on the C++ node must broaden the JavaScript node through the same
  // POST /blocks gossip the JavaScript node uses.
  const mined = await fetch(`${cppUrl}/mine`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ address: bob.address }),
  });
  assert.equal(mined.status, 201);
  const minedBody = await mined.json();
  assert.equal(minedBody.block.height, 3);

  await waitFor(() => node.height === 3, 'JavaScript node did not receive the C++ block');
  assert.equal(node.balance(bob.address), INITIAL_SUBSIDY);
  assert.equal(node.validateChain(), true);

  status = await getJson(`${cppUrl}/status`);
  assert.equal(status.tip, blockHash(node.tip));
  assert.equal(status.height, node.height);

  // The full chain served by both implementations remains mutually decodable.
  const fromCpp = await getJson(`${cppUrl}/chain`);
  assert.equal(fromCpp.chain.length, 4);
  assert.equal(fromCpp.chain[0].transactions.length, 1);
  assert.equal(blockHash(fromCpp.chain[3]), blockHash(node.tip));
});
