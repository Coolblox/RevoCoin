#include "revocoin/p2p.hpp"

#include "revocoin/crypto.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <limits>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>

namespace revocoin::p2p {
namespace {

using json = nlohmann::json;
using namespace std::chrono_literals;

// Address gossip is polled at most once per minute per known peer, matching
// the JavaScript node's PEER_GOSSIP_INTERVAL_MS.
inline constexpr std::int64_t PEER_GOSSIP_INTERVAL_MS = 60'000;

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

std::uint64_t u64_field(const json& value, const char* name) {
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number >= 0) return static_cast<std::uint64_t>(number);
    }
    throw std::invalid_argument(std::string(name) + " must be a non-negative integer");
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

// A pending transaction's inputs stay in the UTXO set until a block includes
// the spend, so the HTTP API reports them as locked instead of spendable.
std::set<OutPoint> pending_spent_outpoints(const Blockchain& chain) {
    std::set<OutPoint> spent;
    for (const auto& [txid, transaction] : chain.mempool()) {
        (void)txid;
        for (const auto& input : transaction.inputs) spent.insert(input.previous_output);
    }
    return spent;
}

json balance_summary(const Blockchain& chain, const std::string& address, std::set<OutPoint>* pending_out) {
    auto pending = pending_spent_outpoints(chain);
    std::int64_t pending_locked = 0;
    for (const auto& [outpoint, coin] : chain.coins_for_address(address)) {
        if (pending.contains(outpoint)) pending_locked += coin.amount;
    }
    const auto balance = chain.balance(address);
    const auto spendable = chain.spendable_balance(address);
    if (pending_out != nullptr) *pending_out = std::move(pending);
    return json{
        {"balance", balance},
        {"spendable", spendable},
        {"pendingLocked", pending_locked},
        {"immature", std::max<std::int64_t>(0, balance - spendable - pending_locked)},
    };
}

// Peer address rules shared with the JavaScript node (src/peers.js).
struct ParsedPeer {
    std::string href;
    std::string scheme;
    std::string host;
};

std::string ascii_lower(std::string value) {
    for (auto& character : value) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return value;
}

bool all_digits(const std::string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](char character) {
        return character >= '0' && character <= '9';
    });
}

bool ends_with(const std::string& value, std::string_view suffix) {
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool valid_hostname(const std::string& host) {
    if (host.empty() || host.size() > 253) return false;
    std::size_t start = 0;
    while (true) {
        const auto dot = host.find('.', start);
        const auto label = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (label.empty() || label.size() > 63) return false;
        if (label.front() == '-' || label.back() == '-') return false;
        for (const char character : label) {
            if (!((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ||
                  character == '-'))
                return false;
        }
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return true;
}

std::optional<ParsedPeer> parse_peer_url(std::string raw) {
    const auto first = raw.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    const auto last = raw.find_last_not_of(" \t\r\n");
    raw = raw.substr(first, last - first + 1);
    while (!raw.empty() && raw.back() == '/') raw.pop_back();
    if (raw.empty() || raw.size() > 512) return std::nullopt;
    for (const char character : raw) {
        if (character == '?' || character == '#' || character == ' ' || character == '\t' ||
            character == '\r' || character == '\n')
            return std::nullopt;
    }
    const auto separator = raw.find("://");
    if (separator == std::string::npos || separator == 0) return std::nullopt;
    const auto scheme = ascii_lower(raw.substr(0, separator));
    if (scheme != "http" && scheme != "https") return std::nullopt;
    const auto authority = raw.substr(separator + 3);
    if (authority.empty() || authority.find('/') != std::string::npos ||
        authority.find('@') != std::string::npos)
        return std::nullopt;

    const auto normalize_port = [&](const std::string& text) -> std::optional<std::string> {
        if (!all_digits(text) || text.size() > 5) return std::nullopt;
        const auto number = std::stoul(text);
        if (number < 1 || number > 65'535) return std::nullopt;
        if ((scheme == "http" && number == 80) || (scheme == "https" && number == 443))
            return std::string();
        return std::to_string(number);
    };

    std::string host;
    std::string port;
    if (authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string::npos) return std::nullopt;
        const auto inside = authority.substr(1, close - 1);
        if (inside.empty() || inside.find(':') == std::string::npos) return std::nullopt;
        for (const char character : inside) {
            const bool hex = (character >= '0' && character <= '9') ||
                             (character >= 'a' && character <= 'f') ||
                             (character >= 'A' && character <= 'F');
            if (!hex && character != ':' && character != '.') return std::nullopt;
        }
        host = "[" + ascii_lower(inside) + "]";
        const auto rest = authority.substr(close + 1);
        if (!rest.empty()) {
            if (rest.front() != ':') return std::nullopt;
            const auto normalized = normalize_port(rest.substr(1));
            if (!normalized) return std::nullopt;
            port = *normalized;
        }
    } else {
        const auto colon = authority.rfind(':');
        if (colon != std::string::npos) {
            if (authority.find(':') != colon) return std::nullopt;
            const auto normalized = normalize_port(authority.substr(colon + 1));
            if (!normalized) return std::nullopt;
            port = *normalized;
            host = ascii_lower(authority.substr(0, colon));
        } else {
            host = ascii_lower(authority);
        }
        if (!valid_hostname(host)) return std::nullopt;
    }
    ParsedPeer parsed;
    parsed.scheme = scheme;
    parsed.host = host;
    parsed.href = scheme + "://" + host + (port.empty() ? std::string() : ":" + port);
    return parsed;
}

std::optional<std::array<int, 4>> ipv4_octets(const std::string& host) {
    std::array<int, 4> octets{};
    std::size_t start = 0;
    for (int index = 0; index < 4; ++index) {
        const auto dot = host.find('.', start);
        const auto part = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.size() > 3 || !all_digits(part)) return std::nullopt;
        const int value = std::stoi(part);
        if (value > 255) return std::nullopt;
        octets[static_cast<std::size_t>(index)] = value;
        if (index < 3) {
            if (dot == std::string::npos) return std::nullopt;
            start = dot + 1;
        } else if (dot != std::string::npos) {
            return std::nullopt;
        }
    }
    return octets;
}

bool is_private_ipv4(const std::array<int, 4>& octets) {
    const auto a = octets[0];
    const auto b = octets[1];
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168);
}

bool is_local_host(const std::string& host) {
    if (host == "localhost" || host == "[::1]") return true;
    if (ends_with(host, ".localhost") || ends_with(host, ".local")) return true;
    const auto octets = ipv4_octets(host);
    return octets && is_private_ipv4(*octets);
}

bool is_public_host(const std::string& host) {
    if (host.empty() || host.front() == '[') return false;
    if (ipv4_octets(host)) return false;
    if (host.find('.') == std::string::npos || host.size() > 253) return false;
    if (!valid_hostname(host)) return false;
    bool all_numeric = true;
    std::size_t start = 0;
    while (start <= host.size()) {
        const auto dot = host.find('.', start);
        const auto label = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (!all_digits(label)) {
            all_numeric = false;
            break;
        }
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    if (all_numeric) return false;
    static constexpr std::string_view blocked[] = {".localhost", ".local", ".internal",
                                                   ".lan",       ".home",  ".arpa"};
    for (const auto suffix : blocked) {
        if (ends_with(host, suffix)) return false;
    }
    return true;
}

// Query values follow the JavaScript explorer's GET /blocks route: digits only
// and within JavaScript's safe-integer range.  Returns false for anything else.
bool parse_query_uint(const std::string& text, std::uint64_t* value) {
    if (text.empty()) return false;
    constexpr std::uint64_t kMaxSafeInteger = 9'007'199'254'740'991ULL;
    std::uint64_t result = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') return false;
        const auto digit = static_cast<std::uint64_t>(character - '0');
        if (result > (kMaxSafeInteger - digit) / 10) return false;
        result = result * 10 + digit;
    }
    *value = result;
    return true;
}

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    value = value.substr(first, last - first + 1);
    if (value.starts_with("::ffff:")) value.erase(0, 7);
    return value;
}

std::string client_ip(const httplib::Request& request, bool trust_proxy) {
    if (trust_proxy) {
        const auto cloudflare = request.get_header_value("CF-Connecting-IP");
        if (!cloudflare.empty()) return trim(cloudflare);
        const auto forwarded = request.get_header_value("X-Forwarded-For");
        if (!forwarded.empty()) return trim(forwarded.substr(0, forwarded.find(',')));
    }
    return request.remote_addr.empty() ? std::string("unknown") : trim(request.remote_addr);
}

// A bounded token bucket shared by all HTTP worker threads.  It is deliberately
// small: a public relay needs a cheap abuse brake, not a full API gateway.
class RateLimiter {
public:
    struct Decision {
        bool allowed;
        int retry_after;
    };

    RateLimiter() = default;
    RateLimiter(double per_minute, double burst)
        : per_minute_(per_minute),
          burst_(std::max(1.0, burst)),
          refill_per_second_(per_minute / 60.0) {}

    Decision consume(const std::string& key) {
        if (per_minute_ <= 0.0) return {true, 0};
        std::lock_guard lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        if (buckets_.size() >= 10'000 && buckets_.find(key) == buckets_.end())
            buckets_.erase(buckets_.begin());
        auto [iterator, inserted] = buckets_.try_emplace(key, Bucket{burst_, now});
        auto& bucket = iterator->second;
        if (!inserted) {
            const auto elapsed = std::chrono::duration<double>(now - bucket.updated).count();
            bucket.tokens = std::min(burst_, bucket.tokens + elapsed * refill_per_second_);
            bucket.updated = now;
        }
        if (bucket.tokens >= 1.0) {
            bucket.tokens -= 1.0;
            return {true, 0};
        }
        const auto seconds = (1.0 - bucket.tokens) / refill_per_second_;
        return {false, std::max(1, static_cast<int>(std::ceil(seconds)))};
    }

private:
    struct Bucket {
        double tokens = 0.0;
        std::chrono::steady_clock::time_point updated{};
    };

    std::mutex mutex_;
    std::unordered_map<std::string, Bucket> buckets_;
    double per_minute_ = 0.0;
    double burst_ = 0.0;
    double refill_per_second_ = 0.0;
};

} // namespace

std::string normalize_peer_url(const std::string& value) {
    const auto parsed = parse_peer_url(value);
    return parsed ? parsed->href : std::string();
}

std::string gossip_peer_allowed(const std::string& candidate, const std::string& advertiser) {
    const auto peer = parse_peer_url(candidate);
    if (!peer) return {};
    if (peer->scheme == "https" && is_public_host(peer->host)) return peer->href;
    if (peer->scheme != "http" || !is_local_host(peer->host)) return {};
    const auto source = parse_peer_url(advertiser);
    if (source && source->scheme == "http" && is_local_host(source->host)) return peer->href;
    return {};
}

std::string encode_block(const Block& block) { return block_to_json(block).dump(); }

Block decode_block(const std::string& text) { return block_from_json(parse_body(text)); }

std::string encode_transaction(const SignedTransaction& transaction) {
    return transaction_to_json(transaction).dump();
}

SignedTransaction decode_transaction(const std::string& text) {
    return transaction_from_json(parse_body(text));
}

ChainImport import_chain(Blockchain& chain, const std::string& text, std::string* error) {
    json state;
    try {
        state = json::parse(text);
    } catch (const json::parse_error&) {
        if (error != nullptr) *error = "peer did not return valid JSON";
        return ChainImport{};
    }
    if (!state.is_object() || !state.contains("chain") || !state.at("chain").is_array()) {
        if (error != nullptr) *error = "peer response has no chain array";
        return ChainImport{};
    }

    std::vector<Block> candidate;
    try {
        candidate.reserve(state.at("chain").size());
        for (const auto& item : state.at("chain")) candidate.push_back(block_from_json(item));
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = std::string("peer returned an invalid block: ") + exception.what();
        return ChainImport{};
    }
    if (candidate.empty() || candidate.front().hash() != Blockchain::genesis_hash()) {
        if (error != nullptr) *error = "peer chain does not start at the RevoCoin genesis block";
        return ChainImport{};
    }

    ChainImport result;
    const auto before = chain.tip().hash();
    for (std::size_t i = 1; i < candidate.size(); ++i) {
        if (chain.has_block(candidate[i].hash())) continue;
        std::string ignored;
        if (chain.accept_block(candidate[i], &ignored)) {
            result.imported += 1;
            result.updated = true;
        }
    }

    if (state.contains("mempool") && state.at("mempool").is_array()) {
        for (const auto& item : state.at("mempool")) {
            try {
                std::string ignored;
                if (chain.submit_transaction(transaction_from_json(item), &ignored)) {
                    result.pending += 1;
                    result.updated = true;
                }
            } catch (const std::exception&) {
                // One malformed mempool entry does not invalidate the chain.
            }
        }
    }

    result.changed = chain.tip().hash() != before;
    return result;
}

BlocksImport import_blocks_page(Blockchain& chain, const std::string& text, std::string* error) {
    const auto fail = [error](const std::string& message) {
        if (error != nullptr) *error = message;
        return BlocksImport{};
    };
    json page;
    try {
        page = json::parse(text);
    } catch (const json::parse_error&) {
        return fail("peer did not return valid JSON");
    }
    if (!page.is_object()) return fail("peer /blocks response is not an object");

    BlocksImport info;
    try {
        if (!page.contains("from") || !page.contains("limit") || !page.contains("height") ||
            !page.contains("tipDisplay") || !page.contains("blocks"))
            return fail("peer /blocks response is missing fields");
        info.from = u64_field(page.at("from"), "from");
        info.limit = u64_field(page.at("limit"), "limit");
        info.height = u64_field(page.at("height"), "height");
        if (!page.at("tipDisplay").is_string())
            return fail("peer /blocks response has an invalid tipDisplay");
        info.tip = hash_from_string(page.at("tipDisplay").get<std::string>());
        if (!page.at("blocks").is_array())
            return fail("peer /blocks response has no blocks array");
    } catch (const std::exception& exception) {
        return fail(std::string("peer /blocks response is invalid: ") + exception.what());
    }
    if (info.limit < 1 || info.limit > 2000)
        return fail("peer /blocks response has an invalid limit");
    if (info.from != static_cast<std::uint64_t>(chain.height()) + 1)
        return fail("peer /blocks page does not start at the local next height");

    std::vector<Block> blocks;
    try {
        blocks.reserve(page.at("blocks").size());
        for (const auto& item : page.at("blocks")) blocks.push_back(block_from_json(item));
    } catch (const std::exception& exception) {
        return fail(std::string("peer returned an invalid block: ") + exception.what());
    }

    for (std::size_t index = 0; index < blocks.size(); ++index) {
        if (static_cast<std::uint64_t>(blocks[index].height) != info.from + index)
            return fail("peer /blocks page has blocks out of order");
        std::string ignored;
        if (!chain.accept_block(blocks[index], &ignored))
            return fail(ignored.empty() ? "peer returned an invalid block" : ignored);
        if (chain.tip().hash() != blocks[index].hash())
            return fail("peer /blocks page does not extend the local chain");
        info.blocks += 1;
        info.extended = true;
    }
    return info;
}

bool decode_chain_document(Blockchain& out, const std::string& text, std::string* error) {
    const auto fail = [error](const std::string& message) {
        if (error != nullptr) *error = message;
        return false;
    };
    json state;
    try {
        state = json::parse(text);
    } catch (const json::parse_error&) {
        return fail("peer did not return valid JSON");
    }
    if (!state.is_object() || !state.contains("chain") || !state.at("chain").is_array())
        return fail("peer response has no chain array");

    Blockchain candidate;
    try {
        const auto& items = state.at("chain");
        if (items.empty()) return fail("peer chain is empty");
        const auto genesis = block_from_json(items.front());
        if (genesis.hash() != Blockchain::genesis_hash())
            return fail("peer chain does not start at the RevoCoin genesis block");
        for (std::size_t index = 1; index < items.size(); ++index) {
            const auto block = block_from_json(items[index]);
            std::string reason;
            if (!candidate.accept_block(block, &reason))
                return fail(reason.empty() ? "peer returned an invalid chain"
                                           : ("peer returned an invalid chain: " + reason));
            if (candidate.tip().hash() != block.hash())
                return fail("peer chain is not a single connected chain");
        }
    } catch (const std::exception& exception) {
        return fail(std::string("peer returned an invalid block: ") + exception.what());
    }

    if (state.contains("mempool") && state.at("mempool").is_array()) {
        for (const auto& item : state.at("mempool")) {
            try {
                std::string ignored;
                (void)candidate.submit_transaction(transaction_from_json(item), &ignored);
            } catch (const std::exception&) {
                // A stale mempool entry is not fatal; the chain is authoritative.
            }
        }
    }
    out = std::move(candidate);
    return true;
}

class Server::Impl {
public:
    Impl(Blockchain& chain, Options options)
        : chain_(chain),
          options_(std::move(options)),
          request_limiter_(options_.request_rate_limit,
                            std::max(1.0, std::ceil(options_.request_rate_limit / 2.0))),
          block_limiter_(options_.block_rate_limit,
                         std::max(1.0, std::ceil(options_.block_rate_limit / 2.0))),
          transaction_limiter_(options_.transaction_rate_limit,
                               std::max(1.0, std::ceil(options_.transaction_rate_limit / 2.0))) {
        for (const auto& peer : options_.peers) {
            auto normalized = normalize_peer_url(peer);
            if (normalized.empty()) throw std::invalid_argument("invalid peer URL: " + peer);
            if (std::find(configured_peers_.begin(), configured_peers_.end(), normalized) ==
                configured_peers_.end())
                configured_peers_.push_back(std::move(normalized));
        }
        for (const auto& peer : options_.bootstrap_peers) {
            auto normalized = normalize_peer_url(peer);
            if (normalized.empty()) throw std::invalid_argument("invalid bootstrap peer URL: " + peer);
            if (std::find(configured_peers_.begin(), configured_peers_.end(), normalized) ==
                configured_peers_.end())
                configured_peers_.push_back(std::move(normalized));
        }
        options_.peers = configured_peers_;
    }

    ~Impl() { stop(); }

    bool start(std::string* error) {
        if (running_) return true;
        if (options_.read_only && options_.public_relay) {
            if (error != nullptr)
                *error = "read-only and public relay modes are mutually exclusive";
            return false;
        }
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
        for (const auto& peer : known_peers()) {
            try {
                httplib::Client client(peer);
                client.set_connection_timeout(2, 0);
                client.set_read_timeout(5, 0);
                const auto response = client.Get("/chain");
                // An unreachable peer is skipped; a reachable peer that returns
                // an error status can still be asked for gossip candidates.
                if (!response) continue;
                if (response->status == 200) {
                    ChainImport result;
                    {
                        std::lock_guard lock(mutex_);
                        result = import_chain(chain_, response->body);
                    }
                    if (result.updated) {
                        changed = changed || result.changed;
                        notify_change();
                    }
                }
                gossip_peers(peer);
            } catch (const std::exception&) {
                // A peer being offline or malformed is normal; try again later.
            }
        }
        return changed;
    }

private:
    // Configured and bootstrap peers come first and are never evicted;
    // discovered peers follow, in memory only, up to MAX_DISCOVERED_PEERS.
    [[nodiscard]] std::vector<std::string> known_peers() const {
        std::lock_guard lock(peers_mutex_);
        auto peers = configured_peers_;
        peers.insert(peers.end(), discovered_peers_.begin(), discovered_peers_.end());
        return peers;
    }

    std::size_t learn_peers(const std::string& from_peer, const json& candidates) {
        if (!candidates.is_array()) return 0;
        std::size_t added = 0;
        const auto limit = std::min<std::size_t>(candidates.size(), MAX_GOSSIP_CANDIDATES);
        for (std::size_t index = 0; index < limit; ++index) {
            const auto& candidate = candidates[index];
            if (!candidate.is_string()) continue;
            const auto allowed = gossip_peer_allowed(candidate.get<std::string>(), from_peer);
            if (allowed.empty()) continue;
            std::lock_guard lock(peers_mutex_);
            if (discovered_peers_.size() >= MAX_DISCOVERED_PEERS) break;
            if (std::find(configured_peers_.begin(), configured_peers_.end(), allowed) !=
                configured_peers_.end())
                continue;
            if (std::find(discovered_peers_.begin(), discovered_peers_.end(), allowed) !=
                discovered_peers_.end())
                continue;
            discovered_peers_.push_back(allowed);
            ++added;
        }
        return added;
    }

    void gossip_peers(const std::string& peer) {
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard lock(peers_mutex_);
            const auto found = gossip_attempts_.find(peer);
            if (found != gossip_attempts_.end() &&
                std::chrono::duration_cast<std::chrono::milliseconds>(now - found->second).count() <
                    PEER_GOSSIP_INTERVAL_MS)
                return;
            gossip_attempts_[peer] = now;
        }
        try {
            httplib::Client client(peer);
            client.set_connection_timeout(2, 0);
            client.set_read_timeout(3, 0);
            const auto response = client.Get("/api/peers");
            if (!response || response->status != 200) return;
            const auto body = json::parse(response->body);
            if (body.is_object() && body.contains("peers")) learn_peers(peer, body.at("peers"));
        } catch (const std::exception&) {
            // The next gossip interval retries.
        }
    }

    void sync_loop() {
        while (running_) {
            if (!known_peers().empty()) sync_once();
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
        for (const auto& peer : known_peers()) {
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
        // Bound request memory and slow clients for every mode.  Public mode is
        // the reason these exist, but a writable local node benefits too.
        http_.set_payload_max_length(8'000'000);
        http_.set_read_timeout(20, 0);
        http_.set_write_timeout(20, 0);
        http_.set_keep_alive_timeout(5);

        http_.set_pre_routing_handler([this](const httplib::Request& request, httplib::Response& response) {
            response.set_header("Content-Security-Policy", "default-src 'none'; frame-ancestors 'none'");
            response.set_header("Permissions-Policy", "camera=(), geolocation=(), microphone=()");
            response.set_header("Referrer-Policy", "no-referrer");
            response.set_header("X-Content-Type-Options", "nosniff");
            response.set_header("X-Frame-Options", "DENY");

            // Static explorers on another origin may read public chain data.
            // Restrict the wildcard to GET so browsers cannot read mutation
            // results; these routes never use credentials.
            if ((options_.public_relay || options_.read_only) && request.method == "GET")
                response.set_header("Access-Control-Allow-Origin", "*");

            if (!options_.public_relay) return httplib::Server::HandlerResponse::Unhandled;
            // POST bodies have not been read yet at this point. Answering 429
            // here closes the socket with unread data, which can reset the
            // response on Windows. Mutation limits run in the route handlers
            // after cpp-httplib has consumed the body.
            if (request.method == "POST")
                return httplib::Server::HandlerResponse::Unhandled;
            const auto client = client_ip(request, options_.trust_proxy);
            const auto request_decision = request_limiter_.consume("request:" + client);
            if (!request_decision.allowed) {
                response.set_header("Retry-After", std::to_string(request_decision.retry_after));
                send_error(response, 429, "request rate limit exceeded");
                return httplib::Server::HandlerResponse::Handled;
            }
            return httplib::Server::HandlerResponse::Unhandled;
        });

        http_.Get("/health", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            response.set_header("Cache-Control", "no-store");
            send_json(response, 200, json{
                {"ok", true},
                {"height", chain_.height()},
                {"tip", hash_to_string(chain_.tip().hash())},
                {"mode", options_.read_only ? "read-only" : options_.public_relay ? "public" : "writable"},
                {"public", options_.public_relay},
                {"readOnly", options_.read_only},
            });
        });

        http_.Get("/status", [this](const httplib::Request&, httplib::Response& response) {
            std::lock_guard lock(mutex_);
            response.set_header("Cache-Control", "no-store");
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
                {"mode", options_.read_only ? "read-only" : options_.public_relay ? "public" : "writable"},
                {"public", options_.public_relay},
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

        http_.Get("/blocks", [this](const httplib::Request& request, httplib::Response& response) {
            constexpr std::uint64_t kDefaultLimit = 500;
            constexpr std::uint64_t kMaxLimit = 2000;
            std::uint64_t from = 0;
            if (request.has_param("from")) {
                const auto raw = request.get_param_value("from");
                if (!raw.empty() && !parse_query_uint(raw, &from))
                    return send_error(response, 400, "from must be a non-negative integer");
            }
            std::uint64_t limit = kDefaultLimit;
            if (request.has_param("limit")) {
                const auto raw = request.get_param_value("limit");
                if (!raw.empty() && !parse_query_uint(raw, &limit))
                    return send_error(response, 400, "limit must be an integer between 1 and 2000");
            }
            if (limit < 1 || limit > kMaxLimit)
                return send_error(response, 400, "limit must be an integer between 1 and 2000");

            std::lock_guard lock(mutex_);
            response.set_header("Cache-Control", "no-store");
            const auto tip = chain_.tip().hash();
            json blocks = json::array();
            const auto& chain = chain_.chain();
            if (from < chain.size()) {
                const auto start = static_cast<std::size_t>(from);
                const auto count = std::min<std::size_t>(static_cast<std::size_t>(limit), chain.size() - start);
                for (std::size_t index = 0; index < count; ++index)
                    blocks.push_back(block_to_json(chain[start + index]));
            }
            send_json(response, 200, json{
                {"from", from},
                {"limit", limit},
                {"height", chain_.height()},
                {"tipDisplay", hash_to_string(tip)},
                {"blocks", std::move(blocks)},
            });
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
            send_json(response, 200, balance_summary(chain_, address, nullptr));
        });

        http_.Get(R"(/balance/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
            const auto address = request.matches[1].str();
            std::lock_guard lock(mutex_);
            send_json(response, 200, balance_summary(chain_, address, nullptr));
        });

        http_.Get(R"(/utxos/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
            const auto address = request.matches[1].str();
            std::lock_guard lock(mutex_);
            std::set<OutPoint> pending;
            (void)balance_summary(chain_, address, &pending);
            json coins = json::array();
            for (const auto& [outpoint, coin] : chain_.coins_for_address(address)) {
                coins.push_back({
                    {"txId", hex(outpoint.txid)},
                    {"outputIndex", outpoint.index},
                    {"amount", coin.amount},
                    {"address", encode_address(coin.pubkey_hash)},
                    {"height", coin.height},
                    {"coinbase", coin.coinbase},
                    {"pendingSpent", pending.contains(outpoint)},
                });
            }
            send_json(response, 200, coins);
        });

        http_.Get("/api/peers", [this](const httplib::Request&, httplib::Response& response) {
            std::size_t configured = 0;
            std::size_t discovered = 0;
            std::vector<std::string> peers;
            {
                std::lock_guard lock(peers_mutex_);
                configured = configured_peers_.size();
                discovered = discovered_peers_.size();
                peers = configured_peers_;
                peers.insert(peers.end(), discovered_peers_.begin(), discovered_peers_.end());
            }
            response.set_header("Cache-Control", "no-store");
            send_json(response, 200, json{
                {"peers", peers},
                {"configured", configured},
                {"discovered", discovered},
            });
        });

        http_.Post("/transactions", [this](const httplib::Request& request, httplib::Response& response) {
            if (!allow_post(request, response, false)) return;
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
            if (!allow_post(request, response, true)) return;
            try {
                if (options_.read_only) return send_error(response, 403, "this explorer is read-only");
                const auto block = block_from_json(parse_body(request.body));
                std::string error;
                {
                    std::lock_guard lock(mutex_);
                    // POST /blocks only accepts the next block on the active
                    // tip, matching the JavaScript node.  A stale or side-branch
                    // block is rejected so a miner never mistakes a stored side
                    // branch for a confirmed block, and the submission is not
                    // remembered as a candidate.
                    if (chain_.has_block(block.hash())) {
                        if (!chain_.is_active_block(block.hash())) {
                            response.set_header("RevoCoin-Active-Chain", "false");
                            return send_error(response, 409, "block does not extend the best chain");
                        }
                        response.set_header("RevoCoin-Active-Chain", "true");
                        return send_json(response, 200, json{
                            {"hash", hex(block.hash())},
                            {"hashDisplay", hash_to_string(block.hash())},
                            {"known", true},
                        });
                    }
                    if (block.header.previous_hash != chain_.tip().header.hash()) {
                        response.set_header("RevoCoin-Active-Chain", "false");
                        return send_error(response, 409, "block does not extend the best chain");
                    }
                    if (!chain_.accept_block(block, &error)) return send_error(response, 400, error);
                    if (chain_.tip().hash() != block.hash()) {
                        response.set_header("RevoCoin-Active-Chain", "false");
                        return send_error(response, 409, "block does not extend the best chain");
                    }
                    // Report active-chain membership under the same chain lock
                    // that accepted the block.  This is a snapshot: a later
                    // peer chain import can still reorganize the active chain.
                    response.set_header("RevoCoin-Active-Chain", "true");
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
            if (!allow_post(request, response, false)) return;
            try {
                if (options_.read_only) return send_error(response, 403, "this explorer is read-only");
                if (options_.public_relay)
                    return send_error(response, 403, "mining is local-only on a public relay; run the miner with --node <relay>");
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

    // Rate-limit a mutation after cpp-httplib has read its body.  Keeping this
    // out of the pre-routing handler avoids closing a socket with unread bytes,
    // which can discard the 429 response.
    bool allow_post(const httplib::Request& request, httplib::Response& response, bool block_submission) {
        if (!options_.public_relay) return true;
        const auto client = client_ip(request, options_.trust_proxy);
        const auto request_decision = request_limiter_.consume("request:" + client);
        if (!request_decision.allowed) {
            response.set_header("Retry-After", std::to_string(request_decision.retry_after));
            send_error(response, 429, "request rate limit exceeded");
            return false;
        }
        const auto decision = block_submission ? block_limiter_.consume("block:" + client)
                                               : transaction_limiter_.consume("tx:" + client);
        if (!decision.allowed) {
            response.set_header("Retry-After", std::to_string(decision.retry_after));
            send_error(response, 429, block_submission ? "block submission rate limit exceeded"
                                                       : "transaction submission rate limit exceeded");
            return false;
        }
        return true;
    }

    Blockchain& chain_;
    Options options_;
    RateLimiter request_limiter_;
    RateLimiter block_limiter_;
    RateLimiter transaction_limiter_;
    httplib::Server http_;
    std::mutex mutex_;
    std::vector<std::string> configured_peers_;
    std::vector<std::string> discovered_peers_;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> gossip_attempts_;
    mutable std::mutex peers_mutex_;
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
