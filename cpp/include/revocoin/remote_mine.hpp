#pragma once

#include "revocoin/chain.hpp"

#include <functional>
#include <string>

namespace revocoin {

// Result of one POST /blocks request.
struct MineSubmission {
    bool accepted = false;
    int status = 0;
    std::string error;
    int retry_after = 0;
};

struct RemoteMineResult {
    bool accepted = false;
    Block block;
    // On success: the peer's fresh chain with local pending transactions
    // re-submitted and the new block connected.  On failure it is empty and
    // the caller's local chain (including its mempool) must stay untouched.
    Blockchain candidate;
    int attempts = 0;
    int pending_total = 0;
    int pending_in_block = 0;             // local pending txs confirmed by our block
    int pending_already_confirmed = 0;    // local pending txs already confirmed on the peer
    std::string error;
    int status = 0;
};

// Returns a chain at the peer's freshest tip.  It is given a copy of the local
// chain and must extend it (through /blocks pages) or replace it with the
// peer's validated full chain (/chain).  Returning false aborts this peer.
using FetchPeerChain = std::function<bool(Blockchain& candidate, const Blockchain& local, std::string* error)>;
using SubmitPeerBlock = std::function<MineSubmission(const Block& block)>;
using SleepFor = std::function<void(int milliseconds)>;

// Mines one block against a live peer without losing local pending payments:
//  - fetch the peer's freshest tip on every attempt,
//  - re-submit the local mempool transactions and refuse to continue if any
//    pending transaction cannot be included or confirmed on the peer's chain,
//  - mine on a candidate copy (the local chain is never modified),
//  - submit the block, retrying fresh-tip races (HTTP 400/409) and rate limits
//    (HTTP 429, honouring Retry-After),
//  - return the accepted candidate only when the peer accepted the block.
[[nodiscard]] RemoteMineResult mine_remote_block(const Blockchain& local,
                                                 const std::string& miner_address,
                                                 const FetchPeerChain& fetch_chain,
                                                 const SubmitPeerBlock& submit_block,
                                                 int max_attempts = 4,
                                                 const SleepFor& sleep_for = {});

} // namespace revocoin
