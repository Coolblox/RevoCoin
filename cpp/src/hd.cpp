#include "revocoin/hd.hpp"

#include "wallet_crypto.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace revocoin {
namespace {

constexpr std::string_view HD_HEADER = "RevoCoin HD wallet v1";
constexpr std::string_view HD_KDF = "pbkdf2-hmac-sha256";
constexpr std::string_view HD_SEED_DOMAIN = "RevoCoin seed";
constexpr std::size_t HD_SEED_BYTES = 32;
constexpr std::uint32_t HD_GAP_LIMIT = 20;

std::int64_t checked_add(std::int64_t left, std::int64_t right) {
    if (right > 0 && left > MAX_MONEY - right) throw std::runtime_error("amount overflows");
    return left + right;
}

std::string hd_aad(const std::string& address) { return "RevoCoin HD wallet v1|" + address; }

std::vector<std::uint32_t> parse_path(const std::string& path) {
    if (path.size() < 2 || path.front() != 'm' || path[1] != '/')
        throw std::invalid_argument("invalid derivation path: " + path);
    std::vector<std::uint32_t> indexes;
    std::size_t position = 2;
    while (position <= path.size()) {
        const auto separator = path.find('/', position);
        auto segment = path.substr(position, separator == std::string::npos ? std::string::npos : separator - position);
        if (segment.empty()) throw std::invalid_argument("invalid derivation path: " + path);
        bool hardened = false;
        if (segment.back() == '\'' || segment.back() == 'h' || segment.back() == 'H') {
            hardened = true;
            segment.pop_back();
        }
        if (segment.empty()) throw std::invalid_argument("invalid derivation path: " + path);
        std::size_t consumed = 0;
        unsigned long value = 0;
        try {
            value = std::stoul(segment, &consumed);
        } catch (const std::exception&) {
            throw std::invalid_argument("invalid path segment: " + segment);
        }
        if (consumed != segment.size() || value >= HD_HARDENED)
            throw std::invalid_argument("invalid path segment: " + segment);
        indexes.push_back(static_cast<std::uint32_t>(value) | (hardened ? HD_HARDENED : 0));
        if (separator == std::string::npos) break;
        position = separator + 1;
    }
    return indexes;
}

std::uint32_t parse_next_index(const std::string& text) {
    std::size_t consumed = 0;
    unsigned long value = 0;
    try {
        value = std::stoul(text, &consumed);
    } catch (const std::exception&) {
        throw std::runtime_error("wallet receive index is invalid");
    }
    if (consumed != text.size() || value >= HD_HARDENED)
        throw std::runtime_error("wallet receive index is out of range");
    return static_cast<std::uint32_t>(value);
}

} // namespace

HdWallet::HdWallet(std::array<std::uint8_t, 32> seed) : seed_(seed) {
    const auto digest = hmac_sha512(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(HD_SEED_DOMAIN.data()),
                                      HD_SEED_DOMAIN.size()),
        seed_);
    std::copy(digest.begin(), digest.begin() + 32, master_.secret.begin());
    std::copy(digest.begin() + 32, digest.end(), master_.chain_code.begin());
    // Reject the astronomically unlikely invalid master key at construction.
    (void)KeyPair::from_secret(master_.secret);
}

HdWallet HdWallet::generate() {
    std::array<std::uint8_t, HD_SEED_BYTES> seed{};
    random_bytes(seed);
    return HdWallet(seed);
}

HdWallet HdWallet::from_seed_hex(const std::string& text) {
    const auto bytes = from_hex(text);
    if (bytes.size() != HD_SEED_BYTES) throw std::invalid_argument("an HD seed must be 32 bytes");
    std::array<std::uint8_t, HD_SEED_BYTES> seed{};
    std::copy(bytes.begin(), bytes.end(), seed.begin());
    return HdWallet(seed);
}

HdWallet::Node HdWallet::child_node(const Node& parent, std::uint32_t index) {
    std::array<std::uint8_t, 37> data{};
    if ((index & HD_HARDENED) != 0) {
        std::copy(parent.secret.begin(), parent.secret.end(), data.begin() + 1);
    } else {
        const auto parent_key = KeyPair::from_secret(parent.secret);
        const auto public_key = parent_key.public_key();
        std::copy(public_key.begin(), public_key.end(), data.begin());
    }
    data[33] = static_cast<std::uint8_t>(index >> 24);
    data[34] = static_cast<std::uint8_t>(index >> 16);
    data[35] = static_cast<std::uint8_t>(index >> 8);
    data[36] = static_cast<std::uint8_t>(index);

    const auto digest = hmac_sha512(parent.chain_code, data);
    Node child;
    child.secret = seckey_tweak_add(parent.secret, std::span<const std::uint8_t>(digest.data(), 32));
    std::copy(digest.begin() + 32, digest.end(), child.chain_code.begin());
    return child;
}

HdWallet::Node HdWallet::derive_node(std::uint32_t index) const {
    if (index >= HD_HARDENED) throw std::invalid_argument("receive index is out of range");
    Node node = master_;
    for (const std::uint32_t step : {44u | HD_HARDENED, HD_COIN_TYPE | HD_HARDENED,
                                     HD_HARDENED, 0u, index})
        node = child_node(node, step);
    return node;
}

KeyPair HdWallet::derive(std::uint32_t receive_index) const {
    return KeyPair::from_secret(derive_node(receive_index).secret);
}

KeyPair HdWallet::derive_path(const std::string& path) const {
    Node node = master_;
    for (const auto index : parse_path(path)) node = child_node(node, index);
    return KeyPair::from_secret(node.secret);
}

std::string HdWallet::address(std::uint32_t receive_index) const { return derive(receive_index).address(); }

std::string HdWallet::seed_hex() const { return hex(seed_); }

void HdWallet::set_next_index(std::uint32_t index) {
    if (index >= HD_HARDENED - HD_GAP_LIMIT) throw std::invalid_argument("receive index is out of range");
    next_index_ = index;
}

bool HdWallet::is_hd(const std::filesystem::path& path) {
    std::ifstream stream(path);
    std::string header;
    return static_cast<bool>(std::getline(stream, header)) &&
           wallet_crypto::strip_cr(std::move(header)) == HD_HEADER;
}

bool HdWallet::is_encrypted(const std::filesystem::path& path) {
    std::ifstream stream(path);
    std::string line;
    bool header_seen = false;
    while (std::getline(stream, line)) {
        line = wallet_crypto::strip_cr(std::move(line));
        if (!header_seen) {
            if (line != HD_HEADER) return false;
            header_seen = true;
        } else if (line.starts_with("cipher=")) {
            return true;
        }
    }
    return false;
}

HdWallet HdWallet::load(const std::filesystem::path& path, const std::string& passphrase) {
    std::ifstream stream(path);
    if (!stream) throw std::runtime_error("cannot open wallet: " + path.string());
    std::string header;
    if (!std::getline(stream, header)) throw std::runtime_error("wallet file is empty");
    if (wallet_crypto::strip_cr(std::move(header)) != HD_HEADER)
        throw std::runtime_error("wallet is not an HD wallet");

    std::map<std::string, std::string> fields;
    std::string line;
    while (std::getline(stream, line)) {
        line = wallet_crypto::strip_cr(std::move(line));
        if (line.empty()) continue;
        const auto separator = line.find('=');
        if (separator == std::string::npos) continue;
        fields[line.substr(0, separator)] = line.substr(separator + 1);
    }

    std::array<std::uint8_t, HD_SEED_BYTES> seed{};
    const std::string address = fields["address"];
    if (!fields["seed"].empty()) {
        const auto bytes = wallet_crypto::expect_bytes(fields["seed"], HD_SEED_BYTES, "seed");
        std::copy(bytes.begin(), bytes.end(), seed.begin());
    } else {
        if (fields["cipher"] != "aes-256-gcm" || fields["kdf"] != HD_KDF)
            throw std::runtime_error("unsupported wallet encryption");
        if (address.empty()) throw std::runtime_error("wallet has no address");
        if (passphrase.empty())
            throw std::runtime_error("wallet is encrypted; supply --passphrase or REVOCOIN_PASSPHRASE");

        const auto iterations = wallet_crypto::parse_iterations(fields["iterations"]);
        wallet_crypto::Blob blob;
        blob.ciphertext = wallet_crypto::expect_bytes(fields["ciphertext"], HD_SEED_BYTES, "ciphertext");
        const auto salt = wallet_crypto::expect_bytes(fields["salt"], wallet_crypto::SALT_BYTES, "salt");
        const auto iv = wallet_crypto::expect_bytes(fields["iv"], wallet_crypto::IV_BYTES, "iv");
        const auto tag = wallet_crypto::expect_bytes(fields["tag"], wallet_crypto::TAG_BYTES, "tag");
        std::copy(salt.begin(), salt.end(), blob.salt.begin());
        std::copy(iv.begin(), iv.end(), blob.iv.begin());
        std::copy(tag.begin(), tag.end(), blob.tag.begin());

        auto plaintext = wallet_crypto::decrypt(blob, passphrase, hd_aad(address), HD_SEED_BYTES, iterations);
        std::copy(plaintext.begin(), plaintext.end(), seed.begin());
    }

    HdWallet wallet(seed);
    if (!address.empty() && wallet.default_address() != address)
        throw std::runtime_error("wallet address does not match its seed");
    if (!fields["nextindex"].empty()) wallet.set_next_index(parse_next_index(fields["nextindex"]));
    return wallet;
}

void HdWallet::save(const std::filesystem::path& path, const std::string& passphrase) const {
    std::ostringstream stream;
    stream << HD_HEADER << "\n";
    stream << "type=hd\n";
    if (passphrase.empty()) {
        stream << "seed=" << seed_hex() << "\n";
    } else {
        const auto blob = wallet_crypto::encrypt(seed_, passphrase, hd_aad(default_address()));
        stream << "cipher=aes-256-gcm\n";
        stream << "kdf=" << HD_KDF << "\n";
        stream << "iterations=" << wallet_crypto::KDF_ITERATIONS << "\n";
        stream << "salt=" << hex(blob.salt) << "\n";
        stream << "iv=" << hex(blob.iv) << "\n";
        stream << "tag=" << hex(blob.tag) << "\n";
        stream << "ciphertext=" << hex(blob.ciphertext) << "\n";
    }
    stream << "address=" << default_address() << "\n";
    stream << "nextindex=" << next_index_ << "\n";
    wallet_crypto::write_file(path, stream.str());
}

std::int64_t HdWallet::balance(const Blockchain& chain) const {
    std::int64_t total = 0;
    for (std::uint32_t index = 0; index < next_index_ + HD_GAP_LIMIT; ++index)
        total = checked_add(total, chain.balance(address(index)));
    return total;
}

std::int64_t HdWallet::spendable_balance(const Blockchain& chain) const {
    std::int64_t total = 0;
    for (std::uint32_t index = 0; index < next_index_ + HD_GAP_LIMIT; ++index)
        total = checked_add(total, chain.spendable_balance(address(index)));
    return total;
}

HdWalletCoinListing hd_wallet_coins(const Blockchain& chain, const HdWallet& wallet) {
    HdWalletCoinListing result;
    result.next_index = wallet.next_index();
    if (result.next_index > HD_HARDENED - HD_GAP_LIMIT)
        throw std::runtime_error("wallet receive index is exhausted");
    result.addresses = static_cast<std::size_t>(result.next_index) + HD_GAP_LIMIT;
    std::vector<WalletCoinTarget> targets;
    targets.reserve(result.addresses);
    for (std::uint32_t index = 0; index < result.next_index + HD_GAP_LIMIT; ++index) {
        WalletCoinTarget target;
        target.address = wallet.address(index);
        target.index = index;
        target.path = std::string(HD_RECEIVE_PATH_PREFIX) + "/" + std::to_string(index);
        targets.push_back(std::move(target));
    }
    result.listing = inspect_wallet_coins(chain, targets);
    return result;
}

std::int64_t max_single_transaction_value(const Blockchain& chain, const HdWallet& wallet,
                                          std::size_t payment_outputs) {
    if (payment_outputs == 0) throw std::invalid_argument("at least one payment output is required");
    const auto max_inputs = max_transaction_inputs(payment_outputs + 1);
    if (max_inputs == 0) return 0;
    const auto next = wallet.next_index();
    if (next > HD_HARDENED - HD_GAP_LIMIT) return 0;
    std::vector<std::int64_t> amounts;
    for (std::uint32_t index = 0; index < next + HD_GAP_LIMIT; ++index) {
        for (const auto& [outpoint, coin] : chain.spendable_coins(wallet.address(index))) {
            (void)outpoint;
            amounts.push_back(coin.amount);
        }
    }
    std::sort(amounts.begin(), amounts.end(), [](std::int64_t left, std::int64_t right) {
        return left > right;
    });
    std::int64_t total = 0;
    for (std::size_t i = 0; i < amounts.size() && i < max_inputs; ++i)
        total = checked_add(total, amounts[i]);
    return total;
}

SignedTransaction create_hd_transaction(const Blockchain& chain, const HdWallet& wallet,
                                        const std::vector<Payment>& payments, std::int64_t fee,
                                        std::uint32_t* next_index) {
    if (payments.empty()) throw std::invalid_argument("at least one payment is required");
    if (fee < 0 || fee > MAX_MONEY) throw std::invalid_argument("fee is out of range");
    const std::uint32_t next = next_index == nullptr ? 0 : *next_index;
    if (next > HD_HARDENED - HD_GAP_LIMIT) throw std::runtime_error("wallet receive index is exhausted");

    std::int64_t target = fee;
    std::vector<std::pair<std::string, PubKeyHash>> destinations;
    destinations.reserve(payments.size());
    for (const auto& payment : payments) {
        if (payment.amount <= 0 || payment.amount > MAX_MONEY)
            throw std::invalid_argument("payment amount is out of range");
        const auto decoded = decode_address(payment.address);
        if (!decoded.has_value()) throw std::invalid_argument("invalid destination address: " + payment.address);
        destinations.push_back({payment.address, *decoded});
        target = checked_add(target, payment.amount);
    }
    if (payments.size() >= MAX_TX_OUTPUTS) throw std::invalid_argument("too many transaction outputs");

    const auto max_inputs = max_transaction_inputs(payments.size() + 1);
    if (max_inputs == 0) throw std::runtime_error("transaction is too large: output limit leaves no room for inputs");

    struct KeyEntry {
        KeyPair key;
        std::string address;
    };
    std::vector<KeyEntry> keys;
    keys.reserve(next + HD_GAP_LIMIT);
    for (std::uint32_t index = 0; index < next + HD_GAP_LIMIT; ++index) {
        auto key = wallet.derive(index);
        auto address = key.address();
        keys.push_back({std::move(key), std::move(address)});
    }

    struct Candidate {
        OutPoint outpoint;
        Coin coin;
        std::size_t key_index{};
    };
    std::vector<Candidate> candidates;
    std::int64_t total_spendable = 0;
    for (std::size_t key_index = 0; key_index < keys.size(); ++key_index) {
        for (const auto& [outpoint, coin] : chain.spendable_coins(keys[key_index].address)) {
            total_spendable = checked_add(total_spendable, coin.amount);
            candidates.push_back({outpoint, coin, key_index});
        }
    }
    if (target > total_spendable)
        throw std::runtime_error("not enough spendable balance: " + format_amount(total_spendable) +
                                 " RVC is spendable (coinbase rewards mature after 100 blocks and pending "
                                 "payments lock their inputs)");
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
        return left.coin.amount > right.coin.amount;
    });

    std::vector<Candidate> selected;
    std::int64_t available = 0;
    std::int64_t max_total = 0;
    for (const auto& candidate : candidates) {
        if (selected.size() >= max_inputs) break;
        max_total = checked_add(max_total, candidate.coin.amount);
        if (available < target) {
            selected.push_back(candidate);
            available = checked_add(available, candidate.coin.amount);
        }
    }
    if (available < target)
        throw std::runtime_error("transaction is too large: this payment needs more coins than fit in one "
                                 "transaction (maximum " + format_amount(max_total) +
                                 " RVC including fee; send a smaller amount)");

    SignedTransaction transaction;
    transaction.version = 1;
    transaction.lock_time = 0;
    for (const auto& candidate : selected) {
        TxIn input;
        input.previous_output = candidate.outpoint;
        const auto public_key = keys[candidate.key_index].key.public_key();
        input.public_key.assign(public_key.begin(), public_key.end());
        transaction.inputs.push_back(std::move(input));
    }
    for (const auto& payment : payments)
        transaction.outputs.push_back(TxOut{payment.amount, *decode_address(payment.address)});

    const auto change = available - target;
    KeyPair change_key = wallet.derive(next);
    if (change > 0) transaction.outputs.push_back(TxOut{change, change_key.pubkey_hash()});
    if (transaction.serialized_size() > MAX_TX_BYTES) throw std::runtime_error("transaction is too large");

    for (std::size_t i = 0; i < transaction.inputs.size(); ++i)
        transaction.inputs[i].signature = keys[selected[i].key_index].key.sign(transaction.signature_hash(i));
    if (transaction.serialized_size() > MAX_TX_BYTES)
        throw std::runtime_error("transaction is too large after signing; send a smaller amount");

    if (next_index != nullptr && change > 0) {
        if (next + 1 >= HD_HARDENED) throw std::runtime_error("wallet receive index is exhausted");
        *next_index = next + 1;
    }
    return transaction;
}

} // namespace revocoin
