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
                                   const SleepFor& sleep_for) {
    RemoteMineResult result;
    if (max_attempts < 1) max_attempts = 1;

    const auto pending_transactions = local.mempool_transactions();
    std::vector<Hash256> pending_ids;
    pending_ids.reserve(pending_transactions.size());
    for (const auto& transaction : pending_transactions) pending_ids.push_back(transaction.id());
    result.pending_total = static_cast<int>(pending_transactions.size());

    for (int attempt = 1; attempt <= max_attempts; ++attempt) {
        result.attempts = attempt;
        Blockchain candidate;
        std::string fetch_error;
        if (!fetch_chain(candidate, local, &fetch_error)) {
            result.error = fetch_error.empty() ? "cannot fetch the peer chain" : fetch_error;
            result.status = 0;
            return result;
        }

        // Carry every local pending transaction over to the candidate.  An
        // incremental fetch already copied the local mempool; a full-chain
        // fetch starts with the peer's mempool.  A pending transaction that is
        // neither confirmed nor valid in the candidate means the peer is on a
        // different branch, so stop before touching anything.
        std::set<Hash256> confirmed_before;
        for (std::size_t index = 0; index < pending_transactions.size(); ++index) {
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
                result.error = "pending transaction " + hash_to_string(txid) +
                               " cannot be included on the peer's chain: " +
                               (reason.empty() ? "rejected" : reason);
                result.status = 0;
                return result;
            }
        }

        Block block;
        try {
            block = candidate.mine(miner_address);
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
            result.error.clear();
            return result;
        }

        result.error = submission.error.empty()
                           ? ("peer rejected the block: HTTP " + std::to_string(submission.status))
                           : submission.error;
        if (submission.status == 403) return result; // peer does not accept block submissions
        if (submission.status == 429) {
            if (attempt == max_attempts) return result;
            const int seconds = std::clamp(submission.retry_after, 1, 30);
            if (sleep_for) sleep_for(seconds * 1000);
            continue;
        }
        if (submission.status == 400 || submission.status == 409) {
            // Another miner extended the chain between our fetch and submit, or
            // the peer gave a different reason for a stale tip.  Retry from a
            // fresh tip; the local chain and its pending transactions were not
            // modified.
            if (attempt == max_attempts) return result;
            if (sleep_for) sleep_for(250 * attempt);
            continue;
        }
        return result;
    }
    return result;
}

} // namespace revocoin
