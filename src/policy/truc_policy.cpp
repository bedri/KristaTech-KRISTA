// Copyright (c) 2024-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "policy/truc_policy.h"

#include "consensus/tx_verify.h"
#include "tinyformat.h"

#include <vector>

bool SingleTRUCChecks(const CTransaction& tx,
                      const CTxMemPool& pool,
                      const CTxMemPool::setEntries& setAncestors,
                      const CTxMemPool::setEntries& setAllConflicts,
                      std::string& errString,
                      CTxMemPool::txiter* siblingToEvictOut)
{
    AssertLockHeld(pool.cs);
    if (siblingToEvictOut) {
        *siblingToEvictOut = pool.mapTx.end();
    }

    std::vector<CTxMemPool::txiter> effectiveAncestors;
    effectiveAncestors.reserve(setAncestors.size());
    for (CTxMemPool::txiter it : setAncestors) {
        if (!setAllConflicts.count(it)) {
            effectiveAncestors.push_back(it);
        }
    }

    if (tx.nVersion != TRUC_VERSION) {
        for (CTxMemPool::txiter it : effectiveAncestors) {
            if (it->GetTx().nVersion == TRUC_VERSION) {
                errString = strprintf("TRUC-violation: non-version=3 tx %s cannot spend from version=3 tx %s",
                                      tx.GetHash().ToString(), it->GetTx().GetHash().ToString());
                return false;
            }
        }
        return true;
    }

    const int64_t weight = GetTransactionWeight(tx);
    if (weight > TRUC_MAX_WEIGHT) {
        errString = strprintf("TRUC-violation: version=3 tx %s weight (%lld) exceeds maximum (%lld)",
                              tx.GetHash().ToString(), static_cast<long long>(weight),
                              static_cast<long long>(TRUC_MAX_WEIGHT));
        return false;
    }

    for (CTxMemPool::txiter it : effectiveAncestors) {
        if (it->GetTx().nVersion != TRUC_VERSION) {
            errString = strprintf("TRUC-violation: version=3 tx %s cannot spend from non-version=3 tx %s",
                                  tx.GetHash().ToString(), it->GetTx().GetHash().ToString());
            return false;
        }
    }

    if (effectiveAncestors.size() + 1 > TRUC_ANCESTOR_LIMIT) {
        errString = strprintf("TRUC-violation: version=3 tx %s would exceed ancestor limit of %u",
                              tx.GetHash().ToString(), TRUC_ANCESTOR_LIMIT);
        return false;
    }

    if (effectiveAncestors.size() == 1) {
        if (weight > TRUC_CHILD_MAX_WEIGHT) {
            errString = strprintf("TRUC-violation: version=3 child tx %s weight (%lld) exceeds child limit (%lld)",
                                  tx.GetHash().ToString(), static_cast<long long>(weight),
                                  static_cast<long long>(TRUC_CHILD_MAX_WEIGHT));
            return false;
        }

        CTxMemPool::txiter itParent = effectiveAncestors[0];
        std::vector<CTxMemPool::txiter> otherChildren;
        for (CTxMemPool::txiter itChild : pool.GetMemPoolChildren(itParent)) {
            if (!setAllConflicts.count(itChild) && itChild->GetTx().GetHash() != tx.GetHash()) {
                otherChildren.push_back(itChild);
            }
        }
        if (otherChildren.size() > 1) {
            errString = strprintf("TRUC-violation: version=3 parent %s already has multiple children",
                                  itParent->GetTx().GetHash().ToString());
            return false;
        }
        if (otherChildren.size() == 1) {
            CTxMemPool::txiter itSibling = otherChildren[0];
            if (siblingToEvictOut && itSibling->GetCountWithDescendants() == 1) {
                *siblingToEvictOut = itSibling;
            } else {
                errString = strprintf("TRUC-violation: version=3 tx %s cannot have multiple unconfirmed children",
                                      itParent->GetTx().GetHash().ToString());
                return false;
            }
        }
    }

    return true;
}

bool PackageTRUCChecks(const CTransaction& parent,
                       const CTransaction& child,
                       const CTxMemPool& pool,
                       const CTxMemPool::setEntries& setAllConflicts,
                       std::string& errString)
{
    AssertLockHeld(pool.cs);

    const bool parentTruc = (parent.nVersion == TRUC_VERSION);
    const bool childTruc = (child.nVersion == TRUC_VERSION);
    if (!parentTruc && !childTruc) {
        auto checkNoTrucParent = [&](const CTransaction& tx) -> bool {
            for (const CTxIn& txin : tx.vin) {
                auto it = pool.mapTx.find(txin.prevout.hash);
                if (it != pool.mapTx.end() && !setAllConflicts.count(it) &&
                    it->GetTx().nVersion == TRUC_VERSION) {
                    errString = strprintf("TRUC-violation: non-version=3 tx %s cannot spend from version=3 tx %s",
                                          tx.GetHash().ToString(), it->GetTx().GetHash().ToString());
                    return false;
                }
            }
            return true;
        };
        if (!checkNoTrucParent(parent) || !checkNoTrucParent(child)) {
            return false;
        }
        return true;
    }
    if (parentTruc != childTruc) {
        errString = "TRUC-violation: package mixes version=3 and non-version=3 transactions";
        return false;
    }

    if (GetTransactionWeight(parent) > TRUC_MAX_WEIGHT) {
        errString = "TRUC-violation: version=3 parent exceeds max weight";
        return false;
    }
    if (GetTransactionWeight(child) > TRUC_CHILD_MAX_WEIGHT) {
        errString = "TRUC-violation: version=3 child exceeds max child weight";
        return false;
    }

    // In a 1P1C package, parent must have zero effective in-mempool parents and child must spend
    // no other unconfirmed in-mempool parents besides parent.
    for (const CTxIn& txin : parent.vin) {
        auto it = pool.mapTx.find(txin.prevout.hash);
        if (it != pool.mapTx.end() && !setAllConflicts.count(it)) {
            errString = "TRUC-violation: version=3 package parent cannot have unconfirmed parents";
            return false;
        }
    }
    for (const CTxIn& txin : child.vin) {
        if (txin.prevout.hash == parent.GetHash()) {
            continue;
        }
        auto it = pool.mapTx.find(txin.prevout.hash);
        if (it != pool.mapTx.end() && !setAllConflicts.count(it)) {
            errString = "TRUC-violation: version=3 package child cannot spend additional unconfirmed parents";
            return false;
        }
    }

    return true;
}
