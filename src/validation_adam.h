// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_VALIDATION_ADAM_H
#define KRISTA_VALIDATION_ADAM_H

#include <functional>

class CBLSPubKey;
class CBlock;
class CBlockHeader;
class CBlockIndex;
class CCoinsViewCache;
class CPubKey;
class CValidationState;
class uint256;

bool CheckAdamBlockLlmqRules(
    const CBlock& block,
    CValidationState& state,
    bool fCheckSig,
    const CCoinsViewCache* pView,
    const CBlockIndex* pindexPrev,
    int nHeight,
    bool fBlockOfflineSync,
    bool fHasDip3List,
    const uint256& hashBlock,
    const std::function<bool(const CPubKey&, const CBLSPubKey&)>& checkIntraBlockBlsConsistency);

bool CheckAdamBlockConsensus(
    const CBlock& block,
    CValidationState& state,
    bool fCheckSig,
    const CCoinsViewCache* pView,
    int nHeight,
    bool fBlockOfflineSync,
    bool fHasDip3List,
    const uint256& hashBlock,
    const std::function<bool(const CPubKey&, const CBLSPubKey&)>& checkIntraBlockBlsConsistency);

bool ContextualCheckAdamBlockHeader(
    const CBlockHeader& block,
    CValidationState& state,
    CBlockIndex* const pindexPrev,
    bool fCheckQuorumSig);

#endif // KRISTA_VALIDATION_ADAM_H
