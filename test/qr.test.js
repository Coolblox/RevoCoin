import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

import { qrMatrix, qrSvg } from '../src/qr.js';

// SHA-256 of the module matrix, rows joined with "\n" and dark modules as
// "1".  These vectors were produced by this encoder and cross-checked against
// the npm `qrcode@1.5.4` package during development; the package is not a
// dependency of this repository.
const matrixHash = (matrix) => crypto.createHash('sha256')
  .update(matrix.modules.map((row) => row.map((dark) => (dark ? '1' : '0')).join('')).join('\n'))
  .digest('hex');

test('QR matrices match known-good vectors across versions 3, 5, 7, and 8', () => {
  const vectors = [
    ['aMXAqyxWH3mGRJJwSpW5aXbhEXNXeReKCm', 3, 29, '1dc019b9d0417e3b6f172b67c57e277cff303edf572706ac6fec3933988d698f'],
    ['r'.repeat(64), 5, 37, '07f7cd33286ea828b6d469d64b16a4631231a500005b0834a56b0bc81f8c3640'],
    ['r'.repeat(120), 7, 45, 'bb41b237c85b865a81775356711e33b9ceb8680e1482fa1ac2a9a197d1e6a95e'],
    ['r'.repeat(140), 8, 49, '1f0340dd65a5f6936fa397dffaa1027c16b163f61d7200cb2eaeaef1da53a631'],
  ];
  for (const [text, version, size, hash] of vectors) {
    const matrix = qrMatrix(text);
    assert.equal(matrix.version, version);
    assert.equal(matrix.size, size);
    assert.equal(matrix.modules.length, size);
    for (const row of matrix.modules) assert.equal(row.length, size);
    assert.equal(matrixHash(matrix), hash, `matrix hash for ${text.length} characters`);
  }
});

test('QR version selection handles the version 10 boundary', () => {
  // Version 10 level M holds 216 data codewords; the byte-mode header takes
  // 20 bits, so 213 bytes fit and 214 do not.
  const largest = qrMatrix('x'.repeat(213));
  assert.equal(largest.version, 10);
  assert.equal(largest.size, 57);
  assert.throws(() => qrMatrix('x'.repeat(214)), RangeError);
  assert.throws(() => qrMatrix('hello', { ecc: 'H' }), RangeError);
});

test('QR SVG escapes labels and sets a scalable viewBox', () => {
  const svg = qrSvg('aMXAqyxWH3mGRJJwSpW5aXbhEXNXeReKCm', {
    label: 'Pay <b>"Alice"</b> & Co',
  });
  assert.match(svg, /^<svg xmlns="http:\/\/www\.w3\.org\/2000\/svg" viewBox="0 0 37 37"/);
  assert.match(svg, /role="img"/);
  assert.match(svg, /shape-rendering="crispEdges"/);
  assert.match(svg, /<title>Pay &lt;b&gt;&quot;Alice&quot;&lt;\/b&gt; &amp; Co<\/title>/);
  assert.match(svg, /aria-label="Pay &lt;b&gt;&quot;Alice&quot;&lt;\/b&gt; &amp; Co"/);
  assert.doesNotMatch(svg, /<script/i);

  const custom = qrSvg('hello', { margin: 2, dark: '#000000', light: '#ffffff' });
  assert.match(custom, /viewBox="0 0 25 25"/);
  assert.match(custom, /fill="#000000"/);
  assert.match(custom, /aria-label="QR code"/);
});
