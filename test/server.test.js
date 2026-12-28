import test from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';

import {
  COINBASE_MATURITY, INITIAL_SUBSIDY, MAX_MONEY, blockHash, createWallet,
  hashToDisplay, parseAmount, signTransaction, txIdDisplay,
} from '../src/core.js';
import { RevoNode } from '../src/node.js';
import { startServer } from '../src/server.js';

const close = (server) => new Promise((resolve) => server.close(resolve));
const baseUrl = (server) => `http://127.0.0.1:${server.address().port}`;

// A tiny in-process peer that serves the same read endpoints as a relay so
// tests can observe which requests incremental sync actually makes.
async function fakePeer(chainFor, { legacyBlocks = false } = {}) {
  const requests = [];
  const server = http.createServer((request, response) => {
    const url = new URL(request.url, 'http://127.0.0.1');
    requests.push(`${url.pathname}${url.search}`);
    const chain = chainFor();
    const tip = chain.at(-1);
    const tipHash = blockHash(tip);
    const send = (status, body) => {
      response.writeHead(status, { 'content-type': 'application/json' });
      response.end(JSON.stringify(body));
    };
    if (url.pathname === '/status') {
      return send(200, {
        height: chain.length - 1, tip: tipHash, tipDisplay: hashToDisplay(tipHash), mempool: 0,
      });
    }
    if (url.pathname === '/blocks' && request.method === 'GET') {
      if (legacyBlocks) return send(404, { error: 'not found' });
      const from = Number(url.searchParams.get('from') ?? '0');
      const limit = Number(url.searchParams.get('limit') ?? '500');
      return send(200, {
        from, limit, height: chain.length - 1, tipDisplay: hashToDisplay(tipHash),
        blocks: chain.slice(from, from + limit),
      });
    }
    if (url.pathname === '/chain') return send(200, { chain, mempool: [] });
    if (url.pathname === '/mempool') return send(200, []);
    return send(404, { error: 'not found' });
  });
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  return {
    url: `http://127.0.0.1:${server.address().port}`,
    requests,
    close: () => new Promise((resolve) => server.close(resolve)),
  };
}

test('GET /blocks pages the chain and validates its range parameters', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 3; block += 1) node.mine(alice.address);
  const server = await startServer(node, { port: 0, readOnly: true });
  t.after(() => close(server));
  const base = baseUrl(server);
  const tipDisplay = hashToDisplay(blockHash(node.tip));
  const hashes = (blocks) => blocks.map((block) => blockHash(block));

  let response = await fetch(`${base}/blocks`);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.match(response.headers.get('cache-control'), /no-store/);
  let body = await response.json();
  assert.deepEqual(Object.keys(body).sort(), ['blocks', 'from', 'height', 'limit', 'tipDisplay']);
  assert.equal(body.from, 0);
  assert.equal(body.limit, 500);
  assert.equal(body.height, 3);
  assert.equal(body.tipDisplay, tipDisplay);
  assert.deepEqual(hashes(body.blocks), hashes(node.chain));

  response = await fetch(`${base}/blocks?from=1&limit=2`);
  assert.equal(response.status, 200);
  body = await response.json();
  assert.equal(body.from, 1);
  assert.equal(body.limit, 2);
  assert.equal(body.height, 3);
  assert.equal(body.tipDisplay, tipDisplay);
  assert.deepEqual(hashes(body.blocks), hashes(node.chain.slice(1, 3)));

  response = await fetch(`${base}/blocks?from=1&limit=2000`);
  assert.equal(response.status, 200);
  body = await response.json();
  assert.equal(body.limit, 2000);
  assert.equal(body.blocks.length, 3);

  response = await fetch(`${base}/blocks?from=99&limit=5`);
  assert.equal(response.status, 200);
  body = await response.json();
  assert.equal(body.from, 99);
  assert.deepEqual(body.blocks, []);

  for (const value of ['-1', 'abc', '1.5', '99999999999999999999']) {
    response = await fetch(`${base}/blocks?from=${encodeURIComponent(value)}`);
    assert.equal(response.status, 400, `from=${value}`);
    assert.deepEqual(await response.json(), { error: 'from must be a non-negative integer' });
  }
  for (const value of ['0', '2001', 'abc', '-1', '1.5', '99999999999999999999']) {
    response = await fetch(`${base}/blocks?from=0&limit=${encodeURIComponent(value)}`);
    assert.equal(response.status, 400, `limit=${value}`);
    assert.deepEqual(await response.json(), { error: 'limit must be an integer between 1 and 2000' });
  }
});

test('peer sync fetches only the missing suffix through /blocks', async (t) => {
  const alice = createWallet();
  const remote = new RevoNode();
  for (let block = 0; block < 3; block += 1) remote.mine(alice.address);
  const peer = await fakePeer(() => remote.chain);

  // Start from the first two blocks of the same chain so the missing suffix
  // begins at height 2 rather than 1.
  const local = new RevoNode({ chain: remote.chain.slice(0, 2) });
  assert.equal(local.height, 1);
  const server = await startServer(local, { port: 0, peers: [peer.url] });
  t.after(async () => {
    await close(server);
    await peer.close();
  });

  await server.syncPeers();
  assert.equal(local.height, 3);
  assert.equal(local.balance(alice.address), 3 * INITIAL_SUBSIDY);
  assert.equal(local.validateChain(), true);
  assert.equal(peer.requests[0], '/status');
  assert.ok(peer.requests.includes('/blocks?from=2&limit=2'), JSON.stringify(peer.requests));
  assert.ok(!peer.requests.some((path) => path === '/chain'));
});

test('peer sync falls back to /chain when a fork does not extend the local tip', async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const remote = new RevoNode();
  for (let block = 0; block < 3; block += 1) remote.mine(alice.address);
  const peer = await fakePeer(() => remote.chain);

  const local = new RevoNode();
  local.mine(bob.address);
  local.mine(bob.address);
  const server = await startServer(local, { port: 0, peers: [peer.url] });
  t.after(async () => {
    await close(server);
    await peer.close();
  });

  await server.syncPeers();
  assert.equal(local.height, 3);
  assert.equal(local.balance(alice.address), 3 * INITIAL_SUBSIDY);
  assert.equal(local.balance(bob.address), 0);
  assert.equal(local.validateChain(), true);
  assert.ok(peer.requests.includes('/blocks?from=3&limit=1'), JSON.stringify(peer.requests));
  assert.ok(peer.requests.includes('/chain'), JSON.stringify(peer.requests));
});

test('peer sync uses /chain for relays without /blocks and throttles retries', async (t) => {
  const alice = createWallet();
  const remote = new RevoNode();
  remote.mine(alice.address);
  remote.mine(alice.address);
  const peer = await fakePeer(() => remote.chain, { legacyBlocks: true });

  const local = new RevoNode();
  const server = await startServer(local, { port: 0, peers: [peer.url] });
  t.after(async () => {
    await close(server);
    await peer.close();
  });

  await server.syncPeers();
  assert.equal(local.height, 2);
  assert.equal(local.balance(alice.address), 2 * INITIAL_SUBSIDY);
  const blocksRequests = peer.requests.filter((path) => path.startsWith('/blocks?')).length;
  const chainRequests = peer.requests.filter((path) => path === '/chain').length;
  assert.equal(blocksRequests, 1);
  assert.equal(chainRequests, 1);

  // The unsupported-endpoint marker suppresses both /blocks probes and full
  // chain downloads for the retry window.
  await server.syncPeers();
  assert.equal(peer.requests.filter((path) => path.startsWith('/blocks?')).length, blocksRequests);
  assert.equal(peer.requests.filter((path) => path === '/chain').length, chainRequests);
});

test('the explorer serves blocks, transactions, addresses and search', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  node.mine(alice.address);

  const server = await startServer(node, { port: 0 });
  t.after(() => close(server));
  const base = baseUrl(server);

  let response = await fetch(`${base}/`);
  assert.equal(response.status, 200);
  const home = await response.text();
  assert.match(home, /RevoCoin Explorer/);
  assert.match(home, /Latest blocks/);
  assert.match(home, new RegExp(`#${node.height}`));

  const block = node.chain[1];
  const coinbase = block.transactions[0];
  const coinbaseId = txIdDisplay(coinbase);

  response = await fetch(`${base}/block/1`);
  assert.equal(response.status, 200);
  const blockPage = await response.text();
  assert.match(blockPage, /Block #1/);
  assert.match(blockPage, new RegExp(coinbaseId));
  assert.match(blockPage, new RegExp(hashToDisplay(block.merkleRoot)));

  response = await fetch(`${base}/tx/${coinbaseId}`);
  assert.equal(response.status, 200);
  const txPage = await response.text();
  assert.match(txPage, /Transaction/);
  assert.match(txPage, /coinbase/);
  assert.match(txPage, new RegExp(alice.address));

  response = await fetch(`${base}/address/${alice.address}`);
  assert.equal(response.status, 200);
  const addressPage = await response.text();
  assert.match(addressPage, /Address/);
  assert.match(addressPage, /Unspent outputs/);
  assert.match(addressPage, /Activity/);

  response = await fetch(`${base}/search?q=1`, { redirect: 'manual' });
  assert.equal(response.status, 302);
  assert.equal(response.headers.get('location'), '/block/1');

  response = await fetch(`${base}/search?q=${alice.address}`, { redirect: 'manual' });
  assert.equal(response.status, 302);
  assert.equal(response.headers.get('location'), `/address/${alice.address}`);

  response = await fetch(`${base}/api/block/1`);
  assert.equal(response.status, 200);
  const blockJson = await response.json();
  assert.equal(blockJson.height, 1);
  assert.equal(hashToDisplay(blockJson.hash), blockJson.hashDisplay);

  response = await fetch(`${base}/api/tx/${coinbaseId}`);
  assert.equal(response.status, 200);
  const txJson = await response.json();
  assert.equal(txJson.confirmed, true);
  assert.equal(txJson.height, 1);
  assert.equal(txJson.txIdDisplay, coinbaseId);

  response = await fetch(`${base}/api/address/${alice.address}`);
  assert.equal(response.status, 200);
  const addressJson = await response.json();
  assert.equal(addressJson.balance, 2 * INITIAL_SUBSIDY);
  assert.equal(addressJson.spendable, 0);
  assert.equal(addressJson.pendingLocked, 0);
  assert.equal(addressJson.immature, 2 * INITIAL_SUBSIDY);
  assert.equal(addressJson.history.length, 2);
  assert.equal(addressJson.utxos.length, 2);

  response = await fetch(`${base}/api/block/999`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/tx/${'ff'.repeat(32)}`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/search?q=nonsense`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/balance/${alice.address}`);
  assert.deepEqual(await response.json(), {
    balance: 2 * INITIAL_SUBSIDY,
    spendable: 0,
    pendingLocked: 0,
    immature: 2 * INITIAL_SUBSIDY,
  });
  response = await fetch(`${base}/utxos/${alice.address}`);
  const utxosJson = await response.json();
  assert.equal(utxosJson.length, 2);
  assert.equal(utxosJson.every((coin) => coin.pendingSpent === false), true);

  response = await fetch(`${base}/mempool`);
  assert.deepEqual(await response.json(), []);
});

test('peer sync pulls the most-work chain and gossip accepts a mined block', async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const left = new RevoNode();
  left.mine(alice.address);
  left.mine(alice.address);

  const right = new RevoNode();
  right.mine(bob.address);

  const leftServer = await startServer(left, { port: 0 });
  const rightServer = await startServer(right, {
    port: 0,
    peers: [baseUrl(leftServer)],
  });
  t.after(async () => {
    await close(rightServer);
    await close(leftServer);
  });

  await rightServer.syncPeers();
  assert.equal(right.height, 2);
  assert.equal(right.balance(alice.address), 2 * INITIAL_SUBSIDY);
  assert.equal(right.balance(bob.address), 0);
  assert.equal(right.validateChain(), true);

  // Extend the imported chain, then verify that a third node can pull the
  // complete most-work chain from the right-hand peer.
  const mined = right.mine(bob.address);
  assert.equal(mined.height, 3);

  const third = new RevoNode();
  const thirdServer = await startServer(third, { port: 0, peers: [baseUrl(rightServer)] });
  t.after(() => close(thirdServer));
  await thirdServer.syncPeers();
  assert.equal(third.height, 3);
  assert.equal(third.balance(alice.address), 2 * INITIAL_SUBSIDY);
  assert.equal(third.balance(bob.address), INITIAL_SUBSIDY);
  assert.equal(third.validateChain(), true);
});

test('gossip delivers a mined block to a connected peer', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  const peer = new RevoNode();
  const server = await startServer(node, { port: 0 });
  const peerServer = await startServer(peer, { port: 0, peers: [baseUrl(server)] });
  t.after(async () => {
    await close(peerServer);
    await close(server);
  });

  // The peer knows the server, so mining on the peer broadcasts the block to
  // the server.  Block/transaction gossip is POSTed to known peers; address
  // discovery through GET /api/peers is covered in test/peers.test.js.
  const response = await fetch(`${baseUrl(peerServer)}/mine`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ address: alice.address }),
  });
  assert.equal(response.status, 201);
  await new Promise((resolve) => setImmediate(resolve));
  assert.equal(node.height, 1);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY);
});

test('read-only mode serves the explorer but rejects every mutation', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  const server = await startServer(node, { port: 0, readOnly: true });
  t.after(() => close(server));
  const base = baseUrl(server);

  let response = await fetch(`${base}/health`);
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), {
    ok: true,
    height: 1,
    tip: hashToDisplay(blockHash(node.tip)),
    mode: 'read-only',
    public: false,
    readOnly: true,
  });

  response = await fetch(`${base}/`);
  assert.equal(response.status, 200);
  response = await fetch(`${base}/status`);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.equal((await response.json()).readOnly, true);

  for (const [path, body] of [
    ['/mine', { address: alice.address }],
    ['/transactions', {}],
    ['/blocks', {}],
  ]) {
    response = await fetch(`${base}${path}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify(body),
    });
    assert.equal(response.status, 403, `${path} should be disabled`);
    assert.match((await response.json()).error, /read-only/);
  }

  assert.equal(node.height, 1);
  assert.equal(node.mempool.size, 0);
});

const transfer = (node, from, to, amount, fee) => {
  const coin = node.getUtxos(from.address).find((candidate) =>
    !candidate.coinbase || node.height + 1 - candidate.height >= COINBASE_MATURITY);
  const change = coin.amount - amount - fee;
  const outputs = [{ address: to.address, amount }];
  if (change > 0) outputs.push({ address: from.address, amount: change });
  return signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: from.publicKey, signature: '' }],
    outputs,
  }, from.privateKey);
};

test('the explorer renders charts, QR codes, mempool fees, stats, and CSV exports', async (t) => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(alice.address);

  const amount = parseAmount('10');
  const fee = parseAmount('0.001');
  const payment = transfer(node, alice, bob, amount, fee);
  const paymentId = txIdDisplay(payment);
  node.addTransaction(payment);

  const server = await startServer(node, { port: 0, readOnly: true });
  t.after(() => close(server));
  const base = baseUrl(server);

  // /stats summarizes real chain data only and omits internal fields.
  let response = await fetch(`${base}/stats`);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.match(response.headers.get('cache-control'), /no-store/);
  let stats = await response.json();
  assert.equal(stats.height, 101);
  assert.equal(stats.blocks, 102);
  assert.equal(stats.supply, 101 * INITIAL_SUBSIDY);
  assert.equal(stats.mempool, 1);
  assert.equal(stats.readOnly, true);
  assert.equal(stats.mode, 'read-only');
  assert.equal(stats.issuance.era, 0);
  assert.equal(stats.issuance.subsidy, INITIAL_SUBSIDY);
  assert.equal(stats.issuance.nextHalvingHeight, 210_000);
  assert.equal(stats.issuance.blocksUntilHalving, 210_000 - 101);
  assert.equal(stats.issuance.cap, MAX_MONEY);
  assert.equal(stats.totals.transactions, 102);
  assert.equal(stats.totals.transferTransactions, 0);
  assert.equal(stats.mempoolStats.count, 1);
  assert.equal(stats.mempoolStats.totalFees, fee);
  assert.ok(stats.mempoolStats.minFeeRate > 0);
  assert.equal(stats.recent.length, 60);
  assert.equal(stats.recent.at(-1).height, 101);
  assert.equal(stats.pending, undefined);
  assert.equal(stats.profile, undefined);

  // Mempool fee visibility.
  response = await fetch(`${base}/api/mempool`);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  const mempool = await response.json();
  assert.equal(mempool.count, 1);
  assert.equal(mempool.totalFees, fee);
  assert.equal(mempool.transactions.length, 1);
  assert.equal(mempool.transactions[0].txIdDisplay, paymentId);
  assert.equal(mempool.transactions[0].fee, fee);
  assert.ok(mempool.transactions[0].feeRate > 0);
  assert.equal(mempool.transactions[0].outputTotal, amount + (50 * 100_000_000 - amount - fee));

  // Dashboard: charts, card data, fee columns, and export links.
  response = await fetch(`${base}/`);
  assert.equal(response.status, 200);
  const home = await response.text();
  assert.match(home, /Transactions per block/);
  assert.match(home, /<svg class="chart"/);
  assert.match(home, /Supply curve to the 21,000,000 RVC cap/);
  assert.match(home, /era-bar current/);
  assert.match(home, /meter-fill/);
  assert.match(home, /Blocks CSV/);
  assert.match(home, /Mempool JSON/);
  assert.match(home, /Fee rate/);
  assert.match(home, /1<\/strong> pending/);
  assert.match(home, new RegExp(paymentId));

  // Pending transaction page reports its fee and mempool status.
  response = await fetch(`${base}/tx/${paymentId}`);
  assert.equal(response.status, 200);
  const pendingPage = await response.text();
  assert.match(pendingPage, /mempool/);
  assert.match(pendingPage, /Fee rate/);
  assert.match(pendingPage, /atoms\/B/);
  assert.match(pendingPage, /the miner of the next block collects this fee/);

  // Address page: QR code, exports, maturity, and activity.
  response = await fetch(`${base}/address/${alice.address}`);
  assert.equal(response.status, 200);
  const addressPage = await response.text();
  assert.match(addressPage, /class="qr-card"/);
  assert.match(addressPage, /<svg xmlns="http:\/\/www\.w3\.org\/2000\/svg" viewBox="0 0 37 37"/);
  assert.match(addressPage, /Activity CSV/);
  assert.match(addressPage, /Address JSON/);
  assert.match(addressPage, /immature · matures at #/);
  assert.match(addressPage, /50 RVC locked by pending/);
  assert.match(addressPage, /4950 RVC immature/);
  assert.match(addressPage, /1 locked by pending spends/);
  assert.match(addressPage, new RegExp(paymentId));

  // The pending-spent coin is one of the oldest coinbases, so its row lives
  // on the second UTXO page.  The JSON summary reports the same locked amount.
  response = await fetch(`${base}/address/${alice.address}?upage=2`);
  assert.equal(response.status, 200);
  assert.match(await response.text(), /pending spend · locked/);
  response = await fetch(`${base}/api/address/${alice.address}`);
  assert.equal(response.status, 200);
  const pendingAddress = await response.json();
  assert.equal(pendingAddress.balance, 101 * INITIAL_SUBSIDY);
  assert.equal(pendingAddress.spendable, INITIAL_SUBSIDY);
  assert.equal(pendingAddress.pendingLocked, INITIAL_SUBSIDY);
  assert.equal(pendingAddress.immature, 99 * INITIAL_SUBSIDY);
  assert.equal(pendingAddress.utxos.length, 101);
  assert.equal(pendingAddress.utxos.filter((coin) => coin.pendingSpent).length, 1);

  // The relay-style balance and UTXO endpoints expose the same pending lock.
  response = await fetch(`${base}/balance/${alice.address}`);
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), {
    balance: 101 * INITIAL_SUBSIDY,
    spendable: INITIAL_SUBSIDY,
    pendingLocked: INITIAL_SUBSIDY,
    immature: 99 * INITIAL_SUBSIDY,
  });
  response = await fetch(`${base}/utxos/${alice.address}`);
  assert.equal(response.status, 200);
  const pendingUtxos = await response.json();
  assert.equal(pendingUtxos.length, 101);
  const lockedCoins = pendingUtxos.filter((coin) => coin.pendingSpent);
  assert.equal(lockedCoins.length, 1);
  assert.equal(lockedCoins[0].amount, INITIAL_SUBSIDY);
  assert.equal(lockedCoins[0].txId, payment.inputs[0].txId);
  assert.equal(lockedCoins[0].outputIndex, payment.inputs[0].outputIndex);

  // CSV exports.
  response = await fetch(`${base}/export/blocks.csv`);
  assert.equal(response.status, 200);
  assert.equal(response.headers.get('access-control-allow-origin'), '*');
  assert.match(response.headers.get('content-type'), /text\/csv/);
  assert.match(response.headers.get('content-disposition'), /revocoin-blocks\.csv/);
  const blocksCsv = (await response.text()).trim().split('\r\n');
  assert.equal(blocksCsv[0], 'height,hash,timestamp,utc_time,transactions,transfer_transactions,size_bytes,fees_atoms,fees_rvc,reward_atoms,reward_rvc');
  assert.equal(blocksCsv.length, 103);
  assert.match(blocksCsv[1], /^0,00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0,/);
  assert.match(blocksCsv[101], /^100,.*,1,0,\d+,0,0\.00000000,5000000000,50\.00000000$/);
  assert.match(blocksCsv[102], /^101,.*,1,0,\d+,0,0\.00000000,5000000000,50\.00000000$/);

  response = await fetch(`${base}/export/block/101.csv`);
  assert.equal(response.status, 200);
  assert.match(response.headers.get('content-disposition'), /revocoin-block-101\.csv/);
  const blockCsv = (await response.text()).trim().split('\r\n');
  assert.equal(blockCsv.length, 2);
  assert.match(blockCsv[1], /^0,[0-9a-f]{64},true,1,1,\d+,5000000000,50\.00000000,,,$/);

  response = await fetch(`${base}/export/address/${alice.address}.csv`);
  assert.equal(response.status, 200);
  assert.match(
    response.headers.get('content-disposition'),
    new RegExp(`revocoin-address-${alice.address.slice(0, 12)}\\.csv`),
  );
  const addressCsv = (await response.text()).trim().split('\r\n');
  assert.equal(addressCsv[0], 'txid,status,block_height,timestamp,utc_time,received_atoms,received_rvc,spent_atoms,spent_rvc,net_atoms,net_rvc');
  assert.equal(addressCsv.length, 103); // header + 101 coinbases + 1 pending spend
  assert.match(addressCsv[1], new RegExp(`^${paymentId},mempool,,,,3999900000,39\\.99900000,5000000000,50\\.00000000,-1000100000,-10\\.00100000$`));
  assert.match(addressCsv[2], /,confirmed,101,\d+,2026-|,confirmed,101,\d+,\d{4}-\d{2}-\d{2}T/);

  // Invalid export identifiers are rejected cleanly.
  response = await fetch(`${base}/export/address/not-an-address.csv`);
  assert.equal(response.status, 400);
  assert.deepEqual(await response.json(), { error: 'invalid address' });
  response = await fetch(`${base}/export/block/999.csv`);
  assert.equal(response.status, 404);
  assert.deepEqual(await response.json(), { error: 'block not found' });

  // Mine the pending payment: activity, fees, and block CSV update.
  node.mine(alice.address);
  response = await fetch(`${base}/stats`);
  stats = await response.json();
  assert.equal(stats.height, 102);
  assert.equal(stats.mempool, 0);
  assert.equal(stats.totals.transferTransactions, 1);
  assert.equal(stats.totals.fees, fee);
  assert.equal(stats.recent.at(-1).transfers, 1);
  assert.equal(stats.recent.at(-1).fees, fee);
  assert.equal(stats.mempoolStats.count, 0);
  assert.equal(stats.mempoolStats.minFeeRate, null);

  response = await fetch(`${base}/export/block/102.csv`);
  assert.equal(response.status, 200);
  const populatedBlockCsv = (await response.text()).trim().split('\r\n');
  assert.equal(populatedBlockCsv.length, 3);
  assert.match(populatedBlockCsv[2], new RegExp(`^1,${paymentId},false,1,2,\\d+,4999900000,49\\.99900000,100000,0\\.00100000,\\d+\\.\\d{4}$`));

  response = await fetch(`${base}/block/102`);
  const populatedBlockPage = await response.text();
  assert.match(populatedBlockPage, /1 transfer/);
  assert.match(populatedBlockPage, /Block CSV/);

  response = await fetch(`${base}/tx/${paymentId}`);
  const confirmedPage = await response.text();
  assert.match(confirmedPage, /confirmed/);
  assert.match(confirmedPage, /0\.00100000 RVC/);

  response = await fetch(`${base}/`);
  const liveHome = await response.text();
  assert.match(liveHome, /class="bar-transfer"/);
  assert.match(liveHome, /1 transfer transactions across the whole chain/);

  response = await fetch(`${base}/api/tx/${paymentId}`);
  const txJson = await response.json();
  assert.equal(txJson.confirmed, true);
  assert.equal(txJson.coinbase, false);
  assert.equal(txJson.fee, fee);
  assert.ok(txJson.feeRate > 0);

  // Address tables page through 100 rows at a time while summary cards,
  // APIs, and exports keep every entry.
  response = await fetch(`${base}/address/${alice.address}`);
  assert.equal(response.status, 200);
  const pagedAddress = await response.text();
  assert.match(pagedAddress, /Showing 1–100 of 102 UTXOs · page 1 of 2/);
  assert.match(pagedAddress, /Showing 1–100 of 103 entries · page 1 of 2/);
  assert.equal((pagedAddress.match(/<tr>/g) ?? []).length, 202);
  assert.ok(pagedAddress.includes(`href="/address/${alice.address}?page=2#activity"`));
  assert.ok(pagedAddress.includes(`href="/address/${alice.address}?upage=2#utxos"`));

  response = await fetch(`${base}/address/${alice.address}?upage=2`);
  assert.equal(response.status, 200);
  const utxoSecondPage = await response.text();
  assert.match(utxoSecondPage, /Showing 101–102 of 102 UTXOs · page 2 of 2/);
  assert.match(utxoSecondPage, /Showing 1–100 of 103 entries · page 1 of 2/);
  assert.equal((utxoSecondPage.match(/<tr>/g) ?? []).length, 104);
  assert.ok(utxoSecondPage.includes(`href="/address/${alice.address}#utxos" rel="prev"`));
  assert.ok(utxoSecondPage.includes(`href="/address/${alice.address}?page=2&upage=2#activity" rel="next"`));

  response = await fetch(`${base}/address/${alice.address}?page=2&upage=2`);
  assert.equal(response.status, 200);
  const secondPages = await response.text();
  assert.match(secondPages, /Showing 101–102 of 102 UTXOs · page 2 of 2/);
  assert.match(secondPages, /Showing 101–103 of 103 entries · page 2 of 2/);
  assert.equal((secondPages.match(/<tr>/g) ?? []).length, 7);
  assert.match(secondPages, /class="btn disabled" aria-disabled="true">Next →/);

  // Out-of-range pages clamp to the last page; non-numeric pages fall back to 1.
  response = await fetch(`${base}/address/${alice.address}?page=99&upage=99`);
  const clamped = await response.text();
  assert.match(clamped, /Showing 101–103 of 103 entries · page 2 of 2/);
  assert.match(clamped, /Showing 101–102 of 102 UTXOs · page 2 of 2/);
  response = await fetch(`${base}/address/${alice.address}?page=abc&upage=-1`);
  const fallbackPage = await response.text();
  assert.match(fallbackPage, /Showing 1–100 of 103 entries · page 1 of 2/);
  assert.match(fallbackPage, /Showing 1–100 of 102 UTXOs · page 1 of 2/);

  response = await fetch(`${base}/api/address/${alice.address}`);
  const fullAddress = await response.json();
  assert.equal(fullAddress.balance, parseAmount('5090'));
  assert.equal(fullAddress.spendable, parseAmount('139.999'));
  assert.equal(fullAddress.pendingLocked, 0);
  assert.equal(fullAddress.immature, parseAmount('4950.001'));
  assert.equal(fullAddress.utxos.length, 102);
  assert.equal(fullAddress.history.length, 103);
  response = await fetch(`${base}/export/address/${alice.address}.csv`);
  assert.equal((await response.text()).trim().split('\r\n').length, 104);

  // Mutations stay disabled on the read-only explorer.
  response = await fetch(`${base}/stats`, { method: 'POST' });
  assert.equal(response.status, 403);
});

test('a public relay serves the new GET-only explorer data with CORS', async (t) => {
  const alice = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  const server = await startServer(node, { port: 0, publicMode: true });
  t.after(() => close(server));
  const base = baseUrl(server);

  for (const path of ['/stats', '/blocks?from=0&limit=1', '/api/mempool', '/export/blocks.csv', '/export/block/1.csv', `/export/address/${alice.address}.csv`, '/']) {
    const response = await fetch(`${base}${path}`);
    assert.equal(response.status, 200, `${path} should be readable`);
    assert.equal(response.headers.get('access-control-allow-origin'), '*', `${path} should allow cross-origin reads`);
  }
  const response = await fetch(`${base}/stats`, { method: 'POST' });
  assert.equal(response.status, 403);
});
