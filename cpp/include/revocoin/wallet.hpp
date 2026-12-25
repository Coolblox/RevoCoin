#pragma once

#include "revocoin/chain.hpp"

#include <cstdint>
#include <filesystem>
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
