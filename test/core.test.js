import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

import {
  ADDRESS_VERSION,
  COIN,
  COINBASE_MATURITY,
  GENESIS_HASH,
  HALVING_INTERVAL,
  INITIAL_SUBSIDY,
  MAX_MONEY,
  MAX_TX_OUTPUTS,
  POW_LIMIT_BITS,
  RETARGET_INTERVAL,
  TARGET_TIMESPAN,
  applyTransaction,
  base58Decode,
  base58Encode,
  blockHash,
  blockHashDisplay,
  blockWork,
  chainWork,
  coinbaseHeight,
  compactToTarget,
  createCoinbase,
  createGenesis,
  createWallet,
  decodeAddress,
  displayToHash,
  formatAmount,
  hash160,
  hash256,
  hashToDisplay,
  isAddress,
  isCoinbase,
  maxSingleTransactionValue,
  maxTransactionInputs,
  medianTimePast,
  meetsTarget,
  merkleProof,
  merkleRoot,
  mineBlock,
  nextBits,
  outpointKey,
  parseAmount,
  publicKeyHash,
  selectSpendableCoins,
  serializeTransaction,
  sha256,
  signDigest,
  signatureHash,
  signTransaction,
  subsidy,
  targetToCompact,
  txId,
  txIdDisplay,
  validateBlock,
  validateCoinbase,
  validateTransaction,
  verifyDigest,
  verifyMerkleProof,
  verifyTransactionSignature,
  walletFromPrivateKey,
} from '../src/core.js';
import { RevoNode } from '../src/node.js';

const FIXED_SECRET = `${'00'.repeat(31)}01`;
const FIXED_PUBLIC_KEY = '0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798';
const FIXED_ADDRESS = 'aBPjJ4LEarrcCrd6EBRTb8jVjUZuHQFVnD';
const FIXED_DIGEST = Buffer.alloc(32);

const base64url = (hex) => Buffer.from(hex, 'hex').toString('base64url');

// Secret key 1 is the generator point: a fixed vector shared with the C++
// implementation (cpp/src/main.cpp "compat" command).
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

test('the genesis block is pinned to the shared RevoCoin chain parameter', () => {
  const genesis = createGenesis();
  assert.equal(blockHashDisplay(genesis), GENESIS_HASH);
  assert.equal(hashToDisplay(blockHash(genesis)), GENESIS_HASH);
  assert.equal(displayToHash(GENESIS_HASH), blockHash(genesis));
  assert.equal(genesis.height, 0);
  assert.equal(genesis.previousHash, '00'.repeat(32));
  assert.equal(genesis.transactions.length, 1);
  assert.equal(isCoinbase(genesis.transactions[0]), true);
  assert.equal(coinbaseHeight(genesis.transactions[0]), 0);
  assert.equal(genesis.transactions[0].outputs[0].amount, 0);
  assert.equal(merkleRoot(genesis.transactions), txId(genesis.transactions[0]));
  assert.equal(meetsTarget(blockHash(genesis), genesis.bits), true);
});

test('Base58Check addresses use version 0x52 and reject corruption', () => {
  const wallet = fixedWallet();
  assert.equal(wallet.publicKey, FIXED_PUBLIC_KEY);
  assert.equal(wallet.address, FIXED_ADDRESS);
  assert.equal(hash160(Buffer.from(wallet.publicKey, 'hex')).toString('hex'), decodeAddress(wallet.address).toString('hex'));

  const raw = base58Decode(wallet.address);
  assert.equal(raw.length, 25);
  assert.equal(raw[0], ADDRESS_VERSION);

  const corrupted = `${wallet.address.slice(0, -1)}${wallet.address.endsWith('1') ? '2' : '1'}`;
  assert.equal(decodeAddress(corrupted), null);
  assert.equal(isAddress(corrupted), false);

  const payload = Buffer.concat([Buffer.from([0x00]), decodeAddress(wallet.address)]);
  const wrongVersion = base58Encode(Buffer.concat([payload, hash256(payload).subarray(0, 4)]));
  assert.equal(decodeAddress(wrongVersion), null);

  assert.equal(isAddress(''), false);
  assert.equal(isAddress('not-an-address'), false);
  assert.equal(isAddress(wallet.address), true);

  for (const bytes of [Buffer.alloc(0), Buffer.alloc(1), Buffer.alloc(3), Buffer.from([0, 1, 2, 3]), Buffer.from([0x52, 1, 2])]) {
    assert.deepEqual(base58Decode(base58Encode(bytes)), bytes);
  }
  assert.equal(base58Encode(Buffer.alloc(3)), '111');
});

test('ECDSA signatures bind the digest, the key and the public key hash', () => {
  const wallet = fixedWallet();
  const signature = signDigest(FIXED_DIGEST, wallet.privateKey);
  assert.equal(signature[0], 0x30);
  assert.equal(verifyDigest(wallet.publicKey, FIXED_DIGEST, signature), true);

  const changed = Buffer.from(FIXED_DIGEST);
  changed[0] ^= 1;
  assert.equal(verifyDigest(wallet.publicKey, changed, signature), false);
  assert.equal(verifyDigest(createWallet().publicKey, FIXED_DIGEST, signature), false);
  assert.equal(verifyDigest(wallet.publicKey, FIXED_DIGEST, Buffer.from([0x30, 0x00])), false);
  assert.equal(publicKeyHash(wallet.publicKey).toString('hex'), hash160(Buffer.from(wallet.publicKey, 'hex')).toString('hex'));
  assert.match(wallet.publicKey, /^0[23][0-9a-f]{64}$/);
});

test('amounts use eight decimal places and reject out-of-range values', () => {
  assert.equal(parseAmount('50'), 50 * COIN);
  assert.equal(parseAmount('0.00000001'), 1);
  assert.equal(parseAmount('21000000'), MAX_MONEY);
  assert.equal(parseAmount('12.34567890'), 12 * COIN + 34_567_890);
  assert.equal(formatAmount(12 * COIN + 34_567_890), '12.34567890');
  assert.equal(formatAmount(0), '0.00000000');

  assert.throws(() => parseAmount('0'), /out of range/);
  assert.throws(() => parseAmount('-1'), /invalid/);
  assert.throws(() => parseAmount('1.000000001'), /invalid/);
  assert.throws(() => parseAmount('21000000.00000001'), /too large|out of range/);
  assert.throws(() => parseAmount('abc'), /invalid/);
  assert.throws(() => parseAmount('1,5'), /invalid/);
});

test('the subsidy halves every 210,000 blocks and stays under the cap', () => {
  assert.equal(subsidy(0), INITIAL_SUBSIDY);
  assert.equal(subsidy(HALVING_INTERVAL - 1), INITIAL_SUBSIDY);
  assert.equal(subsidy(HALVING_INTERVAL), INITIAL_SUBSIDY / 2);
  assert.equal(subsidy(HALVING_INTERVAL * 2), INITIAL_SUBSIDY / 4);
  assert.equal(subsidy(HALVING_INTERVAL * 63), 0);

  let total = 0;
  for (let height = 0; height < HALVING_INTERVAL * 64; height += 1) total += subsidy(height);
  assert.ok(total <= MAX_MONEY);
  assert.ok(total > MAX_MONEY - 10 * COIN);
});

test('transaction serialization is deterministic and commits to every field', () => {
  const wallet = fixedWallet();
  const coinbase = createCoinbase(wallet.address, 7, 50 * COIN, 'RevoCoin test');
  const serialized = serializeTransaction(coinbase);
  assert.deepEqual(serializeTransaction(JSON.parse(JSON.stringify(coinbase))), serialized);
  const messageBytes = Buffer.byteLength('RevoCoin test');
  assert.equal(serialized.length, 12 + (32 + 4 + (4 + messageBytes) + 4) + 4 + 28);
  assert.equal(txIdDisplay(coinbase), hashToDisplay(txId(coinbase)));

  const changed = {
    ...coinbase,
    outputs: [{ ...coinbase.outputs[0], amount: coinbase.outputs[0].amount + 1 }],
  };
  assert.notEqual(txId(changed), txId(coinbase));
  assert.notEqual(signatureHash(coinbase, 0).toString('hex'), signatureHash(changed, 0).toString('hex'));
});

test('validates signatures, fees and double spends against a UTXO view', () => {
  const alice = fixedWallet();
  const bob = createWallet();
  const fundingId = 'ab'.repeat(32);
  const utxos = new Map([[outpointKey(fundingId, 0), {
    address: alice.address,
    amount: 10 * COIN,
    height: 4,
    coinbase: false,
  }]]);
  const unsigned = {
    version: 1,
    lockTime: 0,
    inputs: [{ txId: fundingId, outputIndex: 0, publicKey: alice.publicKey, signature: '' }],
    outputs: [
      { address: bob.address, amount: 4 * COIN },
      { address: alice.address, amount: 6 * COIN - 1_000 },
    ],
  };
  const transaction = signTransaction(unsigned, alice.privateKey);
  assert.equal(validateTransaction(transaction, utxos, { height: 5 }).fee, 1_000);
  assert.equal(verifyTransactionSignature(transaction, 0, alice.address), true);
  assert.equal(verifyTransactionSignature(transaction, 0, bob.address), false);

  const tampered = {
    ...transaction,
    outputs: [{ ...transaction.outputs[0], amount: 5 * COIN }, transaction.outputs[1]],
  };
  assert.throws(() => validateTransaction(tampered, utxos, { height: 5 }), /invalid signature/);

  const overspend = signTransaction({
    ...unsigned,
    outputs: [{ address: bob.address, amount: 11 * COIN }],
  }, alice.privateKey);
  assert.throws(() => validateTransaction(overspend, utxos, { height: 5 }), /more than its inputs/);

  const duplicated = signTransaction({
    ...unsigned,
    inputs: [unsigned.inputs[0], unsigned.inputs[0]],
    outputs: [{ address: bob.address, amount: 10 * COIN }],
  }, alice.privateKey);
  assert.throws(() => validateTransaction(duplicated, utxos, { height: 5 }), /duplicate input/);

  const locked = signTransaction({ ...unsigned, lockTime: 100 }, alice.privateKey);
  assert.throws(() => validateTransaction(locked, utxos, { height: 5 }), /not final/);

  const afterSpend = new Map(utxos);
  applyTransaction(transaction, afterSpend, 5);
  assert.throws(() => validateTransaction(transaction, afterSpend, { height: 6 }), /missing or already spent/);
  assert.throws(
    () => validateTransaction(createCoinbase(alice.address, 5, INITIAL_SUBSIDY), utxos, { height: 5 }),
    /coinbase/,
  );
});

test('coinbase rewards mature after 100 confirmation blocks', () => {
  const alice = createWallet();
  const node = new RevoNode();
  const block = node.mine(alice.address);
  assert.equal(block.height, 1);
  assert.equal(node.height, 1);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY);
  assert.equal(node.spendableBalance(alice.address), 0);

  const coin = node.getUtxos(alice.address)[0];
  assert.equal(coin.coinbase, true);
  const transaction = signTransaction({
    version: 1,
    lockTime: 0,
    inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: alice.publicKey, signature: '' }],
    outputs: [{ address: alice.address, amount: coin.amount - 1_000 }],
  }, alice.privateKey);

  assert.throws(
    () => validateTransaction(transaction, node.utxos, { height: node.height + 1 }),
    /not mature yet/,
  );
  assert.equal(
    validateTransaction(transaction, node.utxos, { height: 1 + COINBASE_MATURITY }).fee,
    1_000,
  );
});

test('pending spends lock their inputs and leave confirmed coins spendable', () => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  for (let block = 0; block < 101; block += 1) node.mine(alice.address);
  assert.equal(node.balance(alice.address), 101 * INITIAL_SUBSIDY);
  assert.equal(node.spendableBalance(alice.address), 2 * INITIAL_SUBSIDY);
  assert.equal(node.spendableUtxos(alice.address).length, 2);

  const pay = (amount, fee) => {
    const [coin] = node.spendableUtxos(alice.address).sort((left, right) => right.amount - left.amount);
    const change = coin.amount - amount - fee;
    const outputs = [{ address: bob.address, amount }];
    if (change > 0) outputs.push({ address: alice.address, amount: change });
    return signTransaction({
      version: 1,
      lockTime: 0,
      inputs: [{ txId: coin.txId, outputIndex: coin.outputIndex, publicKey: alice.publicKey, signature: '' }],
      outputs,
    }, alice.privateKey);
  };

  const first = pay(parseAmount('10'), parseAmount('0.001'));
  node.addTransaction(first);
  const firstOutpoint = outpointKey(first.inputs[0].txId, first.inputs[0].outputIndex);
  assert.equal(node.pendingSpentOutpoints().has(firstOutpoint), true);
  assert.equal(node.balance(alice.address), 101 * INITIAL_SUBSIDY);
  assert.equal(node.spendableBalance(alice.address), INITIAL_SUBSIDY);
  assert.equal(node.spendableUtxos(alice.address).length, 1);
  assert.equal(node.spendableUtxos(alice.address)
    .some((coin) => outpointKey(coin.txId, coin.outputIndex) === firstOutpoint), false);
  assert.throws(
    () => selectSpendableCoins(node.spendableUtxos(alice.address), parseAmount('60') + parseAmount('0.001')),
    /not enough spendable balance: 50\.00000000 RVC is spendable/,
  );

  const second = pay(parseAmount('20'), parseAmount('0.002'));
  const secondOutpoint = outpointKey(second.inputs[0].txId, second.inputs[0].outputIndex);
  assert.notEqual(secondOutpoint, firstOutpoint);
  node.addTransaction(second);
  assert.equal(node.spendableBalance(alice.address), 0);
  assert.equal(node.spendableUtxos(alice.address).length, 0);
  assert.equal(node.mempool.size, 2);

  const block = node.mine(alice.address);
  assert.equal(block.transactions.length, 3);
  assert.equal(node.mempool.size, 0);
  assert.equal(node.balance(bob.address), parseAmount('30'));
  assert.equal(node.balance(alice.address), parseAmount('5070'));
  assert.equal(node.spendableBalance(alice.address), parseAmount('119.997'));
  assert.deepEqual(
    node.spendableUtxos(alice.address).map((coin) => coin.amount).sort((left, right) => left - right),
    [parseAmount('29.998'), parseAmount('39.999'), INITIAL_SUBSIDY].sort((left, right) => left - right),
  );
  assert.equal(node.validateChain(), true);
});

test('coin selection caps inputs by the transaction size limit and reports clear errors', () => {
  assert.equal(maxTransactionInputs(2), 670);
  assert.equal(maxTransactionInputs(MAX_TX_OUTPUTS + 1), 0);
  const coins = [
    { amount: 50 * COIN },
    { amount: 50 * COIN },
    { amount: parseAmount('43.28999') },
    ...Array.from({ length: 671 }, () => ({ amount: COIN / 100 })),
  ];
  assert.equal(maxSingleTransactionValue(coins), parseAmount('149.95999'));
  assert.throws(() => maxSingleTransactionValue(coins, 0), /at least one payment output is required/);
  assert.throws(
    () => selectSpendableCoins(coins, parseAmount('149.95999') + 1),
    /transaction is too large: this payment needs more coins than fit in one transaction \(maximum 149\.95999000 RVC including fee; send a smaller amount\)/,
  );
  assert.throws(
    () => selectSpendableCoins(coins, parseAmount('150')),
    /not enough spendable balance: 149\.99999000 RVC is spendable \(coinbase rewards mature after 100 blocks and pending payments lock their inputs\)/,
  );
  const maximum = selectSpendableCoins(coins, parseAmount('149.95999'));
  assert.equal(maximum.selected.length, 670);
  assert.equal(maximum.available, parseAmount('149.95999'));
  assert.equal(maximum.maxTotal, parseAmount('149.95999'));
  assert.equal(maximum.totalSpendable, parseAmount('149.99999'));
  assert.equal(maximum.maxInputs, 670);
  assert.throws(() => selectSpendableCoins(coins, 1, MAX_TX_OUTPUTS), /output limit leaves no room for inputs/);
});

test('a mined chain reloads from its serialized node state', () => {
  const alice = createWallet();
  const bob = createWallet();
  const node = new RevoNode();
  node.mine(alice.address);
  node.mine(bob.address);

  assert.equal(node.height, 2);
  assert.equal(node.balance(alice.address), INITIAL_SUBSIDY);
  assert.equal(node.balance(bob.address), INITIAL_SUBSIDY);
  assert.equal(node.totalUnspent(), 2 * INITIAL_SUBSIDY);
  assert.equal(node.validateChain(), true);

  const reloaded = new RevoNode(JSON.parse(JSON.stringify(node.toJSON())));
  assert.equal(reloaded.height, node.height);
  assert.equal(blockHash(reloaded.tip), blockHash(node.tip));
  assert.equal(reloaded.balance(alice.address), INITIAL_SUBSIDY);
  assert.equal(reloaded.balance(bob.address), INITIAL_SUBSIDY);
  assert.deepEqual(reloaded.status(), node.status());
  assert.equal(reloaded.validateChain(), true);
});

test('fork choice follows cumulative proof-of-work and reorganizes the UTXO set', () => {
  const alice = createWallet();
  const bob = createWallet();
  const left = new RevoNode();
  left.mine(alice.address);
  left.mine(alice.address);

  const right = new RevoNode();
  right.mine(bob.address);
  assert.ok(chainWork(left.chain) > chainWork(right.chain));
  assert.equal(chainWork(left.chain), chainWork(right.chain) + blockWork(left.chain[2].bits));

  assert.equal(right.syncChain(left.chain), true);
  assert.equal(right.height, 2);
  assert.equal(right.balance(alice.address), 2 * INITIAL_SUBSIDY);
  assert.equal(right.balance(bob.address), 0);
  assert.equal(right.validateChain(), true);

  right.mine(bob.address);
  right.mine(bob.address);
  assert.equal(right.height, 4);
  assert.equal(left.syncChain(right.chain), true);
  assert.equal(left.height, 4);
  assert.equal(left.balance(alice.address), 2 * INITIAL_SUBSIDY);
  assert.equal(left.balance(bob.address), 2 * INITIAL_SUBSIDY);
  assert.equal(left.validateChain(), true);
  assert.equal(blockHash(left.tip), blockHash(right.tip));

  assert.equal(left.syncChain(right.chain), false);
  assert.equal(left.syncChain(right.chain.slice(0, 3)), false);
});

test('blocks commit to the previous hash, Merkle root and proof-of-work', () => {
  const alice = createWallet();
  const node = new RevoNode();
  const first = node.mine(alice.address);
  assert.equal(first.previousHash, blockHash(node.chain[0]));
  assert.equal(first.merkleRoot, merkleRoot(first.transactions));
  assert.equal(meetsTarget(blockHash(first), first.bits), true);
  assert.throws(() => node.addBlock(first), /duplicate transaction/);

  const wrongPrevious = mineBlock({
    height: 2,
    previousHash: '00'.repeat(32),
    transactions: [createCoinbase(alice.address, 2, subsidy(2))],
    bits: nextBits(node.chain),
    timestamp: medianTimePast(node.chain) + 1,
  });
  assert.throws(
    () => validateBlock(wrongPrevious, node.tip, node.utxos, { chain: node.chain }),
    /does not extend/,
  );

  const badMerkle = { ...first, merkleRoot: '11'.repeat(32) };
  assert.throws(
    () => validateBlock(badMerkle, node.chain[0], new Map(), { chain: [node.chain[0]] }),
    /proof-of-work|merkle/,
  );
});

test('mineBlock reports periodic and final hash progress', () => {
  const previousHash = '00'.repeat(32);
  const transactions = [];
  let timestamp = 0;
  let expected = null;
  for (; timestamp < 64; timestamp += 1) {
    const candidate = mineBlock({ height: 1, previousHash, transactions, bits: POW_LIMIT_BITS, timestamp });
    if (candidate.nonce >= 16_384) {
      expected = candidate;
      break;
    }
  }
  assert.ok(expected, 'could not find a launch-difficulty block past two progress intervals');

  const updates = [];
  const block = mineBlock({
    height: 1,
    previousHash,
    transactions,
    bits: POW_LIMIT_BITS,
    timestamp,
    onProgress: (tries) => updates.push(tries),
  });
  assert.equal(block.nonce, expected.nonce);
  assert.equal(blockHash(block), blockHash(expected));
  assert.equal(updates[0], 8_192);
  assert.ok(updates.length >= 2, 'expected periodic updates before solve');
  for (let index = 0; index < updates.length - 1; index += 1) {
    assert.equal(updates[index], 8_192 * (index + 1));
  }
  assert.equal(updates.at(-1), block.nonce + 1);
  assert.ok(updates.at(-1) > updates.at(-2));

  assert.throws(() => mineBlock({
    height: 1, previousHash, transactions, bits: POW_LIMIT_BITS, timestamp, onProgress: 'nope',
  }), /onProgress must be a function/);
});

test('RevoNode.mine forwards progress and validates the callback', () => {
  const alice = createWallet();
  const node = new RevoNode();
  const updates = [];
  const block = node.mine(alice.address, { onProgress: (tries) => updates.push(tries) });
  assert.ok(updates.length >= 1);
  assert.equal(updates.at(-1), block.nonce + 1);
  for (const value of updates.slice(0, -1)) assert.equal(value % 8_192, 0);
  assert.throws(() => node.mine(alice.address, { onProgress: 5 }), /onProgress must be a function/);
});

test('a coinbase cannot claim more than the subsidy plus fees', () => {
  const alice = createWallet();
  const reward = subsidy(3);
  validateCoinbase(createCoinbase(alice.address, 3, reward), 3, reward);
  assert.throws(
    () => validateCoinbase(createCoinbase(alice.address, 3, reward + 1), 3, reward),
    /more than the subsidy/,
  );
  assert.throws(
    () => validateCoinbase(createCoinbase(alice.address, 4, reward), 3, reward),
    /height/,
  );
  const signed = createCoinbase(alice.address, 3, reward);
  signed.inputs[0].signature = '00';
  assert.throws(() => validateCoinbase(signed, 3, reward), /must not be signed/);
});

test('Merkle trees commit to all transactions and prove inclusion', () => {
  const alice = createWallet();
  const transactions = [0, 1, 2].map((height) =>
    createCoinbase(alice.address, height, INITIAL_SUBSIDY, `merkle-${height}`));
  const root = merkleRoot(transactions);
  assert.equal(merkleRoot([transactions[0]]), txId(transactions[0]));
  for (const transaction of transactions) {
    const id = txId(transaction);
    assert.equal(verifyMerkleProof(id, merkleProof(transactions, id), root), true);
  }

  const id = txId(transactions[1]);
  const proof = merkleProof(transactions, id);
  const tampered = proof.map((step, index) =>
    index === 0 ? { ...step, hash: '00'.repeat(32) } : step);
  assert.equal(verifyMerkleProof(id, tampered, root), false);
  assert.throws(() => merkleProof(transactions, 'ff'.repeat(32)), /not found/);
});

test('difficulty retargets at the 2016-block boundary with a 4x clamp', () => {
  const limit = compactToTarget(POW_LIMIT_BITS);
  assert.equal(targetToCompact(limit), POW_LIMIT_BITS);
  assert.equal(targetToCompact(compactToTarget(0x1d00ffff)), 0x1d00ffff);

  const chain = Array.from({ length: RETARGET_INTERVAL }, (_, height) => ({
    height,
    timestamp: 1_700_000_000 + height * 300,
    bits: POW_LIMIT_BITS,
  }));
  const fastBits = nextBits(chain);
  const actual = chain.at(-1).timestamp - chain[0].timestamp;
  assert.equal(fastBits, targetToCompact((limit * BigInt(actual)) / BigInt(TARGET_TIMESPAN)));
  assert.ok(compactToTarget(fastBits) < limit);

  for (const block of chain) block.timestamp = 1_700_000_000 + block.height * 3_000;
  assert.equal(nextBits(chain), POW_LIMIT_BITS);
  assert.equal(nextBits(chain.slice(0, RETARGET_INTERVAL - 1)), POW_LIMIT_BITS);
  assert.equal(medianTimePast(chain.slice(0, 11)), chain[5].timestamp);
});

test('hashing and display order match Bitcoin conventions', () => {
  const empty = hash256(Buffer.alloc(0));
  assert.equal(empty.toString('hex'), '5df6e0e2761359d30a8275058e299fcc0381534545f55cf43e41983f5d4c9456');
  assert.equal(sha256(Buffer.from('abc')).toString('hex'),
    'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
  assert.equal(hash160(Buffer.alloc(0)).toString('hex'), 'b472a266d0bd89c13706a4132ccfb16f7c3b9fcb');
  assert.equal(hashToDisplay(displayToHash('00'.repeat(32))), '00'.repeat(32));
  assert.throws(() => displayToHash('not-a-hash'), /64 hex/);
});
