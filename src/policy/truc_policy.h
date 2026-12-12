// Copyright (c) 2024-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_POLICY_TRUC_POLICY_H
#define BITCOIN_POLICY_TRUC_POLICY_H

#include "primitives/transaction.h"
#include "txmempool.h"

#include <cstdint>
#include <string>

/** BIP-431 Topologically Restricted Until Confirmation (TRUC, v3) constants. */
static constexpr int32_t TRUC_VERSION = 3;
static constexpr int64_t TRUC_MAX_WEIGHT = 40000;
static constexpr int64_t TRUC_CHILD_MAX_WEIGHT = 4000;
static constexpr unsigned int TRUC_ANCESTOR_LIMIT = 2;
static constexpr unsigned int TRUC_DESCENDANT_LIMIT = 2;

/**
 * Enforce BIP-431 TRUC topology rules for a single transaction entering the mempool.
 * If siblingToEvictOut is non-null and a v3 child's unconfirmed v3 parent already has
 * exactly one child without descendants, populates *siblingToEvictOut for sibling eviction.
 */
bool SingleTRUCChecks(const CTransaction& tx,
                      const CTxMemPool& pool,
                      const CTxMemPool::setEntries& setAncestors,
                      const CTxMemPool::setEntries& setAllConflicts,
                      std::string& errString,
                      CTxMemPool::txiter* siblingToEvictOut = nullptr);

/**
 * Enforce BIP-431 TRUC topology rules for a 1-parent-1-child (1P1C) package where
 * parent is not yet in the mempool and child spends from parent.
 */
bool PackageTRUCChecks(const CTransaction& parent,
                       const CTransaction& child,
                       const CTxMemPool& pool,
                       const CTxMemPool::setEntries& setAllConflicts,
                       std::string& errString);

#endif // BITCOIN_POLICY_TRUC_POLICY_H
