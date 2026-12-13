#!/usr/bin/env node
// One-command GitHub publisher for RevoCoin.
//
// It builds the Windows release binaries, writes SHA-256 checksums, updates the
// repository description and topics, creates or updates the release for the
// current package version, uploads the assets, and optionally triggers a Render
// deploy.  No third-party packages are required.
//
//   npm run publish:github
//   npm run publish:github:dry
//
// Authentication: set GITHUB_TOKEN (or GH_TOKEN), or put it in .env.
// A classic token needs the `repo` scope.  A fine-grained token needs
// Contents: read/write and Administration: read/write.
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));

function loadDotEnv() {
  const file = path.join(root, '.env');
  if (!fs.existsSync(file)) return;
  for (const line of fs.readFileSync(file, 'utf8').split(/\r?\n/)) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith('#')) continue;
    const separator = trimmed.indexOf('=');
    if (separator <= 0) continue;
    const key = trimmed.slice(0, separator).trim();
    let value = trimmed.slice(separator + 1).trim();
    if (value.length >= 2 &&
      ((value.startsWith('"') && value.endsWith('"')) ||
       (value.startsWith("'") && value.endsWith("'")))) {
      value = value.slice(1, -1);
    }
    if (!(key in process.env)) process.env[key] = value;
  }
}

loadDotEnv();

const argv = process.argv.slice(2);
const has = (name) => argv.includes(name);
const value = (name, fallback) => {
  const index = argv.indexOf(name);
  if (index < 0 || index + 1 >= argv.length || argv[index + 1].startsWith('--')) return fallback;
  return argv[index + 1];
};

const dryRun = has('--dry-run');
const skipBuild = has('--skip-build');
const skipMetadata = has('--skip-metadata');
const skipRelease = has('--skip-release');
const allowDirty = has('--allow-dirty');
const includeQt = !has('--no-qt');
const noHomepage = has('--no-homepage');

if (has('--help') || has('-h')) {
  console.log(`Usage: node scripts/publish-github.mjs [options]

Builds the C++ release binaries, writes SHA-256 checksums, updates the GitHub
repository description and topics, creates or updates the release, uploads the
assets, and optionally triggers a Render deploy.

Options:
  --dry-run             print every action without calling GitHub
  --skip-build          use existing binaries
  --skip-metadata       leave description and topics unchanged
  --skip-release        do not create or upload a release
  --no-qt               do not upload revocoin-qt.exe
  --allow-dirty         allow publishing from an uncommitted working tree
  --repo owner/name     GitHub repository (default: origin remote)
  --tag vX.Y.Z          release tag (default: v + package.json version)
  --version X.Y.Z       version used for the default tag
  --notes path          release notes Markdown file
  --title text          release title (default: first heading in notes)
  --homepage URL        repository website (default: the repo's GitHub Pages URL)
  --no-homepage         leave the repository website unchanged
  --description text    repository description

Environment:
  GITHUB_TOKEN or GH_TOKEN    required when metadata or release publishing runs
  REVOCOIN_HOMEPAGE           optional repository website
  RENDER_DEPLOY_HOOK_URL      optional Render deploy hook
  REVOCOIN_REPO               optional owner/name`);
  process.exit(0);
}

const packageJson = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8'));
const version = value('--version', packageJson.version);
const tag = value('--tag', `v${version}`);
const description = value('--description',
  'A separate, educational Bitcoin-whitepaper-style chain: C++20 node, JavaScript reference implementation, Qt wallet, block explorer, and peer sync with cumulative-work fork choice. No premine. No real monetary value.');
const homepageOverride = value('--homepage', process.env.REVOCOIN_HOMEPAGE ?? '').trim();
const renderHook = (process.env.RENDER_DEPLOY_HOOK_URL ?? '').trim();
const token = (process.env.GITHUB_TOKEN ?? process.env.GH_TOKEN ?? '').trim();

const topics = [
  'bitcoin', 'blockchain', 'cryptocurrency', 'cpp', 'cpp20', 'javascript',
  'nodejs', 'education', 'proof-of-work', 'utxo', 'block-explorer',
  'peer-to-peer', 'qt', 'cryptography', 'secp256k1', 'whitepaper',
  'blockchain-demo', 'learning-project', 'revocoin',
];

function detectRepo() {
  try {
    const remote = execFileSync('git', ['remote', 'get-url', 'origin'], {
      cwd: root, encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'],
    }).trim();
    const match = remote.match(/github\.com[:/]([^/]+)\/([^/]+?)(?:\.git)?$/);
    return match ? `${match[1]}/${match[2]}` : '';
  } catch {
    return '';
  }
}

function gitOutput(args) {
  try {
    return execFileSync('git', args, {
      cwd: root, encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'],
    }).trim();
  } catch {
    return '';
  }
}

const repo = value('--repo', process.env.REVOCOIN_REPO ?? detectRepo());
if (!/^[^/\s]+\/[^/\s]+$/.test(repo)) {
  console.error('error: cannot determine the GitHub repository; pass --repo owner/name.');
  process.exit(1);
}

// A project site lives at https://<owner>.github.io/<repo>/.  This is the
// stable front door; keep it independent of any tunnel or demo deployment.
const [repoOwner, repoName] = repo.split('/');
const pagesHomepage = `https://${repoOwner.toLowerCase()}.github.io/${repoName}/`;
const homepage = noHomepage ? '' : (homepageOverride || pagesHomepage);

const dirty = gitOutput(['status', '--porcelain']) !== '';
if (dirty) {
  if (dryRun) {
    console.log('note: working tree has uncommitted changes; commit and push before publishing.');
  } else if (!allowDirty) {
    console.error('error: working tree has uncommitted changes.');
    console.error('Commit and push first so the release matches the tagged source, or pass --allow-dirty.');
    process.exit(1);
  }
}

const needsApi = !skipMetadata || !skipRelease;
if (!dryRun && !token && needsApi) {
  console.error('error: GITHUB_TOKEN or GH_TOKEN is required.');
  console.error('Create a classic token with the repo scope:');
  console.error('  https://github.com/settings/tokens/new?scopes=repo&description=RevoCoin%20publisher');
  console.error('Then copy .env.example to .env and set GITHUB_TOKEN, or export it.');
  console.error('Fine-grained tokens need Contents and Administration read/write.');
  console.error('See docs/GITHUB.md for details.');
  process.exit(1);
}

const notesPath = path.resolve(root, value('--notes', path.join('docs', 'releases', `${tag}.md`)));
if (!fs.existsSync(notesPath)) {
  console.error(`error: release notes not found: ${notesPath}`);
  process.exit(1);
}
const notes = fs.readFileSync(notesPath, 'utf8').trim();
const heading = notes.match(/^#\s+(.+)\r?\n/);
const title = value('--title', heading ? heading[1].trim() : `RevoCoin ${tag}`);
const body = `${notes.replace(/^#\s+.*(?:\r?\n)+/, '').trim()}\n`;

function run(command, args) {
  console.log(`  $ ${command} ${args.join(' ')}`);
  execFileSync(command, args, { cwd: root, stdio: 'inherit' });
}

function assetCandidates() {
  if (process.platform === 'win32') {
    return [
      { file: 'build/Release/revocoin.exe', include: true },
      { file: 'build/Release/revocoin_tests.exe', include: true },
      { file: 'build-qt/Release/revocoin-qt.exe', include: includeQt },
    ];
  }
  return [
    { file: 'build/revocoin', include: true },
    { file: 'build/revocoin_tests', include: true },
    { file: 'build-qt/revocoin-qt', include: includeQt },
  ];
}

function findAssets() {
  return assetCandidates()
    .filter((candidate) => candidate.include && fs.existsSync(path.join(root, candidate.file)))
    .map((candidate) => path.join(root, candidate.file));
}

let assets = findAssets();

console.log(`RevoCoin GitHub publish${dryRun ? ' (dry run)' : ''}`);
console.log(`  repository: ${repo}`);
console.log(`  release:    ${tag}`);
console.log(`  title:      ${title}`);
console.log(`  homepage:   ${homepage || '(unchanged)'}`);

if (!skipBuild && !dryRun) {
  console.log('\n[1/5] Building C++ release binaries');
  if (!fs.existsSync(path.join(root, 'build', 'CMakeCache.txt'))) {
    run('cmake', ['-S', '.', '-B', 'build']);
  }
  run('cmake', ['--build', 'build', '--config', 'Release']);
  assets = findAssets();
} else if (dryRun) {
  console.log('\n[1/5] Build skipped in dry-run mode');
} else {
  console.log('\n[1/5] Build skipped');
}

if (!skipRelease && assets.length === 0) {
  console.error('\nerror: no release binaries found. Run without --skip-build, or build first.');
  process.exit(1);
}

function sha256(file) {
  return createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

const uploads = [...assets];
if (!skipRelease && assets.length > 0) {
  const lines = assets.map((file) => `${sha256(file)}  ${path.basename(file)}`);
  const checksumFile = path.join(root, 'dist', 'SHA256SUMS.txt');
  if (!dryRun) {
    fs.mkdirSync(path.dirname(checksumFile), { recursive: true });
    fs.writeFileSync(checksumFile, `${lines.join('\n')}\n`);
  }
  console.log('\n[2/5] SHA-256 checksums');
  for (const line of lines) console.log(`  ${line}`);
  console.log(`  ${dryRun ? 'would write' : 'wrote'} ${path.relative(root, checksumFile)}`);
  uploads.push(checksumFile);
} else {
  console.log('\n[2/5] Checksums skipped');
}

const apiBase = 'https://api.github.com';
const headers = {
  authorization: `Bearer ${token}`,
  accept: 'application/vnd.github+json',
  'x-github-api-version': '2022-11-28',
  'user-agent': 'revocoin-publish',
};

async function api(method, route, payload) {
  const response = await fetch(`${apiBase}${route}`, {
    method,
    headers: { ...headers, ...(payload ? { 'content-type': 'application/json' } : {}) },
    body: payload ? JSON.stringify(payload) : undefined,
  });
  const text = await response.text();
  let result;
  try {
    result = JSON.parse(text);
  } catch {
    result = text;
  }
  if (!response.ok) {
    const message = typeof result === 'string' ? result : result.message ?? JSON.stringify(result);
    const error = new Error(`${method} ${route} failed (${response.status}): ${message}`);
    error.status = response.status;
    throw error;
  }
  return result;
}

async function uploadAsset(releaseId, file) {
  const name = path.basename(file);
  const response = await fetch(
    `https://uploads.github.com/repos/${repo}/releases/${releaseId}/assets?name=${encodeURIComponent(name)}`,
    {
      method: 'POST',
      headers: {
        ...headers,
        'content-type': 'application/octet-stream',
      },
      body: fs.readFileSync(file),
    },
  );
  if (!response.ok) {
    throw new Error(`upload ${name} failed (${response.status}): ${await response.text()}`);
  }
  return response.json();
}

if (dryRun) {
  console.log('\n[3/5] Repository metadata');
  console.log(`  would set description: ${description}`);
  if (homepage) console.log(`  would set homepage: ${homepage}`);
  console.log(`  would set ${topics.length} topics: ${topics.join(', ')}`);

  console.log('\n[4/5] Release assets');
  if (skipRelease) {
    console.log('  release publishing skipped');
  } else {
    console.log('  would create or update the release and upload:');
    for (const file of uploads) console.log(`    ${path.basename(file)}`);
  }

  console.log('\n[5/5] Optional deploy');
  console.log(renderHook ? '  would trigger the Render deploy hook' : '  no RENDER_DEPLOY_HOOK_URL set');
  console.log('\nNo changes made.');
  process.exit(0);
}

if (!skipMetadata) {
  console.log('\n[3/5] Repository metadata');
  const patch = { description };
  if (homepage) patch.homepage = homepage;
  await api('PATCH', `/repos/${repo}`, patch);
  await api('PUT', `/repos/${repo}/topics`, { names: topics });
  console.log(`  description and ${topics.length} topics updated`);
} else {
  console.log('\n[3/5] Repository metadata skipped');
}

if (!skipRelease) {
  console.log('\n[4/5] Release and assets');
  let release = null;
  try {
    release = await api('GET', `/repos/${repo}/releases/tags/${encodeURIComponent(tag)}`);
    console.log(`  updating existing release ${release.id}`);
  } catch (error) {
    if (error.status !== 404) throw error;
  }

  if (release) {
    release = await api('PATCH', `/repos/${repo}/releases/${release.id}`, {
      name: title, body,
    });
  } else {
    release = await api('POST', `/repos/${repo}/releases`, {
      tag_name: tag,
      target_commitish: 'main',
      name: title,
      body,
      draft: true,
      prerelease: false,
    });
    console.log(`  created draft release ${release.id}`);
  }

  const attached = await api('GET', `/repos/${repo}/releases/${release.id}/assets?per_page=100`);
  for (const file of uploads) {
    const name = path.basename(file);
    const previous = attached.find((asset) => asset.name === name);
    if (previous) await api('DELETE', `/repos/${repo}/releases/assets/${previous.id}`);
    const uploaded = await uploadAsset(release.id, file);
    console.log(`  uploaded ${uploaded.name} (${uploaded.size} bytes)`);
  }

  release = await api('PATCH', `/repos/${repo}/releases/${release.id}`, {
    name: title, body, draft: false, prerelease: false,
  });
  console.log(`  release URL: ${release.html_url}`);
} else {
  console.log('\n[4/5] Release skipped');
}

console.log('\n[5/5] Optional deploy');
if (renderHook) {
  const response = await fetch(renderHook, { method: 'POST' });
  if (!response.ok) throw new Error(`Render deploy hook failed (${response.status}): ${await response.text()}`);
  console.log('  Render deploy triggered');
} else {
  console.log('  no RENDER_DEPLOY_HOOK_URL set');
}

console.log('\nDone.');
