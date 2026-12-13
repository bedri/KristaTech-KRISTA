// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_ADAM_INTERNAL_H
#define KRISTA_ADAM_INTERNAL_H

#include "adam.h"
#include "arith_uint256.h"
#include "chain.h"
#include "crypto/bls.h"
#include "primitives/block.h"
#include "uint256.h"

namespace AdamInternal {

struct MinerRank {
    CPubKey key;
    uint256 hash;

    bool operator<(const MinerRank& other) const {
        return hash < other.hash;
    }
};

void CacheConnectedBlockMinerRegs(const CBlock& block, int nHeight);
void ImportAdamMinerRegCacheSnapshot(const CAdamBlockRegStateCache& regCache);

} // namespace AdamInternal

#endif // KRISTA_ADAM_INTERNAL_H
