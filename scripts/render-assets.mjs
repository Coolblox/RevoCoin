#!/usr/bin/env node
// Render the static site's preview and social card with a local Chromium
// browser.  This is optional tooling: the generated PNGs are committed, so
// neither CI nor a normal checkout needs a browser.  No npm packages.
//
//   npm run assets
//   REVOCOIN_BROWSER="C:\path\to\msedge.exe" npm run assets
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));

const candidates = [
  process.env.REVOCOIN_BROWSER,
  process.env.EDGE_PATH,
  process.env.CHROME_PATH,
  process.platform === 'win32' ? path.join(process.env['ProgramFiles(x86)'] ?? '', 'Microsoft/Edge/Application/msedge.exe') : null,
  process.platform === 'win32' ? path.join(process.env.ProgramFiles ?? '', 'Microsoft/Edge/Application/msedge.exe') : null,
  process.platform === 'win32' ? path.join(process.env.LOCALAPPDATA ?? '', 'Microsoft/Edge/Application/msedge.exe') : null,
  process.platform === 'win32' ? path.join(process.env.ProgramFiles ?? '', 'Google/Chrome/Application/chrome.exe') : null,
  process.platform === 'win32' ? path.join(process.env['ProgramFiles(x86)'] ?? '', 'Google/Chrome/Application/chrome.exe') : null,
  process.platform === 'darwin' ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : null,
  process.platform === 'darwin' ? '/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge' : null,
  '/usr/bin/google-chrome',
  '/usr/bin/chromium',
  '/usr/bin/chromium-browser',
  '/usr/bin/microsoft-edge',
];

const browser = candidates.find((candidate) => candidate && fs.existsSync(candidate));
if (!browser) {
  console.error('No Chromium-based browser found. Set REVOCOIN_BROWSER to Edge or Chrome.');
  process.exit(1);
}

const jobs = [
  {
    source: path.join(root, 'site', 'index.html'),
    target: path.join(root, 'docs', 'assets', 'site-preview.png'),
    width: 1440,
    height: 800,
    label: 'site preview',
  },
  {
    source: path.join(root, 'scripts', 'social-card.html'),
    target: path.join(root, 'site', 'social-card.png'),
    width: 1200,
    height: 630,
    label: 'social card',
  },
];

function pngSize(file) {
  const data = fs.readFileSync(file);
  if (data.length < 24 || data.toString('ascii', 1, 4) !== 'PNG') return null;
  return { width: data.readUInt32BE(16), height: data.readUInt32BE(20) };
}

function render(job) {
  fs.mkdirSync(path.dirname(job.target), { recursive: true });
  if (fs.existsSync(job.target)) fs.rmSync(job.target);

  const args = [
    '--headless=new',
    '--disable-gpu',
    '--no-first-run',
    '--no-default-browser-check',
    '--hide-scrollbars',
    '--force-device-scale-factor=1',
    '--virtual-time-budget=2500',
    `--window-size=${job.width},${job.height}`,
    `--screenshot=${job.target}`,
    pathToFileURL(job.source).href,
  ];

  execFileSync(browser, args, {
    cwd: root,
    stdio: 'ignore',
    timeout: 60_000,
    windowsHide: true,
  });

  if (!fs.existsSync(job.target)) {
    throw new Error(`browser did not write ${path.relative(root, job.target)}`);
  }
  const size = pngSize(job.target);
  if (!size || size.width !== job.width || size.height !== job.height) {
    throw new Error(`expected ${job.width}x${job.height}, got ${size ? `${size.width}x${size.height}` : 'an invalid PNG'}`);
  }
  console.log(`  ${path.relative(root, job.target)}  ${size.width}x${size.height}`);
}

console.log(`Rendering site assets with ${browser}`);
for (const job of jobs) render(job);
console.log('Site assets rendered.');
