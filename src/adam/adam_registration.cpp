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
#include "primitives/block.h"
#include "script/standard.h"
#include "sync.h"
#include "txdb.h"
#include "util.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <thread>

bool IsModelDActive(int nHeight) {
    return Params().GetConsensus().NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD);
}

bool IsAdamValidatorSplitActive(int nHeight) {
    if (nHeight <= 0) return false;
    return IsModelDActive(nHeight);
}

bool IsAdamDualTrackActive(int nHeight) {
    const Consensus::Params& consensus = Params().GetConsensus();
    return IsAdamActive(nHeight, consensus) && nHeight >= consensus.nAdamDualTrackHeight;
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

uint256 GetMinerPoWLimit(const std::string& networkId) {
    // Funded 10 KRISTA PoW-Lock solves 7-level recursive HashX11KVS (~2,200 H/s per desktop core):
    if (networkId == "main") {
        return uint256S("0001ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 15 zero bits (~32,768 X11KVS hashes, ~14.8s CPU)
    } else if (networkId == "test") {
        return uint256S("0007ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 13 zero bits (~8,192 X11KVS hashes, ~3.7s CPU)
    } else { // regtest
        return uint256S("00ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 8 zero bits (~256 X11KVS hashes, ~0.11s CPU)
    }
}

uint256 GetZeroCoinPoWLimit(const std::string& networkId) {
    // Zero-Coin PoW solves 7-level recursive HashX11KVS (~2,200 H/s per desktop core):
    if (networkId == "main") {
        return uint256S("0001ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"); // 15 zero bits (~32,768 X11KVS hashes, matches Funded PoW-Lock work)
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
    return Params().GetConsensus().NetworkUpgradeActive(evalHeight, Consensus::UPGRADE_ADAPTIVE_POW)
        ? ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3
        : ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2;
}

int GetBasePoWLeadingZeroBits(const std::string& networkId, bool fZeroCoin) {
    if (networkId == "main") {
        return 15;
    } else if (networkId == "test") {
        return fZeroCoin ? 12 : 13;
    }
    return 8;
}

int GetAdaptivePoWExtraBits(size_t nActiveTrackCount, bool fZeroCoin) {
    if (fZeroCoin) {
        if (nActiveTrackCount < 20) return 0;
        if (nActiveTrackCount < 40) return 1;
        if (nActiveTrackCount < 80) return 2;
        if (nActiveTrackCount < 160) return 3;
        return 4;
    }
    if (nActiveTrackCount < 30) return 0;
    if (nActiveTrackCount < 60) return 1;
    if (nActiveTrackCount < 120) return 2;
    if (nActiveTrackCount < 240) return 3;
    if (nActiveTrackCount < 480) return 4;
    return 5;
}

uint256 ComputeAdaptivePoWTarget(const std::string& networkId, size_t nActiveTrackCount, bool fZeroCoin) {
    const uint256 base = fZeroCoin ? GetZeroCoinPoWLimit(networkId) : GetMinerPoWLimit(networkId);
    const int extraBits = GetAdaptivePoWExtraBits(nActiveTrackCount, fZeroCoin);
    if (extraBits <= 0) {
        return base;
    }
    arith_uint256 target = UintToArith256(base);
    target >>= extraBits;
    return ArithToUint256(target);
}

static uint256 GetAdaptiveTrackPoWLimit(
    int nSpendHeight,
    const CBlockIndex* pindexChallenge,
    const CCoinsViewCache* pView,
    bool fZeroCoin,
    int* pExtraBitsOut,
    size_t* pActiveCountOut)
{
    if (pExtraBitsOut) *pExtraBitsOut = 0;
    if (pActiveCountOut) *pActiveCountOut = 0;

    const std::string& netId = Params().NetworkIDString();
    const uint256 baseTarget = fZeroCoin ? GetZeroCoinPoWLimit(netId) : GetMinerPoWLimit(netId);
    const int evalHeight = std::max(0, nSpendHeight);
    if (!pindexChallenge || !Params().GetConsensus().NetworkUpgradeActive(evalHeight, Consensus::UPGRADE_ADAPTIVE_POW)) {
        return baseTarget;
    }

    size_t nActiveCount = 0;
    if (fZeroCoin) {
        GetAdamMinerPool(pindexChallenge->nHeight, pView, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &nActiveCount);
    } else {
        std::set<CPubKey> fundedPoWKeys;
        GetAdamMinerPool(pindexChallenge->nHeight, pView, nullptr, nullptr, nullptr, nullptr, &fundedPoWKeys);
        nActiveCount = fundedPoWKeys.size();
    }

    const int extraBits = GetAdaptivePoWExtraBits(nActiveCount, fZeroCoin);
    if (pExtraBitsOut) *pExtraBitsOut = extraBits;
    if (pActiveCountOut) *pActiveCountOut = nActiveCount;
    return ComputeAdaptivePoWTarget(netId, nActiveCount, fZeroCoin);
}

uint256 GetAdaptiveMinerPoWLimit(int nSpendHeight, const CBlockIndex* pindexChallenge, const CCoinsViewCache* pView, int* pExtraBitsOut, size_t* pActiveCountOut) {
    return GetAdaptiveTrackPoWLimit(nSpendHeight, pindexChallenge, pView, false, pExtraBitsOut, pActiveCountOut);
}

uint256 GetAdaptiveZeroCoinPoWLimit(int nSpendHeight, const CBlockIndex* pindexChallenge, const CCoinsViewCache* pView, int* pExtraBitsOut, size_t* pActiveCountOut) {
    return GetAdaptiveTrackPoWLimit(nSpendHeight, pindexChallenge, pView, true, pExtraBitsOut, pActiveCountOut);
}

CAmount GetModelDValidatorSeatPayout(int nHeight) {
    if (nHeight < 2) {
        return 0;
    }
    const CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
    if (nBlockValActual <= 0) {
        return 0;
    }
    const CAmount nTreasurySplit = nBlockValActual * 7 / 100;
    const CAmount nNetBlockVal = nBlockValActual - nTreasurySplit;
    const CAmount nPartSplitTotal = nNetBlockVal * 60 / 100;
    return nPartSplitTotal / Consensus::Params::ADAM_MODELD_MINERS_COUNT;
}

CAdamTrackEstimate EstimateAdamTrackEconomy(size_t nActivePool, int nSeats, int nRefHeight, int64_t nTargetSpacingSecs) {
    CAdamTrackEstimate est;
    est.nSeats = std::max(0, nSeats);
    est.nActivePool = nActivePool;
    est.nSeatPayout = GetModelDValidatorSeatPayout(nRefHeight);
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
    stats.nActivationHeight = consensus.vUpgrades[Consensus::UPGRADE_ADAPTIVE_POW].nActivationHeight;
    stats.fAdaptiveActive = consensus.NetworkUpgradeActive(stats.nEvalHeight, Consensus::UPGRADE_ADAPTIVE_POW);

    std::set<CPubKey> mnKeys, coinLockKeys, fundedPoWKeys, bootstrapKeys;
    size_t nZeroActive = 0;
    std::vector<CPubKey> fullPool = GetAdamMinerPool(
        pindexTip ? pindexTip->nHeight : -1,
        nullptr,
        &mnKeys,
        &coinLockKeys,
        nullptr,
        nullptr,
        &fundedPoWKeys,
        &bootstrapKeys,
        nullptr,
        nullptr,
        &nZeroActive);

    stats.nMasternodeCount = mnKeys.size();
    stats.nCoinLockCount = coinLockKeys.size();
    stats.nFundedPoWCount = fundedPoWKeys.size();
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

    stats.nFundedPoWBaseBits = GetBasePoWLeadingZeroBits(netId, false);
    stats.nFundedPoWExtraBits = stats.fAdaptiveActive ? GetAdaptivePoWExtraBits(stats.nFundedPoWCount, false) : 0;
    stats.nFundedPoWBits = stats.nFundedPoWBaseBits + stats.nFundedPoWExtraBits;
    stats.nFundedPoWMultiplier = (stats.nFundedPoWExtraBits >= 0 && stats.nFundedPoWExtraBits < 63)
        ? (uint64_t{1} << stats.nFundedPoWExtraBits)
        : uint64_t{1};
    stats.fundedPoWTarget = stats.fAdaptiveActive
        ? ComputeAdaptivePoWTarget(netId, stats.nFundedPoWCount, false)
        : GetMinerPoWLimit(netId);
    stats.nFundedPoWChallengeWindow = 100;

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

void BuildMinerPoWRegistrationHeaderPrefix(const uint256& challenge, const CPubKey& pubkey, unsigned char outPrefix76[76], const CBLSPubKey& blsPubKey) {
    BuildRegistrationHeaderPrefix("KRPL", "POWLKv4", challenge, pubkey, outPrefix76, blsPubKey);
}

uint256 ComputeMinerPoWRegistrationHash(uint32_t nNonce, const uint256& challenge, const CPubKey& pubkey, const CBLSPubKey& blsPubKey) {
    unsigned char buf[80];
    BuildMinerPoWRegistrationHeaderPrefix(challenge, pubkey, buf, blsPubKey);
    WriteLE32(buf + 76, nNonce);
    return HashX11KVS(buf, buf + 80);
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
static std::map<uint256, std::vector<CPubKey>> mapMinerPoolCache;
static std::map<uint256, std::set<CPubKey>> mapMasternodePoolCache;
static std::map<uint256, std::set<CPubKey>> mapCoinLockPoolCache;
static std::map<uint256, std::set<CPubKey>> mapFundedPoWPoolCache;
static std::map<uint256, std::set<CPubKey>> mapBootstrapPoolCache;
static std::map<uint256, std::set<CPubKey>> mapMaturedPoolCache;
static std::map<uint256, std::map<CPubKey, CBLSPubKey>> mapPoolBlsCache;
static std::map<uint256, size_t> mapExplicitPoolCountCache;
static std::map<uint256, size_t> mapFundedPoolCountCache;
static std::map<uint256, size_t> mapZeroCoinPoolCountCache;
static std::map<uint256, std::vector<CCachedBlockRegEntry>> mapBlockRegCache;
static std::map<uint256, CPubKey> mapBootstrapBlockKeyCache;
static uint256 cachedGenesisHash;
static uint64_t cachedPoolStateGen = 0;

static void ClearMinerPoolMemoryCaches() {
    mapMinerPoolCache.clear();
    mapMasternodePoolCache.clear();
    mapCoinLockPoolCache.clear();
    mapFundedPoWPoolCache.clear();
    mapBootstrapPoolCache.clear();
    mapMaturedPoolCache.clear();
    mapPoolBlsCache.clear();
    mapExplicitPoolCountCache.clear();
    mapFundedPoolCountCache.clear();
    mapZeroCoinPoolCountCache.clear();
}

static void ExtractBlockMinerRegEntries(const CBlock& block, int nBlockHeight, std::vector<CCachedBlockRegEntry>& vecEntriesOut) {
    vecEntriesOut.clear();
    const uint256 powLimitTarget = GetMinerPoWLimit(Params().NetworkIDString());
    const uint256 zeroCoinTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());
    int nZeroCoinTxInBlock = 0;
    int nCoinLockTxInBlock = 0;
    int nPoWLockTxInBlock = 0;
    const bool fDualTrackRules = IsAdamDualTrackActive(nBlockHeight);
    std::map<CBLSPubKey, CPubKey> seenBlockBlsKeys;
    for (const auto& tx : block.vtx) {
        bool isZeroCoinTx = IsZeroCoinPoWTransaction(tx);
        if (isZeroCoinTx) {
            if (tx.vout.size() != 1 || nZeroCoinTxInBlock >= 1) continue;
            nZeroCoinTxInBlock++;
        }
        uint256 txid = tx.GetHash();
        int nCoinLockOutputsInTx = 0;
        int nPoWLockOutputsInTx = 0;
        for (size_t i = 0; i < tx.vout.size(); ++i) {
            const auto& vout = tx.vout[i];
            if (vout.scriptPubKey.size() < 60) continue;
            CPubKey pubkey;
            int64_t lockTime = 0;
            CKeyID pubkeyHash;
            CBLSPubKey blsPk;
            CBLSSignature blsPoP;

            if (MatchCoinLockRegistration(vout.scriptPubKey, pubkey, lockTime, pubkeyHash, &blsPk, &blsPoP)) {
                if (fDualTrackRules) {
                    if (nCoinLockOutputsInTx >= 1 || nCoinLockTxInBlock >= ADAM_MAX_COIN_LOCK_TX_PER_BLOCK) {
                        continue;
                    }
                }
                if (pubkey.GetID() != pubkeyHash) continue;
                if (vout.nValue < MINER_REGISTRATION_LOCK_AMOUNT) continue;
                if (!blsPk.IsValid() || !blsPoP.IsValid() || !blsPoP.VerifyPoP(blsPk)) continue;
                auto itBls = seenBlockBlsKeys.find(blsPk);
                if (itBls != seenBlockBlsKeys.end() && itBls->second != pubkey) continue;
                seenBlockBlsKeys.emplace(blsPk, pubkey);
                if (nCoinLockOutputsInTx == 0) {
                    nCoinLockTxInBlock++;
                }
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
                    if (fDualTrackRules) {
                        if (nPoWLockOutputsInTx >= 1 || (!isZeroCoinTx && nPoWLockTxInBlock >= ADAM_MAX_POW_LOCK_TX_PER_BLOCK)) {
                            continue;
                        }
                    }
                    if (pubkey.GetID() != pubkeyHash) continue;
                    if (nonce.size() != 4) continue;
                    if (!blsPk.IsValid() || !blsPoP.IsValid() || !blsPoP.VerifyPoP(blsPk)) continue;
                    auto itBls = seenBlockBlsKeys.find(blsPk);
                    if (itBls != seenBlockBlsKeys.end() && itBls->second != pubkey) continue;
                    seenBlockBlsKeys.emplace(blsPk, pubkey);
                    uint32_t nNonce = nonce[0] | (nonce[1] << 8) | (nonce[2] << 16) | (nonce[3] << 24);
                    if (vout.nValue == 0) {
                        if (!isZeroCoinTx) continue;
                        if (!pubkey.IsCompressed()) continue;
                        uint256 puzzleHash = ComputeZeroCoinRegistrationHash(nNonce, challenge, pubkey, blsPk);
                        if (puzzleHash > zeroCoinTarget) continue;
                    } else {
                        const CAmount minPoWLockVal = fDualTrackRules ? POW_LOCK_REGISTRATION_AMOUNT : 10000;
                        if (vout.nValue < minPoWLockVal) continue;
                        if (!pubkey.IsCompressed()) continue;
                        uint256 puzzleHash = ComputeMinerPoWRegistrationHash(nNonce, challenge, pubkey, blsPk);
                        if (puzzleHash > powLimitTarget) continue;
                    }
                    if (!isZeroCoinTx && nPoWLockOutputsInTx == 0) {
                        nPoWLockTxInBlock++;
                    }
                    nPoWLockOutputsInTx++;
                    CCachedBlockRegEntry entry;
                    entry.isCoinLock = false;
                    entry.outpoint = COutPoint(txid, i);
                    entry.nValue = vout.nValue;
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
    if (mapBlockRegCache.size() > 5000) {
        mapBlockRegCache.clear();
    }
    if (!mapBlockRegCache.count(blockHash)) {
        std::vector<CCachedBlockRegEntry> vecEntries;
        ExtractBlockMinerRegEntries(block, nHeight, vecEntries);
        mapBlockRegCache.emplace(blockHash, std::move(vecEntries));
    }
}

} // namespace AdamInternal

bool FlushAdamMinerRegCacheToDisk(const uint256& hashBestBlock) {
    if (!pblocktree || hashBestBlock.IsNull()) {
        return false;
    }
    CAdamBlockRegStateCache state;
    {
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
                }
                pBoot = pBoot->pprev
                    ? pBoot->pprev
                    : (pBoot->nHeight > 1 && (pBoot->nHeight - 1) <= chainActive.Height() ? chainActive[pBoot->nHeight - 1] : nullptr);
            }
        }

        state.vRecentBlockRegs.reserve(2880);
        for (int count = 0; pindexBest && count < 2880 && pindexBest->nHeight > 0; pindexBest = pindexBest->pprev, ++count) {
            const uint256 blkHash = pindexBest->GetBlockHash();
            auto it = mapBlockRegCache.find(blkHash);
            if (it != mapBlockRegCache.end()) {
                state.vRecentBlockRegs.emplace_back(blkHash, it->second);
            }
        }
    }
    return pblocktree->WriteAdamMinerRegCache(state);
}

void InitializeAdamMinerRegCache(bool fForceRescan) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    ClearMinerPoolMemoryCaches();
    mapBlockRegCache.clear();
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
                mapBlockRegCache.emplace(pair.first, std::move(pair.second));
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
                if (h >= nWindowStart && !mapBlockRegCache.count(blockHash)) {
                    std::vector<CCachedBlockRegEntry> vecEntries;
                    ExtractBlockMinerRegEntries(block, h, vecEntries);
                    mapBlockRegCache.emplace(blockHash, std::move(vecEntries));
                }
                fScannedMissingBootstrap = true;
            }
        }
    }

    for (int h = nDeltaStart; h <= nTipHeight; ++h) {
        CBlockIndex* pindex = chainActive[h];
        if (!pindex) continue;
        const uint256 blockHash = pindex->GetBlockHash();
        if (mapBlockRegCache.count(blockHash)) continue;
        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) continue;
        std::vector<CCachedBlockRegEntry> vecEntries;
        ExtractBlockMinerRegEntries(block, h, vecEntries);
        mapBlockRegCache.emplace(blockHash, std::move(vecEntries));
    }

    if (!fLoadedFromDB || nDeltaStart <= nTipHeight || fScannedMissingBootstrap) {
        FlushAdamMinerRegCacheToDisk(pindexTip->GetBlockHash());
    }
}

std::vector<CPubKey> GetAdamMinerPool(int nHeight, const CCoinsViewCache* pView, std::set<CPubKey>* pMasternodeKeysOut, std::set<CPubKey>* pCoinLockKeysOut, size_t* pExplicitCountOut, size_t* pFundedCountOut, std::set<CPubKey>* pFundedPoWKeysOut, std::set<CPubKey>* pBootstrapKeysOut, std::set<CPubKey>* pMaturedKeysOut, std::map<CPubKey, CBLSPubKey>* pPoolBlsKeysOut, size_t* pZeroCoinCountOut) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    const CCoinsViewCache* coinsView = pView ? pView : pcoinsTip;
    const uint64_t curStateGen = g_nAdamStateGen.load();
    if (cachedPoolStateGen != curStateGen) {
        ClearMinerPoolMemoryCaches();
        cachedPoolStateGen = curStateGen;
    }
    if (mapMinerPoolCache.size() > 500) {
        ClearMinerPoolMemoryCaches();
    }
    if (mapBlockRegCache.size() > 5000) {
        mapBlockRegCache.clear();
    }
    CBlockIndex* pindexTip = nullptr;
    if (pView && !pView->GetBestBlock().IsNull()) {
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

    if (fCanLookupPoolCache && mapMinerPoolCache.count(pindexTip->GetBlockHash())) {
        const uint256& cacheHash = pindexTip->GetBlockHash();
        if (pMasternodeKeysOut) {
            *pMasternodeKeysOut = mapMasternodePoolCache[cacheHash];
        }
        if (pCoinLockKeysOut) {
            *pCoinLockKeysOut = mapCoinLockPoolCache[cacheHash];
        }
        if (pFundedPoWKeysOut) {
            *pFundedPoWKeysOut = mapFundedPoWPoolCache[cacheHash];
        }
        if (pBootstrapKeysOut) {
            *pBootstrapKeysOut = mapBootstrapPoolCache[cacheHash];
        }
        if (pMaturedKeysOut) {
            *pMaturedKeysOut = mapMaturedPoolCache[cacheHash];
        }
        if (pPoolBlsKeysOut) {
            *pPoolBlsKeysOut = mapPoolBlsCache[cacheHash];
        }
        if (pExplicitCountOut) {
            *pExplicitCountOut = mapExplicitPoolCountCache[cacheHash];
        }
        if (pFundedCountOut) {
            *pFundedCountOut = mapFundedPoolCountCache[cacheHash];
        }
        if (pZeroCoinCountOut) {
            *pZeroCoinCountOut = mapZeroCoinPoolCountCache[cacheHash];
        }
        return mapMinerPoolCache[cacheHash];
    }

    std::set<CPubKey> uniqueKeys;
    std::set<CPubKey> masternodeKeys;
    std::set<CPubKey> coinLockKeys;
    std::set<CPubKey> fundedPoWKeys;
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

    if (deterministicMNManager) {
        const dip3::CDeterministicMNList mnList = pindexTip
            ? deterministicMNManager->GetListForBlock(pindexTip)
            : deterministicMNManager->GetListAtChainTip();
        for (const auto& dmn : mnList.GetValidMNs()) {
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
    }

    std::set<CPubKey> zeroCoinKeys;
    std::vector<CPubKey> zeroCoinKeysOrdered;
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
            // under active BIP65 with lockTime > pindexTip->nHeight, the output could not have been spent at pindexTip.
            if (fViewAheadOfTip && entry.lockTime > pindexTip->nHeight && entry.lockTime < LOCKTIME_THRESHOLD &&
                Params().GetConsensus().NetworkUpgradeActive(nConfirmedHeight, Consensus::UPGRADE_BIP65)) {
                return true;
            }
            return false;
        };

        for (int h = nTipHeight; h > nLimit; --h) {
            CBlockIndex* pindex = (pindexTip && (pindexTip->pprev || h == nTipHeight))
                                      ? pindexTip->GetAncestor(h)
                                      : (h <= chainActive.Height() ? chainActive[h] : nullptr);
            if (!pindex) continue;

            const uint256 blockHash = pindex->GetBlockHash();
            auto cacheIt = mapBlockRegCache.find(blockHash);
            if (cacheIt == mapBlockRegCache.end()) {
                std::vector<CCachedBlockRegEntry> vecEntries;
                CBlock block;
                if (ReadBlockFromDisk(block, pindex)) {
                    ExtractBlockMinerRegEntries(block, pindex->nHeight, vecEntries);
                }
                cacheIt = mapBlockRegCache.emplace(blockHash, std::move(vecEntries)).first;
            }

            for (const auto& entry : cacheIt->second) {
                if (entry.lockTime >= LOCKTIME_THRESHOLD) continue;
                if (!entry.blsPubKey.IsValid()) continue;
                if (entry.isCoinLock) {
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
                } else {
                    const bool isZeroCoinEntry = (entry.nValue == 0);
                    const int nRequiredPeriod = isZeroCoinEntry
                        ? GetZeroCoinRegPeriod(pindex->nHeight)
                        : nRegPeriod;
                    if (entry.lockTime < pindex->nHeight + nRequiredPeriod) continue;

                    if (isZeroCoinEntry) {
                        const int64_t nEffectiveExpiry = std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nZeroActivePeriod);
                        if (nTipHeight >= nEffectiveExpiry) continue;
                    }

                    const int nMaxChallengeAge = isZeroCoinEntry
                        ? GetZeroCoinChallengeWindow(pindex->nHeight)
                        : 100;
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

                    if (entry.nValue > 0) {
                        const CAmount minPoWLockVal = IsAdamDualTrackActive(pindex->nHeight) ? POW_LOCK_REGISTRATION_AMOUNT : 10000;
                        if (entry.nValue < minPoWLockVal || !hasCoinAtRefTip(entry, pindex->nHeight)) continue;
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
                        fundedPoWKeys.insert(entry.pubkey);
                        fundedValidatorKeys.insert(entry.pubkey);
                        auto itLatest = mapFundedLatestBls.find(entry.pubkey);
                        if (itLatest == mapFundedLatestBls.end()) {
                            mapFundedLatestBls.emplace(entry.pubkey, entry.blsPubKey);
                            mapFundedEarliestHeight[entry.pubkey] = pindex->nHeight;
                        } else if (itLatest->second == entry.blsPubKey) {
                            mapFundedEarliestHeight[entry.pubkey] = std::min(mapFundedEarliestHeight[entry.pubkey], pindex->nHeight);
                        }
                    } else {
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
                        if (zeroCoinKeys.insert(entry.pubkey).second && zeroCoinKeysOrdered.size() < maxZeroCoinOrdered) {
                            zeroCoinKeysOrdered.push_back(entry.pubkey);
                        }
                    }

                    if (pindexTip) {
                        const int64_t effectiveLockEnd = isZeroCoinEntry
                            ? std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nZeroActivePeriod)
                            : entry.lockTime;
                        int64_t remaining = effectiveLockEnd - pindexTip->nHeight;
                        const bool shouldWarn = isZeroCoinEntry
                            ? (remaining > 0 && (remaining == 24 || remaining == 10 || remaining == 5))
                            : (remaining > 0 && (remaining == 240 || remaining == 100 || remaining == 20 || remaining == 5));
                        if (shouldWarn) {
                            static std::set<std::pair<CKeyID, int64_t>> setWarnedPoWLock;
                            std::pair<CKeyID, int64_t> warnKey = std::make_pair(entry.pubkey.GetID(), remaining);
                            if (!setWarnedPoWLock.count(warnKey)) {
                                setWarnedPoWLock.insert(warnKey);
                                LogPrintf("ADAM WARNING: %s miner registration for key %s is expiring in %d blocks (~%d minutes). Please renew!\n",
                                          isZeroCoinEntry ? "Zero-Coin PoW" : "PoW-Lock",
                                          entry.pubkey.GetID().ToString(), remaining, std::max<int64_t>(1, remaining * 30 / 60));
                            }
                        }
                    }
                }
            }
        }
    }

    for (const auto& k : masternodeKeys) {
        fundedPoWKeys.erase(k);
    }
    for (const auto& k : coinLockKeys) {
        fundedPoWKeys.erase(k);
    }
    for (const auto& k : coinLockKeys) {
        if (!masternodeKeys.count(k)) {
            auto itH = mapFundedEarliestHeight.find(k);
            if (itH != mapFundedEarliestHeight.end() && (currentRefHeight + 1 - itH->second) >= ADAM_VRF_KEY_MATURITY) {
                maturedKeys.insert(k);
            }
        }
    }
    for (const auto& k : fundedPoWKeys) {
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
        if (uniqueKeys.size() < maxBootstrapPoolSize) {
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
                    if (uniqueKeys.size() >= maxBootstrapPoolSize) break;
                    if (uniqueKeys.insert(k).second) {
                        bootstrapKeys.insert(k);
                    }
                }
            }
        }
    };

    // 1. Preserve Block 1..199 real Classic PoW coinbase miners FIRST so Zero-Coin Sybil registrations cannot starve them out.
    // 2. Admit newest distinct Zero-Coin PoW keys (up to MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS) while nFundedValidatorCount < 13,
    //    OR always when IsAdamOpenEntryActive(currentRefHeight + 1) is active (1 permanent Open-Entry seat for 0-KRISTA newcomers).
    populateBootstrapCoinbaseKeys();
    size_t nAdmittedZeroCoin = 0;
    const bool fOpenEntry = Params().GetConsensus().IsAdamOpenEntryActive(currentRefHeight + 1);
    if (fOpenEntry || nFundedValidatorCount < maxBootstrapPoolSize) {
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
    }
    const size_t nExplicitValidatorCount = uniqueKeys.size() - bootstrapKeys.size();

    if (pMasternodeKeysOut) {
        *pMasternodeKeysOut = masternodeKeys;
    }
    if (pCoinLockKeysOut) {
        *pCoinLockKeysOut = coinLockKeys;
    }
    if (pFundedPoWKeysOut) {
        *pFundedPoWKeysOut = fundedPoWKeys;
    }
    if (pBootstrapKeysOut) {
        *pBootstrapKeysOut = bootstrapKeys;
    }
    if (pMaturedKeysOut) {
        *pMaturedKeysOut = maturedKeys;
    }
    if (pPoolBlsKeysOut) {
        *pPoolBlsKeysOut = poolBlsKeys;
    }
    if (pExplicitCountOut) {
        *pExplicitCountOut = nExplicitValidatorCount;
    }
    if (pFundedCountOut) {
        *pFundedCountOut = nFundedValidatorCount;
    }
    if (pZeroCoinCountOut) {
        *pZeroCoinCountOut = nAdmittedZeroCoin;
    }

    std::vector<CPubKey> resultPool;
    for (const auto& key : uniqueKeys) {
        resultPool.push_back(key);
    }
    if (fCanPopulatePoolCache && resultPool.size() >= (size_t)Params().GetConsensus().GetAdamThreshold(pindexTip->nHeight)) {
        const uint256& cacheHash = pindexTip->GetBlockHash();
        mapMinerPoolCache[cacheHash] = resultPool;
        mapMasternodePoolCache[cacheHash] = masternodeKeys;
        mapCoinLockPoolCache[cacheHash] = coinLockKeys;
        mapFundedPoWPoolCache[cacheHash] = fundedPoWKeys;
        mapBootstrapPoolCache[cacheHash] = bootstrapKeys;
        mapMaturedPoolCache[cacheHash] = maturedKeys;
        mapPoolBlsCache[cacheHash] = poolBlsKeys;
        mapExplicitPoolCountCache[cacheHash] = nExplicitValidatorCount;
        mapFundedPoolCountCache[cacheHash] = nFundedValidatorCount;
        mapZeroCoinPoolCountCache[cacheHash] = nAdmittedZeroCoin;
    }
    return resultPool;
}

std::vector<CAdamValidatorPoolInfo> GetAdamMinerPoolDetailed(int nHeight) {
    LOCK(cs_main);
    LOCK(cs_miner_pool_cache);
    std::set<CPubKey> mnKeys;
    std::set<CPubKey> coinLockKeys;
    std::set<CPubKey> fundedPoWKeys;
    std::set<CPubKey> bootstrapKeys;
    std::vector<CPubKey> pool = GetAdamMinerPool(nHeight, nullptr, &mnKeys, &coinLockKeys, nullptr, nullptr, &fundedPoWKeys, &bootstrapKeys);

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
        for (int h = nTipHeight; h > nLimit; --h) {
            CBlockIndex* pindex = pindexTip->GetAncestor(h);
            if (!pindex) continue;
            auto cacheIt = mapBlockRegCache.find(pindex->GetBlockHash());
            if (cacheIt == mapBlockRegCache.end()) continue;
            for (const auto& entry : cacheIt->second) {
                if (entry.lockTime >= LOCKTIME_THRESHOLD) continue;
                if (entry.isCoinLock) {
                    if (entry.lockTime < pindex->nHeight + nRegPeriod) continue;
                    if (!pcoinsTip || !pcoinsTip->HaveCoin(entry.outpoint)) continue;
                    mapBestFundedUnlock[entry.pubkey] = std::max(mapBestFundedUnlock[entry.pubkey], entry.lockTime);
                } else if (entry.nValue > 0) {
                    if (entry.lockTime < pindex->nHeight + nRegPeriod) continue;
                    const CAmount minPoWLockVal = IsAdamDualTrackActive(pindex->nHeight) ? POW_LOCK_REGISTRATION_AMOUNT : 10000;
                    if (entry.nValue < minPoWLockVal || !pcoinsTip || !pcoinsTip->HaveCoin(entry.outpoint)) continue;
                    mapBestFundedUnlock[entry.pubkey] = std::max(mapBestFundedUnlock[entry.pubkey], entry.lockTime);
                } else {
                    const int nRequiredPeriod = GetZeroCoinRegPeriod(pindex->nHeight);
                    if (entry.lockTime < pindex->nHeight + nRequiredPeriod) continue;
                    const int64_t nEffectiveExpiry = std::min<int64_t>(entry.lockTime, (int64_t)pindex->nHeight + nZeroActivePeriod);
                    if (nTipHeight >= nEffectiveExpiry) continue;
                    mapBestZeroCoinUnlock[entry.pubkey] = std::max(mapBestZeroCoinUnlock[entry.pubkey], nEffectiveExpiry);
                }
            }
        }
    }

    std::vector<CAdamValidatorPoolInfo> result;
    result.reserve(pool.size());
    for (const CPubKey& pk : pool) {
        CAdamValidatorPoolInfo info;
        info.pubkey = pk;
        if (mnKeys.count(pk)) {
            info.track = "masternode";
            info.nUnlockHeight = 0;
        } else if (coinLockKeys.count(pk)) {
            info.track = "coin_lock";
            info.nUnlockHeight = mapBestFundedUnlock[pk];
        } else if (fundedPoWKeys.count(pk)) {
            info.track = "pow_lock";
            info.nUnlockHeight = mapBestFundedUnlock[pk];
        } else if (bootstrapKeys.count(pk)) {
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
