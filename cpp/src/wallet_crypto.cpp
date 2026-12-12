#include "wallet_crypto.hpp"

#include "revocoin/crypto.hpp"

#include <mbedtls/gcm.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace revocoin::wallet_crypto {
namespace {

void derive_key(const std::string& passphrase, std::span<const std::uint8_t> salt,
                std::uint32_t iterations, std::array<std::uint8_t, 32>& key) {
    if (mbedtls_pkcs5_pbkdf2_hmac_ext(
            MBEDTLS_MD_SHA256,
            reinterpret_cast<const unsigned char*>(passphrase.data()), passphrase.size(),
            salt.data(), salt.size(), iterations, static_cast<std::uint32_t>(key.size()),
            key.data()) != 0)
        throw std::runtime_error("could not derive the wallet key");
}

} // namespace

void fill_random(std::span<std::uint8_t> bytes) {
    random_bytes(bytes);
}

Blob encrypt(std::span<const std::uint8_t> plaintext, const std::string& passphrase,
             const std::string& associated_data) {
    Blob blob;
    blob.ciphertext.resize(plaintext.size());
    fill_random(blob.salt);
    fill_random(blob.iv);

    std::array<std::uint8_t, 32> key{};
    derive_key(passphrase, blob.salt, KDF_ITERATIONS, key);

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int result = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key.data(), 256);
    if (result == 0) {
        result = mbedtls_gcm_crypt_and_tag(
            &gcm, MBEDTLS_GCM_ENCRYPT, plaintext.size(), blob.iv.data(), blob.iv.size(),
            reinterpret_cast<const unsigned char*>(associated_data.data()), associated_data.size(),
            plaintext.data(), blob.ciphertext.data(), blob.tag.size(), blob.tag.data());
    }
    mbedtls_gcm_free(&gcm);
    mbedtls_platform_zeroize(key.data(), key.size());
    if (result != 0) throw std::runtime_error("could not encrypt the wallet");
    return blob;
}

std::vector<std::uint8_t> decrypt(const Blob& blob, const std::string& passphrase,
                                  const std::string& associated_data, std::size_t expected_size,
                                  std::uint32_t iterations) {
    if (blob.ciphertext.size() != expected_size)
        throw std::runtime_error("wallet ciphertext has the wrong length");
    std::vector<std::uint8_t> plaintext(expected_size);

    std::array<std::uint8_t, 32> key{};
    derive_key(passphrase, blob.salt, iterations, key);

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int result = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key.data(), 256);
    if (result == 0) {
        result = mbedtls_gcm_auth_decrypt(
            &gcm, plaintext.size(), blob.iv.data(), blob.iv.size(),
            reinterpret_cast<const unsigned char*>(associated_data.data()), associated_data.size(),
            blob.tag.data(), blob.tag.size(), blob.ciphertext.data(), plaintext.data());
    }
    mbedtls_gcm_free(&gcm);
    mbedtls_platform_zeroize(key.data(), key.size());
    if (result != 0) {
        mbedtls_platform_zeroize(plaintext.data(), plaintext.size());
        throw std::runtime_error("wallet passphrase is incorrect or the wallet file is corrupted");
    }
    return plaintext;
}

void write_file(const std::filesystem::path& path, const std::string& contents) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::trunc | std::ios::binary);
        if (!stream) throw std::runtime_error("cannot write wallet: " + path.string());
        stream << contents;
        stream.flush();
        if (!stream) throw std::runtime_error("cannot write wallet: " + path.string());
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("cannot replace wallet: " + path.string());
    }
    std::error_code ignored;
    std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ignored);
}

std::string strip_cr(std::string text) {
    if (!text.empty() && text.back() == '\r') text.pop_back();
    return text;
}

std::vector<std::uint8_t> expect_bytes(const std::string& text, std::size_t size, const char* field) {
    auto bytes = from_hex(text);
    if (bytes.size() != size)
        throw std::runtime_error(std::string("wallet field has the wrong length: ") + field);
    return bytes;
}

std::uint32_t parse_iterations(const std::string& text) {
    std::size_t consumed = 0;
    unsigned long value = 0;
    try {
        value = std::stoul(text, &consumed);
    } catch (const std::exception&) {
        throw std::runtime_error("wallet iteration count is invalid");
    }
    if (consumed != text.size() || value < MIN_KDF_ITERATIONS || value > MAX_KDF_ITERATIONS)
        throw std::runtime_error("wallet iteration count is out of range");
    return static_cast<std::uint32_t>(value);
}

} // namespace revocoin::wallet_crypto
