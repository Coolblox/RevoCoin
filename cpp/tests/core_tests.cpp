#include "revocoin/chain.hpp"
#include "revocoin/crypto.hpp"
#include "revocoin/hd.hpp"
#include "revocoin/market.hpp"
#include "revocoin/p2p.hpp"
#include "revocoin/payment_uri.hpp"
#include "revocoin/wallet.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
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
    require(transaction && transaction->status == 403, "public relay accepted POST /transactions");
    require(chain.height() == 0, "public relay mutated its chain through a rejected route");

    Blockchain source;
    const auto block = source.mine(alice.address());
    const auto submitted = client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(submitted && submitted->status == 201, "public relay rejected a valid block");
    require(chain.height() == 1, "public relay did not connect the submitted block");
    require(chain.balance(alice.address()) == INITIAL_SUBSIDY, "public relay lost the miner reward");

    const auto duplicate = client.Post("/blocks", p2p::encode_block(block), "application/json");
    require(duplicate && duplicate->status == 200, "public relay did not treat a duplicate block as known");
    require(duplicate->body.find("\"known\":true") != std::string::npos, "duplicate response is missing known=true");
    server.stop();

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
    run("payment request URIs", payment_request_roundtrip);
    run("market quote parsing", market_quote_parsing);
    run("chain import", chain_import_roundtrip);
    run("merkle commitment", merkle_commitment);
    run("wire encoding roundtrip", wire_encoding_roundtrip);
    run("http peer transport", http_peer_transport);
    run("public relay mode", public_relay_mode);
    if (failures != 0) {
        std::cout << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
