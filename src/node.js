import {
  COINBASE_MATURITY, MAX_BLOCK_BYTES, MAX_BLOCK_TRANSACTIONS, MAX_MEMPOOL_BYTES,
  MAX_MEMPOOL_TRANSACTIONS, applyTransaction, blockHash, chainWork, createCoinbase,
  createGenesis, decodeAddress, hash160, hashToDisplay, isAddress, isCoinbase,
  medianTimePast, mineBlock, nextBits, now, outpointKey, serializeTransaction,
  subsidy, txId, txIdDisplay, validateBlock, validateTransaction,
} from './core.js';

// A full local node.  It keeps the UTXO set for the active chain, validates
// every transaction and block against consensus rules, and maintains a
// dependency-ordered mempool.
export class RevoNode {
  constructor({ chain, mempool } = {}) {
    this.chain = [];
    this.utxos = new Map();
    this.mempool = new Map();
    this.mempoolOrder = [];
    this.knownTxids = new Set();
    this.#loadChain(chain);
    if (Array.isArray(mempool)) for (const transaction of mempool) this.addTransaction(transaction);
  }

  #loadChain(chain) {
    const genesis = createGenesis();
    if (!Array.isArray(chain) || chain.length === 0) {
      this.chain = [genesis];
      this.knownTxids.add(txId(genesis.transactions[0]));
      return;
    }
    if (blockHash(chain[0]) !== blockHash(genesis)) throw new Error('wrong RevoCoin genesis block');
    this.chain = [chain[0]];
    this.knownTxids.add(txId(genesis.transactions[0]));
    for (let i = 1; i < chain.length; i += 1) {
      const block = chain[i];
      for (const transaction of block.transactions) {
        const id = txId(transaction);
        if (this.knownTxids.has(id)) throw new Error('chain contains a duplicate transaction');
        this.knownTxids.add(id);
      }
      this.utxos = validateBlock(block, this.chain.at(-1), this.utxos, { chain: this.chain });
      this.chain.push(block);
    }
  }

  get height() { return this.chain.length - 1; }
  get tip() { return this.chain.at(-1); }

  addTransaction(transaction) {
    const id = txId(transaction);
    if (this.mempool.has(id) || this.knownTxids.has(id)) throw new Error('transaction is already known');
    const height = this.height + 1;
    const view = new Map(this.utxos);
    for (const pending of this.mempoolOrder) applyTransaction(this.mempool.get(pending), view, height);
    validateTransaction(transaction, view, { height });
    if (this.mempoolOrder.length >= MAX_MEMPOOL_TRANSACTIONS) throw new Error('mempool is full');
    let bytes = 0;
    for (const pending of this.mempoolOrder) bytes += serializeTransaction(this.mempool.get(pending)).length;
    if (bytes + serializeTransaction(transaction).length > MAX_MEMPOOL_BYTES) throw new Error('mempool is full');
    this.mempool.set(id, transaction);
    this.mempoolOrder.push(id);
    return id;
  }

  mine(address) {
    if (!isAddress(address)) throw new Error('invalid miner address');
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
    });
    this.addBlock(block);
    return block;
  }

  addBlock(block) {
    for (const transaction of block.transactions) {
      if (this.knownTxids.has(txId(transaction))) throw new Error('block contains a duplicate transaction');
    }
    const working = validateBlock(block, this.tip, this.utxos, { chain: this.chain });
    for (const transaction of block.transactions) this.knownTxids.add(txId(transaction));
    this.utxos = working;
    this.chain.push(block);
    this.#pruneMempool();
    return blockHash(block);
  }

  // Bitcoin's fork choice is cumulative proof-of-work, not raw height.  The
  // candidate chain is fully replayed and validated before it can replace the
  // active chain.  Valid pending transactions are rechecked against the new
  // UTXO set, so a reorganization never carries invalid mempool entries over.
  syncChain(candidate) {
    if (!Array.isArray(candidate) || candidate.length === 0) return false;
    if (chainWork(candidate) <= chainWork(this.chain)) return false;
    const replay = new RevoNode({ chain: candidate });
    const pending = this.mempoolOrder.map((id) => this.mempool.get(id));
    this.chain = replay.chain;
    this.utxos = new Map(replay.utxos);
    this.knownTxids = new Set(replay.knownTxids);
    this.mempool.clear();
    this.mempoolOrder = [];
    for (const transaction of pending) {
      try {
        this.addTransaction(transaction);
      } catch {
        // The transaction conflicted with the winning branch.
      }
    }
    return true;
  }

  #pruneMempool() {
    const view = new Map(this.utxos);
    const kept = [];
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      if (!transaction) continue;
      try {
        validateTransaction(transaction, view, { height: this.height + 1 });
        applyTransaction(transaction, view, this.height + 1);
        kept.push(id);
      } catch {
        // Confirmed or conflicted; drop it.
      }
    }
    for (const id of this.mempoolOrder) if (!kept.includes(id)) this.mempool.delete(id);
    this.mempoolOrder = kept;
  }

  balance(address) {
    let total = 0;
    for (const coin of this.utxos.values()) if (coin.address === address) total += coin.amount;
    return total;
  }

  spendableBalance(address) {
    const nextHeight = this.height + 1;
    let total = 0;
    for (const coin of this.utxos.values()) {
      if (coin.address !== address) continue;
      if (coin.coinbase && (nextHeight < coin.height || nextHeight - coin.height < COINBASE_MATURITY)) continue;
      total += coin.amount;
    }
    return total;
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
    return this.chain.find((block) => {
      const hash = blockHash(block);
      return hash === wanted || hashToDisplay(hash) === wanted;
    }) ?? null;
  }

  findTransaction(identifier) {
    const text = String(identifier).toLowerCase();
    if (!/^[0-9a-f]{64}$/.test(text)) return null;
    for (let height = this.chain.length - 1; height >= 0; height -= 1) {
      const block = this.chain[height];
      const index = block.transactions.findIndex((transaction) =>
        txId(transaction) === text || txIdDisplay(transaction) === text);
      if (index >= 0) {
        return {
          transaction: block.transactions[index],
          block,
          height,
          index,
          confirmed: true,
        };
      }
    }
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      if (id === text || txIdDisplay(transaction) === text) {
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
    const previousOutputs = new Map();
    for (const block of this.chain) {
      for (const transaction of block.transactions) {
        const id = txId(transaction);
        transaction.outputs.forEach((output, index) => {
          previousOutputs.set(outpointKey(id, index), output);
        });
      }
    }
    for (const id of this.mempoolOrder) {
      const transaction = this.mempool.get(id);
      transaction.outputs.forEach((output, index) => {
        previousOutputs.set(outpointKey(id, index), output);
      });
    }

    const entries = [];
    const collect = (transaction, block) => {
      const received = transaction.outputs
        .filter((output) => output.address === address)
        .reduce((total, output) => total + output.amount, 0);
      let spent = 0;
      if (!isCoinbase(transaction)) {
        for (const input of transaction.inputs) {
          if (!ownsInput(input.publicKey)) continue;
          const previous = previousOutputs.get(outpointKey(input.txId, input.outputIndex));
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
