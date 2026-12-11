import crypto from 'node:crypto';
import fs from 'node:fs';

import {
  COINBASE_MATURITY, MAX_MONEY, isAddress, signatureHash, signDigest,
  CURVE_ORDER, publicKeyFromScalar, walletFromScalar,
} from './core.js';
import { decryptText, encryptText } from './wallet.js';

// RevoCoin's HD scheme is BIP32-style but domain-separated: it uses its own
// master seed string and coin type (0x52) instead of Bitcoin's.  The resulting
// keys are not spendable on Bitcoin and are not meant to be.
export const HD_AAD = 'RevoCoin HD wallet v1';
export const HD_COIN_TYPE = 0x52;
export const DEFAULT_HD_PATH = `m/44'/${HD_COIN_TYPE}'/0'/0/0`;
export const RECEIVE_PATH_PREFIX = `m/44'/${HD_COIN_TYPE}'/0'/0`;

export const isHdWallet = (data) => Boolean(data && data.version === 2 && data.type === 'hd');

const assertSeed = (seed) => {
  if (!Buffer.isBuffer(seed) || seed.length < 16 || seed.length > 64) {
    throw new Error('an HD seed must be between 16 and 64 bytes');
  }
};

const hmacSha512 = (key, data) => crypto.createHmac('sha512', key).update(data).digest();

export function masterNode(seed) {
  assertSeed(seed);
  const digest = hmacSha512(Buffer.from('RevoCoin seed', 'utf8'), seed);
  const secret = BigInt(`0x${digest.subarray(0, 32).toString('hex')}`);
  if (secret === 0n || secret >= CURVE_ORDER) throw new Error('invalid master key');
  return {
    secret,
    chainCode: Buffer.from(digest.subarray(32)),
    publicKey: publicKeyFromScalar(secret),
  };
}

export function deriveChild(node, index) {
  if (!Number.isInteger(index) || index < 0 || index >= 0x1_0000_0000) {
    throw new Error('derivation index is out of range');
  }
  const hardened = index >= 0x8000_0000;
  const data = Buffer.alloc(37);
  if (hardened) {
    Buffer.from(node.secret.toString(16).padStart(64, '0'), 'hex').copy(data, 1);
  } else {
    Buffer.from(node.publicKey, 'hex').copy(data, 0);
  }
  data.writeUInt32BE(index, 33);

  const digest = hmacSha512(node.chainCode, data);
  const tweak = BigInt(`0x${digest.subarray(0, 32).toString('hex')}`);
  if (tweak >= CURVE_ORDER) throw new Error('invalid child key');
  const secret = (tweak + node.secret) % CURVE_ORDER;
  if (secret === 0n) throw new Error('invalid child key');
  return {
    secret,
    chainCode: Buffer.from(digest.subarray(32)),
    publicKey: publicKeyFromScalar(secret),
  };
}

export function parsePath(path) {
  const text = String(path).trim();
  if (!/^m(?:\/\d+['hH]?)*$/.test(text)) throw new Error(`invalid derivation path: ${text}`);
  const indexes = [];
  for (const segment of text.split('/').slice(1)) {
    const hardened = /['hH]$/.test(segment);
    const value = Number(hardened ? segment.slice(0, -1) : segment);
    if (!Number.isInteger(value) || value >= 0x8000_0000) throw new Error(`invalid path segment: ${segment}`);
    indexes.push(hardened ? value + 0x8000_0000 : value);
  }
  return indexes;
}

export function deriveNode(seed, path = DEFAULT_HD_PATH) {
  let node = masterNode(seed);
  for (const index of parsePath(path)) node = deriveChild(node, index);
  return node;
}

export function deriveWallet(seed, path = DEFAULT_HD_PATH) {
  return { ...walletFromScalar(deriveNode(seed, path).secret), path };
}

export function receivePath(index) {
  if (!Number.isInteger(index) || index < 0 || index >= 0x8000_0000) {
    throw new Error('receive index is out of range');
  }
  return `${RECEIVE_PATH_PREFIX}/${index}`;
}

export function deriveReceiveWallet(seed, index) {
  return deriveWallet(seed, receivePath(index));
}

export function generateSeed(bytes = 32) {
  if (!Number.isInteger(bytes) || bytes < 16 || bytes > 64) throw new Error('seed length is out of range');
  return crypto.randomBytes(bytes);
}

export function createHdWallet(passphrase, path = DEFAULT_HD_PATH) {
  const seed = generateSeed();
  const first = deriveWallet(seed, path);
  const data = {
    version: 2,
    type: 'hd',
    address: first.address,
    publicKey: first.publicKey,
    path,
    nextIndex: 0,
    createdAt: new Date().toISOString(),
    ...(passphrase
      ? { crypto: encryptText(seed.toString('hex'), passphrase, HD_AAD) }
      : { seed: seed.toString('hex') }),
  };
  return { seed, data, first };
}

export function readHdWallet(file, passphrase) {
  const data = JSON.parse(fs.readFileSync(file, 'utf8'));
  if (!isHdWallet(data)) throw new Error('wallet is not an HD wallet');
  let seed;
  if (data.crypto) {
    if (typeof passphrase !== 'string' || passphrase.length === 0) {
      throw new Error('wallet is encrypted; supply --passphrase or REVOCOIN_PASSPHRASE');
    }
    seed = Buffer.from(decryptText(data.crypto, passphrase, HD_AAD), 'hex');
  } else {
    seed = Buffer.from(String(data.seed ?? ''), 'hex');
  }
  assertSeed(seed);
  return { data, seed };
}

export function writeHdWallet(file, data) {
  fs.writeFileSync(file, JSON.stringify(data, null, 2), { mode: 0o600 });
}

export function encryptHdData(data, seed, passphrase) {
  const { seed: _plaintextSeed, ...rest } = data;
  return { ...rest, crypto: encryptText(seed.toString('hex'), passphrase, HD_AAD) };
}

// Builds and signs a payment from any address in the receive chain.  Each input
// carries the public key for the address that owns the coin, matching the
// single-key ownership rule the consensus code already enforces.
export function createHdPayment(node, seed, data, to, amount, fee) {
  if (!isAddress(to)) throw new Error('invalid destination address');
  if (!Number.isSafeInteger(amount) || amount <= 0 || amount > MAX_MONEY) throw new Error('amount is out of range');
  if (!Number.isSafeInteger(fee) || fee < 0 || fee > MAX_MONEY) throw new Error('fee is out of range');
  const target = amount + fee;
  if (!Number.isSafeInteger(target) || target > MAX_MONEY) throw new Error('payment is too large');

  const nextIndex = Math.max(0, Number(data.nextIndex) || 0);
  const wallets = [];
  const byAddress = new Map();
  for (let index = 0; index < nextIndex + 20; index += 1) {
    const wallet = deriveReceiveWallet(seed, index);
    wallets.push(wallet);
    byAddress.set(wallet.address, wallet);
  }

  const spent = new Set();
  for (const transaction of node.mempool.values()) {
    for (const input of transaction.inputs) spent.add(`${input.txId}:${input.outputIndex}`);
  }

  const coins = [];
  for (const wallet of wallets) {
    for (const coin of node.getUtxos(wallet.address)) {
      if (coin.coinbase &&
        (node.height + 1 < coin.height || node.height + 1 - coin.height < COINBASE_MATURITY)) continue;
      if (spent.has(`${coin.txId}:${coin.outputIndex}`)) continue;
      coins.push({ ...coin, wallet });
    }
  }
  coins.sort((left, right) => right.amount - left.amount);

  let available = 0;
  const selected = [];
  for (const coin of coins) {
    selected.push(coin);
    available += coin.amount;
    if (available >= target) break;
  }
  if (available < target) throw new Error('not enough spendable balance (coinbase rewards mature after 100 blocks)');

  const change = available - target;
  const changeWallet = deriveReceiveWallet(seed, nextIndex);
  const transaction = {
    version: 1,
    lockTime: 0,
    inputs: selected.map((coin) => ({
      txId: coin.txId,
      outputIndex: coin.outputIndex,
      publicKey: coin.wallet.publicKey,
      signature: '',
    })),
    outputs: [{ address: to, amount }],
  };
  if (change > 0) transaction.outputs.push({ address: changeWallet.address, amount: change });

  for (let index = 0; index < transaction.inputs.length; index += 1) {
    const digest = signatureHash(transaction, index);
    transaction.inputs[index].signature = signDigest(digest, selected[index].wallet.privateKey).toString('hex');
  }

  return {
    transaction,
    nextIndex: change > 0 ? nextIndex + 1 : nextIndex,
    changeAddress: change > 0 ? changeWallet.address : null,
  };
}
