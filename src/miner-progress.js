export const DEFAULT_PROGRESS_INTERVAL_SECONDS = 5;

export function formatHashRate(hashesPerSecond) {
  const rate = Number(hashesPerSecond);
  if (!Number.isFinite(rate) || rate <= 0) return '0 H/s';
  if (rate >= 1_000_000) return `${(rate / 1_000_000).toFixed(2)} MH/s`;
  if (rate >= 1_000) return `${(rate / 1_000).toFixed(1)} kH/s`;
  return `${Math.round(rate)} H/s`;
}

export function formatCount(value) {
  const count = Math.max(0, Math.trunc(Number(value) || 0));
  return String(count).replace(/\B(?=(\d{3})+(?!\d))/g, ',');
}

export function formatProgressLine({ block, blocks = 0, height, tries, hashesPerSecond }) {
  const label = blocks > 0 ? `Mining block ${block} of ${blocks}` : `Mining block ${block}`;
  return `${label}: height ${height}, ${formatCount(tries)} hashes tried, ${formatHashRate(hashesPerSecond)}`;
}

// Throttled stderr progress for command-line miners. `progress(0, info)` starts
// a new attempt (used by the remote miner before each proof-of-work search);
// positive `tries` values come from the core mining callback every 8,192
// hashes and at solve.
export function createProgressReporter({
  intervalSeconds = DEFAULT_PROGRESS_INTERVAL_SECONDS,
  write = (line) => process.stderr.write(line),
  now = () => Date.now(),
} = {}) {
  if (!Number.isFinite(intervalSeconds) || intervalSeconds < 0) {
    throw new Error('progress interval must be zero or a positive number of seconds');
  }
  const intervalMs = intervalSeconds * 1000;
  const enabled = intervalMs > 0;
  let startedAt = 0;
  let lastWriteAt = null;
  let block = 0;
  let blocks = 0;
  let height = 0;

  function begin(info = {}) {
    startedAt = now();
    lastWriteAt = null;
    if (info.block !== undefined) block = info.block;
    if (info.blocks !== undefined) blocks = info.blocks;
    if (info.height !== undefined) height = info.height;
    return enabled;
  }

  function progress(tries, info = {}) {
    if (!enabled) return false;
    if (!(tries > 0)) {
      begin(info);
      return false;
    }
    if (info.block !== undefined) block = info.block;
    if (info.blocks !== undefined) blocks = info.blocks;
    if (info.height !== undefined) height = info.height;
    const timestamp = now();
    const elapsedMs = timestamp - startedAt;
    if (elapsedMs < intervalMs) return false;
    if (lastWriteAt !== null && timestamp - lastWriteAt < intervalMs) return false;
    lastWriteAt = timestamp;
    const hashesPerSecond = elapsedMs > 0 ? (tries * 1000) / elapsedMs : 0;
    write(`${formatProgressLine({ block, blocks, height, tries, hashesPerSecond })}\n`);
    return true;
  }

  return { enabled, begin, progress };
}
