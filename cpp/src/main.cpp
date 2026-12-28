#include "revocoin/chain.hpp"
#include "revocoin/crypto.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/p2p.hpp"
#include "revocoin/wallet.hpp"

#include <nlohmann/json.hpp>
#include <httplib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifndef REVOCOIN_VERSION
#define REVOCOIN_VERSION "0.7.7"
#endif

namespace {

using namespace revocoin;

std::string option(const std::vector<std::string>& args, const std::string& name, const std::string& fallback = {}) {
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) return args[i + 1];
    return fallback;
}

bool has_option(const std::vector<std::string>& args, const std::string& name) {
    return std::find(args.begin(), args.end(), name) != args.end();
}

std::vector<std::string> options(const std::vector<std::string>& args, const std::string& name) {
    std::vector<std::string> values;
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) values.push_back(args[i + 1]);
    return values;
}

std::string positional(const std::vector<std::string>& args, std::size_t index) {
    std::size_t seen = 0;
    for (const auto& arg : args) {
        if (arg.starts_with("--")) continue;
        if (seen == index) return arg;
        ++seen;
    }
    return {};
}

std::string wallet_passphrase(const std::vector<std::string>& args) {
    const auto passphrase = option(args, "--passphrase");
    if (!passphrase.empty()) return passphrase;
    const char* environment = std::getenv("REVOCOIN_PASSPHRASE");
    return environment == nullptr ? std::string{} : std::string(environment);
}

bool env_flag(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr) return false;
    std::string text(value);
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return text == "1" || text == "true" || text == "yes" || text == "on";
}

std::uint32_t rate_option(const std::vector<std::string>& args, const std::string& name,
                          const char* environment, std::uint32_t fallback) {
    auto text = option(args, name);
    if (text.empty()) {
        const char* value = std::getenv(environment);
        if (value != nullptr && *value != '\0') text = value;
    }
    if (text.empty()) return fallback;
    const auto number = std::stoll(text);
    if (number < 0 || number > 1'000'000)
        throw std::invalid_argument(name + " must be between 0 and 1000000");
    return static_cast<std::uint32_t>(number);
}

std::int64_t min_fee_rate_option(const std::vector<std::string>& args) {
    auto text = option(args, "--min-fee-rate");
    if (text.empty()) {
        const char* value = std::getenv("REVOCOIN_MIN_FEE_RATE");
        if (value != nullptr && *value != '\0') text = value;
    }
    if (text.empty()) return 0;
    const std::string message =
        "--min-fee-rate must be zero or a positive integer in atoms per byte (maximum 2100000000000000)";
    if (!std::all_of(text.begin(), text.end(), [](unsigned char character) {
            return std::isdigit(character) != 0;
        }))
        throw std::invalid_argument(message);
    std::int64_t rate = 0;
    try {
        std::size_t parsed = 0;
        rate = std::stoll(text, &parsed);
        if (parsed != text.size()) throw std::invalid_argument(message);
    } catch (const std::invalid_argument&) {
        throw std::invalid_argument(message);
    } catch (const std::out_of_range&) {
        throw std::invalid_argument(message);
    }
    if (rate < 0 || rate > MAX_MONEY) throw std::invalid_argument(message);
    return rate;
}

std::string trim_text(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

// Reads repeatable --bootstrap URLs plus an optional --bootstrap-file (one URL
// per line; blank lines and lines starting with # are ignored).  Every value is
// validated and normalized before the node starts listening.
std::vector<std::string> bootstrap_peer_options(const std::vector<std::string>& args) {
    struct Entry {
        std::string source;
        std::string value;
    };
    std::vector<Entry> entries;
    for (const auto& value : options(args, "--bootstrap")) entries.push_back({"--bootstrap", value});
    const auto file = option(args, "--bootstrap-file");
    if (!file.empty()) {
        std::ifstream input(std::filesystem::path(file), std::ios::binary);
        if (!input) throw std::runtime_error("cannot read bootstrap file " + file);
        std::string line;
        while (std::getline(input, line)) {
            const auto trimmed = trim_text(line);
            if (trimmed.empty() || trimmed.front() == '#') continue;
            entries.push_back({file, trimmed});
        }
        if (input.bad()) throw std::runtime_error("cannot read bootstrap file " + file);
    }
    std::vector<std::string> peers;
    for (const auto& entry : entries) {
        const auto normalized = p2p::normalize_peer_url(entry.value);
        if (normalized.empty())
            throw std::invalid_argument("invalid bootstrap peer URL (" + entry.source + "): " + entry.value);
        if (std::find(peers.begin(), peers.end(), normalized) == peers.end()) peers.push_back(normalized);
    }
    return peers;
}

double progress_interval_seconds(const std::vector<std::string>& args) {
    const auto text = option(args, "--progress-interval", "5");
    double seconds = 0.0;
    try {
        std::size_t parsed = 0;
        seconds = std::stod(text, &parsed);
        if (parsed != text.size()) throw std::invalid_argument("trailing characters");
    } catch (const std::exception&) {
        throw std::invalid_argument("--progress-interval must be between 0 and 86400 seconds");
    }
    if (!std::isfinite(seconds) || seconds < 0.0 || seconds > 86400.0)
        throw std::invalid_argument("--progress-interval must be between 0 and 86400 seconds");
    return seconds;
}

std::string format_hash_count(std::uint64_t value) {
    const auto digits = std::to_string(value);
    std::string formatted;
    formatted.reserve(digits.size() + digits.size() / 3);
    for (std::size_t index = 0; index < digits.size(); ++index) {
        if (index > 0 && (digits.size() - index) % 3 == 0) formatted.push_back(',');
        formatted.push_back(digits[index]);
    }
    return formatted;
}

std::string format_hash_rate(double hashes_per_second) {
    if (!(hashes_per_second > 0.0)) return "0 H/s";
    std::ostringstream output;
    output << std::fixed;
    if (hashes_per_second >= 1'000'000.0)
        output << std::setprecision(2) << hashes_per_second / 1'000'000.0 << " MH/s";
    else if (hashes_per_second >= 1'000.0)
        output << std::setprecision(1) << hashes_per_second / 1'000.0 << " kH/s";
    else
        output << std::setprecision(0) << hashes_per_second << " H/s";
    return output.str();
}

// Prints throttled proof-of-work progress to stderr in the same format as the
// JavaScript CLI.  Blockchain::mine calls back every 8,192 hashes and at solve.
class MiningProgress {
public:
    explicit MiningProgress(double interval_seconds) : interval_(std::max(0.0, interval_seconds)) {}

    [[nodiscard]] bool enabled() const { return interval_.count() > 0.0; }

    void begin(unsigned long block, unsigned long blocks, std::uint64_t height) {
        block_ = block;
        blocks_ = blocks;
        height_ = height;
        started_ = Clock::now();
        last_report_ = {};
        has_report_ = false;
    }

    void update(std::uint64_t tries) {
        if (!enabled()) return;
        const auto now = Clock::now();
        const std::chrono::duration<double> elapsed = now - started_;
        if (elapsed < interval_) return;
        if (has_report_ && now - last_report_ < interval_) return;
        last_report_ = now;
        has_report_ = true;
        const auto rate = elapsed.count() > 0.0 ? static_cast<double>(tries) / elapsed.count() : 0.0;
        std::cerr << "Mining block " << block_;
        if (blocks_ > 0) std::cerr << " of " << blocks_;
        std::cerr << ": height " << height_ << ", " << format_hash_count(tries) << " hashes tried, "
                  << format_hash_rate(rate) << "\n";
    }

private:
    using Clock = std::chrono::steady_clock;

    std::chrono::duration<double> interval_;
    Clock::time_point started_{};
    Clock::time_point last_report_{};
    bool has_report_ = false;
    unsigned long block_ = 0;
    unsigned long blocks_ = 0;
    std::uint64_t height_ = 0;
};

struct RemoteSubmission {
    bool accepted = false;
    int status = 0;
    std::string error;
    int retry_after = 0;
};

Blockchain fetch_remote_chain(const std::string& node) {
    httplib::Client client(node);
    client.set_connection_timeout(5, 0);
    client.set_read_timeout(30, 0);
    const auto response = client.Get("/chain");
    if (!response) throw std::runtime_error("cannot reach " + node + "/chain");
    if (response->status != 200)
        throw std::runtime_error("cannot fetch " + node + "/chain: HTTP " + std::to_string(response->status));

    nlohmann::json state;
    try {
        state = nlohmann::json::parse(response->body);
    } catch (const std::exception&) {
        throw std::runtime_error(node + "/chain did not return valid JSON");
    }
    if (!state.is_object() || !state.contains("chain") || !state.at("chain").is_array())
        throw std::runtime_error(node + "/chain did not return a blockchain");

    Blockchain chain;
    for (const auto& item : state.at("chain")) {
        std::string error;
        const auto block = p2p::decode_block(item.dump());
        if (!chain.accept_block(block, &error))
            throw std::runtime_error("node returned an invalid chain: " + error);
    }
    if (state.contains("mempool") && state.at("mempool").is_array()) {
        for (const auto& item : state.at("mempool")) {
            try {
                std::string ignored;
                (void)chain.submit_transaction(p2p::decode_transaction(item.dump()), &ignored);
            } catch (const std::exception&) {
                // A stale mempool entry is not fatal; the chain is authoritative.
            }
        }
    }
    return chain;
}

RemoteSubmission submit_remote_block(const std::string& node, const Block& block) {
    httplib::Client client(node);
    client.set_connection_timeout(5, 0);
    client.set_read_timeout(30, 0);
    const auto response = client.Post("/blocks", p2p::encode_block(block), "application/json");
    if (!response) return {false, 0, "cannot reach " + node + "/blocks", 0};

    RemoteSubmission result;
    result.status = response->status;
    result.accepted = response->status >= 200 && response->status < 300;
    try {
        const auto body = nlohmann::json::parse(response->body);
        if (body.contains("error") && body.at("error").is_string())
            result.error = body.at("error").get<std::string>();
    } catch (const std::exception&) {
        // The status code is still useful when a proxy returns non-JSON text.
    }
    if (response->has_header("Retry-After")) {
        try {
            result.retry_after = std::stoi(response->get_header_value("Retry-After"));
        } catch (const std::exception&) {
            result.retry_after = 0;
        }
    }
    return result;
}

void mine_remote(const std::string& node, const std::string& address,
                 unsigned long count, unsigned long interval_seconds,
                 const std::filesystem::path& data_file, MiningProgress& progress_reporter) {
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
    if (node.starts_with("https://"))
        throw std::runtime_error("this C++ build has no TLS support; use the JavaScript miner "
                                 "or point --node at an http:// relay");
#endif
    std::vector<SignedTransaction> pending;
    if (!data_file.empty() && std::filesystem::exists(data_file)) {
        const auto local = Blockchain::load(data_file);
        for (const auto& [txid, transaction] : local.mempool()) {
            (void)txid;
            pending.push_back(transaction);
        }
        std::cout << "Carrying local mempool from " << data_file.string() << "\n";
    }

    constexpr int attempts = 3;
    unsigned long accepted = 0;
    const auto mine_one = [&]() {
        for (int attempt = 1; attempt <= attempts; ++attempt) {
            auto chain = fetch_remote_chain(node);
            for (const auto& transaction : pending) {
                std::string ignored;
                (void)chain.submit_transaction(transaction, &ignored);
            }
            progress_reporter.begin(accepted + 1, count, static_cast<std::uint64_t>(chain.height()) + 1);
            const auto block = chain.mine(address, nullptr, [&progress_reporter](std::uint64_t tries) {
                progress_reporter.update(tries);
            });
            const auto result = submit_remote_block(node, block);
            if (result.accepted) {
                ++accepted;
                if (!data_file.empty()) chain.save(data_file);
                std::cout << "Mined " << block.height << ": " << hash_to_string(block.hash()) << " (accepted)\n";
                return;
            }
            if (result.status == 403)
                throw std::runtime_error(result.error.empty() ? "node does not accept block submissions" : result.error);
            if (result.status == 429) {
                if (attempt == attempts)
                    throw std::runtime_error(result.error.empty() ? "node rate limited the miner" : result.error);
                std::this_thread::sleep_for(std::chrono::seconds(std::max(1, result.retry_after)));
                continue;
            }
            if (result.status == 400 || result.status == 409) {
                if (attempt == attempts)
                    throw std::runtime_error(result.error.empty() ? "node rejected the block" : result.error);
                std::this_thread::sleep_for(std::chrono::milliseconds(250 * attempt));
                continue;
            }
            throw std::runtime_error(result.error.empty()
                                         ? "node rejected the block: HTTP " + std::to_string(result.status)
                                         : "node rejected the block: " + result.error);
        }
    };

    while (count == 0 || accepted < count) {
        mine_one();
        if (count != 0 && accepted >= count) break;
        if (interval_seconds > 0)
            std::this_thread::sleep_for(std::chrono::seconds(interval_seconds));
    }
    std::cout << "Accepted " << accepted << " block(s) by " << node << "\n";
}

Blockchain load_or_create(const std::filesystem::path& path, MempoolPolicy policy = {}) {
    if (std::filesystem::exists(path)) return Blockchain::load(path, policy);
    return Blockchain(policy);
}

void print_status(const Blockchain& chain) {
    std::cout << "RevoCoin status\n";
    std::cout << "  height:        " << chain.height() << "\n";
    std::cout << "  best block:    " << hash_to_string(chain.tip().hash()) << "\n";
    std::cout << "  genesis:       " << hash_to_string(Blockchain::genesis_hash()) << "\n";
    std::cout << "  next bits:     0x" << std::hex << chain.next_bits() << std::dec << "\n";
    std::cout << "  mempool:       " << chain.mempool().size() << " transaction(s)\n";
    std::cout << "  UTXOs:         " << chain.utxos().size() << "\n";
    std::cout << "  unspent total: " << format_amount(chain.total_unspent()) << " RVC\n";
}

void run_selftest() {
    std::cout << "RevoCoin self-test\n";

    const auto digest = hash256(std::span<const std::uint8_t>{});
    if (hex(digest) != "5df6e0e2761359d30a8275058e299fcc0381534545f55cf43e41983f5d4c9456")
        throw std::runtime_error("SHA-256 self-test failed");
    const auto empty_hash160 = hash160(std::span<const std::uint8_t>{});
    if (hex(empty_hash160) != "b472a266d0bd89c13706a4132ccfb16f7c3b9fcb")
        throw std::runtime_error("RIPEMD-160 self-test failed");
    const auto alice = KeyPair::generate();
    const auto bob_key = KeyPair::generate();
    const auto message = hash256(std::span<const std::uint8_t>{});
    const auto signature = alice.sign(message);
    if (!KeyPair::verify(alice.public_key(), message, signature)) throw std::runtime_error("ECDSA self-test failed");
    const auto wrong = hash256(std::span<const std::uint8_t>{});
    (void)wrong;
    if (KeyPair::verify(bob_key.public_key(), message, signature)) throw std::runtime_error("ECDSA cross-key test failed");
    if (!is_valid_address(alice.address())) throw std::runtime_error("address self-test failed");
    const auto decoded = decode_address(alice.address());
    if (!decoded.has_value() || *decoded != alice.pubkey_hash()) throw std::runtime_error("address checksum self-test failed");

    const auto hd = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    if (hd.address(0) != "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY")
        throw std::runtime_error("HD derivation self-test failed");

    Blockchain chain;
    chain.mine(alice.address());
    if (chain.balance(alice.address()) != INITIAL_SUBSIDY) throw std::runtime_error("mining reward self-test failed");
    if (chain.spendable_balance(alice.address()) != 0) throw std::runtime_error("coinbase maturity self-test failed");
    bool rejected_immature = false;
    try {
        create_transaction(chain, alice, {{alice.address(), COIN}}, 0);
    } catch (const std::exception&) {
        rejected_immature = true;
    }
    if (!rejected_immature) throw std::runtime_error("immature coinbase was spendable");

    for (int i = 0; i < 100; ++i) chain.mine(alice.address());
    if (chain.spendable_balance(alice.address()) == 0) throw std::runtime_error("mature coinbase was not spendable");
    const auto payment = Payment{bob_key.address(), 10 * COIN};
    const auto transaction = create_transaction(chain, alice, {payment}, COIN / 1000);
    if (!chain.submit_transaction(transaction)) throw std::runtime_error("valid spend was rejected");
    chain.mine(alice.address());
    if (chain.balance(bob_key.address()) != 10 * COIN) throw std::runtime_error("payment did not arrive");
    std::string error;
    if (!chain.validate_chain(&error)) throw std::runtime_error("chain validation failed: " + error);

    const auto temporary = std::filesystem::temp_directory_path() / "revocoin-selftest-chain.dat";
    chain.save(temporary);
    const auto loaded = Blockchain::load(temporary);
    std::filesystem::remove(temporary);
    if (loaded.tip().hash() != chain.tip().hash() || loaded.height() != chain.height())
        throw std::runtime_error("persistence self-test failed");

    std::cout << "  hash160 address: " << alice.address() << "\n";
    std::cout << "  blocks mined:    " << chain.height() << "\n";
    std::cout << "  alice balance:   " << format_amount(chain.balance(alice.address())) << " RVC\n";
    std::cout << "  bob balance:     " << format_amount(chain.balance(bob_key.address())) << " RVC\n";
    std::cout << "  ECDSA:           valid\n";
    std::cout << "  persistence:     valid\n";
    std::cout << "self-test passed\n";
}

// Prints deterministic vectors used by the JavaScript test suite to prove that
// both implementations agree on keys, addresses, and signatures.  It also
// verifies a signature supplied by the caller, so the check works in both
// directions.
void run_compat(const std::vector<std::string>& args) {
    std::string secret_hex(64, '0');
    secret_hex.back() = '1';
    secret_hex = option(args, "--secret", secret_hex);
    const auto key = KeyPair::from_secret_hex(secret_hex);
    if (!key.has_value()) throw std::invalid_argument("--secret is not a valid secp256k1 secret key");

    Hash256 digest{};
    const auto digest_text = option(args, "--digest");
    if (!digest_text.empty()) {
        const auto parsed = from_hex(digest_text);
        if (parsed.size() != digest.size()) throw std::invalid_argument("--digest must be 32 bytes of hex");
        std::copy(parsed.begin(), parsed.end(), digest.begin());
    }

    const auto signature = key->sign(digest);
    std::cout << "genesis=" << hash_to_string(Blockchain::genesis_hash()) << "\n";
    std::cout << "address=" << key->address() << "\n";
    std::cout << "public_key=" << hex(key->public_key()) << "\n";
    std::cout << "signature=" << hex(signature) << "\n";

    // A fixed transaction exercises serialization, the signature hash and the
    // transaction id, not only the raw ECDSA primitive.
    SignedTransaction transaction;
    transaction.version = 1;
    transaction.lock_time = 7;
    TxIn input;
    input.previous_output.txid.fill(0x11);
    input.previous_output.index = 3;
    input.public_key.assign(key->public_key().begin(), key->public_key().end());
    transaction.inputs.push_back(input);
    const auto destination = decode_address(key->address());
    if (!destination.has_value()) throw std::runtime_error("cannot decode the compatibility destination address");
    transaction.outputs.push_back(TxOut{1'234'567, *destination});
    transaction.outputs.push_back(TxOut{2'000'000, PubKeyHash{}});
    std::cout << "sighash=" << hash_to_string(transaction.signature_hash(0)) << "\n";
    std::cout << "unsigned_txid=" << hash_to_string(transaction.id()) << "\n";
    transaction.inputs[0].signature = key->sign(transaction.signature_hash(0));
    std::cout << "tx_signature=" << hex(transaction.inputs[0].signature) << "\n";
    std::cout << "txid=" << hash_to_string(transaction.id()) << "\n";

    const auto check_signature = option(args, "--check-signature");
    if (!check_signature.empty()) {
        const auto check_public_key = option(args, "--check-public-key");
        if (check_public_key.empty()) throw std::invalid_argument("--check-public-key is required with --check-signature");
        std::cout << "verified="
                  << (KeyPair::verify(from_hex(check_public_key), digest, from_hex(check_signature)) ? "yes" : "no")
                  << "\n";
    }
}

void usage() {
    std::cout <<
        "RevoCoin " REVOCOIN_VERSION " - a Bitcoin-whitepaper style peer-to-peer electronic cash chain\n\n"
        "Usage:\n"
        "  revocoin selftest [--data FILE]\n"
        "  revocoin compat [--secret HEX] [--digest HEX] [--check-signature HEX --check-public-key HEX]\n"
        "  revocoin init [--data FILE]\n"
        "  revocoin start [--port PORT] [--host HOST] [--peer URL]... [--bootstrap URL]... [--bootstrap-file FILE] [--read-only | --public] [--trust-proxy] [--rate-limit N] [--block-rate-limit N] [--tx-rate-limit N] [--min-fee-rate N] [--data FILE]\n"
        "  revocoin status [--data FILE]\n"
        "  revocoin validate [--data FILE]\n"
        "  revocoin wallet create [--wallet FILE] [--passphrase TEXT] [--hd] [--seed HEX]\n"
        "  revocoin wallet info [--wallet FILE] [--data FILE] [--passphrase TEXT]\n"
        "  revocoin wallet coins [--wallet FILE] [--data FILE] [--passphrase TEXT] [--json]  (alias: utxos)\n"
        "  revocoin wallet encrypt [--wallet FILE] [--passphrase TEXT]\n"
        "  revocoin wallet seed [--wallet FILE] [--passphrase TEXT]\n"
        "  revocoin mine --address ADDR [--blocks N] [--progress-interval S] [--data FILE]\n"
        "  revocoin mine --node URL --address ADDR [--blocks N] [--interval S] [--progress-interval S] [--data FILE]\n"
        "  revocoin send --wallet FILE --to ADDR --amount RVC [--fee RVC] [--data FILE] [--passphrase TEXT]\n"
        "  revocoin balance ADDR [--data FILE]\n\n"
        "Defaults: --data data/revocoin-chain.dat, --wallet data/wallet.dat\n"
        "--progress-interval S prints live hash progress to stderr every S seconds (0 disables, default 5).\n"
        "--min-fee-rate N (or REVOCOIN_MIN_FEE_RATE) rejects new transactions below N atoms per serialized byte (default 0).\n"
        "--bootstrap URL / --bootstrap-file FILE seed peer discovery; peers exchange addresses via GET /api/peers, learned peers are in-memory only.\n"
        "HD wallets derive m/44'/82'/0'/0/index and rotate receive addresses.\n"
        "Set REVOCOIN_PASSPHRASE instead of --passphrase to keep it out of the command line.\n"
        "Public relays accept validated POST /transactions and POST /blocks with per-client rate limits.\n"
        "Mining stays local or uses the remote miner with --node.\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        if (args.empty()) {
            run_selftest();
            return 0;
        }
        const auto command = args.front();
        const auto data_path = std::filesystem::path(option(args, "--data", "data/revocoin-chain.dat"));
        const auto wallet_path = std::filesystem::path(option(args, "--wallet", "data/wallet.dat"));

        if (command == "help" || command == "--help" || command == "-h") {
            usage();
        } else if (command == "selftest") {
            run_selftest();
        } else if (command == "compat") {
            run_compat(args);
        } else if (command == "init") {
            Blockchain chain;
            chain.save(data_path);
            std::cout << "Initialized RevoCoin chain at " << data_path.string() << "\n";
            std::cout << "Genesis: " << hash_to_string(Blockchain::genesis_hash()) << "\n";
        } else if (command == "start") {
            MempoolPolicy mempool_policy;
            mempool_policy.min_fee_rate = min_fee_rate_option(args);
            auto chain = load_or_create(data_path, mempool_policy);
            p2p::Server::Options server_options;
            const auto host = option(args, "--host", "127.0.0.1");
            server_options.host = host;
            const auto port = std::stoi(option(args, "--port", "28447"));
            if (port < 0 || port > 65'535) throw std::invalid_argument("--port is out of range");
            server_options.port = port;
            const auto peer_list = options(args, "--peer");
            const auto bootstrap_list = bootstrap_peer_options(args);
            server_options.peers = peer_list;
            server_options.bootstrap_peers = bootstrap_list;
            const bool read_only = has_option(args, "--read-only") || env_flag("REVOCOIN_READ_ONLY");
            const bool public_relay = has_option(args, "--public") || env_flag("REVOCOIN_PUBLIC");
            if (read_only && public_relay)
                throw std::invalid_argument("--read-only and --public cannot be combined");
            server_options.read_only = read_only;
            server_options.public_relay = public_relay;
            server_options.trust_proxy = has_option(args, "--trust-proxy") || env_flag("REVOCOIN_TRUST_PROXY");
            server_options.request_rate_limit =
                rate_option(args, "--rate-limit", "REVOCOIN_RATE_LIMIT", 240);
            server_options.block_rate_limit =
                rate_option(args, "--block-rate-limit", "REVOCOIN_BLOCK_RATE_LIMIT", 30);
            server_options.transaction_rate_limit =
                rate_option(args, "--tx-rate-limit", "REVOCOIN_TX_RATE_LIMIT", 60);
            server_options.on_change = [&chain, &data_path] { chain.save(data_path); };

            p2p::Server server(chain, std::move(server_options));
            std::string error;
            if (!server.start(&error)) throw std::runtime_error(error);
            const auto display_host = host == "0.0.0.0" ? "127.0.0.1" : host;
            std::cout << "RevoCoin node listening on http://" << display_host << ":" << server.port();
            if (read_only) std::cout << " (read-only)";
            else if (public_relay) std::cout << " (public relay)";
            std::cout << "\n";
            if (host == "0.0.0.0" && public_relay)
                std::cout << "Warning: public relay bound to all interfaces; POST /transactions and "
                             "POST /blocks are rate limited per client. Use TLS and a rate-limiting proxy.\n";
            else if (host == "0.0.0.0" && read_only)
                std::cout << "Warning: bound to all interfaces in read-only mode; use a firewall "
                             "or reverse proxy.\n";
            else if (host == "0.0.0.0")
                std::cout << "Warning: bound to all interfaces with mutation endpoints enabled; "
                             "use --read-only, --public, or a firewall.\n";
            for (const auto& peer : peer_list)
                std::cout << "  peer: " << p2p::normalize_peer_url(peer) << "\n";
            for (const auto& peer : bootstrap_list) std::cout << "  bootstrap: " << peer << "\n";
            server.wait();
        } else if (command == "status") {
            const auto chain = load_or_create(data_path);
            print_status(chain);
        } else if (command == "validate") {
            if (!std::filesystem::exists(data_path)) throw std::runtime_error("chain file does not exist");
            const auto chain = Blockchain::load(data_path);
            std::string error;
            if (!chain.validate_chain(&error)) throw std::runtime_error("chain is invalid: " + error);
            std::cout << "Chain is valid: " << hash_to_string(chain.tip().hash()) << " at height " << chain.height() << "\n";
        } else if (command == "wallet") {
            const auto subcommand = positional(args, 1);
            if (subcommand == "create") {
                const auto passphrase = wallet_passphrase(args);
                const auto seed_text = option(args, "--seed");
                if (has_option(args, "--seed") && seed_text.empty())
                    throw std::invalid_argument("--seed requires a 32-byte hex seed");
                const bool hd = has_option(args, "--hd") || !seed_text.empty();
                if (hd) {
                    auto wallet = seed_text.empty() ? HdWallet::generate() : HdWallet::from_seed_hex(seed_text);
                    wallet.save(wallet_path, passphrase);
                    std::cout << "Created HD wallet: " << wallet_path.string() << "\n";
                    std::cout << "Type: hd (m/44'/82'/0'/0/index)\n";
                    std::cout << "Address: " << wallet.default_address() << "\n";
                    std::cout << "Encrypted: " << (passphrase.empty() ? "no" : "yes") << "\n";
                    std::cout << "Back up the seed with: revocoin wallet seed --wallet " << wallet_path.string() << "\n";
                    if (passphrase.empty())
                        std::cout << "Use --passphrase or REVOCOIN_PASSPHRASE to encrypt a new wallet.\n";
                } else {
                    const auto wallet = Wallet::create();
                    wallet.save(wallet_path, passphrase);
                    std::cout << "Created wallet: " << wallet_path.string() << "\n";
                    std::cout << "Address: " << wallet.address() << "\n";
                    std::cout << "Encrypted: " << (passphrase.empty() ? "no" : "yes") << "\n";
                    if (passphrase.empty())
                        std::cout << "Use --passphrase or REVOCOIN_PASSPHRASE to encrypt a new wallet.\n";
                }
            } else if (subcommand == "info") {
                if (HdWallet::is_hd(wallet_path)) {
                    const auto wallet = HdWallet::load(wallet_path, wallet_passphrase(args));
                    std::cout << "Type: hd\n";
                    std::cout << "Address: " << wallet.address(wallet.next_index()) << "\n";
                    std::cout << "Next receive index: " << wallet.next_index() << "\n";
                    std::cout << "Encrypted: " << (HdWallet::is_encrypted(wallet_path) ? "yes" : "no") << "\n";
                    if (std::filesystem::exists(data_path)) {
                        const auto chain = Blockchain::load(data_path);
                        std::cout << "Balance: " << format_amount(wallet.balance(chain)) << " RVC\n";
                        std::cout << "Spendable: " << format_amount(wallet.spendable_balance(chain)) << " RVC\n";
                        std::cout << "Max single payment (incl. fee): "
                                  << format_amount(max_single_transaction_value(chain, wallet)) << " RVC\n";
                    } else {
                        std::cout << "Balance: 0.00000000 RVC (no chain file yet)\n";
                    }
                } else {
                    const auto wallet = Wallet::load(wallet_path, wallet_passphrase(args));
                    std::cout << "Type: single-key\n";
                    std::cout << "Address: " << wallet.address() << "\n";
                    std::cout << "Encrypted: " << (Wallet::is_encrypted(wallet_path) ? "yes" : "no") << "\n";
                    if (std::filesystem::exists(data_path)) {
                        const auto chain = Blockchain::load(data_path);
                        std::cout << "Balance: " << format_amount(chain.balance(wallet.address())) << " RVC\n";
                        std::cout << "Spendable: " << format_amount(chain.spendable_balance(wallet.address())) << " RVC\n";
                        std::cout << "Max single payment (incl. fee): "
                                  << format_amount(max_single_transaction_value(chain, wallet.address())) << " RVC\n";
                    } else {
                        std::cout << "Balance: 0.00000000 RVC (no chain file yet)\n";
                    }
                }
            } else if (subcommand == "coins" || subcommand == "utxos") {
                if (!std::filesystem::exists(wallet_path))
                    throw std::runtime_error("wallet file does not exist: " + wallet_path.string());
                if (!std::filesystem::exists(data_path))
                    throw std::runtime_error("chain file does not exist; mine first");
                const auto passphrase = wallet_passphrase(args);
                const auto chain = Blockchain::load(data_path);
                WalletAccount account;
                if (HdWallet::is_hd(wallet_path)) {
                    const auto wallet = HdWallet::load(wallet_path, passphrase);
                    auto hd = hd_wallet_coins(chain, wallet);
                    account.type = "hd";
                    account.next_index = hd.next_index;
                    account.addresses = hd.addresses;
                    account.listing = std::move(hd.listing);
                } else {
                    const auto wallet = Wallet::load(wallet_path, passphrase);
                    WalletCoinTarget target;
                    target.address = wallet.address();
                    account.type = "single-key";
                    account.address = wallet.address();
                    account.listing = inspect_wallet_coins(chain, {target});
                }
                if (has_option(args, "--json")) std::cout << wallet_account_json(account);
                else std::cout << format_wallet_account(account, wallet_path.string());
            } else if (subcommand == "encrypt") {
                if (!std::filesystem::exists(wallet_path))
                    throw std::runtime_error("wallet file does not exist: " + wallet_path.string());
                const bool hd = HdWallet::is_hd(wallet_path);
                const bool encrypted = hd ? HdWallet::is_encrypted(wallet_path) : Wallet::is_encrypted(wallet_path);
                if (encrypted) throw std::runtime_error("wallet is already encrypted");
                const auto passphrase = wallet_passphrase(args);
                if (passphrase.empty())
                    throw std::invalid_argument("--passphrase or REVOCOIN_PASSPHRASE is required");
                if (hd) {
                    const auto wallet = HdWallet::load(wallet_path);
                    wallet.save(wallet_path, passphrase);
                    std::cout << "Encrypted HD wallet: " << wallet_path.string() << "\n";
                    std::cout << "Address: " << wallet.default_address() << "\n";
                } else {
                    const auto wallet = Wallet::load(wallet_path);
                    wallet.save(wallet_path, passphrase);
                    std::cout << "Encrypted wallet: " << wallet_path.string() << "\n";
                    std::cout << "Address: " << wallet.address() << "\n";
                }
            } else if (subcommand == "seed") {
                if (!HdWallet::is_hd(wallet_path))
                    throw std::runtime_error("wallet is not an HD wallet; only HD wallets have a seed");
                const auto wallet = HdWallet::load(wallet_path, wallet_passphrase(args));
                std::cout << "Seed: " << wallet.seed_hex() << "\n";
                std::cout << "WARNING: anyone with this seed can spend every derived address. "
                             "Store it offline and never share it.\n";
            } else {
                usage();
                return 1;
            }
        } else if (command == "mine") {
            const auto address = option(args, "--address");
            if (address.empty()) throw std::invalid_argument("--address is required");
            if (!is_valid_address(address)) throw std::invalid_argument("--address is not a valid RevoCoin address");
            const auto count_text = option(args, "--blocks", "1");
            const auto count = std::stoul(count_text);
            if (count > 1'000'000) throw std::invalid_argument("--blocks is out of range");
            const auto node_url = option(args, "--node");
            MiningProgress progress(progress_interval_seconds(args));
            if (!node_url.empty()) {
                const auto interval = std::stoul(option(args, "--interval", "0"));
                if (interval > 86'400) throw std::invalid_argument("--interval is out of range");
                const bool use_local_data =
                    has_option(args, "--data") || std::getenv("REVOCOIN_DATA") != nullptr;
                mine_remote(node_url, address, count, interval,
                            use_local_data ? data_path : std::filesystem::path{}, progress);
            } else {
                if (count == 0)
                    throw std::invalid_argument("--blocks must be positive when mining a local chain; use 0 only with --node");
                auto chain = load_or_create(data_path);
                for (unsigned long i = 0; i < count; ++i) {
                    progress.begin(i + 1, count, static_cast<std::uint64_t>(chain.height()) + 1);
                    const auto block = chain.mine(address, nullptr, [&progress](std::uint64_t tries) {
                        progress.update(tries);
                    });
                    std::cout << "Mined " << block.height << ": " << hash_to_string(block.hash()) << "\n";
                }
                chain.save(data_path);
                std::cout << "Saved chain to " << data_path.string() << " at height " << chain.height() << "\n";
            }
        } else if (command == "send") {
            if (!std::filesystem::exists(data_path)) throw std::runtime_error("chain file does not exist; mine first");
            const auto passphrase = wallet_passphrase(args);
            const auto to = option(args, "--to");
            if (!is_valid_address(to)) throw std::invalid_argument("--to is not a valid RevoCoin address");
            const auto amount = parse_amount(option(args, "--amount"));
            const auto fee = parse_fee(option(args, "--fee", "0"));
            auto chain = Blockchain::load(data_path);
            SignedTransaction transaction;
            std::uint32_t next_receive = 0;
            std::optional<HdWallet> hd_wallet;
            const bool hd = HdWallet::is_hd(wallet_path);
            if (hd) {
                hd_wallet = HdWallet::load(wallet_path, passphrase);
                next_receive = hd_wallet->next_index();
                transaction = create_hd_transaction(chain, *hd_wallet, {{to, amount}}, fee, &next_receive);
            } else {
                const auto wallet = Wallet::load(wallet_path, passphrase);
                transaction = create_transaction(chain, wallet.key(), {{to, amount}}, fee);
            }
            const auto txid = transaction.id();
            std::string error;
            if (!chain.submit_transaction(transaction, &error)) throw std::runtime_error("transaction rejected: " + error);
            if (hd_wallet.has_value()) {
                hd_wallet->set_next_index(next_receive);
                hd_wallet->save(wallet_path, passphrase);
            }
            chain.save(data_path);
            std::cout << "Transaction accepted into the mempool\n";
            std::cout << "  txid:   " << hash_to_string(txid) << "\n";
            std::cout << "  to:     " << to << "\n";
            std::cout << "  amount: " << format_amount(amount) << " RVC\n";
            std::cout << "  fee:    " << format_amount(fee) << " RVC\n";
            if (hd) std::cout << "  next receive index: " << next_receive << "\n";
            std::cout << "Mine a block to confirm it.\n";
        } else if (command == "balance") {
            auto address = positional(args, 1);
            if (address.empty()) address = option(args, "--address");
            if (!is_valid_address(address)) throw std::invalid_argument("a valid address is required");
            const auto chain = load_or_create(data_path);
            std::cout << "Balance:   " << format_amount(chain.balance(address)) << " RVC\n";
            std::cout << "Spendable: " << format_amount(chain.spendable_balance(address)) << " RVC\n";
            std::cout << "Max single payment (incl. fee): "
                      << format_amount(max_single_transaction_value(chain, address)) << " RVC\n";
        } else {
            std::cerr << "Unknown command: " << command << "\n";
            usage();
            return 1;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "revocoin: " << error.what() << "\n";
        return 1;
    }
}
