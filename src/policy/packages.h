// Copyright (c) 2021-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_POLICY_PACKAGES_H
#define BITCOIN_POLICY_PACKAGES_H

#include "primitives/transaction.h"

#include <cstdint>
#include <string>
#include <vector>

/** Maximum number of transactions in a package. */
static constexpr uint32_t MAX_PACKAGE_COUNT = 25;
/** Maximum total serialized weight of a package. */
static constexpr uint32_t MAX_PACKAGE_WEIGHT = 404000;

/**
 * Validate structural package invariants: non-empty, count/weight limits, no duplicate txids,
 * no conflicting inputs within the package, and topological parent-before-child ordering.
 */
bool IsWellFormedPackage(const std::vector<CTransaction>& txns, std::string& reason);

/**
 * Return true iff txns has >= 2 transactions, the last transaction spends from every preceding
 * transaction in the package, and none of the preceding transactions spend from one another.
 */
bool IsChildWithParents(const std::vector<CTransaction>& txns);

#endif // BITCOIN_POLICY_PACKAGES_H
