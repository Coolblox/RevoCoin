#!/usr/bin/env node
// Lightweight checks for the static GitHub Pages site.  No third-party
// packages: the site is intentionally plain HTML, CSS, and JavaScript.
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const site = path.join(root, 'site');
const pagesRoot = 'https://coolblox.github.io/RevoCoin/';
const errors = [];
let localAssets = 0;
let checkedPages = 0;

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

// Resolve a site URL to a file in site/, or null for external links,
// fragments, and the page root itself.
function localTarget(value) {
  let target = value.trim();
  if (!target || target.startsWith('#') || target.startsWith('//')) return null;
  if (target.startsWith(pagesRoot)) target = target.slice(pagesRoot.length);
  else if (/^[a-z][a-z0-9+.-]*:/i.test(target)) return null;
  target = target.split(/[?#]/)[0];
  if (!target || target === '.' || target === './') return null;
  return target;
}

function checkPage(file) {
  const html = read(file);
  checkedPages += 1;

  // Every local href/src must resolve to a file in site/.
  for (const match of html.matchAll(/\b(?:href|src)="([^"]+)"/g)) {
    const target = localTarget(match[1]);
    if (!target) continue;
    localAssets += 1;
    if (!fs.existsSync(path.join(site, target))) {
      errors.push(`${file}: missing local asset: ${match[1]}`);
    }
  }

  // In-page navigation targets must exist.
  for (const match of html.matchAll(/href="#([^"]+)"/g)) {
    if (!new RegExp(`id="${match[1].replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}"`).test(html)) {
      errors.push(`${file}: missing anchor target: #${match[1]}`);
    }
  }

  // The site's CSP deliberately forbids inline scripts and styles.
  for (const match of html.matchAll(/<script\b([^>]*)>([\s\S]*?)<\/script>/gi)) {
    if (!/\bsrc=/.test(match[1])) errors.push(`${file}: inline <script> found; the CSP forbids it`);
    if (match[2].trim()) errors.push(`${file}: inline script content found; the CSP forbids it`);
  }
  if (/\sstyle\s*=/i.test(html)) errors.push(`${file}: inline style attribute found; the CSP forbids it`);

  // No third-party scripts, styles, or images: the page is self-contained.
  for (const match of html.matchAll(/<(script|link|img)\b([^>]*)>/gi)) {
    const tag = match[1].toLowerCase();
    const attrs = match[2];
    const url = attrs.match(/\b(?:src|href)="([^"]+)"/i);
    if (!url || !/^https?:/i.test(url[1]) || url[1].startsWith(pagesRoot)) continue;
    if (tag === 'link' && !/rel="stylesheet"/i.test(attrs)) continue;
    errors.push(`${file}: third-party ${tag} resource: ${url[1]}`);
  }

  return html;
}

function pngSize(file) {
  const data = fs.readFileSync(path.join(site, file));
  if (data.length < 24 || data.toString('ascii', 1, 4) !== 'PNG') return null;
  return { width: data.readUInt32BE(16), height: data.readUInt32BE(20) };
}

const required = [
  '.nojekyll', '404.html', 'app.js', 'config.js', 'favicon.svg', 'index.html',
  'manifest.webmanifest', 'robots.txt', 'sitemap.xml', 'social-card.png', 'styles.css',
];
for (const file of required) {
  if (!fs.existsSync(path.join(site, file))) errors.push(`missing required file: ${file}`);
}

const html = checkPage('index.html');
const notFound = checkPage('404.html');
const app = read('app.js');
const config = read('config.js');
const robots = read('robots.txt');
const sitemap = read('sitemap.xml');

// IDs used by the status widget must exist in the page.
for (const match of app.matchAll(/getElementById\(['"]([^'"]+)['"]\)/g)) {
  if (!new RegExp(`id="${match[1]}"`).test(html)) {
    errors.push(`app.js references missing id: ${match[1]}`);
  }
}

if (!/<title>[^<]+<\/title>/.test(html)) errors.push('missing <title>');
if (!/<meta name="description" content="[^"]+">/.test(html)) errors.push('missing meta description');
if (!html.includes('Content-Security-Policy')) errors.push('missing Content-Security-Policy meta tag');
if (!/<title>[^<]+<\/title>/.test(notFound)) errors.push('404.html: missing <title>');
if (!/<meta name="robots" content="noindex">/.test(notFound)) {
  errors.push('404.html: missing noindex robots meta tag');
}
if (/<script\b/i.test(notFound)) errors.push('404.html: must not load scripts');
if (!notFound.includes(pagesRoot)) errors.push('404.html: must link back to the deployed site root');
if (!/relay:\s*''/.test(config)) {
  errors.push("site/config.js must ship with an empty relay; use ?relay= for a temporary demo");
}

// Canonical and social-preview metadata.
const meta = new Map();
for (const match of html.matchAll(/<meta\s+([^>]+)>/gi)) {
  const name = match[1].match(/(?:name|property)="([^"]+)"/i);
  const content = match[1].match(/content="([^"]*)"/i);
  if (name && content) meta.set(name[1].toLowerCase(), content[1]);
}
const canonical = html.match(/<link rel="canonical" href="([^"]+)">/i);
if (!canonical || canonical[1] !== pagesRoot) errors.push(`canonical URL must be ${pagesRoot}`);
if (meta.get('og:url') !== pagesRoot) errors.push(`og:url must be ${pagesRoot}`);
if (meta.get('og:type') !== 'website') errors.push('og:type must be website');
if (meta.get('twitter:card') !== 'summary_large_image') {
  errors.push('twitter:card must be summary_large_image');
}

const socialFields = [
  'og:title', 'og:description', 'og:image', 'og:image:alt',
  'twitter:title', 'twitter:description', 'twitter:image', 'twitter:image:alt',
];
for (const field of socialFields) {
  if (!meta.get(field)) errors.push(`missing ${field} metadata`);
}
const socialImage = `${pagesRoot}social-card.png`;
if (meta.get('og:image') !== socialImage) errors.push(`og:image must be ${socialImage}`);
if (meta.get('twitter:image') !== socialImage) errors.push(`twitter:image must be ${socialImage}`);
if (meta.get('og:image:width') !== '1200') errors.push('og:image:width must be 1200');
if (meta.get('og:image:height') !== '630') errors.push('og:image:height must be 630');
const cardSize = pngSize('social-card.png');
if (!cardSize || cardSize.width !== 1200 || cardSize.height !== 630) {
  errors.push(`social-card.png must be a 1200x630 PNG (got ${cardSize ? `${cardSize.width}x${cardSize.height}` : 'invalid PNG'})`);
}

// The manifest must be valid JSON and point only at local icons.
let manifest = null;
try {
  manifest = JSON.parse(read('manifest.webmanifest'));
} catch (error) {
  errors.push(`manifest.webmanifest is not valid JSON: ${error.message}`);
}
if (manifest) {
  for (const field of ['name', 'short_name', 'start_url', 'display', 'theme_color', 'background_color']) {
    if (!manifest[field]) errors.push(`manifest.webmanifest: missing ${field}`);
  }
  if (!Array.isArray(manifest.icons) || manifest.icons.length === 0) {
    errors.push('manifest.webmanifest: missing icons');
  } else {
    for (const icon of manifest.icons) {
      const target = localTarget(icon.src ?? '');
      if (!target) errors.push(`manifest.webmanifest: invalid icon src: ${icon.src}`);
      else if (!fs.existsSync(path.join(site, target))) {
        errors.push(`manifest.webmanifest: missing icon: ${icon.src}`);
      }
    }
  }
}

// Crawler metadata: one canonical page, a sitemap reference, and no 404s.
if (!/^User-agent: \*$/m.test(robots) || !/^Allow: \/$/m.test(robots)) {
  errors.push('robots.txt must allow all crawlers');
}
if (!robots.includes(`Sitemap: ${pagesRoot}sitemap.xml`)) {
  errors.push(`robots.txt must reference ${pagesRoot}sitemap.xml`);
}
const locations = [...sitemap.matchAll(/<loc>([^<]+)<\/loc>/g)].map((match) => match[1]);
if (!locations.includes(pagesRoot)) errors.push(`sitemap.xml must include ${pagesRoot}`);
for (const location of locations) {
  if (!location.startsWith(pagesRoot)) errors.push(`sitemap.xml: unexpected URL: ${location}`);
  if (location.includes('404')) errors.push(`sitemap.xml: must not list the 404 page: ${location}`);
}
const lastmod = sitemap.match(/<lastmod>([^<]+)<\/lastmod>/);
if (!lastmod || !/^\d{4}-\d{2}-\d{2}$/.test(lastmod[1]) || Number.isNaN(Date.parse(lastmod[1]))) {
  errors.push('sitemap.xml: missing or invalid <lastmod>');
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

console.log(`Site check passed: ${checkedPages} pages, ${localAssets} local assets, social card, 404, manifest, sitemap, CSP, no inline scripts, no ephemeral hosts.`);
