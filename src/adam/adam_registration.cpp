// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "arith_uint256.h"
#include "chainparams.h"
#include "consensus/tx_verify.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "hash.h"
#include "llmq.h"
#include "main.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "primitives/block.h"
#include "script/standard.h"
#include "sync.h"
#include "txdb.h"
#include "util.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

bool IsModelDActive(int nHeight) {
    return Params().GetConsensus().NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD);
}

bool IsAdamValidatorSplitActive(int nHeight) {
    if (nHeight <= 0) return false;
    return IsModelDActive(nHeight);
}

CKey GetAdamDeterministicKey(int index) {
    std::string seedBase = GetArg("-adamminerseed", "");
    if (seedBase.empty()) {
        seedBase = "adam_miner_seed_";
    }
    std::string seed = seedBase + std::to_string(index);
    uint256 secret = Hash(seed.begin(), seed.end());
    CKey key;
    key.Set(secret.begin(), secret.end(), true);
    return key;
}

CPubKey GetAdamDeterministicPubKey(int index) {
    return GetAdamDeterministicKey(index).GetPubKey();
}

uint256 GetZeroCoinPoWLimit(const std::string& networkId) {
    // Zero-Coin PoW solves 7-level recursive HashX11KVS (~2,200 H/s per desktop core):
    if (networkId == "main") {
        return uint256S("0001ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 15 zero bits (~32,768 X11KVS hashes, ~14.8s CPU)
    } else if (networkId == "test") {
        return uint256S("000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 12 zero bits (~4,096 X11KVS hashes, ~1.8s CPU)
    } else { // regtest
        return uint256S("00ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 8 zero bits (~256 X11KVS hashes, ~0.11s CPU)
    }
}

int GetZeroCoinRegPeriod(int nHeight) {
    const int evalHeight = std::max(0, nHeight);
    if (Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) {
        if (IsModelDActive(evalHeight + 1)) {
            return 50;
        }
    }
    return ADAM_ZEROCOIN_POW_REG_PERIOD_V2;
}

int GetZeroCoinChallengeWindow(int nHeight) {
    const int evalHeight = std::max(0, nHeight);
    return (evalHeight >= 1)
        ? ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3
        : ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2;
}

int GetBasePoWLeadingZeroBits(const std::string& networkId, bool /*fZeroCoin*/) {
    if (networkId == "main") {
        return 15;
    } else if (networkId == "test") {
        return 12;
    }
    return 8;
}

int GetAdaptivePoWExtraBits(size_t nActiveTrackCount, bool /*fZeroCoin*/) {
    if (nActiveTrackCount < 15) return 0;
    if (nActiveTrackCount < 35) return 1;
    if (nActiveTrackCount < 70) return 2;
    if (nActiveTrackCount < 110) return 3;
    return 4;
}

uint256 ComputeAdaptivePoWTarget(const std::string& networkId, size_t nActiveTrackCount, bool /*fZeroCoin*/) {
    const uint256 base = GetZeroCoinPoWLimit(networkId);
    const int extraBits = GetAdaptivePoWExtraBits(nActiveTrackCount, true);
    if (extraBits <= 0) {
        return base;
    }
    arith_uint256 target = UintToArith256(base);
    target >>= extraBits;
    return ArithToUint256(target);
}

uint256 GetAdaptiveZeroCoinPoWLimit(int nSpendHeight, const CBlockIndex* pindexChallenge, const CCoinsViewCache* pView, int* pExtraBitsOut, size_t* pActiveCountOut) {
    if (pExtraBitsOut) *pExtraBitsOut = 0;
    if (pActiveCountOut) *pActiveCountOut = 0;

    const std::string& netId = Params().NetworkIDString();
    const uint256 baseTarget = GetZeroCoinPoWLimit(netId);
    const int evalHeight = std::max(0, nSpendHeight);
    if (!pindexChallenge || evalHeight < 1) {
        return baseTarget;
    }

    size_t nActiveCount = 0;
    GetAdamMinerPool(pindexChallenge->nHeight, pView, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &nActiveCount, pindexChallenge);

    const int extraBits = GetAdaptivePoWExtraBits(nActiveCount, true);
    if (pExtraBitsOut) *pExtraBitsOut = extraBits;
    if (pActiveCountOut) *pActiveCountOut = nActiveCount;
    return ComputeAdaptivePoWTarget(netId, nActiveCount, true);
}

CAmount GetModelDValidatorSeatPayout(int nHeight, int nActiveMNs) {
    if (nHeight < 2) {
        return 0;
    }
    const CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
    if (nBlockValActual <= 0) {
        return 0;
    }
    const CAmount nTreasurySplit = nBlockValActual * 7 / 100;
    const CAmount nNetBlockVal = nBlockValActual - nTreasurySplit;
    const size_t nEffMNs = (nActiveMNs >= 0) ? static_cast<size_t>(nActiveMNs) : MODEL_D_LLMQ_RAMP_MNS;
    CAmount nMNSplit = 0;
    CAmount nLLMQSplitTotal = 0;
    CAmount nPartSplitTotal = 0;
    ComputeModelDNetSplits(nNetBlockVal, nEffMNs, nMNSplit, nLLMQSplitTotal, nPartSplitTotal);
    return nPartSplitTotal / Consensus::Params::ADAM_MODELD_MINERS_COUNT;
}

CAdamTrackEstimate EstimateAdamTrackEconomy(size_t nActivePool, int nSeats, int nRefHeight, int64_t nTargetSpacingSecs, int nActiveMNs) {
    CAdamTrackEstimate est;
    est.nSeats = std::max(0, nSeats);
    est.nActivePool = nActivePool;
    est.nSeatPayout = GetModelDValidatorSeatPayout(nRefHeight, nActiveMNs);
    const int64_t nSpacing = std::max<int64_t>(1, nTargetSpacingSecs);
    est.nBlocksPerDay = 86400 / nSpacing;
    if (est.nSeats > 0) {
        const size_t nDenom = std::max<size_t>(1, nActivePool);
        est.dSelectionProb = std::min(1.0, static_cast<double>(est.nSeats) / static_cast<double>(nDenom));
        est.dEstDailyHits = static_cast<double>(est.nBlocksPerDay) * est.dSelectionProb;
        const double dDailySat = static_cast<double>(est.nSeatPayout) * est.dEstDailyHits;
        est.nEstDailyReward = static_cast<CAmount>(std::llround(dDailySat));
    }
    return est;
}

CAdamAdaptivePoWStats GetAdamAdaptivePoWStats(int nTipHeight) {
    LOCK(cs_main);
    CAdamAdaptivePoWStats stats;
    const Consensus::Params& consensus = Params().GetConsensus();
    const std::string& netId = Params().NetworkIDString();

    CBlockIndex* pindexTip = nullptr;
    if (nTipHeight < 0) {
        pindexTip = chainActive.Tip();
    } else if (nTipHeight <= chainActive.Height()) {
        pindexTip = chainActive[nTipHeight];
    } else {
        pindexTip = chainActive.Tip();
    }

    stats.nTipHeight = pindexTip ? pindexTip->nHeight : 0;
    stats.nEvalHeight = stats.nTipHeight + 1;
    stats.nActivationHeight = 1;
    stats.fAdaptiveActive = (stats.nEvalHeight >= 1);

    std::set<CPubKey> mnKeys, coinLockKeys, bootstrapKeys;
    size_t nZeroActive = 0;
    std::vector<CPubKey> fullPool = GetAdamMinerPool(
        pindexTip ? pindexTip->nHeight : -1,
        nullptr,
        &mnKeys,
        &coinLockKeys,
        nullptr,
        nullptr,
        &bootstrapKeys,
        nullptr,
        nullptr,
        &nZeroActive);

    stats.nMasternodeCount = mnKeys.size();
    stats.nCoinLockCount = coinLockKeys.size();
    stats.nZeroCoinCount = nZeroActive;
    stats.nBootstrapCount = bootstrapKeys.size();
    stats.nTotalPoolCount = fullPool.size();

    stats.nZeroCoinBaseBits = GetBasePoWLeadingZeroBits(netId, true);
    stats.nZeroCoinExtraBits = stats.fAdaptiveActive ? GetAdaptivePoWExtraBits(stats.nZeroCoinCount, true) : 0;
    stats.nZeroCoinBits = stats.nZeroCoinBaseBits + stats.nZeroCoinExtraBits;
    stats.nZeroCoinMultiplier = (stats.nZeroCoinExtraBits >= 0 && stats.nZeroCoinExtraBits < 63)
        ? (uint64_t{1} << stats.nZeroCoinExtraBits)
        : uint64_t{1};
    stats.zeroCoinTarget = stats.fAdaptiveActive
        ? ComputeAdaptivePoWTarget(netId, stats.nZeroCoinCount, true)
        : GetZeroCoinPoWLimit(netId);
    stats.nZeroCoinChallengeWindow = GetZeroCoinChallengeWindow(stats.nEvalHeight);

    return stats;
}

bool SolveMinerRegistrationPoW(
    const unsigned char prefix76[76],
    const uint256& target,
    int nThreads,
    uint32_t& nonceOut,
    uint256& hashOut,
    const std::function<bool()>& fnShouldAbort)
{
    if (fnShouldAbort && fnShouldAbort()) {
        return false;
    }

    const int hw = std::max(1, (int)std::thread::hardware_concurrency());
    const int nWorkers = (nThreads > 0) ? std::min(nThreads, hw) : std::min(4, hw);

    std::atomic<bool> fDone(false);
    std::atomic<bool> fSolved(false);
    std::mutex mtxWin;

    auto runWorker = [&](int tid) {
        unsigned char buf[80];
        memcpy(buf, prefix76, 76);
        uint64_t checkCtr = 0;
        for (uint64_t n = static_cast<uint64_t>(tid); n <= 0xFFFFFFFFULL; n += static_cast<uint64_t>(nWorkers)) {
            if ((checkCtr++ & 0xFFU) == 0) {
                if (fDone.load(std::memory_order_relaxed)) {
                    return;
                }
                if (tid == 0 && fnShouldAbort && fnShouldAbort()) {
                    fDone.store(true, std::memory_order_relaxed);
                    return;
                }
            }
            const uint32_t nonce = static_cast<uint32_t>(n);
            WriteLE32(buf + 76, nonce);
            const uint256 hash = HashX11KVS(buf, buf + 80);
            if (hash <= target) {
                std::lock_guard<std::mutex> lock(mtxWin);
                if (!fSolved.load(std::memory_order_relaxed)) {
                    nonceOut = nonce;
                    hashOut = hash;
                    fSolved.store(true, std::memory_order_relaxed);
                }
                fDone.store(true, std::memory_order_relaxed);
                return;
            }
        }
    };

    if (nWorkers <= 1) {
        runWorker(0);
    } else {
        std::vector<std::thread> threads;
        threads.reserve(nWorkers);
        for (int tid = 0; tid < nWorkers; ++tid) {
            threads.emplace_back(runWorker, tid);
        }
        for (auto& t : threads) {
            if (t.joinable()) {
                t.join();
            }
        }
    }

    return fSolved.load(std::memory_order_relaxed);
}

static void BuildRegistrationHeaderPrefix(const char tag4[4], const char suffixV4[7],
                                          const uint256& challenge, const CPubKey& pubkey,
                                          unsigned char outPrefix76[76], const CBLSPubKey& blsPubKey) {
    memcpy(outPrefix76, tag4, 4);
    CHashWriter ssChal(SER_GETHASH, 0);
    ssChal << challenge;
    ssChal << blsPubKey;
    const uint256 boundChallenge = ssChal.GetHash();
    memcpy(outPrefix76 + 4, boundChallenge.begin(), 32);
    if (pubkey.size() == 33) {
        memcpy(outPrefix76 + 36, pubkey.begin(), 33);
    } else {
        uint256 pkDigest = Hash(pubkey.begin(), pubkey.end());
        outPrefix76[36] = 0x04;
        memcpy(outPrefix76 + 37, pkDigest.begin(), 32);
    }
    memcpy(outPrefix76 + 69, suffixV4, 7);
}

void BuildZeroCoinRegistrationHeaderPrefix(const uint256& challenge, const CPubKey& pubkey, unsigned char outPrefix76[76], const CBLSPubKey& blsPubKey) {
    BuildRegistrationHeaderPrefix("KRZC", "SYBILV4", challenge, pubkey, outPrefix76, blsPubKey);
}

uint256 ComputeZeroCoinRegistrationHash(uint32_t nNonce, const uint256& challenge, const CPubKey& pubkey, const CBLSPubKey& blsPubKey) {
    unsigned char buf[80];
    BuildZeroCoinRegistrationHeaderPrefix(challenge, pubkey, buf, blsPubKey);
    WriteLE32(buf + 76, nNonce);
    return HashX11KVS(buf, buf + 80);
}

static RecursiveMutex cs_miner_pool_cache;
static const size_t MAX_MINER_POOL_CACHE_ENTRIES = 64;
static std::list<uint256> listMinerPoolCacheOrder; // front = MRU, back = LRU
static std::map<uint256, std::pair<CAdamMinerPoolSnapshotCPtr, std::list<uint256>::iterator> > mapMinerPoolSnapshotCache;
static const size_t MAX_BLOCK_REG_CACHE_ENTRIES = 5000;
static std::list<uint256> listBlockRegCacheOrder; // front = MRU, back = LRU
static std::map<uint256, std::pair<std::vector<CCachedBlockRegEntry>, std::list<uint256>::iterator> > mapBlockRegCache;
static std::map<uint256, CPubKey> mapBootstrapBlockKeyCache;
static uint256 cachedGenesisHash;
static uint64_t cachedPoolStateGen = 0;

static void ClearMinerPoolMemoryCaches() {
    mapMinerPoolSnapshotCache.clear();
    listMinerPoolCacheOrder.clear();
}

static void TouchMinerPoolSnapshotLocked(const uint256& blockHash, const CAdamMinerPoolSnapshotCPtr& snap) {
    if (blockHash.IsNull() || !snap) {
        return;
    }
    auto it = mapMinerPoolSnapshotCache.find(blockHash);
    if (it != mapMinerPoolSnapshotCache.end()) {
        it->second.first = snap;
        listMinerPoolCacheOrder.splice(listMinerPoolCacheOrder.begin(), listMinerPoolCacheOrder, it->second.second);
        return;
    }
    listMinerPoolCacheOrder.push_front(blockHash);
    mapMinerPoolSnapshotCache.emplace(blockHash, std::make_pair(snap, listMinerPoolCacheOrder.begin()));
    while (mapMinerPoolSnapshotCache.size() > MAX_MINER_POOL_CACHE_ENTRIES && !listMinerPoolCacheOrder.empty()) {
        const uint256 oldest = listMinerPoolCacheOrder.back();
        listMinerPoolCacheOrder.pop_back();
        mapMinerPoolSnapshotCache.erase(oldest);
    }
}

static void ClearBlockRegCacheLocked() {
    mapBlockRegCache.clear();
    listBlockRegCacheOrder.clear();
}

static const std::vector<CCachedBlockRegEntry>* FindBlockRegCacheLocked(const uint256& blockHash) {
    auto it = mapBlockRegCache.find(blockHash);
    if (it == mapBlockRegCache.end()) {
        return nullptr;
    }
    listBlockRegCacheOrder.splice(listBlockRegCacheOrder.begin(), listBlockRegCacheOrder, it->second.second);
    return &it->second.first;
}

static const std::vector<CCachedBlockRegEntry>& InsertBlockRegCacheLocked(const uint256& blockHash, std::vector<CCachedBlockRegEntry>&& vecEntries, bool fOverwrite = false) {
    auto it = mapBlockRegCache.find(blockHash);
    if (it != mapBlockRegCache.end()) {
        if (fOverwrite) {
            it->second.first = std::move(vecEntries);
        }
        listBlockRegCacheOrder.splice(listBlockRegCacheOrder.begin(), listBlockRegCacheOrder, it->second.second);
        return it->second.first;
    }
    listBlockRegCacheOrder.push_front(blockHash);
    auto inserted = mapBlockRegCache.emplace(blockHash, std::make_pair(std::move(vecEntries), listBlockRegCacheOrder.begin())).first;
    while (mapBlockRegCache.size() > MAX_BLOCK_REG_CACHE_ENTRIES && !listBlockRegCacheOrder.empty()) {
        const uint256 oldest = listBlockRegCacheOrder.back();
        listBlockRegCacheOrder.pop_back();
        mapBlockRegCache.erase(oldest);
    }
    return inserted->second.first;
}

uint256 ComputeZeroCoinOwnerAuthHash(const CPubKey& minerPubKey, const CBLSPubKey& blsPk, const uint256& challengeHash, int64_t lockTime)
{
    CHashWriter ss(SER_GETHASH, 0);
    ss << std::string("KRISTA_ZEROCOIN_OWNER_AUTH_V1") << minerPubKey << blsPk << challengeHash << lockTime;
    return ss.GetHash();
}

bool VerifyZeroCoinInputAuth(const CTransaction& tx, const CPubKey& minerPubKey, const CBLSPubKey& blsPk, const uint256& challengeHash, int64_t lockTime, bool fRequireOwnerSig, std::string& strRejectReasonOut)
{
    strRejectReasonOut.clear();
    if (tx.vin.size() != 1 || !tx.vin[0].scriptWitness.IsNull()) {
        strRejectReasonOut = "bad-txns-zerocoin-witness";
        return false;
    }
    const CScript& scriptSig = tx.vin[0].scriptSig;
    if (scriptSig.empty()) {
        if (fRequireOwnerSig) {
            strRejectReasonOut = "bad-txns-zerocoin-missing-owner-sig";
            return false;
        }
        return true;
    }
    CScript::const_iterator pc = scriptSig.begin();
    opcodetype op = OP_INVALIDOPCODE;
    std::vector<unsigned char> vchSig;
    if (!scriptSig.GetOp(pc, op, vchSig) ||
        pc != scriptSig.end() ||
        vchSig.size() < 8 || vchSig.size() > 72 ||
        op != static_cast<opcodetype>(vchSig.size())) {
        strRejectReasonOut = "bad-txns-zerocoin-owner-sig";
        return false;
    }
    const uint256 authHash = ComputeZeroCoinOwnerAuthHash(minerPubKey, blsPk, challengeHash, lockTime);
    if (!minerPubKey.IsValid() || !minerPubKey.IsCompressed() || !minerPubKey.VerifyStrictDER(authHash, vchSig)) {
        strRejectReasonOut = "bad-txns-zerocoin-owner-sig";
        return false;
    }
    return true;
}

static void ExtractBlockMinerRegEntries(const CBlock& block, int nBlockHeight, std::vector<CCachedBlockRegEntry>& vecEntriesOut) {
    vecEntriesOut.clear();
    const uint256 zeroCoinTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());
    const bool fRequireZeroCoinOwnerSig = (nBlockHeight >= Params().GetConsensus().nZeroCoinOwnerAuthHeight);
    int nZeroCoinTxInBlock = 0;
    int nCoinLockTxInBlock = 0;
    std::map<CBLSPubKey, CPubKey> seenBlockBlsKeys;
    for (const auto& tx : block.vtx) {
        if (tx.IsCoinBase() || tx.IsCoinStake()) {
            continue;
        }
        bool isZeroCoinTx = IsZeroCoinPoWTransaction(tx);
        if (isZeroCoinTx) {
            if (tx.vout.size() != 1 || nZeroCoinTxInBlock >= 1) continue;
            nZeroCoinTxInBlock++;
        }
        uint256 txid = tx.GetHash();
        int nCoinLockOutputsInTx = 0;
        for (size_t i = 0; i < tx.vout.size(); ++i) {
            const auto& vout = tx.vout[i];
            if (vout.scriptPubKey.size() < 60) continue;
            CPubKey pubkey;
            int64_t lockTime = 0;
            CKeyID pubkeyHash;
            CBLSPubKey blsPk;
            CBLSSignature blsPoP;

            if (MatchCoinLockRegistration(vout.scriptPubKey, pubkey, lockTime, pubkeyHash, &blsPk, &blsPoP)) {
                if (nCoinLockOutputsInTx >= 1 || nCoinLockTxInBlock >= ADAM_MAX_COIN_LOCK_TX_PER_BLOCK) {
                    continue;
                }
                if (pubkey.GetID() != pubkeyHash) continue;
                if (vout.nValue < MINER_REGISTRATION_LOCK_AMOUNT) continue;
                if (!blsPk.IsValid() || !blsPoP.IsValid() || !blsPoP.VerifyPoP(blsPk)) continue;
                auto itBls = seenBlockBlsKeys.find(blsPk);
                if (itBls != seenBlockBlsKeys.end() && itBls->second != pubkey) continue;
                seenBlockBlsKeys.emplace(blsPk, pubkey);
                nCoinLockTxInBlock++;
                nCoinLockOutputsInTx++;
                CCachedBlockRegEntry entry;
                entry.isCoinLock = true;
                entry.outpoint = COutPoint(txid, i);
                entry.nValue = vout.nValue;
                entry.pubkey = pubkey;
                entry.lockTime = lockTime;
                entry.blsPubKey = blsPk;
                vecEntriesOut.push_back(entry);
            } else {
                std::vector<unsigned char> nonce;
                uint256 challenge;
                if (MatchPoWLockRegistration(vout.scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash, &blsPk, &blsPoP)) {
                    // KTIP-0016: Funded PoW-Lock (10 KRISTA) is removed; only Zero-Coin Free Entry (0 KRISTA) uses PoW registration.
                    if (!isZeroCoinTx || vout.nValue != 0) continue;
                    if (pubkey.GetID() != pubkeyHash) continue;
                    if (nonce.size() != 4) continue;
                    if (!pubkey.IsCompressed()) continue;
                    std::string strZeroAuthErr;
                    if (!VerifyZeroCoinInputAuth(tx, pubkey, blsPk, challenge, lockTime, fRequireZeroCoinOwnerSig, strZeroAuthErr)) continue;
                    if (!blsPk.IsValid() || !blsPoP.IsValid() || !blsPoP.VerifyPoP(blsPk)) continue;
                    auto itBls = seenBlockBlsKeys.find(blsPk);
                    if (itBls != seenBlockBlsKeys.end() && itBls->second != pubkey) continue;
                    seenBlockBlsKeys.emplace(blsPk, pubkey);
                    uint32_t nNonce = nonce[0] | (nonce[1] << 8) | (nonce[2] << 16) | (nonce[3] << 24);
                    uint256 puzzleHash = ComputeZeroCoinRegistrationHash(nNonce, challenge, pubkey, blsPk);
                    if (puzzleHash > zeroCoinTarget) continue;
                    CCachedBlockRegEntry entry;
                    entry.isCoinLock = false;
                    entry.outpoint = COutPoint(txid, i);
                    entry.nValue = 0;
                    entry.pubkey = pubkey;
                    entry.lockTime = lockTime;
                    entry.challenge = challenge;
                    entry.blsPubKey = blsPk;
                    vecEntriesOut.push_back(entry);
                }
            }
        }
    }
}

static bool ExtractBootstrapCoinbaseKey(const CBlock& block, CPubKey& keyOut) {
    keyOut = CPubKey();
    if (block.vtx.empty() || block.vtx[0].vout.empty()) return false;
    const CTxOut& vout = block.vtx[0].vout[0];
    CScript::const_iterator pc = vout.scriptPubKey.begin();
    opcodetype opcode;
    std::vector<unsigned char> vchPubKey;
    if (vout.scriptPubKey.GetOp(pc, opcode, vchPubKey) && (vchPubKey.size() == 33 || vchPubKey.size() == 65)) {
        if (vout.scriptPubKey.GetOp(pc, opcode) && opcode == OP_CHECKSIG) {
            CPubKey pubkey(vchPubKey);
            if (pubkey.IsValid()) {
                keyOut = pubkey;
                return true;
            }
        }
    }
    return false;
}

namespace AdamInternal {

void CacheConnectedBlockMinerRegs(const CBlock& block, int nHeight) {
    if (nHeight <= 0) return;
    LOCK(cs_miner_pool_cache);
    const uint256 blockHash = block.GetHash();
    if (nHeight <= 199 && nHeight < Params().GetConsensus().nAdamBootstrapLimit) {
        const uint256 genesisHash = chainActive.Genesis() ? chainActive.Genesis()->GetBlockHash() : UINT256_ZERO;
        if (!genesisHash.IsNull() && genesisHash != cachedGenesisHash) {
            mapBootstrapBlockKeyCache.clear();
            cachedGenesisHash = genesisHash;
        }
        if (mapBootstrapBlockKeyCache.size() > 2000) {
            mapBootstrapBlockKeyCache.clear();
        }
        if (!mapBootstrapBlockKeyCache.count(blockHash)) {
            CPubKey bootPk;
            ExtractBootstrapCoinbaseKey(block, bootPk);
            mapBootstrapBlockKeyCache.emplace(blockHash, bootPk);
        }
    }
    std::vector<CCachedBlockRegEntry> vecEntries;
    ExtractBlockMinerRegEntries(block, nHeight, vecEntries);
    const std::vector<CCachedBlockRegEntry>* pExisting = FindBlockRegCacheLocked(blockHash);
    if (!pExisting || pExisting->size() != vecEntries.size()) {
        ClearMinerPoolMemoryCaches();
    }
    InsertBlockRegCacheLocked(blockHash, std::move(vecEntries), /*fOverwrite=*/true);
}

void ImportAdamMinerRegCacheSnapshot(const CAdamBlockRegStateCache& regCache) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    ClearMinerPoolMemoryCaches();
    ClearBlockRegCacheLocked();
    mapBootstrapBlockKeyCache.clear();
    cachedGenesisHash = !regCache.cachedGenesisHash.IsNull()
        ? regCache.cachedGenesisHash
        : (chainActive.Genesis() ? chainActive.Genesis()->GetBlockHash() : UINT256_ZERO);

    for (const auto& pair : regCache.vRecentBlockRegs) {
        std::vector<CCachedBlockRegEntry> copyEntries = pair.second;
        InsertBlockRegCacheLocked(pair.first, std::move(copyEntries), /*fOverwrite=*/true);
    }
    for (const auto& pair : regCache.vBootstrapBlockKeys) {
        if (mapBootstrapBlockKeyCache.size() > 2000) {
            break;
        }
        mapBootstrapBlockKeyCache.emplace(pair.first, pair.second);
    }
    if (pblocktree) {
        pblocktree->WriteAdamMinerRegCache(regCache);
    }
}

} // namespace AdamInternal

static bool BuildAdamMinerRegCacheState(const uint256& hashBestBlock, bool fAllowDiskFallback, CAdamBlockRegStateCache& state) {
    if (hashBestBlock.IsNull()) {
        return false;
    }
    state = CAdamBlockRegStateCache();
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    state.hashBestBlock = hashBestBlock;
    state.cachedGenesisHash = chainActive.Genesis() ? chainActive.Genesis()->GetBlockHash() : cachedGenesisHash;

    CBlockIndex* pindexBest = nullptr;
    auto mi = mapBlockIndex.find(hashBestBlock);
    if (mi != mapBlockIndex.end() && mi->second) {
        pindexBest = mi->second;
    } else if (chainActive.Tip() && chainActive.Tip()->GetBlockHash() == hashBestBlock) {
        pindexBest = chainActive.Tip();
    }

    if (pindexBest && pindexBest->nHeight > 0 && pindexBest->nHeight < Params().GetConsensus().nAdamBootstrapLimit) {
        const int nBootLimit = std::min(199, pindexBest->nHeight);
        CBlockIndex* pBoot = pindexBest->GetAncestor(nBootLimit);
        state.vBootstrapBlockKeys.reserve((size_t)nBootLimit);
        while (pBoot && pBoot->nHeight >= 1) {
            const uint256 blkHash = pBoot->GetBlockHash();
            auto itBoot = mapBootstrapBlockKeyCache.find(blkHash);
            if (itBoot != mapBootstrapBlockKeyCache.end()) {
                state.vBootstrapBlockKeys.emplace_back(blkHash, itBoot->second);
            } else if (fAllowDiskFallback) {
                CBlock block;
                if (ReadBlockFromDisk(block, pBoot)) {
                    CPubKey bootPk;
                    ExtractBootstrapCoinbaseKey(block, bootPk);
                    if (mapBootstrapBlockKeyCache.size() <= 2000) {
                        mapBootstrapBlockKeyCache.emplace(blkHash, bootPk);
                    }
                    state.vBootstrapBlockKeys.emplace_back(blkHash, bootPk);
                }
            }
            pBoot = pBoot->pprev
                ? pBoot->pprev
                : (pBoot->nHeight > 1 && (pBoot->nHeight - 1) <= chainActive.Height() ? chainActive[pBoot->nHeight - 1] : nullptr);
        }
    }

    state.vRecentBlockRegs.reserve(2880);
    for (int count = 0; pindexBest && count < 2880 && pindexBest->nHeight > 0; pindexBest = pindexBest->pprev, ++count) {
        const uint256 blkHash = pindexBest->GetBlockHash();
        const std::vector<CCachedBlockRegEntry>* pEntries = FindBlockRegCacheLocked(blkHash);
        if (!pEntries && fAllowDiskFallback) {
            CBlock block;
            if (ReadBlockFromDisk(block, pindexBest)) {
                std::vector<CCachedBlockRegEntry> vecEntries;
                ExtractBlockMinerRegEntries(block, pindexBest->nHeight, vecEntries);
                pEntries = &InsertBlockRegCacheLocked(blkHash, std::move(vecEntries));
            }
        }
        if (pEntries) {
            state.vRecentBlockRegs.emplace_back(blkHash, *pEntries);
        }
    }
    return true;
}

bool ExportAdamMinerRegCacheSnapshot(const uint256& hashBestBlock, CAdamBlockRegStateCache& stateOut) {
    return BuildAdamMinerRegCacheState(hashBestBlock, /*fAllowDiskFallback=*/true, stateOut);
}

bool FlushAdamMinerRegCacheToDisk(const uint256& hashBestBlock) {
    if (!pblocktree || hashBestBlock.IsNull()) {
        return false;
    }
    CAdamBlockRegStateCache state;
    if (!BuildAdamMinerRegCacheState(hashBestBlock, /*fAllowDiskFallback=*/false, state)) {
        return false;
    }
    return pblocktree->WriteAdamMinerRegCache(state);
}

void InitializeAdamMinerRegCache(bool fForceRescan) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    ClearMinerPoolMemoryCaches();
    ClearBlockRegCacheLocked();
    mapBootstrapBlockKeyCache.clear();
    cachedGenesisHash = chainActive.Genesis() ? chainActive.Genesis()->GetBlockHash() : UINT256_ZERO;

    const CBlockIndex* pindexTip = chainActive.Tip();
    if (!pindexTip || pindexTip->nHeight <= 0) {
        return;
    }

    const int nTipHeight = pindexTip->nHeight;
    const int nWindowStart = std::max(1, nTipHeight - 2880 + 1);
    int nDeltaStart = nWindowStart;
    bool fLoadedFromDB = false;

    CAdamBlockRegStateCache cachedState;
    if (!fForceRescan && pblocktree && pblocktree->ReadAdamMinerRegCache(cachedState)) {
        auto mi = mapBlockIndex.find(cachedState.hashBestBlock);
        if (mi != mapBlockIndex.end() && mi->second && chainActive.Contains(mi->second) &&
            (cachedGenesisHash.IsNull() || cachedState.cachedGenesisHash.IsNull() || cachedState.cachedGenesisHash == cachedGenesisHash)) {
            int nCachedHeight = mi->second->nHeight;
            for (auto& pair : cachedState.vRecentBlockRegs) {
                InsertBlockRegCacheLocked(pair.first, std::move(pair.second));
            }
            for (const auto& pair : cachedState.vBootstrapBlockKeys) {
                if (mapBootstrapBlockKeyCache.size() > 2000) {
                    mapBootstrapBlockKeyCache.clear();
                }
                mapBootstrapBlockKeyCache.emplace(pair.first, pair.second);
            }
            nDeltaStart = std::max(nWindowStart, nCachedHeight + 1);
            fLoadedFromDB = true;
            LogPrintf("InitializeAdamMinerRegCache: Loaded LevelDB ADAM reg cache at height %d (%u recent blocks, %u bootstrap blocks), scanning %d delta blocks...\n",
                nCachedHeight,
                (unsigned int)mapBlockRegCache.size(),
                (unsigned int)mapBootstrapBlockKeyCache.size(),
                std::max(0, nTipHeight - nDeltaStart + 1));
        }
    }

    bool fScannedMissingBootstrap = false;
    const int nBootstrapLimit = Params().GetConsensus().nAdamBootstrapLimit;
    if (nTipHeight < nBootstrapLimit) {
        const int nScanLimit = std::min(199, nTipHeight);
        for (int h = 1; h <= nScanLimit; ++h) {
            CBlockIndex* pindex = chainActive[h];
            if (!pindex) break;
            const uint256 blockHash = pindex->GetBlockHash();
            if (mapBootstrapBlockKeyCache.count(blockHash)) {
                continue;
            }
            CBlock block;
            if (ReadBlockFromDisk(block, pindex)) {
                CPubKey bootPk;
                ExtractBootstrapCoinbaseKey(block, bootPk);
                if (mapBootstrapBlockKeyCache.size() > 2000) {
                    mapBootstrapBlockKeyCache.clear();
                }
                mapBootstrapBlockKeyCache.emplace(blockHash, bootPk);
                if (h >= nWindowStart && !FindBlockRegCacheLocked(blockHash)) {
                    std::vector<CCachedBlockRegEntry> vecEntries;
                    ExtractBlockMinerRegEntries(block, h, vecEntries);
                    InsertBlockRegCacheLocked(blockHash, std::move(vecEntries));
                }
                fScannedMissingBootstrap = true;
            }
        }
    }

    for (int h = nDeltaStart; h <= nTipHeight; ++h) {
        CBlockIndex* pindex = chainActive[h];
        if (!pindex) continue;
        const uint256 blockHash = pindex->GetBlockHash();
        if (FindBlockRegCacheLocked(blockHash)) continue;
        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) continue;
        std::vector<CCachedBlockRegEntry> vecEntries;
        ExtractBlockMinerRegEntries(block, h, vecEntries);
        InsertBlockRegCacheLocked(blockHash, std::move(vecEntries));
    }

    if (!fLoadedFromDB || nDeltaStart <= nTipHeight || fScannedMissingBootstrap) {
        FlushAdamMinerRegCacheToDisk(pindexTip->GetBlockHash());
    }
}

CAdamMinerPoolSnapshotCPtr GetAdamMinerPoolSnapshot(int nHeight, const CCoinsViewCache* pView, const CBlockIndex* pindexRef) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    const CCoinsViewCache* coinsView = pView ? pView : pcoinsTip;
    const uint64_t curStateGen = g_nAdamStateGen.load();
    if (cachedPoolStateGen != curStateGen) {
        ClearMinerPoolMemoryCaches();
        cachedPoolStateGen = curStateGen;
    }
    CBlockIndex* pindexTip = nullptr;
    if (pindexRef) {
        if (nHeight == -1 || nHeight == pindexRef->nHeight) {
            pindexTip = const_cast<CBlockIndex*>(pindexRef);
        } else if (nHeight >= 0 && nHeight < pindexRef->nHeight) {
            pindexTip = const_cast<CBlockIndex*>(pindexRef->GetAncestor(nHeight));
        }
    }
    if (!pindexTip && pView && !pView->GetBestBlock().IsNull()) {
        auto itView = mapBlockIndex.find(pView->GetBestBlock());
        if (itView != mapBlockIndex.end() && itView->second) {
            if (nHeight == -1 || nHeight == itView->second->nHeight) {
                pindexTip = itView->second;
            } else if (nHeight >= 0 && nHeight < itView->second->nHeight) {
                pindexTip = itView->second->GetAncestor(nHeight);
            }
        }
    }
    if (!pindexTip) {
        if (nHeight == -1) {
            pindexTip = chainActive.Tip();
        } else if (nHeight >= 0 && nHeight <= chainActive.Height()) {
            pindexTip = chainActive[nHeight];
        }
    }
    if (!pindexTip && (nHeight < 0 || !pView || pView == pcoinsTip || pView->GetBestBlock().IsNull())) {
        pindexTip = chainActive.Tip();
    }

    int currentRefHeight = pindexTip ? pindexTip->nHeight : (chainActive.Tip() ? chainActive.Tip()->nHeight : 0);
    const bool fCanDip3 = (deterministicMNManager != nullptr);
    const bool fOnActiveChain = pindexTip && !pindexTip->GetBlockHash().IsNull() && chainActive.Contains(pindexTip);
    const bool fDip3Ready = !fCanDip3 || (pindexTip && deterministicMNManager->HasListForBlock(pindexTip->GetBlockHash()));
    const bool fViewMatchesPrev = !pView || pView == pcoinsTip ||
        (pindexTip && !pView->GetBestBlock().IsNull() && pView->GetBestBlock() == pindexTip->GetBlockHash());
    const bool fRealCoinsTip = pcoinsTip && !pcoinsTip->GetBestBlock().IsNull();
    const bool fCanLookupPoolCache = pindexTip && fOnActiveChain && fDip3Ready && fViewMatchesPrev && fRealCoinsTip;
    const bool fCanPopulatePoolCache = fCanLookupPoolCache && (!pView || pView == pcoinsTip) && pcoinsTip->GetBestBlock() == pindexTip->GetBlockHash();

    if (fCanLookupPoolCache) {
        const uint256& cacheHash = pindexTip->GetBlockHash();
        auto itSnap = mapMinerPoolSnapshotCache.find(cacheHash);
        if (itSnap != mapMinerPoolSnapshotCache.end()) {
            listMinerPoolCacheOrder.splice(listMinerPoolCacheOrder.begin(), listMinerPoolCacheOrder, itSnap->second.second);
            return itSnap->second.first;
        }
    }

    std::set<CPubKey> uniqueKeys;
    std::set<CPubKey> masternodeKeys;
    std::set<CPubKey> coinLockKeys;
    std::set<CPubKey> bootstrapKeys;
    std::set<CPubKey> fundedValidatorKeys;
    std::set<CPubKey> maturedKeys;
    std::map<CPubKey, CBLSPubKey> poolBlsKeys;
    std::map<CBLSPubKey, CPubKey> mapUsedBlsToOwner;
    std::map<CPubKey, int> mapFundedEarliestHeight;
    std::map<CPubKey, CBLSPubKey> mapFundedLatestBls;
    std::map<CPubKey, CBLSPubKey> mapZeroCoinBls;

    if (Params().IsRegTestNet()) {
        for (int i = 0; i < 20; ++i) {
            uniqueKeys.insert(GetAdamDeterministicPubKey(i));
        }
    }
    const size_t maxZeroCoinOrdered = MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS;
    const size_t maxZeroCoinCap = MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS;

    const bool fExcludeInactiveMnOwners = ((currentRefHeight + 1) >= Params().GetConsensus().nAdamQuorumResilienceHeight);
    std::set<CPubKey> allRegisteredMnOwnerKeys;

    if (deterministicMNManager) {
        const dip3::CDeterministicMNListCPtr mnList = pindexTip
            ? deterministicMNManager->GetListForBlockPtr(pindexTip)
            : deterministicMNManager->GetListAtChainTipPtr();
        for (const auto& kv : mnList->mapMNs) {
            const auto& dmn = kv.second;
            if (fExcludeInactiveMnOwners && dmn.state.pubKeyOwner.IsValid()) {
                allRegisteredMnOwnerKeys.insert(dmn.state.pubKeyOwner);
            }
            if (!dmn.state.IsValid()) {
                continue;
            }
            uniqueKeys.insert(dmn.state.pubKeyOwner);
            masternodeKeys.insert(dmn.state.pubKeyOwner);
            fundedValidatorKeys.insert(dmn.state.pubKeyOwner);
            if (dmn.state.blsPubKeyOperator.IsValid()) {
                mapUsedBlsToOwner[dmn.state.blsPubKeyOperator] = dmn.state.pubKeyOwner;
                poolBlsKeys[dmn.state.pubKeyOwner] = dmn.state.blsPubKeyOperator;
            }
            const int nMnKeyHeight = (dmn.state.nOperatorKeyHeight >= 0) ? dmn.state.nOperatorKeyHeight : dmn.state.nRegisteredHeight;
            if (nMnKeyHeight >= 0 && (currentRefHeight + 1 - nMnKeyHeight) >= ADAM_VRF_KEY_MATURITY) {
                maturedKeys.insert(dmn.state.pubKeyOwner);
            }
        }
        if (fExcludeInactiveMnOwners) {
            for (const auto& regMnPk : allRegisteredMnOwnerKeys) {
                if (!masternodeKeys.count(regMnPk)) {
                    uniqueKeys.erase(regMnPk);
                }
            }
        }
    }

    std::set<CPubKey> zeroCoinKeys;
    std::vector<CPubKey> zeroCoinKeysOrdered;
    bool fIncompleteScan = false;
    if (pindexTip) {
        int nTipHeight = pindexTip->nHeight;
        int nRegPeriod = 2880;
        if (Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) {
            if (IsModelDActive(nTipHeight + 1)) {
                nRegPeriod = 100;
            }
        }
        const int nZeroActivePeriod = GetZeroCoinRegPeriod(nTipHeight);
        int nLimit = std::max(0, nTipHeight - nRegPeriod);

        bool fViewAheadOfTip = false;
        if (coinsView && !coinsView->GetBestBlock().IsNull()) {
            auto itBest = mapBlockIndex.find(coinsView->GetBestBlock());
            if (itBest != mapBlockIndex.end() && itBest->second &&
                itBest->second->nHeight > pindexTip->nHeight &&
                itBest->second->GetAncestor(pindexTip->nHeight) == pindexTip) {
                fViewAheadOfTip = true;
            }
        }
        auto hasCoinAtRefTip = [&](const CCachedBlockRegEntry& entry, int nConfirmedHeight) -> bool {
            if (coinsView && coinsView->HaveCoin(entry.outpoint)) {
                return true;
            }
            // Sound CLTV time-travel check when coinsView is strictly ahead of pindexTip:
            // GetBlockScriptFlags activates BIP65 CHECKLOCKTIMEVERIFY at pindex->pprev UPGRADE_MODELD (height 201),
            // so confirmed height nConfirmedHeight only enforces CLTV when nConfirmedHeight - 1 has UPGRADE_MODELD active.
            if (fViewAheadOfTip && entry.lockTime > pindexTip->nHeight && entry.lockTime < LOCKTIME_THRESHOLD &&
                nConfirmedHeight > 0 &&
                Params().GetConsensus().NetworkUpgradeActive(nConfirmedHeight - 1, Consensus::UPGRADE_MODELD)) {
                return true;
            }
            return false;
        };

        CBlockIndex* pindex = pindexTip;
        for (int h = nTipHeight; h > nLimit && pindex; --h) {
            const uint256 blockHash = pindex->GetBlockHash();
            const std::vector<CCachedBlockRegEntry>* pEntries = FindBlockRegCacheLocked(blockHash);
            if (!pEntries) {
                CBlock block;
                if (ReadBlockFromDisk(block, pindex)) {
                    std::vector<CCachedBlockRegEntry> vecEntries;
                    ExtractBlockMinerRegEntries(block, pindex->nHeight, vecEntries);
                    pEntries = &InsertBlockRegCacheLocked(blockHash, std::move(vecEntries));
                } else {
                    fIncompleteScan = true;
                }
            }
            if (!pEntries) {
                pindex = pindex->pprev
                    ? pindex->pprev
                    : ((h > 1 && (h - 1) <= chainActive.Height()) ? chainActive[h - 1] : nullptr);
                continue;
            }

            for (const auto& entry : *pEntries) {
                if (entry.lockTime >= LOCKTIME_THRESHOLD) continue;
                if (!entry.blsPubKey.IsValid()) continue;
                if (entry.isCoinLock) {
                    if (fExcludeInactiveMnOwners && allRegisteredMnOwnerKeys.count(entry.pubkey) && !masternodeKeys.count(entry.pubkey)) {
                        continue;
                    }
                    if (entry.lockTime < pindex->nHeight + nRegPeriod) continue;
                    if (!hasCoinAtRefTip(entry, pindex->nHeight)) continue;
                    auto itUsed = mapUsedBlsToOwner.find(entry.blsPubKey);
                    if (itUsed != mapUsedBlsToOwner.end() && itUsed->second != entry.pubkey) {
                        continue;
                    }
                    if (itUsed == mapUsedBlsToOwner.end()) {
                        mapUsedBlsToOwner.emplace(entry.blsPubKey, entry.pubkey);
                    }
                    if (!poolBlsKeys.count(entry.pubkey)) {
                        poolBlsKeys[entry.pubkey] = entry.blsPubKey;
                    }
                    uniqueKeys.insert(entry.pubkey);
                    coinLockKeys.insert(entry.pubkey);
                    fundedValidatorKeys.insert(entry.pubkey);
                    auto itLatest = mapFundedLatestBls.find(entry.pubkey);
                    if (itLatest == mapFundedLatestBls.end()) {
                        mapFundedLatestBls.emplace(entry.pubkey, entry.blsPubKey);
                        mapFundedEarliestHeight[entry.pubkey] = pindex->nHeight;
                    } else if (itLatest->second == entry.blsPubKey) {
                        mapFundedEarliestHeight[entry.pubkey] = std::min(mapFundedEarliestHeight[entry.pubkey], pindex->nHeight);
                    }

                    if (pindexTip) {
                        int64_t remaining = entry.lockTime - pindexTip->nHeight;
                        if (remaining > 0 && (remaining == 240 || remaining == 100 || remaining == 20 || remaining == 5)) {
                            static std::set<std::pair<CKeyID, int64_t>> setWarnedCoinLock;
                            std::pair<CKeyID, int64_t> warnKey = std::make_pair(entry.pubkey.GetID(), remaining);
                            if (!setWarnedCoinLock.count(warnKey)) {
                                setWarnedCoinLock.insert(warnKey);
                                LogPrintf("ADAM WARNING: Coin-Lock miner registration for key %s is expiring in %d blocks (~%d minutes). Please renew!\n",
                                          entry.pubkey.GetID().ToString(), remaining, remaining * 30 / 60);
                            }
                        }
                    }
                } else if (entry.nValue == 0) {
                    if (fExcludeInactiveMnOwners && allRegisteredMnOwnerKeys.count(entry.pubkey) && !masternodeKeys.count(entry.pubkey)) {
                        continue;
                    }
                    if (entry.lockTime < pindex->nHeight + GetZeroCoinRegPeriod(pindex->nHeight)) continue;
                    const int64_t nEffectiveExpiry = std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nZeroActivePeriod);
                    if (nTipHeight >= nEffectiveExpiry) continue;

                    const int nMaxChallengeAge = GetZeroCoinChallengeWindow(pindex->nHeight);
                    bool challengeValid = false;
                    auto miChallenge = mapBlockIndex.find(entry.challenge);
                    if (miChallenge != mapBlockIndex.end() && miChallenge->second) {
                        CBlockIndex* pindexChallenge = miChallenge->second;
                        const bool isChallengeAncestor = pindex->pprev
                            ? (pindex->GetAncestor(pindexChallenge->nHeight) == pindexChallenge)
                            : (pindexChallenge->nHeight <= chainActive.Height() &&
                               chainActive[pindexChallenge->nHeight] == pindexChallenge);
                        if (pindexChallenge->nHeight >= 0 && isChallengeAncestor) {
                            if (pindexChallenge->nHeight >= pindex->nHeight - nMaxChallengeAge && pindexChallenge->nHeight < pindex->nHeight) {
                                challengeValid = true;
                            }
                        }
                    }
                    if (!challengeValid) continue;

                    auto itUsed = mapUsedBlsToOwner.find(entry.blsPubKey);
                    if (itUsed != mapUsedBlsToOwner.end() && itUsed->second != entry.pubkey) {
                        continue;
                    }
                    if (itUsed == mapUsedBlsToOwner.end()) {
                        mapUsedBlsToOwner.emplace(entry.blsPubKey, entry.pubkey);
                    }
                    if (!mapZeroCoinBls.count(entry.pubkey)) {
                        mapZeroCoinBls[entry.pubkey] = entry.blsPubKey;
                    }
                    if (!fundedValidatorKeys.count(entry.pubkey) &&
                        zeroCoinKeys.insert(entry.pubkey).second &&
                        zeroCoinKeysOrdered.size() < maxZeroCoinOrdered * 4) {
                        zeroCoinKeysOrdered.push_back(entry.pubkey);
                    }

                    if (pindexTip) {
                        int64_t remaining = nEffectiveExpiry - pindexTip->nHeight;
                        if (remaining > 0 && (remaining == 24 || remaining == 10 || remaining == 5)) {
                            static std::set<std::pair<CKeyID, int64_t>> setWarnedZeroCoin;
                            std::pair<CKeyID, int64_t> warnKey = std::make_pair(entry.pubkey.GetID(), remaining);
                            if (!setWarnedZeroCoin.count(warnKey)) {
                                setWarnedZeroCoin.insert(warnKey);
                                LogPrintf("ADAM WARNING: Zero-Coin PoW miner registration for key %s is expiring in %d blocks (~%d minutes). Please renew!\n",
                                          entry.pubkey.GetID().ToString(), remaining, std::max<int64_t>(1, remaining * 30 / 60));
                            }
                        }
                    }
                }
            }
            pindex = pindex->pprev
                ? pindex->pprev
                : ((h > 1 && (h - 1) <= chainActive.Height()) ? chainActive[h - 1] : nullptr);
        }
    }

    for (const auto& k : coinLockKeys) {
        if (!masternodeKeys.count(k)) {
            auto itH = mapFundedEarliestHeight.find(k);
            if (itH != mapFundedEarliestHeight.end() && (currentRefHeight + 1 - itH->second) >= ADAM_VRF_KEY_MATURITY) {
                maturedKeys.insert(k);
            }
        }
    }

    const size_t nFundedValidatorCount = fundedValidatorKeys.size();
    const size_t maxBootstrapPoolSize = (size_t)(Params().GetConsensus().GetAdamMinersCount(currentRefHeight + 1) + 2);

    auto populateBootstrapCoinbaseKeys = [&]() {
        // Check non-MN key count so Classic PoW miners from blocks 1..199 still populate the miner committee even when >= 12 MNs exist.
        const size_t nNonMnCount = (uniqueKeys.size() >= masternodeKeys.size()) ? (uniqueKeys.size() - masternodeKeys.size()) : 0;
        if (nNonMnCount < maxBootstrapPoolSize) {
            int nBootstrapLimit = Params().GetConsensus().nAdamBootstrapLimit;
            if ((Params().NetworkIDString() == "main" || Params().NetworkIDString() == "test" || Params().NetworkIDString() == "regtest") &&
                pindexTip && pindexTip->nHeight > 0 && pindexTip->nHeight < nBootstrapLimit) {
                const uint256 genesisHash = chainActive.Genesis() ? chainActive.Genesis()->GetBlockHash() : UINT256_ZERO;
                if (!genesisHash.IsNull() && genesisHash != cachedGenesisHash) {
                    mapBootstrapBlockKeyCache.clear();
                    cachedGenesisHash = genesisHash;
                }
                const int nScanLimit = std::min(199, pindexTip->nHeight);
                CBlockIndex* pcur = (pindexTip->pprev || nScanLimit == pindexTip->nHeight)
                    ? pindexTip->GetAncestor(nScanLimit)
                    : (nScanLimit <= chainActive.Height() ? chainActive[nScanLimit] : nullptr);
                std::set<CPubKey> activeBootstrapKeys;
                while (pcur && pcur->nHeight >= 1) {
                    const uint256 blockHash = pcur->GetBlockHash();
                    auto itBoot = mapBootstrapBlockKeyCache.find(blockHash);
                    if (itBoot == mapBootstrapBlockKeyCache.end()) {
                        CBlock block;
                        if (ReadBlockFromDisk(block, pcur)) {
                            CPubKey bootPk;
                            ExtractBootstrapCoinbaseKey(block, bootPk);
                            if (mapBootstrapBlockKeyCache.size() > 2000) {
                                mapBootstrapBlockKeyCache.clear();
                            }
                            itBoot = mapBootstrapBlockKeyCache.emplace(blockHash, bootPk).first;
                        }
                    }
                    if (itBoot != mapBootstrapBlockKeyCache.end() && itBoot->second.IsValid()) {
                        activeBootstrapKeys.insert(itBoot->second);
                    }
                    pcur = pcur->pprev
                        ? pcur->pprev
                        : (pcur->nHeight > 1 && (pcur->nHeight - 1) <= chainActive.Height() ? chainActive[pcur->nHeight - 1] : nullptr);
                }
                for (const auto& k : activeBootstrapKeys) {
                    if (masternodeKeys.count(k) || (fExcludeInactiveMnOwners && allRegisteredMnOwnerKeys.count(k))) continue;
                    const size_t curNonMn = (uniqueKeys.size() >= masternodeKeys.size()) ? (uniqueKeys.size() - masternodeKeys.size()) : 0;
                    if (curNonMn >= maxBootstrapPoolSize) break;
                    if (uniqueKeys.insert(k).second) {
                        bootstrapKeys.insert(k);
                    }
                }
            }
        }
    };

    // 1. Preserve Block 1..199 Classic PoW coinbase miners FIRST so Zero-Coin Sybil registrations cannot starve them out.
    // 2. Admit newest distinct Zero-Coin Free Entry keys unconditionally up to MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS (240).
    populateBootstrapCoinbaseKeys();
    size_t nAdmittedZeroCoin = 0;
    for (const auto& zKey : zeroCoinKeysOrdered) {
        if (fundedValidatorKeys.count(zKey) || bootstrapKeys.count(zKey)) continue;
        if (nAdmittedZeroCoin >= maxZeroCoinCap) break;
        if (uniqueKeys.insert(zKey).second) {
            if (!poolBlsKeys.count(zKey) && mapZeroCoinBls.count(zKey)) {
                poolBlsKeys[zKey] = mapZeroCoinBls[zKey];
            }
            ++nAdmittedZeroCoin;
        }
    }
    const size_t nExplicitValidatorCount = uniqueKeys.size() - bootstrapKeys.size();

    std::shared_ptr<CAdamMinerPoolSnapshot> snap(new CAdamMinerPoolSnapshot());
    snap->blockHash = pindexTip ? pindexTip->GetBlockHash() : uint256();
    snap->nHeight = currentRefHeight;
    snap->nStateGen = curStateGen;
    snap->vPool.reserve(uniqueKeys.size());
    for (const auto& key : uniqueKeys) {
        snap->vPool.push_back(key);
    }
    snap->setMasternodeKeys = std::move(masternodeKeys);
    snap->setCoinLockKeys = std::move(coinLockKeys);
    snap->setBootstrapKeys = std::move(bootstrapKeys);
    snap->setMaturedKeys = std::move(maturedKeys);
    for (const auto& kv : poolBlsKeys) {
        if (kv.second.IsValid()) {
            snap->mapBlsToOwner.emplace(kv.second, kv.first);
        }
    }
    snap->mapPoolBlsKeys = std::move(poolBlsKeys);
    snap->nExplicitValidatorCount = nExplicitValidatorCount;
    snap->nFundedValidatorCount = nFundedValidatorCount;
    snap->nZeroCoinCount = nAdmittedZeroCoin;

    const size_t nNonMnMiners = (snap->vPool.size() >= snap->setMasternodeKeys.size())
        ? (snap->vPool.size() - snap->setMasternodeKeys.size())
        : 0;
    CAdamMinerPoolSnapshotCPtr resultSnap(snap);
    const Consensus::Params& consensus = Params().GetConsensus();
    const int minPoolFloor = pindexTip
        ? std::min(consensus.GetAdamThreshold(pindexTip->nHeight), Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD)
        : Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD;
    const int nNextHeight = pindexTip ? (pindexTip->nHeight + 1) : 0;
    const bool fEmergencyLivenessCacheable =
        (nNextHeight >= consensus.nAdamEmergencyLivenessHeight) &&
        (!resultSnap->setMasternodeKeys.empty() || nNonMnMiners > 0);
    if (fCanPopulatePoolCache && !fIncompleteScan && (nNonMnMiners >= (size_t)minPoolFloor || fEmergencyLivenessCacheable)) {
        TouchMinerPoolSnapshotLocked(pindexTip->GetBlockHash(), resultSnap);
    }
    return resultSnap;
}

std::vector<CPubKey> GetAdamMinerPool(int nHeight, const CCoinsViewCache* pView, std::set<CPubKey>* pMasternodeKeysOut, std::set<CPubKey>* pCoinLockKeysOut, size_t* pExplicitCountOut, size_t* pFundedCountOut, std::set<CPubKey>* pBootstrapKeysOut, std::set<CPubKey>* pMaturedKeysOut, std::map<CPubKey, CBLSPubKey>* pPoolBlsKeysOut, size_t* pZeroCoinCountOut, const CBlockIndex* pindexRef) {
    CAdamMinerPoolSnapshotCPtr snap = GetAdamMinerPoolSnapshot(nHeight, pView, pindexRef);
    if (pMasternodeKeysOut) {
        *pMasternodeKeysOut = snap->setMasternodeKeys;
    }
    if (pCoinLockKeysOut) {
        *pCoinLockKeysOut = snap->setCoinLockKeys;
    }
    if (pBootstrapKeysOut) {
        *pBootstrapKeysOut = snap->setBootstrapKeys;
    }
    if (pMaturedKeysOut) {
        *pMaturedKeysOut = snap->setMaturedKeys;
    }
    if (pPoolBlsKeysOut) {
        *pPoolBlsKeysOut = snap->mapPoolBlsKeys;
    }
    if (pExplicitCountOut) {
        *pExplicitCountOut = snap->nExplicitValidatorCount;
    }
    if (pFundedCountOut) {
        *pFundedCountOut = snap->nFundedValidatorCount;
    }
    if (pZeroCoinCountOut) {
        *pZeroCoinCountOut = snap->nZeroCoinCount;
    }
    return snap->vPool;
}

std::vector<CAdamValidatorPoolInfo> GetAdamMinerPoolDetailed(int nHeight) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    const CAdamMinerPoolSnapshotCPtr snap = GetAdamMinerPoolSnapshot(nHeight, nullptr);

    CBlockIndex* pindexTip = (nHeight == -1)
        ? chainActive.Tip()
        : ((nHeight >= 0 && nHeight <= chainActive.Height()) ? chainActive[nHeight] : chainActive.Tip());
    std::map<CPubKey, int64_t> mapBestFundedUnlock;
    std::map<CPubKey, int64_t> mapBestZeroCoinUnlock;

    if (pindexTip) {
        const int nTipHeight = pindexTip->nHeight;
        int nRegPeriod = 2880;
        if ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
            IsModelDActive(nTipHeight + 1)) {
            nRegPeriod = 100;
        }
        const int nZeroActivePeriod = GetZeroCoinRegPeriod(nTipHeight);
        const int nLimit = std::max(0, nTipHeight - nRegPeriod);
        CBlockIndex* pindex = pindexTip;
        for (int h = nTipHeight; h > nLimit && pindex; --h) {
            const std::vector<CCachedBlockRegEntry>* pEntries = FindBlockRegCacheLocked(pindex->GetBlockHash());
            if (pEntries) {
                for (const auto& entry : *pEntries) {
                    if (entry.lockTime >= LOCKTIME_THRESHOLD) continue;
                    if (entry.isCoinLock) {
                        if (entry.lockTime < pindex->nHeight + nRegPeriod) continue;
                        if (!pcoinsTip || !pcoinsTip->HaveCoin(entry.outpoint)) continue;
                        const int64_t nEffectiveExpiry = std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nRegPeriod);
                        mapBestFundedUnlock[entry.pubkey] = std::max(mapBestFundedUnlock[entry.pubkey], nEffectiveExpiry);
                    } else if (entry.nValue == 0) {
                        const int nRequiredPeriod = GetZeroCoinRegPeriod(pindex->nHeight);
                        if (entry.lockTime < pindex->nHeight + nRequiredPeriod) continue;
                        const int64_t nEffectiveExpiry = std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nZeroActivePeriod);
                        if (nTipHeight >= nEffectiveExpiry) continue;
                        mapBestZeroCoinUnlock[entry.pubkey] = std::max(mapBestZeroCoinUnlock[entry.pubkey], nEffectiveExpiry);
                    }
                }
            }
            pindex = pindex->pprev
                ? pindex->pprev
                : ((h > 1 && (h - 1) <= chainActive.Height()) ? chainActive[h - 1] : nullptr);
        }
    }

    std::vector<CAdamValidatorPoolInfo> result;
    result.reserve(snap->vPool.size());
    for (const CPubKey& pk : snap->vPool) {
        CAdamValidatorPoolInfo info;
        info.pubkey = pk;
        if (snap->setMasternodeKeys.count(pk)) {
            info.track = "masternode";
            info.nUnlockHeight = 0;
        } else if (snap->setCoinLockKeys.count(pk)) {
            info.track = "coin_lock";
            info.nUnlockHeight = mapBestFundedUnlock[pk];
        } else if (snap->setBootstrapKeys.count(pk)) {
            info.track = "bootstrap";
            info.nUnlockHeight = 0;
        } else if (mapBestZeroCoinUnlock.count(pk)) {
            info.track = "zerocoin_pow";
            info.nUnlockHeight = mapBestZeroCoinUnlock[pk];
        } else {
            info.track = "bootstrap";
            info.nUnlockHeight = 0;
        }
        result.push_back(std::move(info));
    }
    return result;
}

size_t GetFundedAdamMinerPoolCount(int nHeight, const CCoinsViewCache* pView) {
    size_t nFundedCount = 0;
    GetAdamMinerPool(nHeight, pView, nullptr, nullptr, nullptr, &nFundedCount);
    return nFundedCount;
}

int GetActiveMasternodePoolCount(int nHeight, const CCoinsViewCache* pView) {
    std::set<CPubKey> masternodeKeys;
    GetAdamMinerPool(nHeight, pView, &masternodeKeys, nullptr);
    return (int)masternodeKeys.size();
}
