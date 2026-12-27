#pragma once

#include "revocoin/crypto.hpp"

#include <compare>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace revocoin {

// Thrown by Blockchain::mine when its optional cancellation flag is set.  The
// chain is left untouched when this is thrown.
class MiningCancelled final : public std::runtime_error {
public:
    MiningCancelled() : std::runtime_error("mining cancelled") {}
};

// Monetary policy.  One RVC is 100,000,000 atomic units, the same precision
// Bitcoin uses.  The supply is capped at 21,000,000 RVC.
constexpr std::int64_t COIN = 100'000'000;
constexpr std::int64_t MAX_MONEY = 21'000'000LL * COIN;
constexpr std::int64_t INITIAL_SUBSIDY = 50 * COIN;
constexpr std::uint32_t HALVING_INTERVAL = 210'000;
constexpr std::uint32_t COINBASE_MATURITY = 100;

// Proof-of-work parameters.  The whitepaper's chain is retargeted every 2016
// blocks to average one block per ten minutes.  This local chain uses an easy
// proof-of-work limit so it can be mined on a desktop, while keeping the exact
// retarget algorithm and a 4x maximum adjustment.
constexpr std::uint32_t TARGET_SPACING = 600;
constexpr std::uint32_t RETARGET_INTERVAL = 2016;
constexpr std::uint32_t TARGET_TIMESPAN = RETARGET_INTERVAL * TARGET_SPACING;
constexpr std::uint32_t POW_LIMIT_BITS = 0x1f00ffff;
constexpr std::uint64_t MAX_FUTURE_BLOCK_TIME = 2 * 60 * 60;

constexpr std::size_t MAX_BLOCK_BYTES = 1'000'000;
constexpr std::size_t MAX_TX_BYTES = 100'000;
constexpr std::uint32_t MAX_BLOCK_TRANSACTIONS = 10'000;
constexpr std::uint32_t MAX_TX_INPUTS = 1'000;
constexpr std::uint32_t MAX_TX_OUTPUTS = 1'000;
constexpr std::size_t MAX_MEMPOOL_BYTES = 10'000'000;
constexpr std::size_t MAX_MEMPOOL_TRANSACTIONS = 5'000;

// Admission policy for new mempool transactions.  Defaults keep zero-fee
// transactions accepted while there is room, matching earlier releases.
// min_fee_rate is in atoms per serialized byte.
struct MempoolPolicy {
    std::int64_t min_fee_rate = 0;
    std::size_t max_transactions = MAX_MEMPOOL_TRANSACTIONS;
    std::size_t max_bytes = MAX_MEMPOOL_BYTES;
};

struct OutPoint {
    Hash256 txid{};
    std::uint32_t index{};
    auto operator<=>(const OutPoint&) const = default;
};

struct TxIn {
    OutPoint previous_output;
    // Compressed SEC public key for a normal spend.  For a coinbase this field
    // carries an arbitrary message, like Bitcoin's coinbase scriptSig.
    std::vector<std::uint8_t> public_key;
    std::vector<std::uint8_t> signature;
};

struct TxOut {
    std::int64_t amount{};
    PubKeyHash pubkey_hash{};
};

struct SignedTransaction {
    std::uint32_t version{1};
    std::vector<TxIn> inputs;
    std::vector<TxOut> outputs;
    std::uint32_t lock_time{};

    [[nodiscard]] bool is_coinbase() const;
    [[nodiscard]] std::uint32_t coinbase_height() const;
    [[nodiscard]] Hash256 id() const;
    [[nodiscard]] Hash256 signature_hash(std::size_t input_index) const;
    [[nodiscard]] std::size_t serialized_size() const;
};

struct BlockHeader {
    std::uint32_t version{1};
    Hash256 previous_hash{};
    Hash256 merkle_root{};
    std::uint32_t timestamp{};
    std::uint32_t bits{POW_LIMIT_BITS};
    std::uint32_t nonce{};
    [[nodiscard]] Hash256 hash() const;
};

struct Block {
    BlockHeader header;
    std::uint32_t height{};
    std::vector<SignedTransaction> transactions;
    [[nodiscard]] Hash256 hash() const { return header.hash(); }
    [[nodiscard]] std::size_t serialized_size() const;
};

struct Coin {
    std::int64_t amount{};
    PubKeyHash pubkey_hash{};
    std::uint32_t height{};
    bool coinbase{};
};

class Blockchain {
public:
    explicit Blockchain(MempoolPolicy policy = {});

    static Blockchain load(const std::filesystem::path& path, MempoolPolicy policy = {});
    void save(const std::filesystem::path& path) const;

    [[nodiscard]] const Block& tip() const { return chain_.back(); }
    [[nodiscard]] std::uint32_t height() const { return static_cast<std::uint32_t>(chain_.size() - 1); }
    [[nodiscard]] const std::vector<Block>& chain() const { return chain_; }
    [[nodiscard]] const std::map<OutPoint, Coin>& utxos() const { return utxos_; }
    [[nodiscard]] const std::map<Hash256, SignedTransaction>& mempool() const { return mempool_; }
    [[nodiscard]] const MempoolPolicy& mempool_policy() const { return mempool_policy_; }
    // Mempool transactions in dependency order (parents before children).
    [[nodiscard]] std::vector<SignedTransaction> mempool_transactions() const;
    // True for any known block, including a side branch that is not active.
    [[nodiscard]] bool has_block(const Hash256& hash) const { return blocks_.contains(hash); }
    // True when the block is part of the active chain (not a stored side branch).
    [[nodiscard]] bool is_active_block(const Hash256& hash) const;
    // True when the transaction is confirmed in a known block (not just the mempool).
    [[nodiscard]] bool has_confirmed_transaction(const Hash256& txid) const {
        return known_txids_.contains(txid);
    }

    [[nodiscard]] std::int64_t balance(const std::string& address) const;
    // Mature coins owned by the address that are not spent by a mempool
    // transaction, sorted from largest to smallest for coin selection.
    [[nodiscard]] std::int64_t spendable_balance(const std::string& address) const;
    [[nodiscard]] std::vector<std::pair<OutPoint, Coin>> spendable_coins(const std::string& address) const;
    [[nodiscard]] std::vector<std::pair<OutPoint, Coin>> coins_for_address(const std::string& address) const;
    [[nodiscard]] std::int64_t total_unspent() const;

    // Adds a signed transaction to the mempool.  The transaction is validated
    // against the current UTXO set plus all earlier mempool transactions, then
    // checked against the node's mempool policy: minimum fee rate, replacement
    // of conflicting transactions and their descendants, and fee-rate eviction
    // of leaves when a size limit would be exceeded.
    bool submit_transaction(const SignedTransaction& transaction, std::string* error = nullptr);

    // Mines one block, including the highest-fee valid mempool transactions.
    // When `cancel` becomes true the proof-of-work search stops and throws
    // MiningCancelled without modifying the chain.  `progress`, when set, is
    // called periodically with the number of header hashes tried for the block.
    Block mine(const std::string& miner_address, const std::atomic<bool>* cancel = nullptr,
               const std::function<void(std::uint64_t)>& progress = {});

    // Validates and appends a block produced elsewhere (used by the network
    // layer and by tests).  A block that extends a known side branch is kept as
    // a candidate; when it has more cumulative proof-of-work than the active
    // tip, the active chain is replayed and reorganized.
    bool accept_block(const Block& block, std::string* error = nullptr);

    // Replays every block from genesis and checks all consensus rules.
    bool validate_chain(std::string* error = nullptr) const;

    [[nodiscard]] std::uint32_t next_bits() const;
    [[nodiscard]] std::uint32_t median_time_past() const;
    // Cumulative work of the active chain.  Four little-endian 64-bit limbs,
    // the same fixed-width arithmetic Bitcoin uses for fork choice.
    [[nodiscard]] std::array<std::uint64_t, 4> chain_work() const;

    static std::int64_t subsidy(std::uint32_t height);
    static Hash256 merkle_root(const std::vector<SignedTransaction>& transactions);
    static const Block& genesis_block();
    static Hash256 genesis_hash();

private:
    std::vector<Block> chain_;
    std::map<OutPoint, Coin> utxos_;
    std::map<Hash256, SignedTransaction> mempool_;
    std::vector<Hash256> mempool_order_;
    std::set<Hash256> known_txids_;
    MempoolPolicy mempool_policy_;
    // Every block we have seen, including branches that are not active.  Side
    // branches are kept in memory; the on-disk format stores the active chain.
    std::map<Hash256, Block> blocks_;
    std::map<Hash256, std::array<std::uint64_t, 4>> cumulative_work_;

    void connect_block(const Block& block);
    void activate_tip(const Block& candidate_tip);
    bool admit_transaction(const SignedTransaction& transaction, bool enforce_policy,
                           std::string* error = nullptr);
    [[nodiscard]] std::uint32_t median_time_past_for(const Block& block) const;
    [[nodiscard]] std::uint32_t expected_bits_for(const Block& block) const;
    void prune_mempool();
    static void apply_transaction_to(std::map<OutPoint, Coin>& view, const SignedTransaction& transaction,
                                     std::uint32_t height);
    void validate_transaction(const SignedTransaction& transaction, std::uint32_t height,
                              const std::map<OutPoint, Coin>& view, bool check_signatures,
                              std::int64_t* fee) const;
    void validate_coinbase(const SignedTransaction& transaction, std::uint32_t height,
                           std::int64_t max_reward) const;
    static void check_transaction_shape(const SignedTransaction& transaction);
};

} // namespace revocoin
