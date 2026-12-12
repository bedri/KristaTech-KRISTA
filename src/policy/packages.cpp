// Copyright (c) 2021-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "policy/packages.h"

#include "consensus/tx_verify.h"

#include <map>
#include <set>

bool IsWellFormedPackage(const std::vector<CTransaction>& txns, std::string& reason)
{
    if (txns.empty()) {
        reason = "empty-package";
        return false;
    }
    if (txns.size() > MAX_PACKAGE_COUNT) {
        reason = "package-too-many-transactions";
        return false;
    }

    int64_t totalWeight = 0;
    std::map<uint256, size_t> txIndexByHash;
    for (size_t i = 0; i < txns.size(); ++i) {
        const uint256& txid = txns[i].GetHash();
        if (!txIndexByHash.emplace(txid, i).second) {
            reason = "package-contains-duplicates";
            return false;
        }
        totalWeight += GetTransactionWeight(txns[i]);
        if (totalWeight > MAX_PACKAGE_WEIGHT) {
            reason = "package-too-large";
            return false;
        }
    }

    std::set<COutPoint> seenInputs;
    for (size_t i = 0; i < txns.size(); ++i) {
        const CTransaction& tx = txns[i];
        const bool fZeroCoin = IsZeroCoinPoWTransaction(tx);
        for (const CTxIn& txin : tx.vin) {
            if (!fZeroCoin && !seenInputs.insert(txin.prevout).second) {
                reason = "conflict-in-package";
                return false;
            }
            const auto itParent = txIndexByHash.find(txin.prevout.hash);
            if (itParent != txIndexByHash.end() && itParent->second >= i) {
                reason = "package-not-sorted";
                return false;
            }
        }
    }

    return true;
}

bool IsChildWithParents(const std::vector<CTransaction>& txns)
{
    if (txns.size() < 2) {
        return false;
    }

    std::set<uint256> parentTxids;
    for (size_t i = 0; i + 1 < txns.size(); ++i) {
        if (!parentTxids.insert(txns[i].GetHash()).second) {
            return false;
        }
    }

    // Preceding transactions must be mutually unlinked (strictly a 1-hop parent layer).
    for (size_t i = 0; i + 1 < txns.size(); ++i) {
        for (const CTxIn& txin : txns[i].vin) {
            if (parentTxids.count(txin.prevout.hash)) {
                return false;
            }
        }
    }

    // The child (final transaction) must spend at least one output of every parent.
    std::set<uint256> spentParents;
    const CTransaction& child = txns.back();
    for (const CTxIn& txin : child.vin) {
        if (parentTxids.count(txin.prevout.hash)) {
            spentParents.insert(txin.prevout.hash);
        }
    }
    return spentParents.size() == parentTxids.size();
}
