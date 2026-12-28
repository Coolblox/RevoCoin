#include "revocoin/wallet.hpp"

#include "wallet_crypto.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace revocoin {
namespace {

using json = nlohmann::json;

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

std::size_t max_transaction_inputs(std::size_t output_count) {
    if (output_count > MAX_TX_OUTPUTS) return 0;
    const std::size_t fixed = TX_BASE_BYTES + output_count * TX_OUTPUT_BYTES;
    if (fixed >= MAX_TX_BYTES) return 0;
    return std::min<std::size_t>(MAX_TX_INPUTS, (MAX_TX_BYTES - fixed) / MAX_SIGNED_INPUT_BYTES);
}

std::int64_t max_single_transaction_value(const Blockchain& chain, const std::string& address,
                                          std::size_t payment_outputs) {
    if (payment_outputs == 0) throw std::invalid_argument("at least one payment output is required");
    const auto max_inputs = max_transaction_inputs(payment_outputs + 1);
    if (max_inputs == 0) return 0;
    const auto coins = chain.spendable_coins(address);
    std::int64_t total = 0;
    for (std::size_t i = 0; i < coins.size() && i < max_inputs; ++i)
        total = checked_add(total, coins[i].second.amount);
    return total;
}

const char* wallet_coin_state_name(WalletCoinState state) {
    switch (state) {
    case WalletCoinState::Spendable: return "spendable";
    case WalletCoinState::PendingSpent: return "pending-spent";
    case WalletCoinState::Immature: return "immature";
    }
    return "spendable";
}

WalletCoinListing inspect_wallet_coins(const Blockchain& chain, const std::vector<WalletCoinTarget>& targets) {
    WalletCoinListing listing;
    listing.height = chain.height();

    std::set<OutPoint> pending_spends;
    for (const auto& [txid, transaction] : chain.mempool()) {
        (void)txid;
        for (const auto& input : transaction.inputs) pending_spends.insert(input.previous_output);
    }
    const auto next_height = chain.height() + 1;

    for (const auto& target : targets) {
        for (const auto& [outpoint, coin] : chain.coins_for_address(target.address)) {
            WalletCoin entry;
            entry.outpoint = outpoint;
            entry.address = target.address;
            entry.amount = coin.amount;
            entry.height = coin.height;
            entry.confirmations = chain.height() - coin.height + 1;
            entry.coinbase = coin.coinbase;
            const bool pending = pending_spends.contains(outpoint);
            const bool immature = coin.coinbase &&
                                  (next_height < coin.height ||
                                   next_height - coin.height < COINBASE_MATURITY);
            entry.state = pending ? WalletCoinState::PendingSpent
                                  : (immature ? WalletCoinState::Immature : WalletCoinState::Spendable);
            if (entry.state == WalletCoinState::Immature) entry.matures_at = coin.height + COINBASE_MATURITY;
            if (target.index.has_value()) {
                entry.address_index = target.index;
                entry.path = target.path;
            }
            listing.summary.balance = checked_add(listing.summary.balance, coin.amount);
            if (entry.state == WalletCoinState::Spendable)
                listing.summary.spendable = checked_add(listing.summary.spendable, coin.amount);
            else if (entry.state == WalletCoinState::PendingSpent)
                listing.summary.pending_spent = checked_add(listing.summary.pending_spent, coin.amount);
            else
                listing.summary.immature = checked_add(listing.summary.immature, coin.amount);
            listing.coins.push_back(std::move(entry));
        }
    }
    listing.summary.coin_count = listing.coins.size();

    const auto state_rank = [](WalletCoinState state) {
        switch (state) {
        case WalletCoinState::Spendable: return 0;
        case WalletCoinState::PendingSpent: return 1;
        case WalletCoinState::Immature: return 2;
        }
        return 3;
    };
    std::sort(listing.coins.begin(), listing.coins.end(), [&state_rank](const WalletCoin& left, const WalletCoin& right) {
        if (state_rank(left.state) != state_rank(right.state)) return state_rank(left.state) < state_rank(right.state);
        if (left.amount != right.amount) return left.amount > right.amount;
        if (left.height != right.height) return left.height > right.height;
        if (left.address_index.value_or(0) != right.address_index.value_or(0))
            return left.address_index.value_or(0) < right.address_index.value_or(0);
        if (left.address != right.address) return left.address < right.address;
        const auto left_txid = hex(left.outpoint.txid);
        const auto right_txid = hex(right.outpoint.txid);
        if (left_txid != right_txid) return left_txid < right_txid;
        return left.outpoint.index < right.outpoint.index;
    });
    return listing;
}

std::string wallet_account_json(const WalletAccount& account) {
    json wallet;
    if (account.type == "hd") {
        wallet = json{{"type", "hd"}, {"nextIndex", account.next_index}, {"addresses", account.addresses}};
    } else {
        wallet = json{{"type", "single-key"}, {"address", account.address}};
    }
    json coins = json::array();
    for (const auto& coin : account.listing.coins) {
        json entry = json{
            {"txId", hex(coin.outpoint.txid)},
            {"outputIndex", coin.outpoint.index},
            {"amount", coin.amount},
            {"address", coin.address},
        };
        if (coin.address_index.has_value()) {
            entry["addressIndex"] = *coin.address_index;
            entry["path"] = coin.path;
        }
        entry["height"] = coin.height;
        entry["confirmations"] = coin.confirmations;
        entry["coinbase"] = coin.coinbase;
        entry["pendingSpent"] = coin.state == WalletCoinState::PendingSpent;
        entry["state"] = wallet_coin_state_name(coin.state);
        if (coin.matures_at.has_value()) entry["maturesAt"] = *coin.matures_at;
        coins.push_back(std::move(entry));
    }
    const json report = json{
        {"wallet", wallet},
        {"height", account.listing.height},
        {"summary", json{
            {"balance", account.listing.summary.balance},
            {"spendable", account.listing.summary.spendable},
            {"pendingSpent", account.listing.summary.pending_spent},
            {"immature", account.listing.summary.immature},
        }},
        {"coins", std::move(coins)},
    };
    return report.dump(2) + "\n";
}

std::string format_wallet_account(const WalletAccount& account, const std::string& source) {
    const auto& listing = account.listing;
    const bool hd = account.type == "hd";
    const auto pad_right = [](std::string text, std::size_t width) {
        if (text.size() < width) text.append(width - text.size(), ' ');
        return text;
    };
    const auto pad_left = [](std::string text, std::size_t width) {
        if (text.size() < width) text.insert(0, width - text.size(), ' ');
        return text;
    };

    std::size_t spendable = 0;
    std::size_t pending_spent = 0;
    std::size_t immature = 0;
    for (const auto& coin : listing.coins) {
        if (coin.state == WalletCoinState::Spendable) ++spendable;
        else if (coin.state == WalletCoinState::PendingSpent) ++pending_spent;
        else ++immature;
    }

    std::ostringstream out;
    if (hd) {
        out << "Wallet: " << source << " (HD, next receive index " << account.next_index << ")\n";
        out << "Chain height: " << listing.height << "\n";
        out << "Addresses scanned: " << account.addresses << " (receive indices 0..";
        if (account.addresses > 0) out << account.addresses - 1;
        out << ")\n";
    } else {
        out << "Wallet: " << source << " (single-key)\n";
        out << "Address: " << account.address << "\n";
        out << "Chain height: " << listing.height << "\n";
    }
    out << "Coins: " << listing.coins.size() << " (" << spendable << " spendable, " << pending_spent
        << " pending-spent, " << immature << " immature)\n";
    if (!listing.coins.empty()) {
        out << "\n";
        for (const auto& coin : listing.coins) {
            out << "  " << pad_right(wallet_coin_state_name(coin.state), 13) << "  "
                << pad_left(format_amount(coin.amount), 15) << " RVC  "
                << pad_right(coin.coinbase ? "coinbase" : "regular", 8) << "  mined #" << coin.height << "  ";
            if (hd) out << "index " << coin.address_index.value_or(0) << " " << coin.address << "  ";
            out << hex(coin.outpoint.txid) << ":" << coin.outpoint.index;
            if (coin.state == WalletCoinState::PendingSpent)
                out << "  (locked by a pending payment)";
            else if (coin.state == WalletCoinState::Immature)
                out << "  (matures at #" << coin.matures_at.value_or(0) << ")";
            out << "\n";
        }
    }
    out << "\nSummary:\n";
    const std::pair<const char*, std::int64_t> summary_rows[] = {
        {"balance:", listing.summary.balance},
        {"spendable:", listing.summary.spendable},
        {"pending-spent:", listing.summary.pending_spent},
        {"immature:", listing.summary.immature},
    };
    for (const auto& [label, amount] : summary_rows)
        out << "  " << pad_right(label, 14) << " " << pad_left(format_amount(amount), 15) << " RVC\n";
    return out.str();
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
    if (payments.size() >= MAX_TX_OUTPUTS) throw std::invalid_argument("too many transaction outputs");

    // Reserve room for the change output even when the final selection may not
    // need one.  This keeps the input count conservative and ensures the
    // signed transaction always fits the consensus byte limit.
    const auto max_inputs = max_transaction_inputs(payments.size() + 1);
    if (max_inputs == 0) throw std::runtime_error("transaction is too large: output limit leaves no room for inputs");
    const auto coins = chain.spendable_coins(wallet.address());
    std::int64_t total_spendable = 0;
    for (const auto& entry : coins) total_spendable = checked_add(total_spendable, entry.second.amount);
    if (target > total_spendable)
        throw std::runtime_error("not enough spendable balance: " + format_amount(total_spendable) +
                                 " RVC is spendable (coinbase rewards mature after 100 blocks and pending "
                                 "payments lock their inputs)");

    std::vector<std::pair<OutPoint, Coin>> selected;
    std::int64_t available = 0;
    std::int64_t max_total = 0;
    for (std::size_t i = 0; i < coins.size() && i < max_inputs; ++i) {
        max_total = checked_add(max_total, coins[i].second.amount);
        if (available < target) {
            selected.push_back(coins[i]);
            available = checked_add(available, coins[i].second.amount);
        }
    }
    if (available < target)
        throw std::runtime_error("transaction is too large: this payment needs more coins than fit in one "
                                 "transaction (maximum " + format_amount(max_total) +
                                 " RVC including fee; send a smaller amount)");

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
    if (transaction.serialized_size() > MAX_TX_BYTES)
        throw std::runtime_error("transaction is too large after signing; send a smaller amount");
    return transaction;
}

namespace {

std::int64_t parse_amount_value(const std::string& text, bool allow_zero) {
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
    if (atomic > static_cast<std::uint64_t>(MAX_MONEY) || (!allow_zero && atomic == 0))
        throw std::invalid_argument("amount is out of range");
    return static_cast<std::int64_t>(atomic);
}

} // namespace

std::int64_t parse_amount(const std::string& text) {
    return parse_amount_value(text, false);
}

std::int64_t parse_fee(const std::string& text) {
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return 0;
    return parse_amount_value(text, true);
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
