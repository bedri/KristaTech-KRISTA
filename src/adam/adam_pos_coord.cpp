// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "chainparams.h"
#include "consensus/adam_state_machine.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "hash.h"
#include "init.h"
#include "kernel.h"
#include "keystore.h"
#include "llmq_messages.h"
#include "main.h"
#include "miner.h"
#include "net.h"
#include "netmessagemaker.h"
#include "primitives/block.h"
#include "protocol.h"
#include "script/standard.h"
#include "sync.h"
#include "timedata.h"
#include "util.h"
#include "utilmoneystr.h"
#include "utiltime.h"

#include <algorithm>
#include <boost/thread.hpp>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

RecursiveMutex cs_pos_coord_sigs;
std::map<uint256, CPoSCoordSigEntry> mapPoSCoordSigs;
std::map<uint256, CSeenPoSCoordReqEntry> mapSeenPoSCoordReqs;

void RecordPoSCoordSigLocked(const uint256& reqHash, const CPoSCoordSigEntry& entry)
{
    AssertLockHeld(cs_pos_coord_sigs);
    static std::deque<uint256> dequePoSCoordSigOrder;
    const bool fNew = (mapPoSCoordSigs.count(reqHash) == 0);
    while (fNew && mapPoSCoordSigs.size() > 1000) {
        uint256 evictHash;
        bool fHaveEvict = false;
        while (!dequePoSCoordSigOrder.empty()) {
            uint256 cand = dequePoSCoordSigOrder.front();
            dequePoSCoordSigOrder.pop_front();
            if (cand != reqHash && mapPoSCoordSigs.count(cand) > 0) {
                evictHash = cand;
                fHaveEvict = true;
                break;
            }
        }
        if (!fHaveEvict) {
            auto itEvict = mapPoSCoordSigs.begin();
            if (itEvict != mapPoSCoordSigs.end() && itEvict->first == reqHash) {
                ++itEvict;
            }
            if (itEvict == mapPoSCoordSigs.end()) {
                break;
            }
            evictHash = itEvict->first;
        }
        mapPoSCoordSigs.erase(evictHash);
    }
    if (fNew) {
        dequePoSCoordSigOrder.push_back(reqHash);
    }
    mapPoSCoordSigs[reqHash] = entry;
}

bool RecordSeenPoSCoordReq(const uint256& reqHash, const CPubKey& targetCoordinator, const CBlockHeader& draftHeader, const uint256& adamSeed)
{
    LOCK(cs_pos_coord_sigs);
    if (mapSeenPoSCoordReqs.count(reqHash) > 0) {
        return false;
    }
    if (mapSeenPoSCoordReqs.size() >= 1000) {
        auto itOldest = mapSeenPoSCoordReqs.begin();
        for (auto it = mapSeenPoSCoordReqs.begin(); it != mapSeenPoSCoordReqs.end(); ++it) {
            if (it->second.nTime < itOldest->second.nTime) {
                itOldest = it;
            }
        }
        if (itOldest != mapSeenPoSCoordReqs.end()) {
            mapSeenPoSCoordReqs.erase(itOldest);
        }
    }
    CBlockHeader cleanHeader = draftHeader;
    cleanHeader.vAdamVRFProof.clear();
    cleanHeader.vAdamCoordinatorSig.clear();
    cleanHeader.vQuorumSig.clear();
    CSeenPoSCoordReqEntry entry;
    entry.targetCoordinator = targetCoordinator;
    entry.draftHeader = std::move(cleanHeader);
    entry.adamSeed = adamSeed;
    entry.nTime = GetTime();
    mapSeenPoSCoordReqs[reqHash] = std::move(entry);
    return true;
}

uint256 ComputePoSCoordRequestHash(const CBlock& block, const CPubKey& targetCoordinator)
{
    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    static const std::string strDomain = "KRISTA_POS_COORD_REQ_V1";
    ss << strDomain;
    ss << block.nVersion;
    ss << block.hashPrevBlock;
    ss << block.hashMerkleRoot;
    ss << block.nTime;
    ss << block.nBits;
    ss << block.nNonce;
    ss << block.vAdamMiners;
    ss << block.vAdamSolutions;
    ss << block.vtx;
    ss << targetCoordinator;
    return ss.GetHash();
}

bool SignPoSCoordRequest(const CBlock& block, const uint256& reqHash, const CKeyStore& keystore, std::vector<unsigned char>& vchSigOut, int /*nHeight*/)
{
    vchSigOut.clear();
    if (!block.IsProofOfStake() || block.vtx.size() < 2 || block.vtx[1].vout.size() < 2) {
        return false;
    }
    CKeyID keyID;
    if (!block.vtx[1].vout[1].GetKeyIDFromUTXO(keyID)) {
        return false;
    }
    CKey key;
    if (!keystore.GetKey(keyID, key) || !key.IsValid()) {
        return false;
    }
    CBLSSecretKey blsKey = DeriveBLSFromCKey(key);
    if (!blsKey.IsValid()) {
        return false;
    }
    const std::string& dst = GetBLSDomainTag(BLSDomain::POS_COORD_REQ);
    return SignBLSWithECDSAFallback(reqHash, key, blsKey, vchSigOut, dst);
}

bool VerifyPoSCoordRequestAuth(const CBlock& block, const uint256& reqHash, const std::vector<unsigned char>& vchSig, bool enableP2PKH, int /*nHeight*/)
{
    if (vchSig.empty() || vchSig.size() > 512 || !HasExactBLSSignedDataEncoding(vchSig)) {
        return false;
    }
    if (!block.IsProofOfStake() || block.vtx.size() < 2 || block.vtx[1].vin.empty() || block.vtx[1].vout.size() < 2) {
        return false;
    }
    txnouttype whichType;
    std::vector<std::vector<unsigned char>> vSolutions;
    const CTxOut& txout = block.vtx[1].vout[1];
    if (!Solver(txout.scriptPubKey, whichType, vSolutions)) {
        return false;
    }
    CPubKey pubkey;
    if (whichType == TX_PUBKEY) {
        pubkey = CPubKey(vSolutions[0]);
    } else if (whichType == TX_PUBKEYHASH || whichType == TX_CLTV_TIMELOCK) {
        if (!enableP2PKH) {
            return false;
        }
        const CScript& scriptSig = block.vtx[1].vin[0].scriptSig;
        CScript::const_iterator pc = scriptSig.begin();
        opcodetype op1, op2;
        std::vector<unsigned char> vchSigIn, vchPubKeyIn;
        if (!scriptSig.GetOp(pc, op1, vchSigIn) || vchSigIn.empty() ||
            !scriptSig.GetOp(pc, op2, vchPubKeyIn) || vchPubKeyIn.empty()) {
            return false;
        }
        pubkey = CPubKey(vchPubKeyIn);
        if (!pubkey.IsValid() || pubkey.GetID() != CKeyID(uint160(vSolutions[0]))) {
            return false;
        }
    } else {
        return false;
    }
    if (!pubkey.IsValid()) {
        return false;
    }
    return VerifyBLSWithECDSAFallback(reqHash, pubkey, vchSig,
                                      GetBLSDomainTag(BLSDomain::POS_COORD_REQ),
                                      MakeActiveChainPinPredicate());
}

namespace {

using AuctionSlotKey = std::pair<uint256, CPubKey>;

struct CPoSCoordAuctionCandidate {
    CBlock draftBlock;
    uint256 reqHash;
    CPoSKernelScore score;
    int64_t nReceivedMs{0};
    bool fIsLocal{false};
};

struct CPoSCoordAuctionSlot {
    uint256 parentHash;
    CPubKey targetCoordinator;
    uint256 adamSeed;
    int nProposalHeight{0};
    CKey coordKey;
    CBLSSecretKey blsKey;
    bool fOpOnly{false};
    int64_t nCreatedMs{0};
    int64_t nDeadlineMs{0};
    int64_t nBestBlockTime{0};
    bool fHasLocalCandidate{false};
    uint256 localReqHash;
    std::unique_ptr<RemoteCoordinatorProposalGuard> slotGuard;
    std::vector<CPoSCoordAuctionCandidate> vCandidates;

    ~CPoSCoordAuctionSlot()
    {
        coordKey = CKey();
        blsKey.Reset();
    }
};

struct CLocalAuctionResult {
    uint256 reqHash;
    bool fReady{false};
    bool fLocalWon{false};
    int64_t nTimestampMs{0};
    std::vector<unsigned char> vAdamVRFProof;
    std::vector<unsigned char> vAdamCoordinatorSig;
};

static constexpr size_t MAX_OPEN_POS_COORD_AUCTIONS = 16;
static constexpr size_t MAX_LOCAL_AUCTION_RESULTS = 64;
static constexpr size_t MAX_FINALIZED_POS_AUCTIONS = 256;
static constexpr int64_t FINALIZED_AUCTION_RETENTION_MS =
    Consensus::AdamStateMachine::FALLBACK_COORDINATOR_SLOT_SECS * 1000LL;

std::atomic<int64_t> g_nPosCoordAuctionWindowOverrideMs{-1};
std::mutex cs_pos_coord_auction;
std::condition_variable cv_pos_coord_auction;
std::map<AuctionSlotKey, std::unique_ptr<CPoSCoordAuctionSlot>> mapOpenPoSCoordAuctions;
std::map<AuctionSlotKey, CLocalAuctionResult> mapLocalAuctionResults;
std::map<AuctionSlotKey, int64_t> mapFinalizedPoSAuctions;

int64_t ComputePoSCoordAuctionDeadlineMs(int64_t nBlockTimeSec, int64_t nNowMs, int64_t nWindowMs)
{
    const int64_t nSlotStartMs = (nBlockTimeSec - GetTimeOffset()) * 1000LL;
    const int64_t nCappedSlotStartMs = std::min(nSlotStartMs, nNowMs + POS_COORD_AUCTION_SLOT_ANCHOR_CAP_MS);
    return std::max(nNowMs, nCappedSlotStartMs) + nWindowMs;
}

void PruneLocalAuctionResultsLocked(const uint256& keepParentHash, int64_t nNowMs)
{
    for (auto it = mapLocalAuctionResults.begin(); it != mapLocalAuctionResults.end(); ) {
        if (it->first.first != keepParentHash && (nNowMs - it->second.nTimestampMs) > 60000) {
            it = mapLocalAuctionResults.erase(it);
        } else {
            ++it;
        }
    }
    while (mapLocalAuctionResults.size() > MAX_LOCAL_AUCTION_RESULTS) {
        auto oldestIt = mapLocalAuctionResults.end();
        for (auto it = mapLocalAuctionResults.begin(); it != mapLocalAuctionResults.end(); ++it) {
            if (it->first.first == keepParentHash) continue;
            if (oldestIt == mapLocalAuctionResults.end() || it->second.nTimestampMs < oldestIt->second.nTimestampMs) {
                oldestIt = it;
            }
        }
        if (oldestIt == mapLocalAuctionResults.end()) {
            oldestIt = mapLocalAuctionResults.begin();
        }
        mapLocalAuctionResults.erase(oldestIt);
    }
}

void PruneFinalizedAuctionsLocked(int64_t nNowMs)
{
    for (auto it = mapFinalizedPoSAuctions.begin(); it != mapFinalizedPoSAuctions.end(); ) {
        if ((nNowMs - it->second) >= FINALIZED_AUCTION_RETENTION_MS) {
            it = mapFinalizedPoSAuctions.erase(it);
        } else {
            ++it;
        }
    }
    while (mapFinalizedPoSAuctions.size() > MAX_FINALIZED_POS_AUCTIONS) {
        auto oldestIt = mapFinalizedPoSAuctions.begin();
        for (auto it = mapFinalizedPoSAuctions.begin(); it != mapFinalizedPoSAuctions.end(); ++it) {
            if (it->second < oldestIt->second) {
                oldestIt = it;
            }
        }
        mapFinalizedPoSAuctions.erase(oldestIt);
    }
}

void RecordLocalAuctionOutcome(
    const AuctionSlotKey& key,
    const uint256& reqHash,
    bool fWon,
    int64_t nNowMs,
    std::vector<unsigned char> vrfProof,
    std::vector<unsigned char> coordSig)
{
    {
        std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
        PruneLocalAuctionResultsLocked(key.first, nNowMs);
        CLocalAuctionResult res;
        res.reqHash = reqHash;
        res.fReady = true;
        res.fLocalWon = fWon;
        res.nTimestampMs = nNowMs;
        if (fWon) {
            res.vAdamVRFProof = std::move(vrfProof);
            res.vAdamCoordinatorSig = std::move(coordSig);
        }
        mapLocalAuctionResults[key] = std::move(res);
    }
    cv_pos_coord_auction.notify_all();
}

} // namespace

int64_t GetPoSCoordAuctionWindowMs()
{
    const int64_t nOverride = g_nPosCoordAuctionWindowOverrideMs.load(std::memory_order_relaxed);
    if (nOverride >= 0) {
        return std::min<int64_t>(nOverride, MAX_POS_COORD_AUCTION_WINDOW_MS);
    }
    if (Params().IsRegTestNet()) {
        return std::max<int64_t>(0, std::min<int64_t>(GetArg("-poscoordauctionms", 0), MAX_POS_COORD_AUCTION_WINDOW_MS));
    }
    return std::max<int64_t>(0, std::min<int64_t>(GetArg("-poscoordauctionms", DEFAULT_POS_COORD_AUCTION_WINDOW_MS), MAX_POS_COORD_AUCTION_WINDOW_MS));
}

void SetPoSCoordAuctionWindowOverrideForTest(int64_t nMs)
{
    g_nPosCoordAuctionWindowOverrideMs.store(nMs, std::memory_order_relaxed);
}

void ResetPoSCoordAuctionForTest()
{
    std::vector<std::unique_ptr<CPoSCoordAuctionSlot>> vClearedSlots;
    {
        std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
        for (auto& kv : mapOpenPoSCoordAuctions) {
            vClearedSlots.push_back(std::move(kv.second));
        }
        mapOpenPoSCoordAuctions.clear();
        mapLocalAuctionResults.clear();
        mapFinalizedPoSAuctions.clear();
    }
    cv_pos_coord_auction.notify_all();
    vClearedSlots.clear();
}

bool HasOpenPoSCoordAuction(const uint256& parentHash, const CPubKey& targetCoordinator)
{
    std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
    return mapOpenPoSCoordAuctions.count(AuctionSlotKey(parentHash, targetCoordinator)) > 0;
}

bool HasLocalCandidateInPoSCoordAuction(const uint256& parentHash, const CPubKey& targetCoordinator)
{
    std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
    auto it = mapOpenPoSCoordAuctions.find(AuctionSlotKey(parentHash, targetCoordinator));
    return it != mapOpenPoSCoordAuctions.end() && it->second && it->second->fHasLocalCandidate;
}

bool SubmitPoSCoordAuctionCandidate(
    const CBlock& draftBlock,
    const uint256& reqHash,
    const CPubKey& targetCoordinator,
    const uint256& adamSeed,
    int nProposalHeight,
    const CKey& coordKey,
    const CBLSSecretKey& blsKey,
    bool fOpOnly,
    const CPoSKernelScore& score,
    bool fIsLocal,
    int64_t nNowMsOverride)
{
    const int64_t nWindowMs = GetPoSCoordAuctionWindowMs();
    if (nWindowMs <= 0 || !draftBlock.IsProofOfStake() || !targetCoordinator.IsValid() ||
        reqHash.IsNull() || !blsKey.IsValid() || score.nStakeWeight <= 0) {
        return false;
    }

    const int64_t nNowMs = (nNowMsOverride >= 0) ? nNowMsOverride : GetTimeMillis();
    const AuctionSlotKey key(draftBlock.hashPrevBlock, targetCoordinator);
    std::unique_ptr<CPoSCoordAuctionSlot> evictedSlot;

    {
        std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
        PruneFinalizedAuctionsLocked(nNowMs);

        auto itFin = mapFinalizedPoSAuctions.find(key);
        if (itFin != mapFinalizedPoSAuctions.end() && (nNowMs - itFin->second) < FINALIZED_AUCTION_RETENTION_MS) {
            return false;
        }

        auto itOpen = mapOpenPoSCoordAuctions.find(key);
        CPoSCoordAuctionSlot* pSlot = nullptr;
        bool isNewSlot = false;

        if (itOpen == mapOpenPoSCoordAuctions.end()) {
            // Check and prune capacity before acquiring a new proposal slot guard
            if (mapOpenPoSCoordAuctions.size() >= MAX_OPEN_POS_COORD_AUCTIONS) {
                auto oldestIt = mapOpenPoSCoordAuctions.begin();
                for (auto it = mapOpenPoSCoordAuctions.begin(); it != mapOpenPoSCoordAuctions.end(); ++it) {
                    if (it->second->nDeadlineMs < oldestIt->second->nDeadlineMs) {
                        oldestIt = it;
                    }
                }
                if (oldestIt != mapOpenPoSCoordAuctions.end()) {
                    evictedSlot = std::move(oldestIt->second);
                    mapOpenPoSCoordAuctions.erase(oldestIt);
                }
            }

            std::unique_ptr<RemoteCoordinatorProposalGuard> guard(new RemoteCoordinatorProposalGuard());
            // Lock order: cs_pos_coord_auction -> cs_active_proposal (never reversed)
            if (!guard->Acquire(draftBlock.hashPrevBlock, targetCoordinator, uint256())) {
                if (evictedSlot && evictedSlot->fHasLocalCandidate) {
                    PruneLocalAuctionResultsLocked(draftBlock.hashPrevBlock, nNowMs);
                    mapLocalAuctionResults[AuctionSlotKey(evictedSlot->parentHash, evictedSlot->targetCoordinator)] =
                        CLocalAuctionResult{evictedSlot->localReqHash, true, false, nNowMs, {}, {}};
                }
                return false;
            }

            std::unique_ptr<CPoSCoordAuctionSlot> newSlot(new CPoSCoordAuctionSlot());
            newSlot->parentHash = draftBlock.hashPrevBlock;
            newSlot->targetCoordinator = targetCoordinator;
            newSlot->adamSeed = adamSeed;
            newSlot->nProposalHeight = nProposalHeight;
            newSlot->coordKey = coordKey;
            newSlot->blsKey = blsKey;
            newSlot->fOpOnly = fOpOnly;
            newSlot->slotGuard = std::move(guard);
            pSlot = newSlot.get();
            mapOpenPoSCoordAuctions[key] = std::move(newSlot);
            isNewSlot = true;
        } else {
            pSlot = itOpen->second.get();
            if (!pSlot) {
                return false;
            }
            if (nNowMs >= pSlot->nDeadlineMs) {
                return false;
            }
            if (fIsLocal && pSlot->fHasLocalCandidate) {
                return false;
            }
        }

        const int64_t nCandDeadlineMs = ComputePoSCoordAuctionDeadlineMs(score.nTime, nNowMs, nWindowMs);
        if (isNewSlot) {
            pSlot->nCreatedMs = nNowMs;
            pSlot->nBestBlockTime = score.nTime;
            pSlot->nDeadlineMs = nCandDeadlineMs;
        } else if (score.nTime < pSlot->nBestBlockTime) {
            pSlot->nBestBlockTime = score.nTime;
            pSlot->nDeadlineMs = std::min(pSlot->nDeadlineMs, nCandDeadlineMs);
        }

        if (fIsLocal) {
            pSlot->fHasLocalCandidate = true;
            pSlot->localReqHash = reqHash;
        }

        for (const CPoSCoordAuctionCandidate& existing : pSlot->vCandidates) {
            if (existing.reqHash == reqHash) {
                return true;
            }
        }

        bool fReplacedPrevout = false;
        for (CPoSCoordAuctionCandidate& existing : pSlot->vCandidates) {
            if (existing.score.prevout == score.prevout) {
                if (IsBetterPoSKernelScore(score, existing.score)) {
                    existing.draftBlock = draftBlock;
                    existing.reqHash = reqHash;
                    existing.score = score;
                    existing.nReceivedMs = nNowMs;
                    existing.fIsLocal = fIsLocal;
                }
                fReplacedPrevout = true;
                break;
            }
        }

        if (!fReplacedPrevout) {
            CPoSCoordAuctionCandidate cand{draftBlock, reqHash, score, nNowMs, fIsLocal};
            if (pSlot->vCandidates.size() < MAX_POS_COORD_AUCTION_CANDIDATES) {
                pSlot->vCandidates.push_back(std::move(cand));
            } else {
                auto itWorst = std::max_element(pSlot->vCandidates.begin(), pSlot->vCandidates.end(),
                    [](const CPoSCoordAuctionCandidate& a, const CPoSCoordAuctionCandidate& b) {
                        return IsBetterPoSKernelScore(a.score, b.score);
                    });
                if (itWorst != pSlot->vCandidates.end() && IsBetterPoSKernelScore(score, itWorst->score)) {
                    *itWorst = std::move(cand);
                }
            }
        }

        if (evictedSlot && evictedSlot->fHasLocalCandidate) {
            PruneLocalAuctionResultsLocked(draftBlock.hashPrevBlock, nNowMs);
            mapLocalAuctionResults[AuctionSlotKey(evictedSlot->parentHash, evictedSlot->targetCoordinator)] =
                CLocalAuctionResult{evictedSlot->localReqHash, true, false, nNowMs, {}, {}};
        }
    }

    cv_pos_coord_auction.notify_all();
    return true;
}

bool WaitForLocalPoSCoordAuctionResult(
    const uint256& parentHash,
    const CPubKey& targetCoordinator,
    const uint256& localReqHash,
    const CBlockIndex* pindexPrev,
    std::vector<unsigned char>& vVRFProofOut,
    std::vector<unsigned char>& vCoordSigOut)
{
    vVRFProofOut.clear();
    vCoordSigOut.clear();
    const AuctionSlotKey key(parentHash, targetCoordinator);
    const int64_t nWaitMaxMs = GetPoSCoordAuctionWindowMs() + POS_COORD_AUCTION_SLOT_ANCHOR_CAP_MS + 3000;
    const int64_t nWaitStartMs = GetTimeMillis();

    while (true) {
        {
            std::unique_lock<std::mutex> lock(cs_pos_coord_auction);
            auto itRes = mapLocalAuctionResults.find(key);
            if (itRes != mapLocalAuctionResults.end() && itRes->second.fReady && itRes->second.reqHash == localReqHash) {
                const bool fWon = itRes->second.fLocalWon;
                if (fWon) {
                    vVRFProofOut = itRes->second.vAdamVRFProof;
                    vCoordSigOut = itRes->second.vAdamCoordinatorSig;
                }
                mapLocalAuctionResults.erase(itRes);
                return fWon;
            }
            const int64_t nElapsed = GetTimeMillis() - nWaitStartMs;
            if (nElapsed >= nWaitMaxMs) {
                return false;
            }
            const int64_t nSlice = std::min<int64_t>(50, nWaitMaxMs - nElapsed);
            cv_pos_coord_auction.wait_for(lock, std::chrono::milliseconds(nSlice));
        }
        boost::this_thread::interruption_point();
        if (ShutdownRequested()) {
            return false;
        }
        if (pindexPrev && GetChainTip() != pindexPrev) {
            return false;
        }
    }
}

size_t FlushExpiredPoSCoordAuctions(int64_t nNowMsOverride)
{
    const int64_t nNowMs = (nNowMsOverride >= 0) ? nNowMsOverride : GetTimeMillis();
    const bool fShutdown = ShutdownRequested();
    uint256 tipHash;
    {
        LOCK(cs_main);
        if (chainActive.Tip()) {
            tipHash = chainActive.Tip()->GetBlockHash();
        }
    }

    std::vector<std::unique_ptr<CPoSCoordAuctionSlot>> vAborted;
    std::vector<std::unique_ptr<CPoSCoordAuctionSlot>> vExpired;
    {
        std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
        for (auto it = mapOpenPoSCoordAuctions.begin(); it != mapOpenPoSCoordAuctions.end(); ) {
            const CPoSCoordAuctionSlot* pSlot = it->second.get();
            if (!pSlot || fShutdown || tipHash.IsNull() || pSlot->parentHash != tipHash) {
                vAborted.push_back(std::move(it->second));
                it = mapOpenPoSCoordAuctions.erase(it);
            } else if (nNowMs >= pSlot->nDeadlineMs) {
                vExpired.push_back(std::move(it->second));
                it = mapOpenPoSCoordAuctions.erase(it);
            } else {
                ++it;
            }
        }
    }

    for (std::unique_ptr<CPoSCoordAuctionSlot>& slot : vAborted) {
        if (slot && slot->fHasLocalCandidate) {
            RecordLocalAuctionOutcome(
                AuctionSlotKey(slot->parentHash, slot->targetCoordinator),
                slot->localReqHash, false, nNowMs, {}, {});
        }
    }
    vAborted.clear();

    size_t nFinalizedWinners = 0;
    for (std::unique_ptr<CPoSCoordAuctionSlot>& slot : vExpired) {
        if (!slot) continue;
        const AuctionSlotKey key(slot->parentHash, slot->targetCoordinator);

        std::sort(slot->vCandidates.begin(), slot->vCandidates.end(),
            [](const CPoSCoordAuctionCandidate& a, const CPoSCoordAuctionCandidate& b) {
                return IsBetterPoSKernelScore(a.score, b.score);
            });

        bool fSignedWinner = false;
        for (const CPoSCoordAuctionCandidate& cand : slot->vCandidates) {
            CBlock signedDraft = cand.draftBlock;
            signedDraft.vAdamVRFProof.clear();
            signedDraft.vAdamCoordinatorSig.clear();

            if (!SignAdamOrDip3(slot->adamSeed, slot->coordKey, slot->blsKey, slot->fOpOnly,
                                signedDraft.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)) ||
                !SignAdamOrDip3(signedDraft.GetHash(), slot->coordKey, slot->blsKey, slot->fOpOnly,
                                signedDraft.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD))) {
                continue;
            }

            bool fTipMatches = false;
            bool fDraftValid = false;
            std::string strRejectReason;
            {
                LOCK(cs_main);
                CBlockIndex* pindexPrev = chainActive.Tip();
                if (pindexPrev && pindexPrev->GetBlockHash() == slot->parentHash &&
                    pcoinsTip && pcoinsTip->GetBestBlock() == slot->parentHash) {
                    fTipMatches = true;
                    CValidationState state;
                    if (TestBlockValidity(state, signedDraft, pindexPrev, false, true)) {
                        fDraftValid = true;
                    } else {
                        strRejectReason = FormatStateMessage(state);
                    }
                }
            }

            if (!fTipMatches) {
                break;
            }
            if (!fDraftValid) {
                LogPrintf("PoSCoordAuction: Candidate %s failed TestBlockValidity at height %d (%s); trying next\n",
                    cand.reqHash.ToString(), slot->nProposalHeight, strRejectReason);
                continue;
            }

            if (!cand.fIsLocal) {
                slot->slotGuard->SetRequestId(cand.reqHash);
            }
            slot->slotGuard->MarkProduced();
            {
                std::lock_guard<std::mutex> lock(cs_pos_coord_auction);
                PruneFinalizedAuctionsLocked(nNowMs);
                mapFinalizedPoSAuctions[key] = nNowMs;
            }

            if (!cand.fIsLocal) {
                {
                    LOCK(cs_pos_coord_sigs);
                    RecordPoSCoordSigLocked(cand.reqHash, {slot->targetCoordinator, signedDraft.vAdamVRFProof, signedDraft.vAdamCoordinatorSig});
                }

                LogPrintf("PoSCoordAuction: Selected remote PoS winner for height %d (candidates=%u, weight=%s, slotTime=%lld, req=%s, elapsed=%lld ms)\n",
                    slot->nProposalHeight,
                    static_cast<unsigned int>(slot->vCandidates.size()),
                    FormatMoney(cand.score.nStakeWeight),
                    static_cast<long long>(cand.score.nTime),
                    cand.reqHash.ToString(),
                    static_cast<long long>(nNowMs - slot->nCreatedMs));

                if (g_connman) {
                    CPoSCoordSignResponseMsg respMsg;
                    respMsg.reqHash = cand.reqHash;
                    respMsg.coordinatorPubKey = slot->targetCoordinator;
                    respMsg.vAdamVRFProof = std::move(signedDraft.vAdamVRFProof);
                    respMsg.vAdamCoordinatorSig = std::move(signedDraft.vAdamCoordinatorSig);
                    g_connman->ForEachNode([&respMsg](CNode* pnode) {
                        if (pnode->fFeeler || !pnode->fSuccessfullyConnected || pnode->fPauseSend) {
                            return;
                        }
                        g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDSIG, respMsg));
                    });
                }

                if (slot->fHasLocalCandidate) {
                    RecordLocalAuctionOutcome(key, slot->localReqHash, false, nNowMs, {}, {});
                }
            } else {
                LogPrintf("PoSCoordAuction: Selected local PoS winner for height %d (candidates=%u, weight=%s, slotTime=%lld, req=%s, elapsed=%lld ms)\n",
                    slot->nProposalHeight,
                    static_cast<unsigned int>(slot->vCandidates.size()),
                    FormatMoney(cand.score.nStakeWeight),
                    static_cast<long long>(cand.score.nTime),
                    cand.reqHash.ToString(),
                    static_cast<long long>(nNowMs - slot->nCreatedMs));

                RecordLocalAuctionOutcome(
                    key, slot->localReqHash, true, nNowMs,
                    std::move(signedDraft.vAdamVRFProof),
                    std::move(signedDraft.vAdamCoordinatorSig));
            }

            fSignedWinner = true;
            ++nFinalizedWinners;
            break;
        }

        if (!fSignedWinner && slot->fHasLocalCandidate) {
            RecordLocalAuctionOutcome(key, slot->localReqHash, false, nNowMs, {}, {});
        }
    }

    return nFinalizedWinners;
}

void NotifyPoSCoordAuction()
{
    cv_pos_coord_auction.notify_all();
}

void ThreadPoSCoordAuction()
{
    util::ThreadRename("kristatech-pos-auction");
    LogPrintf("ThreadPoSCoordAuction started\n");
    try {
        while (!ShutdownRequested()) {
            boost::this_thread::interruption_point();
            FlushExpiredPoSCoordAuctions();
            if (ShutdownRequested()) {
                break;
            }

            const int64_t nNowMs = GetTimeMillis();
            int64_t nSleepMs = 200;
            {
                std::unique_lock<std::mutex> lock(cs_pos_coord_auction);
                if (!mapOpenPoSCoordAuctions.empty()) {
                    int64_t nEarliestDeadline = std::numeric_limits<int64_t>::max();
                    for (const auto& kv : mapOpenPoSCoordAuctions) {
                        if (kv.second) {
                            nEarliestDeadline = std::min(nEarliestDeadline, kv.second->nDeadlineMs);
                        }
                    }
                    if (nEarliestDeadline <= nNowMs) {
                        continue;
                    }
                    nSleepMs = std::max<int64_t>(1, std::min<int64_t>(nEarliestDeadline - nNowMs, 200));
                }
                cv_pos_coord_auction.wait_for(lock, std::chrono::milliseconds(nSleepMs));
            }
            boost::this_thread::interruption_point();
        }
    } catch (const boost::thread_interrupted&) {
        LogPrintf("ThreadPoSCoordAuction interrupted\n");
    } catch (const std::exception& e) {
        LogPrintf("ThreadPoSCoordAuction() exception: %s\n", e.what());
    } catch (...) {
        LogPrintf("ThreadPoSCoordAuction() error\n");
    }
    LogPrintf("ThreadPoSCoordAuction exiting\n");
}
