#pragma once

#include "revocoin/chain.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace revocoin::p2p {

// Wire encoding shared with the JavaScript node.  Hashes in block and
// transaction JSON use the raw SHA-256 byte order, exactly like the JavaScript
// implementation.  Use `hash_to_string` only for human-facing labels.
[[nodiscard]] std::string encode_block(const Block& block);
[[nodiscard]] Block decode_block(const std::string& text);
[[nodiscard]] std::string encode_transaction(const SignedTransaction& transaction);
[[nodiscard]] SignedTransaction decode_transaction(const std::string& text);

// Peer address rules shared with the JavaScript node.  Configured and
// bootstrap peers are explicit operator choices; address gossip learns at most
// this many extra peers, in memory only, without evicting configured peers.
inline constexpr std::size_t MAX_DISCOVERED_PEERS = 8;
inline constexpr std::size_t MAX_GOSSIP_CANDIDATES = 64;

// Normalizes a peer base URL (`http://` or `https://`, optional port, no
// credentials, path, query, or fragment).  Returns an empty string when the
// value is not a valid peer base URL.
[[nodiscard]] std::string normalize_peer_url(const std::string& value);

// Returns the normalized candidate when address gossip from `advertiser` may
// introduce it: public HTTPS hostnames from any peer, or plain-HTTP local
// network peers only when the advertiser is itself a plain-HTTP local peer.
[[nodiscard]] std::string gossip_peer_allowed(const std::string& candidate,
                                              const std::string& advertiser);

// Applies a `/chain` response to a local chain.  Blocks are imported with the
// same cumulative-work fork choice as the node, and valid mempool transactions
// are merged.  A malformed response is rejected without changing the chain.
struct ChainImport {
    bool changed = false;   // the active tip moved, including a reorganization
    bool updated = false;   // at least one block or transaction was accepted
    std::size_t imported = 0;
    std::size_t pending = 0;
};
[[nodiscard]] ChainImport import_chain(Blockchain& chain, const std::string& json,
                                       std::string* error = nullptr);

// Applies one `GET /blocks?from=N&limit=M` page to a chain the caller copied
// from its local state.  Blocks must be contiguous starting at `from`, which
// must equal the chain's next height, and each block must become the new active
// tip.  On error the chain may have been partially extended, so callers should
// discard it and fall back to `/chain`.  The returned info also carries the
// peer's reported height and tip so callers can detect forks or stale tips.
struct BlocksImport {
    std::size_t blocks = 0;
    bool extended = false;
    std::uint64_t from = 0;
    std::uint64_t limit = 0;
    std::uint64_t height = 0;
    Hash256 tip{};
};
[[nodiscard]] BlocksImport import_blocks_page(Blockchain& chain, const std::string& json,
                                              std::string* error = nullptr);

// Strictly decodes a `/chain` document into a fresh chain.  Unlike
// import_chain(), every block must connect to the previous one; any invalid
// block rejects the whole document and leaves `out` unchanged.
[[nodiscard]] bool decode_chain_document(Blockchain& out, const std::string& json,
                                         std::string* error = nullptr);

// A small HTTP transport with the same routes as the JavaScript node.  Peer
// sync pulls `/chain` and imports blocks in order; `accept_block` applies
// cumulative-work fork choice, so a peer with a more-work branch causes a
// reorganization without any transport-specific logic.
class Server {
public:
    struct Options {
        std::string host = "127.0.0.1";
        // The JavaScript node defaults to 28444.  The C++ node uses a
        // neighbouring port so both can run on one machine.
        int port = 28447;
        std::vector<std::string> peers;
        // Seeds for address gossip (`--bootstrap` / `--bootstrap-file`).  They
        // are synced like configured peers and are never evicted.
        std::vector<std::string> bootstrap_peers;
        bool read_only = false;
        // Public relays serve the explorer and accept validated signed
        // transactions plus finished blocks, with per-client rate limits.
        // Mining stays on a local writable node.
        bool public_relay = false;
        // Only enable when a trusted reverse proxy sets CF-Connecting-IP or
        // X-Forwarded-For; otherwise clients could spoof their rate-limit key.
        bool trust_proxy = false;
        // Per client IP and per minute.  Zero disables a limiter.
        std::uint32_t request_rate_limit = 240;
        std::uint32_t block_rate_limit = 30;
        std::uint32_t transaction_rate_limit = 60;
        std::uint32_t sync_interval_ms = 15'000;
        // Tests drive sync_once() directly instead of racing a background loop.
        bool auto_sync = true;
        std::function<void()> on_change = [] {};
    };

    Server(Blockchain& chain, Options options);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Binds the HTTP port and starts the listener plus the sync loop.  Pass a
    // port of 0 to let the operating system choose one (used by tests).
    bool start(std::string* error = nullptr);
    void stop();
    // Blocks until the HTTP listener exits.
    void wait();

    [[nodiscard]] int port() const;
    [[nodiscard]] bool running() const;
    // Pulls every known peer once (configured, bootstrap, and discovered).
    // Returns true when the active tip changed, including after a
    // reorganization.
    bool sync_once();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace revocoin::p2p
