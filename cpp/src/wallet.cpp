#include "revocoin/wallet.hpp"

#include "wallet_crypto.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace revocoin {
namespace {

constexpr std::string_view WALLET_V1_HEADER = "RevoCoin wallet v1";
constexpr std::string_view WALLET_V2_HEADER = "RevoCoin wallet v2";
constexpr std::string_view WALLET_KDF = "pbkdf2-hmac-sha256";
constexpr std::size_t WALLET_SECRET_BYTES = 32;

std::int64_t checked_add(std::int64_t left, std::int64_t right) {
    if (right > 0 && left > MAX_MONEY - right) throw std::runtime_error("amount overflows");
    return left + right;
}

std::string wallet_aad(const std::string& address) { return "RevoCoin wallet v2|" + address; }

KeyPair read_plaintext_wallet(std::ifstream& stream) {
    std::string secret_line;
    std::string address_line;
    std::string line;
    while (std::getline(stream, line)) {
        line = wallet_crypto::strip_cr(std::move(line));
        if (line.starts_with("secret=")) {
            secret_line = line.substr(7);
        } else if (line.starts_with("address=")) {
            address_line = line.substr(8);
        }
    }
    if (secret_line.empty()) throw std::runtime_error("wallet has no secret key");
    const auto key = KeyPair::from_secret_hex(secret_line);
    if (!key.has_value()) throw std::runtime_error("wallet secret key is invalid");
    if (!address_line.empty() && address_line != key->address())
        throw std::runtime_error("wallet address does not match its secret key");
    return *key;
}

} // namespace

Wallet Wallet::create() { return Wallet(KeyPair::generate()); }

bool Wallet::is_encrypted(const std::filesystem::path& path) {
    std::ifstream stream(path);
    std::string header;
    return static_cast<bool>(std::getline(stream, header)) &&
           wallet_crypto::strip_cr(std::move(header)) == WALLET_V2_HEADER;
}

Wallet Wallet::load(const std::filesystem::path& path, const std::string& passphrase) {
    std::ifstream stream(path);
    if (!stream) throw std::runtime_error("cannot open wallet: " + path.string());
    std::string header;
    if (!std::getline(stream, header)) throw std::runtime_error("wallet file is empty");
    header = wallet_crypto::strip_cr(std::move(header));

    if (header == WALLET_V1_HEADER) return Wallet(read_plaintext_wallet(stream));
    if (header != WALLET_V2_HEADER) throw std::runtime_error("unsupported wallet file");

    std::map<std::string, std::string> fields;
    std::string line;
    while (std::getline(stream, line)) {
        line = wallet_crypto::strip_cr(std::move(line));
        if (line.empty()) continue;
        const auto separator = line.find('=');
        if (separator == std::string::npos) continue;
        fields[line.substr(0, separator)] = line.substr(separator + 1);
    }

    if (fields["cipher"] != "aes-256-gcm" || fields["kdf"] != WALLET_KDF)
        throw std::runtime_error("unsupported wallet encryption");
    const auto address = fields["address"];
    if (address.empty()) throw std::runtime_error("wallet has no address");
    if (passphrase.empty())
        throw std::runtime_error("wallet is encrypted; supply --passphrase or REVOCOIN_PASSPHRASE");

    const auto iterations = wallet_crypto::parse_iterations(fields["iterations"]);
    wallet_crypto::Blob blob;
    blob.ciphertext = wallet_crypto::expect_bytes(fields["ciphertext"], WALLET_SECRET_BYTES, "ciphertext");
    const auto salt = wallet_crypto::expect_bytes(fields["salt"], wallet_crypto::SALT_BYTES, "salt");
    const auto iv = wallet_crypto::expect_bytes(fields["iv"], wallet_crypto::IV_BYTES, "iv");
    const auto tag = wallet_crypto::expect_bytes(fields["tag"], wallet_crypto::TAG_BYTES, "tag");
    std::copy(salt.begin(), salt.end(), blob.salt.begin());
    std::copy(iv.begin(), iv.end(), blob.iv.begin());
    std::copy(tag.begin(), tag.end(), blob.tag.begin());

    auto plaintext = wallet_crypto::decrypt(blob, passphrase, wallet_aad(address),
                                            WALLET_SECRET_BYTES, iterations);

    std::optional<KeyPair> key_pair;
    try {
        key_pair = KeyPair::from_secret(plaintext);
    } catch (const std::exception&) {
        throw std::runtime_error("wallet passphrase is incorrect or the wallet file is corrupted");
    }
    if (key_pair->address() != address)
        throw std::runtime_error("wallet address does not match its secret key");
    return Wallet(*key_pair);
}

void Wallet::save(const std::filesystem::path& path, const std::string& passphrase) const {
    if (passphrase.empty()) {
        std::ostringstream stream;
        stream << WALLET_V1_HEADER << "\n";
        stream << "secret=" << key_.secret_hex() << "\n";
        stream << "address=" << key_.address() << "\n";
        wallet_crypto::write_file(path, stream.str());
        return;
    }

    const auto aad = wallet_aad(address());
    const auto blob = wallet_crypto::encrypt(key_.secret(), passphrase, aad);

    std::ostringstream stream;
    stream << WALLET_V2_HEADER << "\n";
    stream << "cipher=aes-256-gcm\n";
    stream << "kdf=" << WALLET_KDF << "\n";
    stream << "iterations=" << wallet_crypto::KDF_ITERATIONS << "\n";
    stream << "salt=" << hex(blob.salt) << "\n";
    stream << "iv=" << hex(blob.iv) << "\n";
    stream << "tag=" << hex(blob.tag) << "\n";
    stream << "ciphertext=" << hex(blob.ciphertext) << "\n";
    stream << "address=" << address() << "\n";
    wallet_crypto::write_file(path, stream.str());
}

SignedTransaction create_transaction(const Blockchain& chain, const KeyPair& wallet,
                                     const std::vector<Payment>& payments, std::int64_t fee) {
    if (payments.empty()) throw std::invalid_argument("at least one payment is required");
    if (fee < 0 || fee > MAX_MONEY) throw std::invalid_argument("fee is out of range");

    std::int64_t target = fee;
    std::vector<std::pair<std::string, PubKeyHash>> destinations;
    destinations.reserve(payments.size());
    for (const auto& payment : payments) {
        if (payment.amount <= 0 || payment.amount > MAX_MONEY) throw std::invalid_argument("payment amount is out of range");
        const auto decoded = decode_address(payment.address);
        if (!decoded.has_value()) throw std::invalid_argument("invalid destination address: " + payment.address);
        destinations.push_back({payment.address, *decoded});
        target = checked_add(target, payment.amount);
    }

    const auto next_height = chain.height() + 1;
    auto coins = chain.coins_for_address(wallet.address());
    // A coin already spent by a pending transaction cannot be selected again.
    for (const auto& [txid, transaction] : chain.mempool()) {
        (void)txid;
        for (const auto& input : transaction.inputs) {
            coins.erase(std::remove_if(coins.begin(), coins.end(), [&](const auto& entry) {
                            return entry.first == input.previous_output;
                        }),
                        coins.end());
        }
    }
    coins.erase(std::remove_if(coins.begin(), coins.end(), [&](const auto& entry) {
                    const auto& coin = entry.second;
                    return coin.coinbase &&
                           (next_height < coin.height || next_height - coin.height < COINBASE_MATURITY);
                }),
                coins.end());
    std::sort(coins.begin(), coins.end(), [](const auto& left, const auto& right) {
        return left.second.amount > right.second.amount;
    });

    std::vector<std::pair<OutPoint, Coin>> selected;
    std::int64_t available = 0;
    for (const auto& entry : coins) {
        selected.push_back(entry);
        available = checked_add(available, entry.second.amount);
        if (available >= target) break;
    }
    if (available < target)
        throw std::runtime_error("not enough spendable balance (coinbase rewards mature after 100 blocks)");

    SignedTransaction transaction;
    transaction.version = 1;
    transaction.lock_time = 0;
    for (const auto& [outpoint, coin] : selected) {
        (void)coin;
        TxIn input;
        input.previous_output = outpoint;
        const auto public_key = wallet.public_key();
        input.public_key.assign(public_key.begin(), public_key.end());
        transaction.inputs.push_back(std::move(input));
    }
    for (const auto& payment : payments)
        transaction.outputs.push_back(TxOut{payment.amount, *decode_address(payment.address)});
    const auto change = available - target;
    if (change > 0) transaction.outputs.push_back(TxOut{change, wallet.pubkey_hash()});
    if (transaction.serialized_size() > MAX_TX_BYTES) throw std::runtime_error("transaction is too large");

    for (std::size_t i = 0; i < transaction.inputs.size(); ++i)
        transaction.inputs[i].signature = wallet.sign(transaction.signature_hash(i));
    return transaction;
}

std::int64_t parse_amount(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    const auto last = text.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) throw std::invalid_argument("amount is empty");
    const std::string value = text.substr(first, last - first + 1);
    if (value.empty() || value.front() == '-') throw std::invalid_argument("amount must be positive");
    const auto dot = value.find('.');
    if (dot != std::string::npos && value.find('.', dot + 1) != std::string::npos)
        throw std::invalid_argument("amount has more than one decimal point");
    const auto whole_text = dot == std::string::npos ? value : value.substr(0, dot);
    const auto fraction_text = dot == std::string::npos ? std::string{} : value.substr(dot + 1);
    if (whole_text.empty() && fraction_text.empty()) throw std::invalid_argument("invalid amount");
    if (fraction_text.size() > 8) throw std::invalid_argument("amount has more than 8 decimal places");
    std::uint64_t whole = 0;
    for (const char c : whole_text) {
        if (c < '0' || c > '9') throw std::invalid_argument("invalid amount");
        if (whole > (static_cast<std::uint64_t>(MAX_MONEY) / COIN)) throw std::invalid_argument("amount is too large");
        whole = whole * 10 + static_cast<std::uint64_t>(c - '0');
    }
    std::uint64_t fraction = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        fraction *= 10;
        if (i < fraction_text.size()) {
            if (fraction_text[i] < '0' || fraction_text[i] > '9') throw std::invalid_argument("invalid amount");
            fraction += static_cast<std::uint64_t>(fraction_text[i] - '0');
        }
    }
    if (whole > static_cast<std::uint64_t>(MAX_MONEY / COIN)) throw std::invalid_argument("amount is too large");
    const auto atomic = whole * static_cast<std::uint64_t>(COIN) + fraction;
    if (atomic > static_cast<std::uint64_t>(MAX_MONEY) || atomic == 0) throw std::invalid_argument("amount is out of range");
    return static_cast<std::int64_t>(atomic);
}

std::string format_amount(std::int64_t amount) {
    std::ostringstream stream;
    const bool negative = amount < 0;
    const auto absolute = static_cast<std::uint64_t>(negative ? -amount : amount);
    stream << (negative ? "-" : "") << absolute / static_cast<std::uint64_t>(COIN) << '.';
    stream.width(8);
    stream.fill('0');
    stream << absolute % static_cast<std::uint64_t>(COIN);
    return stream.str();
}

} // namespace revocoin
