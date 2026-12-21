import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { createBatchedSaver, saveNodeFile } from '../src/saver.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitFor(predicate, timeout = 2_000) {
  const deadline = Date.now() + timeout;
  while (Date.now() < deadline) {
    if (predicate()) return;
    await sleep(5);
  }
  throw new Error('timed out waiting for the saver');
}

test('saveNodeFile writes compact snapshots and creates parent directories', (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-saver-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const file = path.join(directory, 'nested', 'node.json');
  const node = { toJSON: () => ({ chain: [{ height: 0 }], mempool: [] }) };

  saveNodeFile(file, node);
  const text = fs.readFileSync(file, 'utf8');
  assert.equal(text, JSON.stringify(node.toJSON()));
  assert.deepEqual(JSON.parse(text), node.toJSON());
  assert.ok(!text.includes('\n'));
});

test('createBatchedSaver batches scheduled writes and flushes synchronously', async (t) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-saver-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const file = path.join(directory, 'state', 'node.json');
  const node = {
    tick: 0,
    toJSON() { return { chain: [{ tick: this.tick }], mempool: [] }; },
  };
  const saver = createBatchedSaver(file, node, 25);

  // Two changes inside one window produce one final compact snapshot, and
  // nothing is written before the window elapses.
  node.tick = 1;
  saver.schedule();
  await sleep(5);
  node.tick = 2;
  saver.schedule();
  assert.equal(fs.existsSync(file), false);

  await waitFor(() => fs.existsSync(file) && JSON.parse(fs.readFileSync(file, 'utf8')).chain[0].tick === 2);
  const text = fs.readFileSync(file, 'utf8');
  assert.equal(text, JSON.stringify({ chain: [{ tick: 2 }], mempool: [] }));
  assert.deepEqual(fs.readdirSync(path.dirname(file)), ['node.json']);

  // flush() writes immediately and leaves no temporary files behind.
  node.tick = 3;
  saver.schedule();
  saver.flush();
  assert.equal(JSON.parse(fs.readFileSync(file, 'utf8')).chain[0].tick, 3);
  assert.deepEqual(fs.readdirSync(path.dirname(file)), ['node.json']);
  saver.flush();

  // A later window still persists new changes after a flush.
  node.tick = 4;
  saver.schedule();
  await waitFor(() => JSON.parse(fs.readFileSync(file, 'utf8')).chain[0].tick === 4);
  await sleep(40);
  assert.equal(JSON.parse(fs.readFileSync(file, 'utf8')).chain[0].tick, 4);
  assert.deepEqual(fs.readdirSync(path.dirname(file)), ['node.json']);
});
