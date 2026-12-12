// Copyright (c) 2016-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_POLICY_RBF_H
#define BITCOIN_POLICY_RBF_H

#include "amount.h"
#include "primitives/transaction.h"
#include "txmempool.h"

#include <cstddef>
#include <cstdint>

/** Maximum nSequence value that signals BIP-125 opt-in Replace-By-Fee. */
static constexpr uint32_t MAX_BIP125_RBF_SEQUENCE = 0xfffffffd;
/** Default setting for -mempoolfullrbf. */
static constexpr bool DEFAULT_MEMPOOL_FULL_RBF = true;
/** Default setting for -walletrbf. */
static constexpr bool DEFAULT_WALLET_RBF = true;
/** Default incremental relay feerate (satoshis per 1000 vB) required by BIP-125 Rules #3/#4. */
static constexpr CAmount DEFAULT_INCREMENTAL_RELAY_FEE = 1000;
/** BIP-125 Rule #5: maximum total transactions (direct conflicts + descendants) evicted by one replacement. */
static constexpr size_t MAX_RBF_REPLACEMENTS = 100;

extern CFeeRate incrementalRelayFee;

enum class RBFTransactionState {
    UNKNOWN,
    REPLACEABLE_BIP125,
    FINAL
};

/** Return true if any input explicitly signals opt-in RBF per BIP-125. */
inline bool SignalsOptInRBF(const CTransaction& tx)
{
    for (const CTxIn& txin : tx.vin) {
        if (txin.nSequence <= MAX_BIP125_RBF_SEQUENCE) {
            return true;
        }
    }
    return false;
}

/** Determine whether tx (or any in-mempool ancestor, or TRUC v3) signals BIP-125 replaceability. */
RBFTransactionState IsRBFOptIn(const CTransaction& tx, const CTxMemPool& pool);

/** Policy helper deciding whether an in-mempool transaction may be replaced under current RBF settings. */
bool IsReplaceableByPolicy(const CTransaction& tx, const CTxMemPool& pool, bool fFullRBF);

#endif // BITCOIN_POLICY_RBF_H
