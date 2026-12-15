import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { GENESIS_HASH } from '../src/core.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const registry = JSON.parse(fs.readFileSync(path.join(root, 'docs', 'relays.json'), 'utf8'));

test('the relay registry pins the RevoCoin genesis', () => {
  assert.equal(registry.genesis, GENESIS_HASH);
});

test('every relay entry is a unique, bare HTTPS base URL', () => {
  assert.ok(Array.isArray(registry.relays));
  assert.ok(registry.relays.length > 0, 'the registry should list at least one relay');

  const seen = new Set();
  for (const [index, relay] of registry.relays.entries()) {
    assert.equal(typeof relay, 'object', `relays[${index}] must be an object`);
    assert.ok(typeof relay.name === 'string' && relay.name.trim(), `relays[${index}].name is required`);
    assert.ok(typeof relay.operator === 'string' && relay.operator.trim(), `relays[${index}].operator is required`);
    assert.ok(typeof relay.note === 'string' && relay.note.trim(), `relays[${index}].note is required`);

    const url = new URL(relay.url);
    assert.equal(url.protocol, 'https:', `${relay.name} must use https`);
    assert.ok(!url.username && !url.password, `${relay.name} must not embed credentials`);
    assert.ok(!url.search && !url.hash, `${relay.name} must not include a query or fragment`);
    assert.ok(url.pathname === '/' || url.pathname === '', `${relay.name} must be a bare base URL`);

    const base = relay.url.replace(/\/+$/, '');
    assert.ok(!seen.has(base), `${relay.name} duplicates another entry`);
    seen.add(base);
  }
});
