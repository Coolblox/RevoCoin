#include "revocoin/chain.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace revocoin {
namespace {

constexpr std::uint64_t MAX_CHAIN_FILE_BYTES = 512ull * 1024 * 1024;

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (std::size_t i = 0; i < 8; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
void append_i64(std::vector<std::uint8_t>& bytes, std::int64_t value) {
    append_u64(bytes, static_cast<std::uint64_t>(value));
}
void append_hash(std::vector<std::uint8_t>& bytes, const Hash256& value) {
    bytes.insert(bytes.end(), value.begin(), value.end());
}
void append_pubkey_hash(std::vector<std::uint8_t>& bytes, const PubKeyHash& value) {
    bytes.insert(bytes.end(), value.begin(), value.end());
}
void append_bytes(std::vector<std::uint8_t>& bytes, const std::vector<std::uint8_t>& value) {
    append_u32(bytes, static_cast<std::uint32_t>(value.size()));
    bytes.insert(bytes.end(), value.begin(), value.end());
}
void append_text(std::vector<std::uint8_t>& bytes, std::string_view value) {
    append_u32(bytes, static_cast<std::uint32_t>(value.size()));
    bytes.insert(bytes.end(), value.begin(), value.end());
}

void serialize_transaction(std::vector<std::uint8_t>& bytes, const SignedTransaction& transaction) {
    append_u32(bytes, transaction.version);
    append_u32(bytes, transaction.lock_time);
    append_u32(bytes, static_cast<std::uint32_t>(transaction.inputs.size()));
    for (const auto& input : transaction.inputs) {
        append_hash(bytes, input.previous_output.txid);
        append_u32(bytes, input.previous_output.index);
        append_bytes(bytes, input.public_key);
        append_bytes(bytes, input.signature);
    }
    append_u32(bytes, static_cast<std::uint32_t>(transaction.outputs.size()));
    for (const auto& output : transaction.outputs) {
        append_i64(bytes, output.amount);
        append_pubkey_hash(bytes, output.pubkey_hash);
    }
}

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& data) : data_(data) {}

    [[nodiscard]] std::uint8_t u8() {
        need(1);
        return data_[position_++];
    }
    [[nodiscard]] std::uint32_t u32() {
        need(4);
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(data_[position_++]) << (8 * i);
        return value;
    }
    [[nodiscard]] std::uint64_t u64() {
        need(8);
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(data_[position_++]) << (8 * i);
        return value;
    }
    [[nodiscard]] std::int64_t i64() { return static_cast<std::int64_t>(u64()); }
    [[nodiscard]] Hash256 hash() {
        Hash256 value{};
        need(value.size());
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(position_), value.size(), value.begin());
        position_ += value.size();
        return value;
    }
    [[nodiscard]] PubKeyHash pubkey_hash() {
        PubKeyHash value{};
        need(value.size());
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(position_), value.size(), value.begin());
        position_ += value.size();
        return value;
    }
    [[nodiscard]] std::vector<std::uint8_t> bytes(std::size_t maximum) {
        const auto length = u32();
        if (length > maximum) throw std::runtime_error("oversized byte field in chain file");
        need(length);
        std::vector<std::uint8_t> value(data_.begin() + static_cast<std::ptrdiff_t>(position_),
                                        data_.begin() + static_cast<std::ptrdiff_t>(position_ + length));
        position_ += length;
        return value;
    }
    void magic() {
        need(4);
        static constexpr std::array<std::uint8_t, 4> expected = {'R', 'V', 'C', 'C'};
        if (!std::equal(expected.begin(), expected.end(), data_.begin() + static_cast<std::ptrdiff_t>(position_)))
            throw std::runtime_error("not a RevoCoin chain file");
        position_ += 4;
    }
    [[nodiscard]] std::size_t remaining() const { return data_.size() - position_; }

private:
    void need(std::size_t count) {
        if (count > data_.size() - position_) throw std::runtime_error("truncated chain file");
    }
    const std::vector<std::uint8_t>& data_;
    std::size_t position_{};
};

SignedTransaction read_transaction(Reader& reader) {
    SignedTransaction transaction;
    transaction.version = reader.u32();
    transaction.lock_time = reader.u32();
    const auto input_count = reader.u32();
    if (input_count == 0 || input_count > MAX_TX_INPUTS) throw std::runtime_error("invalid input count in chain file");
    transaction.inputs.reserve(input_count);
    for (std::uint32_t i = 0; i < input_count; ++i) {
        TxIn input;
        input.previous_output.txid = reader.hash();
        input.previous_output.index = reader.u32();
        input.public_key = reader.bytes(MAX_TX_BYTES);
        input.signature = reader.bytes(MAX_TX_BYTES);
        transaction.inputs.push_back(std::move(input));
    }
    const auto output_count = reader.u32();
    if (output_count == 0 || output_count > MAX_TX_OUTPUTS) throw std::runtime_error("invalid output count in chain file");
    transaction.outputs.reserve(output_count);
    for (std::uint32_t i = 0; i < output_count; ++i) {
        TxOut output;
        output.amount = reader.i64();
        output.pubkey_hash = reader.pubkey_hash();
        transaction.outputs.push_back(output);
    }
    return transaction;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("cannot open chain file: " + path.string());
    const auto size = stream.tellg();
    if (size < 0 || static_cast<std::uint64_t>(size) > MAX_CHAIN_FILE_BYTES)
        throw std::runtime_error("chain file is too large");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!data.empty() && !stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
        throw std::runtime_error("cannot read chain file");
    return data;
}

std::uint32_t unix_time() {
    return static_cast<std::uint32_t>(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));
}

// A 256-bit proof-of-work target, stored as eight little-endian 32-bit limbs.
struct Target {
    std::array<std::uint32_t, 8> limb{};
    auto operator<=>(const Target&) const = default;
};

int compare_target(const Target& left, const Target& right) {
    for (int i = 7; i >= 0; --i) {
        if (left.limb[i] < right.limb[i]) return -1;
        if (left.limb[i] > right.limb[i]) return 1;
    }
    return 0;
}

Target target_from_bits(std::uint32_t bits) {
    if ((bits & 0x00800000u) != 0) throw std::runtime_error("negative compact target");
    const auto exponent = static_cast<std::uint32_t>(bits >> 24);
    auto mantissa = bits & 0x007fffffu;
    if (mantissa == 0) throw std::runtime_error("zero compact target");
    Target target;
    if (exponent <= 3) {
        mantissa >>= 8 * (3 - exponent);
        if (mantissa == 0) throw std::runtime_error("invalid compact target");
        target.limb[0] = mantissa;
        return target;
    }
    const auto shift = 8 * (exponent - 3);
    if (shift >= 256) throw std::runtime_error("compact target overflows 256 bits");
    const auto limb = shift / 32;
    const auto offset = shift % 32;
    target.limb[limb] = mantissa << offset;
    if (offset != 0 && limb + 1 < target.limb.size()) target.limb[limb + 1] = mantissa >> (32 - offset);
    return target;
}

std::uint32_t target_to_bits(const Target& target) {
    std::array<std::uint8_t, 32> bytes{};
    for (std::size_t i = 0; i < target.limb.size(); ++i) {
        bytes[i * 4 + 0] = static_cast<std::uint8_t>(target.limb[i]);
        bytes[i * 4 + 1] = static_cast<std::uint8_t>(target.limb[i] >> 8);
        bytes[i * 4 + 2] = static_cast<std::uint8_t>(target.limb[i] >> 16);
        bytes[i * 4 + 3] = static_cast<std::uint8_t>(target.limb[i] >> 24);
    }
    int top = 31;
    while (top >= 0 && bytes[static_cast<std::size_t>(top)] == 0) --top;
    if (top < 0) return 0;
    auto size = static_cast<std::uint32_t>(top + 1);
    std::uint32_t word = 0;
    for (int i = 0; i < 3; ++i) {
        const int index = top - i;
        word = (word << 8) | (index >= 0 ? bytes[static_cast<std::size_t>(index)] : 0);
    }
    if ((word & 0x00800000u) != 0) {
        word >>= 8;
        ++size;
    }
    return (size << 24) | (word & 0x007fffffu);
}

Target target_from_hash(const Hash256& hash) {
    Target target;
    for (std::size_t i = 0; i < target.limb.size(); ++i) {
        target.limb[i] = static_cast<std::uint32_t>(hash[i * 4 + 0]) |
                         (static_cast<std::uint32_t>(hash[i * 4 + 1]) << 8) |
                         (static_cast<std::uint32_t>(hash[i * 4 + 2]) << 16) |
                         (static_cast<std::uint32_t>(hash[i * 4 + 3]) << 24);
    }
    return target;
}

bool meets_target(const Hash256& hash, std::uint32_t bits) {
    return compare_target(target_from_hash(hash), target_from_bits(bits)) <= 0;
}

Target multiply_divide(const Target& target, std::uint32_t multiplier, std::uint32_t divisor) {
    std::array<std::uint64_t, 9> product{};
    for (std::size_t i = 0; i < target.limb.size(); ++i) {
        const std::uint64_t current = product[i] + static_cast<std::uint64_t>(target.limb[i]) * multiplier;
        product[i] = current & 0xffffffffull;
        product[i + 1] += current >> 32;
    }
    std::array<std::uint32_t, 9> quotient{};
    std::uint64_t remainder = 0;
    for (int i = 8; i >= 0; --i) {
        const std::uint64_t current = (remainder << 32) | product[static_cast<std::size_t>(i)];
        quotient[static_cast<std::size_t>(i)] = static_cast<std::uint32_t>(current / divisor);
        remainder = current % divisor;
    }
    if (quotient[8] != 0) return target_from_bits(POW_LIMIT_BITS);
    Target result;
    std::copy_n(quotient.begin(), 8, result.limb.begin());
    return result;
}

std::uint32_t next_work_required(std::uint32_t previous_bits, std::uint32_t first_timestamp,
                                 std::uint32_t last_timestamp) {
    const auto actual = last_timestamp > first_timestamp ? static_cast<std::uint32_t>(last_timestamp - first_timestamp) : 0u;
    const auto minimum = static_cast<std::uint32_t>(TARGET_TIMESPAN / 4);
    const auto maximum = static_cast<std::uint32_t>(TARGET_TIMESPAN * 4);
    const auto timespan = std::clamp(actual, minimum, maximum);
    auto target = multiply_divide(target_from_bits(previous_bits), timespan, TARGET_TIMESPAN);
    const auto limit = target_from_bits(POW_LIMIT_BITS);
    if (compare_target(target, limit) > 0) target = limit;
    return target_to_bits(target);
}

// Cumulative proof-of-work.  Each block contributes floor(2^256 / (target + 1)),
// matching Bitcoin Core's GetBlockProof.  The value is kept in four little-
// endian 64-bit limbs so a branch comparison never depends on floating point.
using Work = std::array<std::uint64_t, 4>;

int compare_work(const Work& left, const Work& right) {
    for (int i = 3; i >= 0; --i) {
        if (left[static_cast<std::size_t>(i)] < right[static_cast<std::size_t>(i)]) return -1;
        if (left[static_cast<std::size_t>(i)] > right[static_cast<std::size_t>(i)]) return 1;
    }
    return 0;
}

Work add_work(const Work& left, const Work& right) {
    Work result;
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < result.size(); ++i) {
        const std::uint64_t sum = left[i] + right[i];
        const std::uint64_t carry_from_sum = sum < left[i] ? 1u : 0u;
        const std::uint64_t total = sum + carry;
        const std::uint64_t carry_from_total = total < sum ? 1u : 0u;
        result[i] = total;
        carry = carry_from_sum | carry_from_total;
    }
    // Like Bitcoin's arith_uint256, overflow beyond 256 bits is ignored.  No
    // realistic RevoCoin chain approaches it.
    return result;
}

Work work_from_bits(std::uint32_t bits) {
    const Target target = target_from_bits(bits);

    // Divisor = target + 1, widened to five limbs so the remainder can grow to
    // 257 bits during long division.
    std::array<std::uint64_t, 5> divisor{};
    for (std::size_t i = 0; i < 4; ++i) {
        divisor[i] = (static_cast<std::uint64_t>(target.limb[i * 2 + 1]) << 32) |
                     static_cast<std::uint64_t>(target.limb[i * 2]);
    }
    for (std::size_t i = 0; i < divisor.size(); ++i) {
        if (++divisor[i] != 0) break;
    }

    std::array<std::uint64_t, 5> remainder{};
    Work quotient{};
    // Divide 2^256 by the divisor, one bit at a time.  The quotient is at most
    // 2^256, but a real target is far smaller, so it always fits in four limbs.
    for (int bit = 256; bit >= 0; --bit) {
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < remainder.size(); ++i) {
            const std::uint64_t next = remainder[i] >> 63;
            remainder[i] = (remainder[i] << 1) | carry;
            carry = next;
        }
        if (bit == 256) remainder[0] |= 1;

        int comparison = 0;
        for (int i = 4; i >= 0; --i) {
            if (remainder[static_cast<std::size_t>(i)] < divisor[static_cast<std::size_t>(i)]) {
                comparison = -1;
                break;
            }
            if (remainder[static_cast<std::size_t>(i)] > divisor[static_cast<std::size_t>(i)]) {
                comparison = 1;
                break;
            }
        }
        if (comparison >= 0) {
            std::uint64_t borrow = 0;
            for (std::size_t i = 0; i < remainder.size(); ++i) {
                const std::uint64_t old = remainder[i];
                const std::uint64_t underflow =
                    (old < divisor[i] || old - divisor[i] < borrow) ? 1u : 0u;
                remainder[i] = old - divisor[i] - borrow;
                borrow = underflow;
            }
            if (bit < 256) quotient[static_cast<std::size_t>(bit / 64)] |= 1ull << (bit % 64);
        }
    }
    return quotient;
}


constexpr std::uint32_t GENESIS_TIMESTAMP = 1'735'689'600; // 2025-01-01 00:00:00 UTC
constexpr char GENESIS_MESSAGE[] = "RevoCoin genesis: peer-to-peer electronic cash";
constexpr char COINBASE_MESSAGE[] = "RevoCoin/1.0";

Block make_genesis_block() {
    SignedTransaction coinbase;
    coinbase.version = 1;
    TxIn input;
    input.previous_output = {Hash256{}, 0};
    input.public_key.assign(GENESIS_MESSAGE, GENESIS_MESSAGE + std::strlen(GENESIS_MESSAGE));
    coinbase.inputs.push_back(input);
    coinbase.outputs.push_back(TxOut{0, PubKeyHash{}});

    Block block;
    block.height = 0;
    block.header.version = 1;
    block.header.timestamp = GENESIS_TIMESTAMP;
    block.header.bits = POW_LIMIT_BITS;
    block.transactions.push_back(coinbase);
    block.header.merkle_root = Blockchain::merkle_root(block.transactions);
    while (!meets_target(block.header.hash(), block.header.bits)) ++block.header.nonce;
    return block;
}

// Filled in after the canonical genesis block was mined.  Pinning the hash
// prevents an accidental parameter change from silently creating a new chain.
constexpr char PINNED_GENESIS_HASH[] = "00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0";

// Compares fee rates (fee / serialized size) without multiplying a large fee
// by a size, which could overflow 64-bit integers.
int compare_fee_rates(std::int64_t left_fee, std::size_t left_size,
                      std::int64_t right_fee, std::size_t right_size) {
    if (left_fee < 0 || right_fee < 0 || left_size == 0 || right_size == 0)
        throw std::logic_error("invalid fee rate comparison");
    const auto left_divisor = static_cast<std::int64_t>(left_size);
    const auto right_divisor = static_cast<std::int64_t>(right_size);
    const auto left_quotient = left_fee / left_divisor;
    const auto left_remainder = left_fee % left_divisor;
    const auto right_quotient = right_fee / right_divisor;
    const auto right_remainder = right_fee % right_divisor;
    if (left_quotient != right_quotient) return left_quotient < right_quotient ? -1 : 1;
    const auto left_cross = static_cast<std::uint64_t>(left_remainder) * static_cast<std::uint64_t>(right_size);
    const auto right_cross = static_cast<std::uint64_t>(right_remainder) * static_cast<std::uint64_t>(left_size);
    if (left_cross == right_cross) return 0;
    return left_cross < right_cross ? -1 : 1;
}

} // namespace

bool SignedTransaction::is_coinbase() const {
    return inputs.size() == 1 && is_zero(inputs.front().previous_output.txid);
}

std::uint32_t SignedTransaction::coinbase_height() const {
    return is_coinbase() ? inputs.front().previous_output.index : 0;
}

Hash256 SignedTransaction::id() const {
    std::vector<std::uint8_t> bytes;
    serialize_transaction(bytes, *this);
    return hash256(bytes);
}

Hash256 SignedTransaction::signature_hash(std::size_t input_index) const {
    if (input_index >= inputs.size()) throw std::out_of_range("input index out of range");
    std::vector<std::uint8_t> bytes;
    static constexpr char domain[] = "RevoCoin-sighash-v1";
    append_text(bytes, domain);
    append_u32(bytes, version);
    append_u32(bytes, lock_time);
    append_u32(bytes, static_cast<std::uint32_t>(inputs.size()));
    for (const auto& input : inputs) {
        append_hash(bytes, input.previous_output.txid);
        append_u32(bytes, input.previous_output.index);
    }
    append_u32(bytes, static_cast<std::uint32_t>(input_index));
    append_u32(bytes, static_cast<std::uint32_t>(outputs.size()));
    for (const auto& output : outputs) {
        append_i64(bytes, output.amount);
        append_pubkey_hash(bytes, output.pubkey_hash);
    }
    return hash256(bytes);
}

std::size_t SignedTransaction::serialized_size() const {
    std::size_t size = 4 + 4 + 4 + 4;
    for (const auto& input : inputs)
        size += 32 + 4 + 4 + input.public_key.size() + 4 + input.signature.size();
    size += outputs.size() * (8 + 20);
    return size;
}

Hash256 BlockHeader::hash() const {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(80);
    append_u32(bytes, version);
    append_hash(bytes, previous_hash);
    append_hash(bytes, merkle_root);
    append_u32(bytes, timestamp);
    append_u32(bytes, bits);
    append_u32(bytes, nonce);
    return hash256(bytes);
}

std::size_t Block::serialized_size() const {
    std::size_t size = 80 + 4;
    for (const auto& transaction : transactions) size += transaction.serialized_size();
    return size;
}

const Block& Blockchain::genesis_block() {
    static const Block block = [] {
        Block value = make_genesis_block();
        if (hash_to_string(value.header.hash()) != PINNED_GENESIS_HASH)
            throw std::runtime_error("genesis block hash does not match the pinned chain parameter");
        return value;
    }();
    return block;
}

Hash256 Blockchain::genesis_hash() { return genesis_block().header.hash(); }

Blockchain::Blockchain(MempoolPolicy policy) : mempool_policy_(policy) {
    if (policy.min_fee_rate < 0 || policy.min_fee_rate > MAX_MONEY)
        throw std::invalid_argument("min_fee_rate must be between 0 and MAX_MONEY");
    if (policy.max_transactions == 0 || policy.max_bytes == 0)
        throw std::invalid_argument("mempool limits must be positive");
    chain_.push_back(genesis_block());
    known_txids_.insert(genesis_block().transactions.front().id());
    const auto& genesis = chain_.front();
    blocks_[genesis.hash()] = genesis;
    cumulative_work_[genesis.hash()] = work_from_bits(genesis.header.bits);
}

Hash256 Blockchain::merkle_root(const std::vector<SignedTransaction>& transactions) {
    if (transactions.empty()) return hash256({});
    std::vector<Hash256> level;
    level.reserve(transactions.size());
    for (const auto& transaction : transactions) level.push_back(transaction.id());
    while (level.size() > 1) {
        if (level.size() % 2 != 0) level.push_back(level.back());
        std::vector<Hash256> next;
        next.reserve(level.size() / 2);
        for (std::size_t i = 0; i < level.size(); i += 2) {
            std::vector<std::uint8_t> pair;
            pair.reserve(64);
            append_hash(pair, level[i]);
            append_hash(pair, level[i + 1]);
            next.push_back(hash256(pair));
        }
        level = std::move(next);
    }
    return level.front();
}

std::int64_t Blockchain::subsidy(std::uint32_t height) {
    const auto halvings = height / HALVING_INTERVAL;
    if (halvings >= 63) return 0;
    return INITIAL_SUBSIDY >> halvings;
}

std::uint32_t Blockchain::median_time_past() const {
    const auto count = std::min<std::size_t>(11, chain_.size());
    std::vector<std::uint32_t> times;
    times.reserve(count);
    for (std::size_t i = chain_.size() - count; i < chain_.size(); ++i)
        times.push_back(chain_[i].header.timestamp);
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
}

std::uint32_t Blockchain::next_bits() const {
    const auto next_height = static_cast<std::uint32_t>(chain_.size());
    if (next_height == 0 || next_height % RETARGET_INTERVAL != 0) return tip().header.bits;
    const Block& first = chain_[next_height - RETARGET_INTERVAL];
    return next_work_required(tip().header.bits, first.header.timestamp, tip().header.timestamp);
}

void Blockchain::check_transaction_shape(const SignedTransaction& transaction) {
    if (transaction.version != 1) throw std::runtime_error("unsupported transaction version");
    if (transaction.inputs.empty()) throw std::runtime_error("transaction has no inputs");
    if (transaction.outputs.empty()) throw std::runtime_error("transaction has no outputs");
    if (transaction.inputs.size() > MAX_TX_INPUTS) throw std::runtime_error("too many transaction inputs");
    if (transaction.outputs.size() > MAX_TX_OUTPUTS) throw std::runtime_error("too many transaction outputs");
    if (transaction.serialized_size() > MAX_TX_BYTES) throw std::runtime_error("transaction is too large");
    std::int64_t total = 0;
    for (const auto& output : transaction.outputs) {
        if (output.amount <= 0 || output.amount > MAX_MONEY) throw std::runtime_error("output amount is out of range");
        if (total > MAX_MONEY - output.amount) throw std::runtime_error("transaction output total overflows");
        total += output.amount;
    }
}

void Blockchain::validate_transaction(const SignedTransaction& transaction, std::uint32_t height,
                                      const std::map<OutPoint, Coin>& view, bool check_signatures,
                                      std::int64_t* fee) const {
    check_transaction_shape(transaction);
    if (transaction.is_coinbase()) throw std::runtime_error("coinbase transaction cannot be submitted directly");
    if (transaction.lock_time != 0 && transaction.lock_time > height)
        throw std::runtime_error("transaction is not final for this height");

    std::set<OutPoint> seen;
    std::int64_t input_total = 0;
    for (std::size_t i = 0; i < transaction.inputs.size(); ++i) {
        const auto& input = transaction.inputs[i];
        if (!seen.insert(input.previous_output).second) throw std::runtime_error("duplicate transaction input");
        const auto found = view.find(input.previous_output);
        if (found == view.end()) throw std::runtime_error("input is missing or already spent");
        const Coin& coin = found->second;
        if (coin.coinbase && (height < coin.height || height - coin.height < COINBASE_MATURITY))
            throw std::runtime_error("coinbase output is not mature yet");
        if (input.public_key.size() != 33) throw std::runtime_error("input public key is not compressed");
        if (hash160(input.public_key) != coin.pubkey_hash) throw std::runtime_error("input public key does not own the coin");
        if (check_signatures) {
            const auto digest = transaction.signature_hash(i);
            if (!KeyPair::verify(input.public_key, digest, input.signature))
                throw std::runtime_error("invalid signature");
        }
        if (input_total > MAX_MONEY - coin.amount) throw std::runtime_error("input total overflows");
        input_total += coin.amount;
    }
    std::int64_t output_total = 0;
    for (const auto& output : transaction.outputs) output_total += output.amount;
    if (input_total < output_total) throw std::runtime_error("transaction spends more than its inputs");
    if (fee != nullptr) *fee = input_total - output_total;
}

void Blockchain::validate_coinbase(const SignedTransaction& transaction, std::uint32_t height,
                                   std::int64_t max_reward) const {
    if (!transaction.is_coinbase()) throw std::runtime_error("block does not start with a coinbase");
    if (transaction.inputs.size() != 1) throw std::runtime_error("coinbase must have exactly one input");
    if (transaction.inputs.front().previous_output.index != height)
        throw std::runtime_error("coinbase does not commit to its height");
    if (!transaction.inputs.front().signature.empty()) throw std::runtime_error("coinbase must not be signed");
    if (transaction.outputs.empty()) throw std::runtime_error("coinbase has no outputs");
    std::int64_t total = 0;
    for (const auto& output : transaction.outputs) {
        if (output.amount <= 0 || output.amount > MAX_MONEY) throw std::runtime_error("coinbase output is out of range");
        if (total > MAX_MONEY - output.amount) throw std::runtime_error("coinbase output overflows");
        total += output.amount;
    }
    if (total > max_reward) throw std::runtime_error("coinbase pays more than the subsidy plus fees");
}

void Blockchain::apply_transaction_to(std::map<OutPoint, Coin>& view, const SignedTransaction& transaction,
                                      std::uint32_t height) {
    if (!transaction.is_coinbase()) {
        for (const auto& input : transaction.inputs) view.erase(input.previous_output);
    }
    const auto id = transaction.id();
    for (std::uint32_t i = 0; i < transaction.outputs.size(); ++i) {
        const auto& output = transaction.outputs[i];
        if (output.amount <= 0) continue;
        const OutPoint outpoint{id, i};
        view[outpoint] = Coin{output.amount, output.pubkey_hash, height, transaction.is_coinbase()};
    }
}

void Blockchain::connect_block(const Block& block) {
    const auto expected_height = height() + 1;
    if (block.height != expected_height) throw std::runtime_error("block has the wrong height");
    if (block.header.previous_hash != tip().header.hash()) throw std::runtime_error("block does not extend the best chain");
    if (block.header.bits != next_bits()) throw std::runtime_error("block has the wrong difficulty target");
    if (!meets_target(block.header.hash(), block.header.bits)) throw std::runtime_error("block does not meet its proof-of-work target");
    if (block.header.timestamp <= median_time_past()) throw std::runtime_error("block timestamp is too old");
    if (block.header.timestamp > unix_time() + MAX_FUTURE_BLOCK_TIME)
        throw std::runtime_error("block timestamp is too far in the future");
    if (block.transactions.empty()) throw std::runtime_error("block has no transactions");
    if (block.transactions.size() > MAX_BLOCK_TRANSACTIONS) throw std::runtime_error("block has too many transactions");
    if (block.serialized_size() > MAX_BLOCK_BYTES) throw std::runtime_error("block is too large");
    if (block.header.merkle_root != merkle_root(block.transactions)) throw std::runtime_error("invalid merkle root");
    for (std::size_t i = 0; i < block.transactions.size(); ++i) {
        if (block.transactions[i].is_coinbase() && i != 0) throw std::runtime_error("block has more than one coinbase");
        if (known_txids_.contains(block.transactions[i].id())) throw std::runtime_error("block contains a duplicate transaction");
    }

    const auto reward = subsidy(block.height);
    if (block.transactions.size() == 1) {
        // Coinbase-only blocks cannot fail validation after the checks above,
        // so apply the reward directly.  Copying the whole UTXO set here made
        // replaying a long chain quadratic (one full map copy per block).
        validate_coinbase(block.transactions.front(), block.height, reward);
        apply_transaction_to(utxos_, block.transactions.front(), block.height);
    } else {
        auto working = utxos_;
        std::int64_t fees = 0;
        for (std::size_t i = 1; i < block.transactions.size(); ++i) {
            std::int64_t fee = 0;
            validate_transaction(block.transactions[i], block.height, working, true, &fee);
            if (fees > MAX_MONEY - fee) throw std::runtime_error("block fees overflow");
            fees += fee;
            apply_transaction_to(working, block.transactions[i], block.height);
        }
        if (reward > MAX_MONEY - fees) throw std::runtime_error("block reward overflows");
        validate_coinbase(block.transactions.front(), block.height, reward + fees);
        apply_transaction_to(working, block.transactions.front(), block.height);
        utxos_ = std::move(working);
    }
    for (const auto& transaction : block.transactions) known_txids_.insert(transaction.id());
    chain_.push_back(block);

    const auto block_hash = block.hash();
    blocks_[block_hash] = block;
    const auto parent_work = cumulative_work_.find(block.header.previous_hash);
    cumulative_work_[block_hash] = add_work(
        parent_work == cumulative_work_.end() ? Work{} : parent_work->second,
        work_from_bits(block.header.bits));
}

bool Blockchain::submit_transaction(const SignedTransaction& transaction, std::string* error) {
    return admit_transaction(transaction, true, error);
}

// Shared by public submissions and internal loads.  `enforce_policy` is false
// for saved mempool entries and transactions rechecked after a reorganization:
// those still must be valid against the UTXO set and free of conflicts, but
// the node's min fee rate, replacement rules, and mempool size limits are not
// applied again.
bool Blockchain::admit_transaction(const SignedTransaction& transaction, bool enforce_policy,
                                   std::string* error) {
    try {
        if (transaction.is_coinbase()) throw std::runtime_error("coinbase cannot enter the mempool");
        const auto id = transaction.id();
        if (mempool_.contains(id) || known_txids_.contains(id))
            throw std::runtime_error("transaction is already known");
        const auto height = this->height() + 1;
        const auto size = transaction.serialized_size();
        const auto& policy = mempool_policy_;

        // Build the UTXO view with every pending transaction applied and index
        // the mempool: outpoint spenders, parent -> children, fees, sizes, age.
        std::map<OutPoint, Hash256> spent_by;
        std::map<Hash256, std::vector<Hash256>> children;
        std::map<Hash256, std::int64_t> fees;
        std::map<Hash256, std::size_t> sizes;
        std::map<Hash256, std::size_t> order_index;
        auto full_view = utxos_;
        std::size_t mempool_bytes = 0;
        for (std::size_t index = 0; index < mempool_order_.size(); ++index) {
            const auto& pending_id = mempool_order_[index];
            const auto& pending = mempool_.at(pending_id);
            const auto pending_size = pending.serialized_size();
            std::int64_t input_total = 0;
            for (const auto& input : pending.inputs) {
                const auto found = full_view.find(input.previous_output);
                if (found == full_view.end())
                    throw std::runtime_error("mempool contains an invalid transaction");
                input_total += found->second.amount;
                spent_by[input.previous_output] = pending_id;
                if (mempool_.contains(input.previous_output.txid))
                    children[input.previous_output.txid].push_back(pending_id);
            }
            std::int64_t output_total = 0;
            for (const auto& output : pending.outputs) output_total += output.amount;
            fees[pending_id] = input_total - output_total;
            sizes[pending_id] = pending_size;
            order_index[pending_id] = index;
            mempool_bytes += pending_size;
            apply_transaction_to(full_view, pending, height);
        }

        // Direct conflicts are pending transactions that already spend one of
        // the new transaction's inputs.  A replacement must also remove every
        // descendant of those transactions.
        std::set<Hash256> replaced;
        if (enforce_policy) {
            for (const auto& input : transaction.inputs) {
                const auto spender = spent_by.find(input.previous_output);
                if (spender != spent_by.end()) replaced.insert(spender->second);
            }
            if (!replaced.empty()) {
                std::vector<Hash256> queue(replaced.begin(), replaced.end());
                while (!queue.empty()) {
                    const auto current = queue.back();
                    queue.pop_back();
                    const auto found = children.find(current);
                    if (found == children.end()) continue;
                    for (const auto& child : found->second) {
                        if (replaced.insert(child).second) queue.push_back(child);
                    }
                }
            }
        }

        // Replacement transactions are validated against the UTXO view with
        // the conflicting transactions and all of their descendants left out.
        std::map<OutPoint, Coin> replaced_view;
        const std::map<OutPoint, Coin>* validation_view = &full_view;
        if (!replaced.empty()) {
            replaced_view = utxos_;
            for (const auto& pending_id : mempool_order_) {
                if (replaced.contains(pending_id)) continue;
                apply_transaction_to(replaced_view, mempool_.at(pending_id), height);
            }
            validation_view = &replaced_view;
        }
        std::int64_t fee = 0;
        validate_transaction(transaction, height, *validation_view, true, &fee);

        std::set<Hash256> evicted;
        if (enforce_policy) {
            if (policy.min_fee_rate > 0 &&
                fee / static_cast<std::int64_t>(size) < policy.min_fee_rate) {
                throw std::runtime_error("transaction fee rate is below the minimum of " +
                                         std::to_string(policy.min_fee_rate) + " atoms per byte");
            }
            if (!replaced.empty()) {
                std::int64_t replaced_fees = 0;
                for (const auto& replaced_id : replaced) {
                    const auto replaced_fee = fees.at(replaced_id);
                    if (compare_fee_rates(fee, size, replaced_fee, sizes.at(replaced_id)) <= 0)
                        throw std::runtime_error(
                            "replacement fee rate must exceed every replaced transaction's fee rate");
                    if (replaced_fees > MAX_MONEY - replaced_fee)
                        throw std::runtime_error("replaced transaction fees overflow");
                    replaced_fees += replaced_fee;
                }
                if (fee <= replaced_fees)
                    throw std::runtime_error(
                        "replacement fee must exceed the combined fee of replaced transactions");
            }

            auto remaining_count = mempool_order_.size() - replaced.size();
            auto remaining_bytes = mempool_bytes;
            for (const auto& replaced_id : replaced) remaining_bytes -= sizes.at(replaced_id);
            if (remaining_count + 1 > policy.max_transactions || remaining_bytes + size > policy.max_bytes) {
                std::set<Hash256> remaining;
                std::map<Hash256, std::size_t> child_count;
                for (const auto& pending_id : mempool_order_) {
                    if (replaced.contains(pending_id)) continue;
                    remaining.insert(pending_id);
                    child_count[pending_id] = 0;
                }
                // Count each transaction's children that stay in the mempool.
                // A transaction is a leaf only when that count reaches zero.
                for (const auto& pending_id : remaining) {
                    for (const auto& input : mempool_.at(pending_id).inputs) {
                        if (remaining.contains(input.previous_output.txid))
                            child_count[input.previous_output.txid] += 1;
                    }
                }
                // Ancestors of the new transaction cannot be evicted, because
                // removing them would invalidate the transaction being admitted.
                std::set<Hash256> ancestors;
                std::vector<Hash256> stack;
                const auto add_ancestor = [&](const Hash256& txid) {
                    if (remaining.contains(txid) && ancestors.insert(txid).second) stack.push_back(txid);
                };
                for (const auto& input : transaction.inputs) add_ancestor(input.previous_output.txid);
                while (!stack.empty()) {
                    const auto current = stack.back();
                    stack.pop_back();
                    for (const auto& input : mempool_.at(current).inputs) add_ancestor(input.previous_output.txid);
                }
                // Evict lowest-fee-rate leaves first; ties go to the oldest.
                // Nothing is removed until the loop finishes and checks pass.
                while (remaining_count + 1 > policy.max_transactions ||
                       remaining_bytes + size > policy.max_bytes) {
                    std::optional<Hash256> candidate;
                    for (const auto& pending_id : remaining) {
                        if (ancestors.contains(pending_id) || child_count.at(pending_id) != 0) continue;
                        if (!candidate.has_value()) {
                            candidate = pending_id;
                            continue;
                        }
                        const auto comparison = compare_fee_rates(
                            fees.at(pending_id), sizes.at(pending_id), fees.at(*candidate), sizes.at(*candidate));
                        if (comparison < 0 ||
                            (comparison == 0 && order_index.at(pending_id) < order_index.at(*candidate))) {
                            candidate = pending_id;
                        }
                    }
                    if (!candidate.has_value()) throw std::runtime_error("mempool is full");
                    if (compare_fee_rates(fee, size, fees.at(*candidate), sizes.at(*candidate)) <= 0)
                        throw std::runtime_error(
                            "mempool is full: fee rate is too low to evict an existing transaction");
                    evicted.insert(*candidate);
                    remaining.erase(*candidate);
                    --remaining_count;
                    remaining_bytes -= sizes.at(*candidate);
                    for (const auto& input : mempool_.at(*candidate).inputs) {
                        if (remaining.contains(input.previous_output.txid))
                            child_count[input.previous_output.txid] -= 1;
                    }
                }
            }
        }

        if (!replaced.empty() || !evicted.empty()) {
            const auto removed = [&](const Hash256& txid) {
                return replaced.contains(txid) || evicted.contains(txid);
            };
            std::vector<Hash256> kept;
            kept.reserve(mempool_order_.size());
            for (const auto& txid : mempool_order_) {
                if (removed(txid)) mempool_.erase(txid);
                else kept.push_back(txid);
            }
            mempool_order_ = std::move(kept);
        }
        mempool_.emplace(id, transaction);
        mempool_order_.push_back(id);
        return true;
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = exception.what();
        return false;
    }
}

std::vector<SignedTransaction> Blockchain::mempool_transactions() const {
    std::vector<SignedTransaction> result;
    result.reserve(mempool_order_.size());
    for (const auto& txid : mempool_order_) result.push_back(mempool_.at(txid));
    return result;
}

bool Blockchain::is_active_block(const Hash256& hash) const {
    const auto block = blocks_.find(hash);
    if (block == blocks_.end()) return false;
    return block->second.height < chain_.size() && chain_[block->second.height].hash() == hash;
}

Block Blockchain::mine(const std::string& miner_address, const std::atomic<bool>* cancel,
                       const std::function<void(std::uint64_t)>& progress) {
    const auto is_cancelled = [cancel] {
        return cancel != nullptr && cancel->load(std::memory_order_relaxed);
    };
    if (is_cancelled()) throw MiningCancelled();
    const auto decoded = decode_address(miner_address);
    if (!decoded.has_value()) throw std::invalid_argument("invalid miner address");
    const auto height = this->height() + 1;

    // Build a complete mempool view to price every package, then select in fee
    // order while respecting dependencies.  A second pass picks up descendants
    // whose lower-fee parent only became available later.
    auto full_view = utxos_;
    std::map<Hash256, std::int64_t> fees;
    for (const auto& txid : mempool_order_) {
        std::int64_t fee = 0;
        try {
            validate_transaction(mempool_.at(txid), height, full_view, true, &fee);
        } catch (const std::exception&) {
            continue;
        }
        fees[txid] = fee;
        apply_transaction_to(full_view, mempool_.at(txid), height);
    }
    std::vector<Hash256> candidates = mempool_order_;
    const auto fee_of = [&fees](const Hash256& txid) {
        const auto found = fees.find(txid);
        return found == fees.end() ? std::int64_t{0} : found->second;
    };
    std::sort(candidates.begin(), candidates.end(), [&](const Hash256& left, const Hash256& right) {
        return fee_of(left) > fee_of(right) || (fee_of(left) == fee_of(right) && left < right);
    });

    auto selected_view = utxos_;
    std::vector<SignedTransaction> selected;
    std::set<Hash256> selected_ids;
    std::int64_t total_fees = 0;
    std::size_t block_bytes = 80 + 4 + 200; // header, tx count, coinbase allowance
    const auto try_add = [&](const Hash256& txid) {
        if (selected_ids.contains(txid) || !fees.contains(txid)) return;
        const auto& transaction = mempool_.at(txid);
        std::int64_t fee = 0;
        try {
            validate_transaction(transaction, height, selected_view, true, &fee);
        } catch (const std::exception&) {
            return;
        }
        if (block_bytes + transaction.serialized_size() > MAX_BLOCK_BYTES) return;
        if (selected.size() + 1 >= MAX_BLOCK_TRANSACTIONS) return;
        block_bytes += transaction.serialized_size();
        total_fees += fee;
        selected.push_back(transaction);
        selected_ids.insert(txid);
        apply_transaction_to(selected_view, transaction, height);
    };
    for (const auto& txid : candidates) try_add(txid);
    for (const auto& txid : mempool_order_) try_add(txid);

    const auto reward = subsidy(height);
    if (reward > MAX_MONEY - total_fees) throw std::runtime_error("block reward overflows");
    SignedTransaction coinbase;
    coinbase.version = 1;
    TxIn input;
    input.previous_output = {Hash256{}, height};
    input.public_key.assign(COINBASE_MESSAGE, COINBASE_MESSAGE + std::strlen(COINBASE_MESSAGE));
    coinbase.inputs.push_back(input);
    coinbase.outputs.push_back(TxOut{reward + total_fees, *decoded});

    Block block;
    block.height = height;
    block.header.version = 1;
    block.header.previous_hash = tip().header.hash();
    block.header.timestamp = std::max(unix_time(), median_time_past() + 1);
    block.header.bits = next_bits();
    block.transactions.push_back(coinbase);
    for (const auto& transaction : selected) block.transactions.push_back(transaction);
    block.header.merkle_root = merkle_root(block.transactions);
    std::uint64_t tries = 0;
    constexpr std::uint64_t CANCEL_CHECK_MASK = 0x1fff; // every 8,192 hashes
    for (;;) {
        ++tries;
        if (meets_target(block.header.hash(), block.header.bits)) break;
        if ((tries & CANCEL_CHECK_MASK) == 0) {
            if (is_cancelled()) throw MiningCancelled();
            if (progress) progress(tries);
        }
        ++block.header.nonce;
    }
    if (progress) progress(tries);

    connect_block(block);
    prune_mempool();
    return block;
}

bool Blockchain::accept_block(const Block& block, std::string* error) {
    const auto block_hash = block.hash();
    try {
        if (blocks_.contains(block_hash)) return true;
        if (block.height == 0) throw std::runtime_error("genesis block is already known");

        // The common case: the block extends the active tip, so it can be
        // connected directly without replaying history.
        if (block.header.previous_hash == tip().header.hash()) {
            connect_block(block);
            prune_mempool();
            return true;
        }

        const auto parent = blocks_.find(block.header.previous_hash);
        if (parent == blocks_.end()) throw std::runtime_error("orphan block: parent is unknown");
        if (block.height != parent->second.height + 1) throw std::runtime_error("block has the wrong height");
        if (block.header.bits != expected_bits_for(parent->second))
            throw std::runtime_error("block has the wrong difficulty target");
        if (!meets_target(block_hash, block.header.bits))
            throw std::runtime_error("block does not meet its proof-of-work target");
        if (block.header.timestamp <= median_time_past_for(parent->second))
            throw std::runtime_error("block timestamp is too old");
        if (block.header.timestamp > unix_time() + MAX_FUTURE_BLOCK_TIME)
            throw std::runtime_error("block timestamp is too far in the future");
        if (block.transactions.empty()) throw std::runtime_error("block has no transactions");
        if (block.transactions.size() > MAX_BLOCK_TRANSACTIONS)
            throw std::runtime_error("block has too many transactions");
        if (block.serialized_size() > MAX_BLOCK_BYTES) throw std::runtime_error("block is too large");
        if (block.header.merkle_root != merkle_root(block.transactions))
            throw std::runtime_error("invalid merkle root");
        if (!block.transactions.front().is_coinbase())
            throw std::runtime_error("block does not start with a coinbase");
        if (block.transactions.front().coinbase_height() != block.height)
            throw std::runtime_error("coinbase does not commit to its height");

        std::set<Hash256> in_block;
        for (std::size_t i = 0; i < block.transactions.size(); ++i) {
            if (block.transactions[i].is_coinbase() && i != 0)
                throw std::runtime_error("block has more than one coinbase");
            if (!in_block.insert(block.transactions[i].id()).second)
                throw std::runtime_error("block contains a duplicate transaction");
        }

        // Keep the side branch even when it does not win.  A later extension can
        // make it the most-work chain.
        const auto work = add_work(cumulative_work_.at(parent->first), work_from_bits(block.header.bits));
        blocks_[block_hash] = block;
        cumulative_work_[block_hash] = work;
        if (compare_work(work, chain_work()) <= 0) return true;

        try {
            activate_tip(block);
        } catch (...) {
            // The candidate lost validation during replay; forget it instead of
            // leaving a block that can never become active.
            blocks_.erase(block_hash);
            cumulative_work_.erase(block_hash);
            throw;
        }
        return true;
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = exception.what();
        return false;
    }
}

std::uint32_t Blockchain::median_time_past_for(const Block& block) const {
    std::vector<std::uint32_t> times;
    const Block* cursor = &block;
    for (int i = 0; i < 11; ++i) {
        times.push_back(cursor->header.timestamp);
        if (cursor->height == 0) break;
        const auto parent = blocks_.find(cursor->header.previous_hash);
        if (parent == blocks_.end()) break;
        cursor = &parent->second;
    }
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
}

std::uint32_t Blockchain::expected_bits_for(const Block& parent) const {
    const auto next_height = parent.height + 1;
    if (next_height % RETARGET_INTERVAL != 0) return parent.header.bits;

    // chain_[next_height - RETARGET_INTERVAL] is the first block of the
    // interval, which is RETARGET_INTERVAL - 1 parents back from the parent.
    const Block* cursor = &parent;
    for (std::uint32_t i = 0; i + 1 < RETARGET_INTERVAL; ++i) {
        const auto ancestor = blocks_.find(cursor->header.previous_hash);
        if (ancestor == blocks_.end())
            throw std::runtime_error("side branch is missing a retarget ancestor");
        cursor = &ancestor->second;
    }
    return next_work_required(parent.header.bits, cursor->header.timestamp, parent.header.timestamp);
}

void Blockchain::activate_tip(const Block& candidate_tip) {
    std::vector<Block> candidate;
    const Block* cursor = &candidate_tip;
    while (true) {
        candidate.push_back(*cursor);
        if (cursor->height == 0) break;
        const auto parent = blocks_.find(cursor->header.previous_hash);
        if (parent == blocks_.end()) throw std::runtime_error("candidate chain is disconnected");
        cursor = &parent->second;
    }
    std::reverse(candidate.begin(), candidate.end());

    // Replay the entire candidate branch before touching the active state.  A
    // bad side branch therefore cannot corrupt the current UTXO set.
    Blockchain replay;
    for (std::size_t i = 1; i < candidate.size(); ++i) replay.connect_block(candidate[i]);

    std::vector<SignedTransaction> pending;
    pending.reserve(mempool_order_.size());
    for (const auto& txid : mempool_order_) pending.push_back(mempool_.at(txid));

    auto old_blocks = std::move(blocks_);
    auto old_work = std::move(cumulative_work_);

    chain_ = std::move(replay.chain_);
    utxos_ = std::move(replay.utxos_);
    known_txids_ = std::move(replay.known_txids_);

    blocks_ = std::move(old_blocks);
    for (auto& [hash, block] : replay.blocks_) blocks_.try_emplace(hash, std::move(block));
    cumulative_work_ = std::move(old_work);
    for (auto& [hash, work] : replay.cumulative_work_) cumulative_work_[hash] = work;

    // Pending transactions are rechecked against the winning branch.  Conflicts
    // and transactions confirmed by the new branch are dropped.
    mempool_.clear();
    mempool_order_.clear();
    for (auto& transaction : pending) {
        std::string ignored;
        admit_transaction(transaction, false, &ignored);
    }
}

std::array<std::uint64_t, 4> Blockchain::chain_work() const {
    const auto found = cumulative_work_.find(tip().hash());
    return found == cumulative_work_.end() ? Work{} : found->second;
}

void Blockchain::prune_mempool() {
    if (mempool_.empty() && mempool_order_.empty()) return;
    auto view = utxos_;
    std::vector<Hash256> kept;
    kept.reserve(mempool_order_.size());
    for (const auto& txid : mempool_order_) {
        const auto found = mempool_.find(txid);
        if (found == mempool_.end()) continue;
        try {
            validate_transaction(found->second, height() + 1, view, true, nullptr);
            apply_transaction_to(view, found->second, height() + 1);
            kept.push_back(txid);
        } catch (const std::exception&) {
            // The transaction was confirmed by another block or conflicts with
            // the new tip; it can no longer be mined.
        }
    }
    for (const auto& txid : mempool_order_) {
        if (std::find(kept.begin(), kept.end(), txid) == kept.end()) mempool_.erase(txid);
    }
    mempool_order_ = std::move(kept);
}

std::int64_t Blockchain::balance(const std::string& address) const {
    const auto decoded = decode_address(address);
    if (!decoded.has_value()) return 0;
    std::int64_t total = 0;
    for (const auto& [outpoint, coin] : utxos_) {
        (void)outpoint;
        if (coin.pubkey_hash == *decoded) total += coin.amount;
    }
    return total;
}

std::vector<std::pair<OutPoint, Coin>> Blockchain::spendable_coins(const std::string& address) const {
    const auto decoded = decode_address(address);
    if (!decoded.has_value()) return {};
    std::set<OutPoint> pending_spends;
    for (const auto& [txid, transaction] : mempool_) {
        (void)txid;
        for (const auto& input : transaction.inputs) pending_spends.insert(input.previous_output);
    }
    const auto next_height = height() + 1;
    std::vector<std::pair<OutPoint, Coin>> result;
    for (const auto& [outpoint, coin] : utxos_) {
        if (coin.pubkey_hash != *decoded) continue;
        if (pending_spends.contains(outpoint)) continue;
        if (coin.coinbase && (next_height < coin.height || next_height - coin.height < COINBASE_MATURITY))
            continue;
        result.push_back({outpoint, coin});
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.second.amount > right.second.amount;
    });
    return result;
}

std::int64_t Blockchain::spendable_balance(const std::string& address) const {
    std::int64_t total = 0;
    for (const auto& [outpoint, coin] : spendable_coins(address)) {
        (void)outpoint;
        total += coin.amount;
    }
    return total;
}

std::vector<std::pair<OutPoint, Coin>> Blockchain::coins_for_address(const std::string& address) const {
    const auto decoded = decode_address(address);
    if (!decoded.has_value()) return {};
    std::vector<std::pair<OutPoint, Coin>> result;
    for (const auto& [outpoint, coin] : utxos_) {
        if (coin.pubkey_hash == *decoded) result.push_back({outpoint, coin});
    }
    return result;
}

std::int64_t Blockchain::total_unspent() const {
    std::int64_t total = 0;
    for (const auto& [outpoint, coin] : utxos_) {
        (void)outpoint;
        total += coin.amount;
    }
    return total;
}

bool Blockchain::validate_chain(std::string* error) const {
    try {
        Blockchain replay;
        for (std::size_t i = 1; i < chain_.size(); ++i) replay.connect_block(chain_[i]);
        if (replay.tip().header.hash() != tip().header.hash()) throw std::runtime_error("replayed chain does not match");
        return true;
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = exception.what();
        return false;
    }
}

void Blockchain::save(const std::filesystem::path& path) const {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(1 + chain_.size() * 200);
    bytes.insert(bytes.end(), {'R', 'V', 'C', 'C'});
    append_u32(bytes, 1); // storage version
    append_u32(bytes, static_cast<std::uint32_t>(chain_.size()));
    for (const auto& block : chain_) {
        append_u32(bytes, block.height);
        append_u32(bytes, block.header.version);
        append_hash(bytes, block.header.previous_hash);
        append_hash(bytes, block.header.merkle_root);
        append_u32(bytes, block.header.timestamp);
        append_u32(bytes, block.header.bits);
        append_u32(bytes, block.header.nonce);
        append_u32(bytes, static_cast<std::uint32_t>(block.transactions.size()));
        for (const auto& transaction : block.transactions) serialize_transaction(bytes, transaction);
    }
    append_u32(bytes, static_cast<std::uint32_t>(mempool_order_.size()));
    for (const auto& txid : mempool_order_) serialize_transaction(bytes, mempool_.at(txid));

    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) throw std::runtime_error("cannot write chain file: " + path.string());
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.flush();
        if (!stream) throw std::runtime_error("cannot write chain file: " + path.string());
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::rename(temporary, path);
}

Blockchain Blockchain::load(const std::filesystem::path& path, MempoolPolicy policy) {
    const auto bytes = read_file(path);
    Reader reader(bytes);
    reader.magic();
    if (reader.u32() != 1) throw std::runtime_error("unsupported chain file version");
    const auto block_count = reader.u32();
    if (block_count == 0 || block_count > 100'000'000) throw std::runtime_error("invalid block count in chain file");
    std::vector<Block> blocks;
    blocks.reserve(block_count);
    for (std::uint32_t i = 0; i < block_count; ++i) {
        Block block;
        block.height = reader.u32();
        block.header.version = reader.u32();
        block.header.previous_hash = reader.hash();
        block.header.merkle_root = reader.hash();
        block.header.timestamp = reader.u32();
        block.header.bits = reader.u32();
        block.header.nonce = reader.u32();
        const auto transaction_count = reader.u32();
        if (transaction_count == 0 || transaction_count > MAX_BLOCK_TRANSACTIONS)
            throw std::runtime_error("invalid transaction count in chain file");
        block.transactions.reserve(transaction_count);
        for (std::uint32_t j = 0; j < transaction_count; ++j) block.transactions.push_back(read_transaction(reader));
        if (block.serialized_size() > MAX_BLOCK_BYTES) throw std::runtime_error("oversized block in chain file");
        blocks.push_back(std::move(block));
    }
    const auto mempool_count = reader.u32();
    if (mempool_count > MAX_MEMPOOL_TRANSACTIONS) throw std::runtime_error("invalid mempool count in chain file");
    std::vector<SignedTransaction> mempool;
    mempool.reserve(mempool_count);
    for (std::uint32_t i = 0; i < mempool_count; ++i) mempool.push_back(read_transaction(reader));
    if (reader.remaining() != 0) throw std::runtime_error("trailing data in chain file");

    if (blocks.empty() || blocks.front().header.hash() != genesis_hash())
        throw std::runtime_error("chain file starts from the wrong genesis block");

    Blockchain result(policy);
    for (std::size_t i = 1; i < blocks.size(); ++i) result.connect_block(blocks[i]);
    for (const auto& transaction : mempool) {
        std::string error;
        if (!result.admit_transaction(transaction, false, &error))
            throw std::runtime_error("invalid transaction in mempool: " + error);
    }
    return result;
}

} // namespace revocoin
