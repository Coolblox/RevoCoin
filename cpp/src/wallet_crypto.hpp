#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace revocoin::wallet_crypto {

// Wallet encryption parameters shared by single-key and HD wallet files.
constexpr std::uint32_t KDF_ITERATIONS = 600'000;
constexpr std::uint32_t MIN_KDF_ITERATIONS = 10'000;
constexpr std::uint32_t MAX_KDF_ITERATIONS = 10'000'000;
constexpr std::size_t SALT_BYTES = 16;
constexpr std::size_t IV_BYTES = 12;
constexpr std::size_t TAG_BYTES = 16;

struct Blob {
    std::array<std::uint8_t, SALT_BYTES> salt{};
    std::array<std::uint8_t, IV_BYTES> iv{};
    std::array<std::uint8_t, TAG_BYTES> tag{};
    std::vector<std::uint8_t> ciphertext;
};

void fill_random(std::span<std::uint8_t> bytes);

// Encrypts arbitrary plaintext with PBKDF2-HMAC-SHA256 and AES-256-GCM.
// A fresh random salt and IV are generated for every call.
Blob encrypt(std::span<const std::uint8_t> plaintext, const std::string& passphrase,
             const std::string& associated_data);

// Authenticated decryption.  Throws a generic error when the passphrase is
// wrong, the ciphertext is tampered with, or the authenticated data changes.
std::vector<std::uint8_t> decrypt(const Blob& blob, const std::string& passphrase,
                                  const std::string& associated_data, std::size_t expected_size,
                                  std::uint32_t iterations);

// Writes through a temporary file, replaces the destination, and restricts the
// result to the owner where the platform supports it.
void write_file(const std::filesystem::path& path, const std::string& contents);

std::string strip_cr(std::string text);
std::vector<std::uint8_t> expect_bytes(const std::string& text, std::size_t size, const char* field);
std::uint32_t parse_iterations(const std::string& text);

} // namespace revocoin::wallet_crypto
