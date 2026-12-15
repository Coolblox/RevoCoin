#!/usr/bin/env node
// Check the community relay registry in docs/relays.json against the live
// network. No third-party packages. Structural problems and relays on the
// wrong chain are failures; an unreachable relay is a warning unless
// --strict is passed.
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

import { GENESIS_HASH } from '../src/core.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const registryFlag = process.argv.indexOf('--registry');
const registryPath = registryFlag > 0 && process.argv[registryFlag + 1]
  ? path.resolve(process.argv[registryFlag + 1])
  : path.join(root, 'docs', 'relays.json');
const strict = process.argv.includes('--strict');
const timeoutMs = 10_000;
const errors = [];
const warnings = [];

const fail = (message) => errors.push(message);
const warn = (message) => warnings.push(message);

let registry;
try {
  registry = JSON.parse(fs.readFileSync(registryPath, 'utf8'));
} catch (error) {
  console.error(`Cannot read docs/relays.json: ${error.message}`);
  process.exit(1);
}

if (registry.genesis !== GENESIS_HASH) {
  fail(`registry genesis ${registry.genesis} does not match the pinned genesis ${GENESIS_HASH}`);
}
if (!Array.isArray(registry.relays) || registry.relays.length === 0) {
  fail('registry has no relays');
}

const seen = new Set();
const entries = [];
for (const [index, relay] of (registry.relays ?? []).entries()) {
  const label = relay && typeof relay.name === 'string' && relay.name.trim()
    ? relay.name.trim()
    : `relays[${index}]`;
  if (!relay || typeof relay !== 'object' || Array.isArray(relay)) {
    fail(`${label}: entry must be an object`);
    continue;
  }
  if (typeof relay.name !== 'string' || !relay.name.trim()) {
    fail(`${label}: name is required`);
  }
  if (typeof relay.url !== 'string' || !relay.url.trim()) {
    fail(`${label}: url is required`);
    continue;
  }
  let url;
  try {
    url = new URL(relay.url);
  } catch {
    fail(`${label}: invalid url ${relay.url}`);
    continue;
  }
  if (url.protocol !== 'https:' && url.protocol !== 'http:') {
    fail(`${label}: url must be http or https`);
  }
  if (url.username || url.password || url.search || url.hash) {
    fail(`${label}: url must be a bare base URL with no credentials, query, or fragment`);
  }
  if (url.pathname !== '/' && url.pathname !== '') {
    fail(`${label}: url must not include a path`);
  }
  if (relay.operator !== undefined && typeof relay.operator !== 'string') {
    fail(`${label}: operator must be a string`);
  }
  if (relay.note !== undefined && typeof relay.note !== 'string') {
    fail(`${label}: note must be a string`);
  }
  const base = relay.url.trim().replace(/\/+$/, '');
  if (seen.has(base)) {
    fail(`${label}: duplicate url ${base}`);
    continue;
  }
  seen.add(base);
  if (url.protocol === 'http:') {
    const loopback = ['127.0.0.1', 'localhost', '[::1]'].includes(url.hostname);
    if (loopback) warn(`${label}: loopback relay uses plain http; fine for testing, not for the registry`);
    else fail(`${label}: a public relay must use https`);
  }
  entries.push({ label, base });
}

const results = await Promise.all(entries.map(async (entry) => {
  const started = performance.now();
  try {
    const response = await fetch(`${entry.base}/status`, {
      headers: { accept: 'application/json', 'user-agent': 'revocoin-relay-check' },
      signal: AbortSignal.timeout(timeoutMs),
    });
    const elapsed = Math.round(performance.now() - started);
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    return { ...entry, elapsed, status: await response.json() };
  } catch (error) {
    return { ...entry, error: error.message };
  }
}));

const pad = (value, width) => String(value).padEnd(width);
console.log(`RevoCoin relay registry: ${entries.length} entr${entries.length === 1 ? 'y' : 'ies'}`);
for (const result of results) {
  if (result.error) {
    console.log(`  OFFLINE  ${pad(result.label, 24)} ${result.error}`);
    warn(`${result.label}: unreachable (${result.error})`);
    continue;
  }
  const status = result.status ?? {};
  const mode = typeof status.mode === 'string' ? status.mode : 'unknown';
  const genesis = status.genesisDisplay ?? '';
  const height = Number.isInteger(status.height) ? status.height : -1;
  const mempool = Number.isInteger(status.mempool) ? status.mempool : -1;
  if (genesis !== GENESIS_HASH) {
    fail(`${result.label}: wrong chain (genesis ${genesis || 'missing'})`);
  }
  if (mode !== 'public' && mode !== 'read-only') {
    fail(`${result.label}: unexpected mode ${mode}`);
  }
  if (height < 0) {
    fail(`${result.label}: missing height`);
  }
  const blocks = mode === 'public' ? 'accepts blocks' : 'read-only';
  console.log(`  OK       ${pad(result.label, 24)} height ${pad(height, 6)} ${pad(mode, 9)} ${pad(blocks, 14)} ${result.elapsed} ms`);
}

console.log('');
for (const message of warnings) console.log(`warning: ${message}`);
for (const message of errors) console.log(`error:   ${message}`);
if (errors.length > 0 || (strict && warnings.length > 0)) {
  console.log(`\nFAILED (${errors.length} error(s), ${warnings.length} warning(s))`);
  process.exit(1);
}
console.log(`\nOK (${warnings.length} warning(s))`);
