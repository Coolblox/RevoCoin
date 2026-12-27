import test from 'node:test';
import assert from 'node:assert/strict';

import {
  DEFAULT_PROGRESS_INTERVAL_SECONDS,
  createProgressReporter,
  formatCount,
  formatHashRate,
  formatProgressLine,
} from '../src/miner-progress.js';

test('mining progress formats hash counts, rates, and lines', () => {
  assert.equal(DEFAULT_PROGRESS_INTERVAL_SECONDS, 5);
  assert.equal(formatCount(0), '0');
  assert.equal(formatCount(8_192), '8,192');
  assert.equal(formatCount(1_234_567), '1,234,567');
  assert.equal(formatHashRate(0), '0 H/s');
  assert.equal(formatHashRate(950), '950 H/s');
  assert.equal(formatHashRate(12_345.6), '12.3 kH/s');
  assert.equal(formatHashRate(125_696), '125.7 kH/s');
  assert.equal(formatHashRate(1_530_000), '1.53 MH/s');
  assert.equal(
    formatProgressLine({ block: 2, blocks: 5, height: 34_389, tries: 1_638_400, hashesPerSecond: 136_533.333 }),
    'Mining block 2 of 5: height 34389, 1,638,400 hashes tried, 136.5 kH/s',
  );
  assert.equal(
    formatProgressLine({ block: 3, blocks: 0, height: 9, tries: 8_192, hashesPerSecond: 512 }),
    'Mining block 3: height 9, 8,192 hashes tried, 512 H/s',
  );
});

test('the CLI progress reporter throttles lines and resets each attempt', () => {
  let clock = 1_000;
  const lines = [];
  const reporter = createProgressReporter({
    intervalSeconds: 5,
    write: (line) => lines.push(line),
    now: () => clock,
  });
  assert.equal(reporter.enabled, true);

  // A block finishing inside the interval stays quiet.
  reporter.begin({ block: 1, blocks: 2, height: 101 });
  clock += 1_000;
  assert.equal(reporter.progress(8_192, { block: 1, blocks: 2, height: 101 }), false);
  assert.deepEqual(lines, []);

  // Once five seconds have elapsed, one line is written and repeats are throttled.
  clock = 6_000;
  assert.equal(reporter.progress(65_536, { block: 1, blocks: 2, height: 101 }), true);
  assert.deepEqual(lines, ['Mining block 1 of 2: height 101, 65,536 hashes tried, 13.1 kH/s\n']);
  clock += 4_000;
  assert.equal(reporter.progress(100_000), false);
  clock += 1_000;
  assert.equal(reporter.progress(140_000), true);
  assert.equal(lines[1], 'Mining block 1 of 2: height 101, 140,000 hashes tried, 14.0 kH/s\n');

  // tries=0 marks a fresh attempt/height and resets the timer (remote miner).
  clock = 12_000;
  assert.equal(reporter.progress(0, { block: 2, blocks: 2, height: 102, attempt: 1 }), false);
  clock += 5_000;
  assert.equal(reporter.progress(8_192), true);
  assert.equal(lines[2], 'Mining block 2 of 2: height 102, 8,192 hashes tried, 1.6 kH/s\n');

  // Continuous mining omits the total, and a retry restarts the baseline.
  reporter.begin({ block: 3, blocks: 0, height: 103 });
  assert.equal(reporter.progress(5_000), false);
  clock += 2_000;
  assert.equal(reporter.progress(0, { block: 3, blocks: 0, height: 103, attempt: 2 }), false);
  clock += 5_000;
  assert.equal(reporter.progress(100_000), true);
  assert.equal(lines[3], 'Mining block 3: height 103, 100,000 hashes tried, 20.0 kH/s\n');
  assert.equal(lines.length, 4);
});

test('a zero progress interval disables the reporter and invalid values are rejected', () => {
  let calls = 0;
  const reporter = createProgressReporter({
    intervalSeconds: 0,
    write: () => { calls += 1; },
    now: () => 0,
  });
  assert.equal(reporter.enabled, false);
  reporter.begin({ block: 1, blocks: 1, height: 1 });
  assert.equal(reporter.progress(100_000), false);
  assert.equal(reporter.progress(0, { block: 1, blocks: 1, height: 1 }), false);
  assert.equal(calls, 0);
  assert.throws(() => createProgressReporter({ intervalSeconds: -1 }), /progress interval/);
  assert.throws(() => createProgressReporter({ intervalSeconds: Number.NaN }), /progress interval/);
});
