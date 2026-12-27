import {
  COINBASE_MATURITY, MAX_BLOCK_BYTES, MAX_BLOCK_TRANSACTIONS, MAX_MEMPOOL_BYTES,
  MAX_MEMPOOL_TRANSACTIONS, MAX_MONEY, applyTransaction, blockHash, chainWork,
  createCoinbase, createGenesis, decodeAddress, hash160, hashToDisplay, isAddress,
  isCoinbase, medianTimePast, mineBlock, nextBits, now, outpointKey,
  serializeTransaction, subsidy, txId, txIdDisplay, validateBlock, validateTransaction,
} from './core.js';

// Divides a fee by a serialized size into an exact integer quotient and
// remainder.  Floating-point division can round near an integer boundary when
// the fee is huge, so the remainder is corrected with exact integer arithmetic.
function divideFeeRate(fee, size) {
  let quotient = Math.floor(fee / size);
  let remainder = fee - quotient * size;
  if (remainder < 0) {
    quotient -= 1;
    remainder += size;
  } else if (remainder >= size) {
    quotient += 1;
    remainder -= size;
  }
  return { quotient, remainder };
}

// Compares two fee rates (fee / serialized size) exactly without multiplying a
// large fee by a size, which can exceed JavaScript's exact integer range.
function compareFeeRates(leftFee, leftSize, rightFee, rightSize) {
  const left = divideFeeRate(leftFee, leftSize);
  const right = divideFeeRate(rightFee, rightSize);
  if (left.quotient !== right.quotient) return left.quotient < right.quotient ? -1 : 1;
  const leftCross = left.remainder * rightSize;
  const rightCross = right.remainder * leftSize;
  return leftCross === rightCross ? 0 : leftCross < rightCross ? -1 : 1;
}

// A full local node.  It keeps the UTXO set for the active chain, validates
// every transaction and block against consensus rules, and maintains a
// dependency-ordered mempool.
//
// Admission policy (optional, enforced by addTransaction):
// - minFeeRate: minimum fee in atoms per serialized byte (default 0).
// - maxMempoolTransactions / maxMempoolBytes: size caps (defaults match the
//   network constants).  When a cap would be exceeded, the lowest-fee-rate
//   leaves are evicted, but only if the new transaction's fee rate is strictly
//   higher than every evicted transaction's fee rate.
// - A transaction that spends an outpoint already spent by a pending
//   transaction replaces that transaction and all of its descendants if its fee
//   strictly exceeds their summed fees and its fee rate strictly exceeds each
//   replaced transaction's fee rate.
// Saved mempool entries and transactions rechecked after a reorganization
// bypass these policy rules so a stricter policy never prevents startup.
export class RevoNode {
  constructor({
    chain,
    mempool,
    minFeeRate = 0,
    maxMempoolTransactions = MAX_MEMPOOL_TRANSACTIONS,
    maxMempoolBytes = MAX_MEMPOOL_BYTES,
  } = {}) {
    if (!Number.isSafeInteger(minFeeRate) || minFeeRate < 0 || minFeeRate > MAX_MONEY) {
      throw new RangeError('minFeeRate must be a non-negative integer up to MAX_MONEY');
    }
    if (!Number.isSafeInteger(maxMempoolTransactions) || maxMempoolTransactions < 1) {
      throw new RangeError('maxMempoolTransactions must be a positive integer');
    }
    if (!Number.isSafeInteger(maxMempoolBytes) || maxMempoolBytes < 1) {
      throw new RangeError('maxMempoolBytes must be a positive integer');
    }
    this.mempoolPolicy = Object.freeze({ minFeeRate, maxMempoolTransactions, maxMempoolBytes });
    this.chain = [];
    this.utxos = new Map();
    this.mempool = new Map();
    this.mempoolOrder = [];
    this.knownTxids = new Set();
    // Lookup indexes and a small transaction-id cache keep explorer queries
    // and incremental chain replay cheap as the chain grows.  They are derived
    // data: toJSON() only serializes the chain and mempool.
    this.blockIndex = new Map();
    this.txIndex = new Map();
    this.txIds = new WeakMap();
    this.#loadChain(chain);
    if (Array.isArray(mempool)) {
      for (const transaction of mempool) this.#admitTransaction(transaction, false);
    }
  }

  #txId(transaction) {
    let id = this.txIds.get(transaction);
    if (id === undefined) {
      id = txId(transaction);
      this.txIds.set(transaction, id);
    }
    return id;
  }

  #indexBlock(block, height) {
    this.blockIndex.set(blockHash(block), height);
    block.transactions.forEach((transaction, index) => {
      this.txIndex.set(this.#txId(transaction), { height, index });
    });
  }

  #loadChain(chain) {
    const genesis = createGenesis();
    if (!Array.isArray(chain) || chain.length === 0) {
      this.chain = [genesis];
      this.knownTxids.add(this.#txId(genesis.transactions[0]));
      this.#indexBlock(genesis, 0);
      return;
    }
    if (blockHash(chain[0]) !== blockHash(genesis)) throw new Error('wrong RevoCoin genesis block');
    this.chain = [chain[0]];
    this.knownTxids.add(this.#txId(chain[0].transactions[0]));
    this.#indexBlock(chain[0], 0);
    for (let i = 1; i < chain.length; i += 1) {
      const block = chain[i];
      for (const transaction of block.transactions) {
        const id = this.#txId(transaction);
        if (this.knownTxids.has(id)) throw new Error('chain contains a duplicate transaction');
        this.knownTxids.add(id);
      }
      // Blocks that only pay a coinbase can validate in place; nodes own the
      // UTXO map, so replay stays linear instead of copying the whole set for
      // every block.  Blocks with transfers are validated against a copy.
      this.utxos = validateBlock(block, this.chain.at(-1), this.utxos, {
        chain: this.chain,
        inPlace: true,
      });
      this.chain.push(block);
      this.#indexBlock(block, i);
    }
  }

  get height() { return this.chain.length - 1; }
  get tip() { return this.chain.at(-1); }

  addTransaction(transaction) {
    return this.#admitTransaction(transaction, true);
  }

  // Shared by public submissions and internal loads.  `enforcePolicy` is false
  // for saved mempool entries and transactions rechecked after a reorganization:
  // those still must be valid against the UTXO set and free of conflicts, but
  // the node's min fee rate, replacement rules, and mempool size limits are not
  // applied again.
  #admitTransaction(transaction, enforcePolicy) {
    const id = this.#txId(transaction);
    if (this.mempool.has(id) || this.knownTxids.has(id)) throw new Error('transaction is already known');
    const height = this.height + 1;
    const size = serializeTransaction(transaction).length;
    const policy = this.mempoolPolicy;

    // Build the UTXO view with every pending transaction applied and index the
    // mempool at the same time: which transaction spends each outpoint, each
    // pending transaction's fee and size, and its age.
    const spentBy = new Map();
    const children = new Map();
    const fees = new Map();
    const sizes = new Map();
    const orderIndex = new Map();
    const fullView = new Map(this.utxos);
    let mempoolBytes = 0;
    this.mempoolOrder.forEach((pendingId, index) => {
      const pending = this.mempool.get(pendingId);
      const pendingSize = serializeTransaction(pending).length;
      let inputTotal = 0;
      for (const input of pending.inputs) {
        const key = outpointKey(input.txId, input.outputIndex);
        const coin = fullView.get(key);
        if (coin === undefined) throw new Error('mempool contains an invalid transaction');
        inputTotal += coin.amount;
        spentBy.set(key, pendingId);
        if (this.mempool.has(input.txId)) {
          const siblings = children.get(input.txId);
          if (siblings === undefined) children.set(input.txId, [pendingId]);
          else siblings.push(pendingId);
        }
      }
      let outputTotal = 0;
      for (const output of pending.outputs) outputTotal += output.amount;
      fees.set(pendingId, inputTotal - outputTotal);
      sizes.set(pendingId, pendingSize);
      orderIndex.set(pendingId, index);
      mempoolBytes += pendingSize;
      applyTransaction(pending, fullView, height);
    });

    // Direct conflicts are pending transactions that already spend one of the
    // new transaction's inputs.  A replacement must also remove every descendant
    // of those transactions, because their inputs come from a replaced parent.
    const replaced = new Set();
    if (enforcePolicy) {
      for (const input of transaction.inputs) {
        const spender = spentBy.get(outpointKey(input.txId, input.outputIndex));
        if (spender !== undefined) replaced.add(spender);
      }
      if (replaced.size > 0) {
        const queue = [...replaced];
        while (queue.length > 0) {
          const current = queue.pop();
          for (const child of children.get(current) ?? []) {
            if (replaced.has(child)) continue;
            replaced.add(child);
            queue.push(child);
          }
        }
      }
    }

    // Replacement transactions are validated against the UTXO view with the
    // conflicting transactions and all of their descendants left out.  Every
    // other pending transaction stays applied.
    let view = fullView;
    if (replaced.size > 0) {
      view = new Map(this.utxos);
      for (const pendingId of this.mempoolOrder) {
        if (!replaced.has(pendingId)) applyTransaction(this.mempool.get(pendingId), view, height);
      }
    }
    const fee = validateTransaction(transaction, view, { height }).fee;

    const evicted = new Set();
    if (enforcePolicy) {
      if (policy.minFeeRate > 0 && divideFeeRate(fee, size).quotient < policy.minFeeRate) {
        throw new Error(`transaction fee rate is below the minimum of ${policy.minFeeRate} atoms per byte`);
      }
      if (replaced.size > 0) {
        let replacedFees = 0;
        for (const replacedId of replaced) {
          replacedFees += fees.get(replacedId);
          if (compareFeeRates(fee, size, fees.get(replacedId), sizes.get(replacedId)) <= 0) {
            throw new Error("replacement fee rate must exceed every replaced transaction's fee rate");
          }
        }
        if (fee <= replacedFees) {
          throw new Error('replacement fee must exceed the combined fee of replaced transactions');
        }
      }

      let remainingCount = this.mempoolOrder.length - replaced.size;
      let remainingBytes = mempoolBytes;
      for (const replacedId of replaced) remainingBytes -= sizes.get(replacedId);
      if (remainingCount + 1 > policy.maxMempoolTransactions || remainingBytes + size > policy.maxMempoolBytes) {
        const remaining = new Set();
        for (const pendingId of this.mempoolOrder) {
          if (!replaced.has(pendingId)) remaining.add(pendingId);
        }
        // Count each transaction's children that stay in the mempool.  A
        // transaction is a leaf only when that count reaches zero.
        const childCount = new Map();
        for (const pendingId of remaining) childCount.set(pendingId, 0);
        for (const pendingId of remaining) {
          for (const input of this.mempool.get(pendingId).inputs) {
            if (remaining.has(input.txId)) childCount.set(input.txId, childCount.get(input.txId) + 1);
          }
        }
        // Ancestors of the new transaction cannot be evicted, because removing
        // them would invalidate the transaction being admitted.
        const ancestors = new Set();
        const stack = [];
        for (const input of transaction.inputs) {
          if (remaining.has(input.txId) && !ancestors.has(input.txId)) {
            ancestors.add(input.txId);
            stack.push(input.txId);
          }
        }
        while (stack.length > 0) {
          const current = stack.pop();
          for (const input of this.mempool.get(current).inputs) {
            if (remaining.has(input.txId) && !ancestors.has(input.txId)) {
              ancestors.add(input.txId);
              stack.push(input.txId);
            }
          }
        }
        // Evict lowest-fee-rate leaves first; ties go to the oldest.  Nothing
        // is removed until the loop finishes and all checks have passed.
        while (remainingCount + 1 > policy.maxMempoolTransactions ||
               remainingBytes + size > policy.maxMempoolBytes) {
          let candidate = null;
          for (const pendingId of remaining) {
            if (ancestors.has(pendingId) || childCount.get(pendingId) !== 0) continue;
            if (candidate === null) {
              candidate = pendingId;
              continue;
            }
            const comparison = compareFeeRates(
              fees.get(pendingId), sizes.get(pendingId), fees.get(candidate), sizes.get(candidate));
            if (comparison < 0 || (comparison === 0 && orderIndex.get(pendingId) < orderIndex.get(candidate))) {
              candidate = pendingId;
            }
          }
          if (candidate === null) throw new Error('mempool is full');
          if (compareFeeRates(fee, size, fees.get(candidate), sizes.get(candidate)) <= 0) {
            throw new Error('mempool is full: fee rate is too low to evict an existing transaction');
          }
          evicted.add(candidate);
          remaining.delete(candidate);
          remainingCount -= 1;
          remainingBytes -= sizes.get(candidate);
          for (const input of this.mempool.get(candidate).inputs) {
            if (remaining.has(input.txId)) childCount.set(input.txId, childCount.get(input.txId) - 1);
          }
        }
      }
    }

    if (replaced.size > 0 || evicted.size > 0) {
      const removed = new Set([...replaced, ...evicted]);
      for (const removedId of removed) this.mempool.delete(removedId);
      this.mempoolOrder = this.mempoolOrder.filter((pendingId) => !removed.has(pendingId));
    }
    this.mempool.set(id, transaction);
    this.mempoolOrder.push(id);
    return id;
  }

  mine(address, { onProgress } = {}) {
    if (!isAddress(address)) throw new Error('invalid miner address');
    if (onProgress !== undefined && onProgress !== null && typeof onProgress !== 'function') {
      throw new TypeError('onProgress must be a function');
    }
    const height = this.height + 1;
    const fullView = new Map(this.utxos);
    const fees = new Map();
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      try {
        fees.set(id, validateTransaction(transaction, fullView, { height }).fee);
        applyTransaction(transaction, fullView, height);
      } catch {
        // Invalid pending transactions are ignored and pruned when the block lands.
      }
    }
    const candidates = [...this.mempoolOrder].sort((left, right) => {
      const leftFee = fees.get(left) ?? 0;
      const rightFee = fees.get(right) ?? 0;
      return rightFee - leftFee || left.localeCompare(right);
    });
    const selectedView = new Map(this.utxos);
    const selected = [];
    const selectedIds = new Set();
    let totalFees = 0;
    let blockBytes = 80 + 4 + 200;
    const tryAdd = (id) => {
      if (selectedIds.has(id) || !fees.has(id)) return;
      const transaction = this.mempool.get(id);
      let fee = 0;
      try {
        fee = validateTransaction(transaction, selectedView, { height }).fee;
      } catch {
        return;
      }
      if (blockBytes + serializeTransaction(transaction).length > MAX_BLOCK_BYTES) return;
      if (selected.length + 1 >= MAX_BLOCK_TRANSACTIONS) return;
      blockBytes += serializeTransaction(transaction).length;
      totalFees += fee;
      selected.push(transaction);
      selectedIds.add(id);
      applyTransaction(transaction, selectedView, height);
    };
    for (const id of candidates) tryAdd(id);
    for (const id of this.mempoolOrder) tryAdd(id);

    const coinbase = createCoinbase(address, height, subsidy(height) + totalFees);
    const block = mineBlock({
      height,
      previousHash: blockHash(this.tip),
      bits: nextBits(this.chain),
      timestamp: Math.max(now(), medianTimePast(this.chain) + 1),
      transactions: [coinbase, ...selected],
      onProgress,
    });
    this.addBlock(block);
    return block;
  }

  addBlock(block) {
    for (const transaction of block.transactions) {
      if (this.knownTxids.has(this.#txId(transaction))) throw new Error('block contains a duplicate transaction');
    }
    const working = validateBlock(block, this.tip, this.utxos, { chain: this.chain, inPlace: true });
    for (const transaction of block.transactions) this.knownTxids.add(this.#txId(transaction));
    this.utxos = working;
    this.chain.push(block);
    this.#indexBlock(block, this.height);
    this.#pruneMempool();
    return blockHash(block);
  }

  // Bitcoin's fork choice is cumulative proof-of-work, not raw height.  When
  // the candidate simply extends the active chain, only the new suffix is
  // validated and applied (with a rollback snapshot for a bad suffix).  Any
  // other candidate is replayed in full before it can replace the active
  // chain.  Valid pending transactions are rechecked against the new UTXO set,
  // so a reorganization never carries invalid mempool entries over.
  syncChain(candidate) {
    if (!Array.isArray(candidate) || candidate.length === 0) return false;
    const currentLength = this.chain.length;
    if (
      candidate.length > currentLength &&
      blockHash(candidate[currentLength - 1]) === blockHash(this.tip)
    ) {
      return this.#extendChain(candidate.slice(currentLength));
    }
    if (chainWork(candidate) <= chainWork(this.chain)) return false;
    const replay = new RevoNode({ chain: candidate });
    const pending = this.mempoolOrder.map((id) => this.mempool.get(id));
    this.chain = replay.chain;
    this.utxos = replay.utxos;
    this.knownTxids = replay.knownTxids;
    this.blockIndex = replay.blockIndex;
    this.txIndex = replay.txIndex;
    this.txIds = replay.txIds;
    this.mempool.clear();
    this.mempoolOrder = [];
    for (const transaction of pending) {
      try {
        this.#admitTransaction(transaction, false);
      } catch {
        // The transaction conflicted with the winning branch.
      }
    }
    return true;
  }

  #extendChain(extension) {
    const snapshot = {
      chainLength: this.chain.length,
      utxos: new Map(this.utxos),
    };
    const addedTxIds = [];
    const addedBlockHashes = [];
    try {
      for (const block of extension) {
        for (const transaction of block.transactions) {
          if (this.knownTxids.has(this.#txId(transaction))) {
            throw new Error('block contains a duplicate transaction');
          }
        }
        const working = validateBlock(block, this.tip, this.utxos, {
          chain: this.chain,
          inPlace: true,
        });
        this.utxos = working;
        const height = this.chain.length;
        for (const transaction of block.transactions) {
          const id = this.#txId(transaction);
          this.knownTxids.add(id);
          addedTxIds.push(id);
        }
        const hash = blockHash(block);
        this.blockIndex.set(hash, height);
        addedBlockHashes.push(hash);
        block.transactions.forEach((transaction, index) => {
          this.txIndex.set(this.#txId(transaction), { height, index });
        });
        this.chain.push(block);
      }
    } catch {
      // Reject the whole suffix and restore the pre-extension state.
      this.chain.length = snapshot.chainLength;
      this.utxos = snapshot.utxos;
      for (const id of addedTxIds) this.knownTxids.delete(id);
      for (const hash of addedBlockHashes) this.blockIndex.delete(hash);
      for (const id of addedTxIds) this.txIndex.delete(id);
      return false;
    }
    this.#pruneMempool();
    return true;
  }

  #pruneMempool() {
    if (this.mempoolOrder.length === 0) return;
    const view = new Map(this.utxos);
    const kept = [];
    const keptIds = new Set();
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      if (!transaction) continue;
      try {
        validateTransaction(transaction, view, { height: this.height + 1 });
        applyTransaction(transaction, view, this.height + 1);
        kept.push(id);
        keptIds.add(id);
      } catch {
        // Confirmed or conflicted; drop it.
      }
    }
    for (const id of this.mempoolOrder) if (!keptIds.has(id)) this.mempool.delete(id);
    this.mempoolOrder = kept;
  }

  balance(address) {
    let total = 0;
    for (const coin of this.utxos.values()) if (coin.address === address) total += coin.amount;
    return total;
  }

  // Outpoints already spent by a transaction waiting in the mempool.  Those
  // coins stay in the UTXO set until a block confirms the spend, but they must
  // not be reported as spendable or selected again.
  pendingSpentOutpoints() {
    const spent = new Set();
    for (const transaction of this.mempool.values()) {
      for (const input of transaction.inputs) spent.add(outpointKey(input.txId, input.outputIndex));
    }
    return spent;
  }

  spendableBalance(address) {
    const nextHeight = this.height + 1;
    const pending = this.pendingSpentOutpoints();
    let total = 0;
    for (const [key, coin] of this.utxos) {
      if (coin.address !== address || pending.has(key)) continue;
      if (coin.coinbase && (nextHeight < coin.height || nextHeight - coin.height < COINBASE_MATURITY)) continue;
      total += coin.amount;
    }
    return total;
  }

  // Mature UTXOs owned by the address that are not already spent by a pending
  // transaction.  Callers sort and size-cap the result for coin selection.
  spendableUtxos(address) {
    const nextHeight = this.height + 1;
    const pending = this.pendingSpentOutpoints();
    return [...this.utxos.entries()]
      .filter(([key, coin]) => coin.address === address && !pending.has(key) &&
        (!coin.coinbase || (nextHeight >= coin.height && nextHeight - coin.height >= COINBASE_MATURITY)))
      .map(([key, coin]) => {
        const [id, index] = key.split(':');
        return { ...coin, txId: id, outputIndex: Number(index) };
      });
  }

  getUtxos(address) {
    return [...this.utxos.entries()]
      .filter(([, coin]) => coin.address === address)
      .map(([key, coin]) => {
        const [id, index] = key.split(':');
        return { ...coin, txId: id, outputIndex: Number(index) };
      });
  }

  // Explorer lookups.  They accept either block height or either hash display
  // order, and either transaction-id display order, so links are stable while
  // remaining compatible with the hex shown by the CLI and JSON API.
  findBlock(identifier) {
    const text = String(identifier);
    if (/^\d+$/.test(text)) {
      const height = Number(text);
      return Number.isSafeInteger(height) && height >= 0 && height < this.chain.length
        ? this.chain[height]
        : null;
    }
    if (!/^[0-9a-fA-F]{64}$/.test(text)) return null;
    const wanted = text.toLowerCase();
    const height = this.blockIndex.get(wanted) ?? this.blockIndex.get(hashToDisplay(wanted));
    return height === undefined ? null : this.chain[height];
  }

  findTransaction(identifier) {
    const text = String(identifier).toLowerCase();
    if (!/^[0-9a-f]{64}$/.test(text)) return null;
    const entry = this.txIndex.get(text) ?? this.txIndex.get(hashToDisplay(text));
    if (entry !== undefined) {
      const block = this.chain[entry.height];
      return {
        transaction: block.transactions[entry.index],
        block,
        height: entry.height,
        index: entry.index,
        confirmed: true,
      };
    }
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      if (id === text || hashToDisplay(id) === text) {
        return { transaction, block: null, height: null, index: null, confirmed: false };
      }
    }
    return null;
  }

  outputFor(transactionId, outputIndex) {
    const found = this.findTransaction(transactionId);
    if (!found) return null;
    return found.transaction.outputs[outputIndex] ?? null;
  }

  addressHistory(address) {
    const decoded = decodeAddress(address);
    if (decoded === null) return [];
    const ownsInput = (publicKey) => {
      try {
        return hash160(Buffer.from(publicKey, 'hex')).equals(decoded);
      } catch {
        return false;
      }
    };
    const entries = [];
    const collect = (transaction, block) => {
      let received = 0;
      for (const output of transaction.outputs) {
        if (output.address === address) received += output.amount;
      }
      let spent = 0;
      if (!isCoinbase(transaction)) {
        for (const input of transaction.inputs) {
          if (!ownsInput(input.publicKey)) continue;
          const previous = this.outputFor(input.txId, input.outputIndex);
          if (previous) spent += previous.amount;
        }
      }
      if (received > 0 || spent > 0) {
        entries.push({
          transaction,
          block,
          height: block ? block.height : null,
          received,
          spent,
        });
      }
    };
    for (const block of this.chain) {
      for (const transaction of block.transactions) collect(transaction, block);
    }
    for (const id of this.mempoolOrder) collect(this.mempool.get(id), null);
    return entries.reverse();
  }

  totalUnspent() {
    let total = 0;
    for (const coin of this.utxos.values()) total += coin.amount;
    return total;
  }

  status() {
    return {
      height: this.height,
      tip: blockHash(this.tip),
      genesis: blockHash(this.chain[0]),
      mempool: this.mempool.size,
      utxos: this.utxos.size,
      unspent: this.totalUnspent(),
      nextBits: nextBits(this.chain),
    };
  }

  validateChain() {
    const replay = new RevoNode({ chain: this.chain });
    if (blockHash(replay.tip) !== blockHash(this.tip)) throw new Error('chain replay mismatch');
    return true;
  }

  toJSON() {
    return {
      chain: this.chain,
      mempool: this.mempoolOrder.map((id) => this.mempool.get(id)),
    };
  }
}
