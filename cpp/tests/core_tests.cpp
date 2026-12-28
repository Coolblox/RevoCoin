#include "revocoin/chain.hpp"
#include "revocoin/crypto.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/market.hpp"
#include "revocoin/p2p.hpp"
#include "revocoin/payment_uri.hpp"
#include "revocoin/remote_mine.hpp"
#include "revocoin/wallet.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

using namespace revocoin;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Function>
void test(const std::string& name, Function function) {
    try {
        function();
        std::cout << "ok   " << name << "\n";
    } catch (const std::exception& exception) {
        std::cout << "FAIL " << name << ": " << exception.what() << "\n";
        throw;
    }
}

// Local proof-of-work check for tests that must re-mine a tampered block.  The
// production helper is private to chain.cpp; this mirrors the compact-target
// comparison for the easy limit used by short test chains.
bool meets_bits(const Hash256& hash, std::uint32_t bits) {
    const auto exponent = bits >> 24;
    const auto mantissa = bits & 0x007fffffu;
    if (exponent < 3 || exponent > 32) return false;
    std::array<std::uint8_t, 32> target{};
    const auto offset = static_cast<std::size_t>(exponent - 3);
    target[offset] = static_cast<std::uint8_t>(mantissa & 0xff);
    if (offset + 1 < target.size())
        target[offset + 1] = static_cast<std::uint8_t>((mantissa >> 8) & 0xff);
    if (offset + 2 < target.size())
        target[offset + 2] = static_cast<std::uint8_t>((mantissa >> 16) & 0xff);
    for (int i = 31; i >= 0; --i) {
        const auto index = static_cast<std::size_t>(i);
        if (hash[index] < target[index]) return true;
        if (hash[index] > target[index]) return false;
    }
    return true;
}

std::filesystem::path policy_test_path() {
    return std::filesystem::temp_directory_path() / "revocoin-mempool-policy-test.dat";
}

Blockchain load_with_policy(const Blockchain& chain, MempoolPolicy policy = {}) {
    const auto path = policy_test_path();
    chain.save(path);
    try {
        auto loaded = Blockchain::load(path, policy);
        std::filesystem::remove(path);
        return loaded;
    } catch (...) {
        std::filesystem::remove(path);
        throw;
    }
}

SignedTransaction make_transaction(
    const KeyPair& wallet,
    const std::vector<std::pair<OutPoint, std::int64_t>>& inputs,
    const std::vector<std::pair<std::string, std::int64_t>>& outputs) {
    SignedTransaction transaction;
    transaction.version = 1;
    transaction.lock_time = 0;
    for (const auto& [outpoint, amount] : inputs) {
        (void)amount;
        TxIn input;
        input.previous_output = outpoint;
        input.public_key.assign(wallet.public_key().begin(), wallet.public_key().end());
        transaction.inputs.push_back(std::move(input));
    }
    for (const auto& [address, amount] : outputs) {
        const auto decoded = decode_address(address);
        if (!decoded.has_value()) throw std::runtime_error("invalid test destination address");
        transaction.outputs.push_back(TxOut{amount, *decoded});
    }
    for (std::size_t i = 0; i < transaction.inputs.size(); ++i)
        transaction.inputs[i].signature = wallet.sign(transaction.signature_hash(i));
    return transaction;
}

SignedTransaction make_payment(const KeyPair& wallet, const OutPoint& outpoint, std::int64_t input_amount,
                               const std::string& recipient, std::int64_t amount, std::int64_t fee) {
    require(amount >= 0 && fee >= 0 && amount + fee <= input_amount, "invalid test payment");
    std::vector<std::pair<std::string, std::int64_t>> outputs{{recipient, amount}};
    const auto change = input_amount - amount - fee;
    if (change > 0) outputs.push_back({wallet.address(), change});
    return make_transaction(wallet, {{outpoint, input_amount}}, outputs);
}

struct PolicyFixture {
    KeyPair alice;
    Blockchain chain;
};

// 100 blocks mature the first coinbase (50 RVC) at the next block.  Spending
// it in block 101 produces distinct smaller coins, while block 2's coinbase
// reward becomes mature, giving eight spendable coins of different sizes.
const PolicyFixture& policy_fixture() {
    static const PolicyFixture fixture = [] {
        PolicyFixture value{KeyPair::generate(), Blockchain()};
        for (int i = 0; i < 100; ++i) value.chain.mine(value.alice.address());
        std::vector<Payment> payments;
        for (int amount = 1; amount <= 6; ++amount) payments.push_back({value.alice.address(), amount * COIN});
        const auto split = create_transaction(value.chain, value.alice, payments, 1000);
        std::string error;
        if (!value.chain.submit_transaction(split, &error))
            throw std::runtime_error("fixture split rejected: " + error);
        value.chain.mine(value.alice.address());
        return value;
    }();
    return fixture;
}

void crypto_vectors() {
    require(hex(hash256(std::span<const std::uint8_t>{})) ==
                "5df6e0e2761359d30a8275058e299fcc0381534545f55cf43e41983f5d4c9456",
            "SHA256d vector");
    require(hex(hash160(std::span<const std::uint8_t>{})) == "b472a266d0bd89c13706a4132ccfb16f7c3b9fcb",
            "HASH160 vector");
    const auto key = KeyPair::generate();
    const auto digest = hash256(std::span<const std::uint8_t>{});
    const auto signature = key.sign(digest);
    require(KeyPair::verify(key.public_key(), digest, signature), "valid signature rejected");
    auto changed = digest;
    changed[0] ^= 1;
    require(!KeyPair::verify(key.public_key(), changed, signature), "signature verified against a different digest");
    require(is_valid_address(key.address()), "generated address is invalid");
    const auto decoded = decode_address(key.address());
    require(decoded.has_value() && *decoded == key.pubkey_hash(), "address does not decode to its public key hash");
    auto bad_address = key.address();
    bad_address.back() = bad_address.back() == '1' ? '2' : '1';
    require(!decode_address(bad_address).has_value(), "checksum accepted a corrupted address");
    require(!decode_address("not-an-address").has_value(), "garbage accepted as an address");

    std::array<std::uint8_t, 20> hmac_key{};
    hmac_key.fill(0x0b);
    const std::string hmac_data = "Hi There";
    require(hex(hmac_sha512(hmac_key, std::span<const std::uint8_t>(
                                             reinterpret_cast<const std::uint8_t*>(hmac_data.data()),
                                             hmac_data.size()))) ==
                "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cde"
                "daa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854",
            "HMAC-SHA512 vector");
}

void amount_roundtrip() {
    require(parse_amount("50") == 50 * COIN, "integer amount");
    require(parse_amount("0.00000001") == 1, "one atomic unit");
    require(parse_amount("21000000") == MAX_MONEY, "maximum amount");
    require(format_amount(parse_amount("12.34567890")) == "12.34567890", "amount formatting");
    require(parse_fee("0") == 0 && parse_fee("0.0") == 0 && parse_fee("  ") == 0, "zero fee");
    require(parse_fee("0.001") == parse_amount("0.001"), "positive fee");
    bool rejected = false;
    try {
        parse_amount("-1");
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "negative amount accepted");
    rejected = false;
    try {
        parse_amount("1.000000001");
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "sub-atomic amount accepted");
}

void subsidy_schedule() {
    require(Blockchain::subsidy(0) == 50 * COIN, "initial subsidy");
    require(Blockchain::subsidy(HALVING_INTERVAL - 1) == 50 * COIN, "pre-halving subsidy");
    require(Blockchain::subsidy(HALVING_INTERVAL) == 25 * COIN, "first halving");
    require(Blockchain::subsidy(HALVING_INTERVAL * 2) == 12 * COIN + COIN / 2, "second halving");
    require(Blockchain::subsidy(HALVING_INTERVAL * 40) == 0, "subsidy eventually reaches zero");
    std::int64_t supply = 0;
    for (std::uint32_t height = 0; height < HALVING_INTERVAL * 64; ++height) supply += Blockchain::subsidy(height);
    require(supply <= MAX_MONEY, "subsidy exceeds the cap");
    require(supply > MAX_MONEY - 1'000 * COIN, "subsidy total is unexpectedly low");
}

void genesis_is_pinned() {
    require(hash_to_string(Blockchain::genesis_hash()) ==
                "00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0",
            "genesis hash changed");
    const Blockchain chain;
    require(chain.height() == 0, "new chain has the wrong height");
    require(chain.utxos().empty(), "genesis created spendable coins");
}

void mining_and_maturity() {
    const auto alice = KeyPair::generate();
    Blockchain chain;
    const auto block = chain.mine(alice.address());
    require(block.height == 1, "wrong mined height");
    require(chain.height() == 1, "wrong chain height");
    require(chain.balance(alice.address()) == INITIAL_SUBSIDY, "mining reward missing");
    require(chain.spendable_balance(alice.address()) == 0, "coinbase was immediately spendable");
    std::string error;
    require(chain.validate_chain(&error), "mined chain is invalid: " + error);
}

void spending_fees_and_persistence() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    require(chain.spendable_balance(alice.address()) > 0, "mature coinbase was not spendable");

    const auto transaction = create_transaction(chain, alice, {{bob.address(), 10 * COIN}}, COIN / 1000);
    require(transaction.inputs.size() > 0, "transaction has no inputs");
    for (std::size_t i = 0; i < transaction.inputs.size(); ++i)
        require(KeyPair::verify(transaction.inputs[i].public_key, transaction.signature_hash(i),
                                transaction.inputs[i].signature),
                "transaction signature does not verify");

    std::string error;
    require(chain.submit_transaction(transaction, &error), "valid transaction rejected: " + error);
    require(chain.mempool().size() == 1, "mempool did not accept the transaction");
    chain.mine(alice.address());
    require(chain.mempool().empty(), "confirmed transaction stayed in the mempool");
    require(chain.balance(bob.address()) == 10 * COIN, "payment missing");
    require(chain.total_unspent() == 102 * INITIAL_SUBSIDY, "fees were created or destroyed");

    const auto temporary = std::filesystem::temp_directory_path() / "revocoin-core-test.dat";
    chain.save(temporary);
    const auto loaded = Blockchain::load(temporary);
    std::filesystem::remove(temporary);
    require(loaded.height() == chain.height(), "loaded chain height differs");
    require(loaded.tip().hash() == chain.tip().hash(), "loaded chain tip differs");
    require(loaded.balance(bob.address()) == 10 * COIN, "loaded chain balance differs");
    require(loaded.validate_chain(&error), "loaded chain is invalid: " + error);
}

void rejects_bad_transactions() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    const auto transaction = create_transaction(chain, alice, {{bob.address(), COIN}}, 0);
    std::string error;

    auto bad_signature = transaction;
    bad_signature.inputs.front().signature.front() ^= 0x01;
    require(!chain.submit_transaction(bad_signature, &error), "bad signature entered the mempool");

    auto wrong_key = transaction;
    wrong_key.inputs.front().public_key.assign(bob.public_key().begin(), bob.public_key().end());
    require(!chain.submit_transaction(wrong_key, &error), "input with the wrong public key entered the mempool");

    require(chain.submit_transaction(transaction, &error), "valid transaction rejected: " + error);
    // Lowering the fee by one atom cannot replace the pending payment.
    auto double_spend = transaction;
    double_spend.outputs.front().amount += 1;
    for (std::size_t i = 0; i < double_spend.inputs.size(); ++i)
        double_spend.inputs[i].signature = alice.sign(double_spend.signature_hash(i));
    require(!chain.submit_transaction(double_spend, &error), "double spend with no fee bump entered the mempool");

    auto locked = transaction;
    locked.lock_time = chain.height() + 10;
    for (std::size_t i = 0; i < locked.inputs.size(); ++i)
        locked.inputs[i].signature = alice.sign(locked.signature_hash(i));
    require(!chain.submit_transaction(locked, &error), "non-final transaction entered the mempool");
}

void block_acceptance() {
    const auto alice = KeyPair::generate();
    Blockchain base;
    Blockchain left = base;
    Blockchain right = base;
    const auto first = left.mine(alice.address());
    require(base.accept_block(first, nullptr), "valid block was rejected");
    require(base.accept_block(first, nullptr), "a known block should be idempotent");
    require(base.height() == 1, "duplicate block changed the height");
    std::string error;
    const auto competing = right.mine(alice.address());
    require(base.accept_block(competing, &error), "valid competing block was not stored as a side branch");
    require(base.height() == 1, "equal-work side branch replaced the active tip");
    require(base.tip().hash() == first.hash(), "equal-work side branch changed the tip");

    auto bad_pow = first;
    ++bad_pow.header.nonce;
    // A nonce that happened to still satisfy the target is extremely unlikely;
    // try a few neighbours to make the test deterministic enough.
    for (int i = 0; i < 8; ++i) {
        Blockchain copy;
        if (!copy.accept_block(bad_pow, &error)) return;
        ++bad_pow.header.nonce;
    }
    throw std::runtime_error("tampered proof-of-work was accepted");
}

void fork_choice_reorganization() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();

    Blockchain left;
    left.mine(alice.address());
    left.mine(alice.address());

    Blockchain right;
    right.mine(bob.address());
    right.mine(bob.address());
    right.mine(bob.address());

    require(left.height() == 2 && right.height() == 3, "unexpected branch heights");
    require(left.balance(alice.address()) == 2 * INITIAL_SUBSIDY, "left branch balance changed");

    // The first two competing blocks have equal cumulative work, so they are
    // stored but do not replace the active chain.
    std::string error;
    require(left.accept_block(right.chain()[1], &error), "side block 1 was rejected: " + error);
    require(left.accept_block(right.chain()[2], &error), "side block 2 was rejected: " + error);
    require(left.height() == 2, "equal-work branch reorganized too early");
    require(left.tip().header.previous_hash != right.chain()[2].hash(), "left tip unexpectedly moved");

    // The third block has more work and must trigger a full reorganization.
    require(left.accept_block(right.chain()[3], &error), "most-work block was rejected: " + error);
    require(left.height() == 3, "branch with more work did not win");
    require(left.tip().hash() == right.tip().hash(), "reorganized tip does not match the winning branch");
    require(left.balance(bob.address()) == 3 * INITIAL_SUBSIDY, "winner's UTXOs are missing");
    require(left.balance(alice.address()) == 0, "losing branch UTXOs were not removed");
    require(left.validate_chain(), "reorganized chain failed full validation");

    // Extending the winner on either node converges on the same tip.
    left.mine(bob.address());
    require(right.accept_block(left.tip(), &error), "extended winning block was rejected: " + error);
    require(right.height() == 4, "extended winning branch has the wrong height");
    require(right.tip().hash() == left.tip().hash(), "nodes did not converge after extension");
    require(right.balance(bob.address()) == 4 * INITIAL_SUBSIDY, "extended branch balance is wrong");
    require(right.validate_chain(), "extended winning chain failed validation");

    // An unknown parent is an orphan, not a new chain.
    auto orphan = left.chain()[4];
    orphan.header.previous_hash.fill(0x42);
    orphan.height = 9;
    Blockchain rejected;
    require(!rejected.accept_block(orphan, &error), "orphan block was accepted");
}

void javascript_compatibility_vector() {
    const auto key = KeyPair::from_secret_hex("0000000000000000000000000000000000000000000000000000000000000001");
    require(key.has_value(), "fixed secret key is invalid");
    require(hex(key->public_key()) == "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798",
            "fixed public key changed");
    require(key->address() == "aBPjJ4LEarrcCrd6EBRTb8jVjUZuHQFVnD", "fixed address changed");

    const Hash256 digest{};
    const auto signature = key->sign(digest);
    require(hex(signature) ==
                "3045022100a0b37f8fba683cc68f6574cd43b39f0343a50008bf6ccea9d13231d9e7e2e1e4"
                "022011edc8d307254296264aebfc3dc76cd8b668373a072fd64665b50000e9fcce52",
            "deterministic signature vector changed");
    require(KeyPair::verify(key->public_key(), digest, signature), "fixed signature does not verify");

    SignedTransaction transaction;
    transaction.version = 1;
    transaction.lock_time = 7;
    TxIn input;
    input.previous_output.txid.fill(0x11);
    input.previous_output.index = 3;
    input.public_key.assign(key->public_key().begin(), key->public_key().end());
    transaction.inputs.push_back(input);
    const auto destination = decode_address(key->address());
    require(destination.has_value(), "fixed destination address is invalid");
    transaction.outputs.push_back(TxOut{1'234'567, *destination});
    transaction.outputs.push_back(TxOut{2'000'000, PubKeyHash{}});
    require(hash_to_string(transaction.signature_hash(0)) ==
                "83629f0c3511dc15cebf8a014410b4ff5b571b5a3c857797644d9bb1edadfddf",
            "signature hash vector changed");
    require(hash_to_string(transaction.id()) ==
                "6319250ed75b7ee4f9702051ba2217ebdeeb0cf6427f9e7d2ad5b4cc01f5eb96",
            "unsigned transaction id vector changed");
    transaction.inputs[0].signature = key->sign(transaction.signature_hash(0));
    require(hex(transaction.inputs[0].signature) ==
                "3045022100b397b6139b418c20d498512a5bdbaf2af4a8a97bb07506b214f0920651f7e768"
                "02201e3ea13127a523d2c515dc91c0c289837663a5275076923c902073137d2ed468",
            "transaction signature vector changed");
    require(hash_to_string(transaction.id()) ==
                "c11e0c59140db55c721ab052622fc85f0371dd7c1e620c42e6361c50b55d1776",
            "signed transaction id vector changed");
}

void wallet_file_roundtrip() {
    const auto path = std::filesystem::temp_directory_path() / "revocoin-wallet-test.dat";
    const auto wallet = Wallet::create();
    wallet.save(path);
    require(!Wallet::is_encrypted(path), "plaintext wallet was reported as encrypted");
    const auto loaded = Wallet::load(path);
    std::filesystem::remove(path);
    require(loaded.address() == wallet.address(), "wallet address changed after reload");
    require(loaded.key().secret_hex() == wallet.key().secret_hex(), "wallet secret changed after reload");
}

void encrypted_wallet_roundtrip() {
    const auto path = std::filesystem::temp_directory_path() / "revocoin-wallet-encrypted-test.dat";
    const auto wallet = Wallet::create();
    const std::string passphrase = "correct horse battery staple";
    wallet.save(path, passphrase);
    require(Wallet::is_encrypted(path), "encrypted wallet was not recognized");

    {
        std::ifstream stream(path, std::ios::binary);
        const std::string contents((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        require(contents.find(wallet.key().secret_hex()) == std::string::npos,
                "encrypted wallet contains the plaintext secret");
        require(contents.find("ciphertext=") != std::string::npos, "encrypted wallet has no ciphertext");
    }

    bool rejected = false;
    try {
        Wallet::load(path);
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "encrypted wallet loaded without a passphrase");

    const auto loaded = Wallet::load(path, passphrase);
    require(loaded.address() == wallet.address(), "encrypted wallet address changed after reload");
    require(loaded.key().secret_hex() == wallet.key().secret_hex(), "encrypted wallet secret changed after reload");

    rejected = false;
    try {
        Wallet::load(path, "wrong passphrase");
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "wrong passphrase accepted");

    std::string contents;
    {
        std::ifstream stream(path, std::ios::binary);
        contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
    const auto marker = contents.find("ciphertext=");
    require(marker != std::string::npos, "encrypted wallet ciphertext disappeared");
    const auto first_digit = marker + std::string("ciphertext=").size();
    contents[first_digit] = contents[first_digit] == '0' ? '1' : '0';
    {
        std::ofstream stream(path, std::ios::trunc | std::ios::binary);
        stream << contents;
    }
    rejected = false;
    try {
        Wallet::load(path, passphrase);
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "tampered wallet was accepted");
    std::filesystem::remove(path);
}

void hd_derivation_vectors() {
    // Fixed vector produced by src/hd.js for the same seed.  A change here
    // means the C++ and JavaScript implementations no longer derive the same
    // keys.
    const auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    require(wallet.address(0) == "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY", "HD address 0 vector changed");
    require(wallet.address(1) == "aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi", "HD address 1 vector changed");
    require(wallet.address(2) == "aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU", "HD address 2 vector changed");
    require(hex(wallet.derive(0).public_key()) ==
                "035af2c1e1c9ae42d618a6ec5a95287576aff5ad844a67ce536d742a67d94f2b9d",
            "HD public key vector changed");
    require(wallet.derive_path(DEFAULT_HD_PATH).address() == wallet.address(0),
            "default HD path does not match receive index 0");
}

void hd_wallet_roundtrip() {
    const auto path = std::filesystem::temp_directory_path() / "revocoin-hd-wallet-test.dat";
    const std::string passphrase = "hd wallet passphrase";
    auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    wallet.set_next_index(3);
    wallet.save(path, passphrase);

    require(HdWallet::is_hd(path), "HD wallet header not recognized");
    require(HdWallet::is_encrypted(path), "encrypted HD wallet not recognized");
    {
        std::ifstream stream(path, std::ios::binary);
        const std::string contents((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        require(contents.find(wallet.seed_hex()) == std::string::npos,
                "encrypted HD wallet contains the plaintext seed");
        require(contents.find("ciphertext=") != std::string::npos, "encrypted HD wallet has no ciphertext");
    }

    bool rejected = false;
    try {
        HdWallet::load(path);
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "encrypted HD wallet loaded without a passphrase");

    rejected = false;
    try {
        HdWallet::load(path, "wrong passphrase");
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "wrong HD passphrase accepted");

    const auto loaded = HdWallet::load(path, passphrase);
    require(loaded.default_address() == wallet.default_address(), "HD wallet address changed after reload");
    require(loaded.next_index() == 3, "HD wallet receive index changed after reload");
    require(loaded.seed_hex() == wallet.seed_hex(), "HD wallet seed changed after reload");

    std::string contents;
    {
        std::ifstream stream(path, std::ios::binary);
        contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
    const auto marker = contents.find("ciphertext=");
    require(marker != std::string::npos, "HD wallet ciphertext disappeared");
    const auto first_digit = marker + std::string("ciphertext=").size();
    contents[first_digit] = contents[first_digit] == '0' ? '1' : '0';
    {
        std::ofstream stream(path, std::ios::trunc | std::ios::binary);
        stream << contents;
    }
    rejected = false;
    try {
        HdWallet::load(path, passphrase);
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "tampered HD wallet was accepted");

    wallet.save(path);
    require(!HdWallet::is_encrypted(path), "plaintext HD wallet reported as encrypted");
    const auto plaintext = HdWallet::load(path);
    require(plaintext.default_address() == wallet.default_address(), "plaintext HD wallet address changed");
    std::filesystem::remove(path);
}

void hd_payment_across_addresses() {
    auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    wallet.set_next_index(2);

    Blockchain chain;
    for (int block = 0; block < 101; ++block) chain.mine(wallet.address(0));
    for (int block = 0; block < 201; ++block) chain.mine(wallet.address(1));

    const auto bob = KeyPair::generate();
    std::uint32_t next = wallet.next_index();
    const auto transaction = create_hd_transaction(
        chain, wallet, {{bob.address(), 6000 * COIN}}, parse_amount("0.001"), &next);
    require(next == 3, "HD change address did not advance the receive index");
    require(transaction.inputs.size() > 101, "HD payment did not select coins across addresses");

    std::set<std::string> allowed;
    for (std::uint32_t index = 0; index < 3; ++index) allowed.insert(hex(wallet.derive(index).public_key()));
    std::set<std::string> used;
    for (const auto& input : transaction.inputs) {
        require(allowed.contains(hex(input.public_key)), "HD input used a key outside the receive chain");
        used.insert(hex(input.public_key));
    }
    require(used.size() >= 2, "HD payment did not spend across derived addresses");

    std::string error;
    require(chain.submit_transaction(transaction, &error), "HD transaction rejected: " + error);
    chain.mine(wallet.address(0));

    require(chain.balance(bob.address()) == 6000 * COIN, "HD payment did not reach the destination");
    require(chain.balance(wallet.address(2)) == 4'999'900'000LL, "HD change did not land on the next address");
    require(chain.validate_chain(&error), "chain invalid after HD payment: " + error);
}

void expect_error(auto&& action, const std::string& expected) {
    bool rejected = false;
    std::string message;
    try {
        action();
    } catch (const std::exception& exception) {
        rejected = true;
        message = exception.what();
    }
    require(rejected, "expected rejection: " + expected);
    require(message == expected, "unexpected error: " + message);
}

void pending_spends_leave_spendable() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    require(chain.balance(alice.address()) == 101 * INITIAL_SUBSIDY, "wrong starting balance");
    require(chain.spendable_balance(alice.address()) == 2 * INITIAL_SUBSIDY, "wrong starting spendable balance");
    require(chain.spendable_coins(alice.address()).size() == 2, "expected two mature coinbase coins");

    const auto first = create_transaction(chain, alice, {{bob.address(), 10 * COIN}}, 100'000);
    std::string error;
    require(chain.submit_transaction(first, &error), "first pending payment rejected: " + error);
    require(first.inputs.size() == 1, "first payment should use one coin");
    require(chain.balance(alice.address()) == 101 * INITIAL_SUBSIDY, "pending spend changed confirmed balance");
    require(chain.spendable_balance(alice.address()) == INITIAL_SUBSIDY, "pending spend did not lock its input");
    require(chain.spendable_coins(alice.address()).size() == 1, "pending input stayed in coin selection");
    require(!(chain.spendable_coins(alice.address()).front().first == first.inputs.front().previous_output),
            "pending output was offered for selection again");

    expect_error([&] {
        (void)create_transaction(chain, alice, {{bob.address(), 60 * COIN}}, 100'000);
    }, "not enough spendable balance: 50.00000000 RVC is spendable (coinbase rewards mature after 100 "
       "blocks and pending payments lock their inputs)");

    const auto second = create_transaction(chain, alice, {{bob.address(), 20 * COIN}}, 200'000);
    require(second.inputs.size() == 1, "second payment should use the remaining coin");
    require(!(second.inputs.front().previous_output == first.inputs.front().previous_output),
            "second payment reused the pending input");
    require(chain.submit_transaction(second, &error), "second pending payment rejected: " + error);
    require(chain.spendable_balance(alice.address()) == 0, "pending spends left spendable coins");
    require(chain.spendable_coins(alice.address()).empty(), "pending spends left selectable coins");
    expect_error([&] {
        (void)create_transaction(chain, alice, {{bob.address(), COIN}}, 0);
    }, "not enough spendable balance: 0.00000000 RVC is spendable (coinbase rewards mature after 100 "
       "blocks and pending payments lock their inputs)");

    const auto block = chain.mine(alice.address());
    require(block.transactions.size() == 3, "mined block did not include both pending payments");
    require(chain.mempool().empty(), "confirmed payments stayed in the mempool");
    require(chain.balance(bob.address()) == 30 * COIN, "payments did not reach the destination");
    require(chain.balance(alice.address()) == 5070 * COIN, "wallet balance after confirmation is wrong");
    require(chain.spendable_balance(alice.address()) == 11'999'700'000LL,
            "spendable balance after confirmation is wrong");
    require(chain.validate_chain(&error), "chain invalid after pending spends confirmed: " + error);
}

void transaction_selection_respects_size_limit() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    require(max_transaction_inputs(2) == 670, "unexpected input cap for two outputs");
    require(max_transaction_inputs(MAX_TX_OUTPUTS + 1) == 0, "too many outputs should leave no room for inputs");

    std::vector<Payment> split;
    split.reserve(671);
    for (int i = 0; i < 671; ++i) split.push_back({alice.address(), COIN / 100});
    const auto split_transaction = create_transaction(chain, alice, split, 1000);
    require(split_transaction.outputs.size() == 672, "split transaction outputs are wrong");
    require(split_transaction.serialized_size() <= MAX_TX_BYTES, "split transaction exceeds the byte limit");
    std::string error;
    require(chain.submit_transaction(split_transaction, &error), "split transaction rejected: " + error);
    chain.mine(alice.address());

    require(chain.spendable_balance(alice.address()) == 14'999'999'000LL, "wrong spendable total after split");
    require(chain.spendable_coins(alice.address()).size() == 674, "wrong coin count after split");
    require(max_single_transaction_value(chain, alice.address()) == 14'995'999'000LL,
            "wrong size-capped single payment maximum");

    expect_error([&] {
        (void)create_transaction(chain, alice, {{bob.address(), parse_amount("149.96")}}, 1000);
    }, "transaction is too large: this payment needs more coins than fit in one transaction (maximum "
       "149.95999000 RVC including fee; send a smaller amount)");
    expect_error([&] {
        (void)create_transaction(chain, alice, {{bob.address(), parse_amount("150")}}, 1000);
    }, "not enough spendable balance: 149.99999000 RVC is spendable (coinbase rewards mature after 100 "
       "blocks and pending payments lock their inputs)");

    const auto maximum = create_transaction(chain, alice, {{bob.address(), parse_amount("149.95998")}}, 1000);
    require(maximum.inputs.size() == 670, "maximum payment did not use the full input budget");
    require(maximum.outputs.size() == 1, "maximum payment should not need change");
    require(maximum.serialized_size() <= MAX_TX_BYTES, "maximum transaction exceeds the byte limit");
    require(chain.submit_transaction(maximum, &error), "maximum payment rejected: " + error);
    require(chain.mempool().size() == 1, "maximum payment did not enter the mempool");
}

void hd_pending_spends_leave_spendable() {
    auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const auto receive = wallet.address(0);
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(receive);
    require(wallet.balance(chain) == 101 * INITIAL_SUBSIDY, "wrong HD starting balance");
    require(wallet.spendable_balance(chain) == 2 * INITIAL_SUBSIDY, "wrong HD starting spendable balance");

    std::uint32_t next = wallet.next_index();
    const auto first = create_hd_transaction(chain, wallet, {{bob.address(), 10 * COIN}}, 100'000, &next);
    require(next == 1, "HD change did not advance the receive index");
    std::string error;
    require(chain.submit_transaction(first, &error), "first pending HD payment rejected: " + error);
    wallet.set_next_index(next);
    require(wallet.balance(chain) == 101 * INITIAL_SUBSIDY, "pending HD spend changed confirmed balance");
    require(wallet.spendable_balance(chain) == INITIAL_SUBSIDY, "pending HD spend did not lock its input");
    require(max_single_transaction_value(chain, wallet) == INITIAL_SUBSIDY,
            "HD single-payment maximum ignored the pending lock");

    expect_error([&] {
        (void)create_hd_transaction(chain, wallet, {{bob.address(), 60 * COIN}}, 100'000, &next);
    }, "not enough spendable balance: 50.00000000 RVC is spendable (coinbase rewards mature after 100 "
       "blocks and pending payments lock their inputs)");

    const auto second = create_hd_transaction(chain, wallet, {{bob.address(), 20 * COIN}}, 200'000, &next);
    require(next == 2, "second HD change did not advance the receive index");
    require(first.inputs.size() == 1 && second.inputs.size() == 1, "HD payments should use one coin each");
    require(!(second.inputs.front().previous_output == first.inputs.front().previous_output),
            "second HD payment reused the pending input");
    require(chain.submit_transaction(second, &error), "second pending HD payment rejected: " + error);
    wallet.set_next_index(next);
    require(wallet.spendable_balance(chain) == 0, "pending HD spends left spendable coins");
    require(max_single_transaction_value(chain, wallet) == 0, "pending HD spends left a payment maximum");

    const auto block = chain.mine(receive);
    require(block.transactions.size() == 3, "mined block did not include both HD payments");
    require(chain.mempool().empty(), "confirmed HD payments stayed in the mempool");
    require(chain.balance(bob.address()) == 30 * COIN, "HD payments did not reach the destination");
    require(chain.balance(wallet.address(1)) == 2'999'800'000LL, "HD change did not land on index 1");
    require(wallet.balance(chain) == 5070 * COIN, "HD wallet balance after confirmation is wrong");
    require(wallet.spendable_balance(chain) == 11'999'700'000LL,
            "HD spendable balance after confirmation is wrong");
    require(max_single_transaction_value(chain, wallet) == 11'999'700'000LL,
            "HD single-payment maximum after confirmation is wrong");
    require(chain.validate_chain(&error), "chain invalid after HD payments confirmed: " + error);
}

void hd_transaction_selection_respects_size_limit() {
    auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const auto receive = wallet.address(0);
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(receive);

    std::vector<Payment> split;
    split.reserve(671);
    for (int i = 0; i < 671; ++i) split.push_back({receive, COIN / 100});
    std::uint32_t next = wallet.next_index();
    const auto split_transaction = create_hd_transaction(chain, wallet, split, 1000, &next);
    require(next == 1, "split HD payment did not advance the receive index");
    require(split_transaction.outputs.size() == 672, "HD split outputs are wrong");
    require(split_transaction.serialized_size() <= MAX_TX_BYTES, "HD split transaction exceeds the byte limit");
    std::string error;
    require(chain.submit_transaction(split_transaction, &error), "HD split transaction rejected: " + error);
    wallet.set_next_index(next);
    chain.mine(receive);

    require(wallet.spendable_balance(chain) == 14'999'999'000LL, "wrong HD spendable total after split");
    require(max_single_transaction_value(chain, wallet) == 14'995'999'000LL,
            "wrong size-capped HD single payment maximum");

    expect_error([&] {
        std::uint32_t probe = wallet.next_index();
        (void)create_hd_transaction(chain, wallet, {{bob.address(), parse_amount("149.96")}}, 1000, &probe);
    }, "transaction is too large: this payment needs more coins than fit in one transaction (maximum "
       "149.95999000 RVC including fee; send a smaller amount)");
    expect_error([&] {
        std::uint32_t probe = wallet.next_index();
        (void)create_hd_transaction(chain, wallet, {{bob.address(), parse_amount("150")}}, 1000, &probe);
    }, "not enough spendable balance: 149.99999000 RVC is spendable (coinbase rewards mature after 100 "
       "blocks and pending payments lock their inputs)");

    std::uint32_t max_next = wallet.next_index();
    const auto maximum = create_hd_transaction(
        chain, wallet, {{bob.address(), parse_amount("149.95998")}}, 1000, &max_next);
    require(maximum.inputs.size() == 670, "maximum HD payment did not use the full input budget");
    require(maximum.outputs.size() == 1, "maximum HD payment should not need change");
    require(max_next == wallet.next_index(), "payment without change advanced the receive index");
    require(maximum.serialized_size() <= MAX_TX_BYTES, "maximum HD transaction exceeds the byte limit");
    require(chain.submit_transaction(maximum, &error), "maximum HD payment rejected: " + error);
    require(chain.mempool().size() == 1, "maximum HD payment did not enter the mempool");
}

void wallet_coin_inspection() {
    auto wallet = HdWallet::from_seed_hex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const auto receive = wallet.address(0);
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(receive);

    const auto single = inspect_wallet_coins(chain, {WalletCoinTarget{receive, std::nullopt, {}}});
    require(single.height == 101, "wrong coin listing height");
    require(single.coins.size() == 101, "wrong confirmed coin count");
    require(single.summary.coin_count == 101, "wrong coin count in summary");
    require(single.summary.balance == 101 * INITIAL_SUBSIDY, "wrong inspected balance");
    require(single.summary.spendable == 2 * INITIAL_SUBSIDY, "wrong inspected spendable balance");
    require(single.summary.pending_spent == 0, "unexpected pending-spent total");
    require(single.summary.immature == 99 * INITIAL_SUBSIDY, "wrong inspected immature total");
    require(wallet_coin_state_name(WalletCoinState::Spendable) == std::string("spendable"), "spendable state name");
    require(wallet_coin_state_name(WalletCoinState::PendingSpent) == std::string("pending-spent"),
            "pending-spent state name");
    require(wallet_coin_state_name(WalletCoinState::Immature) == std::string("immature"), "immature state name");

    const auto& first = single.coins.front();
    require(first.state == WalletCoinState::Spendable && first.amount == 50 * COIN && first.coinbase,
            "first coin should be a mature coinbase reward");
    require(first.height == 2 && first.confirmations == 100, "first coin height or confirmations wrong");
    require(!first.matures_at.has_value() && !first.address_index.has_value(),
            "single-key spendable coin has HD or maturity metadata");
    require(first.address == receive && first.outpoint.index == 0, "first coin address or output index wrong");
    const auto& second = single.coins[1];
    require(second.state == WalletCoinState::Spendable && second.height == 1 && second.confirmations == 101,
            "second coin should be the older spendable reward");
    for (std::size_t i = 2; i < single.coins.size(); ++i) {
        const auto& coin = single.coins[i];
        require(coin.state == WalletCoinState::Immature, "immature coin was not classified immature");
        require(coin.height == static_cast<std::uint32_t>(103 - i), "immature coins are not sorted by height");
        require(coin.confirmations == single.height - coin.height + 1, "immature confirmations wrong");
        require(coin.matures_at.has_value() && *coin.matures_at == coin.height + COINBASE_MATURITY,
                "immature coin lacks its maturity height");
    }

    const std::vector<WalletCoinTarget> bob_target = {WalletCoinTarget{bob.address(), std::nullopt, {}}};
    const auto none = inspect_wallet_coins(chain, bob_target);
    require(none.coins.empty() && none.summary.balance == 0 && none.summary.coin_count == 0,
            "unrelated address has confirmed coins");

    const auto before = hd_wallet_coins(chain, wallet);
    require(before.next_index == 0 && before.addresses == 20, "wrong HD scan window");
    require(before.listing.height == 101 && before.listing.coins.size() == 101, "HD listing count wrong");
    for (const auto& coin : before.listing.coins) {
        require(coin.address == receive && coin.address_index.has_value() && *coin.address_index == 0,
                "HD coin index or address wrong");
        require(coin.path == "m/44'/82'/0'/0/0", "HD coin derivation path wrong");
    }
    require(before.listing.summary.balance == wallet.balance(chain) &&
                before.listing.summary.spendable == wallet.spendable_balance(chain),
            "HD listing summary disagrees with wallet balances");

    std::uint32_t next = wallet.next_index();
    const auto payment = create_hd_transaction(chain, wallet, {{bob.address(), 10 * COIN}}, 100'000, &next);
    std::string error;
    require(chain.submit_transaction(payment, &error), "pending payment rejected: " + error);
    require(next == 1, "HD change did not advance the receive index");
    wallet.set_next_index(next);

    const auto pending = inspect_wallet_coins(chain, {WalletCoinTarget{receive, std::nullopt, {}}});
    require(pending.summary.balance == 101 * INITIAL_SUBSIDY, "pending spend changed confirmed balance");
    require(pending.summary.spendable == INITIAL_SUBSIDY, "pending spend did not lock its input");
    require(pending.summary.pending_spent == INITIAL_SUBSIDY, "pending-spent summary wrong");
    require(pending.summary.immature == 99 * INITIAL_SUBSIDY, "pending spend changed immature total");
    require(pending.coins.size() == 101, "pending output appeared in confirmed coins");
    require(pending.coins[0].state == WalletCoinState::Spendable, "remaining spendable coin is not first");
    require(pending.coins[1].state == WalletCoinState::PendingSpent, "pending-spent coin is not second");
    require(pending.coins[0].height + pending.coins[1].height == 3, "pending spend selected an unexpected coin");
    require(!pending.coins[1].matures_at.has_value(), "pending-spent coin should not list a maturity height");
    require(inspect_wallet_coins(chain, bob_target).coins.empty(),
            "pending incoming payment was listed as a confirmed coin");

    const auto pending_hd = hd_wallet_coins(chain, wallet);
    require(pending_hd.next_index == 1 && pending_hd.addresses == 21,
            "HD scan window did not grow with next index");
    require(pending_hd.listing.summary.spendable == INITIAL_SUBSIDY &&
                pending_hd.listing.summary.pending_spent == INITIAL_SUBSIDY,
            "HD pending-spend summary wrong");
    require(pending_hd.listing.coins[1].address_index.has_value() &&
                *pending_hd.listing.coins[1].address_index == 0 &&
                pending_hd.listing.coins[1].path == "m/44'/82'/0'/0/0",
            "pending HD coin lost its receive index or path");

    chain.mine(receive);
    const auto confirmed = hd_wallet_coins(chain, wallet);
    require(confirmed.listing.height == 102, "confirmed listing height wrong");
    require(confirmed.listing.summary.balance == wallet.balance(chain) &&
                confirmed.listing.summary.spendable == wallet.spendable_balance(chain),
            "confirmed HD listing summary disagrees with wallet balances");
    bool found_change = false;
    for (const auto& coin : confirmed.listing.coins) {
        if (!coin.coinbase && coin.amount == 50 * COIN - 10 * COIN - 100'000) {
            found_change = true;
            require(coin.state == WalletCoinState::Spendable && coin.address == receive &&
                        coin.address_index.has_value() && *coin.address_index == 0 &&
                        coin.path == "m/44'/82'/0'/0/0",
                    "confirmed HD change coin metadata wrong");
        }
    }
    require(found_change, "confirmed HD change coin was not listed");

    std::uint32_t next_two = wallet.next_index();
    const auto second_payment =
        create_hd_transaction(chain, wallet, {{bob.address(), 20 * COIN}}, 200'000, &next_two);
    require(next_two == 2, "second HD change did not advance the receive index");
    require(chain.submit_transaction(second_payment, &error), "second pending payment rejected: " + error);
    wallet.set_next_index(next_two);
    chain.mine(receive);

    const auto final = hd_wallet_coins(chain, wallet);
    require(final.next_index == 2 && final.addresses == 22, "final HD scan window wrong");
    require(final.listing.summary.balance == wallet.balance(chain) &&
                final.listing.summary.spendable == wallet.spendable_balance(chain),
            "final HD listing summary disagrees with wallet balances");
    require(final.listing.summary.balance == 101 * INITIAL_SUBSIDY + 70 * COIN,
            "final inspected balance is wrong");
    std::size_t index_one_coins = 0;
    for (const auto& coin : final.listing.coins) {
        if (!coin.address_index.has_value()) continue;
        if (*coin.address_index == 1) {
            ++index_one_coins;
            require(coin.address == wallet.address(1) && coin.path == "m/44'/82'/0'/0/1",
                    "index 1 coin address or path wrong");
            require(coin.amount == 50 * COIN - 20 * COIN - 200'000 && !coin.coinbase &&
                        coin.state == WalletCoinState::Spendable && coin.height == 103,
                    "index 1 change coin fields wrong");
        }
        if (coin.state == WalletCoinState::Immature) {
            require(coin.matures_at.has_value() && *coin.matures_at == coin.height + COINBASE_MATURITY,
                    "immature HD coin lacks maturity height");
        }
    }
    require(index_one_coins == 1, "expected exactly one coin on receive index 1");
    require(chain.validate_chain(&error), "chain invalid after wallet coin inspection: " + error);
}

void wallet_account_report() {
    const auto repeat = [](const std::string& text, std::size_t count) {
        std::string result;
        for (std::size_t i = 0; i < count; ++i) result += text;
        return result;
    };
    const std::string ab = repeat("ab", 32);
    const std::string cd = repeat("cd", 32);
    const std::string ef = repeat("ef", 32);

    WalletCoin first;
    first.outpoint.txid.fill(0xab);
    first.outpoint.index = 0;
    first.address = "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY";
    first.amount = 5'000'000'000;
    first.height = 5;
    first.confirmations = 97;
    first.coinbase = true;
    first.state = WalletCoinState::Spendable;
    first.address_index = 0;
    first.path = "m/44'/82'/0'/0/0";

    WalletCoin second;
    second.outpoint.txid.fill(0xcd);
    second.outpoint.index = 1;
    second.address = "aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi";
    second.amount = 1'000'000'000;
    second.height = 4;
    second.confirmations = 98;
    second.coinbase = false;
    second.state = WalletCoinState::PendingSpent;
    second.address_index = 1;
    second.path = "m/44'/82'/0'/0/1";

    WalletCoin third;
    third.outpoint.txid.fill(0xef);
    third.outpoint.index = 2;
    third.address = "aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU";
    third.amount = 500;
    third.height = 100;
    third.confirmations = 2;
    third.coinbase = true;
    third.state = WalletCoinState::Immature;
    third.matures_at = 200;
    third.address_index = 2;
    third.path = "m/44'/82'/0'/0/2";

    WalletAccount hd;
    hd.type = "hd";
    hd.next_index = 1;
    hd.addresses = 21;
    hd.listing.height = 101;
    hd.listing.summary = WalletCoinSummary{6'000'000'500, 5'000'000'000, 1'000'000'000, 500, 3};
    hd.listing.coins = {first, second, third};

    std::string expected_hd =
        "Wallet: data/hd.dat (HD, next receive index 1)\n"
        "Chain height: 101\n"
        "Addresses scanned: 21 (receive indices 0..20)\n"
        "Coins: 3 (1 spendable, 1 pending-spent, 1 immature)\n"
        "\n"
        "  spendable          50.00000000 RVC  coinbase  mined #5  index 0 aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY  ";
    expected_hd += ab + ":0\n";
    expected_hd +=
        "  pending-spent      10.00000000 RVC  regular   mined #4  index 1 aMrVarerwN9DzK6RterWEpNW2bpEz5dpfi  ";
    expected_hd += cd + ":1  (locked by a pending payment)\n";
    expected_hd +=
        "  immature            0.00000500 RVC  coinbase  mined #100  index 2 aKWeVx7RPhkFmJhv9i2XsyJRX2sxgt3fbU  ";
    expected_hd += ef + ":2  (matures at #200)\n";
    expected_hd +=
        "\n"
        "Summary:\n"
        "  balance:           60.00000500 RVC\n"
        "  spendable:         50.00000000 RVC\n"
        "  pending-spent:     10.00000000 RVC\n"
        "  immature:           0.00000500 RVC\n";
    require(format_wallet_account(hd, "data/hd.dat") == expected_hd,
            "HD wallet account text does not match the JavaScript format");

    const std::string hd_text = wallet_account_json(hd);
    require(!hd_text.empty() && hd_text.back() == '\n', "wallet account JSON should end with a newline");
    const auto hd_json = nlohmann::json::parse(hd_text);
    require(hd_json["wallet"] == nlohmann::json{{"type", "hd"}, {"nextIndex", 1}, {"addresses", 21}},
            "HD wallet JSON metadata wrong");
    require(!hd_json["wallet"].contains("address"), "HD wallet JSON should not include a single address");
    require(hd_json["height"] == 101, "listing height JSON wrong");
    require(hd_json["summary"] == nlohmann::json{{"balance", 6'000'000'500LL},
                                                 {"spendable", 5'000'000'000LL},
                                                 {"pendingSpent", 1'000'000'000LL},
                                                 {"immature", 500LL}},
            "summary JSON wrong");
    const auto& coins = hd_json["coins"];
    require(coins.is_array() && coins.size() == 3, "coin JSON array wrong");
    require(coins[0]["txId"] == ab && coins[0]["outputIndex"] == 0 &&
                coins[0]["amount"] == 5'000'000'000LL &&
                coins[0]["address"] == "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY" &&
                coins[0]["addressIndex"] == 0 && coins[0]["path"] == "m/44'/82'/0'/0/0" &&
                coins[0]["height"] == 5 && coins[0]["confirmations"] == 97 &&
                coins[0]["coinbase"] == true && coins[0]["pendingSpent"] == false &&
                coins[0]["state"] == "spendable" && !coins[0].contains("maturesAt"),
            "spendable coin JSON wrong");
    require(coins[1]["txId"] == cd && coins[1]["state"] == "pending-spent" &&
                coins[1]["pendingSpent"] == true && coins[1]["coinbase"] == false &&
                coins[1]["addressIndex"] == 1 && coins[1]["path"] == "m/44'/82'/0'/0/1" &&
                !coins[1].contains("maturesAt"),
            "pending-spent coin JSON wrong");
    require(coins[2]["txId"] == ef && coins[2]["state"] == "immature" &&
                coins[2]["pendingSpent"] == false && coins[2]["maturesAt"] == 200 &&
                coins[2]["confirmations"] == 2 && coins[2]["addressIndex"] == 2,
            "immature coin JSON wrong");

    WalletAccount single;
    single.type = "single-key";
    single.address = "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY";
    single.listing.height = 3;
    const std::string expected_single =
        "Wallet: data/wallet.dat (single-key)\n"
        "Address: aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY\n"
        "Chain height: 3\n"
        "Coins: 0 (0 spendable, 0 pending-spent, 0 immature)\n"
        "\n"
        "Summary:\n"
        "  balance:            0.00000000 RVC\n"
        "  spendable:          0.00000000 RVC\n"
        "  pending-spent:      0.00000000 RVC\n"
        "  immature:           0.00000000 RVC\n";
    require(format_wallet_account(single, "data/wallet.dat") == expected_single,
            "single-key wallet account text does not match the JavaScript format");
    const auto single_json = nlohmann::json::parse(wallet_account_json(single));
    require(single_json["wallet"] ==
                nlohmann::json{{"type", "single-key"}, {"address", "aCaSYttyJyQTbmnsQaectZyKrxS1cC1QDY"}},
            "single-key wallet JSON wrong");
    require(single_json["coins"].is_array() && single_json["coins"].empty(),
            "empty listing should have no coins");

    WalletCoin plain = first;
    plain.address_index.reset();
    plain.path.clear();
    single.listing.coins = {plain};
    single.listing.summary = WalletCoinSummary{5'000'000'000, 5'000'000'000, 0, 0, 1};
    const auto single_coin_json = nlohmann::json::parse(wallet_account_json(single));
    require(!single_coin_json["coins"][0].contains("addressIndex") &&
                !single_coin_json["coins"][0].contains("path"),
            "single-key coin JSON should omit HD-only fields");
    require(single_coin_json["coins"][0]["state"] == "spendable" &&
                single_coin_json["coins"][0]["pendingSpent"] == false &&
                single_coin_json["summary"]["spendable"] == 5'000'000'000LL,
            "single-key coin JSON wrong");
}

void merkle_commitment() {
    const auto alice = KeyPair::generate();
    Blockchain chain;
    const auto block = chain.mine(alice.address());
    require(Blockchain::merkle_root(block.transactions) == block.transactions.front().id(), "single-tx merkle root");
    require(block.header.merkle_root == Blockchain::merkle_root(block.transactions), "block merkle root mismatch");
}

void wire_encoding_roundtrip() {
    const auto alice = KeyPair::generate();
    Blockchain chain;
    const auto block = chain.mine(alice.address());

    const auto text = p2p::encode_block(block);
    const auto decoded = p2p::decode_block(text);
    require(decoded.hash() == block.hash(), "block JSON roundtrip changed the hash");
    require(decoded.height == block.height, "block JSON roundtrip changed the height");
    require(decoded.header.previous_hash == block.header.previous_hash, "block JSON roundtrip changed the parent");
    require(decoded.header.merkle_root == block.header.merkle_root, "block JSON roundtrip changed the merkle root");
    require(decoded.transactions.size() == block.transactions.size(), "block JSON roundtrip changed the transaction count");
    require(decoded.transactions.front().id() == block.transactions.front().id(),
            "block JSON roundtrip changed the coinbase id");

    // Wire hashes use the same raw byte order as JavaScript.  `hex` is internal
    // order and `hash_to_string` is reversed for display, so only one may
    // appear in the encoded parent hash.
    require(text.find(hex(block.header.previous_hash)) != std::string::npos,
            "previousHash is missing from the wire encoding");
    require(text.find(hash_to_string(block.header.previous_hash)) == std::string::npos,
            "previousHash uses display byte order instead of wire byte order");

    const auto transaction = p2p::decode_transaction(p2p::encode_transaction(block.transactions.front()));
    require(transaction.id() == block.transactions.front().id(), "transaction JSON roundtrip changed the id");
}

void http_peer_transport() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();

    Blockchain chain_a;
    chain_a.mine(alice.address());
    chain_a.mine(alice.address());
    Blockchain chain_b;

    std::string error;
    p2p::Server::Options options_a;
    options_a.port = 0;
    options_a.auto_sync = false;
    p2p::Server server_a(chain_a, options_a);
    require(server_a.start(&error), "peer A failed to start: " + error);

    p2p::Server::Options options_b;
    options_b.port = 0;
    options_b.auto_sync = false;
    options_b.peers = {"http://127.0.0.1:" + std::to_string(server_a.port())};
    p2p::Server server_b(chain_b, options_b);
    require(server_b.start(&error), "peer B failed to start: " + error);

    require(server_b.sync_once(), "sync did not report the imported chain");
    require(chain_b.height() == 2, "peer B did not import the chain");
    require(chain_b.tip().hash() == chain_a.tip().hash(), "peers disagree after sync");
    require(!server_b.sync_once(), "a second sync reported a change it did not make");

    httplib::Client client_a("http://127.0.0.1:" + std::to_string(server_a.port()));
    const auto status = client_a.Get("/status");
    require(status && status->status == 200, "peer A did not serve /status");
    require(status->body.find("\"height\":2") != std::string::npos, "/status has the wrong height");
    require(status->body.find(hash_to_string(chain_b.tip().hash())) != std::string::npos,
            "/status does not use display byte order for tipDisplay");

    // Mining through peer B broadcasts the block to peer A before responding.
    httplib::Client client_b("http://127.0.0.1:" + std::to_string(server_b.port()));
    const auto mined = client_b.Post("/mine", "{\"address\":\"" + bob.address() + "\"}", "application/json");
    require(mined && mined->status == 201, "peer B did not mine over HTTP");
    require(chain_b.height() == 3, "peer B did not record its own block");
    server_a.stop();
    require(chain_a.height() == 3, "the broadcast block did not reach peer A");
    require(chain_a.tip().hash() == chain_b.tip().hash(), "gossip left the peers on different tips");
    require(chain_a.balance(bob.address()) == INITIAL_SUBSIDY, "peer A does not see the mined reward");

    Blockchain chain_c;
    p2p::Server::Options options_c;
    options_c.port = 0;
    options_c.auto_sync = false;
    options_c.read_only = true;
    p2p::Server server_c(chain_c, options_c);
    require(server_c.start(&error), "read-only peer failed to start: " + error);
    httplib::Client client_c("http://127.0.0.1:" + std::to_string(server_c.port()));
    const auto rejected = client_c.Post("/mine", "{\"address\":\"" + alice.address() + "\"}", "application/json");
    require(rejected && rejected->status == 403, "read-only peer accepted a mutation");
    require(chain_c.height() == 0, "read-only peer mined a block");
    server_c.stop();
    server_b.stop();
}

void peer_address_rules() {
    require(p2p::normalize_peer_url(" https://relay.example/ ") == "https://relay.example",
            "HTTPS peer URL was not normalized");
    require(p2p::normalize_peer_url("https://Relay.Example:443//") == "https://relay.example",
            "default HTTPS port was not stripped");
    require(p2p::normalize_peer_url("http://relay.example:80") == "http://relay.example",
            "default HTTP port was not stripped");
    require(p2p::normalize_peer_url("http://127.0.0.1:28444/") == "http://127.0.0.1:28444",
            "loopback peer URL was not normalized");
    require(p2p::normalize_peer_url("http://[::1]:28444") == "http://[::1]:28444",
            "IPv6 loopback peer URL was not normalized");
    for (const std::string bad : {"ftp://relay.example", "https://relay.example/path",
                                  "https://relay.example?x=1", "https://user:pass@relay.example",
                                  "https://relay.example#frag", "relay.example", "", "not a url"}) {
        require(p2p::normalize_peer_url(bad).empty(), "accepted invalid peer URL: " + bad);
    }

    // Public HTTPS hostnames are accepted from any peer.
    require(p2p::gossip_peer_allowed("https://other.example", "https://relay.example") ==
                "https://other.example",
            "public HTTPS gossip candidate was rejected");
    require(p2p::gossip_peer_allowed("https://sub.other.example:8443/", "http://127.0.0.1:28444") ==
                "https://sub.other.example:8443",
            "public HTTPS gossip candidate was not normalized");
    // A public HTTPS peer never introduces HTTP, loopback, LAN, or IP-literal peers.
    for (const std::string candidate : {"http://other.example", "http://127.0.0.1:28444",
                                        "http://localhost:28444", "https://127.0.0.1",
                                        "https://localhost", "https://box.local",
                                        "https://node.internal", "https://intranet", "https://[::1]",
                                        "https://169.254.169.254", "https://10.0.0.5",
                                        "https://224.0.0.1"}) {
        require(p2p::gossip_peer_allowed(candidate, "https://relay.example").empty(),
                "public advertiser introduced unsafe candidate: " + candidate);
    }

    // Plain-HTTP local candidates are learned only from plain-HTTP local peers.
    const std::string local = "http://127.0.0.1:28444";
    for (const std::string candidate :
         {"http://127.0.0.1:28445", "http://localhost:28445", "http://192.168.1.9:28445",
          "http://10.1.2.3:28445", "http://172.20.1.1:28445", "http://[::1]:28445",
          "http://node.local:28444"}) {
        require(p2p::gossip_peer_allowed(candidate, local) == p2p::normalize_peer_url(candidate),
                "local advertiser failed to introduce local candidate: " + candidate);
    }
    for (const std::string candidate :
         {"http://169.254.169.254:80", "http://8.8.8.8:80", "http://example.com",
          "https://127.0.0.1:28444", "ftp://127.0.0.1:28444", "http://127.0.0.1:28444/path"}) {
        require(p2p::gossip_peer_allowed(candidate, local).empty(),
                "local advertiser introduced unsafe candidate: " + candidate);
    }

    // Constructing a server rejects invalid static and bootstrap peers.
    Blockchain chain;
    p2p::Server::Options invalid_peer;
    invalid_peer.port = 0;
    invalid_peer.auto_sync = false;
    invalid_peer.peers = {"not a url"};
    bool rejected = false;
    try {
        p2p::Server server(chain, invalid_peer);
    } catch (const std::invalid_argument& exception) {
        rejected = std::string(exception.what()) == "invalid peer URL: not a url";
    }
    require(rejected, "invalid static peer URL was not rejected");
    p2p::Server::Options invalid_bootstrap;
    invalid_bootstrap.port = 0;
    invalid_bootstrap.auto_sync = false;
    invalid_bootstrap.bootstrap_peers = {"not a url"};
    rejected = false;
    try {
        p2p::Server server(chain, invalid_bootstrap);
    } catch (const std::invalid_argument& exception) {
        rejected = std::string(exception.what()) == "invalid bootstrap peer URL: not a url";
    }
    require(rejected, "invalid bootstrap peer URL was not rejected");
}

void peer_gossip_discovery() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    std::string error;

    Blockchain chain_a;
    chain_a.mine(alice.address());
    chain_a.mine(alice.address());
    p2p::Server::Options options_a;
    options_a.port = 0;
    options_a.auto_sync = false;
    p2p::Server server_a(chain_a, options_a);
    require(server_a.start(&error), "origin peer failed to start: " + error);
    const auto url_a = "http://127.0.0.1:" + std::to_string(server_a.port());

    // The middle node only knows the origin, so its /api/peers names it.
    Blockchain chain_b;
    p2p::Server::Options options_b;
    options_b.port = 0;
    options_b.auto_sync = false;
    options_b.peers = {url_a};
    p2p::Server server_b(chain_b, options_b);
    require(server_b.start(&error), "middle peer failed to start: " + error);
    const auto url_b = "http://127.0.0.1:" + std::to_string(server_b.port());

    // The discovery node is seeded only with the middle node and must reach
    // the origin through address gossip.
    Blockchain chain_c;
    p2p::Server::Options options_c;
    options_c.port = 0;
    options_c.auto_sync = false;
    options_c.bootstrap_peers = {url_b};
    p2p::Server server_c(chain_c, options_c);
    require(server_c.start(&error), "discovery peer failed to start: " + error);
    const auto url_c = "http://127.0.0.1:" + std::to_string(server_c.port());

    (void)server_c.sync_once();
    require(chain_c.height() == 0, "discovery peer imported data from a node with an empty chain");
    require(server_c.sync_once(), "gossip-learned peer did not deliver the chain");
    require(chain_c.height() == 2, "discovery peer did not sync the gossip-learned peer");
    require(chain_c.tip().hash() == chain_a.tip().hash(), "gossip discovery ended on the wrong tip");

    httplib::Client client_c(url_c);
    const auto listed_c = client_c.Get("/api/peers");
    require(listed_c && listed_c->status == 200, "discovery peer did not serve /api/peers");
    require(listed_c->get_header_value("Cache-Control") == "no-store",
            "/api/peers is missing Cache-Control: no-store");
    const auto peers_c = nlohmann::json::parse(listed_c->body);
    require(peers_c.at("configured") == 1 && peers_c.at("discovered") == 1,
            "/api/peers has the wrong configured or discovered count");
    require(peers_c.at("peers") == nlohmann::json::array({url_b, url_a}),
            "/api/peers did not list bootstrap and learned peers in order");

    httplib::Client client_b(url_b);
    const auto listed_b = client_b.Get("/api/peers");
    require(listed_b && listed_b->status == 200, "middle peer did not serve /api/peers");
    const auto peers_b = nlohmann::json::parse(listed_b->body);
    require(peers_b.at("configured") == 1 && peers_b.at("discovered") == 0,
            "middle peer should keep only its configured peer");
    require(peers_b.at("peers") == nlohmann::json::array({url_a}),
            "middle peer /api/peers has the wrong peers");

    // Mining on the discovery node broadcasts to its gossip-learned peers.
    const auto mined = client_c.Post("/mine", "{\"address\":\"" + bob.address() + "\"}",
                                     "application/json");
    require(mined && mined->status == 201, "discovery peer did not mine over HTTP");
    require(chain_a.height() == 3, "broadcast did not reach the gossip-learned peer");
    require(chain_a.tip().hash() == chain_c.tip().hash(), "broadcast left origin on another tip");
    require(chain_a.balance(bob.address()) == INITIAL_SUBSIDY, "origin does not see the mined reward");

    server_c.stop();
    server_b.stop();
    server_a.stop();
}

void peer_gossip_filtering_and_cap() {
    const auto learned = [] {
        std::vector<std::string> peers;
        for (int index = 0; index < 12; ++index)
            peers.push_back("http://127.0.0.1:" + std::to_string(31000 + index));
        return peers;
    }();
    std::atomic<int> chain_hits{0};
    std::atomic<int> gossip_hits{0};
    httplib::Server fake;
    fake.Get("/chain", [&](const httplib::Request&, httplib::Response& response) {
        ++chain_hits;
        response.set_content(R"({"chain":[],"mempool":[]})", "application/json");
    });
    fake.Get("/api/peers", [&](const httplib::Request&, httplib::Response& response) {
        ++gossip_hits;
        nlohmann::json candidates = nlohmann::json::array();
        for (const std::string& candidate : {"https://127.0.0.1:443", "http://169.254.169.254:80",
                                             "http://example.com", "https://localhost",
                                             "https://[::1]", "not a peer url"})
            candidates.push_back(candidate);
        candidates.push_back(42);
        candidates.push_back(learned[0]);
        candidates.push_back(learned[0]);
        for (std::size_t index = 1; index < learned.size(); ++index)
            candidates.push_back(learned[index]);
        response.set_content(nlohmann::json{{"peers", candidates}}.dump(), "application/json");
    });
    const int fake_port = fake.bind_to_any_port("127.0.0.1");
    require(fake_port > 0, "fake gossip peer failed to bind");
    std::thread fake_thread([&] { fake.listen_after_bind(); });
    const auto fake_url = "http://127.0.0.1:" + std::to_string(fake_port);

    Blockchain chain;
    p2p::Server::Options options;
    options.port = 0;
    options.auto_sync = false;
    options.bootstrap_peers = {fake_url};
    p2p::Server server(chain, options);
    std::string error;
    require(server.start(&error), "gossip filter peer failed to start: " + error);
    const auto url = "http://127.0.0.1:" + std::to_string(server.port());

    (void)server.sync_once();
    httplib::Client client(url);
    const auto listed = client.Get("/api/peers");
    require(listed && listed->status == 200, "gossip filter peer did not serve /api/peers");
    const auto peers = nlohmann::json::parse(listed->body);
    require(peers.at("configured") == 1 && peers.at("discovered") == p2p::MAX_DISCOVERED_PEERS,
            "gossip did not apply the discovered peer cap");
    nlohmann::json expected = nlohmann::json::array({fake_url});
    for (std::size_t index = 0; index < p2p::MAX_DISCOVERED_PEERS; ++index)
        expected.push_back(learned[index]);
    require(peers.at("peers") == expected, "gossip kept the wrong candidates");

    // Gossip is throttled per peer: the next sync pulls /chain again but does
    // not ask /api/peers a second time within the interval.
    (void)server.sync_once();
    require(chain_hits == 2, "sync did not poll the reachable bootstrap peer twice");
    require(gossip_hits == 1, "gossip polled /api/peers again within the interval");

    server.stop();
    fake.stop();
    fake_thread.join();
}

void public_relay_mode() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();

    Blockchain chain;
    p2p::Server::Options options;
    options.port = 0;
    options.auto_sync = false;
    options.public_relay = true;
    options.request_rate_limit = 0;
    options.block_rate_limit = 0;
    options.transaction_rate_limit = 0;
    p2p::Server server(chain, options);
    std::string error;
    require(server.start(&error), "public relay failed to start: " + error);

    httplib::Client client("http://127.0.0.1:" + std::to_string(server.port()));
    const auto status = client.Get("/status");
    require(status && status->status == 200, "public relay did not serve /status");
    require(status->body.find("\"public\":true") != std::string::npos, "/status did not report public mode");
    require(status->body.find("\"mode\":\"public\"") != std::string::npos, "/status has the wrong mode");

    const auto mined = client.Post("/mine", "{\"address\":\"" + bob.address() + "\"}", "application/json");
    require(mined && mined->status == 403, "public relay accepted POST /mine");
    const auto transaction = client.Post("/transactions", "{}", "application/json");
    require(transaction && transaction->status == 400, "public relay did not validate POST /transactions");
    require(chain.mempool().empty(), "invalid transaction entered the public mempool");
    require(chain.height() == 0, "public relay mutated its chain through a rejected route");

    Blockchain source;
    const auto block = source.mine(alice.address());
    const auto submitted = client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(submitted && submitted->status == 201, "public relay rejected a valid block");
    require(submitted->get_header_value("RevoCoin-Active-Chain") == "true",
            "accepted block response did not report RevoCoin-Active-Chain: true");
    require(chain.height() == 1, "public relay did not connect the submitted block");
    require(chain.balance(alice.address()) == INITIAL_SUBSIDY, "public relay lost the miner reward");

    const auto duplicate = client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(duplicate && duplicate->status == 200, "public relay did not treat a duplicate block as known");
    require(duplicate->body.find("\"known\":true") != std::string::npos, "duplicate response is missing known=true");
    require(duplicate->get_header_value("RevoCoin-Active-Chain") == "true",
            "known active block response did not report RevoCoin-Active-Chain: true");

    // A competing block on the same parent is stale once the first block won.
    // It must be rejected as a conflict instead of being stored as a side
    // branch and reported as accepted.  The conflict also reports that the
    // submitted block is not on the active chain.
    Blockchain stale_source;
    const auto stale_block = stale_source.mine(bob.address());
    const auto stale = client.Post("/blocks", p2p::encode_block(stale_block), "application/json");
    require(stale && stale->status == 409, "stale block was not rejected as a conflict");
    require(stale->body.find("does not extend the best chain") != std::string::npos,
            "stale block error does not explain the conflict");
    require(stale->get_header_value("RevoCoin-Active-Chain") == "false",
            "stale block conflict did not report RevoCoin-Active-Chain: false");
    require(chain.height() == 1 && chain.tip().hash() == block.hash(),
            "stale block changed the active chain");
    require(!chain.has_block(stale_block.hash()), "stale block was stored as a side branch");

    // Extending the accepted block keeps it on the active chain.  Resubmitting
    // that older active block reports known=true and active=true.
    const auto next = source.mine(bob.address());
    const auto extended = client.Post("/blocks", p2p::encode_block(next), "application/json");
    require(extended && extended->status == 201, "public relay rejected the next block");
    require(extended->get_header_value("RevoCoin-Active-Chain") == "true",
            "extension response did not report RevoCoin-Active-Chain: true");
    require(chain.height() == 2, "public relay did not extend to height 2");
    const auto earlier = client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(earlier && earlier->status == 200, "active ancestor was not treated as known");
    require(earlier->body.find("\"known\":true") != std::string::npos,
            "active ancestor response is missing known=true");
    require(earlier->get_header_value("RevoCoin-Active-Chain") == "true",
            "active ancestor response did not report RevoCoin-Active-Chain: true");
    server.stop();

    // A block stored on a non-active branch (for example by peer sync) is not
    // accepted as active: it answers 409 and reports active-chain=false.
    Blockchain side_chain;
    const auto side_active = side_chain.mine(bob.address());
    require(side_chain.accept_block(block, &error), "side chain fixture rejected the competing block");
    require(!side_chain.is_active_block(block.hash()) && side_chain.is_active_block(side_active.hash()),
            "side chain fixture does not have a non-active branch");
    p2p::Server::Options side_options;
    side_options.port = 0;
    side_options.auto_sync = false;
    side_options.public_relay = true;
    side_options.request_rate_limit = 0;
    side_options.block_rate_limit = 0;
    p2p::Server side_server(side_chain, side_options);
    require(side_server.start(&error), "side-branch relay failed to start: " + error);
    httplib::Client side_client("http://127.0.0.1:" + std::to_string(side_server.port()));
    const auto side_response = side_client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(side_response && side_response->status == 409,
            "known side-branch block was not rejected as a conflict");
    require(side_response->get_header_value("RevoCoin-Active-Chain") == "false",
            "known side-branch conflict did not report RevoCoin-Active-Chain: false");
    const auto side_tip = side_client.Post("/blocks", p2p::encode_block(side_active), "application/json");
    require(side_tip && side_tip->status == 200, "known active side-chain tip was not reported as known");
    require(side_tip->get_header_value("RevoCoin-Active-Chain") == "true",
            "known active side-chain tip did not report RevoCoin-Active-Chain: true");
    side_server.stop();

    Blockchain conflicting_chain;
    p2p::Server::Options conflicting_options;
    conflicting_options.port = 0;
    conflicting_options.auto_sync = false;
    conflicting_options.read_only = true;
    conflicting_options.public_relay = true;
    p2p::Server conflicting(conflicting_chain, conflicting_options);
    require(!conflicting.start(&error), "server accepted read-only and public relay together");

    Blockchain limited_chain;
    p2p::Server::Options limited_options;
    limited_options.port = 0;
    limited_options.auto_sync = false;
    limited_options.public_relay = true;
    limited_options.trust_proxy = true;
    limited_options.request_rate_limit = 0;
    limited_options.block_rate_limit = 1;
    p2p::Server limited(limited_chain, limited_options);
    require(limited.start(&error), "rate-limited relay failed to start: " + error);
    const auto submit = [&](const std::string& address) {
        httplib::Client client("http://127.0.0.1:" + std::to_string(limited.port()));
        client.set_connection_timeout(5);
        client.set_read_timeout(5);
        httplib::Headers headers{{"X-Forwarded-For", address}};
        return client.Post("/blocks", headers, "{}", "application/json");
    };
    const auto first = submit("203.0.113.7");
    require(first && first->status == 400, "invalid block was not rejected before the rate limit");
    const auto second = submit("203.0.113.7");
    require(second, std::string("second block submission failed at the transport level: ") +
                        httplib::to_string(second.error()) +
                        (limited.running() ? " (relay still running)" : " (relay stopped)"));
    require(second->status == 429,
            "public relay did not rate limit block submissions (status " +
                std::to_string(second->status) + ")");
    require(second->has_header("Retry-After"), "rate-limited response has no Retry-After header");

    const auto different_client = submit("203.0.113.9");
    require(different_client && different_client->status == 400,
            "trusted proxy clients did not receive separate rate-limit buckets");
    limited.stop();
}

void public_relay_accepts_transactions() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();

    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    const auto transaction = create_transaction(chain, alice, {{bob.address(), 10 * COIN}}, COIN / 1000);
    const auto encoded = p2p::encode_transaction(transaction);

    p2p::Server::Options options;
    options.port = 0;
    options.auto_sync = false;
    options.public_relay = true;
    options.trust_proxy = true;
    options.request_rate_limit = 0;
    options.block_rate_limit = 1;
    options.transaction_rate_limit = 6; // burst 3: invalid, valid and duplicate fit
    p2p::Server server(chain, options);
    std::string error;
    require(server.start(&error), "public transaction relay failed to start: " + error);
    const auto port = server.port();
    const auto post = [port](const std::string& path, const std::string& body, const std::string& client_ip) {
        httplib::Client client("http://127.0.0.1:" + std::to_string(port));
        client.set_connection_timeout(5);
        client.set_read_timeout(5);
        httplib::Headers headers{{"X-Forwarded-For", client_ip}};
        return client.Post(path, headers, body, "application/json");
    };

    const auto rejected = post("/transactions", "{}", "203.0.113.10");
    require(rejected && rejected->status == 400, "invalid transaction was not rejected with 400");
    require(chain.mempool().empty(), "invalid transaction entered the public mempool");

    const auto accepted = post("/transactions", encoded, "203.0.113.10");
    require(accepted && accepted->status == 201, "public relay rejected a valid transaction");
    require(accepted->body.find(hash_to_string(transaction.id())) != std::string::npos,
            "public transaction response is missing the transaction id");
    require(chain.mempool().size() == 1 && chain.mempool().count(transaction.id()) == 1,
            "public relay did not keep the accepted transaction");

    // Read endpoints report pending-spent inputs as locked rather than spendable.
    httplib::Client reader("http://127.0.0.1:" + std::to_string(port));
    const auto summary_response = reader.Get("/balance/" + alice.address());
    require(summary_response && summary_response->status == 200, "relay did not serve /balance/:address");
    const auto summary = nlohmann::json::parse(summary_response->body);
    require(summary.at("balance") == 101 * INITIAL_SUBSIDY, "balance summary reported the wrong balance");
    require(summary.at("spendable") == INITIAL_SUBSIDY, "balance summary counted a pending-spent coin");
    require(summary.at("pendingLocked") == INITIAL_SUBSIDY, "balance summary missed the pending lock");
    require(summary.at("immature") == 99 * INITIAL_SUBSIDY, "balance summary reported the wrong immature total");
    const auto utxos_response = reader.Get("/utxos/" + alice.address());
    require(utxos_response && utxos_response->status == 200, "relay did not serve /utxos/:address");
    const auto utxos = nlohmann::json::parse(utxos_response->body);
    int locked_count = 0;
    for (const auto& coin : utxos) {
        require(coin.contains("pendingSpent") && coin.at("pendingSpent").is_boolean(),
                "relay UTXO is missing pendingSpent");
        if (!coin.at("pendingSpent").get<bool>()) continue;
        ++locked_count;
        require(coin.at("txId") == hex(transaction.inputs.front().previous_output.txid) &&
                    coin.at("outputIndex") == transaction.inputs.front().previous_output.index,
                "relay marked the wrong UTXO as pending-spent");
    }
    require(utxos.size() == 101 && locked_count == 1, "relay UTXO list has the wrong pending lock");

    const auto duplicate = post("/transactions", encoded, "203.0.113.10");
    require(duplicate && duplicate->status == 400, "public relay accepted a duplicate transaction");

    // Transaction submissions have their own per-client bucket; block
    // submissions do not consume it and a fresh client starts with a full bucket.
    const auto limited = post("/transactions", encoded, "203.0.113.10");
    require(limited && limited->status == 429, "public relay did not rate limit transaction submissions");
    require(limited->has_header("Retry-After"), "rate-limited transaction response has no Retry-After header");
    require(limited->body.find("transaction submission rate limit exceeded") != std::string::npos,
            "transaction rate limit error does not explain the limit");
    const auto block_other_client = post("/blocks", "{}", "203.0.113.11");
    require(block_other_client && block_other_client->status == 400,
            "trusted proxy clients did not receive separate block rate-limit buckets");
    const auto block_same_client = post("/blocks", "{}", "203.0.113.10");
    require(block_same_client && block_same_client->status == 400,
            "transaction submissions consumed the block submission rate limit");

    const auto mined = post("/mine", "{\"address\":\"" + bob.address() + "\"}", "203.0.113.12");
    require(mined && mined->status == 403, "public relay accepted POST /mine");
    server.stop();
}

void payment_request_roundtrip() {
    const auto key = KeyPair::generate();
    const auto uri = make_payment_request(key.address(), 12'345'000'000, "Coffee & tea");
    require(uri.starts_with("revocoin:" + key.address() + "?amount=123.45000000&label="),
            "payment URI is not built correctly: " + uri);

    std::string error;
    const auto parsed = parse_payment_request(uri, &error);
    require(parsed.has_value(), "payment URI did not parse: " + error);
    require(parsed->address == key.address(), "payment URI address changed");
    require(parsed->amount == 12'345'000'000, "payment URI amount changed");
    require(parsed->label == "Coffee & tea", "payment URI label was not decoded");

    const auto bare = parse_payment_request(key.address());
    require(bare.has_value() && bare->address == key.address() && !bare->amount.has_value(),
            "bare address did not parse");

    require(!parse_payment_request("revocoin:not-an-address").has_value(), "invalid address accepted");
    require(!parse_payment_request(uri + "&amount=oops").has_value(), "corrupted URI accepted");
    require(!parse_payment_request("revocoin:" + key.address() + "?amount=-1").has_value(),
            "negative payment amount accepted");
}

void market_quote_parsing() {
    std::string error;
    const auto direct = parse_market_quote(
        R"({"price":0.0123,"currency":"usd","change24h":4.5,"volume24h":12000,"source":"Example"})", &error);
    require(direct.has_value(), "direct market quote did not parse: " + error);
    require(direct->price == 0.0123, "direct market price changed");
    require(direct->currency == "USD", "market currency was not normalized");
    require(direct->change_24h == 4.5, "market change was not parsed");
    require(direct->volume_24h == 12000, "market volume was not parsed");
    require(direct->source == "Example", "market source was not parsed");

    const auto string_price = parse_market_quote(R"({"price":"0.5"})");
    require(string_price.has_value() && string_price->price == 0.5, "string market price was not parsed");

    const auto gecko = parse_market_quote(
        R"({"revocoin":{"usd":0.25,"usd_24h_change":-2.5,"usd_24h_vol":5000}})");
    require(gecko.has_value(), "CoinGecko-style quote did not parse");
    require(gecko->price == 0.25, "CoinGecko price changed");
    require(gecko->change_24h == -2.5, "CoinGecko change was not parsed");
    require(gecko->volume_24h == 5000, "CoinGecko volume was not parsed");

    require(!parse_market_quote("not json").has_value(), "malformed feed accepted");
    require(!parse_market_quote(R"({"price":-1})").has_value(), "negative feed price accepted");
    require(!parse_market_quote(R"({"price":null})").has_value(), "null feed price accepted");
    const auto alternate = parse_market_quote(R"({"other":{"usd":1}})");
    require(alternate.has_value() && alternate->price == 1.0, "alternate nested quote was rejected");
    require(!parse_market_quote(R"({"revocoin":{"symbol":"RVC"}})").has_value(),
            "nested quote without a price was accepted");
}

void chain_import_roundtrip() {
    Blockchain source;
    const auto miner = KeyPair::generate();
    source.mine(miner.address());
    source.mine(miner.address());

    nlohmann::json state;
    state["chain"] = nlohmann::json::array();
    for (const auto& block : source.chain()) state["chain"].push_back(nlohmann::json::parse(p2p::encode_block(block)));
    state["mempool"] = nlohmann::json::array();

    Blockchain destination;
    std::string error;
    const auto result = p2p::import_chain(destination, state.dump(), &error);
    require(result.updated && result.changed, "chain import did not update the destination: " + error);
    require(result.imported == 2, "chain import did not count imported blocks");
    require(destination.height() == source.height(), "chain import height mismatch");
    require(destination.tip().hash() == source.tip().hash(), "chain import tip mismatch");

    const auto again = p2p::import_chain(destination, state.dump());
    require(!again.changed && again.imported == 0, "known chain was imported twice");

    const auto before = destination.tip().hash();
    require(!p2p::import_chain(destination, R"({"chain":[]})").updated, "empty chain was imported");
    require(destination.tip().hash() == before, "invalid import changed the chain");

    // Strict document decoding rejects a chain with a missing block and leaves
    // the output chain unchanged.
    auto broken = state;
    broken["chain"].erase(1);
    Blockchain untouched;
    untouched.mine(miner.address());
    const auto untouched_tip = untouched.tip().hash();
    std::string strict_error;
    require(!p2p::decode_chain_document(untouched, broken.dump(), &strict_error),
            "chain document with a missing block was accepted");
    require(!strict_error.empty(), "rejected chain document had no error");
    require(untouched.tip().hash() == untouched_tip, "failed strict decode changed the output chain");

    // A /blocks page must start at the local next height and be contiguous.
    Blockchain page_chain;
    std::string page_error;
    require(!p2p::import_blocks_page(page_chain, broken.dump(), &page_error).extended,
            "malformed /blocks page was accepted");
    require(!page_error.empty(), "malformed /blocks page had no error");
}

// Regression test for the wallet bug where "Mine 1 block" built on a stale
// local tip, the relay rejected the block, and the next sync erased the pending
// payment.  Mining must follow the relay's freshest tip and carry the pending
// transaction into the accepted block.
void remote_mining_keeps_pending_payment() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    const auto carol = KeyPair::generate();

    Blockchain base;
    for (int block = 0; block < 101; ++block) base.mine(alice.address());

    // The relay has advanced two blocks while the wallet's local chain is still
    // at `base` with a pending payment in its mempool.
    Blockchain relay_chain = base;
    relay_chain.mine(bob.address());
    relay_chain.mine(bob.address());

    Blockchain local = base;
    const auto payment = create_transaction(local, alice, {{carol.address(), 10 * COIN}}, 1000);
    std::string error;
    require(local.submit_transaction(payment, &error), "pending payment rejected locally: " + error);
    const auto payment_id = payment.id();
    const auto payment_txid = payment.id();
    require(local.mempool_transactions().size() == 1 &&
                local.mempool_transactions().front().id() == payment_txid,
            "ordered mempool did not expose the pending payment");

    p2p::Server::Options options;
    options.port = 0;
    options.auto_sync = false;
    options.public_relay = true;
    options.request_rate_limit = 0;
    options.block_rate_limit = 0;
    p2p::Server relay(relay_chain, options);
    require(relay.start(&error), "relay failed to start: " + error);
    const auto base_url = "http://127.0.0.1:" + std::to_string(relay.port());

    const auto fetch = [&](Blockchain& candidate, const Blockchain& local_chain, std::string* fetch_error) {
        candidate = local_chain;
        std::uint64_t from = static_cast<std::uint64_t>(candidate.height()) + 1;
        for (int page = 0; page < 8; ++page) {
            httplib::Client client(base_url);
            const auto response = client.Get(("/blocks?from=" + std::to_string(from) + "&limit=500").c_str());
            if (!response || response->status != 200) {
                if (fetch_error) *fetch_error = "GET /blocks failed";
                return false;
            }
            std::string page_error;
            const auto info = p2p::import_blocks_page(candidate, response->body, &page_error);
            if (!page_error.empty()) {
                if (fetch_error) *fetch_error = page_error;
                return false;
            }
            if (candidate.height() >= info.height) {
                if (candidate.tip().hash() != info.tip) {
                    if (fetch_error) *fetch_error = "peer tip mismatch";
                    return false;
                }
                break;
            }
            from = static_cast<std::uint64_t>(candidate.height()) + 1;
        }
        return true;
    };
    const auto submit = [&](const Block& block) {
        httplib::Client client(base_url);
        const auto response = client.Post("/blocks", p2p::encode_block(block), "application/json");
        MineSubmission result;
        if (!response) {
            result.error = "cannot reach relay";
            return result;
        }
        result.status = response->status;
        result.accepted = response->status >= 200 && response->status < 300;
        try {
            const auto body = nlohmann::json::parse(response->body);
            if (body.contains("error") && body.at("error").is_string())
                result.error = body.at("error").get<std::string>();
        } catch (const std::exception&) {
            // The status code is enough.
        }
        if (!result.accepted && result.error.empty()) result.error = "HTTP " + std::to_string(response->status);
        return result;
    };

    // 1) Stale local tip: mining extends the relay tip and includes the payment.
    const auto first = mine_remote_block(local, alice.address(), fetch, submit, 4, {});
    require(first.accepted, "mining on the fresh relay tip was rejected: " + first.error);
    require(first.attempts == 1, "fresh-tip mining needed unexpected retries");
    require(first.pending_total == 1 && first.pending_in_block == 1,
            "pending payment was not included in the mined block");
    require(first.candidate.height() == relay_chain.height() &&
                first.candidate.tip().hash() == relay_chain.tip().hash(),
            "accepted candidate is not on the relay tip");
    require(relay_chain.has_confirmed_transaction(payment_id), "relay does not show the payment confirmed");
    require(relay_chain.balance(carol.address()) == 10 * COIN, "payee did not receive the payment");
    require(local.height() == base.height() && local.mempool().contains(payment_id),
            "remote mining mutated the caller's local chain or pending payment");
    require(relay_chain.validate_chain(&error), "relay chain invalid after remote mining: " + error);

    // 2) A competing block arriving after our fetch causes a 409; the retry
    // fetches the new tip and still confirms the pending payment.  This uses a
    // fresh chain pair: on `relay_chain` above the first payment is already
    // confirmed.
    Blockchain local_race = base;
    const auto race_payment = create_transaction(local_race, alice, {{carol.address(), 10 * COIN}}, 1000);
    require(local_race.submit_transaction(race_payment, &error), "race payment rejected: " + error);
    const auto race_payment_id = race_payment.id();
    Blockchain relay_race = base;
    relay_race.mine(bob.address());
    relay_race.mine(bob.address());
    require(!relay_race.has_confirmed_transaction(race_payment_id),
            "race relay already confirmed the payment before the race");
    // Reuse the same relay server by stopping the first one and starting a
    // second over `relay_race`.  (The lambdas above captured the old server.)
    relay.stop();

    p2p::Server race_relay(relay_race, options);
    require(race_relay.start(&error), "race relay failed to start: " + error);
    const auto race_url = "http://127.0.0.1:" + std::to_string(race_relay.port());
    int race_fetches = 0;
    const auto race_fetch = [&](Blockchain& candidate, const Blockchain& local_chain, std::string* fetch_error) {
        candidate = local_chain;
        const auto from = static_cast<std::uint64_t>(candidate.height()) + 1;
        httplib::Client client(race_url);
        const auto response = client.Get(("/blocks?from=" + std::to_string(from) + "&limit=500").c_str());
        if (!response || response->status != 200) {
            if (fetch_error) *fetch_error = "GET /blocks failed";
            return false;
        }
        std::string page_error;
        const auto info = p2p::import_blocks_page(candidate, response->body, &page_error);
        if (!page_error.empty()) {
            if (fetch_error) *fetch_error = page_error;
            return false;
        }
        if (candidate.tip().hash() != info.tip) {
            if (fetch_error) *fetch_error = "peer tip mismatch";
            return false;
        }
        ++race_fetches;
        if (race_fetches == 1) {
            // The relay accepts a competing block after our fetch but before
            // our submit, so our first block is stale and gets HTTP 409.
            relay_race.mine(carol.address());
        }
        return true;
    };
    const auto race_submit = [&](const Block& block) {
        httplib::Client client(race_url);
        const auto response = client.Post("/blocks", p2p::encode_block(block), "application/json");
        MineSubmission result;
        if (!response) {
            result.error = "cannot reach relay";
            return result;
        }
        result.status = response->status;
        result.accepted = response->status >= 200 && response->status < 300;
        try {
            const auto body = nlohmann::json::parse(response->body);
            if (body.contains("error") && body.at("error").is_string())
                result.error = body.at("error").get<std::string>();
        } catch (const std::exception&) {
        }
        if (!result.accepted && result.error.empty()) result.error = "HTTP " + std::to_string(response->status);
        return result;
    };
    std::int64_t sleeper_total = 0;
    const auto race = mine_remote_block(local_race, alice.address(), race_fetch, race_submit, 4,
                                        [&](int milliseconds) { sleeper_total += milliseconds; });
    require(race.accepted, "race retry was not accepted: " + race.error);
    require(race.attempts == 2, "expected exactly one stale-tip retry");
    require(race.pending_in_block == 1, "pending payment was dropped during the race retry");
    require(relay_race.has_confirmed_transaction(race_payment_id), "relay lost the payment after the race");
    require(relay_race.balance(carol.address()) >= 10 * COIN, "payee was not paid after the race");
    require(race.candidate.height() == relay_race.height() &&
                race.candidate.tip().hash() == relay_race.tip().hash(),
            "race candidate is not on the relay tip");
    require(sleeper_total > 0, "stale-tip retry did not back off");
    race_relay.stop();

    // 3) Exhausted retries leave the local chain and its pending payment
    // untouched so the next attempt can still confirm it.
    Blockchain local_retry = local;
    Blockchain relay_stub = base;
    relay_stub.mine(bob.address());
    relay_stub.mine(bob.address());
    relay_stub.mine(bob.address());
    int stale_submits = 0;
    const auto retry_fetch = [&](Blockchain& candidate, const Blockchain&, std::string*) {
        candidate = relay_stub;
        return true;
    };
    const auto retry_submit = [&](const Block&) {
        ++stale_submits;
        return MineSubmission{false, 409, "block does not extend the best chain", 0};
    };
    const auto exhausted = mine_remote_block(local_retry, alice.address(), retry_fetch, retry_submit, 3, {});
    require(!exhausted.accepted, "409 was reported as accepted");
    require(exhausted.attempts == 3 && stale_submits == 3, "stale-tip retries were not exhausted correctly");
    require(local_retry.height() == base.height() && local_retry.mempool().contains(payment_id),
            "exhausted mining lost the local pending payment");

    // 4) A pending payment that conflicts with the peer's chain is reported as
    // dropped from the candidate while mining continues.  The caller's local
    // chain keeps its mempool until it applies the accepted candidate.
    Blockchain conflict_relay = base;
    const auto conflicting = create_transaction(base, alice, {{bob.address(), 10 * COIN}}, 1000);
    require(conflict_relay.submit_transaction(conflicting, &error), "conflicting tx rejected: " + error);
    conflict_relay.mine(bob.address());
    Blockchain local_conflict = base;
    const auto pending_conflict = create_transaction(base, alice, {{carol.address(), 10 * COIN}}, 1000);
    require(local_conflict.submit_transaction(pending_conflict, &error), "local pending tx rejected: " + error);
    int conflict_submits = 0;
    const auto conflict_fetch = [&](Blockchain& candidate, const Blockchain&, std::string*) {
        candidate = conflict_relay;
        return true;
    };
    const auto conflict_submit = [&](const Block&) {
        ++conflict_submits;
        return MineSubmission{true, 201, {}, 0};
    };
    const auto conflict_result = mine_remote_block(local_conflict, alice.address(), conflict_fetch,
                                                  conflict_submit, 2, {});
    require(conflict_result.accepted, "conflicting pending payment blocked mining: " + conflict_result.error);
    require(conflict_submits == 1, "mining did not submit the block after dropping the conflicting payment");
    require(conflict_result.pending_total == 1 && conflict_result.pending_dropped == 1 &&
                conflict_result.dropped.size() == 1,
            "conflicting pending payment was not reported as dropped");
    require(conflict_result.dropped[0].id == pending_conflict.id(),
            "dropped pending payment has the wrong transaction id");
    require(conflict_result.dropped[0].reason.find("already spent") != std::string::npos,
            "dropped pending payment had an unclear reason: " + conflict_result.dropped[0].reason);
    require(conflict_result.candidate.mempool().empty() &&
                !conflict_result.candidate.has_confirmed_transaction(pending_conflict.id()),
            "dropped pending payment remained in the candidate mempool");
    require(conflict_result.candidate.height() == conflict_relay.height() + 1,
            "accepted candidate did not extend the peer chain");
    require(local_conflict.mempool().contains(pending_conflict.id()),
            "remote mining mutated the caller's local chain");
}

void cancellable_mining() {
    const auto alice = KeyPair::generate();

    // Proof-of-work progress is reported and a block found before any
    // cancellation check still completes normally.
    Blockchain mined;
    std::uint64_t reported_tries = 0;
    int progress_calls = 0;
    const auto block = mined.mine(alice.address(), nullptr, [&](std::uint64_t tries) {
        ++progress_calls;
        reported_tries = tries;
    });
    require(block.height == 1 && mined.height() == 1, "progress mining did not add the block");
    require(progress_calls >= 1 && reported_tries >= 1, "mining progress was not reported");

    // A pre-set cancellation flag stops before any work is done.
    {
        std::atomic<bool> cancel{true};
        Blockchain untouched;
        untouched.mine(alice.address());
        const auto tip = untouched.tip().hash();
        const auto utxo_count = untouched.utxos().size();
        bool cancelled = false;
        try {
            untouched.mine(alice.address(), &cancel);
        } catch (const MiningCancelled&) {
            cancelled = true;
        }
        require(cancelled, "pre-set cancel flag did not stop mining");
        require(untouched.height() == 1 && untouched.tip().hash() == tip && untouched.utxos().size() == utxo_count,
                "cancelled mining modified the chain");
        require(untouched.validate_chain(), "chain invalid after cancelled mining");
    }

    // Cancelling from the progress callback stops proof-of-work and leaves the
    // chain untouched.  A block can occasionally be found before the first
    // cancellation check, so repeat until the cancelled path is exercised.
    // Each attempt uses a fresh miner key: reusing the same address and second
    // would rebuild the identical header and repeat the same nonce search
    // twenty times.
    bool observed_cancel = false;
    for (int attempt = 0; attempt < 20 && !observed_cancel; ++attempt) {
        const auto miner = KeyPair::generate();
        Blockchain chain;
        chain.mine(miner.address());
        const auto tip = chain.tip().hash();
        const auto balance = chain.balance(miner.address());
        std::atomic<bool> cancel{false};
        bool cancelled = false;
        try {
            chain.mine(miner.address(), &cancel, [&](std::uint64_t) { cancel.store(true); });
        } catch (const MiningCancelled&) {
            cancelled = true;
        }
        if (cancelled) {
            observed_cancel = true;
            require(chain.height() == 1 && chain.tip().hash() == tip && chain.balance(miner.address()) == balance,
                    "progress-cancelled mining modified the chain");
        } else {
            require(chain.height() == 2, "uncancelled mining did not add the block");
        }
    }
    require(observed_cancel, "progress callback never cancelled mining");

    // mine_remote_block honours the cancel flag before fetching anything.
    {
        Blockchain local;
        local.mine(alice.address());
        std::atomic<bool> cancel{true};
        int fetches = 0;
        int submits = 0;
        const auto result = mine_remote_block(
            local, alice.address(),
            [&](Blockchain&, const Blockchain&, std::string*) {
                ++fetches;
                return true;
            },
            [&](const Block&) {
                ++submits;
                return MineSubmission{true, 201, {}, 0};
            },
            4, {}, &cancel);
        require(result.cancelled && !result.accepted, "pre-set remote cancel flag was ignored");
        require(fetches == 0 && submits == 0, "cancelled remote mining still used the network");
        require(local.height() == 1, "cancelled remote mining changed the local chain");
    }

    // Cancelling while a fetch is running aborts before mining or submitting.
    {
        Blockchain local;
        local.mine(alice.address());
        std::atomic<bool> cancel{false};
        int submits = 0;
        const auto result = mine_remote_block(
            local, alice.address(),
            [&](Blockchain&, const Blockchain&, std::string*) {
                cancel.store(true);
                return false;
            },
            [&](const Block&) {
                ++submits;
                return MineSubmission{true, 201, {}, 0};
            },
            4, {}, &cancel);
        require(result.cancelled && !result.accepted, "cancel during fetch was reported as a normal failure");
        require(submits == 0, "cancelled fetch still submitted a block");
    }

    // Cancelling during the back-off sleep after a 429 stops the retry loop.
    {
        Blockchain local;
        local.mine(alice.address());
        Blockchain relay;
        relay.mine(alice.address());
        relay.mine(alice.address());
        std::atomic<bool> cancel{false};
        int submits = 0;
        int sleeps = 0;
        const auto result = mine_remote_block(
            local, alice.address(),
            [&](Blockchain& candidate, const Blockchain&, std::string*) {
                candidate = relay;
                return true;
            },
            [&](const Block&) {
                ++submits;
                return MineSubmission{false, 429, "slow down", 3};
            },
            4,
            [&](int) {
                ++sleeps;
                cancel.store(true);
            },
            &cancel);
        require(result.cancelled && !result.accepted, "cancel during 429 back-off was ignored");
        require(submits == 1 && sleeps == 1, "429 back-off kept retrying after cancellation");
    }
}

void coinbase_fast_path_keeps_validation() {
    const auto alice = KeyPair::generate();
    const auto bob = KeyPair::generate();
    Blockchain chain;
    for (int i = 0; i < 101; ++i) chain.mine(alice.address());
    const auto payment = create_transaction(chain, alice, {{bob.address(), 5 * COIN}}, 1000);
    std::string error;
    require(chain.submit_transaction(payment, &error), "payment rejected: " + error);
    const auto with_tx = chain.mine(alice.address());
    require(with_tx.transactions.size() == 2, "mined block did not include the payment");
    const auto before_tip = chain.tip().hash();
    const auto before_alice = chain.balance(alice.address());
    const auto before_bob = chain.balance(bob.address());
    const auto before_utxos = chain.utxos().size();

    // An invalid block must be rejected without touching the UTXO set.  Mine it
    // on a throwaway copy so the receiving chain never knows the valid version,
    // then redo proof-of-work for the inflated coinbase (this early the target
    // is the easy limit, so only a few hundred hashes are needed).
    Blockchain scratch = chain;
    auto bad = scratch.mine(alice.address());
    bad.transactions.front().outputs.front().amount += 1;
    bad.header.merkle_root = Blockchain::merkle_root(bad.transactions);
    while (!meets_bits(bad.header.hash(), bad.header.bits)) ++bad.header.nonce;
    require(!chain.accept_block(bad, &error), "block with inflated coinbase was accepted");
    require(!error.empty(), "rejected block had no error");
    require(chain.tip().hash() == before_tip && chain.height() == with_tx.height,
            "rejected block moved the active tip");
    require(chain.utxos().size() == before_utxos && chain.balance(alice.address()) == before_alice &&
                chain.balance(bob.address()) == before_bob,
            "rejected block changed the UTXO set");
    require(chain.validate_chain(&error), "chain invalid after rejecting a block: " + error);

    // A valid coinbase-only block is still accepted after the rejected one.
    const auto next = chain.mine(alice.address());
    require(chain.height() == with_tx.height + 1 && chain.tip().hash() == next.hash(),
            "valid block was not connected after a rejected block");
    require(chain.validate_chain(&error), "chain invalid after connecting blocks: " + error);
}

void mempool_minimum_fee_policy() {
    const auto& fixture = policy_fixture();
    const auto& alice = fixture.alice;
    const auto chain = fixture.chain;
    const auto coins = chain.spendable_coins(alice.address());
    require(coins.size() == 8, "fixture did not produce eight spendable coins");
    const auto bob = KeyPair::generate();
    const auto payment = make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), 10 * COIN,
                                      12'345);
    const auto fee_rate = 12'345 / static_cast<std::int64_t>(payment.serialized_size());
    require(fee_rate > 0, "test setup: fee rate is zero");

    std::string error;
    auto strict = load_with_policy(chain, MempoolPolicy{fee_rate + 1, MAX_MEMPOOL_TRANSACTIONS,
                                                        MAX_MEMPOOL_BYTES});
    require(!strict.submit_transaction(payment, &error), "low-fee transaction was accepted");
    require(error.find("below the minimum") != std::string::npos, "unexpected low-fee error: " + error);
    require(strict.mempool().empty(), "rejected low-fee transaction entered the mempool");

    auto threshold = load_with_policy(chain, MempoolPolicy{fee_rate, MAX_MEMPOOL_TRANSACTIONS,
                                                          MAX_MEMPOOL_BYTES});
    require(threshold.submit_transaction(payment, &error), "threshold fee transaction rejected: " + error);
    require(threshold.mempool().contains(payment.id()), "threshold fee transaction missing from mempool");

    auto plain = load_with_policy(chain);
    const auto zero_fee = make_payment(alice, coins[1].first, coins[1].second.amount, bob.address(), COIN, 0);
    require(plain.submit_transaction(zero_fee, &error), "default policy rejected zero-fee transaction: " + error);

    // Saved mempool entries bypass admission policy even when the reloaded
    // policy is stricter than both the fee floor and the size caps.
    auto with_payment = load_with_policy(chain);
    require(with_payment.submit_transaction(payment, &error), "reload setup payment rejected: " + error);
    auto reloaded = load_with_policy(with_payment, MempoolPolicy{1'000'000, 1, 1});
    require(reloaded.mempool().size() == 1 && reloaded.mempool().contains(payment.id()),
            "saved mempool payment was dropped by a stricter policy");
    require(reloaded.mempool_policy().min_fee_rate == 1'000'000 &&
                reloaded.mempool_policy().max_transactions == 1 && reloaded.mempool_policy().max_bytes == 1,
            "loaded mempool policy was not preserved");
    require(!reloaded.submit_transaction(zero_fee, &error),
            "zero-fee transaction accepted under strict reloaded policy");
    require(error.find("below the minimum") != std::string::npos, "unexpected reloaded-policy error: " + error);
    require(reloaded.mempool().size() == 1, "rejected transaction changed the reloaded mempool");
    require(reloaded.validate_chain(&error), "reloaded chain invalid: " + error);

    const auto rejects_policy = [](MempoolPolicy policy) {
        try {
            Blockchain rejected(policy);
        } catch (const std::invalid_argument&) {
            return true;
        } catch (...) {
        }
        return false;
    };
    require(rejects_policy(MempoolPolicy{-1, MAX_MEMPOOL_TRANSACTIONS, MAX_MEMPOOL_BYTES}),
            "negative minimum fee rate was accepted");
    require(rejects_policy(MempoolPolicy{MAX_MONEY + 1, MAX_MEMPOOL_TRANSACTIONS, MAX_MEMPOOL_BYTES}),
            "minimum fee rate above MAX_MONEY was accepted");
    require(rejects_policy(MempoolPolicy{0, 0, MAX_MEMPOOL_BYTES}), "zero transaction limit was accepted");
    require(rejects_policy(MempoolPolicy{0, MAX_MEMPOOL_TRANSACTIONS, 0}), "zero byte limit was accepted");
}

void mempool_replacement_policy() {
    const auto& fixture = policy_fixture();
    const auto& alice = fixture.alice;
    const auto bob = KeyPair::generate();
    const auto carol = KeyPair::generate();

    // Single conflict: fee and fee rate must both strictly improve.
    {
        auto node = load_with_policy(fixture.chain);
        const auto coins = node.spendable_coins(alice.address());
        const auto funding = coins[0];
        std::string error;
        const auto original =
            make_payment(alice, funding.first, funding.second.amount, bob.address(), 10 * COIN, 2'000);
        require(node.submit_transaction(original, &error), "original payment rejected: " + error);
        const auto original_id = original.id();

        // One output gives a higher fee rate with a lower total fee.
        const auto smaller = make_payment(alice, funding.first, funding.second.amount, bob.address(),
                                          funding.second.amount - 1'990, 1'990);
        require(smaller.outputs.size() == 1, "test setup: smaller should have no change");
        require(1'990 * original.serialized_size() > 2'000 * smaller.serialized_size(),
                "test setup: smaller should have the higher fee rate");
        require(!node.submit_transaction(smaller, &error), "replacement with a lower total fee was accepted");
        require(error.find("replacement fee must exceed the combined fee") != std::string::npos,
                "unexpected lower-fee replacement error: " + error);
        require(node.mempool().size() == 1 && node.mempool().contains(original_id),
                "failed replacement changed the mempool");

        // A higher total fee spread over many more bytes loses on fee rate.
        std::vector<std::pair<std::string, std::int64_t>> bulky_outputs{{carol.address(), COIN}};
        for (int i = 0; i < 20; ++i) bulky_outputs.push_back({bob.address(), 1'000});
        bulky_outputs.push_back({alice.address(), funding.second.amount - COIN - 20 * 1'000 - 2'500});
        const auto bulky = make_transaction(alice, {{funding.first, funding.second.amount}}, bulky_outputs);
        require(2'500 * original.serialized_size() < 2'000 * bulky.serialized_size(),
                "test setup: bulky should have the lower fee rate");
        require(!node.submit_transaction(bulky, &error), "replacement with a lower fee rate was accepted");
        require(error.find("replacement fee rate must exceed every replaced transaction") != std::string::npos,
                "unexpected low-rate replacement error: " + error);
        require(node.mempool().size() == 1 && node.mempool().contains(original_id),
                "failed rate replacement changed the mempool");

        const auto better = make_payment(alice, funding.first, funding.second.amount, carol.address(), 20 * COIN,
                                         3'000);
        require(node.submit_transaction(better, &error), "valid replacement rejected: " + error);
        require(node.mempool().size() == 1 && node.mempool().contains(better.id()),
                "replacement did not replace the original transaction");
        require(!node.mempool().contains(original_id), "original remained after replacement");
        const auto block = node.mine(alice.address());
        require(block.transactions.size() == 2, "block did not include just coinbase and replacement");
        require(node.balance(carol.address()) == 20 * COIN, "replacement payment missing after mining");
        require(node.balance(bob.address()) == 0, "replaced payment was confirmed");
        require(node.validate_chain(&error), "chain invalid after replacement: " + error);
    }

    // Conflict with a parent also replaces every descendant, and the combined
    // fee plus each replaced transaction's fee rate must be beaten.
    {
        auto node = load_with_policy(fixture.chain);
        const auto coins = node.spendable_coins(alice.address());
        const auto funding = coins[0];
        std::string error;
        const auto parent =
            make_payment(alice, funding.first, funding.second.amount, bob.address(), 10 * COIN, 1'000);
        const auto parent_id = parent.id();
        require(node.submit_transaction(parent, &error), "parent payment rejected: " + error);
        const auto parent_change = funding.second.amount - 10 * COIN - 1'000;
        const auto child = make_payment(alice, OutPoint{parent_id, 1}, parent_change, carol.address(), 20 * COIN,
                                        20'000);
        const auto child_id = child.id();
        require(node.submit_transaction(child, &error), "child payment rejected: " + error);
        require(node.mempool().size() == 2, "parent and child are not both pending");
        const auto child_size = child.serialized_size();
        const std::int64_t combined = 21'000;

        // Beats each individual fee rate and the parent's fee, but not their sum.
        const auto almost = make_payment(alice, funding.first, funding.second.amount, carol.address(), 20 * COIN,
                                         combined - 100);
        require((combined - 100) * parent.serialized_size() > 1'000 * almost.serialized_size(),
                "test setup: almost should beat the parent fee rate");
        require((combined - 100) * child_size > 20'000 * almost.serialized_size(),
                "test setup: almost should beat the child fee rate");
        require(!node.submit_transaction(almost, &error),
                "replacement without beating the combined fee was accepted");
        require(error.find("replacement fee must exceed the combined fee") != std::string::npos,
                "unexpected combined-fee error: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(parent_id) &&
                    node.mempool().contains(child_id),
                "failed combined-fee replacement changed the mempool");

        // Beats the combined fee, but its bulky size drops the rate below the
        // high-rate child: rejected without removing anything.
        std::vector<std::pair<std::string, std::int64_t>> bulky_outputs{{carol.address(), 20 * COIN}};
        for (int i = 0; i < 24; ++i) bulky_outputs.push_back({bob.address(), 1'000});
        bulky_outputs.push_back({alice.address(), funding.second.amount - 20 * COIN - 24 * 1'000 - 25'000});
        const auto low_rate = make_transaction(alice, {{funding.first, funding.second.amount}}, bulky_outputs);
        require(25'000 > combined, "test setup: low rate fee should beat the combined fee");
        require(25'000 * child_size < 20'000 * low_rate.serialized_size(),
                "test setup: low rate should lose to the child fee rate");
        require(!node.submit_transaction(low_rate, &error), "low-rate descendant replacement was accepted");
        require(error.find("replacement fee rate must exceed every replaced transaction") != std::string::npos,
                "unexpected low-rate descendant error: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(parent_id) &&
                    node.mempool().contains(child_id),
                "failed low-rate replacement changed the mempool");

        const auto replacement =
            make_payment(alice, funding.first, funding.second.amount, carol.address(), 30 * COIN, combined + 500);
        require(node.submit_transaction(replacement, &error), "descendant replacement rejected: " + error);
        require(node.mempool().size() == 1 && node.mempool().contains(replacement.id()),
                "descendant replacement did not replace parent and child");
        require(!node.mempool().contains(parent_id) && !node.mempool().contains(child_id),
                "replaced parent or child remained in the mempool");
        const auto block = node.mine(alice.address());
        require(block.transactions.size() == 2, "block did not include just coinbase and replacement");
        require(node.balance(bob.address()) == 0, "replaced parent or child payment was confirmed");
        require(node.balance(carol.address()) == 30 * COIN, "descendant replacement payment missing");
        require(node.validate_chain(&error), "chain invalid after descendant replacement: " + error);
    }
}

void mempool_eviction_policy() {
    const auto& fixture = policy_fixture();
    const auto& alice = fixture.alice;
    const auto bob = KeyPair::generate();

    // Transaction-count limit: a fee rate that cannot beat the lowest leaf is
    // rejected; a higher one evicts just that leaf.
    {
        auto node = load_with_policy(fixture.chain, MempoolPolicy{0, 2, MAX_MEMPOOL_BYTES});
        const auto coins = node.spendable_coins(alice.address());
        std::string error;
        const auto low = make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), COIN, 100);
        const auto medium =
            make_payment(alice, coins[1].first, coins[1].second.amount, bob.address(), COIN, 2'000);
        require(node.submit_transaction(low, &error), "low-rate setup payment rejected: " + error);
        require(node.submit_transaction(medium, &error), "medium-rate setup payment rejected: " + error);

        const auto too_low = make_payment(alice, coins[2].first, coins[2].second.amount, bob.address(), COIN, 50);
        require(50 * low.serialized_size() < 100 * too_low.serialized_size(),
                "test setup: too-low should lose to the low leaf fee rate");
        require(!node.submit_transaction(too_low, &error), "too-low fee transaction was accepted");
        require(error.find("mempool is full: fee rate is too low") != std::string::npos,
                "unexpected full-mempool error: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(low.id()) &&
                    node.mempool().contains(medium.id()),
                "failed count-limit admission changed the mempool");

        const auto high = make_payment(alice, coins[2].first, coins[2].second.amount, bob.address(), COIN, 5'000);
        require(node.submit_transaction(high, &error), "high-rate transaction rejected: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(medium.id()) &&
                    node.mempool().contains(high.id()),
                "count-limit eviction did not keep the two highest-rate transactions");
        require(!node.mempool().contains(low.id()), "lowest-rate leaf was not evicted");
    }

    // Equal fee rates evict the oldest leaf first.
    {
        auto node = load_with_policy(fixture.chain, MempoolPolicy{0, 2, MAX_MEMPOOL_BYTES});
        const auto coins = node.spendable_coins(alice.address());
        struct Candidate {
            std::size_t coin;
            SignedTransaction transaction;
        };
        std::map<std::size_t, std::vector<Candidate>> by_size;
        std::optional<SignedTransaction> first;
        std::optional<SignedTransaction> second;
        for (int offset = 0; offset < 400 && !second.has_value(); ++offset) {
            const auto coin_index = static_cast<std::size_t>(offset) % 4;
            const auto transaction =
                make_payment(alice, coins[coin_index].first, coins[coin_index].second.amount, bob.address(),
                             2 * COIN + offset, 10'000);
            auto& group = by_size[transaction.serialized_size()];
            for (const auto& candidate : group) {
                if (candidate.coin == coin_index) continue;
                first = candidate.transaction;
                second = transaction;
                break;
            }
            if (!second.has_value()) group.push_back(Candidate{coin_index, transaction});
        }
        require(first.has_value() && second.has_value(),
                "could not build equal-fee-rate test payments for the tie test");
        require(first->serialized_size() == second->serialized_size(),
                "tie test setup transactions differ in size");
        std::string error;
        require(node.submit_transaction(*first, &error), "first tie payment rejected: " + error);
        require(node.submit_transaction(*second, &error), "second tie payment rejected: " + error);
        const auto higher = make_payment(alice, coins[4].first, coins[4].second.amount, bob.address(), 3 * COIN,
                                         30'000);
        require(30'000 * second->serialized_size() > 10'000 * higher.serialized_size(),
                "test setup: higher should beat the tied fee rate");
        require(node.submit_transaction(higher, &error), "higher-rate payment rejected: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(second->id()) &&
                    node.mempool().contains(higher.id()),
                "equal-rate eviction did not keep the newer leaf and higher-rate transaction");
        require(!node.mempool().contains(first->id()), "oldest equal-rate leaf was not evicted");
    }

    // Byte limit: evicts the lowest-fee-rate leaf when the new transaction does
    // not fit in the remaining byte budget.
    {
        const auto coins = fixture.chain.spendable_coins(alice.address());
        const auto tx_a = make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), COIN, 100);
        const auto tx_b = make_payment(alice, coins[1].first, coins[1].second.amount, bob.address(), COIN, 5'000);
        const auto tx_c = make_payment(alice, coins[2].first, coins[2].second.amount, bob.address(), COIN, 2'000);
        const auto size_a = tx_a.serialized_size();
        const auto size_b = tx_b.serialized_size();
        const auto size_c = tx_c.serialized_size();
        require(size_c > 10 && size_c <= size_a + 10, "test setup: unexpected byte-limit sizes");
        require(2'000 * size_a > 100 * size_c, "test setup: byte test tx C should beat tx A");
        require(2'000 * size_b < 5'000 * size_c, "test setup: byte test tx B should beat tx C");
        std::string error;
        auto pre = load_with_policy(fixture.chain);
        require(pre.submit_transaction(tx_a, &error), "byte-limit setup tx A rejected: " + error);
        require(pre.submit_transaction(tx_b, &error), "byte-limit setup tx B rejected: " + error);
        auto node = load_with_policy(pre, MempoolPolicy{0, MAX_MEMPOOL_TRANSACTIONS, size_a + size_b + 10});
        require(node.mempool().size() == 2, "byte-limit preloaded mempool was not retained");
        require(node.submit_transaction(tx_c, &error), "byte-limit transaction rejected: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(tx_b.id()) &&
                    node.mempool().contains(tx_c.id()),
                "byte-limit eviction kept the wrong transactions");
        require(!node.mempool().contains(tx_a.id()), "byte-limit eviction did not remove the lowest-rate leaf");
    }

    // Evictions are staged: if a later required eviction fails the fee-rate
    // check, removing the earlier leaf is not committed.
    {
        const auto coins = fixture.chain.spendable_coins(alice.address());
        const auto tx_a = make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), COIN, 100);
        const auto tx_b = make_payment(alice, coins[1].first, coins[1].second.amount, bob.address(), COIN, 20'000);
        const auto tx_c = make_payment(alice, coins[2].first, coins[2].second.amount, bob.address(), COIN, 2'000);
        require(2'000 * tx_b.serialized_size() < 20'000 * tx_c.serialized_size(),
                "test setup: atomic tx C should lose to tx B");
        std::string error;
        auto pre = load_with_policy(fixture.chain);
        require(pre.submit_transaction(tx_a, &error), "atomic setup tx A rejected: " + error);
        require(pre.submit_transaction(tx_b, &error), "atomic setup tx B rejected: " + error);
        auto node = load_with_policy(pre, MempoolPolicy{0, 1, MAX_MEMPOOL_BYTES});
        require(node.mempool().size() == 2, "atomic test setup did not retain both loaded transactions");
        require(!node.submit_transaction(tx_c, &error), "tx C accepted despite failing the second required eviction");
        require(error.find("fee rate is too low") != std::string::npos, "unexpected atomic eviction error: " + error);
        require(node.mempool().size() == 2 && node.mempool().contains(tx_a.id()) &&
                    node.mempool().contains(tx_b.id()),
                "failed eviction was not atomic");
        require(!node.mempool().contains(tx_c.id()), "rejected tx C entered the mempool");
    }

    // Ancestors of the new transaction cannot be evicted, even though they are
    // leaves with lower fee rates than the independent leaf.
    {
        auto node = load_with_policy(fixture.chain, MempoolPolicy{0, 3, MAX_MEMPOOL_BYTES});
        const auto coins = node.spendable_coins(alice.address());
        std::string error;
        const auto parent =
            make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), 10 * COIN, 1'000);
        const auto parent_id = parent.id();
        require(node.submit_transaction(parent, &error), "ancestor parent rejected: " + error);
        const auto parent_change = coins[0].second.amount - 10 * COIN - 1'000;
        const auto middle = make_payment(alice, OutPoint{parent_id, 1}, parent_change, bob.address(), 10 * COIN,
                                         1'000);
        const auto middle_id = middle.id();
        require(node.submit_transaction(middle, &error), "ancestor middle rejected: " + error);
        const auto middle_change = parent_change - 10 * COIN - 1'000;
        const auto leaf =
            make_payment(alice, coins[1].first, coins[1].second.amount, bob.address(), 10 * COIN, 12'000);
        const auto leaf_id = leaf.id();
        require(node.submit_transaction(leaf, &error), "independent leaf rejected: " + error);
        require(node.mempool_transactions().size() == 3, "ancestor test setup mempool size is wrong");

        const auto low_child = make_payment(alice, OutPoint{middle_id, 1}, middle_change, bob.address(), 10 * COIN,
                                            5'000);
        require(5'000 * leaf.serialized_size() < 12'000 * low_child.serialized_size(),
                "test setup: low child should lose to leaf fee rate");
        require(!node.submit_transaction(low_child, &error), "low-rate child was accepted");
        require(error.find("fee rate is too low") != std::string::npos, "unexpected ancestor error: " + error);
        require(node.mempool().size() == 3, "failed child admission changed the mempool");

        const auto good_child = make_payment(alice, OutPoint{middle_id, 1}, middle_change, bob.address(), 10 * COIN,
                                             20'000);
        require(20'000 * leaf.serialized_size() > 12'000 * good_child.serialized_size(),
                "test setup: good child should beat leaf fee rate");
        require(node.submit_transaction(good_child, &error), "high-rate child rejected: " + error);
        require(node.mempool().size() == 3 && node.mempool().contains(parent_id) &&
                    node.mempool().contains(middle_id) && node.mempool().contains(good_child.id()),
                "high-rate child evicted an ancestor or missed admission");
        require(!node.mempool().contains(leaf_id), "independent leaf was not evicted");
        const auto block = node.mine(alice.address());
        require(block.transactions.size() == 4, "block did not include coinbase, parent, middle and child");
        require(node.balance(bob.address()) == 30 * COIN, "pending chain payments missing after mining");
        require(node.validate_chain(&error), "chain invalid after ancestor-protected eviction: " + error);
    }
}

void mempool_policy_reorganization() {
    const auto& fixture = policy_fixture();
    const auto& alice = fixture.alice;
    const auto bob = KeyPair::generate();
    auto base = load_with_policy(fixture.chain);
    const auto coins = base.spendable_coins(alice.address());
    std::string error;
    const auto payment = make_payment(alice, coins[0].first, coins[0].second.amount, bob.address(), COIN, 0);
    require(base.submit_transaction(payment, &error), "zero-fee setup payment rejected: " + error);
    const auto payment_id = payment.id();
    auto strict = load_with_policy(base, MempoolPolicy{1'000'000, 1, MAX_MEMPOOL_BYTES});
    require(strict.mempool().size() == 1 && strict.mempool().contains(payment_id),
            "strict load did not retain the saved payment");

    // A competing branch forks before the split block and keeps the block 2
    // coinbase that the pending payment spends.
    Blockchain branch;
    for (std::size_t i = 1; i <= 100; ++i)
        require(branch.accept_block(strict.chain()[i], &error), "branch replay block rejected: " + error);
    for (int i = 0; i < 4; ++i) branch.mine(bob.address());
    require(branch.height() == 104, "competing branch has the wrong height");
    for (std::size_t i = 101; i <= 104; ++i)
        require(strict.accept_block(branch.chain()[i], &error), "competing branch block rejected: " + error);
    require(strict.height() == 104, "strict node did not reorganize to the longer branch");
    require(strict.mempool().size() == 1 && strict.mempool().contains(payment_id),
            "valid pending payment was dropped during reorganization under strict policy");
    require(strict.mempool_policy().min_fee_rate == 1'000'000 &&
                strict.mempool_policy().max_transactions == 1,
            "reorganization changed the node's mempool policy");

    // New admissions on the reorganized node still enforce the strict policy.
    const auto remaining = strict.spendable_coins(alice.address());
    require(!remaining.empty(), "reorganized node has no spendable coin for admission check");
    const auto cheap = make_payment(alice, remaining[0].first, remaining[0].second.amount, bob.address(), COIN, 0);
    require(!strict.submit_transaction(cheap, &error), "new zero-fee payment accepted after reorganization");
    require(error.find("below the minimum") != std::string::npos, "unexpected post-reorg error: " + error);
    require(strict.mempool().size() == 1, "rejected payment changed the post-reorg mempool");
    require(strict.validate_chain(&error), "reorganized chain invalid: " + error);
}

} // namespace

int main() {
    int failures = 0;
    const auto run = [&failures](const char* name, auto function) {
        try {
            test(name, function);
        } catch (const std::exception&) {
            ++failures;
        }
    };
    run("crypto vectors", crypto_vectors);
    run("amount roundtrip", amount_roundtrip);
    run("subsidy schedule", subsidy_schedule);
    run("genesis is pinned", genesis_is_pinned);
    run("mining and maturity", mining_and_maturity);
    run("spending, fees and persistence", spending_fees_and_persistence);
    run("rejects bad transactions", rejects_bad_transactions);
    run("block acceptance", block_acceptance);
    run("fork choice reorganization", fork_choice_reorganization);
    run("javascript compatibility vector", javascript_compatibility_vector);
    run("wallet file roundtrip", wallet_file_roundtrip);
    run("encrypted wallet roundtrip", encrypted_wallet_roundtrip);
    run("HD derivation vectors", hd_derivation_vectors);
    run("HD wallet roundtrip", hd_wallet_roundtrip);
    run("HD payment across addresses", hd_payment_across_addresses);
    run("pending spends leave spendable", pending_spends_leave_spendable);
    run("transaction selection respects size limit", transaction_selection_respects_size_limit);
    run("HD pending spends leave spendable", hd_pending_spends_leave_spendable);
    run("HD transaction selection respects size limit", hd_transaction_selection_respects_size_limit);
    run("wallet coin inspection", wallet_coin_inspection);
    run("wallet account report", wallet_account_report);
    run("payment request URIs", payment_request_roundtrip);
    run("market quote parsing", market_quote_parsing);
    run("chain import", chain_import_roundtrip);
    run("remote mining keeps pending payment", remote_mining_keeps_pending_payment);
    run("cancellable mining", cancellable_mining);
    run("coinbase fast path keeps validation", coinbase_fast_path_keeps_validation);
    run("merkle commitment", merkle_commitment);
    run("wire encoding roundtrip", wire_encoding_roundtrip);
    run("http peer transport", http_peer_transport);
    run("peer address rules", peer_address_rules);
    run("peer gossip discovery", peer_gossip_discovery);
    run("peer gossip filtering and cap", peer_gossip_filtering_and_cap);
    run("public relay mode", public_relay_mode);
    run("public relay accepts transactions", public_relay_accepts_transactions);
    run("mempool minimum fee policy", mempool_minimum_fee_policy);
    run("mempool replacement policy", mempool_replacement_policy);
    run("mempool eviction policy", mempool_eviction_policy);
    run("mempool policy across reorganization", mempool_policy_reorganization);
    if (failures != 0) {
        std::cout << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
