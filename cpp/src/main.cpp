#include "revocoin/chain.hpp"
#include "revocoin/crypto.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/p2p.hpp"
#include "revocoin/wallet.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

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

Blockchain load_or_create(const std::filesystem::path& path) {
    if (std::filesystem::exists(path)) return Blockchain::load(path);
    return Blockchain();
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
        "RevoCoin 0.4.0 - a Bitcoin-whitepaper style peer-to-peer electronic cash chain\n\n"
        "Usage:\n"
        "  revocoin selftest [--data FILE]\n"
        "  revocoin compat [--secret HEX] [--digest HEX] [--check-signature HEX --check-public-key HEX]\n"
        "  revocoin init [--data FILE]\n"
        "  revocoin start [--port PORT] [--host HOST] [--peer URL]... [--read-only] [--data FILE]\n"
        "  revocoin status [--data FILE]\n"
        "  revocoin validate [--data FILE]\n"
        "  revocoin wallet create [--wallet FILE] [--passphrase TEXT] [--hd] [--seed HEX]\n"
        "  revocoin wallet info [--wallet FILE] [--data FILE] [--passphrase TEXT]\n"
        "  revocoin wallet encrypt [--wallet FILE] [--passphrase TEXT]\n"
        "  revocoin wallet seed [--wallet FILE] [--passphrase TEXT]\n"
        "  revocoin mine --address ADDR [--blocks N] [--data FILE]\n"
        "  revocoin send --wallet FILE --to ADDR --amount RVC [--fee RVC] [--data FILE] [--passphrase TEXT]\n"
        "  revocoin balance ADDR [--data FILE]\n\n"
        "Defaults: --data data/revocoin-chain.dat, --wallet data/wallet.dat\n"
        "HD wallets derive m/44'/82'/0'/0/index and rotate receive addresses.\n"
        "Set REVOCOIN_PASSPHRASE instead of --passphrase to keep it out of the command line.\n";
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
            auto chain = load_or_create(data_path);
            p2p::Server::Options server_options;
            server_options.host = option(args, "--host", "127.0.0.1");
            const auto port = std::stoi(option(args, "--port", "28447"));
            if (port < 0 || port > 65'535) throw std::invalid_argument("--port is out of range");
            server_options.port = port;
            server_options.peers = options(args, "--peer");
            server_options.read_only = has_option(args, "--read-only");
            server_options.on_change = [&chain, &data_path] { chain.save(data_path); };

            p2p::Server server(chain, std::move(server_options));
            std::string error;
            if (!server.start(&error)) throw std::runtime_error(error);
            const auto display_host = option(args, "--host", "127.0.0.1") == "0.0.0.0"
                                          ? "127.0.0.1"
                                          : option(args, "--host", "127.0.0.1");
            std::cout << "RevoCoin node listening on http://" << display_host << ":" << server.port();
            if (has_option(args, "--read-only")) std::cout << " (read-only)";
            std::cout << "\n";
            if (has_option(args, "--host") && option(args, "--host") == "0.0.0.0" &&
                !has_option(args, "--read-only"))
                std::cout << "Warning: bound to all interfaces with mutation endpoints enabled; "
                             "use --read-only or a firewall.\n";
            for (const auto& peer : options(args, "--peer")) std::cout << "  peer: " << peer << "\n";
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
                    } else {
                        std::cout << "Balance: 0.00000000 RVC (no chain file yet)\n";
                    }
                }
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
            if (count == 0 || count > 1'000'000) throw std::invalid_argument("--blocks is out of range");
            auto chain = load_or_create(data_path);
            for (unsigned long i = 0; i < count; ++i) {
                const auto block = chain.mine(address);
                std::cout << "Mined " << block.height << ": " << hash_to_string(block.hash()) << "\n";
            }
            chain.save(data_path);
            std::cout << "Saved chain to " << data_path.string() << " at height " << chain.height() << "\n";
        } else if (command == "send") {
            if (!std::filesystem::exists(data_path)) throw std::runtime_error("chain file does not exist; mine first");
            const auto passphrase = wallet_passphrase(args);
            const auto to = option(args, "--to");
            if (!is_valid_address(to)) throw std::invalid_argument("--to is not a valid RevoCoin address");
            const auto amount = parse_amount(option(args, "--amount"));
            const auto fee = option(args, "--fee", "0").empty() ? 0 : parse_amount(option(args, "--fee", "0"));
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
