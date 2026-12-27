// RevoCoin reference implementation.
//
// This module follows the Bitcoin whitepaper's design: a hash-linked chain of
// blocks, Merkle commitments, SHA-256 proof-of-work, UTXO ownership proven by
// secp256k1 signatures, halving issuance, fees, and coinbase maturity.
// It is intentionally a separate chain and never talks to Bitcoin.

import crypto from 'node:crypto';

export const COIN = 100_000_000;
export const MAX_MONEY = 21_000_000 * COIN;
export const INITIAL_SUBSIDY = 50 * COIN;
export const HALVING_INTERVAL = 210_000;
export const COINBASE_MATURITY = 100;

export const TARGET_SPACING = 600;
export const RETARGET_INTERVAL = 2016;
export const TARGET_TIMESPAN = RETARGET_INTERVAL * TARGET_SPACING;
export const POW_LIMIT_BITS = 0x1f00ffff;
export const MAX_FUTURE_BLOCK_TIME = 2 * 60 * 60;

export const MAX_BLOCK_BYTES = 1_000_000;
export const MAX_TX_BYTES = 100_000;
export const MAX_BLOCK_TRANSACTIONS = 10_000;
export const MAX_TX_INPUTS = 1_000;
export const MAX_TX_OUTPUTS = 1_000;
export const MAX_MEMPOOL_BYTES = 10_000_000;
export const MAX_MEMPOOL_TRANSACTIONS = 5_000;

// Conservative wire-size budgets for coin selection.  A signed input carries a
// compressed public key (33 bytes) and a low-S DER signature (at most 71
// bytes; 72 leaves a byte of headroom), so selection can guarantee a
// transaction fits MAX_TX_BYTES before any signatures are created.  These
// match TX_BASE_BYTES / TX_OUTPUT_BYTES / MAX_SIGNED_INPUT_BYTES in wallet.hpp.
export const TX_BASE_BYTES = 16;
export const TX_OUTPUT_BYTES = 28;
export const MAX_SIGNED_INPUT_BYTES = 32 + 4 + 4 + 33 + 4 + 72;

// Maximum inputs that fit in one transaction with the given output count.
export function maxTransactionInputs(outputCount) {
  if (!Number.isSafeInteger(outputCount) || outputCount < 0 || outputCount > MAX_TX_OUTPUTS) return 0;
  const fixed = TX_BASE_BYTES + outputCount * TX_OUTPUT_BYTES;
  if (fixed >= MAX_TX_BYTES) return 0;
  return Math.min(MAX_TX_INPUTS, Math.floor((MAX_TX_BYTES - fixed) / MAX_SIGNED_INPUT_BYTES));
}

// Largest total input value (payment plus fee) that can move in one
// transaction with `paymentOutputs` recipient outputs and optional change.
export function maxSingleTransactionValue(coins, paymentOutputs = 1) {
  if (!Number.isSafeInteger(paymentOutputs) || paymentOutputs < 1) {
    throw new Error('at least one payment output is required');
  }
  const maxInputs = maxTransactionInputs(paymentOutputs + 1);
  if (maxInputs === 0) return 0;
  return [...coins]
    .sort((left, right) => right.amount - left.amount)
    .slice(0, maxInputs)
    .reduce((total, coin) => total + coin.amount, 0);
}

// Largest-first coin selection capped at the number of inputs that fit in one
// transaction.  Reports insufficient spendable balance separately from a
// payment that is simply too large for a single transaction.
export function selectSpendableCoins(coins, target, paymentOutputs = 1) {
  if (!Number.isSafeInteger(target) || target <= 0) throw new Error('payment is out of range');
  const maxInputs = maxTransactionInputs(paymentOutputs + 1);
  if (maxInputs === 0) throw new Error('transaction is too large: output limit leaves no room for inputs');
  const sorted = [...coins].sort((left, right) => right.amount - left.amount);
  let totalSpendable = 0;
  for (const coin of sorted) totalSpendable += coin.amount;
  if (target > totalSpendable) {
    throw new Error(`not enough spendable balance: ${formatAmount(totalSpendable)} RVC is spendable `
      + '(coinbase rewards mature after 100 blocks and pending payments lock their inputs)');
  }
  const selected = [];
  let available = 0;
  let maxTotal = 0;
  for (const coin of sorted) {
    if (selected.length >= maxInputs) break;
    maxTotal += coin.amount;
    if (available < target) {
      selected.push(coin);
      available += coin.amount;
    }
  }
  if (available < target) {
    throw new Error('transaction is too large: this payment needs more coins than fit in one transaction '
      + `(maximum ${formatAmount(maxTotal)} RVC including fee; send a smaller amount)`);
  }
  return { selected, available, maxInputs, totalSpendable, maxTotal };
}

export const ADDRESS_VERSION = 0x52;
export const GENESIS_TIMESTAMP = 1_735_689_600;
export const GENESIS_PREVIOUS_HASH = '00'.repeat(32);
export const GENESIS_MESSAGE = 'RevoCoin genesis: peer-to-peer electronic cash';
export const COINBASE_MESSAGE = 'RevoCoin/1.0';
export const GENESIS_HASH = '00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0';

const ZERO_HASH = '00'.repeat(32);
const SECP256K1_P = 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2fn;
const SECP256K1_N = 0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141n;

const canonical = (value) => JSON.stringify(value);
const assert = (condition, message) => { if (!condition) throw new Error(message); };

export const now = () => Math.floor(Date.now() / 1000);
export const sha256 = (value) => crypto.createHash('sha256').update(value).digest();
export const hash256 = (value) => sha256(sha256(value));
export const hash160 = (value) => crypto.createHash('ripemd160').update(sha256(value)).digest();
export const hashToDisplay = (hash) => Buffer.from(hash, 'hex').reverse().toString('hex');
export const displayToHash = (text) => {
  assert(/^[0-9a-fA-F]{64}$/.test(text), 'a hash must contain 64 hex characters');
  return Buffer.from(text, 'hex').reverse().toString('hex');
};
export const outpointKey = (id, index) => `${id}:${index}`;
export const isZeroHash = (hash) => hash === ZERO_HASH;

// ---------------------------------------------------------------------------
// Binary serialization.  Every committed byte uses the same little-endian
// fixed-width format as the C++ node so both implementations agree.
// ---------------------------------------------------------------------------
const u32 = (value) => {
  const buffer = Buffer.alloc(4);
  buffer.writeUInt32LE(Number(value) >>> 0);
  return buffer;
};
const u64 = (value) => {
  const buffer = Buffer.alloc(8);
  buffer.writeBigUInt64LE(BigInt(Math.trunc(value)));
  return buffer;
};
const bytes = (value) => {
  const buffer = Buffer.from(value);
  return Buffer.concat([u32(buffer.length), buffer]);
};
const text = (value) => bytes(Buffer.from(value, 'utf8'));

function addressHash(address) {
  const decoded = decodeAddress(address);
  if (decoded === null) throw new Error('invalid RevoCoin address');
  return decoded;
}

export function serializeTransaction(tx) {
  const parts = [u32(tx.version ?? 1), u32(tx.lockTime ?? 0), u32(tx.inputs.length)];
  for (const input of tx.inputs) {
    const txid = Buffer.from(input.txId, 'hex');
    assert(txid.length === 32, 'input txid must be 32 bytes');
    parts.push(txid, u32(input.outputIndex ?? 0));
    parts.push(bytes(Buffer.from(input.publicKey ?? '', 'hex')));
    parts.push(bytes(Buffer.from(input.signature ?? '', 'hex')));
  }
  parts.push(u32(tx.outputs.length));
  for (const output of tx.outputs) {
    parts.push(u64(output.amount), Buffer.from(addressHash(output.address)));
  }
  return Buffer.concat(parts);
}

export function txId(tx) {
  return hash256(serializeTransaction(tx)).toString('hex');
}

export const txIdDisplay = (tx) => hashToDisplay(txId(tx));

export function signatureHash(tx, inputIndex) {
  assert(Number.isInteger(inputIndex) && inputIndex >= 0 && inputIndex < tx.inputs.length, 'input index out of range');
  const parts = [text('RevoCoin-sighash-v1'), u32(tx.version ?? 1), u32(tx.lockTime ?? 0), u32(tx.inputs.length)];
  for (const input of tx.inputs) {
    parts.push(Buffer.from(input.txId, 'hex'), u32(input.outputIndex ?? 0));
  }
  parts.push(u32(inputIndex), u32(tx.outputs.length));
  for (const output of tx.outputs) {
    parts.push(u64(output.amount), Buffer.from(addressHash(output.address)));
  }
  return hash256(Buffer.concat(parts));
}

export function isCoinbase(tx) {
  return tx.inputs.length === 1 && tx.inputs[0].txId === ZERO_HASH;
}

export function coinbaseHeight(tx) {
  return isCoinbase(tx) ? tx.inputs[0].outputIndex : 0;
}

// ---------------------------------------------------------------------------
// Base58Check addresses (version byte + HASH160 + double-SHA checksum).
// ---------------------------------------------------------------------------
const BASE58_ALPHABET = '123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz';

export function base58Encode(input) {
  const buffer = Buffer.from(input);
  let zeroes = 0;
  while (zeroes < buffer.length && buffer[zeroes] === 0) zeroes += 1;
  const digits = [];
  for (let i = zeroes; i < buffer.length; i += 1) {
    let carry = buffer[i];
    for (let j = 0; j < digits.length; j += 1) {
      carry += digits[j] << 8;
      digits[j] = carry % 58;
      carry = Math.floor(carry / 58);
    }
    while (carry > 0) {
      digits.push(carry % 58);
      carry = Math.floor(carry / 58);
    }
  }
  let result = '1'.repeat(zeroes);
  for (let i = digits.length - 1; i >= 0; i -= 1) result += BASE58_ALPHABET[digits[i]];
  return result;
}

export function base58Decode(input) {
  let zeroes = 0;
  while (zeroes < input.length && input[zeroes] === '1') zeroes += 1;
  const bytes = [];
  for (let i = zeroes; i < input.length; i += 1) {
    const value = BASE58_ALPHABET.indexOf(input[i]);
    assert(value >= 0, 'invalid base58 character');
    let carry = value;
    for (let j = 0; j < bytes.length; j += 1) {
      carry += bytes[j] * 58;
      bytes[j] = carry & 0xff;
      carry >>= 8;
    }
    while (carry > 0) {
      bytes.push(carry & 0xff);
      carry >>= 8;
    }
  }
  return Buffer.from([...Array(zeroes).fill(0), ...bytes.reverse()]);
}

export function encodeAddress(pubkeyHash) {
  const payload = Buffer.concat([Buffer.from([ADDRESS_VERSION]), Buffer.from(pubkeyHash)]);
  const checksum = hash256(payload).subarray(0, 4);
  return base58Encode(Buffer.concat([payload, checksum]));
}

export function decodeAddress(address) {
  try {
    if (typeof address !== 'string' || address.length < 26 || address.length > 64) return null;
    const decoded = base58Decode(address);
    if (decoded.length !== 1 + 20 + 4 || decoded[0] !== ADDRESS_VERSION) return null;
    const payload = decoded.subarray(0, decoded.length - 4);
    const checksum = hash256(payload).subarray(0, 4);
    if (!crypto.timingSafeEqual(checksum, decoded.subarray(decoded.length - 4))) return null;
    return decoded.subarray(1, 21);
  } catch {
    return null;
  }
}

export const isAddress = (address) => decodeAddress(address) !== null;

// ---------------------------------------------------------------------------
// secp256k1 keys.  Wallet files keep the private key as PKCS#8 PEM so Node's
// key APIs can import it, while addresses use compressed public keys.
// ---------------------------------------------------------------------------
// The generator point of secp256k1.
const SECP256K1_G = [
  0x79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798n,
  0x483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8n,
];

const mod = (value, modulus = SECP256K1_P) => ((value % modulus) + modulus) % modulus;

function modPow(base, exponent, modulus) {
  let result = 1n;
  let factor = base % modulus;
  let power = exponent;
  while (power > 0n) {
    if (power & 1n) result = (result * factor) % modulus;
    factor = (factor * factor) % modulus;
    power >>= 1n;
  }
  return result;
}

function modInverse(value, modulus) {
  let oldRemainder = mod(value, modulus);
  let remainder = modulus;
  let oldCoefficient = 1n;
  let coefficient = 0n;
  while (remainder !== 0n) {
    const quotient = oldRemainder / remainder;
    [oldRemainder, remainder] = [remainder, oldRemainder - quotient * remainder];
    [oldCoefficient, coefficient] = [coefficient, oldCoefficient - quotient * coefficient];
  }
  assert(oldRemainder === 1n, 'value has no modular inverse');
  return mod(oldCoefficient, modulus);
}

// Affine point arithmetic.  A null point is the point at infinity.  This is
// slower than the native C++ libsecp256k1 path, but it keeps the JavaScript
// reference implementation dependency-free and byte-compatible.
export function pointAdd(left, right) {
  if (left === null) return right;
  if (right === null) return left;
  if (left[0] === right[0]) {
    if (mod(left[1] + right[1]) === 0n) return null;
    const slope = mod(3n * left[0] * left[0] * modInverse(2n * left[1], SECP256K1_P));
    const x = mod(slope * slope - 2n * left[0]);
    return [x, mod(slope * (left[0] - x) - left[1])];
  }
  const slope = mod((right[1] - left[1]) * modInverse(right[0] - left[0], SECP256K1_P));
  const x = mod(slope * slope - left[0] - right[0]);
  return [x, mod(slope * (left[0] - x) - left[1])];
}

// Jacobian coordinates keep scalar multiplication fast without changing the
// exported affine API.  A point [X, Y, Z] stands for (X/Z^2, Y/Z^3), with null
// as the point at infinity.  Additions with an affine point avoid modular
// inversions entirely; only the final conversion needs one.
const fm = (value) => {
  const reduced = value % SECP256K1_P;
  return reduced < 0n ? reduced + SECP256K1_P : reduced;
};

function jacobianDouble(point) {
  if (point === null) return null;
  const [x, y, z] = point;
  if (y === 0n || z === 0n) return null;
  const a = fm(x * x);
  const b = fm(y * y);
  const c = fm(b * b);
  const sum = x + b;
  const d = fm(2n * fm(fm(sum * sum) - a - c));
  const e = fm(3n * a);
  const x3 = fm(fm(e * e) - 2n * d);
  const y3 = fm(e * (d - x3) - 8n * c);
  return [x3, y3, fm(2n * y * z)];
}

function jacobianAddAffine(point, affine) {
  if (point === null) return [affine[0], affine[1], 1n];
  const [x1, y1, z1] = point;
  const z1z1 = fm(z1 * z1);
  const u2 = fm(affine[0] * z1z1);
  const s2 = fm(fm(affine[1] * z1) * z1z1);
  const h = fm(u2 - x1);
  const r = fm(2n * (s2 - y1));
  if (h === 0n) return r === 0n ? jacobianDouble(point) : null;
  const hh = fm(h * h);
  const i = fm(4n * hh);
  const j = fm(h * i);
  const v = fm(x1 * i);
  const x3 = fm(fm(r * r) - j - 2n * v);
  const y3 = fm(r * (v - x3) - 2n * y1 * j);
  return [x3, y3, fm(2n * z1 * h)];
}

function jacobianToAffine(point) {
  if (point === null || point[2] === 0n) return null;
  const [x, y, z] = point;
  const zInverse = modInverse(z, SECP256K1_P);
  const zInverse2 = fm(zInverse * zInverse);
  return [fm(x * zInverse2), fm(y * zInverse2 * zInverse)];
}

export function scalarMultiply(scalar, point) {
  const remaining = mod(scalar, SECP256K1_N);
  if (remaining === 0n || point === null) return null;
  let result = null;
  const bits = remaining.toString(2);
  for (let index = 0; index < bits.length; index += 1) {
    if (result !== null) result = jacobianDouble(result);
    if (bits[index] === '1') result = jacobianAddAffine(result, point);
  }
  return jacobianToAffine(result);
}

// Fixed 4-bit window tables for signature verification.  The generator table
// is built once per process; the per-key table is normalized with a single
// batch inversion.
let generatorMultiples = null;
function generatorWindow() {
  if (generatorMultiples === null) {
    generatorMultiples = [SECP256K1_G];
    for (let index = 2; index <= 15; index += 1) {
      generatorMultiples.push(pointAdd(generatorMultiples[generatorMultiples.length - 1], SECP256K1_G));
    }
  }
  return generatorMultiples;
}

function affineWindow(point) {
  const jacobian = [[point[0], point[1], 1n]];
  for (let index = 2; index <= 15; index += 1) {
    jacobian.push(jacobianAddAffine(jacobian[index - 2], point));
  }
  const prefix = [];
  let product = 1n;
  for (const entry of jacobian) {
    product = fm(product * entry[2]);
    prefix.push(product);
  }
  let inverse = modInverse(product, SECP256K1_P);
  const table = new Array(15);
  for (let index = 14; index >= 0; index -= 1) {
    const zInverse = fm(inverse * (index === 0 ? 1n : prefix[index - 1]));
    inverse = fm(inverse * jacobian[index][2]);
    const zInverse2 = fm(zInverse * zInverse);
    const [x, y] = jacobian[index];
    table[index] = [fm(x * zInverse2), fm(y * zInverse2 * zInverse)];
  }
  return table;
}

function decompressPublicKey(compressedHex) {  const compressed = Buffer.from(compressedHex, 'hex');
  assert(compressed.length === 33 && (compressed[0] === 2 || compressed[0] === 3),
    'public key is not compressed secp256k1');
  const x = BigInt(`0x${compressed.subarray(1).toString('hex')}`);
  assert(x < SECP256K1_P, 'public key x coordinate is out of range');
  const ySquared = mod(x * x * x + 7n);
  let y = modPow(ySquared, (SECP256K1_P + 1n) / 4n, SECP256K1_P);
  assert(mod(y * y) === ySquared, 'public key is not on the curve');
  if ((y & 1n) !== BigInt(compressed[0] & 1)) y = SECP256K1_P - y;
  return [x, y];
}

// Curve parameters exposed for hierarchical deterministic derivation.  HD
// wallets add child public keys to a parent point, so they need the same affine
// arithmetic that signatures use.
export const CURVE_ORDER = SECP256K1_N;
export const CURVE_GENERATOR = SECP256K1_G;

function bigIntTo32(value, label = 'value') {
  const hex = value.toString(16);
  assert(hex.length <= 64, `${label} does not fit in 32 bytes`);
  return Buffer.from(hex.padStart(64, '0'), 'hex');
}

export function encodePoint(point) {
  assert(point !== null, 'the point at infinity cannot be encoded');
  return Buffer.concat([Buffer.from([(point[1] & 1n) === 1n ? 0x03 : 0x02]), bigIntTo32(point[0], 'point x')]);
}

export function publicKeyFromScalar(secret) {
  const scalar = BigInt(secret);
  assert(scalar > 0n && scalar < SECP256K1_N, 'private key is not a secp256k1 scalar');
  return encodePoint(scalarMultiply(scalar, SECP256K1_G)).toString('hex');
}

// Converts a raw 32-byte scalar into the same PEM wallet shape that the rest of
// the tooling uses, without relying on Node to generate the key.
export function walletFromScalar(secret) {
  const scalar = BigInt(secret);
  assert(scalar > 0n && scalar < SECP256K1_N, 'private key is not a secp256k1 scalar');
  const publicKey = publicKeyFromScalar(scalar);
  const point = decompressPublicKey(publicKey);
  const privateKey = crypto.createPrivateKey({
    key: {
      kty: 'EC',
      crv: 'secp256k1',
      d: bigIntTo32(scalar, 'private key').toString('base64url'),
      x: bigIntTo32(point[0], 'point x').toString('base64url'),
      y: bigIntTo32(point[1], 'point y').toString('base64url'),
    },
    format: 'jwk',
  });
  return {
    address: encodeAddress(hash160(Buffer.from(publicKey, 'hex'))),
    publicKey,
    privateKey: privateKey.export({ type: 'pkcs8', format: 'pem' }),
  };
}

function hmacSha256(key, ...parts) {  const mac = crypto.createHmac('sha256', key);
  for (const part of parts) mac.update(part);
  return mac.digest();
}

// RFC 6979 deterministic nonces over SHA-256, matching libsecp256k1's default
// nonce function so both implementations sign the same digest identically.
function* deterministicNonces(secret, digest) {
  let key = Buffer.alloc(32, 0);
  let value = Buffer.alloc(32, 1);
  key = hmacSha256(key, value, Buffer.from([0]), secret, digest);
  value = hmacSha256(key, value);
  key = hmacSha256(key, value, Buffer.from([1]), secret, digest);
  value = hmacSha256(key, value);
  for (;;) {
    value = hmacSha256(key, value);
    const candidate = BigInt(`0x${value.toString('hex')}`);
    if (candidate > 0n && candidate < SECP256K1_N) yield candidate;
    key = hmacSha256(key, value, Buffer.from([0]));
    value = hmacSha256(key, value);
  }
}

function fixed32(value, label) {
  const bytes = Buffer.from(value, 'base64url');
  assert(bytes.length > 0 && bytes.length <= 32, `${label} is out of range`);
  return bytes.length === 32 ? bytes : Buffer.concat([Buffer.alloc(32 - bytes.length), bytes]);
}

function compressedPublicKey(publicKey) {
  const jwk = publicKey.export({ format: 'jwk' });
  const x = fixed32(jwk.x, 'public key x');
  const y = fixed32(jwk.y, 'public key y');
  return Buffer.concat([Buffer.from([(y[y.length - 1] & 1) === 1 ? 0x03 : 0x02]), x]);
}

export function createWallet() {
  const { privateKey, publicKey } = crypto.generateKeyPairSync('ec', { namedCurve: 'secp256k1' });
  const compressed = compressedPublicKey(publicKey);
  return {
    address: encodeAddress(hash160(compressed)),
    publicKey: compressed.toString('hex'),
    privateKey: privateKey.export({ type: 'pkcs8', format: 'pem' }),
  };
}

export function walletFromPrivateKey(privateKeyPem) {
  const privateKey = crypto.createPrivateKey(privateKeyPem);
  const publicKey = crypto.createPublicKey(privateKey);
  const compressed = compressedPublicKey(publicKey);
  return {
    address: encodeAddress(hash160(compressed)),
    publicKey: compressed.toString('hex'),
    privateKey: privateKey.export({ type: 'pkcs8', format: 'pem' }),
  };
}

function parseDer(signature) {
  const buffer = Buffer.from(signature);
  // ECDSA signatures are short (70-72 bytes), so only the short DER length
  // form is canonical here.  Reject truncation and trailing bytes explicitly.
  assert(buffer.length >= 8 && buffer[0] === 0x30, 'signature is not a DER sequence');
  assert(buffer[1] < 0x80 && buffer[1] === buffer.length - 2, 'signature has a non-canonical length');
  let offset = 2;
  assert(buffer[offset] === 0x02, 'signature has no r integer');
  const rLength = buffer[offset + 1];
  assert(rLength > 0 && offset + 2 + rLength < buffer.length, 'signature r is truncated');
  const rBytes = buffer.subarray(offset + 2, offset + 2 + rLength);
  assert((rBytes[0] & 0x80) === 0, 'signature r is negative');
  const r = BigInt(`0x${rBytes.toString('hex')}`);
  offset += 2 + rLength;
  assert(buffer[offset] === 0x02, 'signature has no s integer');
  const sLength = buffer[offset + 1];
  assert(sLength > 0 && offset + 2 + sLength === buffer.length, 'signature s is truncated');
  const sBytes = buffer.subarray(offset + 2, offset + 2 + sLength);
  assert((sBytes[0] & 0x80) === 0, 'signature s is negative');
  const s = BigInt(`0x${sBytes.toString('hex')}`);
  return { r, s };
}

function encodeDerInteger(value) {
  let hex = value.toString(16);
  if (hex.length % 2 !== 0) hex = `0${hex}`;
  let bytesValue = Buffer.from(hex, 'hex');
  if (bytesValue[0] & 0x80) bytesValue = Buffer.concat([Buffer.from([0]), bytesValue]);
  return Buffer.concat([Buffer.from([0x02, bytesValue.length]), bytesValue]);
}

function encodeDer(r, s) {
  const body = Buffer.concat([encodeDerInteger(r), encodeDerInteger(s)]);
  return Buffer.concat([Buffer.from([0x30, body.length]), body]);
}

export function normalizeLowS(signature) {
  const { r, s } = parseDer(signature);
  return encodeDer(r, s > SECP256K1_N / 2n ? SECP256K1_N - s : s);
}

export function isLowS(signature) {
  try {
    return parseDer(signature).s <= SECP256K1_N / 2n;
  } catch {
    return false;
  }
}

export function signDigest(digest, privateKeyPem) {
  const message = Buffer.from(digest);
  assert(message.length === 32, 'a digest must be 32 bytes');
  const privateKey = crypto.createPrivateKey(privateKeyPem);
  const secret = fixed32(privateKey.export({ format: 'jwk' }).d, 'private key');
  const scalar = BigInt(`0x${secret.toString('hex')}`);
  assert(scalar > 0n && scalar < SECP256K1_N, 'private key is not a secp256k1 scalar');
  const z = BigInt(`0x${message.toString('hex')}`) % SECP256K1_N;
  for (const nonce of deterministicNonces(secret, message)) {
    const point = scalarMultiply(nonce, SECP256K1_G);
    const r = point[0] % SECP256K1_N;
    if (r === 0n) continue;
    const s = (modInverse(nonce, SECP256K1_N) * (z + r * scalar)) % SECP256K1_N;
    if (s === 0n) continue;
    return encodeDer(r, s > SECP256K1_N / 2n ? SECP256K1_N - s : s);
  }
  throw new Error('cannot sign digest');
}

export function verifyDigest(publicKeyHex, digest, signature) {
  try {
    const message = Buffer.from(digest);
    if (message.length !== 32) return false;
    const { r, s } = parseDer(signature);
    if (r <= 0n || r >= SECP256K1_N || s <= 0n || s >= SECP256K1_N) return false;
    // libsecp256k1 only accepts normalized (low-S) signatures, just like
    // Bitcoin's standardness rules.
    if (s > SECP256K1_N / 2n) return false;
    const publicKey = decompressPublicKey(publicKeyHex);
    const z = BigInt(`0x${message.toString('hex')}`) % SECP256K1_N;
    const inverse = modInverse(s, SECP256K1_N);
    const u1 = (z * inverse) % SECP256K1_N;
    const u2 = (r * inverse) % SECP256K1_N;
    const generator = generatorWindow();
    const multiples = affineWindow(publicKey);
    let accumulator = null;
    for (let shift = 252n; shift >= 0n; shift -= 4n) {
      for (let double = 0; double < 4; double += 1) {
        accumulator = jacobianDouble(accumulator);
      }
      const high = Number((u1 >> shift) & 0xfn);
      if (high !== 0) accumulator = jacobianAddAffine(accumulator, generator[high - 1]);
      const low = Number((u2 >> shift) & 0xfn);
      if (low !== 0) accumulator = jacobianAddAffine(accumulator, multiples[low - 1]);
    }
    if (accumulator === null || accumulator[2] === 0n) return false;
    const zInverse = modInverse(accumulator[2], SECP256K1_P);
    const zInverse2 = fm(zInverse * zInverse);
    return fm(accumulator[0] * zInverse2) % SECP256K1_N === r;
  } catch {
    return false;
  }
}

export function publicKeyHash(publicKeyHex) {
  const compressed = Buffer.from(publicKeyHex, 'hex');
  assert(compressed.length === 33, 'public key must be compressed');
  return hash160(compressed);
}

// ---------------------------------------------------------------------------
// Transactions and blocks.
// ---------------------------------------------------------------------------
export function createCoinbase(address, height, amount, message = COINBASE_MESSAGE) {
  return {
    version: 1,
    lockTime: 0,
    inputs: [{
      txId: ZERO_HASH,
      outputIndex: height,
      publicKey: Buffer.from(message, 'utf8').toString('hex'),
      signature: '',
    }],
    outputs: [{ address, amount }],
  };
}

export function subsidy(height) {
  const halvings = Math.floor(height / HALVING_INTERVAL);
  if (halvings >= 63) return 0;
  return Math.floor(INITIAL_SUBSIDY / 2 ** halvings);
}

export function parseAmount(text) {
  const value = String(text ?? '').trim();
  if (!/^(?:\d+(?:\.\d{0,8})?|\.\d{1,8})$/.test(value)) throw new Error('invalid amount');
  const [wholeText, fractionText = ''] = value.split('.');
  const whole = wholeText === '' ? 0 : Number(wholeText);
  if (!Number.isSafeInteger(whole) || whole > MAX_MONEY / COIN) throw new Error('amount is too large');
  const fraction = Number(`${fractionText}00000000`.slice(0, 8));
  const atomic = whole * COIN + fraction;
  if (!Number.isSafeInteger(atomic) || atomic <= 0 || atomic > MAX_MONEY) throw new Error('amount is out of range');
  return atomic;
}

export function formatAmount(amount) {
  const absolute = Math.abs(Math.trunc(amount));
  return `${amount < 0 ? '-' : ''}${Math.floor(absolute / COIN)}.${String(absolute % COIN).padStart(8, '0')}`;
}

function checkTransactionShape(tx) {
  assert(tx && (tx.version ?? 1) === 1, 'unsupported transaction version');
  assert(Array.isArray(tx.inputs) && tx.inputs.length > 0, 'transaction has no inputs');
  assert(Array.isArray(tx.outputs) && tx.outputs.length > 0, 'transaction has no outputs');
  assert(tx.inputs.length <= MAX_TX_INPUTS, 'too many inputs');
  assert(tx.outputs.length <= MAX_TX_OUTPUTS, 'too many outputs');
  assert(serializeTransaction(tx).length <= MAX_TX_BYTES, 'transaction is too large');
  let total = 0;
  for (const output of tx.outputs) {
    assert(Number.isSafeInteger(output.amount) && output.amount > 0 && output.amount <= MAX_MONEY, 'output amount is out of range');
    assert(total + output.amount <= MAX_MONEY, 'transaction output total overflows');
    total += output.amount;
    assert(isAddress(output.address), 'output address is invalid');
  }
}

export function validateTransaction(tx, utxos, { height, coinbase = false } = {}) {
  checkTransactionShape(tx);
  if (coinbase) {
    assert(isCoinbase(tx), 'coinbase transaction expected');
    assert(tx.inputs.length === 1, 'coinbase must have one input');
    assert(tx.inputs[0].outputIndex === height, 'coinbase height mismatch');
    assert(tx.inputs[0].signature === '', 'coinbase must not be signed');
    return { fee: 0 };
  }
  assert(!isCoinbase(tx), 'coinbase cannot be submitted directly');
  assert((tx.lockTime ?? 0) === 0 || tx.lockTime <= height, 'transaction is not final');
  const seen = new Set();
  let inputTotal = 0;
  for (let index = 0; index < tx.inputs.length; index += 1) {
    const input = tx.inputs[index];
    const key = outpointKey(input.txId, input.outputIndex);
    assert(!seen.has(key), 'duplicate input');
    seen.add(key);
    const previous = utxos.get(key);
    assert(previous, 'input is missing or already spent');
    if (previous.coinbase && (height < previous.height || height - previous.height < COINBASE_MATURITY))
      throw new Error('coinbase output is not mature yet');
    const publicKey = Buffer.from(input.publicKey ?? '', 'hex');
    assert(publicKey.length === 33, 'input public key is not compressed');
    assert(Buffer.from(hash160(publicKey)).equals(addressHash(previous.address)), 'input public key does not own the coin');
    assert(verifyDigest(input.publicKey, signatureHash(tx, index), Buffer.from(input.signature ?? '', 'hex')), 'invalid signature');
    assert(inputTotal + previous.amount <= MAX_MONEY, 'input total overflows');
    inputTotal += previous.amount;
  }
  let outputTotal = 0;
  for (const output of tx.outputs) outputTotal += output.amount;
  assert(inputTotal >= outputTotal, 'transaction spends more than its inputs');
  return { fee: inputTotal - outputTotal };
}

export function applyTransaction(tx, utxos, height) {
  if (!isCoinbase(tx)) {
    for (const input of tx.inputs) utxos.delete(outpointKey(input.txId, input.outputIndex));
  }
  const id = txId(tx);
  for (let index = 0; index < tx.outputs.length; index += 1) {
    const output = tx.outputs[index];
    if (output.amount <= 0) continue;
    utxos.set(outpointKey(id, index), {
      address: output.address,
      amount: output.amount,
      height,
      coinbase: isCoinbase(tx),
    });
  }
}

export function blockHash(block) {
  return hash256(Buffer.concat([
    u32(block.version ?? 1),
    Buffer.from(block.previousHash, 'hex'),
    Buffer.from(block.merkleRoot, 'hex'),
    u32(block.timestamp),
    u32(block.bits),
    u32(block.nonce),
  ])).toString('hex');
}

export const blockHashDisplay = (block) => hashToDisplay(blockHash(block));

export function merkleRoot(transactions) {
  if (transactions.length === 0) return hash256(Buffer.alloc(0)).toString('hex');
  let level = transactions.map((transaction) => Buffer.from(typeof transaction === 'string' ? transaction : txId(transaction), 'hex'));
  while (level.length > 1) {
    if (level.length % 2 !== 0) level.push(level[level.length - 1]);
    const next = [];
    for (let i = 0; i < level.length; i += 2) next.push(hash256(Buffer.concat([level[i], level[i + 1]])));
    level = next;
  }
  return level[0].toString('hex');
}

const MINING_PROGRESS_INTERVAL = 8_192;
const MINING_PROGRESS_MASK = MINING_PROGRESS_INTERVAL - 1;

export function mineBlock({
  height,
  previousHash,
  transactions,
  bits = POW_LIMIT_BITS,
  timestamp = now(),
  onProgress,
}) {
  if (onProgress !== undefined && onProgress !== null && typeof onProgress !== 'function') {
    throw new TypeError('onProgress must be a function');
  }
  const merkle = merkleRoot(transactions);
  const blockTimestamp = Math.max(timestamp, 0);
  let tries = 0;
  for (let nonce = 0; ; nonce += 1) {
    tries += 1;
    const block = { version: 1, height, previousHash, merkleRoot: merkle, timestamp: blockTimestamp, bits, nonce, transactions };
    if (meetsTarget(blockHash(block), bits)) {
      if (onProgress) onProgress(tries);
      return block;
    }
    if (onProgress && (tries & MINING_PROGRESS_MASK) === 0) onProgress(tries);
  }
}

export function compactToTarget(bits) {
  const exponent = (bits >>> 24) & 0xff;
  const mantissa = bits & 0x007fffff;
  assert((bits & 0x00800000) === 0, 'negative compact target');
  assert(mantissa !== 0, 'zero compact target');
  if (exponent <= 3) {
    const value = mantissa >> (8 * (3 - exponent));
    assert(value !== 0, 'invalid compact target');
    return BigInt(value);
  }
  assert(exponent - 3 < 32, 'compact target overflows 256 bits');
  return BigInt(mantissa) << BigInt(8 * (exponent - 3));
}

export function targetToCompact(target) {
  if (target <= 0n) return 0;
  let size = Math.ceil(target.toString(16).length / 2);
  let word;
  if (size <= 3) {
    word = Number(target << BigInt(8 * (3 - size))) & 0xffffff;
  } else {
    word = Number(target >> BigInt(8 * (size - 3))) & 0xffffff;
  }
  if (word & 0x00800000) {
    word >>= 8;
    size += 1;
  }
  return (((size << 24) | (word & 0x007fffff)) >>> 0);
}

export function hashToBigInt(hash) {
  return BigInt(`0x${Buffer.from(hash, 'hex').reverse().toString('hex')}`);
}

export function meetsTarget(hash, bits) {
  return hashToBigInt(hash) <= compactToTarget(bits);
}

// Cumulative proof-of-work, measured in expected hashes.  Bitcoin compares
// competing branches by work rather than raw length, so a branch with a harder
// target can win even when it is shorter.  This is the same arithmetic as
// Bitcoin Core's GetBlockProof: floor(2^256 / (target + 1)).
export function blockWork(bits) {
  return (1n << 256n) / (compactToTarget(bits) + 1n);
}

export function chainWork(chain) {
  let total = 0n;
  for (const block of chain) total += blockWork(block.bits);
  return total;
}

export function nextBits(chain) {
  const nextHeight = chain.length;
  const tip = chain[chain.length - 1];
  if (nextHeight === 0 || nextHeight % RETARGET_INTERVAL !== 0) return tip.bits;
  const first = chain[nextHeight - RETARGET_INTERVAL];
  const actual = tip.timestamp - first.timestamp;
  const timespan = Math.min(Math.max(actual, TARGET_TIMESPAN / 4), TARGET_TIMESPAN * 4);
  let target = (compactToTarget(tip.bits) * BigInt(timespan)) / BigInt(TARGET_TIMESPAN);
  const limit = compactToTarget(POW_LIMIT_BITS);
  if (target > limit) target = limit;
  return targetToCompact(target);
}

export function medianTimePast(chain) {
  const times = chain.slice(-11).map((block) => block.timestamp).sort((left, right) => left - right);
  return times[Math.floor(times.length / 2)];
}

export function validateCoinbase(tx, height, maxReward) {
  assert(isCoinbase(tx), 'block does not start with a coinbase');
  assert(tx.inputs[0].outputIndex === height, 'coinbase does not commit to its height');
  assert(tx.inputs[0].signature === '', 'coinbase must not be signed');
  assert(tx.outputs.length > 0, 'coinbase has no outputs');
  let total = 0;
  for (const output of tx.outputs) {
    assert(Number.isSafeInteger(output.amount) && output.amount > 0 && output.amount <= MAX_MONEY, 'coinbase output is out of range');
    assert(isAddress(output.address), 'coinbase output address is invalid');
    assert(total + output.amount <= MAX_MONEY, 'coinbase output overflows');
    total += output.amount;
  }
  assert(total <= maxReward, 'coinbase pays more than the subsidy plus fees');
}

export function validateBlock(block, previous, utxos, { chain = [previous], checkTimestamp = true, inPlace = false } = {}) {
  assert(block && Array.isArray(block.transactions) && block.transactions.length > 0, 'block has no transactions');
  assert(block.height === previous.height + 1, 'block has the wrong height');
  assert(block.previousHash === blockHash(previous), 'block does not extend the best chain');
  assert(block.bits === nextBits(chain), 'block has the wrong difficulty target');
  assert(meetsTarget(blockHash(block), block.bits), 'block does not meet its proof-of-work target');
  if (checkTimestamp) {
    assert(block.timestamp > medianTimePast(chain), 'block timestamp is too old');
    assert(block.timestamp <= now() + MAX_FUTURE_BLOCK_TIME, 'block timestamp is too far in the future');
  }
  assert(block.transactions.length <= MAX_BLOCK_TRANSACTIONS, 'block has too many transactions');
  assert(block.merkleRoot === merkleRoot(block.transactions), 'invalid merkle root');
  assert(isCoinbase(block.transactions[0]), 'first transaction must be a coinbase');
  assert(!block.transactions.slice(1).some(isCoinbase), 'block has more than one coinbase');
  assert(serializeBlock(block).length <= MAX_BLOCK_BYTES, 'block is too large');

  // Almost every block contains only its coinbase reward.  The optional
  // in-place path lets a node that owns `utxos` skip copying the whole UTXO
  // map for each of those blocks, keeping chain replay linear instead of
  // quadratic.  Every check that can fail runs before the map is touched, so
  // a rejected block still leaves the caller's map unchanged.  Blocks with
  // transfers always validate against a private copy.
  const coinbaseOnly = block.transactions.length === 1;
  const working = coinbaseOnly && inPlace ? utxos : new Map(utxos);
  let fees = 0;
  for (const transaction of block.transactions.slice(1)) {
    fees += validateTransaction(transaction, working, { height: block.height }).fee;
    applyTransaction(transaction, working, block.height);
  }
  validateCoinbase(block.transactions[0], block.height, subsidy(block.height) + fees);
  applyTransaction(block.transactions[0], working, block.height);
  return working;
}

export function serializeBlock(block) {
  const parts = [
    u32(block.version ?? 1),
    Buffer.from(block.previousHash, 'hex'),
    Buffer.from(block.merkleRoot, 'hex'),
    u32(block.timestamp),
    u32(block.bits),
    u32(block.nonce),
    u32(block.transactions.length),
  ];
  for (const transaction of block.transactions) parts.push(serializeTransaction(transaction));
  return Buffer.concat(parts);
}

export function createGenesis() {
  const coinbase = createCoinbase(encodeAddress(Buffer.alloc(20)), 0, 0, GENESIS_MESSAGE);
  const block = mineBlock({
    height: 0,
    previousHash: GENESIS_PREVIOUS_HASH,
    transactions: [coinbase],
    bits: POW_LIMIT_BITS,
    timestamp: GENESIS_TIMESTAMP,
  });
  assert(blockHashDisplay(block) === GENESIS_HASH, 'genesis hash does not match the pinned chain parameter');
  return block;
}

// ---------------------------------------------------------------------------
// Wallet helpers.
// ---------------------------------------------------------------------------
export function signTransaction(tx, privateKeyPem) {
  const signed = { ...tx, inputs: tx.inputs.map((input) => ({ ...input })) };
  for (let index = 0; index < signed.inputs.length; index += 1) {
    signed.inputs[index].signature = signDigest(signatureHash(signed, index), privateKeyPem).toString('hex');
  }
  return signed;
}

export function verifyTransactionSignature(tx, inputIndex, expectedAddress) {
  const input = tx.inputs[inputIndex];
  try {
    const expected = addressHash(expectedAddress);
    const actual = hash160(Buffer.from(input.publicKey, 'hex'));
    return Buffer.from(expected).equals(actual)
      && verifyDigest(input.publicKey, signatureHash(tx, inputIndex), Buffer.from(input.signature, 'hex'));
  } catch {
    return false;
  }
}

export function merkleProof(transactions, transactionId) {
  let index = transactions.findIndex((transaction) => txId(transaction) === transactionId);
  if (index < 0) throw new Error('transaction not found');
  const proof = [];
  let level = transactions.map(txId);
  while (level.length > 1) {
    if (level.length % 2 !== 0) level.push(level[level.length - 1]);
    const sibling = index ^ 1;
    proof.push({ hash: level[sibling], left: sibling < index });
    const next = [];
    for (let i = 0; i < level.length; i += 2) next.push(hash256(Buffer.concat([Buffer.from(level[i], 'hex'), Buffer.from(level[i + 1], 'hex')])).toString('hex'));
    level = next;
    index = Math.floor(index / 2);
  }
  return proof;
}

export function verifyMerkleProof(transactionId, proof, root) {
  let hash = Buffer.from(transactionId, 'hex');
  for (const step of proof) hash = step.left
    ? hash256(Buffer.concat([Buffer.from(step.hash, 'hex'), hash]))
    : hash256(Buffer.concat([hash, Buffer.from(step.hash, 'hex')]));
  return hash.toString('hex') === root;
}

export { canonical };
