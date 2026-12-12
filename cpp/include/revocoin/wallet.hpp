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

// Builds and signs a transaction using spendable coins owned by the wallet.
// Coinbase rewards need COINBASE_MATURITY confirmations before they can move.
SignedTransaction create_transaction(const Blockchain& chain, const KeyPair& wallet,
                                      const std::vector<Payment>& payments, std::int64_t fee);

// Parses and formats RVC amounts with the 8-decimal atomic unit precision.
std::int64_t parse_amount(const std::string& text);
std::string format_amount(std::int64_t amount);

} // namespace revocoin
