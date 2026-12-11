import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

import {
  GENESIS_HASH,
  encodeAddress,
  hashToDisplay,
  signDigest,
  signTransaction,
  signatureHash,
  txId,
  verifyDigest,
  walletFromPrivateKey,
} from '../src/core.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const binary = [
  process.env.REVOCOIN_BIN,
  path.join(root, 'build', 'Release', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin.exe'),
  path.join(root, 'build', 'revocoin'),
].filter(Boolean).find((candidate) => fs.existsSync(candidate));

const FIXED_SECRET = `${'00'.repeat(31)}01`;
const FIXED_PUBLIC_KEY = '0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798';
const FIXED_ADDRESS = 'aBPjJ4LEarrcCrd6EBRTb8jVjUZuHQFVnD';
const FIXED_DIGEST = Buffer.alloc(32);

const base64url = (hex) => Buffer.from(hex, 'hex').toString('base64url');

function fixedWallet() {
  const privateKey = crypto.createPrivateKey({
    key: {
      kty: 'EC',
      crv: 'secp256k1',
      d: base64url(FIXED_SECRET),
      x: base64url('79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798'),
      y: base64url('483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8'),
    },
    format: 'jwk',
  });
  return walletFromPrivateKey(privateKey.export({ type: 'pkcs8', format: 'pem' }));
}

function run(args) {
  const output = execFileSync(binary, args, { encoding: 'utf8' });
  return Object.fromEntries(output.trim().split(/\r?\n/).map((line) => {
    const index = line.indexOf('=');
    return [line.slice(0, index), line.slice(index + 1)];
  }));
}

test('C++ and JavaScript agree on genesis, addresses and signatures', {
  skip: binary ? false : 'C++ binary not built (run cmake --build build --config Release)',
}, () => {
  const wallet = fixedWallet();
  assert.equal(wallet.publicKey, FIXED_PUBLIC_KEY);
  assert.equal(wallet.address, FIXED_ADDRESS);

  const digest = FIXED_DIGEST.toString('hex');
  const cpp = run(['compat', '--digest', digest]);
  assert.equal(cpp.genesis, GENESIS_HASH);
  assert.equal(cpp.public_key, FIXED_PUBLIC_KEY);
  assert.equal(cpp.address, FIXED_ADDRESS);
  assert.equal(verifyDigest(FIXED_PUBLIC_KEY, FIXED_DIGEST, Buffer.from(cpp.signature, 'hex')), true);

  const unsigned = {
    version: 1,
    lockTime: 7,
    inputs: [{ txId: '11'.repeat(32), outputIndex: 3, publicKey: FIXED_PUBLIC_KEY, signature: '' }],
    outputs: [
      { address: FIXED_ADDRESS, amount: 1_234_567 },
      { address: encodeAddress(Buffer.alloc(20)), amount: 2_000_000 },
    ],
  };
  assert.equal(cpp.sighash, hashToDisplay(signatureHash(unsigned, 0).toString('hex')));
  assert.equal(cpp.unsigned_txid, hashToDisplay(txId(unsigned)));
  const signed = signTransaction(unsigned, wallet.privateKey);
  assert.equal(cpp.tx_signature, signed.inputs[0].signature);
  assert.equal(cpp.txid, hashToDisplay(txId(signed)));

  const jsSignature = signDigest(FIXED_DIGEST, wallet.privateKey).toString('hex');
  const accepted = run([
    'compat', '--digest', digest,
    '--check-signature', jsSignature,
    '--check-public-key', FIXED_PUBLIC_KEY,
  ]);
  assert.equal(accepted.verified, 'yes');

  const tampered = Buffer.from(jsSignature, 'hex');
  tampered[tampered.length - 1] ^= 1;
  const rejected = run([
    'compat', '--digest', digest,
    '--check-signature', tampered.toString('hex'),
    '--check-public-key', FIXED_PUBLIC_KEY,
  ]);
  assert.equal(rejected.verified, 'no');
});
