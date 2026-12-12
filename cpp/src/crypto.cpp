#include "revocoin/crypto.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <mbedtls/md.h>
#include <secp256k1.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace revocoin {
namespace {

constexpr std::array<std::uint32_t, 64> SHA256_K = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

std::uint32_t read_be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}
std::uint32_t read_le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
void write_be32(std::uint8_t* p, std::uint32_t value) {
    p[0] = static_cast<std::uint8_t>(value >> 24); p[1] = static_cast<std::uint8_t>(value >> 16);
    p[2] = static_cast<std::uint8_t>(value >> 8);  p[3] = static_cast<std::uint8_t>(value);
}
void write_le32(std::uint8_t* p, std::uint32_t value) {
    p[0] = static_cast<std::uint8_t>(value);       p[1] = static_cast<std::uint8_t>(value >> 8);
    p[2] = static_cast<std::uint8_t>(value >> 16); p[3] = static_cast<std::uint8_t>(value >> 24);
}

void sha256_transform(std::array<std::uint32_t, 8>& state, const std::uint8_t* block) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) w[i] = read_be32(block + i * 4);
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t temp1 = h + s1 + ch + SHA256_K[i] + w[i];
        const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = s0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

std::array<std::uint8_t, 32> sha256(std::span<const std::uint8_t> data) {
    std::array<std::uint32_t, 8> state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::size_t offset = 0;
    while (data.size() - offset >= 64) {
        sha256_transform(state, data.data() + offset);
        offset += 64;
    }
    std::array<std::uint8_t, 128> tail{};
    const std::size_t remaining = data.size() - offset;
    if (remaining != 0) std::memcpy(tail.data(), data.data() + offset, remaining);
    tail[remaining] = 0x80;
    const std::size_t tail_blocks = remaining < 56 ? 1 : 2;
    const std::uint64_t bit_length = static_cast<std::uint64_t>(data.size()) * 8;
    for (std::size_t i = 0; i < 8; ++i)
        tail[tail_blocks * 64 - 1 - i] = static_cast<std::uint8_t>(bit_length >> (8 * i));
    for (std::size_t i = 0; i < tail_blocks; ++i) sha256_transform(state, tail.data() + i * 64);

    std::array<std::uint8_t, 32> result{};
    for (std::size_t i = 0; i < 8; ++i) write_be32(result.data() + i * 4, state[i]);
    return result;
}

constexpr std::array<std::uint8_t, 80> RIPEMD_R = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    7, 4, 13, 1, 10, 6, 15, 3, 12, 0, 9, 5, 2, 14, 11, 8,
    3, 10, 14, 4, 9, 15, 8, 1, 2, 7, 0, 6, 13, 11, 5, 12,
    1, 9, 11, 10, 0, 8, 12, 4, 13, 3, 7, 15, 14, 5, 6, 2,
    4, 0, 5, 9, 7, 12, 2, 10, 14, 1, 3, 8, 11, 6, 15, 13};
constexpr std::array<std::uint8_t, 80> RIPEMD_R_PRIME = {
    5, 14, 7, 0, 9, 2, 11, 4, 13, 6, 15, 8, 1, 10, 3, 12,
    6, 11, 3, 7, 0, 13, 5, 10, 14, 15, 8, 12, 4, 9, 1, 2,
    15, 5, 1, 3, 7, 14, 6, 9, 11, 8, 12, 2, 10, 0, 4, 13,
    8, 6, 4, 1, 3, 11, 15, 0, 5, 12, 2, 13, 9, 7, 10, 14,
    12, 15, 10, 4, 1, 5, 8, 7, 6, 2, 13, 14, 0, 3, 9, 11};
constexpr std::array<std::uint8_t, 80> RIPEMD_S = {
    11, 14, 15, 12, 5, 8, 7, 9, 11, 13, 14, 15, 6, 7, 9, 8,
    7, 6, 8, 13, 11, 9, 7, 15, 7, 12, 15, 9, 11, 7, 13, 12,
    11, 13, 6, 7, 14, 9, 13, 15, 14, 8, 13, 6, 5, 12, 7, 5,
    11, 12, 14, 15, 14, 15, 9, 8, 9, 14, 5, 6, 8, 6, 5, 12,
    9, 15, 5, 11, 6, 8, 13, 12, 5, 12, 13, 14, 11, 8, 5, 6};
constexpr std::array<std::uint8_t, 80> RIPEMD_S_PRIME = {
    8, 9, 9, 11, 13, 15, 15, 5, 7, 7, 8, 11, 14, 14, 12, 6,
    9, 13, 15, 7, 12, 8, 9, 11, 7, 7, 12, 7, 6, 15, 13, 11,
    9, 7, 15, 11, 8, 6, 6, 14, 12, 13, 5, 14, 13, 13, 7, 5,
    15, 5, 8, 11, 14, 14, 6, 14, 6, 9, 12, 9, 12, 5, 15, 8,
    8, 5, 12, 9, 12, 5, 14, 6, 8, 13, 6, 5, 15, 13, 11, 11};

std::uint32_t ripemd_f(std::size_t round, std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    switch (round / 16) {
    case 0: return x ^ y ^ z;
    case 1: return (x & y) | (~x & z);
    case 2: return (x | ~y) ^ z;
    case 3: return (x & z) | (y & ~z);
    default: return x ^ (y | ~z);
    }
}
constexpr std::array<std::uint32_t, 5> RIPEMD_K = {0x00000000, 0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xa953fd4e};
constexpr std::array<std::uint32_t, 5> RIPEMD_K_PRIME = {0x50a28be6, 0x5c4dd124, 0x6d703ef3, 0x7a6d76e9, 0x00000000};

void ripemd160_transform(std::array<std::uint32_t, 5>& state, const std::uint8_t* block) {
    std::array<std::uint32_t, 16> words{};
    for (std::size_t i = 0; i < 16; ++i) words[i] = read_le32(block + i * 4);
    std::uint32_t al = state[0], bl = state[1], cl = state[2], dl = state[3], el = state[4];
    std::uint32_t ar = al, br = bl, cr = cl, dr = dl, er = el;
    for (std::size_t i = 0; i < 80; ++i) {
        const std::uint32_t left = std::rotl(al + ripemd_f(i, bl, cl, dl) + words[RIPEMD_R[i]] +
                                             RIPEMD_K[i / 16], static_cast<int>(RIPEMD_S[i])) + el;
        al = el; el = dl; dl = std::rotl(cl, 10); cl = bl; bl = left;
        const std::size_t right_round = 79 - i;
        const std::uint32_t right = std::rotl(ar + ripemd_f(right_round, br, cr, dr) +
                                              words[RIPEMD_R_PRIME[i]] + RIPEMD_K_PRIME[i / 16],
                                              static_cast<int>(RIPEMD_S_PRIME[i])) + er;
        ar = er; er = dr; dr = std::rotl(cr, 10); cr = br; br = right;
    }
    const std::uint32_t t = state[1] + cl + dr;
    state[1] = state[2] + dl + er;
    state[2] = state[3] + el + ar;
    state[3] = state[4] + al + br;
    state[4] = state[0] + bl + cr;
    state[0] = t;
}

std::array<std::uint8_t, 20> ripemd160(std::span<const std::uint8_t> data) {
    std::array<std::uint32_t, 5> state = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    std::size_t offset = 0;
    while (data.size() - offset >= 64) {
        ripemd160_transform(state, data.data() + offset);
        offset += 64;
    }
    std::array<std::uint8_t, 128> tail{};
    const std::size_t remaining = data.size() - offset;
    if (remaining != 0) std::memcpy(tail.data(), data.data() + offset, remaining);
    tail[remaining] = 0x80;
    const std::size_t tail_blocks = remaining < 56 ? 1 : 2;
    const std::uint64_t bit_length = static_cast<std::uint64_t>(data.size()) * 8;
    for (std::size_t i = 0; i < 8; ++i)
        tail[tail_blocks * 64 - 8 + i] = static_cast<std::uint8_t>(bit_length >> (8 * i));
    for (std::size_t i = 0; i < tail_blocks; ++i) ripemd160_transform(state, tail.data() + i * 64);

    std::array<std::uint8_t, 20> result{};
    for (std::size_t i = 0; i < 5; ++i) write_le32(result.data() + i * 4, state[i]);
    return result;
}

void checked(NTSTATUS status, const char* message) {
    if (status < 0) throw std::runtime_error(message);
}

secp256k1_context* context() {
    static secp256k1_context* value = [] {
        auto* ctx = secp256k1_context_create(SECP256K1_CONTEXT_SIGN | SECP256K1_CONTEXT_VERIFY);
        if (!ctx) throw std::runtime_error("cannot create secp256k1 context");
        std::array<std::uint8_t, 32> seed{};
        checked(BCryptGenRandom(nullptr, seed.data(), static_cast<ULONG>(seed.size()),
                                BCRYPT_USE_SYSTEM_PREFERRED_RNG),
                "cannot seed secp256k1 context");
        if (!secp256k1_context_randomize(ctx, seed.data())) throw std::runtime_error("cannot randomize secp256k1 context");
        return ctx;
    }();
    return value;
}

constexpr char BASE58_ALPHABET[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";

} // namespace

Hash256 hash256(std::span<const std::uint8_t> data) {
    const auto first = sha256(data);
    return sha256(first);
}

PubKeyHash hash160(std::span<const std::uint8_t> data) {
    const auto first = sha256(data);
    return ripemd160(first);
}

Sha512 hmac_sha512(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data) {
    Sha512 result{};
    const auto* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA512);
    if (info == nullptr ||
        mbedtls_md_hmac(info, key.data(), key.size(), data.data(), data.size(), result.data()) != 0)
        throw std::runtime_error("cannot compute HMAC-SHA512");
    return result;
}

std::array<std::uint8_t, 32> seckey_tweak_add(std::span<const std::uint8_t> secret,
                                             std::span<const std::uint8_t> tweak) {
    if (secret.size() != 32 || tweak.size() != 32)
        throw std::invalid_argument("a secret key and tweak must both be 32 bytes");
    std::array<std::uint8_t, 32> result{};
    std::copy(secret.begin(), secret.end(), result.begin());
    if (!secp256k1_ec_seckey_tweak_add(context(), result.data(), tweak.data()))
        throw std::runtime_error("invalid HD child key");
    return result;
}

void random_bytes(std::span<std::uint8_t> bytes) {
    if (!bytes.empty())
        checked(BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                                BCRYPT_USE_SYSTEM_PREFERRED_RNG),
                "cannot generate random bytes");
}

std::string hex(std::span<const std::uint8_t> bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 0x0f]);
    }
    return result;
}

std::vector<std::uint8_t> from_hex(const std::string& text) {
    if (text.size() % 2 != 0) throw std::invalid_argument("hex text must have an even length");
    std::vector<std::uint8_t> result(text.size() / 2);
    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw std::invalid_argument("invalid hex character");
    };
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = static_cast<std::uint8_t>((nibble(text[i * 2]) << 4) | nibble(text[i * 2 + 1]));
    return result;
}

bool is_zero(const Hash256& hash) {
    return std::all_of(hash.begin(), hash.end(), [](std::uint8_t byte) { return byte == 0; });
}

std::string hash_to_string(const Hash256& hash) {
    Hash256 reversed = hash;
    std::reverse(reversed.begin(), reversed.end());
    return hex(reversed);
}

Hash256 hash_from_string(const std::string& text) {
    if (text.size() != 64) throw std::invalid_argument("a hash must contain 64 hex characters");
    auto bytes = from_hex(text);
    std::reverse(bytes.begin(), bytes.end());
    Hash256 result{};
    std::copy(bytes.begin(), bytes.end(), result.begin());
    return result;
}

std::string base58_encode(std::span<const std::uint8_t> bytes) {
    std::size_t zeroes = 0;
    while (zeroes < bytes.size() && bytes[zeroes] == 0) ++zeroes;
    std::vector<std::uint8_t> digits;
    digits.reserve(bytes.size() * 2);
    for (std::size_t i = zeroes; i < bytes.size(); ++i) {
        std::uint32_t carry = bytes[i];
        for (auto& digit : digits) {
            carry += static_cast<std::uint32_t>(digit) << 8;
            digit = static_cast<std::uint8_t>(carry % 58);
            carry /= 58;
        }
        while (carry != 0) {
            digits.push_back(static_cast<std::uint8_t>(carry % 58));
            carry /= 58;
        }
    }
    std::string result(static_cast<std::size_t>(zeroes), '1');
    for (auto it = digits.rbegin(); it != digits.rend(); ++it) result.push_back(BASE58_ALPHABET[*it]);
    return result;
}

std::vector<std::uint8_t> base58_decode(const std::string& text) {
    std::size_t zeroes = 0;
    while (zeroes < text.size() && text[zeroes] == '1') ++zeroes;
    std::vector<std::uint8_t> bytes;
    bytes.reserve(text.size());
    for (std::size_t i = zeroes; i < text.size(); ++i) {
        const char* found = std::strchr(BASE58_ALPHABET, text[i]);
        if (found == nullptr) throw std::invalid_argument("invalid base58 character");
        std::uint32_t carry = static_cast<std::uint32_t>(found - BASE58_ALPHABET);
        for (auto& byte : bytes) {
            carry += static_cast<std::uint32_t>(byte) * 58;
            byte = static_cast<std::uint8_t>(carry & 0xff);
            carry >>= 8;
        }
        while (carry != 0) {
            bytes.push_back(static_cast<std::uint8_t>(carry & 0xff));
            carry >>= 8;
        }
    }
    std::vector<std::uint8_t> result(zeroes, 0);
    result.insert(result.end(), bytes.rbegin(), bytes.rend());
    return result;
}

std::string encode_address(const PubKeyHash& pubkey_hash) {
    std::vector<std::uint8_t> payload;
    payload.reserve(1 + pubkey_hash.size() + 4);
    payload.push_back(ADDRESS_VERSION);
    payload.insert(payload.end(), pubkey_hash.begin(), pubkey_hash.end());
    const auto checksum = hash256(payload);
    payload.insert(payload.end(), checksum.begin(), checksum.begin() + 4);
    return base58_encode(payload);
}

std::optional<PubKeyHash> decode_address(const std::string& address) {
    try {
        if (address.size() < 26 || address.size() > 64) return std::nullopt;
        const auto decoded = base58_decode(address);
        if (decoded.size() != 1 + 20 + 4 || decoded[0] != ADDRESS_VERSION) return std::nullopt;
        std::vector<std::uint8_t> payload(decoded.begin(), decoded.end() - 4);
        const auto checksum = hash256(payload);
        if (!std::equal(checksum.begin(), checksum.begin() + 4, decoded.end() - 4)) return std::nullopt;
        PubKeyHash result{};
        std::copy(decoded.begin() + 1, decoded.begin() + 21, result.begin());
        return result;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

bool is_valid_address(const std::string& address) {
    return decode_address(address).has_value();
}

KeyPair KeyPair::generate() {
    KeyPair key;
    do {
        random_bytes(key.secret_bytes_);
    } while (!secp256k1_ec_seckey_verify(context(), key.secret_bytes_.data()));
    return from_secret(key.secret_bytes_);
}

KeyPair KeyPair::from_secret(std::span<const std::uint8_t> secret) {
    if (secret.size() != 32) throw std::invalid_argument("a secret key must be 32 bytes");
    KeyPair key;
    std::copy(secret.begin(), secret.end(), key.secret_bytes_.begin());
    if (!secp256k1_ec_seckey_verify(context(), key.secret_bytes_.data()))
        throw std::invalid_argument("invalid secp256k1 secret key");
    secp256k1_pubkey public_key;
    if (!secp256k1_ec_pubkey_create(context(), &public_key, key.secret_bytes_.data()))
        throw std::runtime_error("cannot derive public key");
    std::size_t length = key.compressed_bytes_.size();
    if (!secp256k1_ec_pubkey_serialize(context(), key.compressed_bytes_.data(), &length, &public_key,
                                       SECP256K1_EC_COMPRESSED) ||
        length != key.compressed_bytes_.size())
        throw std::runtime_error("cannot serialize public key");
    return key;
}

std::optional<KeyPair> KeyPair::from_secret_hex(const std::string& text) {
    try {
        const auto bytes = from_hex(text);
        if (bytes.size() != 32) return std::nullopt;
        return from_secret(bytes);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::span<const std::uint8_t> KeyPair::secret() const { return secret_bytes_; }
std::string KeyPair::secret_hex() const { return hex(secret_bytes_); }
std::span<const std::uint8_t> KeyPair::public_key() const { return compressed_bytes_; }
PubKeyHash KeyPair::pubkey_hash() const { return hash160(compressed_bytes_); }
std::string KeyPair::address() const { return encode_address(pubkey_hash()); }

std::vector<std::uint8_t> KeyPair::sign(const Hash256& digest) const {
    secp256k1_ecdsa_signature signature;
    if (!secp256k1_ecdsa_sign(context(), &signature, digest.data(), secret_bytes_.data(), nullptr, nullptr))
        throw std::runtime_error("cannot sign digest");
    std::vector<std::uint8_t> der(72);
    std::size_t length = der.size();
    if (!secp256k1_ecdsa_signature_serialize_der(context(), der.data(), &length, &signature))
        throw std::runtime_error("cannot serialize signature");
    der.resize(length);
    return der;
}

bool KeyPair::verify(std::span<const std::uint8_t> compressed_public_key, const Hash256& digest,
                     std::span<const std::uint8_t> signature) {
    if (compressed_public_key.size() != 33 || signature.empty()) return false;
    secp256k1_pubkey public_key;
    secp256k1_ecdsa_signature parsed_signature;
    return secp256k1_ec_pubkey_parse(context(), &public_key, compressed_public_key.data(), compressed_public_key.size()) &&
           secp256k1_ecdsa_signature_parse_der(context(), &parsed_signature, signature.data(), signature.size()) &&
           secp256k1_ecdsa_verify(context(), &parsed_signature, digest.data(), &public_key);
}

bool KeyPair::valid_public_key(std::span<const std::uint8_t> compressed_public_key) {
    if (compressed_public_key.size() != 33) return false;
    secp256k1_pubkey public_key;
    return secp256k1_ec_pubkey_parse(context(), &public_key, compressed_public_key.data(), compressed_public_key.size()) == 1;
}

} // namespace revocoin
