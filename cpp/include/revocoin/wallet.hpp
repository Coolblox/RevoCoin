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
    static Wallet load(const std::filesystem::path& path);
    void save(const std::filesystem::path& path) const;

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
