#pragma once

#include "revocoin/wallet.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace revocoin {

// RevoCoin's HD scheme is BIP32-style but domain-separated: it uses its own
// master seed string and coin type (0x52) instead of Bitcoin's.  Keys derived
// here are not spendable on Bitcoin and are not meant to be.
constexpr std::uint32_t HD_COIN_TYPE = 0x52;
constexpr std::uint32_t HD_HARDENED = 0x8000'0000;
constexpr const char* DEFAULT_HD_PATH = "m/44'/82'/0'/0/0";
constexpr const char* HD_RECEIVE_PATH_PREFIX = "m/44'/82'/0'/0";

class HdWallet {
public:
    static HdWallet generate();
    // Restores a wallet from a 32-byte seed in hex.  The seed is the recovery
    // secret: anyone who knows it can spend every derived address.
    static HdWallet from_seed_hex(const std::string& text);

    // Reads a plaintext or passphrase-encrypted HD wallet file.
    static HdWallet load(const std::filesystem::path& path, const std::string& passphrase = {});
    static bool is_hd(const std::filesystem::path& path);
    static bool is_encrypted(const std::filesystem::path& path);

    // Writes a plaintext file when the passphrase is empty, otherwise encrypts
    // the seed with PBKDF2-HMAC-SHA256 and AES-256-GCM.
    void save(const std::filesystem::path& path, const std::string& passphrase = {}) const;

    // Derives m/44'/82'/0'/0/index, the receive chain.
    [[nodiscard]] KeyPair derive(std::uint32_t receive_index) const;
    [[nodiscard]] KeyPair derive_path(const std::string& path) const;
    [[nodiscard]] std::string address(std::uint32_t receive_index) const;
    [[nodiscard]] std::string default_address() const { return address(0); }
    [[nodiscard]] std::string seed_hex() const;

    [[nodiscard]] std::uint32_t next_index() const { return next_index_; }
    void set_next_index(std::uint32_t index);

    // Scans the receive chain plus a 20-address lookahead, matching the
    // JavaScript implementation's gap limit.
    [[nodiscard]] std::int64_t balance(const Blockchain& chain) const;
    [[nodiscard]] std::int64_t spendable_balance(const Blockchain& chain) const;

private:
    struct Node {
        std::array<std::uint8_t, 32> secret{};
        std::array<std::uint8_t, 32> chain_code{};
    };

    explicit HdWallet(std::array<std::uint8_t, 32> seed);
    [[nodiscard]] static Node child_node(const Node& parent, std::uint32_t index);
    [[nodiscard]] Node derive_node(std::uint32_t index) const;

    std::array<std::uint8_t, 32> seed_{};
    Node master_;
    std::uint32_t next_index_{};
};

struct HdWalletCoinListing {
    std::uint32_t next_index{};
    std::size_t addresses{};
    WalletCoinListing listing;
};

// Confirmed coins across the receive chain plus the 20-address lookahead
// (indices 0..next_index+19), matching hdWalletCoins in src/hd.js.  Every coin
// carries its receive index and derivation path.
[[nodiscard]] HdWalletCoinListing hd_wallet_coins(const Blockchain& chain, const HdWallet& wallet);

// Largest total input value (payment plus fee) that can move in a single HD
// transaction with `payment_outputs` recipient outputs and optional change.
[[nodiscard]] std::int64_t max_single_transaction_value(const Blockchain& chain, const HdWallet& wallet,
                                                        std::size_t payment_outputs = 1);

// Builds and signs a payment from any address in the receive chain.  Change is
// sent to the address at *next_index, which then advances by one so the next
// payment uses a fresh change address.  Mirrors createHdPayment in src/hd.js.
SignedTransaction create_hd_transaction(const Blockchain& chain, const HdWallet& wallet,
                                        const std::vector<Payment>& payments, std::int64_t fee,
                                        std::uint32_t* next_index);

} // namespace revocoin
