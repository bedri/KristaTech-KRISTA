// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "consensus/tx_verify.h"
#include "evo/deterministicmns.h"
#include "llmq.h"
#include "txdb.h"
#include "utilstrencodings.h"
#include "primitives/block.h"
#include "hash.h"
#include "crypto/bls.h"
#include "masternode.h"
#include "util.h"
#include "sync.h"
#include "main.h"
#include "arith_uint256.h"
#include <algorithm>
#include <limits>
#include <list>
#include <map>
#include <set>
#include "script/standard.h"
#include "keystore.h"
#include "masternode-sync.h"
#include "masternode-payments.h"

RecursiveMutex cs_adam_seeds;
std::map<uint256, uint256> mapAdamSeeds;
std::map<uint256, uint256> mapSeedToBlockHash;

static constexpr size_t MAX_ADAM_SEED_CACHE_ENTRIES = 8192;
static std::list<uint256> listAdamSeedLru;
static std::map<uint256, std::list<uint256>::iterator> mapAdamSeedLruIt;

static void TouchAdamSeedLruLocked(const uint256& blockHash)
{
    AssertLockHeld(cs_adam_seeds);
    auto itLru = mapAdamSeedLruIt.find(blockHash);
    if (itLru != mapAdamSeedLruIt.end()) {
        listAdamSeedLru.splice(listAdamSeedLru.begin(), listAdamSeedLru, itLru->second);
    } else {
        listAdamSeedLru.push_front(blockHash);
        mapAdamSeedLruIt.emplace(blockHash, listAdamSeedLru.begin());
    }
}

void CacheAdamSeedLocked(const uint256& blockHash, const uint256& seed)
{
    AssertLockHeld(cs_adam_seeds);
    auto itExisting = mapAdamSeeds.find(blockHash);
    if (itExisting != mapAdamSeeds.end()) {
        if (itExisting->second != seed) {
            auto itRev = mapSeedToBlockHash.find(itExisting->second);
            if (itRev != mapSeedToBlockHash.end() && itRev->second == blockHash) {
                mapSeedToBlockHash.erase(itRev);
            }
            itExisting->second = seed;
        }
        mapSeedToBlockHash[seed] = blockHash;
        TouchAdamSeedLruLocked(blockHash);
        return;
    }

    while (mapAdamSeeds.size() >= MAX_ADAM_SEED_CACHE_ENTRIES) {
        if (!listAdamSeedLru.empty()) {
            const uint256 victimHash = listAdamSeedLru.back();
            listAdamSeedLru.pop_back();
            mapAdamSeedLruIt.erase(victimHash);
            auto itVictim = mapAdamSeeds.find(victimHash);
            if (itVictim == mapAdamSeeds.end()) {
                continue;
            }
            auto itRev = mapSeedToBlockHash.find(itVictim->second);
            if (itRev != mapSeedToBlockHash.end() && itRev->second == victimHash) {
                mapSeedToBlockHash.erase(itRev);
            }
            mapAdamSeeds.erase(itVictim);
        } else {
            auto itVictim = mapAdamSeeds.begin();
            if (itVictim == mapAdamSeeds.end()) {
                break;
            }
            auto itRev = mapSeedToBlockHash.find(itVictim->second);
            if (itRev != mapSeedToBlockHash.end() && itRev->second == itVictim->first) {
                mapSeedToBlockHash.erase(itRev);
            }
            mapAdamSeeds.erase(itVictim);
        }
    }

    mapAdamSeeds[blockHash] = seed;
    mapSeedToBlockHash[seed] = blockHash;
    TouchAdamSeedLruLocked(blockHash);
}

RecursiveMutex cs_recent_vrf_proofs;
std::map<uint256, std::vector<unsigned char>> mapRecentVRFProofs;

RecursiveMutex cs_adam_solutions;
std::map<uint256, std::map<CPubKey, std::vector<unsigned char>>> mapAdamSolutionsCache;
std::map<uint256, std::map<CPubKey, int64_t>> mapAdamSolutionFirstSeen;
std::map<uint256, std::vector<CAdamSolutionMsg>> mapOrphanAdamSolutions;

void RecordAdamSolutionTimestampLocked(const uint256& hashPrevBlock, const CPubKey& minerKey, int64_t nNow)
{
    AssertLockHeld(cs_adam_solutions);
    if (nNow <= 0) {
        nNow = GetTime();
    }
    if (mapAdamSolutionFirstSeen.size() > 1200 && !mapAdamSolutionFirstSeen.count(hashPrevBlock)) {
        auto itEvict = mapAdamSolutionFirstSeen.begin();
        if (itEvict != mapAdamSolutionFirstSeen.end() && itEvict->first == hashPrevBlock) {
            ++itEvict;
        }
        if (itEvict != mapAdamSolutionFirstSeen.end()) {
            mapAdamSolutionFirstSeen.erase(itEvict);
        }
    }
    mapAdamSolutionFirstSeen[hashPrevBlock].emplace(minerKey, nNow);
}

bool EvictOldestAdamSolutionBlockLocked(const uint256& keepHash1, const uint256& keepHash2)
{
    AssertLockHeld(cs_adam_solutions);
    auto itOldest = mapAdamSolutionsCache.end();
    int64_t oldestTs = std::numeric_limits<int64_t>::max();
    for (auto it = mapAdamSolutionsCache.begin(); it != mapAdamSolutionsCache.end(); ++it) {
        if ((!keepHash1.IsNull() && it->first == keepHash1) ||
            (!keepHash2.IsNull() && it->first == keepHash2)) {
            continue;
        }
        int64_t minTs = 0;
        auto itTs = mapAdamSolutionFirstSeen.find(it->first);
        if (itTs != mapAdamSolutionFirstSeen.end() && !itTs->second.empty()) {
            minTs = std::numeric_limits<int64_t>::max();
            for (const auto& kv : itTs->second) {
                minTs = std::min(minTs, kv.second);
            }
        }
        if (itOldest == mapAdamSolutionsCache.end() || minTs < oldestTs) {
            itOldest = it;
            oldestTs = minTs;
        }
    }
    if (itOldest == mapAdamSolutionsCache.end()) {
        return false;
    }
    mapAdamSolutionFirstSeen.erase(itOldest->first);
    mapAdamSolutionsCache.erase(itOldest);
    return true;
}

bool g_fAdamStateInitialized = false;
std::atomic<uint64_t> g_nAdamStateGen{1};

void BumpAdamStateGen() {
    ++g_nAdamStateGen;
    llmq::ClearQuorumCache();
}

PinActivePredicate MakeActiveChainPinPredicate(const CBlockIndex* pindexRef) {
    return [pindexRef](int nPinHeight, const uint256& pinHash) -> bool {
        if (nPinHeight < 0) return false;
        const CBlockIndex* pRef = pindexRef;
        if (!pRef) {
            LOCK(cs_main);
            pRef = chainActive.Tip();
        }
        if (!pRef) {
            return pinHash.IsNull();
        }
        if (nPinHeight > pRef->nHeight) {
            return false;
        }
        if (!pinHash.IsNull()) {
            const CBlockIndex* pAnc = pRef->GetAncestor(nPinHeight);
            return pAnc != nullptr && pAnc->GetBlockHash() == pinHash;
        }
        LOCK(cs_main);
        if (pRef == chainActive.Tip() || chainActive.Contains(pRef)) {
            return true;
        }
        const CBlockIndex* pChainAtH = (nPinHeight <= chainActive.Height()) ? chainActive[nPinHeight] : nullptr;
        const CBlockIndex* pAnc = pRef->GetAncestor(nPinHeight);
        if (pChainAtH && pAnc && pAnc != pChainAtH) {
            return false;
        }
        return true;
    };
}

PinActivePredicate MakeActiveChainPinPredicate(const uint256& prevBlockHash) {
    const CBlockIndex* pRef = nullptr;
    if (!prevBlockHash.IsNull()) {
        LOCK(cs_main);
        auto mi = mapBlockIndex.find(prevBlockHash);
        if (mi != mapBlockIndex.end()) {
            pRef = mi->second;
        }
    }
    return MakeActiveChainPinPredicate(pRef);
}

bool CheckRegistrationBlsBinding(
    const CPubKey& minerPubKey,
    const CBLSPubKey& blsPk,
    const CBLSSignature& blsPoP,
    int nHeight,
    const CBlockIndex* pindexPrev,
    const CCoinsViewCache* pView,
    bool fCheckUniqueness,
    std::string& strRejectReasonOut)
{
    strRejectReasonOut.clear();
    if (!blsPk.IsValid() || !blsPoP.IsValid()) {
        strRejectReasonOut = "bad-txns-minerreg-missing-bls";
        return false;
    }
    if (!blsPoP.VerifyPoP(blsPk)) {
        strRejectReasonOut = "bad-txns-minerreg-bls-pop";
        return false;
    }
    if (!fCheckUniqueness) {
        return true;
    }
    const PinActivePredicate pinPred = MakeActiveChainPinPredicate(pindexPrev);
    if (IsBLSPubKeyPinnedToOther(minerPubKey, blsPk, pinPred)) {
        strRejectReasonOut = "bad-txns-minerreg-dup-bls";
        return false;
    }
    CBLSPubKey existingPinnedBls;
    if (GetPinnedBLSPubKey(minerPubKey, existingPinnedBls, pinPred) && existingPinnedBls.IsValid() && existingPinnedBls != blsPk) {
        strRejectReasonOut = "bad-txns-minerreg-bls-mismatch";
        return false;
    }
    if (deterministicMNManager) {
        const CBlockIndex* pListIdx = pindexPrev;
        if (!pListIdx && nHeight > 0) {
            LOCK(cs_main);
            if (chainActive.Tip() && (nHeight - 1) <= chainActive.Height()) {
                pListIdx = chainActive[nHeight - 1];
            }
        }
        const dip3::CDeterministicMNListCPtr mnList = pListIdx
            ? deterministicMNManager->GetListForBlockPtr(pListIdx)
            : deterministicMNManager->GetListAtChainTipPtr();
        const dip3::CDeterministicMN* opMn = mnList->GetMNByOperator(blsPk);
        if (opMn && opMn->state.pubKeyOwner != minerPubKey) {
            strRejectReasonOut = "bad-txns-minerreg-dup-bls";
            return false;
        }
    }
    const int nPoolHeight = pindexPrev ? pindexPrev->nHeight : (nHeight > 0 ? (nHeight - 1) : -1);
    if (nPoolHeight >= 0 || pindexPrev) {
        const CAdamMinerPoolSnapshotCPtr poolSnap = GetAdamMinerPoolSnapshot(nPoolHeight, pView, pindexPrev);
        auto itOwner = poolSnap->mapBlsToOwner.find(blsPk);
        if (itOwner != poolSnap->mapBlsToOwner.end() && itOwner->second != minerPubKey) {
            strRejectReasonOut = "bad-txns-minerreg-dup-bls";
            return false;
        }
        auto itPoolBls = poolSnap->mapPoolBlsKeys.find(minerPubKey);
        if (itPoolBls != poolSnap->mapPoolBlsKeys.end() && itPoolBls->second.IsValid() && itPoolBls->second != blsPk) {
            strRejectReasonOut = "bad-txns-minerreg-bls-mismatch";
            return false;
        }
    }
    return true;
}

void RegisterBlockAdamActivity(const CBlock& block, int nHeight, const CCoinsViewCache* pView, bool fTrustedReplay) {
    LOCK(cs_main);
    AdamInternal::CacheConnectedBlockMinerRegs(block, nHeight);

    // Deterministic non-DIP3 / bootstrap BLS key pinning from verified ADAM/LLMQ block participation
    if (block.nVersion >= 12) {
        CBlockIndex* pindexPrev = nullptr;
        uint256 prevSeed;
        auto itPrev = mapBlockIndex.find(block.hashPrevBlock);
        if (itPrev != mapBlockIndex.end() && itPrev->second) {
            pindexPrev = itPrev->second;
            prevSeed = GetAdamSeed(pindexPrev);
        }
        const uint256 hashBlock = block.GetHash();
        const PinActivePredicate prevPinPred = MakeActiveChainPinPredicate(pindexPrev);
        const PinActivePredicate regPinPred = [nHeight, &hashBlock, &prevPinPred](int nPinH, const uint256& pinHash) -> bool {
            return (nPinH == nHeight && pinHash == hashBlock) || prevPinPred(nPinH, pinHash);
        };
        const size_t minersToVerify = block.vAdamMiners.size();

        for (size_t i = 0; i < minersToVerify; ++i) {
            if (i < block.vAdamSolutions.size() && !block.vAdamSolutions[i].empty()) {
                const CPubKey& mnKey = block.vAdamMiners[i];
                if (!mnKey.IsValid() || prevSeed.IsNull()) continue;
                if (!fTrustedReplay &&
                    !VerifyAdamSolution(block.hashPrevBlock, prevSeed, mnKey, block.vAdamSolutions[i], block.nBits, block.nVersion, nHeight, (int)i, pView)) {
                    continue;
                }
                try {
                    CDataStream ssSol(block.vAdamSolutions[i], SER_NETWORK, PROTOCOL_VERSION);
                    uint32_t nNonce = 0;
                    std::vector<unsigned char> vchSig;
                    ssSol >> nNonce >> vchSig;
                    CBLSPubKey blsPubKey;
                    CBLSPubKey dip3CheckPk;
                    if (ExtractBLSPubKeyFromSignedData(vchSig, blsPubKey) &&
                        !ResolveDip3OperatorBlsPubKey(mnKey, nHeight, dip3CheckPk, pindexPrev)) {
                        PinBLSPubKey(mnKey, blsPubKey, nHeight, hashBlock, regPinPred);
                    }
                } catch (...) {}
            }
        }
        if (!block.vAdamCoordinatorSig.empty()) {
            CBLSPubKey coordBlsPubKey;
            if (ExtractBLSPubKeyFromSignedData(block.vAdamCoordinatorSig, coordBlsPubKey)) {
                try {
                    CDataStream ssCoord(block.vAdamCoordinatorSig, SER_NETWORK, PROTOCOL_VERSION);
                    CBLSSignedData signedData;
                    ssCoord >> signedData;
                    CPubKey matchedCoordKey;

                    if (signedData.ecdsaSig.empty()) {
                        // KTDIP3 v2 pure BLS operator lookup: skip ECDSA/pool fallback checks completely
                        ResolveDip3OwnerByOperatorBls(coordBlsPubKey, nHeight, matchedCoordKey, pindexPrev);
                    } else {
                        uint256 hashPubKey = Hash(signedData.blsPubKey.begin(), signedData.blsPubKey.end());

                        if (!block.vAdamMiners.empty() && block.vAdamMiners.back().IsValid() &&
                            block.vAdamMiners.back().Verify(hashPubKey, signedData.ecdsaSig)) {
                            matchedCoordKey = block.vAdamMiners.back();
                        }
                        if (!matchedCoordKey.IsValid() && !prevSeed.IsNull()) {
                            std::vector<CPubKey> vExpectedMiners;
                            CPubKey primaryCoord;
                            if (SelectAdamNodes(prevSeed, Params().GetConsensus(), vExpectedMiners, primaryCoord, nHeight, pView, nullptr, pindexPrev) &&
                                primaryCoord.IsValid() && primaryCoord.Verify(hashPubKey, signedData.ecdsaSig)) {
                                matchedCoordKey = primaryCoord;
                            }
                        }
                        if (!matchedCoordKey.IsValid()) {
                            for (auto it = block.vAdamMiners.rbegin(); it != block.vAdamMiners.rend(); ++it) {
                                if (it->IsValid() && it->Verify(hashPubKey, signedData.ecdsaSig)) {
                                    matchedCoordKey = *it;
                                    break;
                                }
                            }
                        }
                        if (!matchedCoordKey.IsValid()) {
                            std::vector<CPubKey> vPool = GetAdamMinerPool(nHeight - 1, pView, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, pindexPrev);
                            for (const auto& candKey : vPool) {
                                if (candKey.IsValid() && candKey.Verify(hashPubKey, signedData.ecdsaSig)) {
                                    matchedCoordKey = candKey;
                                    break;
                                }
                            }
                        }
                        if (!matchedCoordKey.IsValid()) {
                            ResolveDip3OwnerByOperatorBls(coordBlsPubKey, nHeight, matchedCoordKey, pindexPrev);
                        }
                    }

                    if (matchedCoordKey.IsValid() &&
                        (fTrustedReplay || VerifyAdamOrDip3Signature(hashBlock, matchedCoordKey, block.vAdamCoordinatorSig, nHeight, pindexPrev, nullptr, nullptr, BLSDomain::ADAM_COORD))) {
                        CBLSPubKey dip3CheckPk;
                        const bool fIsDip3V2 = ResolveDip3OperatorBlsPubKey(matchedCoordKey, nHeight, dip3CheckPk, pindexPrev);
                        if (!fIsDip3V2) {
                            PinBLSPubKey(matchedCoordKey, coordBlsPubKey, nHeight, hashBlock, regPinPred);
                        }
                        if (!fIsDip3V2 && !block.vAdamVRFProof.empty() && !prevSeed.IsNull() &&
                            (fTrustedReplay || VerifyAdamVRFProof(prevSeed, block.vAdamVRFProof, matchedCoordKey, nHeight, pindexPrev))) {
                            CBLSPubKey vrfBlsPubKey;
                            if (ExtractBLSPubKeyFromSignedData(block.vAdamVRFProof, vrfBlsPubKey)) {
                                PinBLSPubKey(matchedCoordKey, vrfBlsPubKey, nHeight, hashBlock, regPinPred);
                            }
                        }
                    }
                } catch (...) {}
            }
        }
    }
}

bool FlushAdamStateToDisk(const uint256& hashBestBlock) {
    if (!pblocktree || hashBestBlock.IsNull()) {
        return false;
    }
    CAdamBlsPinCache state;
    {
        LOCK(cs_main);
        state.hashBestBlock = hashBestBlock;
        ExportPinnedBLSPubKeys(state.mapPinnedBLS);
    }
    bool fPinWritten = pblocktree->WriteAdamBlsPinState(state);
    FlushAdamMinerRegCacheToDisk(hashBestBlock);
    return fPinWritten;
}

void InitializeAdamState(bool fForceRescan) {
    LOCK(cs_main);
    const int64_t nStartMs = GetTimeMillis();
    ++g_nAdamStateGen;
    ClearPinnedBLSPubKeys();
    const CBlockIndex* pindexTip = chainActive.Tip();
    if (!pindexTip || pindexTip->nHeight <= 0) {
        InitializeAdamMinerRegCache(fForceRescan);
        g_fAdamStateInitialized = true;
        return;
    }

    int nTipHeight = pindexTip->nHeight;
    int nStartHeight = std::max(1, Params().GetConsensus().vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight);
    bool fLoadedFromDB = false;

    CAdamBlsPinCache cachedState;
    if (!fForceRescan && pblocktree && pblocktree->ReadAdamBlsPinState(cachedState)) {
        auto mi = mapBlockIndex.find(cachedState.hashBestBlock);
        if (mi != mapBlockIndex.end() && chainActive.Contains(mi->second)) {
            int nCachedHeight = mi->second->nHeight;
            std::map<CPubKey, uint256> mapPinHashes;
            for (const auto& pinPair : cachedState.mapPinnedBLS) {
                const int pinH = pinPair.second.second;
                if (pinH >= 0 && pinH <= nCachedHeight && pinH <= chainActive.Height() && chainActive[pinH]) {
                    mapPinHashes.emplace(pinPair.first, chainActive[pinH]->GetBlockHash());
                }
            }
            ImportPinnedBLSPubKeysWithHashes(cachedState.mapPinnedBLS, mapPinHashes, nCachedHeight);
            nStartHeight = nCachedHeight + 1;
            fLoadedFromDB = true;
            LogPrintf("InitializeAdamState: Loaded LevelDB BLS pin state at height %d (%u pinned BLS keys), scanning %d delta blocks...\n",
                nCachedHeight,
                (unsigned int)cachedState.mapPinnedBLS.size(),
                std::max(0, nTipHeight - nCachedHeight));
        }
    }

    for (int h = nStartHeight; h <= nTipHeight; ++h) {
        CBlockIndex* pindex = chainActive[h];
        if (!pindex) continue;
        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) continue;
        RegisterBlockAdamActivity(block, pindex->nHeight, nullptr, /*fTrustedReplay=*/true);
    }

    ++g_nAdamStateGen;
    InitializeAdamMinerRegCache(fForceRescan);
    g_fAdamStateInitialized = true;
    if (IsAdamActive(pindexTip->nHeight, Params().GetConsensus())) {
        (void)GetAdamSeed(pindexTip);
    }
    if (!fLoadedFromDB || nStartHeight <= nTipHeight) {
        FlushAdamStateToDisk(pindexTip->GetBlockHash());
    }
    LogPrintf("InitializeAdamState: Ready at height %d in %lld ms.\n",
        nTipHeight,
        (long long)(GetTimeMillis() - nStartMs));
}

void SetAdamSeedForBlock(const uint256& blockHash, const uint256& seed) {
    if (blockHash.IsNull() || seed.IsNull()) {
        return;
    }
    {
        LOCK(cs_adam_seeds);
        CacheAdamSeedLocked(blockHash, seed);
    }
    if (pblocktree) {
        pblocktree->WriteAdamSeed(blockHash, seed);
    }
}

void ClearAdamSeedCache() {
    LOCK(cs_adam_seeds);
    mapAdamSeeds.clear();
    mapSeedToBlockHash.clear();
    listAdamSeedLru.clear();
    mapAdamSeedLruIt.clear();
}

void ImportAdamSnapshotState(const CAdamBlsPinCache& blsPins,
                             const CAdamBlockRegStateCache& regCache,
                             const CBlockIndex* pindexSnapshot) {
    LOCK(cs_main);
    const int nMaxHeight = pindexSnapshot ? pindexSnapshot->nHeight : 0;
    std::map<CPubKey, uint256> mapPinHashes;
    if (pindexSnapshot) {
        for (const auto& pinPair : blsPins.mapPinnedBLS) {
            const int pinH = pinPair.second.second;
            if (pinH >= 0 && pinH <= nMaxHeight) {
                const CBlockIndex* pAnc = pindexSnapshot->GetAncestor(pinH);
                if (pAnc && pAnc->phashBlock) {
                    mapPinHashes.emplace(pinPair.first, pAnc->GetBlockHash());
                }
            }
        }
    }
    ClearPinnedBLSPubKeys();
    ImportPinnedBLSPubKeysWithHashes(blsPins.mapPinnedBLS, mapPinHashes, nMaxHeight);
    if (pblocktree) {
        pblocktree->WriteAdamBlsPinState(blsPins);
    }
    AdamInternal::ImportAdamMinerRegCacheSnapshot(regCache);
    g_fAdamStateInitialized = true;
    BumpAdamStateGen();
}

uint256 ComputeNextAdamSeed(const uint256& prevSeed, const std::vector<unsigned char>& vAdamVRFProof) {
    CHashWriter ss(SER_GETHASH, 0);
    ss << prevSeed;
    if (!vAdamVRFProof.empty()) {
        try {
            CDataStream ssProof(vAdamVRFProof, SER_NETWORK, PROTOCOL_VERSION);
            CBLSSignedData signedData;
            ssProof >> signedData;
            if (signedData.blsPubKey.IsValid() && signedData.blsSig.IsValid()) {
                ss.write((const char*)signedData.blsPubKey.begin(), 48);
                ss.write((const char*)signedData.blsSig.begin(), 96);
                return ss.GetHash();
            }
        } catch (...) {}
    }
    ss << vAdamVRFProof;
    return ss.GetHash();
}

uint256 GetAdamSeed(const CBlockIndex* pindex) {
    if (pindex == nullptr) return uint256();
    
    LOCK(cs_main);
    const Consensus::Params& consensus = Params().GetConsensus();
    if (!IsAdamActive(pindex->nHeight, consensus)) {
        return pindex->GetBlockHash();
    }
    
    std::vector<const CBlockIndex*> path;
    const CBlockIndex* curr = pindex;
    uint256 seed;
    bool foundCached = false;
    
    while (curr != nullptr) {
        if (!IsAdamActive(curr->nHeight, consensus)) {
            seed = curr->GetBlockHash();
            foundCached = true;
            break;
        }
        
        {
            LOCK(cs_adam_seeds);
            auto it = mapAdamSeeds.find(curr->GetBlockHash());
            if (it != mapAdamSeeds.end()) {
                seed = it->second;
                TouchAdamSeedLruLocked(curr->GetBlockHash());
                foundCached = true;
                break;
            }
        }
        if (pblocktree && pblocktree->ReadAdamSeed(curr->GetBlockHash(), seed) && !seed.IsNull()) {
            LOCK(cs_adam_seeds);
            CacheAdamSeedLocked(curr->GetBlockHash(), seed);
            foundCached = true;
            break;
        }
        
        path.push_back(curr);
        curr = curr->pprev;
    }
    
    if (!foundCached) {
        return uint256();
    }
    
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        const CBlockIndex* pindexCurr = *it;
        CBlock block;
        bool gotBlock = false;
        if (ReadBlockFromDisk(block, pindexCurr)) {
            gotBlock = true;
        } else {
            LOCK(cs_recent_vrf_proofs);
            auto itVRF = mapRecentVRFProofs.find(pindexCurr->GetBlockHash());
            if (itVRF != mapRecentVRFProofs.end()) {
                block.vAdamVRFProof = itVRF->second;
                gotBlock = true;
            }
        }

        if (!gotBlock) {
            LogPrintf("GetAdamSeed: Failed to read block from disk or cache at height %d\n", pindexCurr->nHeight);
            return uint256();
        }

        seed = ComputeNextAdamSeed(seed, block.vAdamVRFProof);
        
        {
            LOCK(cs_adam_seeds);
            CacheAdamSeedLocked(pindexCurr->GetBlockHash(), seed);
        }
        if (pblocktree && !seed.IsNull()) {
            pblocktree->WriteAdamSeed(pindexCurr->GetBlockHash(), seed);
        }
    }
    
    return seed;
}

void ProcessOrphanAdamSolutions(const uint256& hash) {
    CBlockIndex* pindexPrev = nullptr;
    {
        LOCK(cs_main);
        auto itIdx = mapBlockIndex.find(hash);
        if (itIdx != mapBlockIndex.end() && itIdx->second &&
            (itIdx->second->nStatus & BLOCK_HAVE_DATA) &&
            chainActive.Contains(itIdx->second)) {
            pindexPrev = itIdx->second;
        }
    }
    if (!pindexPrev) return;

    std::vector<CAdamSolutionMsg> vOrphans;
    {
        LOCK(cs_adam_solutions);
        auto it = mapOrphanAdamSolutions.find(hash);
        if (it == mapOrphanAdamSolutions.end()) {
            return;
        }
        vOrphans = it->second;
        mapOrphanAdamSolutions.erase(it);
    }

    uint256 adamSeed = GetAdamSeed(pindexPrev);
    const Consensus::Params& consensus = Params().GetConsensus();
    std::vector<CPubKey> vExpectedMiners;
    std::vector<CPubKey> vStandbyMiners;
    CPubKey expectedCoordinator;
    if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, pindexPrev->nHeight + 1, nullptr, &vStandbyMiners, pindexPrev)) {
        return;
    }

    CBlockHeader dummyHeader;
    int nNextHeight = pindexPrev->nHeight + 1;
    dummyHeader.nVersion = 12;
    unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);

    for (const auto& msg : vOrphans) {
        int electedIdx = -1;
        for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
            if (vExpectedMiners[i] == msg.minerKey) {
                electedIdx = (int)i;
                break;
            }
        }
        if (electedIdx < 0) {
            for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                if (vStandbyMiners[s] == msg.minerKey) {
                    electedIdx = (int)vExpectedMiners.size() + (int)s;
                    break;
                }
            }
        }
        if (electedIdx < 0) continue;

        if (VerifyAdamSolution(hash, adamSeed, msg.minerKey, msg.vchSolution, nBits, dummyHeader.nVersion, nNextHeight, electedIdx)) {
            bool isNew = false;
            bool shouldVerifyOld = false;
            std::vector<unsigned char> vchOldSol;
            {
                LOCK(cs_adam_solutions);
                auto& solutionsForBlock = mapAdamSolutionsCache[hash];
                auto solIt = solutionsForBlock.find(msg.minerKey);
                if (solIt == solutionsForBlock.end()) {
                    solutionsForBlock[msg.minerKey] = msg.vchSolution;
                    RecordAdamSolutionTimestampLocked(hash, msg.minerKey);
                    isNew = true;
                } else {
                    vchOldSol = solIt->second;
                    shouldVerifyOld = true;
                }
            }
            if (shouldVerifyOld &&
                !VerifyAdamSolution(hash, adamSeed, msg.minerKey, vchOldSol, nBits, dummyHeader.nVersion, nNextHeight, electedIdx)) {
                LOCK(cs_adam_solutions);
                mapAdamSolutionsCache[hash][msg.minerKey] = msg.vchSolution;
                RecordAdamSolutionTimestampLocked(hash, msg.minerKey);
                isNew = true;
            }
            if (isNew) {
                LogPrintf("ProcessOrphanAdamSolutions: Successfully verified and cached orphan adamsol for miner key %s and tip %s\n",
                    msg.minerKey.GetID().ToString(), hash.ToString());
            }
        }
    }
}

std::vector<CAdamSolutionMsg> CollectCachedAdamSolutionsForTip(const uint256& hashPrevBlock, size_t nMaxCount)
{
    std::vector<CAdamSolutionMsg> vResult;
    if (hashPrevBlock.IsNull() || nMaxCount == 0) {
        return vResult;
    }

    // Prioritize primary elected committee members first so 0-KRISTA standbys with
    // lexicographically small pubkeys cannot crowd them out of VERACK/stalled-tip sync.
    std::vector<CPubKey> vPrimaryMiners;
    {
        CBlockIndex* pindexPrev = nullptr;
        uint256 adamSeed;
        {
            LOCK(cs_main);
            auto mi = mapBlockIndex.find(hashPrevBlock);
            if (mi != mapBlockIndex.end() && mi->second) {
                pindexPrev = mi->second;
                adamSeed = GetAdamSeed(pindexPrev);
            }
        }
        if (pindexPrev && !adamSeed.IsNull()) {
            CPubKey unusedCoord;
            SelectAdamNodes(adamSeed, Params().GetConsensus(), vPrimaryMiners, unusedCoord, pindexPrev->nHeight + 1, nullptr, nullptr, pindexPrev);
        }
    }

    LOCK(cs_adam_solutions);
    const auto itTip = mapAdamSolutionsCache.find(hashPrevBlock);
    if (itTip == mapAdamSolutionsCache.end()) {
        return vResult;
    }

    vResult.reserve(std::min(itTip->second.size(), nMaxCount));
    std::set<CPubKey> addedKeys;
    auto pushSol = [&](const CPubKey& pk, const std::vector<unsigned char>& vchSol) {
        if (vResult.size() >= nMaxCount || !pk.IsValid() || vchSol.empty() || vchSol.size() > 512) {
            return;
        }
        if (!addedKeys.insert(pk).second) {
            return;
        }
        CAdamSolutionMsg msg;
        msg.hashPrevBlock = hashPrevBlock;
        msg.minerKey = pk;
        msg.vchSolution = vchSol;
        vResult.push_back(std::move(msg));
    };

    for (const CPubKey& pk : vPrimaryMiners) {
        auto itSol = itTip->second.find(pk);
        if (itSol != itTip->second.end()) {
            pushSol(pk, itSol->second);
        }
    }
    for (const auto& kv : itTip->second) {
        if (vResult.size() >= nMaxCount) {
            break;
        }
        pushSol(kv.first, kv.second);
    }
    return vResult;
}
