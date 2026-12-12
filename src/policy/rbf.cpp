// Copyright (c) 2016-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "policy/rbf.h"

#include "consensus/tx_verify.h"
#include "policy/truc_policy.h"

#include <set>
#include <vector>

CFeeRate incrementalRelayFee = CFeeRate(DEFAULT_INCREMENTAL_RELAY_FEE);

RBFTransactionState IsRBFOptIn(const CTransaction& tx, const CTxMemPool& pool)
{
    LOCK(pool.cs);

    if (SignalsOptInRBF(tx) || tx.nVersion == TRUC_VERSION) {
        return RBFTransactionState::REPLACEABLE_BIP125;
    }

    std::set<CTxMemPool::txiter, CTxMemPool::CompareIteratorByHash> seen;
    std::vector<CTxMemPool::txiter> queue;

    const auto itSelf = pool.mapTx.find(tx.GetHash());
    if (itSelf != pool.mapTx.end()) {
        for (CTxMemPool::txiter parent : pool.GetMemPoolParents(itSelf)) {
            if (seen.insert(parent).second) {
                queue.push_back(parent);
            }
        }
    } else {
        for (const CTxIn& txin : tx.vin) {
            const auto itParent = pool.mapTx.find(txin.prevout.hash);
            if (itParent != pool.mapTx.end() && seen.insert(itParent).second) {
                queue.push_back(itParent);
            }
        }
    }

    while (!queue.empty()) {
        CTxMemPool::txiter anc = queue.back();
        queue.pop_back();
        const CTransaction& ancTx = anc->GetTx();
        if (SignalsOptInRBF(ancTx) || ancTx.nVersion == TRUC_VERSION) {
            return RBFTransactionState::REPLACEABLE_BIP125;
        }
        for (CTxMemPool::txiter parent : pool.GetMemPoolParents(anc)) {
            if (seen.insert(parent).second) {
                queue.push_back(parent);
            }
        }
    }

    return RBFTransactionState::FINAL;
}

bool IsReplaceableByPolicy(const CTransaction& tx, const CTxMemPool& pool, bool fFullRBF)
{
    if (IsZeroCoinPoWTransaction(tx)) {
        return false;
    }
    if (fFullRBF) {
        return true;
    }
    return IsRBFOptIn(tx, pool) == RBFTransactionState::REPLACEABLE_BIP125;
}
