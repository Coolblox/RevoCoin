#include "revocoin/remote_mine.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace revocoin {

RemoteMineResult mine_remote_block(const Blockchain& local,
                                   const std::string& miner_address,
                                   const FetchPeerChain& fetch_chain,
                                   const SubmitPeerBlock& submit_block,
                                   int max_attempts,
                                   const SleepFor& sleep_for,
                                   const std::atomic<bool>* cancel,
                                   const std::function<void(std::uint64_t)>& progress) {
    RemoteMineResult result;
    if (max_attempts < 1) max_attempts = 1;
    const auto is_cancelled = [cancel] {
        return cancel != nullptr && cancel->load(std::memory_order_relaxed);
    };
    const auto stop_cancelled = [&result] {
        result.accepted = false;
        result.cancelled = true;
        result.error = "mining cancelled";
        result.status = 0;
        return result;
    };
    if (is_cancelled()) return stop_cancelled();

    const auto pending_transactions = local.mempool_transactions();
    std::vector<Hash256> pending_ids;
    pending_ids.reserve(pending_transactions.size());
    for (const auto& transaction : pending_transactions) pending_ids.push_back(transaction.id());
    result.pending_total = static_cast<int>(pending_transactions.size());

    for (int attempt = 1; attempt <= max_attempts; ++attempt) {
        if (is_cancelled()) return stop_cancelled();
        result.attempts = attempt;
        Blockchain candidate;
        std::string fetch_error;
        if (!fetch_chain(candidate, local, &fetch_error)) {
            if (is_cancelled()) return stop_cancelled();
            result.error = fetch_error.empty() ? "cannot fetch the peer chain" : fetch_error;
            result.status = 0;
            return result;
        }

        // Carry every local pending transaction over to the candidate.  An
        // incremental fetch already copied the local mempool; a full-chain
        // fetch starts with the peer's mempool.  A pending transaction that is
        // already confirmed on the peer is counted.  One that is invalid on
        // the peer's chain (for example a conflicting spend was confirmed) is
        // reported and skipped so it cannot block the block; it leaves the
        // local mempool only when the caller applies the accepted candidate.
        std::set<Hash256> confirmed_before;
        std::vector<DroppedPending> dropped;
        for (std::size_t index = 0; index < pending_transactions.size(); ++index) {
            if (is_cancelled()) return stop_cancelled();
            const auto& transaction = pending_transactions[index];
            const auto& txid = pending_ids[index];
            if (candidate.has_confirmed_transaction(txid)) {
                confirmed_before.insert(txid);
                continue;
            }
            if (candidate.mempool().contains(txid)) continue;
            std::string reason;
            if (!candidate.submit_transaction(transaction, &reason)) {
                if (candidate.has_confirmed_transaction(txid)) {
                    confirmed_before.insert(txid);
                    continue;
                }
                dropped.push_back(DroppedPending{txid, reason.empty() ? "rejected" : reason});
            }
        }

        if (is_cancelled()) return stop_cancelled();
        Block block;
        try {
            block = candidate.mine(miner_address, cancel, progress);
        } catch (const MiningCancelled&) {
            return stop_cancelled();
        } catch (const std::exception& exception) {
            result.error = exception.what();
            result.status = 0;
            return result;
        }

        int confirmed_in_block = 0;
        int already_confirmed = 0;
        for (const auto& txid : pending_ids) {
            if (!candidate.has_confirmed_transaction(txid)) continue;
            if (confirmed_before.contains(txid)) ++already_confirmed;
            else ++confirmed_in_block;
        }

        const auto submission = submit_block(block);
        result.status = submission.status;
        if (submission.accepted) {
            result.accepted = true;
            result.block = std::move(block);
            result.candidate = std::move(candidate);
            result.pending_in_block = confirmed_in_block;
            result.pending_already_confirmed = already_confirmed;
            result.pending_dropped = static_cast<int>(dropped.size());
            result.dropped = std::move(dropped);
            result.error.clear();
            return result;
        }
        if (is_cancelled()) return stop_cancelled();

        result.error = submission.error.empty()
                           ? ("peer rejected the block: HTTP " + std::to_string(submission.status))
                           : submission.error;
        if (submission.status == 403) return result; // peer does not accept block submissions
        if (submission.status == 429) {
            if (attempt == max_attempts) return result;
            const int seconds = std::clamp(submission.retry_after, 1, 30);
            if (sleep_for) sleep_for(seconds * 1000);
            if (is_cancelled()) return stop_cancelled();
            continue;
        }
        if (submission.status == 400 || submission.status == 409) {
            // Another miner extended the chain between our fetch and submit, or
            // the peer gave a different reason for a stale tip.  Retry from a
            // fresh tip; the local chain and its pending transactions were not
            // modified.
            if (attempt == max_attempts) return result;
            if (sleep_for) sleep_for(250 * attempt);
            if (is_cancelled()) return stop_cancelled();
            continue;
        }
        return result;
    }
    return result;
}

} // namespace revocoin
