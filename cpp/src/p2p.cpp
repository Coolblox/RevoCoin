#include "revocoin/p2p.hpp"

#include "revocoin/crypto.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace revocoin::p2p {
namespace {

using json = nlohmann::json;
using namespace std::chrono_literals;

Hash256 hash_field(const json& value, const char* name) {
    if (!value.is_string()) throw std::invalid_argument(std::string(name) + " must be a hex string");
    const auto bytes = from_hex(value.get<std::string>());
    if (bytes.size() != 32) throw std::invalid_argument(std::string(name) + " must contain 32 bytes");
    Hash256 result{};
    std::copy(bytes.begin(), bytes.end(), result.begin());
    return result;
}

std::vector<std::uint8_t> bytes_field(const json& value, const char* name) {
    if (!value.is_string()) throw std::invalid_argument(std::string(name) + " must be a hex string");
    return from_hex(value.get<std::string>());
}

std::uint32_t u32_field(const json& value, const char* name) {
    if (!value.is_number_integer() && !value.is_number_unsigned())
        throw std::invalid_argument(std::string(name) + " must be an integer");
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument(std::string(name) + " is out of range");
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number < 0 || number > std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument(std::string(name) + " is out of range");
        return static_cast<std::uint32_t>(number);
    }
    return value.get<std::uint32_t>();
}

std::uint32_t optional_u32(const json& object, const char* name, std::uint32_t fallback) {
    return object.contains(name) ? u32_field(object.at(name), name) : fallback;
}

std::int64_t i64_field(const json& value, const char* name) {
    if (!value.is_number_integer() && !value.is_number_unsigned())
        throw std::invalid_argument(std::string(name) + " must be an integer");
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        throw std::invalid_argument(std::string(name) + " is out of range");
    return value.get<std::int64_t>();
}

SignedTransaction transaction_from_json(const json& value) {
    if (!value.is_object()) throw std::invalid_argument("a transaction must be a JSON object");
    SignedTransaction transaction;
    transaction.version = optional_u32(value, "version", 1);
    transaction.lock_time = optional_u32(value, "lockTime", 0);

    if (!value.contains("inputs") || !value.at("inputs").is_array())
        throw std::invalid_argument("a transaction needs an inputs array");
    if (!value.contains("outputs") || !value.at("outputs").is_array())
        throw std::invalid_argument("a transaction needs an outputs array");

    for (const auto& item : value.at("inputs")) {
        if (!item.is_object()) throw std::invalid_argument("a transaction input must be an object");
        if (!item.contains("txId")) throw std::invalid_argument("a transaction input needs a txId");
        TxIn input;
        input.previous_output.txid = hash_field(item.at("txId"), "txId");
        input.previous_output.index = optional_u32(item, "outputIndex", 0);
        if (item.contains("publicKey")) input.public_key = bytes_field(item.at("publicKey"), "publicKey");
        if (item.contains("signature")) input.signature = bytes_field(item.at("signature"), "signature");
        transaction.inputs.push_back(std::move(input));
    }

    for (const auto& item : value.at("outputs")) {
        if (!item.is_object()) throw std::invalid_argument("a transaction output must be an object");
        if (!item.contains("address") || !item.at("address").is_string())
            throw std::invalid_argument("a transaction output needs an address");
        const auto decoded = decode_address(item.at("address").get<std::string>());
        if (!decoded.has_value()) throw std::invalid_argument("a transaction output has an invalid address");
        if (!item.contains("amount")) throw std::invalid_argument("a transaction output needs an amount");
        transaction.outputs.push_back(TxOut{i64_field(item.at("amount"), "amount"), *decoded});
    }
    return transaction;
}

json transaction_to_json(const SignedTransaction& transaction) {
    json value;
    value["version"] = transaction.version;
    value["lockTime"] = transaction.lock_time;
    value["inputs"] = json::array();
    for (const auto& input : transaction.inputs) {
        value["inputs"].push_back({
            {"txId", hex(input.previous_output.txid)},
            {"outputIndex", input.previous_output.index},
            {"publicKey", hex(input.public_key)},
            {"signature", hex(input.signature)},
        });
    }
    value["outputs"] = json::array();
    for (const auto& output : transaction.outputs) {
        value["outputs"].push_back({
            {"address", encode_address(output.pubkey_hash)},
            {"amount", output.amount},
        });
    }
    return value;
}

Block block_from_json(const json& value) {
    if (!value.is_object()) throw std::invalid_argument("a block must be a JSON object");
    Block block;
    block.header.version = optional_u32(value, "version", 1);
    block.height = optional_u32(value, "height", 0);
    if (!value.contains("previousHash")) throw std::invalid_argument("a block needs a previousHash");
    if (!value.contains("merkleRoot")) throw std::invalid_argument("a block needs a merkleRoot");
    block.header.previous_hash = hash_field(value.at("previousHash"), "previousHash");
    block.header.merkle_root = hash_field(value.at("merkleRoot"), "merkleRoot");
    if (!value.contains("timestamp")) throw std::invalid_argument("a block needs a timestamp");
    if (!value.contains("bits")) throw std::invalid_argument("a block needs a bits value");
    block.header.timestamp = u32_field(value.at("timestamp"), "timestamp");
    block.header.bits = u32_field(value.at("bits"), "bits");
    block.header.nonce = optional_u32(value, "nonce", 0);
    if (!value.contains("transactions") || !value.at("transactions").is_array())
        throw std::invalid_argument("a block needs a transactions array");
    for (const auto& item : value.at("transactions"))
        block.transactions.push_back(transaction_from_json(item));
    return block;
}

json block_to_json(const Block& block) {
    json value;
    value["version"] = block.header.version;
    value["height"] = block.height;
    value["previousHash"] = hex(block.header.previous_hash);
    value["merkleRoot"] = hex(block.header.merkle_root);
    value["timestamp"] = block.header.timestamp;
    value["bits"] = block.header.bits;
    value["nonce"] = block.header.nonce;
    value["transactions"] = json::array();
    for (const auto& transaction : block.transactions)
        value["transactions"].push_back(transaction_to_json(transaction));
    return value;
}

json parse_body(const std::string& body) {
    if (body.empty()) throw std::invalid_argument("request body is empty");
    try {
        return json::parse(body);
    } catch (const json::parse_error& error) {
        throw std::invalid_argument(std::string("invalid JSON: ") + error.what());
    }
}

void send_json(httplib::Response& response, int status, const json& body) {
    response.status = status;
    response.set_content(body.dump(), "application/json; charset=utf-8");
}

void send_error(httplib::Response& response, int status, const std::string& message) {
    send_json(response, status, json{{"error", message}});
}

std::string normalize_peer(std::string peer) {
    while (!peer.empty() && peer.back() == '/') peer.pop_back();
    return peer;
}

} // namespace

std::string encode_block(const Block& block) { return block_to_json(block).dump(); }

Block decode_block(const std::string& text) { return block_from_json(parse_body(text)); }

std::string encode_transaction(const SignedTransaction& transaction) {
    return transaction_to_json(transaction).dump();
}

SignedTransaction decode_transaction(const std::string& text) {
    return transaction_from_json(parse_body(text));
}

class Server::Impl {
public:
    Impl(Blockchain& chain, Options options) : chain_(chain), options_(std::move(options)) {
        std::vector<std::string> peers;
        for (auto& peer : options_.peers) {
            auto normalized = normalize_peer(std::move(peer));
            if (!normalized.empty() && std::find(peers.begin(), peers.end(), normalized) == peers.end())
                peers.push_back(std::move(normalized));
        }
        options_.peers = std::move(peers);
    }

    ~Impl() { stop(); }

    bool start(std::string* error) {
        if (running_) return true;
        configure_routes();

        if (options_.port == 0) {
            bound_port_ = http_.bind_to_any_port(options_.host);
        } else if (http_.bind_to_port(options_.host, options_.port)) {
            bound_port_ = options_.port;
        }
        if (bound_port_ <= 0) {
            if (error != nullptr)
                *error = "cannot bind " + options_.host + ":" + std::to_string(options_.port);
            return false;
        }

        running_ = true;
        listener_ = std::thread([this] { http_.listen_after_bind(); });
        if (options_.auto_sync) syncer_ = std::thread([this] { sync_loop(); });
        return true;
    }

    void stop() {
        if (!running_.exchange(false)) return;
        http_.stop();
        {
            std::lock_guard lock(wake_mutex_);
        }
        wake_.notify_all();
        if (listener_.joinable()) listener_.join();
        if (syncer_.joinable()) syncer_.join();
    }

    void wait() {
        if (listener_.joinable()) listener_.join();
    }

    [[nodiscard]] int port() const { return bound_port_ > 0 ? bound_port_ : options_.port; }
    [[nodiscard]] bool running() const { return running_; }

    bool sync_once() {
        bool changed = false;
        for (const auto& peer : options_.peers) {
            try {
                httplib::Client client(peer);
                client.set_connection_timeout(2, 0);
                client.set_read_timeout(5, 0);
                const auto response = client.Get("/chain");
                if (!response || response->status != 200) continue;

                json state;
                try {
                    state = json::parse(response->body);
                } catch (const std::exception&) {
                    continue;
                }
                if (!state.is_object() || !state.contains("chain") || !state.at("chain").is_array())
                    continue;

                std::vector<Block> candidate;
                try {
                    candidate.reserve(state.at("chain").size());
                    for (const auto& item : state.at("chain")) candidate.push_back(block_from_json(item));
                } catch (const std::exception&) {
                    continue;
                }
                if (candidate.empty() || candidate.front().hash() != Blockchain::genesis_hash()) continue;

                std::vector<SignedTransaction> pending;
                if (state.contains("mempool") && state.at("mempool").is_array()) {
                    for (const auto& item : state.at("mempool")) {
                        try {
                            pending.push_back(transaction_from_json(item));
                        } catch (const std::exception&) {
                            // One malformed mempool entry does not invalidate the chain.
                        }
                    }
                }

                std::lock_guard lock(mutex_);
                const auto before = chain_.tip().hash();
                bool modified = false;
                for (std::size_t i = 1; i < candidate.size(); ++i) {
                    if (chain_.has_block(candidate[i].hash())) continue;
                    std::string ignored;
                    // Invalid or stale blocks are simply not imported.  Fork
                    // choice and replay validation happen inside accept_block.
                    (void)chain_.accept_block(candidate[i], &ignored);
                    modified = true;
                }
                for (const auto& transaction : pending) {
                    std::string ignored;
                    if (chain_.submit_transaction(transaction, &ignored)) modified = true;
                }
                if (chain_.tip().hash() != before) changed = true;
                if (modified) notify_change();
            } catch (const std::exception&) {
                // A peer being offline or malformed is normal; try again later.
            }
        }
        return changed;
    }

private:
    void sync_loop() {
        while (running_) {
            if (!options_.peers.empty()) sync_once();
            std::unique_lock lock(wake_mutex_);
            wake_.wait_for(lock, std::chrono::milliseconds(options_.sync_interval_ms),
                           [this] { return !running_.load(); });
        }
    }

    void notify_change() {
        try {
            options_.on_change();
        } catch (const std::exception& error) {
            std::cerr << "revocoin: cannot save chain: " << error.what() << "\n";
        }
    }

    void broadcast(const std::string& path, const std::string& body) {
        for (const auto& peer : options_.peers) {
            try {
                httplib::Client client(peer);
                client.set_connection_timeout(1, 0);
                client.set_read_timeout(1, 0);
                (void)client.Post(path, body, "application/json");
            } catch (const std::exception&) {
                // Gossip is best effort; the periodic pull repairs any gap.
            }
        }
    }

    void broadcast_block(const Block& block) { broadcast("/blocks", encode_block(block)); }
    void broadcast_transaction(const SignedTransaction& transaction) {
        broadcast("/transactions", encode_transaction(transaction));
    }

    void configure_routes() {
        http_.Get("/health", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            send_json(response, 200, json{
                {"ok", true},
                {"height", chain_.height()},
                {"tip", hash_to_string(chain_.tip().hash())},
                {"readOnly", options_.read_only},
            });
        });

        http_.Get("/status", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            const auto tip = chain_.tip().hash();
            send_json(response, 200, json{
                {"height", chain_.height()},
                {"tip", hex(tip)},
                {"genesis", hex(Blockchain::genesis_hash())},
                {"mempool", chain_.mempool().size()},
                {"utxos", chain_.utxos().size()},
                {"unspent", chain_.total_unspent()},
                {"nextBits", chain_.next_bits()},
                {"tipDisplay", hash_to_string(tip)},
                {"genesisDisplay", hash_to_string(Blockchain::genesis_hash())},
                {"readOnly", options_.read_only},
            });
        });

        http_.Get("/chain", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            json state;
            state["chain"] = json::array();
            for (const auto& block : chain_.chain()) state["chain"].push_back(block_to_json(block));
            state["mempool"] = json::array();
            for (const auto& [txid, transaction] : chain_.mempool()) {
                (void)txid;
                state["mempool"].push_back(transaction_to_json(transaction));
            }
            send_json(response, 200, state);
        });

        http_.Get("/mempool", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            json list = json::array();
            for (const auto& [txid, transaction] : chain_.mempool()) {
                (void)txid;
                list.push_back(transaction_to_json(transaction));
            }
            send_json(response, 200, list);
        });

        http_.Get("/balance", [this](const httplib::Request& request, httplib::Response& response) {
            const auto address = request.get_param_value("address");
            std::lock_guard lock(mutex_);
            send_json(response, 200, json{{"balance", chain_.balance(address)}});
        });

        http_.Get(R"(/balance/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
            const auto address = request.matches[1].str();
            std::lock_guard lock(mutex_);
            send_json(response, 200, json{{"balance", chain_.balance(address)}});
        });

        http_.Get(R"(/utxos/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
            const auto address = request.matches[1].str();
            std::lock_guard lock(mutex_);
            json coins = json::array();
            for (const auto& [outpoint, coin] : chain_.coins_for_address(address)) {
                coins.push_back({
                    {"txId", hex(outpoint.txid)},
                    {"outputIndex", outpoint.index},
                    {"amount", coin.amount},
                    {"address", encode_address(coin.pubkey_hash)},
                    {"height", coin.height},
                    {"coinbase", coin.coinbase},
                });
            }
            send_json(response, 200, coins);
        });

        http_.Get("/api/peers", [this](const httplib::Request&, httplib::Response& response) {
            send_json(response, 200, json{{"peers", options_.peers}});
        });

        http_.Post("/transactions", [this](const httplib::Request& request, httplib::Response& response) {
            try {
                if (options_.read_only) return send_error(response, 403, "this explorer is read-only");
                const auto transaction = transaction_from_json(parse_body(request.body));
                std::string error;
                {
                    std::lock_guard lock(mutex_);
                    if (!chain_.submit_transaction(transaction, &error))
                        return send_error(response, 400, error);
                    notify_change();
                }
                broadcast_transaction(transaction);
                send_json(response, 201, json{
                    {"txId", hex(transaction.id())},
                    {"txIdDisplay", hash_to_string(transaction.id())},
                });
            } catch (const std::exception& error) {
                send_error(response, 400, error.what());
            }
        });

        http_.Post("/blocks", [this](const httplib::Request& request, httplib::Response& response) {
            try {
                if (options_.read_only) return send_error(response, 403, "this explorer is read-only");
                const auto block = block_from_json(parse_body(request.body));
                std::string error;
                {
                    std::lock_guard lock(mutex_);
                    if (chain_.has_block(block.hash())) {
                        return send_json(response, 200, json{
                            {"hash", hex(block.hash())},
                            {"hashDisplay", hash_to_string(block.hash())},
                            {"known", true},
                        });
                    }
                    if (!chain_.accept_block(block, &error)) return send_error(response, 400, error);
                    notify_change();
                }
                broadcast_block(block);
                send_json(response, 201, json{
                    {"hash", hex(block.hash())},
                    {"hashDisplay", hash_to_string(block.hash())},
                });
            } catch (const std::exception& error) {
                send_error(response, 400, error.what());
            }
        });

        http_.Post("/mine", [this](const httplib::Request& request, httplib::Response& response) {
            try {
                if (options_.read_only) return send_error(response, 403, "this explorer is read-only");
                const auto body = parse_body(request.body);
                if (!body.contains("address") || !body.at("address").is_string())
                    return send_error(response, 400, "an address is required");
                const auto address = body.at("address").get<std::string>();
                if (!is_valid_address(address)) return send_error(response, 400, "invalid RevoCoin address");

                Block block;
                {
                    std::lock_guard lock(mutex_);
                    block = chain_.mine(address);
                    notify_change();
                }
                broadcast_block(block);
                send_json(response, 201, json{
                    {"hash", hex(block.hash())},
                    {"hashDisplay", hash_to_string(block.hash())},
                    {"block", block_to_json(block)},
                });
            } catch (const std::exception& error) {
                send_error(response, 400, error.what());
            }
        });
    }

    Blockchain& chain_;
    Options options_;
    httplib::Server http_;
    std::mutex mutex_;
    mutable std::mutex wake_mutex_;
    std::condition_variable wake_;
    std::atomic<bool> running_{false};
    std::thread listener_;
    std::thread syncer_;
    int bound_port_ = 0;
};

Server::Server(Blockchain& chain, Options options) : impl_(std::make_unique<Impl>(chain, std::move(options))) {}

Server::~Server() = default;

bool Server::start(std::string* error) { return impl_->start(error); }

void Server::stop() { impl_->stop(); }

void Server::wait() { impl_->wait(); }

int Server::port() const { return impl_->port(); }

bool Server::running() const { return impl_->running(); }

bool Server::sync_once() { return impl_->sync_once(); }

} // namespace revocoin::p2p
