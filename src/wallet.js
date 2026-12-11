import crypto from 'node:crypto';
import fs from 'node:fs';

import { walletFromPrivateKey } from './core.js';

// Wallet storage version 2 encrypts the PKCS#8 private key with a
// passphrase-derived key.  Addresses and public keys stay in clear text so the
// file can be identified without the passphrase, just like an encrypted
// Bitcoin wallet still reveals its addresses.
export const ENCRYPTED_WALLET_VERSION = 2;
export const SCRYPT_PARAMETERS = Object.freeze({ N: 32768, r: 8, p: 1, keyLength: 32 });
export const WALLET_AAD = 'RevoCoin wallet v2';

const KDF_MAX_MEMORY = 64 * 1024 * 1024;

export const isEncryptedWallet = (data) =>
  Boolean(data && data.version === ENCRYPTED_WALLET_VERSION && data.crypto);

const assertPassphrase = (passphrase) => {
  if (typeof passphrase !== 'string' || passphrase.length === 0) {
    throw new Error('a wallet passphrase is required');
  }
};

const scryptKey = (passphrase, salt, parameters) => crypto.scryptSync(passphrase, salt, 32, {
  N: parameters.n ?? parameters.N,
  r: parameters.r,
  p: parameters.p,
  maxmem: KDF_MAX_MEMORY,
});

// Shared by regular and HD wallets.  `aad` binds a ciphertext to its purpose so
// an encrypted seed cannot be pasted into a private-key wallet file.
export function encryptText(text, passphrase, aad = WALLET_AAD, parameters = SCRYPT_PARAMETERS) {
  assertPassphrase(passphrase);
  if (typeof text !== 'string' || text.length === 0) throw new Error('nothing to encrypt');

  const salt = crypto.randomBytes(16);
  const iv = crypto.randomBytes(12);
  const key = scryptKey(passphrase, salt, parameters);
  const cipher = crypto.createCipheriv('aes-256-gcm', key, iv);
  cipher.setAAD(Buffer.from(aad, 'utf8'));
  const ciphertext = Buffer.concat([cipher.update(Buffer.from(text, 'utf8')), cipher.final()]);

  return {
    cipher: 'aes-256-gcm',
    kdf: 'scrypt',
    salt: salt.toString('hex'),
    n: parameters.N,
    r: parameters.r,
    p: parameters.p,
    iv: iv.toString('hex'),
    tag: cipher.getAuthTag().toString('hex'),
    ciphertext: ciphertext.toString('hex'),
  };
}

export function decryptText(box, passphrase, aad = WALLET_AAD) {
  assertPassphrase(passphrase);
  if (!box || box.cipher !== 'aes-256-gcm' || box.kdf !== 'scrypt') {
    throw new Error('unsupported wallet encryption');
  }

  const salt = Buffer.from(box.salt, 'hex');
  const iv = Buffer.from(box.iv, 'hex');
  const tag = Buffer.from(box.tag, 'hex');
  const ciphertext = Buffer.from(box.ciphertext, 'hex');
  const key = scryptKey(passphrase, salt, { n: box.n, r: box.r, p: box.p });

  try {
    const decipher = crypto.createDecipheriv('aes-256-gcm', key, iv);
    decipher.setAAD(Buffer.from(aad, 'utf8'));
    decipher.setAuthTag(tag);
    return Buffer.concat([decipher.update(ciphertext), decipher.final()]).toString('utf8');
  } catch {
    throw new Error('wallet passphrase is incorrect or the wallet file is corrupted');
  }
}

export function encryptWallet(wallet, passphrase, parameters = SCRYPT_PARAMETERS) {
  if (!wallet || typeof wallet.privateKey !== 'string') throw new Error('wallet has no private key');
  return {
    version: ENCRYPTED_WALLET_VERSION,
    type: 'encrypted',
    address: wallet.address,
    publicKey: wallet.publicKey,
    crypto: encryptText(wallet.privateKey, passphrase, WALLET_AAD, parameters),
  };
}

export function decryptWallet(data, passphrase) {
  // Version 1 wallets stored the PEM directly.  Keep reading them so existing
  // users are not locked out; `wallet encrypt` upgrades them in place.
  if (!isEncryptedWallet(data)) {
    if (typeof data?.privateKey !== 'string') throw new Error('wallet has no private key');
    return walletFromPrivateKey(data.privateKey);
  }

  return walletFromPrivateKey(decryptText(data.crypto, passphrase, WALLET_AAD));
}

export function readWalletFile(file, passphrase) {
  const data = JSON.parse(fs.readFileSync(file, 'utf8'));
  if (isEncryptedWallet(data) && (typeof passphrase !== 'string' || passphrase.length === 0)) {
    throw new Error('wallet is encrypted; supply --passphrase or REVOCOIN_PASSPHRASE');
  }
  return { data, wallet: decryptWallet(data, passphrase) };
}

export function writeWalletFile(file, wallet, passphrase) {
  const data = passphrase ? encryptWallet(wallet, passphrase) : wallet;
  fs.writeFileSync(file, JSON.stringify(data, null, 2), { mode: 0o600 });
  return data;
}
