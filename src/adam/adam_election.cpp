// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "arith_uint256.h"
#include "consensus/adam_state_machine.h"
#include "evo/deterministicmns.h"
#include "hash.h"
#include "main.h"
#include "primitives/block.h"
#include "sync.h"
#include "util.h"

#include <algorithm>
#include <map>
#include <set>

using AdamInternal::MinerRank;

void ElectDualTrackValidators(
    const uint256& hashAdamSeed,
    const std::vector<CPubKey>& pool,
    const std::set<CPubKey>& primaryColKeys,
    const CPubKey& coordinatorKey,
    int minCount,
    std::vector<CPubKey>& vSelectedMinersOut,
    const std::set<CPubKey>& secondaryColKeys,
    std::vector<CPubKey>* pvStandbyMinersOut,
    const std::set<CPubKey>* pFundedPoWKeys,
    const std::set<CPubKey>* pBootstrapKeys,
    bool fOpenEntry,
    int nPrimaryQuota,
    int nSecondaryQuota,
    int nZeroCoinMaxSeats)
{
    std::vector<MinerRank> rankedPool;
    rankedPool.reserve(pool.size());
    for (const auto& key : pool) {
        if (coordinatorKey.IsValid() && key == coordinatorKey) {
            continue;
        }
        CHashWriter ss(SER_GETHASH, 0);
        ss << hashAdamSeed;
        ss << key;
        MinerRank rank;
        rank.key = key;
        rank.hash = ss.GetHash();
        rankedPool.push_back(rank);
    }
    std::sort(rankedPool.begin(), rankedPool.end());

    int electCount = std::min(minCount, (int)rankedPool.size());
    vSelectedMinersOut.clear();
    if (pvStandbyMinersOut) {
        pvStandbyMinersOut->clear();
    }
    if (electCount <= 0) {
        return;
    }

    const int nEffPrimary = (nPrimaryQuota >= 0) ? nPrimaryQuota : ADAM_MODELD_MASTERNODE_TRACK_QUOTA;
    const int nEffSecondary = (nSecondaryQuota >= 0) ? nSecondaryQuota : ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
    const int nEffZeroCoinMax = (nZeroCoinMaxSeats >= 0) ? nZeroCoinMaxSeats : ADAM_MODELD_ZERO_COIN_OPEN_SEATS;

    const bool fTieredV2 = (pFundedPoWKeys != nullptr || pBootstrapKeys != nullptr);
    std::vector<MinerRank> vPrimaryColRanked;
    std::vector<MinerRank> vSecondaryColRanked;
    std::vector<MinerRank> vFundedPoWRanked;
    std::vector<MinerRank> vBootstrapRanked;
    std::vector<MinerRank> vZeroCoinRanked;
    std::vector<MinerRank> vOpenPowRanked;
    vPrimaryColRanked.reserve(rankedPool.size());
    vSecondaryColRanked.reserve(rankedPool.size());
    vOpenPowRanked.reserve(rankedPool.size());
    if (fTieredV2) {
        vFundedPoWRanked.reserve(rankedPool.size());
        vBootstrapRanked.reserve(rankedPool.size());
        vZeroCoinRanked.reserve(rankedPool.size());
        for (const auto& r : rankedPool) {
            if (primaryColKeys.count(r.key) > 0) {
                vPrimaryColRanked.push_back(r);
            } else if (secondaryColKeys.count(r.key) > 0) {
                vSecondaryColRanked.push_back(r);
            } else if (pFundedPoWKeys && pFundedPoWKeys->count(r.key) > 0) {
                vFundedPoWRanked.push_back(r);
            } else if (pBootstrapKeys && pBootstrapKeys->count(r.key) > 0) {
                vBootstrapRanked.push_back(r);
            } else {
                vZeroCoinRanked.push_back(r);
            }
        }
    } else {
        for (const auto& r : rankedPool) {
            if (primaryColKeys.count(r.key) > 0) {
                vPrimaryColRanked.push_back(r);
            } else if (secondaryColKeys.count(r.key) > 0) {
                vSecondaryColRanked.push_back(r);
            } else {
                vOpenPowRanked.push_back(r);
            }
        }
    }

    int nTargetTrack1 = std::min(nEffPrimary + nEffSecondary, electCount);
    int nTargetPrimary = std::min(nEffPrimary, nTargetTrack1);
    int nTargetSecondary = std::max(0, nTargetTrack1 - nTargetPrimary);
    int nTargetTrack2 = std::max(0, electCount - nTargetTrack1);

    // Strict Track Quotas (Model D, 15 seats):
    // 8 Active MN + 2 Coin-Lock + 5 Open PoW (3 Funded + 2 Free 0-KRISTA)
    int nTakePrimary = std::min((int)vPrimaryColRanked.size(), nTargetPrimary);
    int nTakeSecondary = std::min((int)vSecondaryColRanked.size(), nTargetSecondary);

    int nTakeOpenPoW = 0;
    int nTakeZeroCoin = 0;
    if (fTieredV2 && fOpenEntry) {
        vOpenPowRanked.insert(vOpenPowRanked.end(), vFundedPoWRanked.begin(), vFundedPoWRanked.end());
        vOpenPowRanked.insert(vOpenPowRanked.end(), vBootstrapRanked.begin(), vBootstrapRanked.end());
        const int nTargetZeroCoin = std::min((int)vZeroCoinRanked.size(), std::min(nEffZeroCoinMax, nTargetTrack2));
        const int nTargetFundedOpenPoW = std::max(0, nTargetTrack2 - nTargetZeroCoin);
        nTakeZeroCoin = std::min((int)vZeroCoinRanked.size(), nTargetZeroCoin);
        nTakeOpenPoW = std::min((int)vOpenPowRanked.size(), nTargetFundedOpenPoW);
    } else {
        if (fTieredV2) {
            vOpenPowRanked.insert(vOpenPowRanked.end(), vFundedPoWRanked.begin(), vFundedPoWRanked.end());
            vOpenPowRanked.insert(vOpenPowRanked.end(), vBootstrapRanked.begin(), vBootstrapRanked.end());
            vOpenPowRanked.insert(vOpenPowRanked.end(), vZeroCoinRanked.begin(), vZeroCoinRanked.end());
        }
        nTakeOpenPoW = std::min((int)vOpenPowRanked.size(), nTargetTrack2);
    }

    // Dynamic spillover when < electCount seats are filled:
    // 1. Extra Active Masternodes (4,200 KRISTA) fill vacant Coin-Lock / Open PoW seats first.
    // 2. Extra Open PoW validators (PoW-Lock 10 -> Bootstrap -> Zero-Coin) fill vacant seats next.
    // 3. Extra Coin-Lock validators (250 KRISTA) step in ONLY as last-resort liveness fallback if total seats < electCount.
    int nRemainingSeats = electCount - (nTakePrimary + nTakeSecondary + nTakeOpenPoW + nTakeZeroCoin);
    if (nRemainingSeats > 0) {
        int nExtraPrimaryAvail = (int)vPrimaryColRanked.size() - nTakePrimary;
        if (nExtraPrimaryAvail > 0) {
            int nAddPrimary = std::min(nRemainingSeats, nExtraPrimaryAvail);
            nTakePrimary += nAddPrimary;
            nRemainingSeats -= nAddPrimary;
        }
    }
    if (nRemainingSeats > 0) {
        int nExtraPoWAvail = (int)vOpenPowRanked.size() - nTakeOpenPoW;
        if (nExtraPoWAvail > 0) {
            int nAddPoW = std::min(nRemainingSeats, nExtraPoWAvail);
            nTakeOpenPoW += nAddPoW;
            nRemainingSeats -= nAddPoW;
        }
    }
    if (nRemainingSeats > 0 && fTieredV2 && fOpenEntry) {
        int nExtraZeroAvail = (int)vZeroCoinRanked.size() - nTakeZeroCoin;
        if (nExtraZeroAvail > 0) {
            int nAddZero = std::min(nRemainingSeats, nExtraZeroAvail);
            nTakeZeroCoin += nAddZero;
            nRemainingSeats -= nAddZero;
        }
    }
    if (nRemainingSeats > 0) {
        int nExtraSecondaryAvail = (int)vSecondaryColRanked.size() - nTakeSecondary;
        if (nExtraSecondaryAvail > 0) {
            int nAddSecondary = std::min(nRemainingSeats, nExtraSecondaryAvail);
            nTakeSecondary += nAddSecondary;
            nRemainingSeats -= nAddSecondary;
        }
    }

    std::vector<MinerRank> vElectedRanks;
    vElectedRanks.reserve(nTakePrimary + nTakeSecondary + nTakeOpenPoW + nTakeZeroCoin);
    for (int i = 0; i < nTakePrimary; ++i) {
        vElectedRanks.push_back(vPrimaryColRanked[i]);
    }
    for (int i = 0; i < nTakeSecondary; ++i) {
        vElectedRanks.push_back(vSecondaryColRanked[i]);
    }
    for (int i = 0; i < nTakeOpenPoW; ++i) {
        vElectedRanks.push_back(vOpenPowRanked[i]);
    }
    for (int i = 0; i < nTakeZeroCoin; ++i) {
        vElectedRanks.push_back(vZeroCoinRanked[i]);
    }
    std::sort(vElectedRanks.begin(), vElectedRanks.end());

    vSelectedMinersOut.reserve(vElectedRanks.size());
    for (const auto& r : vElectedRanks) {
        vSelectedMinersOut.push_back(r.key);
    }

    if (pvStandbyMinersOut) {
        pvStandbyMinersOut->reserve(rankedPool.size() - vSelectedMinersOut.size());
        for (size_t i = (size_t)nTakePrimary; i < vPrimaryColRanked.size(); ++i) {
            pvStandbyMinersOut->push_back(vPrimaryColRanked[i].key);
        }
        for (size_t i = (size_t)nTakeOpenPoW; i < vOpenPowRanked.size(); ++i) {
            pvStandbyMinersOut->push_back(vOpenPowRanked[i].key);
        }
        if (fTieredV2 && fOpenEntry) {
            for (size_t i = (size_t)nTakeZeroCoin; i < vZeroCoinRanked.size(); ++i) {
                pvStandbyMinersOut->push_back(vZeroCoinRanked[i].key);
            }
        }
        for (size_t i = (size_t)nTakeSecondary; i < vSecondaryColRanked.size(); ++i) {
            pvStandbyMinersOut->push_back(vSecondaryColRanked[i].key);
        }
    }
}

bool SelectAdamNodes(
    const uint256& hashAdamSeed,
    const Consensus::Params& params,
    std::vector<CPubKey>& vSelectedMinersOut,
    CPubKey& coordinatorOut,
    int nBlockHeight,
    const CCoinsViewCache* pView,
    std::vector<CPubKey>* pvStandbyMinersOut)
{
    int nHeight = (nBlockHeight > 0) ? (nBlockHeight - 1) : -1;
    if (nHeight < 0) {
        uint256 blockHash;
        bool fHaveHash = false;
        {
            LOCK(cs_adam_seeds);
            auto it = mapSeedToBlockHash.find(hashAdamSeed);
            if (it != mapSeedToBlockHash.end()) {
                blockHash = it->second;
                fHaveHash = true;
            }
        }
        if (fHaveHash) {
            LOCK(cs_main);
            if (mapBlockIndex.count(blockHash)) {
                nHeight = mapBlockIndex[blockHash]->nHeight;
            }
        }
    }
    std::set<CPubKey> collateralizedKeys;
    std::set<CPubKey> coinLockKeys;
    std::set<CPubKey> fundedPoWKeys;
    std::set<CPubKey> bootstrapKeys;
    std::set<CPubKey> vrfMaturedKeys;
    std::vector<CPubKey> pool = GetAdamMinerPool(nHeight, pView, &collateralizedKeys, &coinLockKeys, nullptr, nullptr, &fundedPoWKeys, &bootstrapKeys, &vrfMaturedKeys);
    CBlockIndex* pindexTip = nullptr;
    {
        LOCK(cs_main);
        pindexTip = chainActive.Tip();
    }
    int effectiveBlockHeight = (nBlockHeight > 0) ? nBlockHeight : ((nHeight >= 0) ? (nHeight + 1) : (pindexTip ? pindexTip->nHeight + 1 : 0));
    const int effH = std::max(0, effectiveBlockHeight);
    int minCount = params.GetAdamMinersCount(effH);
    const bool fModelD = params.NetworkUpgradeActive(effH, Consensus::UPGRADE_MODELD);
    int nQuotaMn = 8, nQuotaCoinLock = 2, nQuotaOpenPoW = 5, nQuotaZeroCoin = 3;
    params.GetAdamTrackQuotas(effH, nQuotaMn, nQuotaCoinLock, nQuotaOpenPoW, nQuotaZeroCoin);
    const bool fDualTrack = IsAdamDualTrackActive(effectiveBlockHeight);
    const bool fOpenEntry = params.IsAdamOpenEntryActive(effectiveBlockHeight);
    int threshold = params.GetAdamThreshold(nHeight >= 0 ? nHeight : (pindexTip ? pindexTip->nHeight : 0));
    if (pool.size() < (size_t)threshold) {
        return false;
    }

    static RecursiveMutex cs_select_cache;
    static uint256 cachedSeed;
    static int cachedMinCount = -1;
    static int cachedThreshold = -1;
    static bool cachedDualTrack = false;
    static bool cachedOpenEntry = false;
    static bool cachedModelD = false;
    static std::vector<CPubKey> cachedPool;
    static std::set<CPubKey> cachedCollateralized;
    static std::set<CPubKey> cachedCoinLocks;
    static std::set<CPubKey> cachedFundedPoW;
    static std::set<CPubKey> cachedBootstrap;
    static std::set<CPubKey> cachedVrfMatured;
    static std::vector<CPubKey> cachedSelectedMiners;
    static std::vector<CPubKey> cachedStandbyMiners;
    static CPubKey cachedCoordinator;
    {
        LOCK(cs_select_cache);
        if (!cachedSeed.IsNull() &&
            cachedSeed == hashAdamSeed &&
            cachedMinCount == minCount &&
            cachedThreshold == threshold &&
            cachedDualTrack == fDualTrack &&
            cachedOpenEntry == fOpenEntry &&
            cachedModelD == fModelD &&
            cachedPool == pool &&
            cachedCollateralized == collateralizedKeys &&
            cachedCoinLocks == coinLockKeys &&
            cachedFundedPoW == fundedPoWKeys &&
            cachedBootstrap == bootstrapKeys &&
            cachedVrfMatured == vrfMaturedKeys) {
            vSelectedMinersOut = cachedSelectedMiners;
            coordinatorOut = cachedCoordinator;
            if (pvStandbyMinersOut) {
                *pvStandbyMinersOut = cachedStandbyMiners;
            }
            return true;
        }
    }
    
    // Rank all keys in the combined pool by hashing seed + key
    std::vector<MinerRank> rankedPool;
    rankedPool.reserve(pool.size());
    for (const auto& key : pool) {
        CHashWriter ss(SER_GETHASH, 0);
        ss << hashAdamSeed;
        ss << key;
        MinerRank rank;
        rank.key = key;
        rank.hash = ss.GetHash();
        rankedPool.push_back(rank);
    }
    std::sort(rankedPool.begin(), rankedPool.end());

    std::vector<CPubKey> vStandbyMiners;

    const std::set<CPubKey>& activeMnSet = collateralizedKeys;
    const bool hasTieredValidators = fDualTrack &&
        (!activeMnSet.empty() || !coinLockKeys.empty() || !fundedPoWKeys.empty() || !bootstrapKeys.empty());

    if (hasTieredValidators) {
        coordinatorOut = CPubKey();
        // Proportional locked-capital Coordinator weights (4200 : 250 : 10)
        // Model D: >= 55% Active MN floor (11 * sumNonMN > 9 * sumMN, ADAM_FAIR_COORD_V5)
        uint64_t countMN = 0;
        uint64_t countCL = 0;
        uint64_t countPL = 0;
        for (const auto& r : rankedPool) {
            if (activeMnSet.count(r.key)) {
                ++countMN;
            } else if (coinLockKeys.count(r.key)) {
                ++countCL;
            } else if (fundedPoWKeys.count(r.key)) {
                ++countPL;
            }
        }
        const uint64_t sumMN = countMN * 4200ULL;
        const uint64_t sumNonMN = (countCL * 250ULL) + (countPL * 10ULL);
        const bool fApplyFloor = (sumMN > 0 && sumNonMN > 0 && (arith_uint256(11) * arith_uint256(sumNonMN)) > (arith_uint256(9) * arith_uint256(sumMN)));
        const arith_uint256 mnWeight = fApplyFloor
            ? (arith_uint256(4200ULL) * arith_uint256(11) * arith_uint256(sumNonMN))
            : arith_uint256(4200ULL);
        const arith_uint256 clWeight = fApplyFloor
            ? (arith_uint256(250ULL) * arith_uint256(9) * arith_uint256(sumMN))
            : arith_uint256(250ULL);
        const arith_uint256 plWeight = fApplyFloor
            ? (arith_uint256(10ULL) * arith_uint256(9) * arith_uint256(sumMN))
            : arith_uint256(10ULL);

        std::vector<std::pair<CPubKey, arith_uint256>> weightedCandidates;
        std::vector<std::pair<CPubKey, arith_uint256>> maturedCandidates;
        weightedCandidates.reserve(rankedPool.size());
        arith_uint256 totalFundedWeight(0);
        arith_uint256 totalMaturedWeight(0);
        for (const auto& r : rankedPool) {
            const CPubKey& key = r.key;
            arith_uint256 w(0);
            if (activeMnSet.count(key)) {
                w = mnWeight;
            } else if (coinLockKeys.count(key)) {
                w = clWeight;
            } else if (fundedPoWKeys.count(key)) {
                w = plWeight;
            }
            if (w > arith_uint256(0)) {
                weightedCandidates.push_back(std::make_pair(key, w));
                totalFundedWeight += w;
                if (vrfMaturedKeys.count(key)) {
                    maturedCandidates.push_back(std::make_pair(key, w));
                    totalMaturedWeight += w;
                }
            }
        }
        const bool fUseMatured = totalMaturedWeight > arith_uint256(0);
        const auto& drawCandidates = fUseMatured ? maturedCandidates : weightedCandidates;
        const arith_uint256 drawTotalWeight = fUseMatured ? totalMaturedWeight : totalFundedWeight;
        if (drawTotalWeight > arith_uint256(0)) {
            CHashWriter ssCoord(SER_GETHASH, 0);
            ssCoord << hashAdamSeed;
            ssCoord << std::string("ADAM_FAIR_COORD_V5");
            const arith_uint256 hCoord = UintToArith256(ssCoord.GetHash());
            const arith_uint256 targetTicket = hCoord - (hCoord / drawTotalWeight) * drawTotalWeight;
            arith_uint256 cumWeight(0);
            for (const auto& wc : drawCandidates) {
                cumWeight += wc.second;
                if (targetTicket < cumWeight) {
                    coordinatorOut = wc.first;
                    break;
                }
            }
        }
        if (!coordinatorOut.IsValid()) {
            for (const auto& r : rankedPool) {
                if (bootstrapKeys.count(r.key)) {
                    coordinatorOut = r.key;
                    break;
                }
            }
        }
        if (!coordinatorOut.IsValid()) {
            coordinatorOut = rankedPool[0].key;
        }
        const CPubKey excludedCoord = (pool.size() > (size_t)minCount) ? coordinatorOut : CPubKey();
        ElectDualTrackValidators(hashAdamSeed, pool, activeMnSet, excludedCoord, minCount, vSelectedMinersOut, coinLockKeys, &vStandbyMiners,
                                 &fundedPoWKeys, &bootstrapKeys, fOpenEntry, nQuotaMn, nQuotaCoinLock, nQuotaZeroCoin);
    } else if ((int)activeMnSet.size() > threshold) {
        // Pre-DualTrack fallback when Active Masternodes count > Threshold.
        std::vector<MinerRank> rankedMns;
        rankedMns.reserve(activeMnSet.size());
        for (const auto& key : activeMnSet) {
            CHashWriter ss(SER_GETHASH, 0);
            ss << hashAdamSeed;
            ss << key;
            MinerRank rank;
            rank.key = key;
            rank.hash = ss.GetHash();
            rankedMns.push_back(rank);
        }
        std::sort(rankedMns.begin(), rankedMns.end());
        coordinatorOut = rankedMns[0].key;

        if (fDualTrack) {
            ElectDualTrackValidators(hashAdamSeed, pool, collateralizedKeys, coordinatorOut, minCount, vSelectedMinersOut, coinLockKeys, &vStandbyMiners,
                                     &fundedPoWKeys, &bootstrapKeys,
                                     fOpenEntry, nQuotaMn, nQuotaCoinLock, nQuotaZeroCoin);
        } else {
            std::vector<MinerRank> remainingPool;
            remainingPool.reserve(rankedPool.size());
            for (const auto& r : rankedPool) {
                if (r.key != coordinatorOut) {
                    remainingPool.push_back(r);
                }
            }
            vSelectedMinersOut.clear();
            int electCount = std::min(minCount, (int)remainingPool.size());
            for (int i = 0; i < electCount; ++i) {
                vSelectedMinersOut.push_back(remainingPool[i].key);
            }
            for (size_t i = (size_t)electCount; i < remainingPool.size(); ++i) {
                vStandbyMiners.push_back(remainingPool[i].key);
            }
        }
    } else {
        // Untiered / Regtest synthetic fallback when no tiered validators exist
        if (fDualTrack) {
            ElectDualTrackValidators(hashAdamSeed, pool, collateralizedKeys, CPubKey(), minCount, vSelectedMinersOut, coinLockKeys, &vStandbyMiners,
                                     &fundedPoWKeys, &bootstrapKeys,
                                     fOpenEntry, nQuotaMn, nQuotaCoinLock, nQuotaZeroCoin);
            std::set<CPubKey> electedSet(vSelectedMinersOut.begin(), vSelectedMinersOut.end());
            coordinatorOut = rankedPool[0].key;
            for (const auto& r : rankedPool) {
                if (!electedSet.count(r.key)) {
                    coordinatorOut = r.key;
                    break;
                }
            }
            vStandbyMiners.erase(std::remove(vStandbyMiners.begin(), vStandbyMiners.end(), coordinatorOut), vStandbyMiners.end());
        } else {
            vSelectedMinersOut.clear();
            int electCount = std::min(minCount, (int)rankedPool.size());
            for (int i = 0; i < electCount; ++i) {
                vSelectedMinersOut.push_back(rankedPool[i].key);
            }
            if ((int)rankedPool.size() > electCount) {
                coordinatorOut = rankedPool[electCount].key;
                for (size_t i = (size_t)electCount + 1; i < rankedPool.size(); ++i) {
                    vStandbyMiners.push_back(rankedPool[i].key);
                }
            } else {
                coordinatorOut = rankedPool[0].key;
            }
        }
    }

    if (pvStandbyMinersOut) {
        *pvStandbyMinersOut = vStandbyMiners;
    }

    {
        LOCK(cs_select_cache);
        cachedSeed = hashAdamSeed;
        cachedMinCount = minCount;
        cachedThreshold = threshold;
        cachedDualTrack = fDualTrack;
        cachedOpenEntry = fOpenEntry;
        cachedModelD = fModelD;
        cachedPool = std::move(pool);
        cachedCollateralized = std::move(collateralizedKeys);
        cachedCoinLocks = std::move(coinLockKeys);
        cachedFundedPoW = std::move(fundedPoWKeys);
        cachedBootstrap = std::move(bootstrapKeys);
        cachedVrfMatured = std::move(vrfMaturedKeys);
        cachedSelectedMiners = vSelectedMinersOut;
        cachedStandbyMiners = std::move(vStandbyMiners);
        cachedCoordinator = coordinatorOut;
    }
    
    return true;
}

void ResolveAdamCommitteeForTime(
    const uint256& hashPrevBlock,
    const uint256& hashAdamSeed,
    int nHeight,
    int64_t nBlockTimeDiff,
    unsigned int nBits,
    int nVersion,
    const std::vector<CPubKey>& vExpectedMiners,
    const std::vector<CPubKey>& vStandbyMiners,
    const std::map<CPubKey, std::vector<unsigned char>>& mapSolutions,
    std::vector<CPubKey>& vEffectiveMinersOut,
    std::vector<std::vector<unsigned char>>& vEffectiveSolutionsOut,
    int& nValidSolutionsOut,
    const std::set<CPubKey>* pPrimaryColKeys,
    const std::set<CPubKey>* pSecondaryColKeys,
    const CCoinsViewCache* pView)
{
    vEffectiveMinersOut = vExpectedMiners;
    vEffectiveSolutionsOut.assign(vExpectedMiners.size(), std::vector<unsigned char>());
    nValidSolutionsOut = 0;

    for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
        const auto& minerKey = vExpectedMiners[i];
        auto solIt = mapSolutions.find(minerKey);
        if (solIt != mapSolutions.end() && !solIt->second.empty() &&
            VerifyAdamSolution(hashPrevBlock, hashAdamSeed, minerKey, solIt->second, nBits, nVersion, nHeight, (int)i, pView)) {
            vEffectiveSolutionsOut[i] = solIt->second;
            nValidSolutionsOut++;
        }
    }

    if (nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS && !vStandbyMiners.empty()) {
        std::set<CPubKey> localMnKeys;
        std::set<CPubKey> localCoinLockKeys;
        const bool fDualTrack = IsAdamDualTrackActive(nHeight);
        if (fDualTrack && (!pPrimaryColKeys || !pSecondaryColKeys)) {
            int nPoolHeight = (nHeight > 0) ? (nHeight - 1) : -1;
            GetAdamMinerPool(nPoolHeight, pView, &localMnKeys, &localCoinLockKeys);
            if (!pPrimaryColKeys) pPrimaryColKeys = &localMnKeys;
            if (!pSecondaryColKeys) pSecondaryColKeys = &localCoinLockKeys;
        }

        auto getValidatorTrack = [&](const CPubKey& k) -> int {
            if (!fDualTrack) return 0;
            if (pPrimaryColKeys && pPrimaryColKeys->count(k) > 0) return 0;
            if (pSecondaryColKeys && pSecondaryColKeys->count(k) > 0) return 1;
            return 2;
        };

        std::vector<std::pair<CPubKey, int>> vTrackStandby[3];
        for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
            int t = getValidatorTrack(vStandbyMiners[s]);
            vTrackStandby[t].push_back({vStandbyMiners[s], (int)s});
        }

        int nSlot = 1 + (int)((nBlockTimeDiff - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
        int prevStandbyIdxInTrack[3] = {-1, -1, -1};
        int nReplacedInTrack[3] = {0, 0, 0};

        for (size_t i = 0; i < vEffectiveMinersOut.size(); ++i) {
            if (!vEffectiveSolutionsOut[i].empty()) {
                continue;
            }
            int t = getValidatorTrack(vExpectedMiners[i]);
            size_t maxTrackIdx = std::min(vTrackStandby[t].size(), (size_t)(nReplacedInTrack[t] + nSlot));
            for (size_t k = (size_t)(prevStandbyIdxInTrack[t] + 1); k < maxTrackIdx; ++k) {
                const CPubKey& standbyKey = vTrackStandby[t][k].first;
                int standbyPoolIdx = (int)vExpectedMiners.size() + vTrackStandby[t][k].second;
                auto solIt = mapSolutions.find(standbyKey);
                if (solIt != mapSolutions.end() && !solIt->second.empty() &&
                    (VerifyAdamSolution(hashPrevBlock, hashAdamSeed, standbyKey, solIt->second, nBits, nVersion, nHeight, (int)i, pView) ||
                     VerifyAdamSolution(hashPrevBlock, hashAdamSeed, standbyKey, solIt->second, nBits, nVersion, nHeight, standbyPoolIdx, pView))) {
                    vEffectiveMinersOut[i] = standbyKey;
                    vEffectiveSolutionsOut[i] = solIt->second;
                    nValidSolutionsOut++;
                    prevStandbyIdxInTrack[t] = (int)k;
                    nReplacedInTrack[t]++;
                    break;
                }
            }
        }
    }
}

bool ValidateAdamCommitteeForTime(
    const uint256& hashPrevBlock,
    const uint256& hashAdamSeed,
    int nHeight,
    int64_t nBlockTimeDiff,
    unsigned int nBits,
    int nVersion,
    const std::vector<CPubKey>& vBlockMiners,
    const std::vector<std::vector<unsigned char>>& vBlockSolutions,
    const std::vector<CPubKey>& vExpectedMiners,
    const std::vector<CPubKey>& vStandbyMiners,
    const std::set<CPubKey>* pPrimaryColKeys,
    const std::set<CPubKey>* pSecondaryColKeys,
    const CCoinsViewCache* pView)
{
    if (vBlockMiners.size() != vExpectedMiners.size() || vBlockSolutions.size() != vBlockMiners.size()) {
        return false;
    }
    if (vBlockMiners == vExpectedMiners) {
        return true;
    }
    if (nBlockTimeDiff < ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS || vStandbyMiners.empty()) {
        return false;
    }

    std::set<CPubKey> localMnKeys;
    std::set<CPubKey> localCoinLockKeys;
    const bool fDualTrack = IsAdamDualTrackActive(nHeight);
    if (fDualTrack && (!pPrimaryColKeys || !pSecondaryColKeys)) {
        int nPoolHeight = (nHeight > 0) ? (nHeight - 1) : -1;
        GetAdamMinerPool(nPoolHeight, pView, &localMnKeys, &localCoinLockKeys);
        if (!pPrimaryColKeys) pPrimaryColKeys = &localMnKeys;
        if (!pSecondaryColKeys) pSecondaryColKeys = &localCoinLockKeys;
    }

    auto getValidatorTrack = [&](const CPubKey& k) -> int {
        if (!fDualTrack) return 0;
        if (pPrimaryColKeys && pPrimaryColKeys->count(k) > 0) return 0;
        if (pSecondaryColKeys && pSecondaryColKeys->count(k) > 0) return 1;
        return 2;
    };

    std::vector<std::pair<CPubKey, int>> vTrackStandby[3];
    for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
        int t = getValidatorTrack(vStandbyMiners[s]);
        vTrackStandby[t].push_back({vStandbyMiners[s], (int)s});
    }

    int nSlot = 1 + (int)((nBlockTimeDiff - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
    int prevStandbyIdxInTrack[3] = {-1, -1, -1};
    int nReplacedInTrack[3] = {0, 0, 0};

    std::set<CPubKey> seenKeys;
    for (size_t i = 0; i < vBlockMiners.size(); ++i) {
        const CPubKey& key = vBlockMiners[i];
        if (!key.IsValid() || !seenKeys.insert(key).second) {
            return false;
        }
        if (key == vExpectedMiners[i]) {
            continue;
        }
        int expectedTrack = getValidatorTrack(vExpectedMiners[i]);
        int actualTrack = getValidatorTrack(key);
        if (actualTrack != expectedTrack) {
            return false;
        }

        int trackStandbyIdx = -1;
        int globalStandbyIdx = -1;
        for (size_t k = 0; k < vTrackStandby[expectedTrack].size(); ++k) {
            if (vTrackStandby[expectedTrack][k].first == key) {
                trackStandbyIdx = (int)k;
                globalStandbyIdx = vTrackStandby[expectedTrack][k].second;
                break;
            }
        }
        if (trackStandbyIdx < 0 ||
            trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack] ||
            trackStandbyIdx >= nReplacedInTrack[expectedTrack] + nSlot ||
            vBlockSolutions[i].empty()) {
            return false;
        }
        int standbyPoolIdx = (int)vExpectedMiners.size() + globalStandbyIdx;
        if (!VerifyAdamSolution(hashPrevBlock, hashAdamSeed, key, vBlockSolutions[i], nBits, nVersion, nHeight, (int)i, pView) &&
            !VerifyAdamSolution(hashPrevBlock, hashAdamSeed, key, vBlockSolutions[i], nBits, nVersion, nHeight, standbyPoolIdx, pView)) {
            return false;
        }
        prevStandbyIdxInTrack[expectedTrack] = trackStandbyIdx;
        nReplacedInTrack[expectedTrack]++;
    }
    return true;
}

uint256 ComputePoBLSTicket(const CBLSPubKey& blsPubKey, const CBLSSignature& blsSig, int nBlockHeight) {
    CHashWriter ss(SER_GETHASH, 0);
    ss.write((const char*)blsPubKey.begin(), 48);
    ss.write((const char*)blsSig.begin(), 96);
    ss << nBlockHeight;
    return ss.GetHash();
}

bool ExtractPoBLSTicketFromSolution(const std::vector<unsigned char>& vchSolution, int nBlockHeight, uint256& ticketHashOut, const CPubKey* pMinerKey, const CBlockIndex* pindexRef) {
    if (vchSolution.empty()) return false;
    try {
        CDataStream ss(vchSolution, SER_NETWORK, PROTOCOL_VERSION);
        uint32_t nNonce = 0;
        std::vector<unsigned char> vchSig;
        ss >> nNonce >> vchSig;
        if (vchSig.empty()) return false;

        CDataStream ssSig(vchSig, SER_NETWORK, PROTOCOL_VERSION);
        CBLSSignedData signedData;
        ssSig >> signedData;
        if (signedData.blsPubKey.IsValid() && signedData.blsSig.IsValid()) {
            if (pMinerKey != nullptr) {
                if (!pMinerKey->IsValid()) return false;
                CBLSPubKey dip3OpPk;
                if (ResolveDip3OperatorBlsPubKey(*pMinerKey, nBlockHeight, dip3OpPk, pindexRef)) {
                    if (signedData.blsPubKey != dip3OpPk) {
                        return false;
                    }
                } else {
                    const uint256 hashPubKey = Hash(signedData.blsPubKey.begin(), signedData.blsPubKey.end());
                    if (!pMinerKey->VerifyStrictDER(hashPubKey, signedData.ecdsaSig)) {
                        return false;
                    }
                    CBLSPubKey pinnedBlsPubKey;
                    if (GetPinnedBLSPubKey(*pMinerKey, pinnedBlsPubKey, MakeActiveChainPinPredicate(pindexRef)) && signedData.blsPubKey != pinnedBlsPubKey) {
                        return false;
                    }
                }
            }
            ticketHashOut = ComputePoBLSTicket(signedData.blsPubKey, signedData.blsSig, nBlockHeight);
            return true;
        }
    } catch (...) {}
    return false;
}

uint256 ComputePoBLSTarget(const uint256& hashAdamSeed, int nBlockHeight) {
    CHashWriter ss(SER_GETHASH, 0);
    ss << hashAdamSeed;
    ss << nBlockHeight;
    return ss.GetHash();
}

uint256 ComputePoBLSXORDistance(const uint256& ticketHash, const uint256& targetHash) {
    arith_uint256 d = UintToArith256(ticketHash);
    d ^= UintToArith256(targetHash);
    return ArithToUint256(d);
}

std::vector<CPubKey> RankValidatorsByPoBLSDistance(
    const uint256& hashAdamSeed,
    int nBlockHeight,
    const std::vector<CPubKey>& vMiners,
    const std::map<CPubKey, std::vector<unsigned char>>& mapSolutions,
    const CBlockIndex* pindexPrev)
{
    const int effHeight = (nBlockHeight >= 0) ? nBlockHeight : (pindexPrev ? (pindexPrev->nHeight + 1) : 0);
    std::set<CPubKey> maturedKeys;
    const int nPoolH = pindexPrev ? pindexPrev->nHeight : (effHeight > 0 ? (effHeight - 1) : -1);
    if (nPoolH >= 0) {
        GetAdamMinerPool(nPoolH, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &maturedKeys);
    }
    uint256 targetHash = ComputePoBLSTarget(hashAdamSeed, nBlockHeight);
    struct ValidatorDistance {
        CPubKey key;
        uint256 distance;
        bool isMatured;
        bool operator<(const ValidatorDistance& other) const {
            if (isMatured != other.isMatured) {
                return isMatured > other.isMatured;
            }
            if (distance != other.distance) {
                return distance < other.distance;
            }
            return key < other.key;
        }
    };

    std::vector<ValidatorDistance> ranked;
    ranked.reserve(vMiners.size());
    for (const auto& minerKey : vMiners) {
        CHashWriter ss(SER_GETHASH, 0);
        ss << hashAdamSeed;
        ss << minerKey;
        ss << nBlockHeight;
        const uint256 ticketHash = ss.GetHash();
        ValidatorDistance vd;
        vd.key = minerKey;
        vd.distance = ComputePoBLSXORDistance(ticketHash, targetHash);
        vd.isMatured = (maturedKeys.count(minerKey) > 0);
        ranked.push_back(vd);
    }

    std::sort(ranked.begin(), ranked.end());
    std::vector<CPubKey> result;
    result.reserve(ranked.size());
    for (const auto& vd : ranked) {
        result.push_back(vd.key);
    }
    return result;
}

bool GetAdamFallbackCoordinatorForSlot(
    const uint256& hashAdamSeed,
    int nBlockHeight,
    int64_t nTimeElapsed,
    const std::vector<CPubKey>& vMiners,
    const std::map<CPubKey, std::vector<unsigned char>>& mapSolutions,
    CPubKey& activeFallbackOut,
    CPubKey& prevFallbackOut,
    int& rotationIndexOut,
    const CBlockIndex* pindexPrev)
{
    if (nTimeElapsed < ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS || vMiners.empty()) {
        return false;
    }
    std::vector<CPubKey> vRankedValidators = RankValidatorsByPoBLSDistance(hashAdamSeed, nBlockHeight, vMiners, mapSolutions, pindexPrev);
    if (vRankedValidators.empty()) {
        return false;
    }
    int64_t nFallbackElapsed = nTimeElapsed - ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS;
    int64_t nRawSlot = nFallbackElapsed / Consensus::AdamStateMachine::FALLBACK_COORDINATOR_SLOT_SECS;
    int64_t nSlotOffset = nFallbackElapsed % Consensus::AdamStateMachine::FALLBACK_COORDINATOR_SLOT_SECS;
    rotationIndexOut = nRawSlot % vRankedValidators.size();
    activeFallbackOut = vRankedValidators[rotationIndexOut];
    if (nRawSlot > 0 && nSlotOffset < 5) {
        int prevRotationIndex = (rotationIndexOut + (int)vRankedValidators.size() - 1) % vRankedValidators.size();
        prevFallbackOut = vRankedValidators[prevRotationIndex];
    } else {
        prevFallbackOut = activeFallbackOut;
    }
    return true;
}
