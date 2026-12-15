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
const qtZipName = 'revocoin-qt-windows-x64.zip';
const noHomepage = has('--no-homepage');

if (has('--help') || has('-h')) {
  console.log(`Usage: node scripts/publish-github.mjs [options]

Builds the C++ release binaries, packages the Qt wallet for Windows, writes
SHA-256 checksums, updates the GitHub repository description and topics, creates
or updates the release, uploads the assets, and optionally triggers a Render
deploy.

Options:
  --dry-run             print every action without calling GitHub
  --skip-build          use existing binaries
  --skip-metadata       leave description and topics unchanged
  --skip-release        do not create or upload a release
  --no-qt               do not build or upload the Qt wallet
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
  REVOCOIN_REPO               optional owner/name
  QTDIR or QT_ROOT            Qt install prefix containing bin/windeployqt.exe`);
  process.exit(0);
}

const packageJson = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8'));
const version = value('--version', packageJson.version);
const tag = value('--tag', `v${version}`);
const description = value('--description',
  'An independent, fair-launch proof-of-work currency: C++20 node, JavaScript reference, Qt desktop wallet, live public block relay, explorer, and peer sync. No premine. No exchange listing or reliable market price yet.');
const homepageOverride = value('--homepage', process.env.REVOCOIN_HOMEPAGE ?? '').trim();
const renderHook = (process.env.RENDER_DEPLOY_HOOK_URL ?? '').trim();
const token = (process.env.GITHUB_TOKEN ?? process.env.GH_TOKEN ?? '').trim();

const topics = [
  'cryptocurrency', 'proof-of-work', 'cpp', 'cpp20', 'javascript', 'nodejs',
  'qt', 'wallet', 'blockchain', 'utxo', 'block-explorer', 'peer-to-peer',
  'p2p', 'secp256k1', 'cryptography', 'desktop-wallet', 'fair-launch',
  'open-source', 'sha256d', 'revocoin',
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

function findWindeployqt() {
  const candidates = [
    process.env.QTDIR ? path.join(process.env.QTDIR, 'bin', 'windeployqt.exe') : '',
    process.env.QT_ROOT ? path.join(process.env.QT_ROOT, 'bin', 'windeployqt.exe') : '',
    'C:\\Qt\\6.8.0\\msvc2022_64\\bin\\windeployqt.exe',
  ].filter(Boolean);
  for (const candidate of candidates) {
    if (fs.existsSync(candidate)) return candidate;
  }
  try {
    const found = execFileSync('where', ['windeployqt.exe'], {
      encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'],
    }).trim().split(/\r?\n/)[0];
    if (found && fs.existsSync(found)) return found;
  } catch {
    // Not on PATH.
  }
  return '';
}

function findVcRuntime() {
  const roots = [];
  if (process.env.VCToolsRedistDir) roots.push(process.env.VCToolsRedistDir);
  const vswhere = path.join(process.env['ProgramFiles(x86)'] ?? '',
    'Microsoft Visual Studio', 'Installer', 'vswhere.exe');
  if (fs.existsSync(vswhere)) {
    try {
      const installs = JSON.parse(execFileSync(vswhere, ['-latest', '-products', '*', '-format', 'json'], {
        encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'],
      }));
      for (const install of installs) roots.push(path.join(install.installationPath, 'VC', 'Redist', 'MSVC'));
    } catch {
      // Fall through to the common install paths.
    }
  }
  roots.push(
    'C:\\Program Files\\Microsoft Visual Studio\\18\\Insiders\\VC\\Redist\\MSVC',
    'C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Redist\\MSVC',
    'C:\\Program Files\\Microsoft Visual Studio\\2022\\Professional\\VC\\Redist\\MSVC',
    'C:\\Program Files\\Microsoft Visual Studio\\2022\\Enterprise\\VC\\Redist\\MSVC',
  );

  for (const root of roots) {
    if (!fs.existsSync(root)) continue;
    const versions = fs.readdirSync(root)
      .filter((name) => fs.statSync(path.join(root, name)).isDirectory())
      .sort()
      .reverse();
    for (const version of versions) {
      const arch = path.join(root, version, 'x64');
      if (!fs.existsSync(arch)) continue;
      const crt = fs.readdirSync(arch).find((name) => /^Microsoft\.VC.*\.CRT$/i.test(name));
      if (crt) return path.join(arch, crt);
    }
  }
  return '';
}

function buildQt() {
  if (!includeQt || process.platform !== 'win32') return false;
  if (!fs.existsSync(path.join(root, 'build-qt', 'CMakeCache.txt'))) {
    if (!findWindeployqt()) {
      console.log('  Qt not found; skipping the desktop wallet. Install Qt 6, set QTDIR, or pass --no-qt.');
      return false;
    }
    const args = ['-S', '.', '-B', 'build-qt', '-DREVOCoin_BUILD_GUI=ON'];
    const prefix = process.env.QTDIR ?? process.env.QT_ROOT;
    if (prefix) args.push(`-DCMAKE_PREFIX_PATH=${prefix}`);
    run('cmake', args);
  }
  run('cmake', ['--build', 'build-qt', '--config', 'Release', '--target', 'revocoin-qt']);
  return true;
}

function packageQt() {
  const exe = path.join(root, 'build-qt', 'Release', 'revocoin-qt.exe');
  if (!fs.existsSync(exe)) {
    console.log('  desktop wallet executable not found; skipping the portable ZIP');
    return '';
  }
  const deploy = findWindeployqt();
  if (!deploy) throw new Error('windeployqt.exe not found; set QTDIR or pass --no-qt');

  const stageName = 'revocoin-qt-windows-x64';
  const stage = path.join(root, 'dist', stageName);
  fs.rmSync(stage, { recursive: true, force: true });
  fs.mkdirSync(stage, { recursive: true });
  fs.copyFileSync(exe, path.join(stage, 'revocoin-qt.exe'));
  for (const extra of ['README.md', 'LICENSE']) {
    const source = path.join(root, extra);
    if (fs.existsSync(source)) fs.copyFileSync(source, path.join(stage, extra));
  }

  run(deploy, ['--release', '--no-translations', '--compiler-runtime', path.join(stage, 'revocoin-qt.exe')]);

  const vcRuntime = findVcRuntime();
  if (vcRuntime) {
    for (const dll of fs.readdirSync(vcRuntime)) {
      if (!/\.dll$/i.test(dll)) continue;
      fs.copyFileSync(path.join(vcRuntime, dll), path.join(stage, dll));
    }
    console.log(`  copied VC runtime from ${vcRuntime}`);
  } else {
    console.log('  warning: VC runtime not found; the target machine may need the Visual C++ Redistributable');
  }

  fs.writeFileSync(path.join(stage, 'RUN.txt'), [
    'RevoCoin Qt desktop wallet',
    '',
    'Run revocoin-qt.exe.',
    '',
    '  revocoin-qt.exe              use the default profile',
    '  revocoin-qt.exe --demo       isolated demo profile with a local test chain',
    '  revocoin-qt.exe --data-dir PATH',
    '',
    'Default data folder: %APPDATA%\\RevoCoin\\RevoCoin',
    '',
    'RevoCoin is experimental currency software. It has no exchange listing or',
    'reliable market price today, and it has not been audited. Back up your seed',
    'before sending or mining, and never share it.',
    '',
    'Website: https://coolblox.github.io/RevoCoin/',
    'Source:  https://github.com/Coolblox/RevoCoin',
    '',
  ].join('\r\n'));

  const zip = path.join(root, 'dist', qtZipName);
  fs.rmSync(zip, { force: true });
  try {
    run('tar', ['-a', '-cf', zip, '-C', path.join(root, 'dist'), stageName]);
  } catch {
    console.log('  tar could not create the ZIP; falling back to Compress-Archive');
    run('powershell', ['-NoProfile', '-Command',
      `Compress-Archive -Path '${stage}' -DestinationPath '${zip}' -Force`]);
  }
  console.log(`  wrote ${path.relative(root, zip)}`);
  return zip;
}

function assetCandidates() {
  if (process.platform === 'win32') {
    return [
      { file: 'build/Release/revocoin.exe', include: true },
      { file: 'build/Release/revocoin_tests.exe', include: true },
      { file: `dist/${qtZipName}`, include: includeQt },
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
  console.log('\n[1/6] Building release binaries');
  if (!fs.existsSync(path.join(root, 'build', 'CMakeCache.txt'))) {
    run('cmake', ['-S', '.', '-B', 'build']);
  }
  run('cmake', ['--build', 'build', '--config', 'Release']);
  const builtQt = buildQt();

  console.log('\n[2/6] Packaging the desktop wallet');
  if (builtQt) {
    const zip = packageQt();
    if (!zip) console.log('  portable ZIP skipped');
  } else {
    console.log('  desktop wallet packaging skipped');
  }
  assets = findAssets();
} else if (dryRun) {
  console.log('\n[1/6] Build skipped in dry-run mode');
  console.log('\n[2/6] Desktop wallet packaging skipped in dry-run mode');
} else {
  console.log('\n[1/6] Build skipped');
  console.log('\n[2/6] Desktop wallet packaging skipped');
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
  console.log('\n[3/6] SHA-256 checksums');
  for (const line of lines) console.log(`  ${line}`);
  console.log(`  ${dryRun ? 'would write' : 'wrote'} ${path.relative(root, checksumFile)}`);
  uploads.push(checksumFile);
} else {
  console.log('\n[3/6] Checksums skipped');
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
  console.log('\n[4/6] Repository metadata');
  console.log(`  would set description: ${description}`);
  if (homepage) console.log(`  would set homepage: ${homepage}`);
  console.log(`  would set ${topics.length} topics: ${topics.join(', ')}`);

  console.log('\n[5/6] Release assets');
  if (skipRelease) {
    console.log('  release publishing skipped');
  } else {
    console.log('  would create or update the release and upload:');
    for (const file of uploads) console.log(`    ${path.basename(file)}`);
  }

  console.log('\n[6/6] Optional deploy');
  console.log(renderHook ? '  would trigger the Render deploy hook' : '  no RENDER_DEPLOY_HOOK_URL set');
  console.log('\nNo changes made.');
  process.exit(0);
}

if (!skipMetadata) {
  console.log('\n[4/6] Repository metadata');
  const patch = { description };
  if (homepage) patch.homepage = homepage;
  await api('PATCH', `/repos/${repo}`, patch);
  await api('PUT', `/repos/${repo}/topics`, { names: topics });
  console.log(`  description and ${topics.length} topics updated`);
} else {
  console.log('\n[4/6] Repository metadata skipped');
}

if (!skipRelease) {
  console.log('\n[5/6] Release and assets');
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
  console.log('\n[5/6] Release skipped');
}

console.log('\n[6/6] Optional deploy');
if (renderHook) {
  const response = await fetch(renderHook, { method: 'POST' });
  if (!response.ok) throw new Error(`Render deploy hook failed (${response.status}): ${await response.text()}`);
  console.log('  Render deploy triggered');
} else {
  console.log('  no RENDER_DEPLOY_HOOK_URL set');
}

console.log('\nDone.');
