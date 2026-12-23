#pragma once

#include "revocoin/chain.hpp"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace revocoin {

// Result of one POST /blocks request.
struct MineSubmission {
    bool accepted = false;
    int status = 0;
    std::string error;
    int retry_after = 0;
};

struct DroppedPending {
    Hash256 id{};
    std::string reason;
};

struct RemoteMineResult {
    bool accepted = false;
    Block block;
    // On success: the peer's fresh chain with valid local pending
    // transactions re-submitted and the new block connected.  Local pending
    // transactions that are invalid on the peer's chain are listed in
    // `dropped` and left out of the candidate.  On failure the candidate is
    // empty and the caller's local chain (including its mempool) stays
    // untouched.
    Blockchain candidate;
    int attempts = 0;
    int pending_total = 0;
    int pending_in_block = 0;             // local pending txs confirmed by our block
    int pending_already_confirmed = 0;    // local pending txs already confirmed on the peer
    int pending_dropped = 0;              // local pending txs invalid on the peer's chain
    std::vector<DroppedPending> dropped;
    std::string error;
    int status = 0;
    bool cancelled = false;               // stopped through the optional cancel flag
};

// Returns a chain at the peer's freshest tip.  It is given a copy of the local
// chain and must extend it (through /blocks pages) or replace it with the
// peer's validated full chain (/chain).  Returning false aborts this peer.
using FetchPeerChain = std::function<bool(Blockchain& candidate, const Blockchain& local, std::string* error)>;
using SubmitPeerBlock = std::function<MineSubmission(const Block& block)>;
using SleepFor = std::function<void(int milliseconds)>;

// Mines one block against a live peer without losing valid local pending
// payments:
//  - fetch the peer's freshest tip on every attempt,
//  - re-submit the local mempool transactions; a pending transaction that is
//    already confirmed on the peer is counted, and one that is invalid on the
//    peer's chain (for example because a conflicting spend was confirmed) is
//    reported in `dropped` instead of blocking the block,
//  - mine on a candidate copy (the local chain is never modified),
//  - submit the block, retrying fresh-tip races (HTTP 400/409) and rate limits
//    (HTTP 429, honouring Retry-After),
//  - return the accepted candidate only when the peer accepted the block.
// Applying the candidate drops reported pending transactions from the local
// mempool, so callers should tell the user which payments were removed.
// When `cancel` becomes true the operation stops (aborting between attempts,
// during a sleep, or inside proof-of-work) and returns with cancelled=true and
// the caller's chain untouched.  `progress` forwards proof-of-work progress.
[[nodiscard]] RemoteMineResult mine_remote_block(const Blockchain& local,
                                                 const std::string& miner_address,
                                                 const FetchPeerChain& fetch_chain,
                                                 const SubmitPeerBlock& submit_block,
                                                 int max_attempts = 4,
                                                 const SleepFor& sleep_for = {},
                                                 const std::atomic<bool>* cancel = nullptr,
                                                 const std::function<void(std::uint64_t)>& progress = {});

} // namespace revocoin
