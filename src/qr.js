// Tiny dependency-free QR Code encoder (byte mode, error correction level M,
// versions 1-10).  RevoCoin addresses are 34 characters, which fit in a
// version 3 symbol (29x29); the larger versions keep the helper useful for
// longer payloads such as payment URIs.  No third-party packages or network
// calls are involved.

// GF(256) with the QR primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11d).
const EXP = new Uint8Array(512);
const LOG = new Uint8Array(256);
{
  let value = 1;
  for (let i = 0; i < 255; i += 1) {
    EXP[i] = value;
    LOG[value] = i;
    value <<= 1;
    if (value & 0x100) value ^= 0x11d;
  }
  for (let i = 255; i < 512; i += 1) EXP[i] = EXP[i - 255];
}

const gfMul = (left, right) => (left === 0 || right === 0 ? 0 : EXP[LOG[left] + LOG[right]]);

// Block layout for error correction level M.  `blocks` lists [count, data
// codewords per block]; every block also carries `ecc` check codewords.
const ECC_M = {
  1: { ecc: 10, blocks: [[1, 16]] },
  2: { ecc: 16, blocks: [[1, 28]] },
  3: { ecc: 26, blocks: [[1, 44]] },
  4: { ecc: 18, blocks: [[2, 32]] },
  5: { ecc: 24, blocks: [[2, 43]] },
  6: { ecc: 16, blocks: [[4, 27]] },
  7: { ecc: 18, blocks: [[4, 31]] },
  8: { ecc: 22, blocks: [[2, 38], [2, 39]] },
  9: { ecc: 22, blocks: [[3, 36], [2, 37]] },
  10: { ecc: 26, blocks: [[4, 43], [1, 44]] },
};

const ALIGNMENT_CENTERS = {
  1: [], 2: [6, 18], 3: [6, 22], 4: [6, 26], 5: [6, 30],
  6: [6, 34], 7: [6, 22, 38], 8: [6, 24, 42], 9: [6, 26, 46], 10: [6, 28, 50],
};

const dataCodewords = (spec) => spec.blocks.reduce((total, [count, length]) => total + count * length, 0);

function reedSolomon(data, degree) {
  // Generator polynomial: product of (x - α^i) for i in 0..degree-1, with the
  // leading coefficient first.
  let generator = [1];
  for (let i = 0; i < degree; i += 1) {
    const next = new Array(generator.length + 1).fill(0);
    for (let j = 0; j < generator.length; j += 1) {
      next[j] ^= generator[j];
      next[j + 1] ^= gfMul(generator[j], EXP[i]);
    }
    generator = next;
  }
  const remainder = new Array(degree).fill(0);
  for (const byte of data) {
    const factor = byte ^ remainder[0];
    remainder.shift();
    remainder.push(0);
    if (factor !== 0) {
      for (let j = 0; j < degree; j += 1) remainder[j] ^= gfMul(generator[j + 1], factor);
    }
  }
  return remainder;
}

function encodeCodewords(bytes, version, spec) {
  const capacity = dataCodewords(spec);
  const capacityBits = capacity * 8;
  const countBits = version <= 9 ? 8 : 16;
  const bits = [];
  const push = (value, length) => {
    for (let i = length - 1; i >= 0; i -= 1) bits.push((value >>> i) & 1);
  };
  push(0b0100, 4);
  push(bytes.length, countBits);
  for (const byte of bytes) push(byte, 8);
  for (let i = 0; i < 4 && bits.length < capacityBits; i += 1) bits.push(0);
  while (bits.length % 8 !== 0) bits.push(0);
  const codewords = [];
  for (let i = 0; i < bits.length; i += 8) {
    let value = 0;
    for (let j = 0; j < 8; j += 1) value = (value << 1) | bits[i + j];
    codewords.push(value);
  }
  const pad = [0xec, 0x11];
  let padIndex = 0;
  while (codewords.length < capacity) {
    codewords.push(pad[padIndex % 2]);
    padIndex += 1;
  }

  const blocks = [];
  let offset = 0;
  for (const [count, length] of spec.blocks) {
    for (let i = 0; i < count; i += 1) {
      const data = codewords.slice(offset, offset + length);
      offset += length;
      blocks.push({ data, ecc: reedSolomon(data, spec.ecc) });
    }
  }
  const longest = Math.max(...blocks.map((block) => block.data.length));
  const interleaved = [];
  for (let i = 0; i < longest; i += 1) {
    for (const block of blocks) if (i < block.data.length) interleaved.push(block.data[i]);
  }
  for (let i = 0; i < spec.ecc; i += 1) {
    for (const block of blocks) interleaved.push(block.ecc[i]);
  }
  return interleaved;
}

const MASKS = [
  (x, y) => (x + y) % 2 === 0,
  (x, y) => y % 2 === 0,
  (x, y) => x % 3 === 0,
  (x, y) => (x + y) % 3 === 0,
  (x, y) => (Math.floor(x / 3) + Math.floor(y / 2)) % 2 === 0,
  (x, y) => ((x * y) % 2) + ((x * y) % 3) === 0,
  (x, y) => (((x * y) % 2) + ((x * y) % 3)) % 2 === 0,
  (x, y) => (((x + y) % 2) + ((x * y) % 3)) % 2 === 0,
];

// Format information: 5 data bits (error correction level + mask) protected
// by a BCH(15,5) code and XORed with 0x5412.  Level M is 0b00.
function formatBits(mask) {
  const data = mask; // level M contributes two leading zero bits
  let remainder = data;
  for (let i = 0; i < 10; i += 1) {
    remainder = (remainder << 1) ^ ((remainder >>> 9) * 0x537);
  }
  return ((data << 10) | remainder) ^ 0x5412;
}

function versionBits(version) {
  let remainder = version;
  for (let i = 0; i < 12; i += 1) {
    remainder = (remainder << 1) ^ ((remainder >>> 11) * 0x1f25);
  }
  return (version << 12) | remainder;
}

function buildBase(version) {
  const size = version * 4 + 17;
  const modules = Array.from({ length: size }, () => new Array(size).fill(false));
  const fixed = Array.from({ length: size }, () => new Array(size).fill(false));
  const setFixed = (row, col, dark) => {
    if (row < 0 || col < 0 || row >= size || col >= size) return;
    modules[row][col] = dark;
    fixed[row][col] = true;
  };

  const drawFinder = (top, left) => {
    for (let dr = -1; dr <= 7; dr += 1) {
      for (let dc = -1; dc <= 7; dc += 1) {
        const inRing = (dr >= 0 && dr <= 6 && (dc === 0 || dc === 6))
          || (dc >= 0 && dc <= 6 && (dr === 0 || dr === 6));
        const inCore = dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4;
        setFixed(top + dr, left + dc, inRing || inCore);
      }
    }
  };
  drawFinder(0, 0);
  drawFinder(0, size - 7);
  drawFinder(size - 7, 0);

  for (let i = 8; i < size - 8; i += 1) {
    setFixed(6, i, i % 2 === 0);
    setFixed(i, 6, i % 2 === 0);
  }

  const centers = ALIGNMENT_CENTERS[version];
  for (const row of centers) {
    for (const col of centers) {
      const overlapsFinder = (row <= 8 && col <= 8)
        || (row <= 8 && col >= size - 9)
        || (row >= size - 9 && col <= 8);
      if (overlapsFinder) continue;
      for (let dr = -2; dr <= 2; dr += 1) {
        for (let dc = -2; dc <= 2; dc += 1) {
          setFixed(row + dr, col + dc, Math.max(Math.abs(dr), Math.abs(dc)) !== 1);
        }
      }
    }
  }

  // Reserve the format areas so data placement skips them; the real bits are
  // written after the mask is chosen.
  for (let i = 0; i <= 8; i += 1) {
    if (i === 6) continue;
    setFixed(8, i, false);
    setFixed(i, 8, false);
  }
  for (let i = 0; i < 8; i += 1) {
    setFixed(8, size - 1 - i, false);
    setFixed(size - 1 - i, 8, false);
  }
  setFixed(size - 8, 8, true); // always-dark module

  if (version >= 7) {
    const bits = versionBits(version);
    for (let i = 0; i < 18; i += 1) {
      const dark = ((bits >>> i) & 1) !== 0;
      const a = size - 11 + (i % 3);
      const b = Math.floor(i / 3);
      setFixed(b, a, dark);
      setFixed(a, b, dark);
    }
  }
  return { size, modules, fixed };
}

function drawFormat(modules, size, mask) {
  const bits = formatBits(mask);
  const bit = (index) => ((bits >>> index) & 1) !== 0;
  for (let i = 0; i <= 5; i += 1) modules[i][8] = bit(i);
  modules[7][8] = bit(6);
  modules[8][8] = bit(7);
  modules[8][7] = bit(8);
  for (let i = 9; i < 15; i += 1) modules[8][14 - i] = bit(i);
  for (let i = 0; i < 8; i += 1) modules[8][size - 1 - i] = bit(i);
  for (let i = 8; i < 15; i += 1) modules[size - 15 + i][8] = bit(i);
  modules[size - 8][8] = true;
}

function penaltyScore(modules, size) {
  let score = 0;
  const finderA = [true, false, true, true, true, false, true, false, false, false, false];
  const finderB = [false, false, false, false, true, false, true, true, true, false, true];
  const matches = (line, start, pattern) => {
    for (let i = 0; i < pattern.length; i += 1) if (line[start + i] !== pattern[i]) return false;
    return true;
  };

  for (let row = 0; row < size; row += 1) {
    let runColor = modules[row][0];
    let runLength = 1;
    for (let col = 1; col <= size; col += 1) {
      if (col < size && modules[row][col] === runColor) {
        runLength += 1;
        continue;
      }
      if (runLength >= 5) score += 3 + (runLength - 5);
      if (col < size) {
        runColor = modules[row][col];
        runLength = 1;
      }
    }
    for (let start = 0; start + 11 <= size; start += 1) {
      if (matches(modules[row], start, finderA)) score += 40;
      if (matches(modules[row], start, finderB)) score += 40;
    }
  }
  for (let col = 0; col < size; col += 1) {
    let runColor = modules[0][col];
    let runLength = 1;
    for (let row = 1; row <= size; row += 1) {
      if (row < size && modules[row][col] === runColor) {
        runLength += 1;
        continue;
      }
      if (runLength >= 5) score += 3 + (runLength - 5);
      if (row < size) {
        runColor = modules[row][col];
        runLength = 1;
      }
    }
    for (let start = 0; start + 11 <= size; start += 1) {
      const line = new Array(11);
      for (let i = 0; i < 11; i += 1) line[i] = modules[start + i][col];
      if (matches(line, 0, finderA)) score += 40;
      if (matches(line, 0, finderB)) score += 40;
    }
  }
  for (let row = 0; row < size - 1; row += 1) {
    for (let col = 0; col < size - 1; col += 1) {
      const color = modules[row][col];
      if (modules[row][col + 1] === color && modules[row + 1][col] === color
        && modules[row + 1][col + 1] === color) score += 3;
    }
  }
  let dark = 0;
  for (const row of modules) for (const cell of row) if (cell) dark += 1;
  const total = size * size;
  const k = Math.ceil(Math.abs(dark * 20 - total * 10) / total) - 1;
  score += Math.max(0, k) * 10;
  return score;
}

const getBit = (byte, index) => ((byte >>> index) & 1) !== 0;

// Returns { size, modules } where modules[row][col] is true for a dark module.
export function qrMatrix(text, { ecc = 'M' } = {}) {
  if (ecc !== 'M') throw new RangeError('only error correction level M is supported');
  const bytes = [...Buffer.from(String(text), 'utf8')];
  let version = 0;
  for (let candidate = 1; candidate <= 10; candidate += 1) {
    const spec = ECC_M[candidate];
    const countBits = candidate <= 9 ? 8 : 16;
    const needed = 4 + countBits + bytes.length * 8;
    if (needed <= dataCodewords(spec) * 8) {
      version = candidate;
      break;
    }
  }
  if (!version) throw new RangeError('text is too long for a version 1-10 QR symbol');

  const codewords = encodeCodewords(bytes, version, ECC_M[version]);
  const { size, modules, fixed } = buildBase(version);

  let bitIndex = 0;
  const totalBits = codewords.length * 8;
  for (let right = size - 1; right >= 1; right -= 2) {
    if (right === 6) right = 5;
    for (let vertical = 0; vertical < size; vertical += 1) {
      for (let offset = 0; offset < 2; offset += 1) {
        const col = right - offset;
        const upward = ((right + 1) & 2) === 0;
        const row = upward ? size - 1 - vertical : vertical;
        if (fixed[row][col]) continue;
        if (bitIndex < totalBits) {
          modules[row][col] = getBit(codewords[bitIndex >>> 3], 7 - (bitIndex & 7));
          bitIndex += 1;
        } else {
          modules[row][col] = false; // remainder bits
        }
      }
    }
  }

  let best = null;
  let bestScore = Infinity;
  for (let mask = 0; mask < 8; mask += 1) {
    const candidate = modules.map((row, rowIndex) =>
      row.map((value, colIndex) => (
        fixed[rowIndex][colIndex] || !MASKS[mask](colIndex, rowIndex) ? value : !value
      )));
    drawFormat(candidate, size, mask);
    const score = penaltyScore(candidate, size);
    if (score < bestScore) {
      bestScore = score;
      best = candidate;
    }
  }
  return { size, version, modules: best };
}

const escapeXml = (value) => String(value).replace(/[&<>"']/g, (character) => ({
  '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
}[character]));

export function qrSvg(text, {
  ecc = 'M',
  margin = 4,
  dark = '#0b0e13',
  light = '#ffffff',
  label = '',
} = {}) {
  const { size, modules } = qrMatrix(text, { ecc });
  const extent = size + margin * 2;
  let path = '';
  for (let row = 0; row < size; row += 1) {
    for (let col = 0; col < size; col += 1) {
      if (modules[row][col]) {
        path += `M${col + margin} ${row + margin}h1v1h-1z`;
      }
    }
  }
  const title = label ? `<title>${escapeXml(label)}</title>` : '';
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${extent} ${extent}" role="img" aria-label="${escapeXml(label || 'QR code')}" shape-rendering="crispEdges">${title}<rect width="${extent}" height="${extent}" fill="${escapeXml(light)}"/><path d="${path}" fill="${escapeXml(dark)}"/></svg>`;
}
