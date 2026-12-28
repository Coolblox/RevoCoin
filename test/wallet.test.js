import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { createWallet, hash256, signDigest, verifyDigest } from '../src/core.js';
import {
  decryptWallet, encryptWallet, isEncryptedWallet, readWalletFile, writeWalletFile,
} from '../src/wallet.js';

const digest = hash256(Buffer.from('RevoCoin encrypted wallet test', 'utf8'));

test('an encrypted wallet round-trips and still signs', () => {
  const wallet = createWallet();
  const encrypted = encryptWallet(wallet, 'correct horse battery staple');

  assert.equal(encrypted.version, 2);
  assert.equal(encrypted.address, wallet.address);
  assert.equal(encrypted.publicKey, wallet.publicKey);
  assert.equal(encrypted.privateKey, undefined);
  assert.equal(encrypted.crypto.kdf, 'scrypt');
  assert.equal(encrypted.crypto.cipher, 'aes-256-gcm');
  assert.equal(isEncryptedWallet(encrypted), true);

  const decrypted = decryptWallet(encrypted, 'correct horse battery staple');
  assert.equal(decrypted.address, wallet.address);
  assert.equal(decrypted.publicKey, wallet.publicKey);
  const signature = signDigest(digest, decrypted.privateKey);
  assert.equal(verifyDigest(decrypted.publicKey, digest, signature), true);
});

test('a wrong passphrase and a tampered ciphertext are rejected', () => {
  const wallet = createWallet();
  const encrypted = encryptWallet(wallet, 'secret');
  assert.throws(() => decryptWallet(encrypted, 'not the secret'), /incorrect|corrupted/);

  const tampered = structuredClone(encrypted);
  const lastByte = Number.parseInt(tampered.crypto.ciphertext.slice(-2), 16) ^ 0xff;
  tampered.crypto.ciphertext =
    `${tampered.crypto.ciphertext.slice(0, -2)}${lastByte.toString(16).padStart(2, '0')}`;
  assert.notEqual(tampered.crypto.ciphertext, encrypted.crypto.ciphertext);
  assert.throws(() => decryptWallet(tampered, 'secret'), /incorrect|corrupted/);
});

test('legacy plaintext wallets remain readable', () => {
  const wallet = createWallet();
  const decrypted = decryptWallet(wallet, undefined);
  assert.equal(decrypted.address, wallet.address);
  assert.equal(isEncryptedWallet(wallet), false);
});

test('wallet files encrypt on write and require the passphrase on read', () => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'revocoin-wallet-'));
  const file = path.join(directory, 'wallet.json');
  const wallet = createWallet();
  try {
    writeWalletFile(file, wallet, 'file secret');
    const stored = JSON.parse(fs.readFileSync(file, 'utf8'));
    assert.equal(isEncryptedWallet(stored), true);
    assert.equal(JSON.stringify(stored).includes('PRIVATE KEY'), false);

    assert.throws(() => readWalletFile(file, undefined), /encrypted/);
    assert.equal(readWalletFile(file, 'file secret').wallet.address, wallet.address);

    const plainFile = path.join(directory, 'plain.json');
    writeWalletFile(plainFile, wallet, undefined);
    assert.equal(isEncryptedWallet(JSON.parse(fs.readFileSync(plainFile, 'utf8'))), false);
    assert.equal(readWalletFile(plainFile, undefined).wallet.address, wallet.address);
  } finally {
    fs.rmSync(directory, { recursive: true, force: true });
  }
});
