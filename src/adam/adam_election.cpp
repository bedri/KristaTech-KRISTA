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
#include <list>
#include <map>
#include <set>
#include <tuple>
#include <utility>

using AdamInternal::MinerRank;

void ElectDualTrackValidators(
    const uint256& hashAdamSeed,
    const std::vector<CPubKey>& pool,
    const std::set<CPubKey>& coinLockKeys,
    const CPubKey& excludeKey,
    int minCount,
    std::vector<CPubKey>& vSelectedMinersOut,
    std::vector<CPubKey>* pvStandbyMinersOut,
    int nCoinLockQuota,
    int nFreeQuota)
{
    std::vector<MinerRank> rankedPool;
    rankedPool.reserve(pool.size());
    for (const auto& key : pool) {
        if (excludeKey.IsValid() && key == excludeKey) {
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

    const int electCount = std::min(minCount, (int)rankedPool.size());
    vSelectedMinersOut.clear();
    if (pvStandbyMinersOut) {
        pvStandbyMinersOut->clear();
    }
    if (electCount <= 0) {
        return;
    }

    const int nEffCoinLock = (nCoinLockQuota >= 0) ? nCoinLockQuota : ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
    const int nEffFree = (nFreeQuota >= 0) ? nFreeQuota : ADAM_MODELD_FREE_TRACK_QUOTA;

    std::vector<MinerRank> vCoinLockRanked;
    std::vector<MinerRank> vFreeRanked;
    vCoinLockRanked.reserve(rankedPool.size());
    vFreeRanked.reserve(rankedPool.size());
    for (const auto& r : rankedPool) {
        if (coinLockKeys.count(r.key) > 0) {
            vCoinLockRanked.push_back(r);
        } else {
            vFreeRanked.push_back(r);
        }
    }

    // KTIP-0016 10-seat miner committee: 6 Coin-Lock (250 KRISTA) + 4 Free Entry (0 KRISTA / Bootstrap) with bidirectional spillover.
    int nTakeCoinLock = std::min((int)vCoinLockRanked.size(), std::min(nEffCoinLock, electCount));
    int nTakeFree = std::min((int)vFreeRanked.size(), std::min(nEffFree, std::max(0, electCount - nTakeCoinLock)));

    int nRemainingSeats = electCount - (nTakeCoinLock + nTakeFree);
    if (nRemainingSeats > 0) {
        const int nExtraCoinLockAvail = (int)vCoinLockRanked.size() - nTakeCoinLock;
        if (nExtraCoinLockAvail > 0) {
            const int nAddCoinLock = std::min(nRemainingSeats, nExtraCoinLockAvail);
            nTakeCoinLock += nAddCoinLock;
            nRemainingSeats -= nAddCoinLock;
        }
    }
    if (nRemainingSeats > 0) {
        const int nExtraFreeAvail = (int)vFreeRanked.size() - nTakeFree;
        if (nExtraFreeAvail > 0) {
            const int nAddFree = std::min(nRemainingSeats, nExtraFreeAvail);
            nTakeFree += nAddFree;
            nRemainingSeats -= nAddFree;
        }
    }

    std::vector<MinerRank> vElectedRanks;
    vElectedRanks.reserve(nTakeCoinLock + nTakeFree);
    for (int i = 0; i < nTakeCoinLock; ++i) {
        vElectedRanks.push_back(vCoinLockRanked[i]);
    }
    for (int i = 0; i < nTakeFree; ++i) {
        vElectedRanks.push_back(vFreeRanked[i]);
    }
    std::sort(vElectedRanks.begin(), vElectedRanks.end());

    vSelectedMinersOut.reserve(vElectedRanks.size());
    for (const auto& r : vElectedRanks) {
        vSelectedMinersOut.push_back(r.key);
    }

    if (pvStandbyMinersOut) {
        pvStandbyMinersOut->reserve(rankedPool.size() - vSelectedMinersOut.size());
        for (size_t i = (size_t)nTakeCoinLock; i < vCoinLockRanked.size(); ++i) {
            pvStandbyMinersOut->push_back(vCoinLockRanked[i].key);
        }
        for (size_t i = (size_t)nTakeFree; i < vFreeRanked.size(); ++i) {
            pvStandbyMinersOut->push_back(vFreeRanked[i].key);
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
    std::vector<CPubKey>* pvStandbyMinersOut,
    const CBlockIndex* pindexRef)
{
    int nHeight = (nBlockHeight > 0) ? (nBlockHeight - 1) : (pindexRef ? pindexRef->nHeight : -1);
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
    const CAdamMinerPoolSnapshotCPtr snap = GetAdamMinerPoolSnapshot(nHeight, pView, pindexRef);
    const std::vector<CPubKey>& pool = snap->vPool;
    const std::set<CPubKey>& masternodeKeys = snap->setMasternodeKeys;
    const std::set<CPubKey>& coinLockKeys = snap->setCoinLockKeys;
    const std::set<CPubKey>& bootstrapKeys = snap->setBootstrapKeys;
    const std::set<CPubKey>& vrfMaturedKeys = snap->setMaturedKeys;
    CBlockIndex* pindexTip = nullptr;
    {
        LOCK(cs_main);
        pindexTip = chainActive.Tip();
    }
    const int effectiveBlockHeight = (nBlockHeight > 0) ? nBlockHeight : ((nHeight >= 0) ? (nHeight + 1) : (pindexTip ? pindexTip->nHeight + 1 : 0));
    const int effH = std::max(0, effectiveBlockHeight);
    const int minCount = params.GetAdamMinersCount(effH);
    int nQuotaCoinLock = ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
    int nQuotaFree = ADAM_MODELD_FREE_TRACK_QUOTA;
    params.GetAdamTrackQuotas(effH, nQuotaCoinLock, nQuotaFree);
    const int threshold = params.GetAdamThreshold(nHeight >= 0 ? nHeight : (pindexTip ? pindexTip->nHeight : 0));
    const int minPoolFloor = std::min(threshold, Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD);

    // Role separation: Masternodes participate in LLMQ/Passive/Coordinator ONLY; ADAM miner committee is strictly non-MN miners.
    size_t nMinerPoolCount = 0;
    for (const auto& k : pool) {
        if (!masternodeKeys.count(k)) {
            ++nMinerPoolCount;
        }
    }
    if (effH >= params.nAdamEmergencyLivenessHeight) {
        // Emergency liveness: allow committee election with < 3 (even 0) non-MN miners whenever
        // a valid Coordinator exists (active MNs or at least 1 cold-start miner). Normal blocks
        // still require full threshold until time-based relaxation steps elapse.
        if (masternodeKeys.empty() && nMinerPoolCount == 0) {
            return false;
        }
    } else {
        // Pre-activation rule: require at least minPoolFloor (3) non-MN miners.
        if (nMinerPoolCount < (size_t)minPoolFloor) {
            return false;
        }
    }

    struct SelectAdamCacheKey {
        uint256 seed;
        const CAdamMinerPoolSnapshot* snapPtr;
        uint256 blockHash;
        uint64_t stateGen;
        int minCount;
        int threshold;
        int nQuotaCoinLock;
        int nQuotaFree;

        bool operator<(const SelectAdamCacheKey& rhs) const {
            return std::tie(seed, snapPtr, blockHash, stateGen, minCount, threshold, nQuotaCoinLock, nQuotaFree) <
                   std::tie(rhs.seed, rhs.snapPtr, rhs.blockHash, rhs.stateGen, rhs.minCount, rhs.threshold, rhs.nQuotaCoinLock, rhs.nQuotaFree);
        }
    };
    struct SelectAdamCacheValue {
        CAdamMinerPoolSnapshotCPtr snapKeepAlive;
        std::vector<CPubKey> selectedMiners;
        std::vector<CPubKey> standbyMiners;
        CPubKey coordinator;
    };

    static const size_t MAX_SELECT_CACHE_ENTRIES = 32;
    static RecursiveMutex cs_select_cache;
    static uint64_t cachedSelectStateGen = 0;
    static std::list<SelectAdamCacheKey> listSelectCacheOrder;
    static std::map<SelectAdamCacheKey, std::pair<SelectAdamCacheValue, std::list<SelectAdamCacheKey>::iterator> > mapSelectCache;

    const uint64_t curGlobalStateGen = g_nAdamStateGen.load();
    const SelectAdamCacheKey cacheKey{
        hashAdamSeed,
        snap.get(),
        snap->blockHash,
        snap->nStateGen,
        minCount,
        threshold,
        nQuotaCoinLock,
        nQuotaFree
    };
    if (!hashAdamSeed.IsNull()) {
        LOCK(cs_select_cache);
        if (cachedSelectStateGen != curGlobalStateGen) {
            mapSelectCache.clear();
            listSelectCacheOrder.clear();
            cachedSelectStateGen = curGlobalStateGen;
        }
        auto it = mapSelectCache.find(cacheKey);
        if (it != mapSelectCache.end()) {
            listSelectCacheOrder.splice(listSelectCacheOrder.begin(), listSelectCacheOrder, it->second.second);
            vSelectedMinersOut = it->second.first.selectedMiners;
            coordinatorOut = it->second.first.coordinator;
            if (pvStandbyMinersOut) {
                *pvStandbyMinersOut = it->second.first.standbyMiners;
            }
            return true;
        }
    }

    std::vector<CPubKey> minerPool;
    minerPool.reserve(nMinerPoolCount);
    for (const auto& k : pool) {
        if (!masternodeKeys.count(k)) {
            minerPool.push_back(k);
        }
    }

    coordinatorOut = CPubKey();
    CPubKey excludedCoord;

    if (!masternodeKeys.empty()) {
        std::vector<CPubKey> maturedMns;
        std::vector<CPubKey> allMns;
        allMns.reserve(masternodeKeys.size());
        maturedMns.reserve(masternodeKeys.size());
        for (const auto& mnKey : masternodeKeys) {
            allMns.push_back(mnKey);
            if (vrfMaturedKeys.count(mnKey)) {
                maturedMns.push_back(mnKey);
            }
        }
        const std::vector<CPubKey>& drawMns = !maturedMns.empty() ? maturedMns : allMns;
        CHashWriter ssCoord(SER_GETHASH, 0);
        ssCoord << hashAdamSeed;
        ssCoord << std::string("ADAM_MN_COORD_V6");
        const arith_uint256 hCoord = UintToArith256(ssCoord.GetHash());
        const arith_uint256 nDrawCount(static_cast<uint64_t>(drawMns.size()));
        const arith_uint256 targetTicket = hCoord - (hCoord / nDrawCount) * nDrawCount;
        coordinatorOut = drawMns[static_cast<size_t>(targetTicket.GetLow64())];
    } else {
        // Cold-start / Regtest fallback when 0 active Masternodes exist
        std::vector<MinerRank> rankedMiners;
        rankedMiners.reserve(minerPool.size());
        for (const auto& key : minerPool) {
            CHashWriter ss(SER_GETHASH, 0);
            ss << hashAdamSeed;
            ss << key;
            MinerRank rank;
            rank.key = key;
            rank.hash = ss.GetHash();
            rankedMiners.push_back(rank);
        }
        std::sort(rankedMiners.begin(), rankedMiners.end());

        for (const auto& r : rankedMiners) {
            if (coinLockKeys.count(r.key) && vrfMaturedKeys.count(r.key)) {
                coordinatorOut = r.key;
                break;
            }
        }
        if (!coordinatorOut.IsValid()) {
            for (const auto& r : rankedMiners) {
                if (coinLockKeys.count(r.key)) {
                    coordinatorOut = r.key;
                    break;
                }
            }
        }
        if (!coordinatorOut.IsValid()) {
            for (const auto& r : rankedMiners) {
                if (bootstrapKeys.count(r.key)) {
                    coordinatorOut = r.key;
                    break;
                }
            }
        }
        if (!coordinatorOut.IsValid()) {
            coordinatorOut = rankedMiners[0].key;
        }
        if (minerPool.size() > (size_t)minCount) {
            excludedCoord = coordinatorOut;
        }
    }

    std::vector<CPubKey> vStandbyMiners;
    ElectDualTrackValidators(hashAdamSeed, minerPool, coinLockKeys, excludedCoord, minCount, vSelectedMinersOut, &vStandbyMiners, nQuotaCoinLock, nQuotaFree);

    if (pvStandbyMinersOut) {
        *pvStandbyMinersOut = vStandbyMiners;
    }

    if (!hashAdamSeed.IsNull()) {
        LOCK(cs_select_cache);
        const uint64_t nowGen = g_nAdamStateGen.load();
        if (cachedSelectStateGen != nowGen) {
            mapSelectCache.clear();
            listSelectCacheOrder.clear();
            cachedSelectStateGen = nowGen;
        }
        // Only cache results computed against the current global state generation (skip stale reorg results).
        if (nowGen == curGlobalStateGen && nowGen == snap->nStateGen) {
            SelectAdamCacheValue val;
            val.snapKeepAlive = snap;
            val.selectedMiners = vSelectedMinersOut;
            val.standbyMiners = std::move(vStandbyMiners);
            val.coordinator = coordinatorOut;
            auto it = mapSelectCache.find(cacheKey);
            if (it != mapSelectCache.end()) {
                it->second.first = std::move(val);
                listSelectCacheOrder.splice(listSelectCacheOrder.begin(), listSelectCacheOrder, it->second.second);
            } else {
                listSelectCacheOrder.push_front(cacheKey);
                mapSelectCache.emplace(cacheKey, std::make_pair(std::move(val), listSelectCacheOrder.begin()));
                while (mapSelectCache.size() > MAX_SELECT_CACHE_ENTRIES && !listSelectCacheOrder.empty()) {
                    const SelectAdamCacheKey oldest = listSelectCacheOrder.back();
                    listSelectCacheOrder.pop_back();
                    mapSelectCache.erase(oldest);
                }
            }
        }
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
    const std::set<CPubKey>* pCoinLockKeys,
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
        std::set<CPubKey> localCoinLockKeys;
        if (!pCoinLockKeys) {
            const CBlockIndex* pindexPrev = nullptr;
            if (!hashPrevBlock.IsNull()) {
                LOCK(cs_main);
                auto miPrev = mapBlockIndex.find(hashPrevBlock);
                if (miPrev != mapBlockIndex.end()) {
                    pindexPrev = miPrev->second;
                }
            }
            int nPoolHeight = (nHeight > 0) ? (nHeight - 1) : -1;
            GetAdamMinerPool(nPoolHeight, pView, nullptr, &localCoinLockKeys, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, pindexPrev);
            pCoinLockKeys = &localCoinLockKeys;
        }

        auto getValidatorTrack = [&](const CPubKey& k) -> int {
            return (pCoinLockKeys && pCoinLockKeys->count(k) > 0) ? 0 : 1;
        };

        std::vector<std::pair<CPubKey, int>> vTrackStandby[2];
        for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
            int t = getValidatorTrack(vStandbyMiners[s]);
            vTrackStandby[t].push_back({vStandbyMiners[s], (int)s});
        }

        int nSlot = 1 + (int)((nBlockTimeDiff - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
        int prevStandbyIdxInTrack[2] = {-1, -1};
        int nReplacedInTrack[2] = {0, 0};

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
    const std::set<CPubKey>* pCoinLockKeys,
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

    std::set<CPubKey> localCoinLockKeys;
    if (!pCoinLockKeys) {
        const CBlockIndex* pindexPrev = nullptr;
        if (!hashPrevBlock.IsNull()) {
            LOCK(cs_main);
            auto miPrev = mapBlockIndex.find(hashPrevBlock);
            if (miPrev != mapBlockIndex.end()) {
                pindexPrev = miPrev->second;
            }
        }
        int nPoolHeight = (nHeight > 0) ? (nHeight - 1) : -1;
        GetAdamMinerPool(nPoolHeight, pView, nullptr, &localCoinLockKeys, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, pindexPrev);
        pCoinLockKeys = &localCoinLockKeys;
    }

    auto getValidatorTrack = [&](const CPubKey& k) -> int {
        return (pCoinLockKeys && pCoinLockKeys->count(k) > 0) ? 0 : 1;
    };

    std::vector<std::pair<CPubKey, int>> vTrackStandby[2];
    for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
        int t = getValidatorTrack(vStandbyMiners[s]);
        vTrackStandby[t].push_back({vStandbyMiners[s], (int)s});
    }

    int nSlot = 1 + (int)((nBlockTimeDiff - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
    int prevStandbyIdxInTrack[2] = {-1, -1};
    int nReplacedInTrack[2] = {0, 0};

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

std::vector<CPubKey> GetAdamFallbackCoordinatorCandidates(
    int nBlockHeight,
    const CPubKey& primaryCoordinator,
    const std::vector<CPubKey>& vFallbackMiners,
    const CBlockIndex* pindexPrev,
    const CCoinsViewCache* pView)
{
    const int nPoolH = pindexPrev ? pindexPrev->nHeight : ((nBlockHeight > 0) ? (nBlockHeight - 1) : -1);
    std::set<CPubKey> mnKeys;
    if (nPoolH >= 0) {
        GetAdamMinerPool(nPoolH, pView, &mnKeys, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, pindexPrev);
    }
    std::vector<CPubKey> candidates;
    auto appendUnique = [&](const CPubKey& k) {
        if (k.IsValid() && std::find(candidates.begin(), candidates.end(), k) == candidates.end()) {
            candidates.push_back(k);
        }
    };
    if (mnKeys.size() >= 2) {
        for (const CPubKey& k : mnKeys) {
            if (!primaryCoordinator.IsValid() || k != primaryCoordinator) {
                appendUnique(k);
            }
        }
        if (!candidates.empty()) {
            return candidates;
        }
    }
    for (const CPubKey& k : mnKeys) {
        if (!primaryCoordinator.IsValid() || k != primaryCoordinator) {
            appendUnique(k);
        }
    }
    for (const CPubKey& k : vFallbackMiners) {
        if (!primaryCoordinator.IsValid() || k != primaryCoordinator) {
            appendUnique(k);
        }
    }
    if (candidates.empty()) {
        for (const CPubKey& k : vFallbackMiners) {
            appendUnique(k);
        }
    }
    return candidates;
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
        GetAdamMinerPool(nPoolH, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &maturedKeys, nullptr, nullptr, pindexPrev);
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
