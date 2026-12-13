#!/usr/bin/env node
// Lightweight checks for the static GitHub Pages site.  No third-party
// packages: the site is intentionally plain HTML, CSS, and JavaScript.
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const site = path.join(root, 'site');
const errors = [];

function read(file) {
  return fs.readFileSync(path.join(site, file), 'utf8');
}

function walk(directory) {
  const files = [];
  for (const entry of fs.readdirSync(directory, { withFileTypes: true })) {
    const full = path.join(directory, entry.name);
    if (entry.isDirectory()) files.push(...walk(full));
    else files.push(full);
  }
  return files;
}

const html = read('index.html');
const app = read('app.js');
const config = read('config.js');

// Every relative href/src must resolve to a file in site/.
let localAssets = 0;
for (const match of html.matchAll(/\b(?:href|src)="([^"]+)"/g)) {
  const value = match[1];
  if (/^(?:[a-z][a-z0-9+.-]*:|#|\/\/)/i.test(value)) continue;
  const clean = value.split(/[?#]/)[0];
  if (!clean || clean === '.' || clean === './') continue;
  localAssets += 1;
  if (!fs.existsSync(path.join(site, clean))) {
    errors.push(`missing local asset: ${value}`);
  }
}

// In-page navigation targets must exist.
for (const match of html.matchAll(/href="#([^"]+)"/g)) {
  if (!new RegExp(`id="${match[1].replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}"`).test(html)) {
    errors.push(`missing anchor target: #${match[1]}`);
  }
}

// IDs used by the status widget must exist in the page.
for (const match of app.matchAll(/getElementById\(['"]([^'"]+)['"]\)/g)) {
  if (!new RegExp(`id="${match[1]}"`).test(html)) {
    errors.push(`app.js references missing id: ${match[1]}`);
  }
}

// The site's CSP deliberately forbids inline scripts.
for (const match of html.matchAll(/<script\b([^>]*)>([\s\S]*?)<\/script>/gi)) {
  if (!/\bsrc=/.test(match[1])) errors.push('inline <script> found; the CSP forbids it');
  if (match[2].trim()) errors.push('inline script content found; the CSP forbids it');
}

if (!/<title>[^<]+<\/title>/.test(html)) errors.push('missing <title>');
if (!/<meta name="description" content="[^"]+">/.test(html)) errors.push('missing meta description');
if (!html.includes('Content-Security-Policy')) errors.push('missing Content-Security-Policy meta tag');
if (!/relay:\s*''/.test(config)) {
  errors.push("site/config.js must ship with an empty relay; use ?relay= for a temporary demo");
}

// A permanent page must not hard-code an ephemeral tunnel or demo host.
const ephemeral = /(?:trycloudflare\.com|onrender\.com|ngrok\.(?:io|app)|loca\.lt)/i;
for (const file of walk(site)) {
  if (ephemeral.test(fs.readFileSync(file, 'utf8'))) {
    errors.push(`ephemeral host found in ${path.relative(site, file)}`);
  }
}

if (errors.length > 0) {
  console.error('Site check failed:');
  for (const error of errors) console.error(`  - ${error}`);
  process.exit(1);
}

console.log(`Site check passed: ${localAssets} local assets, CSP present, no inline scripts, no ephemeral hosts.`);
