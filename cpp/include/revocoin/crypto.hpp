#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace revocoin {

using Hash256 = std::array<std::uint8_t, 32>;
using Sha512 = std::array<std::uint8_t, 64>;
using PubKeyHash = std::array<std::uint8_t, 20>;

// Base58Check version byte for RevoCoin addresses.  This chain is separate
// from Bitcoin; the version byte only makes RevoCoin addresses distinguishable.
constexpr std::uint8_t ADDRESS_VERSION = 0x52;

// Bitcoin-style double SHA-256.
Hash256 hash256(std::span<const std::uint8_t> data);
// RIPEMD-160(SHA-256(data)), the hash used inside a Bitcoin-style address.
PubKeyHash hash160(std::span<const std::uint8_t> data);

// HMAC-SHA512, used by the BIP32-style HD derivation scheme.
Sha512 hmac_sha512(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data);

// Adds a 32-byte tweak to a secp256k1 secret key modulo the curve order.
// Throws when either input is invalid or the result is zero.
std::array<std::uint8_t, 32> seckey_tweak_add(std::span<const std::uint8_t> secret,
                                             std::span<const std::uint8_t> tweak);

// Fills the buffer with bytes from the operating system CSPRNG.
void random_bytes(std::span<std::uint8_t> bytes);

std::string hex(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> from_hex(const std::string& text);
bool is_zero(const Hash256& hash);

// Block and transaction hashes are displayed in Bitcoin's reversed byte order.
std::string hash_to_string(const Hash256& hash);
Hash256 hash_from_string(const std::string& text);

std::string base58_encode(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> base58_decode(const std::string& text);

std::string encode_address(const PubKeyHash& pubkey_hash);
std::optional<PubKeyHash> decode_address(const std::string& address);
bool is_valid_address(const std::string& address);

class KeyPair {
public:
    static KeyPair generate();
    static KeyPair from_secret(std::span<const std::uint8_t> secret);
    static std::optional<KeyPair> from_secret_hex(const std::string& text);

    [[nodiscard]] std::span<const std::uint8_t> secret() const;
    [[nodiscard]] std::string secret_hex() const;
    [[nodiscard]] std::span<const std::uint8_t> public_key() const;
    [[nodiscard]] PubKeyHash pubkey_hash() const;
    [[nodiscard]] std::string address() const;

    // Deterministic low-S ECDSA over the supplied 32-byte digest.
    [[nodiscard]] std::vector<std::uint8_t> sign(const Hash256& digest) const;

    [[nodiscard]] static bool verify(std::span<const std::uint8_t> compressed_public_key,
                                     const Hash256& digest,
                                     std::span<const std::uint8_t> signature);
    [[nodiscard]] static bool valid_public_key(std::span<const std::uint8_t> compressed_public_key);

private:
    std::array<std::uint8_t, 32> secret_bytes_{};
    std::array<std::uint8_t, 33> compressed_bytes_{};
};

} // namespace revocoin
