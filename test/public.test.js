import test from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  COINBASE_MATURITY, GENESIS_HASH, INITIAL_SUBSIDY, blockHash, createWallet,
  hashToDisplay, signTransaction, txIdDisplay,
} from '../src/core.js';
import { mineRemote } from '../src/miner.js';
import { RevoNode } from '../src/node.js';
import { startServer } from '../src/server.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const cli = path.join(root, 'src', 'cli.js');
const binary = [
  process.env.REVOCOIN_BIN,
  path.join(root, 'build', 'Release', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin'),
].filter(Boolean).find((candidate) => fs.existsSync(candidate));

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const close = (server) => new Promise((resolve) => server.close(resolve));
const baseUrl = (server) => `http://127.0.0.1:${server.address().port}`;

async function getJson(url) {
  const response = await fetch(url, { signal: AbortSignal.timeout(5_000) });
  if (!response.ok) throw new Error(`${url} returned ${response.status}`);
  return response.json();
}

async function postJson(url, body, headers = {}) {
  return fetch(url, {
    method: 'POST',
    headers: { 'content-type': 'application/json', ...headers },
    body: JSON.stringify(body),
    signal: AbortSignal.timeout(10_000),
  });
}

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

async function run(command, arguments_, options = {}) {
  const child = spawn(command, arguments_, { stdio: ['ignore', 'pipe', 'pipe'], ...options });
  let stdout = '';
  let stderr = '';
  child.stdout.on('data', (chunk) => { stdout += chunk.toString(); });
  child.stderr.on('data', (chunk) => { stderr += chunk.toString(); });
  const code = await new Promise((resolve) => child.once('exit', resolve));
  return { code, stdout, stderr };
}

test('a public relay accepts blocks and validates transactions but not mining', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    requestRateLimit: 0,
    blockRateLimit: 0,
    txRateLimit: 0,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  const health = await getJson(`${base}/health`);
  assert.equal(health.mode, 'public');
  assert.equal(health.public, true);
  assert.equal(health.readOnly, false);

  // A static explorer on another origin can read status without credentials.
  let response = await fetch(`${base}/status`);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.equal(response.headers.get('cache-control'), 'no-store');

  response = await postJson(`${base}/mine`, { address: alice.address });
  assert.equal(response.status, 403, 'mining should stay local to the miner');
  assert.equal(response.headers.get('access-control-allow-origin'), null,
    'mutations must not expose a cross-origin read');
  assert.match((await response.json()).error, /local-only/);

  // Transactions are accepted, so an invalid one is validated and rejected
  // with 400 instead of being disabled at the route.
  response = await postJson(`${base}/transactions`, {});
  assert.equal(response.status, 400);
  assert.equal(response.headers.get('access-control-allow-origin'), null,
    'mutations must not expose a cross-origin read');
  assert.equal(node.mempool.size, 0);

  const home = await (await fetch(`${base}/`)).text();
  assert.match(home, /Public relay/);
  assert.match(home, /POST \/transactions/);
  assert.doesNotMatch(home, /Public block relay|The only mutation|only validated blocks/);

  // A miner builds the block locally.  The relay only sees the finished block.
  const source = new RevoNode();
  const block = source.mine(alice.address);
  response = await postJson(`${base}/blocks`, block);
  assert.equal(response.status, 201);
  assert.equal(response.headers.get('revocoin-active-chain'), 'true');
  assert.equal(node.height, 1);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY);
  assert.equal(node.validateChain(), true);

  // Retrying an accepted block is idempotent, so a timed-out miner can safely
  // send it again.
  response = await postJson(`${base}/blocks`, block);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('revocoin-active-chain'), 'true');
  assert.equal((await response.json()).known, true);
  assert.equal(node.height, 1);

  // A competing block for the same height is stale.  Relays answer 409 so the
  // miner knows to fetch the new tip and try again, and report that the block
  // is not on the active chain.
  const staleSource = new RevoNode();
  const bob = createWallet();
  const staleBlock = staleSource.mine(bob.address);
  response = await postJson(`${base}/blocks`, staleBlock);
  assert.equal(response.status, 409);
  assert.equal(response.headers.get('revocoin-active-chain'), 'false');
  assert.match((await response.json()).error, /does not extend the best chain/);
  assert.equal(node.height, 1);

  response = await postJson(`${base}/blocks`, { height: 99 });
  assert.equal(response.status, 400);
  assert.equal(response.headers.get('revocoin-active-chain'), null);
  assert.equal(node.height, 1);

  // Extending the accepted block keeps it on the active chain.  Resubmitting
  // that older active block reports known=true and active=true.
  const next = source.mine(bob.address);
  response = await postJson(`${base}/blocks`, next);
  assert.equal(response.status, 201);
  assert.equal(response.headers.get('revocoin-active-chain'), 'true');
  assert.equal(node.height, 2);
  response = await postJson(`${base}/blocks`, block);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('revocoin-active-chain'), 'true');
  assert.equal((await response.json()).known, true);
  assert.equal(node.height, 2);
});

test('a public relay accepts signed transactions with a separate rate limit', async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  for (let height = 0; height <= COINBASE_MATURITY; height += 1) node.mine(alice.address);

  const coin = node.getUtxos(alice.address).find((candidate) => {
    const spendHeight = node.height + 1;
    return !candidate.coinbase || (spendHeight >= candidate.height &&
      spendHeight - candidate.height >= COINBASE_MATURITY);
  });
  assert.ok(coin, 'mature coin not found');
  const transaction = signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{
      txId: coin.txId,
      outputIndex: coin.outputIndex,
      publicKey: alice.publicKey,
      signature: '',
    }],
    outputs: [{ address: bob.address, amount: 1_000_000 }],
  }, alice.privateKey);

  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    trustProxy: true,
    requestRateLimit: 0,
    blockRateLimit: 1,
    txRateLimit: 6, // burst 3: invalid, valid and duplicate use one each
  });
  t.after(() => close(server));
  const base = baseUrl(server);
  const client = '203.0.113.10';
  const submitTx = (body, ip = client) => postJson(`${base}/transactions`, body, { 'x-forwarded-for': ip });

  let response = await submitTx({});
  assert.equal(response.status, 400);
  assert.equal(response.headers.get('access-control-allow-origin'), null);

  response = await submitTx(transaction);
  assert.equal(response.status, 201);
  assert.equal(response.headers.get('access-control-allow-origin'), null);
  const accepted = await response.json();
  assert.equal(accepted.txIdDisplay, txIdDisplay(transaction));
  assert.equal(node.mempool.size, 1);
  assert.equal(node.mempool.has(accepted.txId), true);

  // The relay reports the pending-spent coin as locked, not spendable.
  let summary = await getJson(`${base}/balance/${alice.address}`);
  assert.equal(summary.balance, 101 * INITIAL_SUBSIDY);
  assert.equal(summary.spendable, INITIAL_SUBSIDY);
  assert.equal(summary.pendingLocked, coin.amount);
  assert.equal(summary.immature, 99 * INITIAL_SUBSIDY);
  const relayUtxos = await getJson(`${base}/utxos/${alice.address}`);
  assert.equal(relayUtxos.length, 101);
  const locked = relayUtxos.filter((entry) => entry.pendingSpent);
  assert.equal(locked.length, 1);
  assert.equal(locked[0].txId, coin.txId);
  assert.equal(locked[0].outputIndex, coin.outputIndex);

  response = await submitTx(transaction);
  assert.equal(response.status, 400);
  assert.match((await response.json()).error, /already known/);

  response = await submitTx(transaction);
  assert.equal(response.status, 429);
  assert.ok(Number(response.headers.get('retry-after')) >= 1);
  assert.match((await response.json()).error, /transaction submission rate limit/);

  // Transaction submissions use their own bucket: a block from the same client
  // is still validated instead of rate limited, and another client has a full
  // transaction bucket.
  response = await postJson(`${base}/blocks`, {}, { 'x-forwarded-for': client });
  assert.equal(response.status, 400);
  response = await submitTx({}, '203.0.113.11');
  assert.equal(response.status, 400);
});

test('the remote miner fetches the chain, mines locally, and submits blocks', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    requestRateLimit: 0,
    blockRateLimit: 0,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  const accepted = [];
  const progress = [];
  const blocks = await mineRemote({
    node: base,
    address: alice.address,
    blocks: 2,
    onProgress: (tries, info) => progress.push({ tries, ...info }),
    onMined: (block) => accepted.push(block.height),
  });

  assert.equal(blocks.length, 2);
  assert.deepEqual(accepted, [1, 2]);
  for (const blockNumber of [1, 2]) {
    const forBlock = progress.filter((entry) => entry.block === blockNumber);
    assert.ok(forBlock.length >= 2, 'remote miner should announce and finish each attempt');
    assert.equal(forBlock[0].tries, 0);
    assert.equal(forBlock[0].blocks, 2);
    assert.equal(forBlock[0].height, blockNumber);
    assert.equal(forBlock[0].attempt, 1);
    assert.equal(forBlock.at(-1).tries, blocks[blockNumber - 1].nonce + 1);
    for (const entry of forBlock.slice(1, -1)) assert.equal(entry.tries % 8_192, 0);
  }
  assert.equal(node.height, 2);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY * 2);
  assert.equal(node.validateChain(), true);

  const state = await getJson(`${base}/chain`);
  assert.equal(state.chain.length, 3);
  assert.equal(hashToDisplay(blockHash(state.chain[0])), GENESIS_HASH);
  assert.equal(blockHash(state.chain[2]), blockHash(node.tip));
});

test('the remote miner carries a local wallet mempool onto the relay tip', async (t) => {
  const miner = createWallet();
  const recipient = createWallet();
  const local = new RevoNode();
  for (let height = 0; height <= COINBASE_MATURITY; height += 1) local.mine(miner.address);

  const coin = local.getUtxos(miner.address).find((candidate) => !candidate.coinbase ||
    (local.height + 1 >= candidate.height &&
      local.height + 1 - candidate.height >= COINBASE_MATURITY));
  assert.ok(coin, 'mature coin not found');
  const transaction = signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{
      txId: coin.txId,
      outputIndex: coin.outputIndex,
      publicKey: miner.publicKey,
      signature: '',
    }],
    outputs: [{ address: recipient.address, amount: 1_000_000 }],
  }, miner.privateKey);
  local.addTransaction(transaction);

  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-miner-'));
  const file = path.join(directory, 'local.json');
  fs.writeFileSync(file, JSON.stringify(local.toJSON(), null, 2));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));

  // The relay knows the chain but not the local wallet's pending payment.
  const relay = new RevoNode({ chain: local.chain });
  const server = await startServer(relay, {
    port: 0,
    publicMode: true,
    requestRateLimit: 0,
    blockRateLimit: 0,
  });
  t.after(() => close(server));

  await mineRemote({
    node: baseUrl(server),
    address: miner.address,
    blocks: 1,
    dataFile: file,
  });

  assert.equal(relay.height, COINBASE_MATURITY + 2);
  assert.equal(relay.balance(recipient.address), 1_000_000);
  assert.equal(relay.tip.transactions.length, 2);
  const saved = JSON.parse(fs.readFileSync(file, 'utf8'));
  assert.equal(saved.chain.length, relay.chain.length);
  assert.equal(saved.mempool.length, 0);
});

test('public block submissions are rate limited per client and trust proxy headers', async (t) => {
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    trustProxy: true,
    requestRateLimit: 0,
    blockRateLimit: 1,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  const submit = (address) => postJson(`${base}/blocks`, {}, { 'x-forwarded-for': address });

  let response = await submit('203.0.113.5');
  assert.equal(response.status, 400);
  response = await submit('203.0.113.5');
  assert.equal(response.status, 429);
  assert.ok(Number(response.headers.get('retry-after')) >= 1);
  const limited = await response.json();
  assert.match(limited.error, /rate limit/);

  // A different forwarded client has its own bucket.
  response = await submit('203.0.113.6');
  assert.equal(response.status, 400);
});

test('public reads are rate limited per client and honor Cloudflare headers', async (t) => {
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    trustProxy: true,
    requestRateLimit: 1,
    blockRateLimit: 0,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  let response = await fetch(`${base}/health`, { headers: { 'cf-connecting-ip': '198.51.100.7' } });
  assert.equal(response.status, 200);
  response = await fetch(`${base}/health`, { headers: { 'cf-connecting-ip': '198.51.100.7' } });
  assert.equal(response.status, 429);

  response = await fetch(`${base}/health`, { headers: { 'cf-connecting-ip': '198.51.100.8' } });
  assert.equal(response.status, 200);
});

test('the CLI remote miner submits a block to a public relay', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    requestRateLimit: 0,
    blockRateLimit: 0,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  const result = await run(process.execPath, [
    cli, 'mine', '--node', base, '--address', alice.address, '--blocks', '1',
  ]);
  assert.equal(result.code, 0, result.stderr);
  assert.match(result.stdout, /Mined 1:/);
  assert.match(result.stdout, /Accepted 1 block\(s\)/);
  assert.equal(node.height, 1);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY);
});

test('the CLI miners print live hash progress to stderr on demand', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const server = await startServer(node, {
    port: 0,
    publicMode: true,
    requestRateLimit: 0,
    blockRateLimit: 0,
  });
  t.after(() => close(server));
  const base = baseUrl(server);

  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-progress-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const chainFile = path.join(directory, 'chain.json');
  const rate = String.raw`[\d.]+ (?:H\/s|kH\/s|MH\/s)`;

  // Remote mode: start and accepted lines stay on stdout; progress goes to stderr.
  // Progress is throttled, so a block that finishes inside the 1 ms interval can
  // stay silent; over five blocks at least one line is written in practice.
  const blocks = 5;
  const remote = await run(process.execPath, [
    cli, 'mine', '--node', base, '--address', alice.address, '--blocks', String(blocks), '--progress-interval', '0.001',
  ]);
  assert.equal(remote.code, 0, remote.stderr);
  assert.match(remote.stdout, /Mining 5 block\(s\) against/);
  assert.match(remote.stdout, /Mined 1:/);
  assert.match(remote.stdout, /Mined 5:/);
  assert.match(remote.stdout, /Accepted 5 block\(s\)/);
  assert.doesNotMatch(remote.stdout, /hashes tried/);
  assert.match(remote.stderr, new RegExp(`Mining block [1-5] of 5: height [1-5], [\\d,]+ hashes tried, ${rate}`));

  // Local mode: same stderr progress and the chain file still saves normally.
  const local = await run(process.execPath, [
    cli, 'mine', '--address', alice.address, '--blocks', String(blocks), '--data', chainFile, '--progress-interval', '0.001',
  ]);
  assert.equal(local.code, 0, local.stderr);
  assert.match(local.stdout, /Mined 1:/);
  assert.match(local.stdout, /Mined 5:/);
  assert.match(local.stdout, /Saved chain to .* at height 5/);
  assert.doesNotMatch(local.stdout, /hashes tried/);
  assert.match(local.stderr, new RegExp(`Mining block [1-5] of 5: height [1-5], [\\d,]+ hashes tried, ${rate}`));
  const saved = JSON.parse(fs.readFileSync(chainFile, 'utf8'));
  assert.equal(saved.chain.length, 6);

  // Interval 0 disables progress entirely.
  const silent = await run(process.execPath, [
    cli, 'mine', '--node', base, '--address', alice.address, '--blocks', '1', '--progress-interval', '0',
  ]);
  assert.equal(silent.code, 0, silent.stderr);
  assert.equal(silent.stderr, '');
  assert.match(silent.stdout, /Mined 6:/);
});

test('the C++ CLI prints live hash progress from local and remote mining', {
  skip: binary ? false : 'C++ binary not built (run cmake --build build --config Release)',
}, async (t) => {
  const alice = createWallet();
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-cpp-progress-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const chainFile = path.join(directory, 'chain.dat');
  const rate = String.raw`[\d.]+ (?:H\/s|kH\/s|MH\/s)`;

  // A fast C++ block can finish inside the 1 ms throttle window, so keep the
  // quiet case out of the assertion by mining several blocks and accepting any
  // progress line.
  const blocks = 5;
  const local = await run(binary, [
    'mine', '--address', alice.address, '--blocks', String(blocks), '--data', chainFile, '--progress-interval', '0.001',
  ]);
  assert.equal(local.code, 0, local.stderr);
  assert.match(local.stdout, /Mined 1:/);
  assert.match(local.stdout, /Mined 5:/);
  assert.doesNotMatch(local.stdout, /hashes tried/);
  assert.match(local.stderr, new RegExp(`Mining block [1-5] of 5: height [1-5], [\\d,]+ hashes tried, ${rate}`));

  const silent = await run(binary, [
    'mine', '--address', alice.address, '--blocks', '1', '--data', chainFile, '--progress-interval', '0',
  ]);
  assert.equal(silent.code, 0, silent.stderr);
  assert.equal(silent.stderr, '');
  assert.match(silent.stdout, /Mined 6:/);
});

test('the C++ public relay accepts transactions, blocks, and remote mining', {
  skip: binary ? false : 'C++ binary not built (run cmake --build build --config Release)',
}, async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const carol = createWallet();
  const node = new RevoNode();
  const baseHeight = COINBASE_MATURITY + 1;
  for (let height = 0; height < baseHeight; height += 1) node.mine(alice.address);

  const javascript = await startServer(node, { port: 0 });
  t.after(() => close(javascript));
  const javascriptUrl = baseUrl(javascript);

  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-public-'));
  const cppPort = await freePort();
  const child = spawn(binary, [
    'start',
    '--host', '127.0.0.1',
    '--port', String(cppPort),
    '--peer', javascriptUrl,
    '--public',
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
    return status.height === baseHeight && status.public === true;
  }, `C++ public relay did not sync${stderr ? ` (${stderr.trim()})` : ''}`);

  let response = await fetch(`${cppUrl}/status`);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.equal(response.headers.get('cache-control'), 'no-store');

  response = await postJson(`${cppUrl}/mine`, { address: bob.address });
  assert.equal(response.status, 403, 'C++ public relay must reject POST /mine');
  assert.equal(response.headers.get('access-control-allow-origin'), null);
  response = await postJson(`${cppUrl}/transactions`, {});
  assert.equal(response.status, 400, 'C++ public relay must validate POST /transactions');
  assert.equal(response.headers.get('access-control-allow-origin'), null);

  const coin = node.getUtxos(alice.address).find((candidate) => {
    const spendHeight = node.height + 1;
    return !candidate.coinbase || (spendHeight >= candidate.height &&
      spendHeight - candidate.height >= COINBASE_MATURITY);
  });
  assert.ok(coin, 'mature coin not found');
  const transaction = signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{
      txId: coin.txId,
      outputIndex: coin.outputIndex,
      publicKey: alice.publicKey,
      signature: '',
    }],
    outputs: [{ address: bob.address, amount: 1_000_000 }],
  }, alice.privateKey);
  response = await postJson(`${cppUrl}/transactions`, transaction);
  assert.equal(response.status, 201, 'C++ public relay must accept a valid signed transaction');
  assert.equal(response.headers.get('access-control-allow-origin'), null);
  const accepted = await response.json();
  assert.equal(accepted.txIdDisplay, txIdDisplay(transaction));
  await waitFor(async () => (await getJson(`${cppUrl}/mempool`)).length === 1,
    'C++ public relay did not keep the accepted transaction');
  await waitFor(() => node.mempool.size === 1,
    'JavaScript peer did not receive the transaction broadcast by the C++ relay');

  // C++ relay balance and UTXO endpoints report the same pending lock.
  const cppSummary = await getJson(`${cppUrl}/balance/${alice.address}`);
  assert.equal(cppSummary.balance, baseHeight * INITIAL_SUBSIDY);
  assert.equal(cppSummary.spendable, INITIAL_SUBSIDY);
  assert.equal(cppSummary.pendingLocked, coin.amount);
  assert.equal(cppSummary.immature, (baseHeight - 2) * INITIAL_SUBSIDY);
  const cppUtxos = await getJson(`${cppUrl}/utxos/${alice.address}`);
  assert.equal(cppUtxos.length, baseHeight);
  const cppLocked = cppUtxos.filter((entry) => entry.pendingSpent);
  assert.equal(cppLocked.length, 1);
  assert.equal(cppLocked[0].txId, coin.txId);
  assert.equal(cppLocked[0].outputIndex, coin.outputIndex);

  const block = node.mine(alice.address);
  response = await postJson(`${cppUrl}/blocks`, block);
  assert.equal(response.status, 201);
  await waitFor(async () => (await getJson(`${cppUrl}/status`)).height === baseHeight + 1,
    'C++ public relay did not accept the submitted block');
  assert.equal((await getJson(`${cppUrl}/mempool`)).length, 0);
  assert.equal(node.balance(bob.address), 1_000_000);

  const blocks = 5;
  const mined = await run(binary, [
    'mine', '--node', cppUrl, '--address', carol.address, '--blocks', String(blocks), '--progress-interval', '0.001',
  ]);
  assert.equal(mined.code, 0, mined.stderr);
  assert.match(mined.stdout, /Accepted 5 block\(s\)/);
  assert.doesNotMatch(mined.stdout, /hashes tried/);
  assert.match(mined.stderr, new RegExp(
    `Mining block [1-5] of 5: height 10[3-7], [\\d,]+ hashes tried, [\\d.]+ (?:H\\/s|kH\\/s|MH\\/s)`,
  ));

  await waitFor(async () => (await getJson(`${cppUrl}/status`)).height === baseHeight + 6,
    'C++ remote miner did not submit blocks');
  await waitFor(() => node.height === baseHeight + 6,
    'JavaScript peer did not receive the C++ blocks');
  assert.equal(node.balance(carol.address), blocks * INITIAL_SUBSIDY);
});

test('read-only and public modes cannot be combined', () => {
  assert.throws(
    () => startServer(new RevoNode(), { port: 0, readOnly: true, publicMode: true }),
    /mutually exclusive/,
  );
});

test('read-only mode still rejects block submissions', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const server = await startServer(node, { port: 0, readOnly: true });
  t.after(() => close(server));

  const source = new RevoNode();
  const block = source.mine(alice.address);
  const response = await postJson(`${baseUrl(server)}/blocks`, block);
  assert.equal(response.status, 403);
  assert.equal(node.height, 0);
});
