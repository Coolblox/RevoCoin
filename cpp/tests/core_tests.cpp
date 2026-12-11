#include "revocoin/chain.hpp"
#include "revocoin/crypto.hpp"
#include "revocoin/wallet.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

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
}

void amount_roundtrip() {
    require(parse_amount("50") == 50 * COIN, "integer amount");
    require(parse_amount("0.00000001") == 1, "one atomic unit");
    require(parse_amount("21000000") == MAX_MONEY, "maximum amount");
    require(format_amount(parse_amount("12.34567890")) == "12.34567890", "amount formatting");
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
    auto double_spend = transaction;
    double_spend.outputs.front().amount -= 1;
    for (std::size_t i = 0; i < double_spend.inputs.size(); ++i)
        double_spend.inputs[i].signature = alice.sign(double_spend.signature_hash(i));
    require(!chain.submit_transaction(double_spend, &error), "double spend entered the mempool");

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
    std::string error;
    require(!base.accept_block(first, &error), "block was accepted twice");
    const auto competing = right.mine(alice.address());
    require(!base.accept_block(competing, &error), "competing block at the same height was accepted");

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
    const auto loaded = Wallet::load(path);
    std::filesystem::remove(path);
    require(loaded.address() == wallet.address(), "wallet address changed after reload");
    require(loaded.key().secret_hex() == wallet.key().secret_hex(), "wallet secret changed after reload");
}

void merkle_commitment() {
    const auto alice = KeyPair::generate();
    Blockchain chain;
    const auto block = chain.mine(alice.address());
    require(Blockchain::merkle_root(block.transactions) == block.transactions.front().id(), "single-tx merkle root");
    require(block.header.merkle_root == Blockchain::merkle_root(block.transactions), "block merkle root mismatch");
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
    run("javascript compatibility vector", javascript_compatibility_vector);
    run("wallet file roundtrip", wallet_file_roundtrip);
    run("merkle commitment", merkle_commitment);
    if (failures != 0) {
        std::cout << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
