import test from 'node:test';
import assert from 'node:assert/strict';

import { INITIAL_SUBSIDY, blockHash, createWallet, hashToDisplay, txIdDisplay } from '../src/core.js';
import { RevoNode } from '../src/node.js';
import { startServer } from '../src/server.js';

const close = (server) => new Promise((resolve) => server.close(resolve));
const baseUrl = (server) => `http://127.0.0.1:${server.address().port}`;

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
  assert.equal(addressJson.history.length, 2);
  assert.equal(addressJson.utxos.length, 2);

  response = await fetch(`${base}/api/block/999`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/tx/${'ff'.repeat(32)}`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/search?q=nonsense`);
  assert.equal(response.status, 404);

  response = await fetch(`${base}/balance/${alice.address}`);
  assert.deepEqual(await response.json(), { balance: 2 * INITIAL_SUBSIDY });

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
  // the server.  Peers are static in this transport; there is no inbound-peer
  // gossip registry yet.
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
