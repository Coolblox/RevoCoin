#pragma once

#include "revocoin/chain.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace revocoin {

struct Payment {
    std::string address;
    std::int64_t amount{};
};

class Wallet {
public:
    static Wallet create();
    // Reads a v1 plaintext wallet or a v2 passphrase-encrypted wallet.  The
    // passphrase is ignored for v1 files but required for v2 files.
    static Wallet load(const std::filesystem::path& path, const std::string& passphrase = {});
    // Writes v1 plaintext when the passphrase is empty, otherwise v2 encrypted.
    void save(const std::filesystem::path& path, const std::string& passphrase = {}) const;
    static bool is_encrypted(const std::filesystem::path& path);

    [[nodiscard]] const KeyPair& key() const { return key_; }
    [[nodiscard]] std::string address() const { return key_.address(); }

private:
    explicit Wallet(KeyPair key) : key_(std::move(key)) {}
    KeyPair key_;
};

// Conservative wire-size budgets used for coin selection.  A signed input
// carries a compressed public key (33 bytes) and a low-S DER signature (at
// most 71 bytes; 72 leaves a byte of headroom), so selection can guarantee a
// transaction fits MAX_TX_BYTES before any signatures are created.
constexpr std::size_t TX_BASE_BYTES = 16;
constexpr std::size_t TX_OUTPUT_BYTES = 28;
constexpr std::size_t MAX_SIGNED_INPUT_BYTES = 32 + 4 + 4 + 33 + 4 + 72;

// Maximum inputs that fit in one transaction with the given output count.
[[nodiscard]] std::size_t max_transaction_inputs(std::size_t output_count);

// Largest total input value (payment plus fee) that can move in a single
// transaction with `payment_outputs` recipient outputs and optional change.
[[nodiscard]] std::int64_t max_single_transaction_value(const Blockchain& chain, const std::string& address,
                                                        std::size_t payment_outputs = 1);

// One address whose confirmed coins are inspected.  HD receive-chain targets
// also carry their receive index and derivation path.
struct WalletCoinTarget {
    std::string address;
    std::optional<std::uint32_t> index;
    std::string path;
};

enum class WalletCoinState { Spendable, PendingSpent, Immature };

[[nodiscard]] const char* wallet_coin_state_name(WalletCoinState state);

struct WalletCoin {
    OutPoint outpoint;
    std::string address;
    std::int64_t amount{};
    std::uint32_t height{};
    std::uint32_t confirmations{};
    bool coinbase{};
    WalletCoinState state{WalletCoinState::Spendable};
    // First block height that can include a spend; set only for immature
    // coinbase rewards.
    std::optional<std::uint32_t> matures_at;
    // Receive-chain index and path; set only for HD wallets.
    std::optional<std::uint32_t> address_index;
    std::string path;
};

struct WalletCoinSummary {
    std::int64_t balance{};
    std::int64_t spendable{};
    std::int64_t pending_spent{};
    std::int64_t immature{};
    std::size_t coin_count{};
};

struct WalletCoinListing {
    std::uint32_t height{};
    WalletCoinSummary summary;
    std::vector<WalletCoin> coins;
};

// Confirmed UTXOs owned by the given target addresses, classified with the
// same rules as spendable_coins: a coin spent by a mempool transaction is
// PendingSpent, an immature coinbase reward is Immature, and everything else
// is Spendable.  Pending mempool outputs are not confirmed UTXOs and are not
// included.  Coins are sorted spendable first, then pending-spent, then
// immature, with the largest and newest coins first within each state.
[[nodiscard]] WalletCoinListing inspect_wallet_coins(const Blockchain& chain,
                                                     const std::vector<WalletCoinTarget>& targets);

// Metadata and coins for one `wallet coins` report: "single-key" (one address)
// or "hd" (receive window starting at next_index, `addresses` scanned).
struct WalletAccount {
    std::string type;
    std::string address;
    std::uint32_t next_index{};
    std::size_t addresses{};
    WalletCoinListing listing;
};

// JSON report and human-readable text for `wallet coins`.
[[nodiscard]] std::string wallet_account_json(const WalletAccount& account);
[[nodiscard]] std::string format_wallet_account(const WalletAccount& account, const std::string& source);

// Builds and signs a transaction using spendable coins owned by the wallet.
// Spent-by-mempool coins and immature coinbase rewards are excluded.  Fails
// with a clear error instead of building a transaction over MAX_TX_BYTES.
SignedTransaction create_transaction(const Blockchain& chain, const KeyPair& wallet,
                                      const std::vector<Payment>& payments, std::int64_t fee);

// Parses and formats RVC amounts with the 8-decimal atomic unit precision.
// parse_amount requires a positive value; parse_fee also accepts zero or blank.
std::int64_t parse_amount(const std::string& text);
std::int64_t parse_fee(const std::string& text);
std::string format_amount(std::int64_t amount);

} // namespace revocoin
