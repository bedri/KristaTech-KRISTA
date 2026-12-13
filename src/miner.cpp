// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2011-2013 The PPCoin developers
// Copyright (c) 2013-2014 The NovaCoin Developers
// Copyright (c) 2014-2018 The BlackCoin Developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "miner.h"
#include "miner_autoreg.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <thread>
#include "adam.h"
#include "crypto/bls.h"
#include "llmq.h"
#include "llmq_messages.h"

#include "amount.h"
#include "consensus/merkle.h"
#include "consensus/tx_verify.h" // needed in case of no ENABLE_WALLET
#include "evo/deterministicmns.h"
#include "hash.h"
#include "kernel.h"
#include "main.h"
#include "activemasternodeman.h"
#include "masternode.h"
#include "masternode-sync.h"
#include "net.h"
#include "pow.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "timedata.h"
#include "util.h"
#include "utilmoneystr.h"
#include "base58.h"
#include "utilstrencodings.h"
#include <array>
#ifdef ENABLE_WALLET
#include "coincontrol.h"
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#endif
#include "validationinterface.h"
#include "masternode-payments.h"
#include "blocksignature.h"
#include "init.h"
#include "script/script.h"
#include "script/sign.h"
#include "support/cleanse.h"
#include "policy/policy.h"
#include "messagesigner.h"
#include "netmessagemaker.h"


#include <boost/bind/bind.hpp>
#include <boost/thread.hpp>
#include <boost/tuple/tuple.hpp>

static std::atomic<bool> fStopAsyncCoord{false};
static std::mutex cs_miner_threads;

static CKeyID GetCompressedKeyID(const CPubKey& pubkey) {
    if (pubkey.IsCompressed()) return pubkey.GetID();
    if (pubkey.size() == 65) {
        unsigned char comp_vch[33];
        comp_vch[0] = (pubkey[64] % 2 == 0) ? 0x02 : 0x03;
        memcpy(comp_vch + 1, pubkey.begin() + 1, 32);
        return CPubKey(comp_vch, comp_vch + 33).GetID();
    }
    return pubkey.GetID();
}


//////////////////////////////////////////////////////////////////////////////
//
// Miner
//

//
// Unconfirmed transactions in the memory pool often depend on other
// transactions in the memory pool. When we select transactions from the
// pool, we select by highest priority or fee rate, so we might consider
// transactions that depend on transactions that aren't yet in the block.
// The COrphan class keeps track of these 'temporary orphans' while
// CreateBlock is figuring out which transactions to include.
//
class COrphan
{
public:
    const CTransaction* ptx;
    std::set<uint256> setDependsOn;
    CFeeRate feeRate;
    double dPriority;

    COrphan(const CTransaction* ptxIn) : ptx(ptxIn), feeRate(0), dPriority(0)
    {
    }
};

uint64_t nLastBlockTx = 0;
uint64_t nLastBlockSize = 0;

std::atomic<bool> fGenerateBitcoins{false};
std::atomic<double> dHashesPerSec{0.0};
std::atomic<int64_t> nHPSTimerStart{0};
std::atomic<int> nMintableLastCheck{0};
static std::atomic<int> g_nGenProcLimit{std::numeric_limits<int>::min()};

int GetGenProcLimit()
{
    int val = g_nGenProcLimit.load(std::memory_order_acquire);
    if (val == std::numeric_limits<int>::min()) {
        val = (int)GetArg("-genproclimit", -1);
        g_nGenProcLimit.store(val, std::memory_order_release);
    }
    return val;
}

void SetGenProcLimit(int nLimit)
{
    g_nGenProcLimit.store(nLimit, std::memory_order_release);
}

// We want to sort transactions by priority and fee rate, so:
typedef boost::tuple<double, CFeeRate, const CTransaction*> TxPriority;
class TxPriorityCompare
{
    bool byFee;

public:
    TxPriorityCompare(bool _byFee) : byFee(_byFee) {}

    bool operator()(const TxPriority& a, const TxPriority& b)
    {
        if (byFee) {
            if (a.get<1>() == b.get<1>())
                return a.get<0>() < b.get<0>();
            return a.get<1>() < b.get<1>();
        } else {
            if (a.get<0>() == b.get<0>())
                return a.get<1>() < b.get<1>();
            return a.get<0>() < b.get<0>();
        }
    }
};

void UpdateTime(CBlockHeader* pblock, const CBlockIndex* pindexPrev)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    int nHeight = pindexPrev->nHeight + 1;
    if (consensus.IsTimeProtocolV2(nHeight)) {
        int64_t nTimeSlotLength = consensus.nTimeSlotLength;
        int64_t nTime = GetAdjustedTime();
        nTime = (nTime / nTimeSlotLength) * nTimeSlotLength;
        while (nTime <= pindexPrev->MinPastBlockTime()) {
            nTime += nTimeSlotLength;
        }
        pblock->nTime = nTime;
    } else {
        pblock->nTime = std::max(pindexPrev->GetMedianTimePast() + 1, GetAdjustedTime());
    }

}

bool CreateCoinbaseTx(CBlock* pblock, const CScript& scriptPubKeyIn, CBlockIndex* pindexPrev, const std::vector<CPubKey>* pvValidMiners = nullptr, const CPubKey* pCoordinatorKey = nullptr)
{
    // Create coinbase tx
    CMutableTransaction txNew;
    txNew.vin.resize(1);
    txNew.vin[0].prevout.SetNull();
    txNew.vout.resize(1);
    txNew.vout[0].scriptPubKey = scriptPubKeyIn;

    //Masternode and general budget payments
    FillBlockPayee(txNew, pindexPrev, false, pvValidMiners, pCoordinatorKey);

    if (pindexPrev && IsLlmqReceiptRequired(pindexPrev->nHeight + 1, pindexPrev)) {
        llmq::CQuorumSignature qsigCheck;
        bool fFoundReceipt = false;
        if (!llmq::ExtractLlmqReceiptFromTx(txNew, qsigCheck, fFoundReceipt) || !fFoundReceipt) {
            LogPrintf("CreateCoinbaseTx: Failed to attach required lag-1 KTLQ receipt at height %d\n", pindexPrev->nHeight + 1);
            return false;
        }
    }

    txNew.vin[0].scriptSig = CScript() << pindexPrev->nHeight + 1 << OP_0;
    // If no payee was detected (and nothing withheld for epoch treasury), pay whole block value to first output.
    if (txNew.vout.size() == 1 && txNew.vout[0].nValue == 0) {
        txNew.vout[0].nValue = GetExpectedBlockMintLimit(pindexPrev->nHeight + 1);
    }

    pblock->vtx.emplace_back(txNew);
    return true;
}

bool HasCoordinatorKey(const CPubKey& coordinatorPubKey, CWallet* pwallet, CKey& coordKeyOut)
{
    if (!coordinatorPubKey.IsValid()) return false;

    // 1. Try pwallet (PoS staking wallet or thread wallet)
    if (pwallet && (pwallet->GetKey(coordinatorPubKey.GetID(), coordKeyOut) ||
                    pwallet->GetKey(GetCompressedKeyID(coordinatorPubKey), coordKeyOut))) {
        return coordKeyOut.IsValid();
    }
#ifdef ENABLE_WALLET
    // 2. Try primary wallet (global wallet, used in PoW/gen=1 mode)
    std::shared_ptr<CWallet> primaryWallet = g_wallet_manager.GetPrimaryWallet();
    if (primaryWallet && primaryWallet.get() != pwallet) {
        LOCK(primaryWallet->cs_wallet);
        if (primaryWallet->GetKey(coordinatorPubKey.GetID(), coordKeyOut) ||
            primaryWallet->GetKey(GetCompressedKeyID(coordinatorPubKey), coordKeyOut)) {
            return coordKeyOut.IsValid();
        }
    }
#endif
    // 3. Try active masternodes
    for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
        if (ComparePubKeys(activeMasternode.pubKeyMasternode, coordinatorPubKey)) {
            if (activeMasternode.keyMasternode.IsValid()) {
                coordKeyOut = activeMasternode.keyMasternode;
                return true;
            }
        }
    }
    // 4. Cold controller wallet metadata is intentionally NOT used: coordinator signing must only
    //    happen on the hot node (activemasternode.conf).
    // 5. Try -masternodeprivkey config directly
    std::string strMnPrivKey = GetArg("-masternodeprivkey", "");
    struct MnPrivCleanse {
        std::string& s;
        ~MnPrivCleanse() { if (!s.empty()) memory_cleanse(&s[0], s.size()); }
    } mnPrivGuard{strMnPrivKey};
    if (!strMnPrivKey.empty()) {
        CKey key;
        CPubKey pubkey;
        if (CMessageSigner::GetKeysFromSecret(strMnPrivKey, key, pubkey)) {
            if (ComparePubKeys(pubkey, coordinatorPubKey)) {
                coordKeyOut = key;
                return coordKeyOut.IsValid();
            }
        }
    }
    // 6. Try deterministic keys (regtest only)
    if (Params().IsRegTestNet()) {
        for (int i = 0; i < 20; ++i) {
            if (ComparePubKeys(GetAdamDeterministicPubKey(i), coordinatorPubKey)) {
                coordKeyOut = GetAdamDeterministicKey(i);
                return coordKeyOut.IsValid();
            }
        }
    }
    return false;
}

bool ResolveLocalSigningKey(const CPubKey& targetPubKey, CWallet* pwallet, int nHeight, CKey& ecdsaKeyOut, CBLSSecretKey& blsKeyOut, bool& fOperatorBlsOnlyOut, const CBlockIndex* pindexRef)
{
    ecdsaKeyOut = CKey();
    blsKeyOut.Reset();
    fOperatorBlsOnlyOut = false;
    if (!targetPubKey.IsValid()) return false;

    // Under KTDIP3 v2, MN owner keys (in Cold Wallet) must never sign or steal Hot Node operator duty.
    // Only a node holding the registered on-chain blsPubKeyOperator secret key may sign for targetPubKey.
    CBLSPubKey expectedOpBls;
    if (ResolveDip3OperatorBlsPubKey(targetPubKey, nHeight, expectedOpBls, pindexRef)) {
        fOperatorBlsOnlyOut = true;
        for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
            if (activeMasternode.blsKeyMasternode.IsValid() &&
                CBLSPubKey(activeMasternode.blsKeyMasternode) == expectedOpBls) {
                blsKeyOut = activeMasternode.blsKeyMasternode;
                return true;
            }
            if (activeMasternode.keyMasternode.IsValid()) {
                CBLSSecretKey derived = DeriveBLSFromCKey(activeMasternode.keyMasternode);
                if (derived.IsValid() && CBLSPubKey(derived) == expectedOpBls) {
                    blsKeyOut = derived;
                    return true;
                }
            }
        }
        struct ArgKeyCleanse {
            std::string& s1;
            std::string& s2;
            std::vector<unsigned char>& v;
            ~ArgKeyCleanse() {
                if (!s1.empty()) memory_cleanse(&s1[0], s1.size());
                if (!s2.empty()) memory_cleanse(&s2[0], s2.size());
                if (!v.empty()) memory_cleanse(v.data(), v.size());
            }
        };
        std::string strBlsPrivKey = GetArg("-masternodeblsprivkey", "");
        std::string strMnPrivKey = GetArg("-masternodeprivkey", "");
        std::vector<unsigned char> vchSk;
        ArgKeyCleanse argCleanse{strBlsPrivKey, strMnPrivKey, vchSk};
        if (!strBlsPrivKey.empty() && IsHex(strBlsPrivKey)) {
            vchSk = ParseHex(strBlsPrivKey);
            CBLSSecretKey sk;
            if (vchSk.size() == 32 && sk.SetBuf(vchSk.data(), vchSk.size()) && sk.IsValid() &&
                CBLSPubKey(sk) == expectedOpBls) {
                blsKeyOut = sk;
                return true;
            }
        }
        if (!strMnPrivKey.empty()) {
            CKey k;
            CPubKey pk;
            if (CMessageSigner::GetKeysFromSecret(strMnPrivKey, k, pk)) {
                CBLSSecretKey derived = DeriveBLSFromCKey(k);
                if (derived.IsValid() && CBLSPubKey(derived) == expectedOpBls) {
                    blsKeyOut = derived;
                    return true;
                }
            }
        }
        if (Params().IsRegTestNet()) {
            for (int i = 0; i < 20; ++i) {
                CBLSSecretKey detBls = DeriveBLSFromCKey(GetAdamDeterministicKey(i));
                if (detBls.IsValid() && CBLSPubKey(detBls) == expectedOpBls) {
                    blsKeyOut = detBls;
                    return true;
                }
            }
        }
        return false;
    }

    if (HasCoordinatorKey(targetPubKey, pwallet, ecdsaKeyOut) && ecdsaKeyOut.IsValid()) {
        blsKeyOut = DeriveBLSFromCKey(ecdsaKeyOut);
        if (blsKeyOut.IsValid()) {
            return true;
        }
    }
    return false;
}

bool SignAdamOrDip3(const uint256& hash, const CKey& ecdsaKey, const CBLSSecretKey& blsKey, bool fOperatorBlsOnly, std::vector<unsigned char>& vchSigOut, const std::string& dst)
{
    if (fOperatorBlsOnly) {
        return SignBLSOperatorOnly(hash, blsKey, vchSigOut, dst);
    }
    return SignBLSWithECDSAFallback(hash, ecdsaKey, blsKey, vchSigOut, dst);
}

#include "miner_proposal_guard.h"

static std::map<CPubKey, std::vector<unsigned char>> BuildVerifiedSolutionsMap(
    const std::vector<CPubKey>& vResolvedMiners,
    const std::vector<std::vector<unsigned char>>& vResolvedSols)
{
    std::map<CPubKey, std::vector<unsigned char>> verifiedSols;
    for (size_t i = 0; i < vResolvedMiners.size() && i < vResolvedSols.size(); ++i) {
        if (!vResolvedSols[i].empty()) {
            verifiedSols[vResolvedMiners[i]] = vResolvedSols[i];
        }
    }
    return verifiedSols;
}

static bool TrySelectFallbackSlotCoordinator(
    const uint256& adamSeed,
    int nHeight,
    int64_t timeElapsed,
    const std::vector<CPubKey>& vFbPool,
    const std::map<CPubKey, std::vector<unsigned char>>& verifiedSols,
    const CBlockIndex* pindexPrev,
    CWallet* pwallet,
    CPubKey& coordinatorOut,
    bool& ownsOut,
    int& rotationIndexOut)
{
    CPubKey fallbackCoordinator, prevFallback;
    if (!GetAdamFallbackCoordinatorForSlot(adamSeed, nHeight, timeElapsed, vFbPool, verifiedSols, fallbackCoordinator, prevFallback, rotationIndexOut, pindexPrev)) {
        return false;
    }
    coordinatorOut = fallbackCoordinator;
    CKey fallbackKey;
    CBLSSecretKey fallbackBlsKey;
    bool fFbOpOnly = false;
    ownsOut = ResolveLocalSigningKey(fallbackCoordinator, pwallet, nHeight, fallbackKey, fallbackBlsKey, fFbOpOnly, pindexPrev);
    return true;
}

// Alternating PoW / PoS cooperative slot-opening priority window (2500ms within each 15s TimeProtocolV2 slot).
// After a PoS block, PoW coordinators act immediately (0ms) while PoS stakers wait 2500ms;
// after a PoW block, PoS stakers act immediately (0ms) while PoW coordinators wait 2500ms.
// This gives PoS stakers enough time for kernel selection, P2P POSCOORDREQ delivery, and coordinator auction before PoW fallback.
static constexpr int64_t ADAM_SLOT_PRIORITY_WINDOW_MS = 2500;

static int64_t GetObservedSlotOpeningMs(const uint256& tipHash, int64_t curSlot)
{
    static std::mutex cs_slot_fairness;
    static uint256 s_lastObservedTip;
    static int64_t s_lastObservedSlot = 0;
    static int64_t s_slotOpenedSteadyMs = 0;
    std::lock_guard<std::mutex> slotLock(cs_slot_fairness);
    if (curSlot != s_lastObservedSlot || tipHash != s_lastObservedTip) {
        s_lastObservedTip = tipHash;
        s_lastObservedSlot = curSlot;
        s_slotOpenedSteadyMs = GetTimeMillis();
    }
    return s_slotOpenedSteadyMs;
}

bool AcquireCoordinatorProposalSlot(const uint256& parentHash, const CPubKey& coordKey, const uint256& requestId, bool fMarkProduced)
{
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    const int64_t now = GetTime();
    const auto key = std::make_pair(parentHash, coordKey);
    auto itAccepted = mapAcceptedRemoteReqId.find(key);
    if (itAccepted != mapAcceptedRemoteReqId.end()) {
        if ((now - itAccepted->second.nTime) >= PROPOSAL_SLOT_LEASE_SECS) {
            mapAcceptedRemoteReqId.erase(itAccepted);
        } else if (!requestId.IsNull() && itAccepted->second.requestId == requestId) {
            return true;
        }
    }
    auto itProduced = mapProducedParentCoord.find(key);
    if (itProduced != mapProducedParentCoord.end()) {
        if ((now - itProduced->second) < PROPOSAL_SLOT_LEASE_SECS) {
            return false;
        }
        mapProducedParentCoord.erase(itProduced);
    }
    auto it = mapInFlightParentCoord.find(key);
    if (it != mapInFlightParentCoord.end()) {
        if ((now - it->second) < 15) {
            return false;
        }
        mapInFlightParentCoord.erase(it);
    }
    if (fMarkProduced && !Params().IsRegTestNet()) {
        PruneParentCoordMap(mapProducedParentCoord, parentHash, now, PROPOSAL_SLOT_LEASE_SECS);
        mapProducedParentCoord[key] = now;
        if (!requestId.IsNull()) {
            for (auto itReq = mapAcceptedRemoteReqId.begin(); itReq != mapAcceptedRemoteReqId.end(); ) {
                if ((now - itReq->second.nTime) >= PROPOSAL_SLOT_LEASE_SECS) {
                    itReq = mapAcceptedRemoteReqId.erase(itReq);
                } else {
                    ++itReq;
                }
            }
            if (mapAcceptedRemoteReqId.size() > 256) {
                mapAcceptedRemoteReqId.clear();
            }
            mapAcceptedRemoteReqId[key] = AcceptedRemoteReqEntry{requestId, now};
        }
    }
    return true;
}

bool RemoteCoordinatorProposalGuard::Acquire(const uint256& parentHash, const CPubKey& coordKey, const uint256& requestId)
{
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    const int64_t now = GetTime();
    const auto key = std::make_pair(parentHash, coordKey);
    auto itAccepted = mapAcceptedRemoteReqId.find(key);
    if (itAccepted != mapAcceptedRemoteReqId.end()) {
        if ((now - itAccepted->second.nTime) >= PROPOSAL_SLOT_LEASE_SECS) {
            mapAcceptedRemoteReqId.erase(itAccepted);
        } else if (!requestId.IsNull() && itAccepted->second.requestId == requestId) {
            m_parentHash = parentHash;
            m_coordKey = coordKey;
            m_requestId = requestId;
            m_active = false;
            m_produced = true;
            return true;
        }
    }
    auto itProduced = mapProducedParentCoord.find(key);
    if (itProduced != mapProducedParentCoord.end()) {
        if ((now - itProduced->second) < PROPOSAL_SLOT_LEASE_SECS) {
            return false;
        }
        mapProducedParentCoord.erase(itProduced);
    }
    auto itInFlight = mapInFlightParentCoord.find(key);
    if (itInFlight != mapInFlightParentCoord.end()) {
        if ((now - itInFlight->second) < 15) {
            return false;
        }
        mapInFlightParentCoord.erase(itInFlight);
    }
    PruneParentCoordMap(mapInFlightParentCoord, parentHash, now, 60);
    mapInFlightParentCoord[key] = now;
    m_parentHash = parentHash;
    m_coordKey = coordKey;
    m_requestId = requestId;
    m_active = true;
    m_produced = false;
    return true;
}

void RemoteCoordinatorProposalGuard::MarkProduced()
{
    if (!m_active || m_produced) {
        return;
    }
    m_produced = true;
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    const auto key = std::make_pair(m_parentHash, m_coordKey);
    mapInFlightParentCoord.erase(key);
    if (!Params().IsRegTestNet()) {
        const int64_t now = GetTime();
        PruneParentCoordMap(mapProducedParentCoord, m_parentHash, now, PROPOSAL_SLOT_LEASE_SECS);
        mapProducedParentCoord[key] = now;
        if (!m_requestId.IsNull()) {
            for (auto itReq = mapAcceptedRemoteReqId.begin(); itReq != mapAcceptedRemoteReqId.end(); ) {
                if ((now - itReq->second.nTime) >= PROPOSAL_SLOT_LEASE_SECS) {
                    itReq = mapAcceptedRemoteReqId.erase(itReq);
                } else {
                    ++itReq;
                }
            }
            if (mapAcceptedRemoteReqId.size() > 256) {
                mapAcceptedRemoteReqId.clear();
            }
            mapAcceptedRemoteReqId[key] = AcceptedRemoteReqEntry{m_requestId, now};
        }
    }
}

RemoteCoordinatorProposalGuard::~RemoteCoordinatorProposalGuard()
{
    if (m_active && !m_produced) {
        std::lock_guard<std::mutex> lock(cs_active_proposal);
        mapInFlightParentCoord.erase(std::make_pair(m_parentHash, m_coordKey));
    }
}

void AgeCoordinatorProposalSlotsForTest(int64_t nSeconds)
{
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    for (auto& kv : mapInFlightParentCoord) {
        kv.second -= nSeconds;
    }
    for (auto& kv : mapProducedParentCoord) {
        kv.second -= nSeconds;
    }
    for (auto& kv : mapAcceptedRemoteReqId) {
        kv.second.nTime -= nSeconds;
    }
}

bool SolveProofOfStake(CBlock* pblock, CBlockIndex* pindexPrev, CWallet* pwallet, std::vector<COutput>* availableCoins, const std::vector<CPubKey>* pvValidMiners = nullptr, const CPubKey* pCoordinatorKey = nullptr)
{
    boost::this_thread::interruption_point();
    pblock->nBits = GetNextWorkRequired(pindexPrev, pblock);
    CMutableTransaction txCoinStake;
    int64_t nTxNewTime = 0;
    if (!pwallet->CreateCoinStake(*pwallet, pindexPrev, pblock->nBits, txCoinStake, nTxNewTime, availableCoins, pvValidMiners, pCoordinatorKey)) {
        LogPrint(BCLog::STAKING, "%s : stake not found\n", __func__);
        return false;
    }
    // Stake found
    pblock->nTime = nTxNewTime;
    CMutableTransaction emptyTx;
    emptyTx.vin.resize(1);
    emptyTx.vin[0].scriptSig = CScript() << pindexPrev->nHeight + 1 << OP_0;
    emptyTx.vout.resize(1);
    emptyTx.vout[0].SetEmpty();
    pblock->vtx.emplace_back(emptyTx);
    pblock->vtx.emplace_back(txCoinStake);
    return true;
}

CBlockTemplate* CreateNewBlock(const CScript& scriptPubKeyIn, CWallet* pwallet, bool fProofOfStake, std::vector<COutput>* availableCoins)
{
    // Create new block
    std::unique_ptr<CBlockTemplate> pblocktemplate(new CBlockTemplate());
    if (!pblocktemplate.get()) return nullptr;
    CBlock* pblock = &pblocktemplate->block; // pointer for convenience
    CPubKey expectedCoordinator;
    bool fNeedsRemotePoSCoordSig = false;
    bool fNeedsLocalPoSCoordAuction = false;
    CKey localAuctionCoordKey;
    CBLSSecretKey localAuctionBlsKey;
    bool fLocalAuctionOpOnly = false;
    CPoSKernelScore localAuctionScore;
    struct AuctionKeyCleanseGuard {
        CKey& k;
        CBLSSecretKey& b;
        ~AuctionKeyCleanseGuard() {
            k = CKey();
            b.Reset();
        }
    } localAuctionKeyGuard{localAuctionCoordKey, localAuctionBlsKey};

    // Tip
    CBlockIndex* pindexPrev = GetChainTip();
    if (!pindexPrev) return nullptr;
    const int nHeight = pindexPrev->nHeight + 1;

    // Make sure to create the correct block version
    const Consensus::Params& consensus = Params().GetConsensus();

    if (consensus.NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD))
        pblock->nVersion = 12;
    else
        pblock->nVersion = 3;

    // -regtest only: allow overriding block.nVersion with
    // -blockversion=N to test forking scenarios
    if (Params().IsRegTestNet()) {
        pblock->nVersion = GetArg("-blockversion", pblock->nVersion);
    }

    uint256 adamSeed;
    int threshold = 0;
    int availableSolutions = 0;
    std::vector<CPubKey> vExpectedMiners;
    std::vector<CPubKey> vPrimaryExpectedMiners;
    std::vector<CPubKey> vValidSolutionMiners;
    std::map<CPubKey, std::vector<unsigned char>> verifiedSolutionsForBlock;
    ActiveProposalGuard proposalGuard;

    // Solve partial puzzles if ADAM is active before constructing coinbase/coinstake payouts
    if (pblock->nVersion >= 12) {
        pblock->hashPrevBlock = pindexPrev->GetBlockHash();
        pblock->nBits = GetNextWorkRequired(pindexPrev, pblock);
        adamSeed = GetAdamSeed(pindexPrev);
        const int64_t nCandidateTime = consensus.IsTimeProtocolV2(nHeight)
            ? GetCurrentTimeSlot()
            : std::max(pindexPrev->GetMedianTimePast() + 1, GetAdjustedTime());
        int64_t nTemplateTimeDiff = std::max<int64_t>(0, nCandidateTime - pindexPrev->GetBlockTime());
        threshold = consensus.GetAdamEffectiveThreshold(nHeight, nTemplateTimeDiff);

        std::map<CPubKey, std::vector<unsigned char>> solutionsForBlock;
        bool hasSolutions = false;
        {
            LOCK(cs_adam_solutions);
            auto it = mapAdamSolutionsCache.find(pblock->hashPrevBlock);
            if (it != mapAdamSolutionsCache.end()) {
                solutionsForBlock = it->second;
                hasSolutions = true;
            }
        }

        std::vector<CPubKey> vStandbyMiners;
        if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nHeight, nullptr, &vStandbyMiners)) {
            static int64_t nLastSelectFailedTime = 0;
            int64_t nNow = GetTime();
            if (nNow - nLastSelectFailedTime > 60) {
                LogPrintf("CreateNewBlock: SelectAdamNodes failed. Miner pool too small or not synchronized. (this message is throttled to 1/min)\n");
                nLastSelectFailedTime = nNow;
            }
            return nullptr;
        }
        vPrimaryExpectedMiners = vExpectedMiners;

        pblock->vAdamSolutions.clear();
        if (hasSolutions) {
            std::vector<CPubKey> vResolvedMiners;
            ResolveAdamCommitteeForTime(
                pblock->hashPrevBlock, adamSeed, nHeight, nTemplateTimeDiff,
                pblock->nBits, pblock->nVersion, vExpectedMiners, vStandbyMiners,
                solutionsForBlock, vResolvedMiners, pblock->vAdamSolutions, availableSolutions,
                nullptr, nullptr);
            vExpectedMiners = std::move(vResolvedMiners);
            for (size_t i = 0; i < vExpectedMiners.size() && i < pblock->vAdamSolutions.size(); ++i) {
                if (!pblock->vAdamSolutions[i].empty()) {
                    verifiedSolutionsForBlock[vExpectedMiners[i]] = pblock->vAdamSolutions[i];
                }
            }
        } else {
            for (size_t k = 0; k < vExpectedMiners.size(); ++k) {
                pblock->vAdamSolutions.push_back(std::vector<unsigned char>());
            }
        }

        if (Params().IsRegTestNet() && availableSolutions < threshold) {
            LogPrintf("CreateNewBlock: Regtest mode. Generating deterministic solutions on the fly to meet quorum.\n");
            for (size_t minerIndex = 0; minerIndex < vExpectedMiners.size(); ++minerIndex) {
                const auto& minerKey = vExpectedMiners[minerIndex];
                // Check if we already have a valid solution for this miner
                bool hasValidSol = false;
                if (minerIndex < pblock->vAdamSolutions.size() && !pblock->vAdamSolutions[minerIndex].empty()) {
                    if (VerifyAdamSolution(pblock->hashPrevBlock, adamSeed, minerKey, pblock->vAdamSolutions[minerIndex], pblock->nBits, pblock->nVersion, nHeight, (int)minerIndex)) {
                        hasValidSol = true;
                    }
                }
                if (!hasValidSol) {
                    // Find the deterministic index for this key
                    int detIndex = -1;
                    for (int i = 0; i < 20; ++i) {
                        if (GetAdamDeterministicPubKey(i) == minerKey) {
                            detIndex = i;
                            break;
                        }
                    }
                    if (detIndex != -1) {
                        CKey privKey = GetAdamDeterministicKey(detIndex);
                        uint32_t nNonce = 0;
                        std::vector<unsigned char> vchSig;
                        uint256 scaledTarget = ~UINT256_ZERO;
                        
                        unsigned char inputBuf[104];
                        const unsigned int keyLen = minerKey.size();
                        memcpy(inputBuf, adamSeed.begin(), 32);
                        inputBuf[32] = static_cast<unsigned char>(keyLen);
                        if (keyLen > 0) {
                            memcpy(inputBuf + 33, minerKey.begin(), keyLen);
                        }
                        const size_t inputLen = 37 + keyLen;
                        int algo1 = -1, algo2 = -1, algo3 = -1;
                        GetAdam3PermutationAlgos(pblock->hashPrevBlock, minerKey, algo1, algo2, algo3);
                        const int i_factor = (int)minerIndex + 1;
                        
                        while (true) {
                            WriteLE32(inputBuf + 33 + keyLen, nNonce);
                            
                            uint256 hash3 = CalculateAdamPuzzleHash(algo3, inputBuf, inputBuf + inputLen);
                            arith_uint256 val1 = UintToArith256(hash3) * i_factor;
                            uint256 multiplied1 = ArithToUint256(val1);
                            
                            uint256 hash2 = CalculateAdamPuzzleHash(algo2, multiplied1.begin(), multiplied1.begin() + 32);
                            arith_uint256 val2 = UintToArith256(hash2) * i_factor;
                            uint256 multiplied2 = ArithToUint256(val2);
                            
                            uint256 puzzleHash = CalculateAdamPuzzleHash(algo1, multiplied2.begin(), multiplied2.begin() + 32);
                            
                             if (puzzleHash <= scaledTarget) {
                                 const std::string& solDst = GetBLSDomainTag(BLSDomain::ADAM_SOL);
                                 CKey regKey;
                                 CBLSSecretKey regBlsKey;
                                 bool fOpOnly = false;
                                 if (ResolveLocalSigningKey(minerKey, pwallet, nHeight, regKey, regBlsKey, fOpOnly, pindexPrev) &&
                                     SignAdamOrDip3(puzzleHash, regKey, regBlsKey, fOpOnly, vchSig, solDst)) {
                                     break;
                                 } else {
                                     CBLSSecretKey blsKey = DeriveBLSFromCKey(privKey);
                                     if (blsKey.IsValid()) {
                                         SignBLSWithECDSAFallback(puzzleHash, privKey, blsKey, vchSig, solDst);
                                         break;
                                     } else {
                                         LogPrintf("CreateNewBlock: Skip solution because no direct BLS key is associated with miner key %s\n", minerKey.GetID().ToString());
                                         break;
                                     }
                                 }
                             }
                            nNonce++;
                        }
                        
                        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
                        ss << nNonce << vchSig;
                        std::vector<unsigned char> vchSolution(ss.begin(), ss.end());
                        
                        {
                            LOCK(cs_adam_solutions);
                            mapAdamSolutionsCache[pblock->hashPrevBlock][minerKey] = vchSolution;
                            RecordAdamSolutionTimestampLocked(pblock->hashPrevBlock, minerKey);
                        }

                        if (minerIndex < pblock->vAdamSolutions.size()) {
                            pblock->vAdamSolutions[minerIndex] = vchSolution;
                        } else {
                            pblock->vAdamSolutions.push_back(vchSolution);
                        }
                        verifiedSolutionsForBlock[minerKey] = vchSolution;
                        availableSolutions++;
                    }
                }
            }
        }

        if (nHeight > consensus.nAdamQuorumEnforcementHeight && availableSolutions < threshold) {
            static std::mutex cs_quorum_defer_log;
            static uint256 hashLastDeferLog;
            static int nLastDeferAvail = -1;
            static int nLastDeferThresh = -1;
            static int64_t nLastDeferLogTime = 0;
            bool fShouldLog = false;
            const int64_t nNow = GetTime();
            {
                std::lock_guard<std::mutex> lock(cs_quorum_defer_log);
                if (hashLastDeferLog != pblock->hashPrevBlock ||
                    nLastDeferAvail != availableSolutions ||
                    nLastDeferThresh != threshold ||
                    (nNow - nLastDeferLogTime) >= 15) {
                    hashLastDeferLog = pblock->hashPrevBlock;
                    nLastDeferAvail = availableSolutions;
                    nLastDeferThresh = threshold;
                    nLastDeferLogTime = nNow;
                    fShouldLog = true;
                }
            }
            if (fShouldLog) {
                LogPrintf("CreateNewBlock: Quorum threshold not met (available=%d vs threshold=%d). Block template deferred.\n",
                    availableSolutions, threshold);
            }
            return nullptr;
        }

        if (!Params().IsRegTestNet() &&
            availableSolutions < (int)vPrimaryExpectedMiners.size() &&
            nTemplateTimeDiff < ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS - 5) {
            bool fShouldWaitGrace = true;
            if (!fProofOfStake && pblock->nVersion >= 12) {
                CKey kGrace;
                CBLSSecretKey blsGrace;
                bool fOpGrace = false;
                fShouldWaitGrace = ResolveLocalSigningKey(expectedCoordinator, pwallet, nHeight, kGrace, blsGrace, fOpGrace, pindexPrev);
            }
            if (fShouldWaitGrace) {
                static constexpr int64_t ADAM_SOLUTION_GRACE_WINDOW_MS = 3000;
                static std::mutex cs_grace_window;
                static std::array<uint256, 2> hashGraceParent{};
                static std::array<int64_t, 2> nGraceStartMs{};
                const size_t graceIdx = fProofOfStake ? 1 : 0;
                int64_t nStartMs = 0;
                {
                    std::lock_guard<std::mutex> lock(cs_grace_window);
                    const int64_t nNowMs = GetTimeMillis();
                    if (hashGraceParent[graceIdx] != pblock->hashPrevBlock) {
                        hashGraceParent[graceIdx] = pblock->hashPrevBlock;
                        nGraceStartMs[graceIdx] = nNowMs;
                    }
                    nStartMs = nGraceStartMs[graceIdx];
                }
                while (availableSolutions < (int)vPrimaryExpectedMiners.size() &&
                       (GetTimeMillis() - nStartMs) < ADAM_SOLUTION_GRACE_WINDOW_MS &&
                       !ShutdownRequested()) {
                    boost::this_thread::interruption_point();
                    if (WITH_LOCK(cs_main, return chainActive.Tip() != pindexPrev)) {
                        return nullptr;
                    }
                    MilliSleep(50);
                    std::map<CPubKey, std::vector<unsigned char>> latestSols;
                    {
                        LOCK(cs_adam_solutions);
                        auto it = mapAdamSolutionsCache.find(pblock->hashPrevBlock);
                        if (it != mapAdamSolutionsCache.end()) {
                            latestSols = it->second;
                        }
                    }
                    if (!latestSols.empty()) {
                        std::vector<CPubKey> vResolvedMiners;
                        std::vector<std::vector<unsigned char>> vResolvedSols;
                        int newAvail = 0;
                        ResolveAdamCommitteeForTime(
                            pblock->hashPrevBlock, adamSeed, nHeight, nTemplateTimeDiff,
                            pblock->nBits, pblock->nVersion, vPrimaryExpectedMiners, vStandbyMiners,
                            latestSols, vResolvedMiners, vResolvedSols, newAvail,
                            nullptr, nullptr);
                        if (newAvail > availableSolutions) {
                            vExpectedMiners = std::move(vResolvedMiners);
                            pblock->vAdamSolutions = std::move(vResolvedSols);
                            availableSolutions = newAvail;
                            verifiedSolutionsForBlock.clear();
                            for (size_t i = 0; i < vExpectedMiners.size() && i < pblock->vAdamSolutions.size(); ++i) {
                                if (!pblock->vAdamSolutions[i].empty()) {
                                    verifiedSolutionsForBlock[vExpectedMiners[i]] = pblock->vAdamSolutions[i];
                                }
                            }
                        }
                    }
                }
            }
        }

        for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
            if (i < pblock->vAdamSolutions.size() && !pblock->vAdamSolutions[i].empty()) {
                vValidSolutionMiners.push_back(vExpectedMiners[i]);
            }
        }

        // Verify coordinator ownership (or cooperative remote PoS coordinator target) and acquire proposalGuard BEFORE scanning wallet UTXOs in SolveProofOfStake
        const bool fFallbackWindow = !Params().IsRegTestNet() && (nTemplateTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
        bool fAllowCoordinatorRotation = (nTemplateTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
        CKey kTest;
        CBLSSecretKey blsTest;
        bool fOpTest = false;
        bool ownsCoordinator = ResolveLocalSigningKey(expectedCoordinator, pwallet, nHeight, kTest, blsTest, fOpTest, pindexPrev);
        if (fAllowCoordinatorRotation && (fFallbackWindow || !ownsCoordinator)) {
            const std::vector<CPubKey>& vFbPool = !vPrimaryExpectedMiners.empty()
                ? vPrimaryExpectedMiners : vExpectedMiners;
            const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(nHeight, expectedCoordinator, vFbPool, pindexPrev);
            CPubKey activeFallback;
            bool ownsFallback = false;
            int rotationIndex = 0;
            if (TrySelectFallbackSlotCoordinator(adamSeed, nHeight, nTemplateTimeDiff, vFbCands, verifiedSolutionsForBlock, pindexPrev, pwallet, activeFallback, ownsFallback, rotationIndex)) {
                expectedCoordinator = activeFallback;
                if (!ownsFallback && Params().IsRegTestNet()) {
                    std::vector<CPubKey> vRankedValidators = RankValidatorsByPoBLSDistance(adamSeed, nHeight, vFbCands, verifiedSolutionsForBlock, pindexPrev);
                    for (const auto& mKey : vRankedValidators) {
                        if (ResolveLocalSigningKey(mKey, pwallet, nHeight, kTest, blsTest, fOpTest, pindexPrev)) {
                            expectedCoordinator = mKey;
                            ownsFallback = true;
                            break;
                        }
                    }
                }
                ownsCoordinator = ownsFallback;
                if (ownsCoordinator || fProofOfStake || Params().IsRegTestNet()) {
                    static std::mutex cs_fallback_coord_log;
                    static uint256 lastFallbackLogPrev;
                    static int lastFallbackLogRotPoW = -1;
                    static int lastFallbackLogRotPoS = -1;
                    bool shouldLogFallback = false;
                    {
                        std::lock_guard<std::mutex> logLock(cs_fallback_coord_log);
                        if (lastFallbackLogPrev != pblock->hashPrevBlock) {
                            lastFallbackLogPrev = pblock->hashPrevBlock;
                            lastFallbackLogRotPoW = -1;
                            lastFallbackLogRotPoS = -1;
                        }
                        int& lastRotRef = fProofOfStake ? lastFallbackLogRotPoS : lastFallbackLogRotPoW;
                        if (lastRotRef != rotationIndex) {
                            lastRotRef = rotationIndex;
                            shouldLogFallback = true;
                        }
                    }
                    if (shouldLogFallback) {
                        LogPrintf("CreateNewBlock: Targeting PoBLS XOR-ranked fallback coordinator (rotation index %d, address: %s, localKey=%d, fPoS=%d).\n",
                            rotationIndex, expectedCoordinator.GetID().ToString(), ownsCoordinator ? 1 : 0, fProofOfStake ? 1 : 0);
                    }
                }
            }
        }
        if (!ownsCoordinator && !fProofOfStake && !Params().IsRegTestNet()) {
            return nullptr;
        }
        if (!expectedCoordinator.IsValid() && !Params().IsRegTestNet()) {
            return nullptr;
        }

        const bool fDeferGuardForLocalPoSAuction =
            fProofOfStake && ownsCoordinator && (GetPoSCoordAuctionWindowMs() > 0);
        if (!fDeferGuardForLocalPoSAuction) {
            if (!proposalGuard.Acquire(pblock->hashPrevBlock, expectedCoordinator)) {
                LogPrint(BCLog::MASTERNODE, "CreateNewBlock: Another thread is already producing or has produced a block for parent %s and coordinator %s; deferring duplicate block.\n",
                         pblock->hashPrevBlock.ToString(), expectedCoordinator.GetID().ToString());
                return nullptr;
            }
        } else {
            if ((IsParentBlockProducedOrInFlight(pblock->hashPrevBlock, expectedCoordinator) &&
                 !HasOpenPoSCoordAuction(pblock->hashPrevBlock, expectedCoordinator)) ||
                HasLocalCandidateInPoSCoordAuction(pblock->hashPrevBlock, expectedCoordinator)) {
                LogPrint(BCLog::MASTERNODE, "CreateNewBlock: PoS coordinator auction slot unavailable or local candidate already submitted for parent %s and coordinator %s.\n",
                         pblock->hashPrevBlock.ToString(), expectedCoordinator.GetID().ToString());
                return nullptr;
            }
        }
    }

    // Depending on the tip height, try to find a coinstake who solves the block or create a coinbase tx.
    CScript effectiveScriptPubKey = scriptPubKeyIn;
    if (pblock->nVersion >= 12 && !fProofOfStake && expectedCoordinator.IsValid() &&
        (effectiveScriptPubKey.empty() || effectiveScriptPubKey == (CScript() << OP_TRUE))) {
        bool resolvedMnCollateralScript = false;
        if (deterministicMNManager) {
            const dip3::CDeterministicMNListCPtr mnList = deterministicMNManager->GetListForBlockPtr(pindexPrev);
            const dip3::CDeterministicMN* dmn = mnList->GetMNByOwner(expectedCoordinator);
            if (dmn && !dmn->state.scriptPayout.empty()) {
                effectiveScriptPubKey = dmn->state.scriptPayout;
                resolvedMnCollateralScript = true;
            }
        }
        if (!resolvedMnCollateralScript) {
            effectiveScriptPubKey = GetScriptForDestination(expectedCoordinator.GetID());
        }
    }

    const std::vector<CPubKey>* pvValidMiners = (pblock->nVersion >= 12) ? &vValidSolutionMiners : nullptr;
    const CPubKey* pCoordKey = (pblock->nVersion >= 12 && expectedCoordinator.IsValid()) ? &expectedCoordinator : nullptr;
    if (!(fProofOfStake ? SolveProofOfStake(pblock, pindexPrev, pwallet, availableCoins, pvValidMiners, pCoordKey)
                        : CreateCoinbaseTx(pblock, effectiveScriptPubKey, pindexPrev, pvValidMiners, pCoordKey))) {
        return nullptr;
    }
    if (!fProofOfStake)
        UpdateTime(pblock, pindexPrev);

    if (pblock->nVersion >= 12) {
        LogPrint(BCLog::MASTERNODE, "CreateNewBlock: SelectAdamNodes succeeded. elected %d miners. seed:%s\n", vExpectedMiners.size(), adamSeed.ToString());
        pblock->vAdamMiners = vExpectedMiners;
    }


    pblocktemplate->vTxFees.push_back(-1);   // updated at end
    pblocktemplate->vTxSigOps.push_back(-1); // updated at end

    // Largest block you're willing to create
    unsigned int nBlockMaxSize = std::min((unsigned int)GetArg("-blockmaxsize", DEFAULT_BLOCK_MAX_SIZE), MAX_BLOCK_SIZE_CURRENT);
    nBlockMaxSize = std::max((unsigned int)1000, nBlockMaxSize);

    // How much of the block should be dedicated to high-priority transactions,
    // included regardless of the fees they pay
    unsigned int nBlockPrioritySize = GetArg("-blockprioritysize", DEFAULT_BLOCK_PRIORITY_SIZE);
    nBlockPrioritySize = std::min(nBlockMaxSize, nBlockPrioritySize);

    // Minimum block size you want to create; block will be filled with free transactions
    // until there are no more or the block reaches this size:
    unsigned int nBlockMinSize = GetArg("-blockminsize", DEFAULT_BLOCK_MIN_SIZE);
    nBlockMinSize = std::min(nBlockMaxSize, nBlockMinSize);

    // Collect memory pool transactions into the block
    CAmount nFees = 0;

    {
        LOCK2(cs_main, mempool.cs);
        if (pindexPrev != chainActive.Tip() || !pcoinsTip || pcoinsTip->GetBestBlock() != pindexPrev->GetBlockHash()) {
            LogPrint(BCLog::STAKING, "CreateNewBlock: Chain tip advanced before mempool/ConnectBlock assembly; aborting stale template.\n");
            return nullptr;
        }
        CCoinsViewCache view(pcoinsTip);

        if (fProofOfStake && pblock->vtx.size() > 1) {
            const CTransaction& txCoinStake = pblock->vtx[1];
            for (const CTxIn& txin : txCoinStake.vin) {
                if (!view.HaveCoin(txin.prevout)) {
                    nMintableLastCheck.store(0);
                    return nullptr;
                }
            }
            UpdateCoins(txCoinStake, view, nHeight);
        }

        dip3::CDeterministicMNListCPtr baseBlockMNList;
        std::unique_ptr<dip3::CDeterministicMNList> mutableBlockMNList;
        const bool fTrackBlockMNList = (deterministicMNManager != nullptr);
        if (fTrackBlockMNList) {
            baseBlockMNList = deterministicMNManager->GetListForBlockPtr(pindexPrev);
        }
        std::set<COutPoint> protectedNewProTxCollaterals;
        std::set<COutPoint> seenProRegCollaterals;
        std::set<CPubKey> seenProRegOwners;
        std::set<CBLSPubKey> seenProRegOperators;
        std::set<uint256> seenProTxUpdates;

        // Priority order to process transactions
        std::list<COrphan> vOrphan; // list memory doesn't move
        std::map<uint256, std::vector<COrphan*> > mapDependers;
        bool fPrintPriority = GetBoolArg("-printpriority", DEFAULT_PRINTPRIORITY);

        // This vector will be sorted into a priority queue:
        std::vector<TxPriority> vecPriority;
        vecPriority.reserve(mempool.mapTx.size());
        for (CTxMemPool::indexed_transaction_set::iterator mi = mempool.mapTx.begin();
             mi != mempool.mapTx.end(); ++mi) {
            const CTransaction& tx = mi->GetTx();
            if (tx.IsCoinBase() || tx.IsCoinStake() || !IsFinalTx(tx, nHeight)){
                continue;
            }

            COrphan* porphan = NULL;
            double dPriority = 0;
            CAmount nTotalIn = 0;
            bool fMissingInputs = false;

            const bool fZeroCoinPoW = IsZeroCoinPoWTransaction(tx);
            for (const CTxIn& txin : tx.vin) {
                if (fZeroCoinPoW) {
                    continue;
                }
                // Read prev transaction
                if (!view.HaveCoin(txin.prevout)) {
                    // This should never happen; all transactions in the memory
                    // pool should connect to either transactions in the chain
                    // or other transactions in the memory pool.
                    if (!mempool.mapTx.count(txin.prevout.hash)) {
                        LogPrintf("ERROR: mempool transaction missing input\n");
                        fMissingInputs = true;
                        if (porphan)
                            vOrphan.pop_back();
                        break;
                    }

                    // Has to wait for dependencies
                    if (!porphan) {
                        // Use list for automatic deletion
                        vOrphan.push_back(COrphan(&tx));
                        porphan = &vOrphan.back();
                    }
                    mapDependers[txin.prevout.hash].push_back(porphan);
                    porphan->setDependsOn.insert(txin.prevout.hash);
                    nTotalIn += mempool.mapTx.find(txin.prevout.hash)->GetTx().vout[txin.prevout.n].nValue;
                    continue;
                }

                const Coin& coin = view.AccessCoin(txin.prevout);
                assert(!coin.IsSpent());

                CAmount nValueIn = coin.out.nValue;
                nTotalIn += nValueIn;

                int nConf = nHeight - coin.nHeight;

                dPriority = double_safe_addition(dPriority, ((double)nValueIn * nConf));
            }
            if (fMissingInputs) continue;

            // Priority is sum(valuein * age) / modified_txsize
            unsigned int nTxSize = ::GetVirtualTransactionSize(tx);
            dPriority = tx.ComputePriority(dPriority, nTxSize);

            uint256 hash = tx.GetHash();
            mempool.ApplyDeltas(hash, dPriority, nTotalIn);

            CFeeRate feeRate(nTotalIn - tx.GetValueOut(), nTxSize);
            if (!mi->IsDirty() && mi->GetCountWithDescendants() > 1 && mi->GetSizeWithDescendants() > 0) {
                CFeeRate descFeeRate(mi->GetFeesWithDescendants(), mi->GetSizeWithDescendants());
                if (descFeeRate > feeRate) {
                    feeRate = descFeeRate;
                }
            }

            if (porphan) {
                porphan->dPriority = dPriority;
                porphan->feeRate = feeRate;
            } else
                vecPriority.push_back(TxPriority(dPriority, feeRate, &mi->GetTx()));
        }

        // Collect transactions into block
        const uint64_t nBlockMaxWeight = std::min<uint64_t>(static_cast<uint64_t>(nBlockMaxSize) * WITNESS_SCALE_FACTOR, MAX_BLOCK_WEIGHT);
        uint64_t nBlockWeight = 4000;
        uint64_t nBlockTx = 0;
        int64_t nBlockSigOpsCost = 400;
        for (const CTransaction& existingTx : pblock->vtx) {
            nBlockSigOpsCost += static_cast<int64_t>(GetLegacySigOpCount(existingTx)) * WITNESS_SCALE_FACTOR;
        }
        int nZeroCoinTxInBlock = 0;
        std::map<CBLSPubKey, CPubKey> seenBlockRegBls;
        int nCoinLockTxInBlock = 0;
        for (const CTransaction& existingTx : pblock->vtx) {
                bool fCountedCoinLock = false;
                for (const CTxOut& txout : existingTx.vout) {
                    std::vector<unsigned char> vchNonce;
                    uint256 hashChallenge;
                    CPubKey regPubKey;
                    int64_t nRegLockTime = 0;
                    CKeyID regKeyId;
                    CBLSPubKey regBlsPk;
                    CBLSSignature regBlsPoP;
                    if (MatchCoinLockRegistration(txout.scriptPubKey, regPubKey, nRegLockTime, regKeyId, &regBlsPk, &regBlsPoP)) {
                        if (regBlsPk.IsValid()) seenBlockRegBls.emplace(regBlsPk, regPubKey);
                        if (!fCountedCoinLock) {
                            nCoinLockTxInBlock++;
                            fCountedCoinLock = true;
                        }
                    } else if (MatchPoWLockRegistration(txout.scriptPubKey, vchNonce, hashChallenge, regPubKey, nRegLockTime, regKeyId, &regBlsPk, &regBlsPoP)) {
                        if (regBlsPk.IsValid()) seenBlockRegBls.emplace(regBlsPk, regPubKey);
                    }
                }
        }
        bool fSortedByFee = (nBlockPrioritySize <= 0);

        TxPriorityCompare comparer(fSortedByFee);
        std::make_heap(vecPriority.begin(), vecPriority.end(), comparer);

        while (!vecPriority.empty()) {
            // Take highest priority transaction off the priority queue:
            double dPriority = vecPriority.front().get<0>();
            CFeeRate feeRate = vecPriority.front().get<1>();
            const CTransaction& tx = *(vecPriority.front().get<2>());

            std::pop_heap(vecPriority.begin(), vecPriority.end(), comparer);
            vecPriority.pop_back();

            // Size limits
            int64_t nTxWeight = GetTransactionWeight(tx);
            if (nBlockWeight + nTxWeight >= nBlockMaxWeight)
                continue;

            // Legacy limits on sigOps:
            int64_t nTxSigOpsCost = static_cast<int64_t>(GetLegacySigOpCount(tx)) * WITNESS_SCALE_FACTOR;
            if (nBlockSigOpsCost + nTxSigOpsCost > MAX_BLOCK_SIGOPS_COST)
                continue;

            const bool fZeroCoinPoW = IsZeroCoinPoWTransaction(tx);
            if (fZeroCoinPoW && nZeroCoinTxInBlock >= 1)
                continue;

            bool fHasCoinLockOutput = false;
            std::vector<std::pair<CBLSPubKey, CPubKey>> vTxRegBlsKeys;
            {
                int nCoinLockOutputsInTx = 0;
                bool fInvalidRegLockTx = false;
                for (const CTxOut& txout : tx.vout) {
                    std::vector<unsigned char> vchNonce;
                    uint256 hashChallenge;
                    CPubKey regPubKey;
                    int64_t nRegLockTime = 0;
                    CKeyID regKeyId;
                    CBLSPubKey regBlsPk;
                    CBLSSignature regBlsPoP;
                    if (MatchCoinLockRegistration(txout.scriptPubKey, regPubKey, nRegLockTime, regKeyId, &regBlsPk, &regBlsPoP)) {
                        if (txout.nValue < MINER_REGISTRATION_LOCK_AMOUNT) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        std::string strBlsErr;
                        if (!CheckRegistrationBlsBinding(regPubKey, regBlsPk, regBlsPoP, nHeight, pindexPrev, pcoinsTip, true, strBlsErr)) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        if (regBlsPk.IsValid()) {
                            auto itSeen = seenBlockRegBls.find(regBlsPk);
                            if (itSeen != seenBlockRegBls.end() && itSeen->second != regPubKey) {
                                fInvalidRegLockTx = true;
                                break;
                            }
                            vTxRegBlsKeys.emplace_back(regBlsPk, regPubKey);
                        }
                        nCoinLockOutputsInTx++;
                    } else if (MatchPoWLockRegistration(txout.scriptPubKey, vchNonce, hashChallenge, regPubKey, nRegLockTime, regKeyId, &regBlsPk, &regBlsPoP)) {
                        if (!fZeroCoinPoW || txout.nValue > 0) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        std::string strBlsErr;
                        if (!CheckRegistrationBlsBinding(regPubKey, regBlsPk, regBlsPoP, nHeight, pindexPrev, pcoinsTip, true, strBlsErr)) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        if (vchNonce.size() != 4) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        const uint32_t nRegNonce = (uint32_t)vchNonce[0] | ((uint32_t)vchNonce[1] << 8) |
                                                   ((uint32_t)vchNonce[2] << 16) | ((uint32_t)vchNonce[3] << 24);
                        const CBlockIndex* pindexChal = nullptr;
                        {
                            auto miChal = mapBlockIndex.find(hashChallenge);
                            if (miChal != mapBlockIndex.end()) {
                                pindexChal = miChal->second;
                            }
                        }
                        if (nHeight >= 1) {
                            const int nMaxWindow = GetZeroCoinChallengeWindow(nHeight);
                            const bool fChalValid =
                                pindexChal != nullptr && pindexPrev != nullptr &&
                                pindexChal->nHeight >= 0 && pindexChal->nHeight <= pindexPrev->nHeight &&
                                pindexPrev->GetAncestor(pindexChal->nHeight) == pindexChal &&
                                pindexChal->nHeight >= nHeight - nMaxWindow && pindexChal->nHeight < nHeight;
                            if (!fChalValid) {
                                fInvalidRegLockTx = true;
                                break;
                            }
                        }
                        const uint256 zeroCoinPowTarget = GetAdaptiveZeroCoinPoWLimit(nHeight, pindexChal);
                        if (ComputeZeroCoinRegistrationHash(nRegNonce, hashChallenge, regPubKey, regBlsPk) > zeroCoinPowTarget) {
                            fInvalidRegLockTx = true;
                            break;
                        }
                        if (regBlsPk.IsValid()) {
                            auto itSeen = seenBlockRegBls.find(regBlsPk);
                            if (itSeen != seenBlockRegBls.end() && itSeen->second != regPubKey) {
                                fInvalidRegLockTx = true;
                                break;
                            }
                            vTxRegBlsKeys.emplace_back(regBlsPk, regPubKey);
                        }
                    }
                }
                if (fInvalidRegLockTx)
                    continue;
                if (nCoinLockOutputsInTx > 1)
                    continue;
                if (nCoinLockOutputsInTx > 0) {
                    if (nCoinLockTxInBlock >= ADAM_MAX_COIN_LOCK_TX_PER_BLOCK)
                        continue;
                    fHasCoinLockOutput = true;
                }
            }

            // Skip free transactions if we're past the minimum block size:
            const uint256& hash = tx.GetHash();
            double dPriorityDelta = 0;
            CAmount nFeeDelta = 0;
            mempool.ApplyDeltas(hash, dPriorityDelta, nFeeDelta);
            if (!fZeroCoinPoW && fSortedByFee && (dPriorityDelta <= 0) && (nFeeDelta <= 0) && (feeRate < ::minRelayTxFee) && (nBlockWeight + nTxWeight >= static_cast<uint64_t>(nBlockMinSize) * WITNESS_SCALE_FACTOR))
                continue;

            // Prioritise by fee once past the priority size or we run out of high-priority
            // transactions:
            if (!fSortedByFee && !fZeroCoinPoW &&
                ((nBlockWeight + nTxWeight >= static_cast<uint64_t>(nBlockPrioritySize) * WITNESS_SCALE_FACTOR) || !AllowFree(dPriority))) {
                fSortedByFee = true;
                comparer = TxPriorityCompare(fSortedByFee);
                std::make_heap(vecPriority.begin(), vecPriority.end(), comparer);
            }

            if (!fZeroCoinPoW && !view.HaveInputs(tx))
                continue;

            if (!CheckSequenceLocks(tx, view, pindexPrev))
                continue;

            if (fHasCoinLockOutput && !fZeroCoinPoW) {
                bool fImmatureRegInput = false;
                for (const CTxIn& txin : tx.vin) {
                    const Coin& coin = view.AccessCoin(txin.prevout);
                    if (coin.IsSpent() || nHeight - static_cast<int>(coin.nHeight) < ADAM_COIN_LOCK_MIN_INPUT_DEPTH) {
                        fImmatureRegInput = true;
                        break;
                    }
                }
                if (fImmatureRegInput)
                    continue;
            }

            CAmount nTxFees = fZeroCoinPoW ? 0 : (view.GetValueIn(tx) - tx.GetValueOut());

            // Note that flags: we don't want to set mempool/IsStandard()
            // policy here, but we still have to ensure that the block we
            // create only contains transactions that are valid in new blocks.

            CValidationState state;
            PrecomputedTransactionData precomTxData(tx);
            CBlockIndex blockDummyIndex;
            blockDummyIndex.pprev = pindexPrev;
            blockDummyIndex.nHeight = nHeight;
            const unsigned int blockScriptFlags = GetBlockScriptFlags(&blockDummyIndex, Params().GetConsensus());

            if (!fZeroCoinPoW) {
                nTxSigOpsCost = GetTransactionSigOpCost(tx, view, blockScriptFlags);
                if (nBlockSigOpsCost + nTxSigOpsCost > MAX_BLOCK_SIGOPS_COST)
                    continue;
            }

            if (!CheckInputs(tx, state, view, true, blockScriptFlags, true, precomTxData))
                continue;

            if (fTrackBlockMNList && !protectedNewProTxCollaterals.empty()) {
                bool fSpendsNewProTxCol = false;
                for (const CTxIn& txin : tx.vin) {
                    if (protectedNewProTxCollaterals.count(txin.prevout) > 0) {
                        fSpendsNewProTxCol = true;
                        break;
                    }
                }
                if (fSpendsNewProTxCol) {
                    continue;
                }
            }

            dip3::ProTxType proType = dip3::PROTX_NONE;
            std::vector<std::pair<CBLSPubKey, CPubKey>> vTxProBlsKeys;
            bool fHasPendingProReg = false;
            COutPoint pendingProRegCol;
            CPubKey pendingProRegOwner;
            CBLSPubKey pendingProRegOp;
            bool fHasPendingProUpdate = false;
            uint256 pendingProUpdateTarget;

            if (fTrackBlockMNList) {
                std::vector<unsigned char> vchProPayload;
                bool fProMalformed = false;
                proType = dip3::ExtractProTxPayload(tx, vchProPayload, fProMalformed);
                if (fProMalformed) {
                    continue;
                }
                if (proType != dip3::PROTX_NONE) {
                    CValidationState proState;
                    const dip3::CDeterministicMNList* pCurBlockMNList = mutableBlockMNList ? mutableBlockMNList.get() : baseBlockMNList.get();
                    if (!deterministicMNManager->CheckSpecialTx(tx, pindexPrev, proState, view, pCurBlockMNList)) {
                        continue;
                    }
                    bool proConflict = false;
                    auto conflictsWithBlockBls = [&](const CBLSPubKey& blsPk, const CPubKey& ownerPk) -> bool {
                        if (!blsPk.IsValid()) {
                            return false;
                        }
                        if (seenProRegOperators.count(blsPk) > 0) {
                            return true;
                        }
                        auto itSeen = seenBlockRegBls.find(blsPk);
                        if (itSeen != seenBlockRegBls.end() && itSeen->second != ownerPk) {
                            return true;
                        }
                        for (const auto& txPair : vTxRegBlsKeys) {
                            if (txPair.first == blsPk && txPair.second != ownerPk) {
                                return true;
                            }
                        }
                        for (const auto& proPair : vTxProBlsKeys) {
                            if (proPair.first == blsPk && proPair.second != ownerPk) {
                                return true;
                            }
                        }
                        return false;
                    };
                    try {
                        CDataStream ds(vchProPayload, SER_NETWORK, PROTOCOL_VERSION);
                        if (proType == dip3::PROTX_REG) {
                            dip3::CProRegTx ptx;
                            ds >> ptx;
                            if (seenProRegCollaterals.count(ptx.collateralOutpoint) ||
                                seenProRegOwners.count(ptx.pubKeyOwner) ||
                                conflictsWithBlockBls(ptx.blsPubKeyOperator, ptx.pubKeyOwner)) {
                                proConflict = true;
                            } else {
                                fHasPendingProReg = true;
                                pendingProRegCol = ptx.collateralOutpoint;
                                pendingProRegOwner = ptx.pubKeyOwner;
                                pendingProRegOp = ptx.blsPubKeyOperator;
                                if (ptx.blsPubKeyOperator.IsValid()) {
                                    vTxProBlsKeys.emplace_back(ptx.blsPubKeyOperator, ptx.pubKeyOwner);
                                }
                            }
                        } else if (proType == dip3::PROTX_UPREG) {
                            dip3::CProUpRegTx upRegPtx;
                            ds >> upRegPtx;
                            const dip3::CDeterministicMN* pMn = pCurBlockMNList ? pCurBlockMNList->GetMN(upRegPtx.proTxHash) : nullptr;
                            if (!pMn || seenProTxUpdates.count(upRegPtx.proTxHash)) {
                                proConflict = true;
                            } else if (upRegPtx.blsPubKeyOperator != pMn->state.blsPubKeyOperator &&
                                       conflictsWithBlockBls(upRegPtx.blsPubKeyOperator, pMn->state.pubKeyOwner)) {
                                proConflict = true;
                            } else {
                                fHasPendingProUpdate = true;
                                pendingProUpdateTarget = upRegPtx.proTxHash;
                                if (upRegPtx.blsPubKeyOperator != pMn->state.blsPubKeyOperator &&
                                    upRegPtx.blsPubKeyOperator.IsValid()) {
                                    vTxProBlsKeys.emplace_back(upRegPtx.blsPubKeyOperator, pMn->state.pubKeyOwner);
                                }
                            }
                        } else if (proType == dip3::PROTX_UPSERV || proType == dip3::PROTX_UPREV) {
                            uint256 targetProTxHash;
                            uint16_t nVer = 0;
                            ds >> nVer >> targetProTxHash;
                            if (seenProTxUpdates.count(targetProTxHash)) {
                                proConflict = true;
                            } else {
                                fHasPendingProUpdate = true;
                                pendingProUpdateTarget = targetProTxHash;
                            }
                        }
                    } catch (...) {
                        proConflict = true;
                    }
                    if (proConflict) {
                        continue;
                    }
                }
            }

            if (fTrackBlockMNList) {
                bool fMayMutateMNList = (proType != dip3::PROTX_NONE);
                const dip3::CDeterministicMNList* pCurBlockMNList = mutableBlockMNList ? mutableBlockMNList.get() : baseBlockMNList.get();
                if (!fMayMutateMNList && !tx.IsCoinBase() && pCurBlockMNList) {
                    for (const CTxIn& txin : tx.vin) {
                        if (pCurBlockMNList->HasCollateral(txin.prevout)) {
                            fMayMutateMNList = true;
                            break;
                        }
                    }
                }
                if (fMayMutateMNList && pCurBlockMNList) {
                    dip3::CDeterministicMNList nextMNList(*pCurBlockMNList);
                    std::set<COutPoint> nextProtected = protectedNewProTxCollaterals;
                    if (!deterministicMNManager->ApplySpecialTxToList(tx, nHeight, nextMNList, &nextProtected)) {
                        continue;
                    }
                    mutableBlockMNList.reset(new dip3::CDeterministicMNList(std::move(nextMNList)));
                    protectedNewProTxCollaterals = std::move(nextProtected);
                }
            }

            UpdateCoins(tx, view, nHeight);
            if (fZeroCoinPoW)
                nZeroCoinTxInBlock++;
            if (fHasCoinLockOutput)
                nCoinLockTxInBlock++;
            for (const auto& blsPair : vTxRegBlsKeys) {
                seenBlockRegBls.emplace(blsPair.first, blsPair.second);
            }
            for (const auto& proPair : vTxProBlsKeys) {
                seenBlockRegBls.emplace(proPair.first, proPair.second);
            }
            if (fHasPendingProReg) {
                seenProRegCollaterals.insert(pendingProRegCol);
                seenProRegOwners.insert(pendingProRegOwner);
                seenProRegOperators.insert(pendingProRegOp);
            }
            if (fHasPendingProUpdate) {
                seenProTxUpdates.insert(pendingProUpdateTarget);
            }

            // Added
            pblock->vtx.push_back(tx);
            pblocktemplate->vTxFees.push_back(nTxFees);
            pblocktemplate->vTxSigOps.push_back(nTxSigOpsCost);
            nBlockWeight += nTxWeight;
            ++nBlockTx;
            nBlockSigOpsCost += nTxSigOpsCost;
            nFees += nTxFees;

            if (fPrintPriority) {
                LogPrintf("priority %.1f fee %s txid %s\n",
                    dPriority, feeRate.ToString(), tx.GetHash().ToString());
            }

            // Add transactions that depend on this one to the priority queue
            if (mapDependers.count(hash)) {
                for (COrphan* porphan : mapDependers[hash]) {
                    if (!porphan->setDependsOn.empty()) {
                        porphan->setDependsOn.erase(hash);
                        if (porphan->setDependsOn.empty()) {
                            vecPriority.push_back(TxPriority(porphan->dPriority, porphan->feeRate, porphan->ptx));
                            std::push_heap(vecPriority.begin(), vecPriority.end(), comparer);
                        }
                    }
                }
            }
        }

        if (!fProofOfStake && nFees > 0) {
            // Coinbase gets transaction fees; split proportionally if coordinator is a Shared/operator MN.
            CMutableTransaction txCoinbase(pblock->vtx[0]);
            bool fFeesDistributed = false;
            if (pblock->nVersion >= 12 && expectedCoordinator.IsValid() && deterministicMNManager) {
                const dip3::CDeterministicMNListCPtr coordList = deterministicMNManager->GetListForBlockPtr(pindexPrev);
                const dip3::CDeterministicMN* dmn = coordList ? coordList->GetMNByOwner(expectedCoordinator) : nullptr;
                if (dmn && (dmn->state.vPayees.size() > 1 ||
                            (dmn->state.nOperatorReward > 0 && dmn->state.nOperatorReward <= 10000 && !dmn->state.scriptOperatorPayout.empty()))) {
                    std::map<CScript, CAmount> mapFeeShares;
                    CAmount nOwnerFee = nFees;
                    CTxDestination opDest;
                    if (dmn->state.nOperatorReward > 0 && dmn->state.nOperatorReward <= 10000 &&
                        !dmn->state.scriptOperatorPayout.empty() &&
                        ExtractDestination(dmn->state.scriptOperatorPayout, opDest)) {
                        const CAmount nOpFee = static_cast<CAmount>(
                            (static_cast<unsigned __int128>(nFees) * dmn->state.nOperatorReward) / dip3::SHARED_MN_TOTAL_BPS);
                        if (nOpFee > 0) {
                            mapFeeShares[dmn->state.scriptOperatorPayout] += nOpFee;
                            nOwnerFee -= nOpFee;
                        }
                    }
                    if (!dmn->state.vPayees.empty() && nOwnerFee > 0) {
                        std::vector<CAmount> vPayeeFees(dmn->state.vPayees.size(), 0);
                        CAmount nSumDistributed = 0;
                        for (size_t idx = 0; idx < dmn->state.vPayees.size(); ++idx) {
                            vPayeeFees[idx] = static_cast<CAmount>(
                                (static_cast<unsigned __int128>(nOwnerFee) * dmn->state.vPayees[idx].nShareBps) / dip3::SHARED_MN_TOTAL_BPS);
                            nSumDistributed += vPayeeFees[idx];
                        }
                        vPayeeFees[0] += (nOwnerFee - nSumDistributed);
                        for (size_t idx = 0; idx < dmn->state.vPayees.size(); ++idx) {
                            if (vPayeeFees[idx] > 0) {
                                mapFeeShares[dmn->state.vPayees[idx].scriptPubKey] += vPayeeFees[idx];
                            }
                        }
                    }
                    if (!mapFeeShares.empty() && txCoinbase.vout.size() >= mapFeeShares.size()) {
                        CAmount nMatchedSum = 0;
                        size_t matchedScripts = 0;
                        for (size_t idx = 0; idx < mapFeeShares.size(); ++idx) {
                            auto it = mapFeeShares.find(txCoinbase.vout[idx].scriptPubKey);
                            if (it != mapFeeShares.end()) {
                                nMatchedSum += it->second;
                                ++matchedScripts;
                            }
                        }
                        if (matchedScripts == mapFeeShares.size() && nMatchedSum == nFees) {
                            for (size_t idx = 0; idx < mapFeeShares.size(); ++idx) {
                                txCoinbase.vout[idx].nValue += mapFeeShares.at(txCoinbase.vout[idx].scriptPubKey);
                            }
                            fFeesDistributed = true;
                        }
                    }
                }
            }
            if (!fFeesDistributed) {
                txCoinbase.vout[0].nValue += nFees;
            }
            pblock->vtx[0] = txCoinbase;
            pblocktemplate->vTxFees[0] = -nFees;
        } else if (!fProofOfStake) {
            pblocktemplate->vTxFees[0] = 0;
        }

        nLastBlockTx = nBlockTx;
        nLastBlockSize = nBlockWeight / WITNESS_SCALE_FACTOR;
        LogPrintf("%s : total weight %u\n", __func__, (unsigned int)nBlockWeight);

        // Fill in header
        pblock->hashPrevBlock = pindexPrev->GetBlockHash();
        if (!fProofOfStake && pblock->nVersion < 12)
            UpdateTime(pblock, pindexPrev);
        pblock->nBits = GetNextWorkRequired(pindexPrev, pblock);
        pblock->nNonce = 0;

        pblocktemplate->vTxSigOps[0] = static_cast<int64_t>(GetLegacySigOpCount(pblock->vtx[0])) * WITNESS_SCALE_FACTOR;

        if (fProofOfStake || pblock->nVersion >= 12) {
            pblock->hashMerkleRoot = BlockMerkleRoot(*pblock);
        }
        if (pblock->nVersion >= 12) {
            adamSeed = GetAdamSeed(pindexPrev);
        }
    } // Release cs_main and mempool.cs before wallet signing / TestBlockValidity to preserve lock order

#ifdef ENABLE_WALLET
    if (fProofOfStake && nFees > 0 && pwallet &&
        pblock->vtx.size() >= 2 && pblock->vtx[1].vout.size() >= 2) {
        CMutableTransaction txCoinStake(pblock->vtx[1]);
        txCoinStake.vout[1].nValue += nFees;
        {
            LOCK(pwallet->cs_wallet);
            for (unsigned int nIn = 0; nIn < txCoinStake.vin.size(); ++nIn) {
                const CWalletTx* wtx = pwallet->GetWalletTx(txCoinStake.vin[nIn].prevout.hash);
                if (!wtx || !SignSignature(*pwallet, *wtx, txCoinStake, nIn, SIGHASH_ALL)) {
                    LogPrintf("CreateNewBlock: Failed to re-sign PoS coinstake after adding fees (%s).\n", FormatMoney(nFees));
                    return nullptr;
                }
            }
        }
        pblock->vtx[1] = CTransaction(txCoinStake);
        pblock->hashMerkleRoot = BlockMerkleRoot(*pblock);
    }
#endif

    pblocktemplate->vchCoinbaseCommitment = GenerateCoinbaseCommitment(*pblock, pindexPrev, Params().GetConsensus());

    if (pblock->nVersion >= 12) {
        bool fSignedLocally = false;
        if (expectedCoordinator.IsValid()) {
            CKey coordKey;
            CBLSSecretKey blsKey;
            bool fOpOnly = false;
            bool gotKey = ResolveLocalSigningKey(expectedCoordinator, pwallet, nHeight, coordKey, blsKey, fOpOnly, pindexPrev);
            if (gotKey && blsKey.IsValid()) {
                if (fProofOfStake && GetPoSCoordAuctionWindowMs() > 0) {
                    fNeedsLocalPoSCoordAuction = true;
                    localAuctionCoordKey = coordKey;
                    localAuctionBlsKey = blsKey;
                    fLocalAuctionOpOnly = fOpOnly;
                } else {
                    if (SignAdamOrDip3(adamSeed, coordKey, blsKey, fOpOnly, pblock->vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF))) {
                        LogPrint(BCLog::MASTERNODE, "CreateNewBlock: Signed block VRF proof for TestBlockValidity, seed: %s, size=%d\n", adamSeed.ToString(), pblock->vAdamVRFProof.size());
                    } else {
                        LogPrintf("CreateNewBlock ERROR: Failed to sign block VRF proof!\n");
                    }
                    if (SignAdamOrDip3(pblock->GetHash(), coordKey, blsKey, fOpOnly, pblock->vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD))) {
                        LogPrint(BCLog::MASTERNODE, "CreateNewBlock: Signed block header for TestBlockValidity, hash: %s, size=%d\n", pblock->GetHash().ToString(), pblock->vAdamCoordinatorSig.size());
                        fSignedLocally = !pblock->vAdamVRFProof.empty();
                    } else {
                        LogPrintf("CreateNewBlock ERROR: Failed to sign block header!\n");
                    }
                }
            } else if (!fOpOnly && HasCoordinatorKey(expectedCoordinator, pwallet, coordKey)) {
                LogPrintf("CreateNewBlock ERROR: Cannot sign block VRF proof or header because no direct BLS key is associated with coordinator key %s\n", expectedCoordinator.GetID().ToString());
            }
            coordKey = CKey();
            blsKey.Reset();
        }
        if (!fNeedsLocalPoSCoordAuction && !fSignedLocally && fProofOfStake && expectedCoordinator.IsValid() && pwallet != nullptr && g_connman != nullptr) {
            fNeedsRemotePoSCoordSig = true;
        } else if (!fNeedsLocalPoSCoordAuction && !fNeedsRemotePoSCoordSig && (pblock->vAdamVRFProof.empty() || pblock->vAdamCoordinatorSig.empty()) && !Params().IsRegTestNet()) {
            LogPrintf("CreateNewBlock: Coordinator signature or VRF proof missing for %s, aborting block template.\n",
                expectedCoordinator.GetID().ToString());
            return nullptr;
        }
    }

    if (!fNeedsRemotePoSCoordSig && !fNeedsLocalPoSCoordAuction) {
        if (fProofOfStake) {
            LogPrintf("CPUMiner : proof-of-stake block found %s \n", pblock->GetHash().GetHex());
            if (!SignBlock(*pblock, *pwallet, nHeight)) {
                LogPrintf("%s: Signing new block with UTXO key failed \n", __func__);
                return nullptr;
            }
        }

        LOCK(cs_main);
        if (pindexPrev != chainActive.Tip() || !pcoinsTip || pcoinsTip->GetBestBlock() != pindexPrev->GetBlockHash()) {
            return nullptr;
        }
        CValidationState state;
        if (!TestBlockValidity(state, *pblock, pindexPrev, false, false)) {
            if (state.GetRejectReason() != "time-too-new") {
                LogPrintf("CreateNewBlock() : TestBlockValidity failed before quorum signing (%s)\n", state.GetRejectReason());
            }
            nMintableLastCheck.store(0);
            return nullptr;
        }
    } else {
        LOCK(cs_main);
        if (pindexPrev != chainActive.Tip() || !pcoinsTip || pcoinsTip->GetBestBlock() != pindexPrev->GetBlockHash()) {
            return nullptr;
        }
        CValidationState state;
        CCoinsViewCache viewNew(pcoinsTip);
        const uint256 hashDummy = pblock->GetHash();
        CBlockIndex indexDummy(*pblock);
        indexDummy.phashBlock = &hashDummy;
        indexDummy.pprev = pindexPrev;
        indexDummy.nHeight = nHeight;
        if (!CheckBlock(*pblock, state, false, true, false, pcoinsTip) ||
            !ContextualCheckBlock(*pblock, state, pindexPrev) ||
            !ConnectBlock(*pblock, state, &indexDummy, viewNew, true, true)) {
            LogPrintf("CreateNewBlock() : Pre-validation failed before PoS coordinator %s (%s)\n",
                fNeedsLocalPoSCoordAuction ? "auction" : "signature request", FormatStateMessage(state));
            nMintableLastCheck.store(0);
            return nullptr;
        }
        if (fNeedsLocalPoSCoordAuction && !ComputeBlockPoSKernelScore(*pblock, pindexPrev, pcoinsTip, localAuctionScore)) {
            LogPrintf("CreateNewBlock() : ComputeBlockPoSKernelScore failed for local PoS auction draft at height %d\n", nHeight);
            return nullptr;
        }
    }

    if (fNeedsLocalPoSCoordAuction) {
        const uint256 localReqHash = ComputePoSCoordRequestHash(*pblock, expectedCoordinator);
        const bool fSubmitted = SubmitPoSCoordAuctionCandidate(
            *pblock, localReqHash, expectedCoordinator, adamSeed, nHeight,
            localAuctionCoordKey, localAuctionBlsKey, fLocalAuctionOpOnly,
            localAuctionScore, /*fIsLocal=*/true);
        localAuctionCoordKey = CKey();
        localAuctionBlsKey.Reset();
        if (!fSubmitted) {
            LogPrintf("CreateNewBlock: Local PoS auction candidate could not enter slot for height %d (req=%s)\n",
                nHeight, localReqHash.ToString());
            return nullptr;
        }
        if (!WaitForLocalPoSCoordAuctionResult(
                pblock->hashPrevBlock, expectedCoordinator, localReqHash, pindexPrev,
                pblock->vAdamVRFProof, pblock->vAdamCoordinatorSig)) {
            LogPrintf("CreateNewBlock: Local PoS auction candidate yielded to stronger kernel or timed out (height=%d, req=%s)\n",
                nHeight, localReqHash.ToString());
            return nullptr;
        }
        LogPrintf("CPUMiner : proof-of-stake block found %s \n", pblock->GetHash().GetHex());
        if (!SignBlock(*pblock, *pwallet, nHeight)) {
            LogPrintf("%s: Signing local auction-winning PoS block with UTXO key failed\n", __func__);
            return nullptr;
        }
        {
            LOCK(cs_main);
            if (pindexPrev != GetChainTip()) {
                return nullptr;
            }
            CValidationState state;
            if (!TestBlockValidity(state, *pblock, pindexPrev, false, false)) {
                if (state.GetRejectReason() != "time-too-new") {
                    LogPrintf("CreateNewBlock() : TestBlockValidity failed after local PoS auction win (%s)\n", state.GetRejectReason());
                }
                nMintableLastCheck.store(0);
                return nullptr;
            }
        }
    }

    if (fNeedsRemotePoSCoordSig) {
        uint256 reqHash = ComputePoSCoordRequestHash(*pblock, expectedCoordinator);
        std::vector<unsigned char> vchStakerAuthSig;
        if (!SignPoSCoordRequest(*pblock, reqHash, *pwallet, vchStakerAuthSig, nHeight)) {
            LogPrintf("CreateNewBlock: SignPoSCoordRequest failed for PoS draft on height %d\n", nHeight);
            return nullptr;
        }
        RecordSeenPoSCoordReq(reqHash, expectedCoordinator, *pblock, adamSeed);

        CPoSCoordSignRequestMsg reqMsg;
        reqMsg.block = *pblock;
        reqMsg.targetCoordinator = expectedCoordinator;
        reqMsg.vchStakerAuthSig = std::move(vchStakerAuthSig);

        LogPrintf("CreateNewBlock: Requesting cooperative PoS coordinator co-signature from %s (req=%s, height=%d)\n",
            expectedCoordinator.GetID().ToString(), reqHash.ToString(), nHeight);

        g_connman->ForEachNode([&reqMsg](CNode* pnode) {
            if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                return;
            }
            g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDREQ, reqMsg));
        });

        const int64_t nCoordWaitStartMs = GetTimeMillis();
        static constexpr int64_t nCoordMaxWaitMs = 6000; // 6.0s max so PROPOSEBLOCK still fits cleanly inside the 15s slot
        bool fCoordRebroadcastSent = false;
        bool fGotCoordSig = false;
        while (true) {
            boost::this_thread::interruption_point();
            const uint64_t nPoSSeqBefore = GetPoSCoordSigSeq();
            if (ShutdownRequested() || GetChainTip() != pindexPrev) {
                LogPrintf("CreateNewBlock: Aborting PoS coordinator co-sign wait (shutdown or chain tip updated)\n");
                return nullptr;
            }
            bool fHasCandidateSig = false;
            CPoSCoordSigEntry entry;
            {
                LOCK(cs_pos_coord_sigs);
                auto itSig = mapPoSCoordSigs.find(reqHash);
                if (itSig != mapPoSCoordSigs.end()) {
                    entry = itSig->second;
                    fHasCandidateSig = true;
                }
            }
            if (fHasCandidateSig) {
                pblock->vAdamVRFProof = entry.vAdamVRFProof;
                pblock->vAdamCoordinatorSig = entry.vAdamCoordinatorSig;
                const uint256 blockHashSigned = pblock->GetHash();
                if (VerifyAdamVRFProof(adamSeed, pblock->vAdamVRFProof, expectedCoordinator, nHeight, pindexPrev) &&
                    VerifyAdamCoordinatorSig(*pblock, expectedCoordinator, &blockHashSigned, nHeight, pindexPrev)) {
                    fGotCoordSig = true;
                    LogPrintf("CreateNewBlock: Received valid cooperative PoS coordinator co-signature from %s after %lld ms\n",
                        expectedCoordinator.GetID().ToString(), (long long)(GetTimeMillis() - nCoordWaitStartMs));
                    break;
                } else {
                    pblock->vAdamVRFProof.clear();
                    pblock->vAdamCoordinatorSig.clear();
                    LOCK(cs_pos_coord_sigs);
                    auto itSig = mapPoSCoordSigs.find(reqHash);
                    if (itSig != mapPoSCoordSigs.end()) {
                        mapPoSCoordSigs.erase(itSig);
                    }
                }
            }
            const int64_t nElapsedCoordWaitMs = GetTimeMillis() - nCoordWaitStartMs;
            if (nElapsedCoordWaitMs >= nCoordMaxWaitMs) {
                break;
            }
            if (!fCoordRebroadcastSent && nElapsedCoordWaitMs >= 2500 && g_connman) {
                fCoordRebroadcastSent = true;
                g_connman->ForEachNode([&reqMsg](CNode* pnode) {
                    if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                        return;
                    }
                    g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDREQ, reqMsg));
                });
            }
            WaitPoSCoordSigSince(nPoSSeqBefore, std::min<int64_t>(25, nCoordMaxWaitMs - nElapsedCoordWaitMs));
        }

        if (!fGotCoordSig) {
            LogPrintf("CreateNewBlock: Timed out waiting for PoS coordinator co-signature from %s (req=%s)\n",
                expectedCoordinator.GetID().ToString(), reqHash.ToString());
            return nullptr;
        }

        LogPrintf("CPUMiner : proof-of-stake block found %s \n", pblock->GetHash().GetHex());
        if (!SignBlock(*pblock, *pwallet, nHeight)) {
            LogPrintf("%s: Signing co-signed PoS block with UTXO key failed\n", __func__);
            return nullptr;
        }

        {
            LOCK(cs_main);
            if (pindexPrev != GetChainTip()) {
                return nullptr;
            }
            CValidationState state;
            if (!TestBlockValidity(state, *pblock, pindexPrev, false, false)) {
                if (state.GetRejectReason() != "time-too-new") {
                    LogPrintf("CreateNewBlock() : TestBlockValidity failed after remote PoS coordinator signing (%s)\n", state.GetRejectReason());
                }
                nMintableLastCheck.store(0);
                return nullptr;
            }
        }
    }

    if (pblock->nVersion >= 12 && IsModelDActive(nHeight)) {
        llmq::CQuorum quorum = llmq::GetActiveQuorum(nHeight, pindexPrev);
        if (!quorum.members.empty()) {
            const uint256 blockHash = pblock->GetHash();
            std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vCollectedShares;
            std::set<COutPoint> seenShareOutpoints;
            std::set<CBLSPubKey> seenQuorumBlsKeys;
            auto tryAddShare = [&](const llmq::CQuorumMember& member, const std::vector<unsigned char>& sig) -> bool {
                if (vCollectedShares.size() >= llmq::CQuorumSignature::MAX_QUORUM_MEMBERS || sig.empty() || sig.size() > 512 ||
                    !HasExactBLSSignedDataEncoding(sig)) {
                    return false;
                }
                if (seenShareOutpoints.count(member.collateralOutpoint) > 0) {
                    return false;
                }
                CBLSPubKey blsPk;
                CBLSSignature blsSig;
                if (!VerifyAdamOrDip3Signature(blockHash, member.pubKeyMasternode, sig, nHeight, pindexPrev, &blsPk, &blsSig, BLSDomain::LLMQ_BLOCK) ||
                    !blsPk.IsValid() || !blsSig.IsValid() ||
                    (member.blsPubKey.IsValid() && blsPk != member.blsPubKey) ||
                    !seenQuorumBlsKeys.insert(blsPk).second) {
                    return false;
                }
                seenShareOutpoints.insert(member.collateralOutpoint);
                vCollectedShares.emplace_back(member.collateralOutpoint, sig);
                return true;
            };

            // 1. Try to sign locally first if we hold any member private keys (using KTDIP3 operator BLS or deterministic BLS12-381 + secp256k1 authorization)
            //    The anti-equivocation guard is shared with PROPOSEBLOCK so a hot masternode never signs two competing blocks.
            bool fLocalSignAllowed = true;
            const int64_t nProposalSlot = llmq::ComputeQuorumProposalSlot(
                pindexPrev ? pindexPrev->GetBlockTime() : 0, pblock->GetBlockTime());
            for (const auto& member : quorum.members) {
                CKey key;
                CBLSSecretKey quorumBlsKey;
                bool fOpOnly = false;
                if (ResolveLocalSigningKey(member.pubKeyMasternode, pwallet, nHeight, key, quorumBlsKey, fOpOnly, pindexPrev)) {
                    if (fLocalSignAllowed && !llmq::AllowQuorumSignature(pblock->hashPrevBlock, expectedCoordinator, blockHash, nProposalSlot)) {
                        fLocalSignAllowed = false;
                    }
                    if (!fLocalSignAllowed) break;
                    std::vector<unsigned char> sig;
                    const std::string& quorumDst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
                    if (quorumBlsKey.IsValid() && SignAdamOrDip3(blockHash, key, quorumBlsKey, fOpOnly, sig, quorumDst) &&
                        tryAddShare(member, sig)) {
                        LOCK(cs_quorum_sigs);
                        RecordQuorumSigShareLocked(blockHash, member.collateralOutpoint, sig);
                    }
                }
            }

            const size_t nThreshold = llmq::GetQuorumThreshold(quorum.members.size());

            // 2. If local signatures are insufficient, request via P2P
            if (vCollectedShares.size() < nThreshold) {
                LogPrintf("CreateNewBlock: Local signatures (%u/%u) not enough. Broadcasting proposed block template to peers...\n",
                           vCollectedShares.size(), nThreshold);

                {
                    LOCK(cs_seen_prop);
                    RecordSeenProposedBlockLocked(blockHash, pblock->hashPrevBlock, std::make_shared<CBlock>(*pblock));
                }

                CBlockProposeMsg propMsg;
                propMsg.block = *pblock;

                if (g_connman) {
                    g_connman->ForEachNode([&propMsg](CNode* pnode) {
                        if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                            return;
                        }
                        g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::PROPOSEBLOCK, propMsg));
                    });
                }

                // Wait on incoming QUORUMSIGSHARE notifications (up to 12 seconds, within one 15s TimeProtocolV2 slot)
                const int64_t nQuorumWaitStartMs = GetTimeMillis();
                static constexpr int64_t nQuorumMaxWaitMs = 12000;
                int64_t nThresholdMetMs = -1;
                bool fPropRebroadcastSent = false;
                while (true) {
                    boost::this_thread::interruption_point();
                    const uint64_t nQuorumSeqBefore = GetQuorumSigShareSeq();
                    if (ShutdownRequested() || fStopAsyncCoord.load(std::memory_order_acquire) || GetChainTip() != pindexPrev) {
                        LogPrintf("CreateNewBlock: Aborting quorum signature wait (shutdown, stop, or chain tip updated)\n");
                        return nullptr;
                    }
                    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vQuorumSharesSnapshot;
                    {
                        LOCK(cs_quorum_sigs);
                        auto itQ = mapQuorumBlockSigs.find(blockHash);
                        if (itQ != mapQuorumBlockSigs.end()) {
                            vQuorumSharesSnapshot.assign(itQ->second.begin(), itQ->second.end());
                        }
                    }
                    for (const auto& pair : vQuorumSharesSnapshot) {
                        for (const auto& member : quorum.members) {
                            if (member.collateralOutpoint == pair.first) {
                                tryAddShare(member, pair.second);
                                break;
                            }
                        }
                    }

                    const int64_t nNowWaitMs = GetTimeMillis();
                    const int64_t nElapsedQuorumMs = nNowWaitMs - nQuorumWaitStartMs;
                    if (vCollectedShares.size() >= nThreshold) {
                        const bool fUseLlmqGrace = !Params().IsRegTestNet();
                        if (!fUseLlmqGrace || vCollectedShares.size() >= quorum.members.size()) {
                            LogPrintf("CreateNewBlock: Quorum threshold met! Collected %u/%u signatures after waiting %lld ms\n",
                                      vCollectedShares.size(), (unsigned)quorum.members.size(), (long long)nElapsedQuorumMs);
                            break;
                        }
                        if (nThresholdMetMs < 0) {
                            nThresholdMetMs = nNowWaitMs;
                        }
                        if ((nNowWaitMs - nThresholdMetMs) >= 1000) {
                            LogPrintf("CreateNewBlock: Quorum grace window elapsed (%u/%u signatures collected after %lld ms)\n",
                                      vCollectedShares.size(), (unsigned)quorum.members.size(), (long long)nElapsedQuorumMs);
                            break;
                        }
                    }

                    if (nElapsedQuorumMs >= nQuorumMaxWaitMs) {
                        break;
                    }

                    // Re-broadcast PROPOSEBLOCK once at 4 seconds in case a peer missed the initial P2P packet
                    if (!fPropRebroadcastSent && nElapsedQuorumMs >= 4000 && g_connman) {
                        fPropRebroadcastSent = true;
                        g_connman->ForEachNode([&propMsg](CNode* pnode) {
                            if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                                return;
                            }
                            g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::PROPOSEBLOCK, propMsg));
                        });
                    }

                    int64_t nSleepSliceMs = std::min<int64_t>(25, nQuorumMaxWaitMs - nElapsedQuorumMs);
                    if (nThresholdMetMs >= 0) {
                        const int64_t nGraceRem = 1000 - (nNowWaitMs - nThresholdMetMs);
                        if (nGraceRem > 0) {
                            nSleepSliceMs = std::min(nSleepSliceMs, nGraceRem);
                        }
                    }
                    WaitQuorumSigShareSince(nQuorumSeqBefore, nSleepSliceMs);
                }
            }

            if (vCollectedShares.size() < nThreshold) {
                proposalGuard.MarkBroadcastAttempted();
                LogPrintf("CreateNewBlock ERROR: Failed to collect enough quorum signatures (%u/%u) for block %s\n",
                           vCollectedShares.size(), nThreshold, blockHash.ToString());
                return nullptr;
            }

            llmq::CQuorumSignature qsig;
            if (!llmq::BuildCompactQuorumSignature(blockHash, quorum, vCollectedShares, qsig, pindexPrev, BLSDomain::LLMQ_BLOCK, nHeight)) {
                proposalGuard.MarkBroadcastAttempted();
                LogPrintf("CreateNewBlock ERROR: Assembled quorum signature failed BuildCompactQuorumSignature() (%u/%u shares) for block %s\n",
                          static_cast<unsigned int>(vCollectedShares.size()), static_cast<unsigned int>(nThreshold), blockHash.ToString());
                return nullptr;
            }

            CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
            ss << qsig;
            pblock->vQuorumSig = std::vector<unsigned char>(ss.begin(), ss.end());
            LogPrintf("CreateNewBlock: Successfully generated LLMQ block signature (format=0x%02x, signers=%u, bytes=%u)\n",
                      (unsigned)qsig.nFormat, (unsigned)qsig.GetSignerCount(), (unsigned)pblock->vQuorumSig.size());
        }
    }

    {
        LOCK(cs_main);
        if (pindexPrev != GetChainTip()) {
            LogPrintf("CreateNewBlock: chain tip changed while waiting for signatures\n");
            return nullptr;
        }
    }

    proposalGuard.MarkSucceeded();
    return pblocktemplate.release();
}

void IncrementExtraNonce(CBlock* pblock, CBlockIndex* pindexPrev, unsigned int& nExtraNonce)
{
    // Update nExtraNonce
    static uint256 hashPrevBlock;
    if (hashPrevBlock != pblock->hashPrevBlock) {
        nExtraNonce = 0;
        hashPrevBlock = pblock->hashPrevBlock;
    }
    ++nExtraNonce;
    unsigned int nHeight = pindexPrev->nHeight + 1; // Height first in coinbase required for block.version=2
    CMutableTransaction txCoinbase(pblock->vtx[0]);
    txCoinbase.vin[0].scriptSig = (CScript() << nHeight << CScriptNum(nExtraNonce)) + COINBASE_FLAGS;
    assert(txCoinbase.vin[0].scriptSig.size() <= 100);

    pblock->vtx[0] = txCoinbase;
    pblock->hashMerkleRoot = BlockMerkleRoot(*pblock);
}

#ifdef ENABLE_WALLET
//////////////////////////////////////////////////////////////////////////////
//
// Internal miner
//

CBlockTemplate* CreateNewBlockWithKey(CReserveKey& reservekey, CWallet* pwallet)
{
    const CBlockIndex* pindexTip = GetChainTip();
    if (!pindexTip)
        return nullptr;

    const int nHeightNext = pindexTip->nHeight + 1;

    // If we're building a late PoW block, don't continue
    // PoS blocks are built directly with CreateNewBlock
    if (Params().GetConsensus().NetworkUpgradeActive(nHeightNext, Consensus::UPGRADE_MODELD) &&
        !IsAdamActive(nHeightNext, Params().GetConsensus())) {
        LogPrintf("%s: Aborting PoW block creation during PoS phase\n", __func__);
        // sleep 1/2 a block time so we don't go into a tight loop.
        MilliSleep((Params().GetConsensus().nTargetSpacing * 1000) >> 1);
        return nullptr;
    }

    CPubKey pubkey;
    bool gotKey = false;

    std::string strMinerPubKey = GetArg("-minerpubkey", "");
    if (!strMinerPubKey.empty()) {
        if (IsHex(strMinerPubKey)) {
            CPubKey pk(ParseHex(strMinerPubKey));
            if (pk.IsValid()) {
                pubkey = pk;
                gotKey = true;
            }
        }
    }

    std::string strMinerAddress = GetArg("-mineraddress", "");
    if (!gotKey && !strMinerAddress.empty() && pwallet) {
        CTxDestination dest = DecodeDestination(strMinerAddress);
        const CKeyID* keyID = boost::get<CKeyID>(&dest);
        if (keyID) {
            CPubKey pk;
            if (pwallet->GetPubKey(*keyID, pk) && pk.IsValid()) {
                pubkey = pk;
                gotKey = true;
            }
        }
    }

    // In ADAM cooperative PoW mode on Mainnet/Testnet (unless explicitly overridden via -minerpubkey / -mineraddress),
    // defer Producer coinbase script resolution to CreateNewBlock so the exact elected/fallback expectedCoordinator
    // (or its Masternode cold collateral payout address) receives vout[0] without allocating unused reservekey addresses.
    if (!gotKey && !Params().IsRegTestNet() && IsAdamActive(nHeightNext, Params().GetConsensus())) {
        return CreateNewBlock(CScript(), pwallet, false);
    }

    if (!gotKey && (fMasterNode || !amnodeman.GetActiveMasternodesCopy().empty())) {
        dip3::CDeterministicMNListCPtr mnList;
        if (deterministicMNManager) {
            mnList = deterministicMNManager->GetListAtChainTipPtr();
        }
        for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
            if (activeMasternode.pubKeyMasternode.IsValid()) {
                const dip3::CDeterministicMN* dmn = (mnList && activeMasternode.blsKeyMasternode.IsValid())
                    ? mnList->GetMNByOperator(CBLSPubKey(activeMasternode.blsKeyMasternode))
                    : nullptr;
                if (!dmn && mnList && activeMasternode.vin != nullopt) {
                    dmn = mnList->GetMNByCollateral(activeMasternode.vin->prevout);
                }
                if (dmn && dmn->state.pubKeyOwner.IsValid()) {
                    pubkey = dmn->state.pubKeyOwner;
                } else {
                    pubkey = activeMasternode.pubKeyMasternode;
                }
                gotKey = true;
                break;
            }
        }
    }
    if (!gotKey) {
        if (!reservekey.GetReservedKey(pubkey))
            return nullptr;
    }

    CScript scriptPubKey = CScript() << std::vector<unsigned char>(pubkey.begin(), pubkey.end()) << OP_CHECKSIG;
    return CreateNewBlock(scriptPubKey, pwallet, false);
}

bool ProcessBlockFound(CBlock* pblock, CWallet& wallet, Optional<CReserveKey>& reservekey)
{
    LogPrintf("ProcessBlockFound: block %s (ver=%d, tx=%u, size=%u)\n",
              pblock->GetHash().ToString(), pblock->nVersion,
              (unsigned int)pblock->vtx.size(),
              (unsigned int)::GetSerializeSize(*pblock, SER_NETWORK, PROTOCOL_VERSION));
    LogPrintf("generated %s\n", FormatMoney(pblock->vtx[0].vout[0].nValue));

    // Found a solution
    {
        WAIT_LOCK(g_best_block_mutex, lock);
        if (pblock->hashPrevBlock != g_best_block)
            return error("Miner : generated block is stale");
    }

    // Remove key from key pool
    if (reservekey)
        reservekey->KeepKey();

    // Inform about the new block
    GetMainSignals().BlockFound(pblock->GetHash());

    // Process this block the same as if we had received it from another node
    CValidationState state;
    if (!ProcessNewBlock(state, nullptr, pblock, nullptr, g_connman.get())) {
        ReleaseParentBlockInFlight(pblock->hashPrevBlock);
        return error("Miner : ProcessNewBlock, block not accepted");
    }

    g_connman->ForEachNode([&pblock](CNode* node)
    {
        node->PushInventory(CInv(MSG_BLOCK, pblock->GetHash()));
    });

    return true;
}

static std::atomic<int> g_nConfiguredMinerThreads{0};
int GetConfiguredMinerThreads()
{
    return g_nConfiguredMinerThreads.load();
}
std::atomic<bool> fStakeableCoins{false};
std::atomic<bool> fMasternodeSync{false};

void CheckForCoins(CWallet* pwallet, const int minutes, std::vector<COutput>* availableCoins)
{
    //control the amount of times the client will check for mintable coins
    static std::mutex cs_check_for_coins;
    std::lock_guard<std::mutex> lock(cs_check_for_coins);
    int nTimeNow = GetTime();
    static uint256 hashLastBlock = UINT256_ZERO;
    const CBlockIndex* pindexTip = GetChainTip();
    uint256 hashTip = pindexTip ? pindexTip->GetBlockHash() : UINT256_ZERO;
    if (hashTip != hashLastBlock || (nTimeNow - nMintableLastCheck.load() > minutes * 60)) {
        hashLastBlock = hashTip;
        nMintableLastCheck.store(nTimeNow);
        if (!Params().IsRegTestNet() && IsInitialBlockDownload()) {
            fMasternodeSync.store(false);
            fStakeableCoins.store(false);
            return;
        }
        fStakeableCoins.store(pwallet->StakeableCoins(availableCoins));
        fMasternodeSync.store(true);
    }
}
#ifdef ENABLE_WALLET
static std::mutex cs_auto_register_thread;
static std::thread autoRegisterThread;
static std::atomic<bool> g_fAutoRegisterThreadRunning{false};

class CAdamSolverPool {
private:
    std::mutex mtx;
    std::condition_variable cvWork;
    std::condition_variable cvDone;
    std::vector<std::thread> workers;
    std::deque<std::function<void()> > queue;
    size_t nPending{0};
    bool fStopping{false};

    void EnsureWorkersLocked(size_t nTarget) {
        const size_t nCapped = std::min<size_t>(16, std::max<size_t>(1, nTarget));
        while (workers.size() < nCapped) {
            workers.emplace_back([this]() {
                util::ThreadRename("kristatech-adamw");
                SetThreadPriority(THREAD_PRIORITY_LOWEST);
                while (true) {
                    std::function<void()> job;
                    {
                        std::unique_lock<std::mutex> lock(mtx);
                        cvWork.wait(lock, [this]() { return fStopping || !queue.empty(); });
                        if (fStopping && queue.empty()) {
                            return;
                        }
                        job = std::move(queue.front());
                        queue.pop_front();
                    }
                    try {
                        if (job) {
                            job();
                        }
                    } catch (...) {
                    }
                    {
                        std::lock_guard<std::mutex> lock(mtx);
                        if (nPending > 0) {
                            --nPending;
                            if (nPending == 0) {
                                cvDone.notify_all();
                            }
                        }
                    }
                }
            });
        }
    }

public:
    ~CAdamSolverPool() {
        Stop();
    }

    void RunBatch(const std::vector<std::function<void()> >& jobs, std::atomic<bool>& fCancelOut) {
        if (jobs.empty()) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mtx);
            fStopping = false;
            EnsureWorkersLocked(jobs.size());
            for (size_t i = 0; i < jobs.size(); ++i) {
                queue.push_back(jobs[i]);
            }
            nPending += jobs.size();
        }
        cvWork.notify_all();

        std::unique_lock<std::mutex> lock(mtx);
        while (nPending > 0) {
            cvDone.wait_for(lock, std::chrono::milliseconds(50), [this]() { return nPending == 0; });
            if (nPending == 0) {
                break;
            }
            lock.unlock();
            try {
                boost::this_thread::interruption_point();
            } catch (const boost::thread_interrupted&) {
                fCancelOut.store(true, std::memory_order_release);
                std::unique_lock<std::mutex> drainLock(mtx);
                if (!queue.empty()) {
                    const size_t nDropped = queue.size();
                    queue.clear();
                    nPending = (nPending > nDropped) ? (nPending - nDropped) : 0;
                }
                cvDone.wait(drainLock, [this]() { return nPending == 0; });
                throw;
            }
            lock.lock();
        }
    }

    void Stop() {
        std::vector<std::thread> toJoin;
        {
            std::lock_guard<std::mutex> lock(mtx);
            if (workers.empty()) {
                queue.clear();
                fStopping = false;
                return;
            }
            fStopping = true;
            queue.clear();
            toJoin.swap(workers);
        }
        cvWork.notify_all();
        for (size_t i = 0; i < toJoin.size(); ++i) {
            if (toJoin[i].joinable()) {
                toJoin[i].join();
            }
        }
        std::lock_guard<std::mutex> lock(mtx);
        fStopping = false;
        nPending = 0;
    }
};

static CAdamSolverPool g_adamSolverPool;
#endif

void BitcoinMiner(CWallet* pwallet, bool fProofOfStake)
{
    LogPrintf("Miner started\n");
    SetThreadPriority(THREAD_PRIORITY_LOWEST);
    util::ThreadRename("kristatech-miner");
    const Consensus::Params& consensus = Params().GetConsensus();
    const int64_t nSpacingMillis = consensus.nTargetSpacing * 1000;

    // Each thread has its own key and counter
    Optional<CReserveKey> opReservekey{nullopt};
    if (!fProofOfStake) {
        opReservekey = CReserveKey(pwallet);
    }

    // Available UTXO set
    std::vector<COutput> availableCoins;
    unsigned int nExtraNonce = 0;

    while ((fGenerateBitcoins || fProofOfStake) && !ShutdownRequested()) {
        CBlockIndex* pindexPrev = GetChainTip();
        if (!pindexPrev) {
            MilliSleep(nSpacingMillis); // sleep a block
            continue;
        }

        if (Params().MiningRequiresPeers() && g_connman && g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) == 0) {
            MilliSleep(1000);
            continue;
        }

        if (!Params().IsRegTestNet() && (IsInitialBlockDownload() || (IsModelDActive(pindexPrev->nHeight + 1) && !masternodeSync.IsSynced()))) {
            MilliSleep(1000);
            continue;
        }

        // POW - Elected Miner Background Solving Loop
        std::atomic<bool> fHasUnsolvedLocalTasks{false};
        static std::mutex cs_adam_solver_dispatch;
        std::unique_lock<std::mutex> solverDispatchLock(cs_adam_solver_dispatch, std::defer_lock);
        if (!fProofOfStake && IsAdamActive(pindexPrev->nHeight + 1, consensus)) {
            if (!solverDispatchLock.try_lock()) {
                MilliSleep(2000);
                continue;
            }
#ifdef ENABLE_WALLET
            static std::mutex cs_reg_check;
            static uint256 hashLastRegCheck;
            bool shouldCheckReg = false;
            {
                std::lock_guard<std::mutex> regLock(cs_reg_check);
                if (pwallet && pindexPrev->GetBlockHash() != hashLastRegCheck) {
                    hashLastRegCheck = pindexPrev->GetBlockHash();
                    shouldCheckReg = true;
                }
            }
            if (shouldCheckReg) {
                CPubKey minerPubKey;
                bool gotKey = false;
                std::string strMinerPubKey = GetArg("-minerpubkey", "");
                if (!strMinerPubKey.empty() && IsHex(strMinerPubKey)) {
                    CPubKey pk(ParseHex(strMinerPubKey));
                    if (pk.IsValid()) {
                        minerPubKey = pk;
                        gotKey = true;
                    }
                }
                std::string strMinerAddress = GetArg("-mineraddress", "");
                if (!gotKey && !strMinerAddress.empty() && pwallet) {
                    CTxDestination dest = DecodeDestination(strMinerAddress);
                    const CKeyID* keyID = boost::get<CKeyID>(&dest);
                    if (keyID) {
                        CPubKey pk;
                        if (pwallet->GetPubKey(*keyID, pk) && pk.IsValid()) {
                            minerPubKey = pk;
                            gotKey = true;
                        }
                    }
                }
                if (!gotKey && pwallet) {
                    LOCK2(cs_main, pwallet->cs_wallet);
                    std::set<CPubKey> mnKeys;
                    std::vector<CPubKey> pool = GetAdamMinerPool(pindexPrev->nHeight, nullptr, &mnKeys);
                    for (const auto& poolKey : pool) {
                        if (!mnKeys.count(poolKey) && poolKey.IsCompressed() && pwallet->HaveKey(poolKey.GetID())) {
                            minerPubKey = poolKey;
                            gotKey = true;
                            break;
                        }
                    }
                    if (!gotKey && opReservekey) {
                        CPubKey candidateKey;
                        if (opReservekey->GetReservedKey(candidateKey) && candidateKey.IsValid() &&
                            candidateKey.IsCompressed() && !mnKeys.count(candidateKey)) {
                            minerPubKey = candidateKey;
                            gotKey = true;
                        }
                    }
                }

                if (gotKey && minerPubKey.IsValid() && minerPubKey.IsCompressed() && !ShutdownRequested() && fGenerateBitcoins) {
                    std::lock_guard<std::mutex> lock(cs_auto_register_thread);
                    if (autoRegisterThread.joinable()) {
                        if (g_fAutoRegisterThreadRunning.load(std::memory_order_acquire)) {
                            gotKey = false;
                        } else {
                            autoRegisterThread.join();
                        }
                    }
                    if (gotKey && !ShutdownRequested() && fGenerateBitcoins) {
                        g_fAutoRegisterThreadRunning.store(true, std::memory_order_release);
                        autoRegisterThread = std::thread([pwallet, minerPubKey]() {
                            struct AutoRegGuard {
                                ~AutoRegGuard() { g_fAutoRegisterThreadRunning.store(false, std::memory_order_release); }
                            } guard;
                            AutoRegisterMiner(pwallet, minerPubKey);
                        });
                    }
                }
            }
#endif
            uint256 adamSeed = GetAdamSeed(pindexPrev);
            std::vector<CPubKey> vExpectedMiners;
            std::vector<CPubKey> vStandbyMiners;
            CPubKey expectedCoordinator;
            if (solverDispatchLock.owns_lock() &&
                SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, pindexPrev->nHeight + 1, nullptr, &vStandbyMiners)) {
                int64_t nElapsedTipSecs = std::max<int64_t>(0, GetAdjustedTime() - pindexPrev->GetBlockTime());
                std::vector<CPubKey> vSolverKeys = vExpectedMiners;
                std::vector<bool> vStandbyUnlocked(vStandbyMiners.size(), false);
                if (nElapsedTipSecs >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS && !vStandbyMiners.empty()) {
                    int nSlot = 1 + (int)((nElapsedTipSecs - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
                    std::set<CPubKey> coinLockKeys;
                    GetAdamMinerPool(pindexPrev->nHeight, nullptr, nullptr, &coinLockKeys);
                    auto getTrack = [&](const CPubKey& k) -> int {
                        return (coinLockKeys.count(k) > 0) ? 0 : 1;
                    };
                    size_t nPrimaryInTrack[2] = {0, 0};
                    for (const auto& pk : vExpectedMiners) {
                        nPrimaryInTrack[getTrack(pk)]++;
                    }
                    size_t nStandbySeenInTrack[2] = {0, 0};
                    for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                        int t = getTrack(vStandbyMiners[s]);
                        if (nStandbySeenInTrack[t] < nPrimaryInTrack[t] + (size_t)nSlot) {
                            vStandbyUnlocked[s] = true;
                        }
                        nStandbySeenInTrack[t]++;
                        vSolverKeys.push_back(vStandbyMiners[s]);
                    }
                }
                struct AdamMinerSolveTask {
                    size_t i;
                    int nHeight{0};
                    CPubKey myMinerKey;
                    CKey privKey;
                    CBLSSecretKey blsKey;
                    bool fOperatorBlsOnly{false};
                    int algo1, algo2, algo3;
                    uint256 scaledTarget;
                    uint32_t startNonce;
                };
                std::vector<AdamMinerSolveTask> vTasks;
                const uint256 tipHash = pindexPrev->GetBlockHash();
                const int nNextHeight = pindexPrev->nHeight + 1;
                const int nVersion = 12;
                CBlockHeader dummyHeader;
                dummyHeader.nVersion = nVersion;
                const unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);

                static uint256 hashLastResumeTip;
                static std::map<CPubKey, uint32_t> mapResumeNonce;
                static uint256 hashLastSolverCacheTip;
                static unsigned int nLastSolverCacheBits = 0;
                static std::set<std::pair<CPubKey, size_t> > setVerifiedSolvedKeys;
                static std::map<CPubKey, int64_t> mapNotOwnedUntilMs;
                static bool fLastWalletLocked = true;
                static size_t nLastActiveMnCount = 0;

                if (tipHash != hashLastSolverCacheTip || nBits != nLastSolverCacheBits) {
                    setVerifiedSolvedKeys.clear();
                    mapNotOwnedUntilMs.clear();
                    hashLastSolverCacheTip = tipHash;
                    nLastSolverCacheBits = nBits;
                }
                const bool curWalletLocked = pwallet ? pwallet->IsLocked() : false;
                const size_t curActiveMnCount = amnodeman.GetActiveMasternodesCopy().size();
                if (curWalletLocked != fLastWalletLocked || curActiveMnCount != nLastActiveMnCount) {
                    mapNotOwnedUntilMs.clear();
                    fLastWalletLocked = curWalletLocked;
                    nLastActiveMnCount = curActiveMnCount;
                }
                {
                    LOCK(cs_adam_solutions);
                    if (hashLastResumeTip != tipHash) {
                        hashLastResumeTip = tipHash;
                        mapResumeNonce.clear();
                    }
                }

                const int64_t nNowSolveCheckMs = GetTimeMillis();
                for (size_t i = 0; i < vSolverKeys.size(); ++i) {
                    if (i >= vExpectedMiners.size() && !vStandbyUnlocked[i - vExpectedMiners.size()]) {
                        continue;
                    }
                    const auto& myMinerKey = vSolverKeys[i];

                    bool fCachedVerified = false;
                    if (setVerifiedSolvedKeys.count(std::make_pair(myMinerKey, i)) > 0) {
                        LOCK(cs_adam_solutions);
                        auto itTipSol = mapAdamSolutionsCache.find(tipHash);
                        if (itTipSol != mapAdamSolutionsCache.end() && itTipSol->second.count(myMinerKey) > 0) {
                            fCachedVerified = true;
                        } else {
                            setVerifiedSolvedKeys.erase(std::make_pair(myMinerKey, i));
                        }
                    }
                    if (fCachedVerified) {
                        continue;
                    }

                    auto itNotOwned = mapNotOwnedUntilMs.find(myMinerKey);
                    if (itNotOwned != mapNotOwnedUntilMs.end() && itNotOwned->second > nNowSolveCheckMs) {
                        continue;
                    }

                    // Check if we own this key (DIP3 operator BLS on hot node, or local ECDSA key)
                    CKey privKey;
                    CBLSSecretKey blsKey;
                    bool fOpOnly = false;
                    if (!ResolveLocalSigningKey(myMinerKey, pwallet, nNextHeight, privKey, blsKey, fOpOnly, pindexPrev) ||
                        !blsKey.IsValid()) {
                        mapNotOwnedUntilMs[myMinerKey] = nNowSolveCheckMs + 5000;
#ifdef ENABLE_WALLET
                        static uint256 hashLastLockedMinerWarn;
                        if (pwallet && pwallet->IsLocked() && pwallet->HaveKey(myMinerKey.GetID()) &&
                            hashLastLockedMinerWarn != tipHash) {
                            hashLastLockedMinerWarn = tipHash;
                            LogPrintf("KristaTechMiner: WARNING: wallet is locked — skipping ADAM validator puzzle signing for local key %s at height %d (unlock wallet to mine)\n",
                                      EncodeDestination(myMinerKey.GetID()), nNextHeight);
                        }
#endif
                        continue;
                    }
                    
                    bool alreadySolved = false;
                    bool hasSol = false;
                    std::vector<unsigned char> vchSol;
                    {
                        LOCK(cs_adam_solutions);
                        auto it = mapAdamSolutionsCache.find(tipHash);
                        if (it != mapAdamSolutionsCache.end() && it->second.count(myMinerKey)) {
                            vchSol = it->second.at(myMinerKey);
                            hasSol = true;
                        }
                    }
                    if (hasSol) {
                        if (VerifyAdamSolution(tipHash, adamSeed, myMinerKey, vchSol, nBits, nVersion, nNextHeight, (int)i)) {
                            alreadySolved = true;
                            setVerifiedSolvedKeys.insert(std::make_pair(myMinerKey, i));
                        } else {
                            LogPrintf("BitcoinMiner: Cached solution for %s is invalid for version %d, erasing from cache to re-solve\n",
                                myMinerKey.GetID().ToString(), nVersion);
                            LOCK(cs_adam_solutions);
                            auto it = mapAdamSolutionsCache.find(tipHash);
                            if (it != mapAdamSolutionsCache.end()) {
                                it->second.erase(myMinerKey);
                            }
                            auto itFirst = mapAdamSolutionFirstSeen.find(tipHash);
                            if (itFirst != mapAdamSolutionFirstSeen.end()) {
                                itFirst->second.erase(myMinerKey);
                            }
                        }
                    }
                    if (alreadySolved) continue;

                    {
                        int algo1 = -1, algo2 = -1, algo3 = -1;
                        GetAdam3PermutationAlgos(tipHash, myMinerKey, algo1, algo2, algo3);

                        uint256 bnTarget = uint256().SetCompact(nBits);
                        uint256 scaledTarget = bnTarget;
                        if (!Params().IsRegTestNet()) {
                            const int shift = consensus.nAdamDifficultyShiftV2;
                            scaledTarget = bnTarget << shift;
                            uint256 powLimit = consensus.powLimit;
                            if (scaledTarget > powLimit || scaledTarget < bnTarget) {
                                scaledTarget = powLimit;
                            }
                        }

                        AdamMinerSolveTask task;
                        task.i = i;
                        task.nHeight = nNextHeight;
                        task.myMinerKey = myMinerKey;
                        task.privKey = privKey;
                        task.blsKey = blsKey;
                        task.fOperatorBlsOnly = fOpOnly;
                        task.algo1 = algo1;
                        task.algo2 = algo2;
                        task.algo3 = algo3;
                        task.scaledTarget = scaledTarget;
                        {
                            LOCK(cs_adam_solutions);
                            task.startNonce = mapResumeNonce[myMinerKey];
                        }
                        vTasks.push_back(task);
                    }
                }

                if (!vTasks.empty()) {
                    const size_t nTotalBudget = std::max<size_t>(1, (size_t)std::max<int>(1, GetConfiguredMinerThreads()));
                    const size_t nWorkersPerTask = std::min<size_t>(16, std::max<size_t>(1, nTotalBudget / vTasks.size()));
                    auto pAdamHashes = std::make_shared<std::atomic<uint64_t>>(0);
                    const int64_t nAdamBatchStartMs = GetTimeMillis();
                    std::vector<std::shared_ptr<std::atomic<bool> > > vTaskSolvedFlags;
                    vTaskSolvedFlags.reserve(vTasks.size());
                    std::atomic<bool> fBatchCancel{false};
                    std::vector<std::function<void()> > vSolverJobs;
                    vSolverJobs.reserve(vTasks.size() * nWorkersPerTask);
                    for (const auto& task : vTasks) {
                        auto pTaskSolved = std::make_shared<std::atomic<bool>>(false);
                        vTaskSolvedFlags.push_back(pTaskSolved);
                        for (size_t w = 0; w < nWorkersPerTask; ++w) {
                            vSolverJobs.emplace_back([task, w, nWorkersPerTask, pTaskSolved, pAdamHashes, adamSeed, tipHash, pindexPrev, &fHasUnsolvedLocalTasks, &fBatchCancel]() {
                                if (fBatchCancel.load(std::memory_order_acquire) ||
                                    pTaskSolved->load(std::memory_order_relaxed) ||
                                    ShutdownRequested() || !fGenerateBitcoins || GetChainTip() != pindexPrev) {
                                    return;
                                }
                                if (w == 0 && task.startNonce == 0) {
                                    LogPrintf("BitcoinMiner: Elected miner at index %d (algos %d, %d and %d) for tip %s. Solving puzzle across %u worker(s)...\n",
                                        task.i, task.algo1, task.algo2, task.algo3, tipHash.ToString(), (unsigned int)nWorkersPerTask);
                                }

                                const uint32_t stride = static_cast<uint32_t>(nWorkersPerTask);
                                uint32_t nNonce = task.startNonce + static_cast<uint32_t>(w);
                                uint32_t iter = 0;
                                const int64_t nStartSolveMs = GetTimeMillis();
                                std::vector<unsigned char> vchSig;
                                bool solved = false;
                                unsigned char inputBuf[104];
                                const unsigned int keyLen = task.myMinerKey.size();
                                memcpy(inputBuf, adamSeed.begin(), 32);
                                inputBuf[32] = static_cast<unsigned char>(keyLen);
                                if (keyLen > 0) {
                                    memcpy(inputBuf + 33, task.myMinerKey.begin(), keyLen);
                                }
                                const size_t inputLen = 37 + keyLen;
                                const int i_factor = task.i + 1;
                                while (true) {
                                    if ((++iter & 0x3F) == 0) {
                                        if (fBatchCancel.load(std::memory_order_acquire) ||
                                            pTaskSolved->load(std::memory_order_relaxed) ||
                                            ShutdownRequested() || !fGenerateBitcoins || GetChainTip() != pindexPrev) {
                                            break;
                                        }
                                        const int64_t nElapsedMs = GetTimeMillis() - nStartSolveMs;
                                        if (nElapsedMs >= 1500) {
                                            fHasUnsolvedLocalTasks.store(true);
                                            if (w == 0) {
                                                LOCK(cs_adam_solutions);
                                                mapResumeNonce[task.myMinerKey] = nNonce;
                                            }
                                            break;
                                        }
                                    }
                                    WriteLE32(inputBuf + 33 + keyLen, nNonce);

                                    uint256 hash3 = CalculateAdamPuzzleHash(task.algo3, inputBuf, inputBuf + inputLen);
                                    arith_uint256 val1 = UintToArith256(hash3) * i_factor;
                                    uint256 multiplied1 = ArithToUint256(val1);

                                    uint256 hash2 = CalculateAdamPuzzleHash(task.algo2, multiplied1.begin(), multiplied1.begin() + 32);
                                    arith_uint256 val2 = UintToArith256(hash2) * i_factor;
                                    uint256 multiplied2 = ArithToUint256(val2);

                                    uint256 puzzleHash = CalculateAdamPuzzleHash(task.algo1, multiplied2.begin(), multiplied2.begin() + 32);

                                    if (puzzleHash <= task.scaledTarget) {
                                        if (!pTaskSolved->exchange(true)) {
                                            if (task.blsKey.IsValid()) {
                                                const std::string& solDst = GetBLSDomainTag(BLSDomain::ADAM_SOL);
                                                if (SignAdamOrDip3(puzzleHash, task.privKey, task.blsKey, task.fOperatorBlsOnly, vchSig, solDst)) {
                                                    solved = true;
                                                }
                                            } else {
                                                LogPrintf("BitcoinMiner: Solved puzzle but cannot sign because no direct BLS key is associated with myMinerKey %s\n", task.myMinerKey.GetID().ToString());
                                            }
                                        }
                                        break;
                                    }
                                    uint32_t nextNonce = nNonce + stride;
                                    if (nextNonce < nNonce) {
                                        break;
                                    }
                                    nNonce = nextNonce;
                                }
                                pAdamHashes->fetch_add(static_cast<uint64_t>(iter) * 3ULL, std::memory_order_relaxed);

                                if (solved && GetChainTip() == pindexPrev) {
                                    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
                                    ss << nNonce << vchSig;
                                    std::vector<unsigned char> vchSolution(ss.begin(), ss.end());

                                    bool shouldBroadcast = false;
                                    {
                                        LOCK(cs_adam_solutions);
                                        auto& solutionsForBlock = mapAdamSolutionsCache[tipHash];
                                        if (solutionsForBlock.find(task.myMinerKey) == solutionsForBlock.end()) {
                                            solutionsForBlock[task.myMinerKey] = vchSolution;
                                            shouldBroadcast = true;
                                        }
                                        RecordAdamSolutionTimestampLocked(tipHash, task.myMinerKey);
                                    }

                                    if (shouldBroadcast) {
                                        CAdamSolutionMsg solMsg;
                                        solMsg.hashPrevBlock = tipHash;
                                        solMsg.minerKey = task.myMinerKey;
                                        solMsg.vchSolution = vchSolution;

                                        if (g_connman) {
                                            g_connman->ForEachNode([&solMsg](CNode* pnode) {
                                                if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                                                    return;
                                                }
                                                g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::ADAMSOL, solMsg));
                                            });
                                            LogPrintf("BitcoinMiner: Broadcasted adamsol for miner key %s and tip %s\n",
                                                task.myMinerKey.GetID().ToString(), tipHash.ToString());
                                        }
                                    }
                                }
                            });
                        }
                    }
                    g_adamSolverPool.RunBatch(vSolverJobs, fBatchCancel);
                    {
                        LOCK(cs_adam_solutions);
                        auto itTipSol = mapAdamSolutionsCache.find(tipHash);
                        if (itTipSol != mapAdamSolutionsCache.end()) {
                            for (size_t t = 0; t < vTasks.size(); ++t) {
                                if (vTaskSolvedFlags[t]->load(std::memory_order_relaxed) &&
                                    itTipSol->second.count(vTasks[t].myMinerKey) > 0) {
                                    setVerifiedSolvedKeys.insert(std::make_pair(vTasks[t].myMinerKey, vTasks[t].i));
                                }
                            }
                        }
                    }
                    const int64_t nAdamElapsedMs = std::max<int64_t>(1, GetTimeMillis() - nAdamBatchStartMs);
                    const uint64_t nDoneHashes = pAdamHashes->load(std::memory_order_relaxed);
                    if (nDoneHashes > 0) {
                        dHashesPerSec = 1000.0 * static_cast<double>(nDoneHashes) / static_cast<double>(nAdamElapsedMs);
                    }
                }
            }
        }
        // If tip progression is stalled at or past fallback coordinator timeout, periodically
        // re-broadcast cached current-tip ADAMSOLs so peers catching up after VERACK converge.
        if (IsAdamActive(pindexPrev->nHeight + 1, consensus) && g_connman) {
            const int64_t nNowTime = GetAdjustedTime();
            if (nNowTime - pindexPrev->GetBlockTime() >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                static constexpr int64_t ADAMSOL_REBROADCAST_INTERVAL_SECS = 60;
                static std::mutex cs_adamsol_rebroadcast;
                static uint256 hashLastRebroadcastTip;
                static int64_t nLastRebroadcastTime = 0;

                const uint256 tipHash = pindexPrev->GetBlockHash();
                bool fShouldRebroadcast = false;
                {
                    std::lock_guard<std::mutex> lock(cs_adamsol_rebroadcast);
                    if (tipHash != hashLastRebroadcastTip ||
                        (nNowTime - nLastRebroadcastTime) >= ADAMSOL_REBROADCAST_INTERVAL_SECS) {
                        hashLastRebroadcastTip = tipHash;
                        nLastRebroadcastTime = nNowTime;
                        fShouldRebroadcast = true;
                    }
                }
                if (fShouldRebroadcast) {
                    const std::vector<CAdamSolutionMsg> vCached = CollectCachedAdamSolutionsForTip(tipHash);
                    if (!vCached.empty()) {
                        g_connman->ForEachNode([&vCached](CNode* pnode) {
                            if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                                return;
                            }
                            CNetMsgMaker msgMaker(pnode->GetSendVersion());
                            for (const CAdamSolutionMsg& sol : vCached) {
                                g_connman->PushMessage(pnode, msgMaker.Make(NetMsgType::ADAMSOL, sol));
                            }
                        });
                        LogPrint(BCLog::MASTERNODE, "BitcoinMiner: Re-broadcasted %u cached adamsol(s) for stalled tip %s (age=%llds)\n",
                                 (unsigned int)vCached.size(), tipHash.ToString(),
                                 (long long)(nNowTime - pindexPrev->GetBlockTime()));
                    }
                }
            }
        }
        if (!fProofOfStake && IsAdamActive(pindexPrev->nHeight + 1, consensus)) {
            if (consensus.IsTimeProtocolV2(pindexPrev->nHeight + 1) &&
                (pindexPrev->MinPastBlockTime() >= GetCurrentTimeSlot() ||
                 (!Params().IsRegTestNet() && GetCurrentTimeSlot() < pindexPrev->GetBlockTime() + consensus.nTargetSpacing))) {
                const int64_t nSlotRem = consensus.nTimeSlotLength - (GetAdjustedTime() % consensus.nTimeSlotLength);
                MilliSleep((fHasUnsolvedLocalTasks.load() || nSlotRem <= 2) ? 50 : 250);
                continue;
            }
            if (!Params().IsRegTestNet() &&
                consensus.IsTimeProtocolV2(pindexPrev->nHeight + 1) &&
                consensus.NetworkUpgradeActive(pindexPrev->nHeight + 1, Consensus::UPGRADE_MODELD)) {
                const int64_t curSlot = GetCurrentTimeSlot();
                const int64_t slotOpenedMs = GetObservedSlotOpeningMs(pindexPrev->GetBlockHash(), curSlot);
                // Alternating PoW/PoS slot-opening priority: if previous block was PoW, give PoS stakers a 1500ms priority window
                if (!pindexPrev->IsProofOfStake() && GetTimeMillis() - slotOpenedMs < ADAM_SLOT_PRIORITY_WINDOW_MS) {
                    MilliSleep(50);
                    continue;
                }
            }
            uint256 adamSeed = GetAdamSeed(pindexPrev);
            std::vector<CPubKey> vExpectedMiners;
            std::vector<CPubKey> vStandbyMiners;
            CPubKey expectedCoordinator;
            bool isCoordinator = false;
            if (SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, pindexPrev->nHeight + 1, nullptr, &vStandbyMiners)) {
                CKey coordKey;
                CBLSSecretKey coordBlsKey;
                bool fCoordOpOnly = false;
                isCoordinator = ResolveLocalSigningKey(expectedCoordinator, pwallet, pindexPrev->nHeight + 1, coordKey, coordBlsKey, fCoordOpOnly, pindexPrev);
                const bool fWasPrimaryCoordinator = isCoordinator;
                // Fallback coordinator election over time using PoBLS Ticket XOR Distance ranking
                if (expectedCoordinator.IsValid() || !vExpectedMiners.empty()) {
                    CBlockHeader dummyHeader;
                    int nNextHeight = pindexPrev->nHeight + 1;
                    dummyHeader.nVersion = 12;
                    UpdateTime(&dummyHeader, pindexPrev);
                    int64_t timeElapsed = dummyHeader.GetBlockTime() - pindexPrev->GetBlockTime();
                    const bool fFallbackWindow = !Params().IsRegTestNet() && (timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
                    if ((fFallbackWindow || !isCoordinator) && timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                        std::map<CPubKey, std::vector<unsigned char>> currentSols;
                        {
                            LOCK(cs_adam_solutions);
                            auto itSol = mapAdamSolutionsCache.find(pindexPrev->GetBlockHash());
                            if (itSol != mapAdamSolutionsCache.end()) {
                                currentSols = itSol->second;
                            }
                        }
                        unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);
                        std::vector<CPubKey> vResolvedMiners;
                        std::vector<std::vector<unsigned char>> vResolvedSols;
                        int nAvailSols = 0;
                        ResolveAdamCommitteeForTime(
                            pindexPrev->GetBlockHash(), adamSeed, nNextHeight, timeElapsed,
                            nBits, dummyHeader.nVersion, vExpectedMiners, vStandbyMiners,
                            currentSols, vResolvedMiners, vResolvedSols, nAvailSols,
                            nullptr, nullptr);
                        const auto verifiedSols = BuildVerifiedSolutionsMap(vResolvedMiners, vResolvedSols);
                        CPubKey fallbackCoordinator;
                        bool ownsFallback = false;
                        int rotationIndex = 0;
                        const std::vector<CPubKey>& vFbPool = !vExpectedMiners.empty()
                            ? vExpectedMiners : vResolvedMiners;
                        const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
                            nNextHeight, expectedCoordinator, vFbPool, pindexPrev);
                        if (TrySelectFallbackSlotCoordinator(adamSeed, nNextHeight, timeElapsed, vFbCands, verifiedSols, pindexPrev, pwallet, fallbackCoordinator, ownsFallback, rotationIndex)) {
                            expectedCoordinator = fallbackCoordinator;
                            isCoordinator = ownsFallback;
                            if (isCoordinator && !fWasPrimaryCoordinator) {
                                static uint256 lastLoggedPoWTip;
                                static int lastLoggedPoWRot = -1;
                                if (lastLoggedPoWTip != pindexPrev->GetBlockHash() || lastLoggedPoWRot != rotationIndex) {
                                    lastLoggedPoWTip = pindexPrev->GetBlockHash();
                                    lastLoggedPoWRot = rotationIndex;
                                    LogPrintf("BitcoinMiner: Elected coordinator is offline. Taking over as PoBLS XOR-ranked fallback coordinator (rotation index %d, address: %s).\n", 
                                        rotationIndex, expectedCoordinator.GetID().ToString());
                                }
                            }
                        }
                    }
                }
            }
            if (!isCoordinator || IsParentBlockProducedOrInFlight(pindexPrev->GetBlockHash(), expectedCoordinator)) {
                MilliSleep(fHasUnsolvedLocalTasks.load() ? 50 : 1000);
                continue;
            }
        }

        if (fProofOfStake) {
            if (!consensus.NetworkUpgradeActive(pindexPrev->nHeight + 1, Consensus::UPGRADE_MODELD)) {
                // The last PoW block hasn't even been mined yet.
                MilliSleep(nSpacingMillis); // sleep a block
                continue;
            }

            // update fStakeableCoins (5 minute check time);
            CheckForCoins(pwallet, 5, &availableCoins);

            while ((g_connman && g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) == 0 && Params().MiningRequiresPeers()) || pwallet->IsLocked() || (fProofOfStake && !fStakeableCoins) || !fMasternodeSync) {
                if (ShutdownRequested()) return;
                MilliSleep(5000);
                // Do a separate 1 minute check here to ensure fStakeableCoins and fMasternodeSync is updated
                if ((fProofOfStake && !fStakeableCoins) || !fMasternodeSync) CheckForCoins(pwallet, 1, &availableCoins);
            }

            //search our map of hashed blocks, see if bestblock has been hashed yet
            if (pwallet->pStakerStatus &&
                pwallet->pStakerStatus->GetLastHash() == pindexPrev->GetBlockHash() &&
                pwallet->pStakerStatus->GetLastTime() >= GetCurrentTimeSlot()) {
                const int64_t nSlotRem = consensus.IsTimeProtocolV2(pindexPrev->nHeight + 1)
                    ? (consensus.nTimeSlotLength - (GetAdjustedTime() % consensus.nTimeSlotLength))
                    : 5;
                MilliSleep(nSlotRem <= 2 ? 50 : 250);
                continue;
            }

            if (IsAdamActive(pindexPrev->nHeight + 1, consensus)) {
                if (consensus.IsTimeProtocolV2(pindexPrev->nHeight + 1) &&
                    (pindexPrev->MinPastBlockTime() >= GetCurrentTimeSlot() ||
                     (!Params().IsRegTestNet() && GetCurrentTimeSlot() < pindexPrev->GetBlockTime() + consensus.nTargetSpacing))) {
                    const int64_t nSlotRem = consensus.nTimeSlotLength - (GetAdjustedTime() % consensus.nTimeSlotLength);
                    MilliSleep(nSlotRem <= 2 ? 50 : 250);
                    continue;
                }
                if (!Params().IsRegTestNet() &&
                    consensus.IsTimeProtocolV2(pindexPrev->nHeight + 1) &&
                    consensus.NetworkUpgradeActive(pindexPrev->nHeight + 1, Consensus::UPGRADE_MODELD)) {
                    const int64_t curSlot = GetCurrentTimeSlot();
                    const int64_t slotOpenedMs = GetObservedSlotOpeningMs(pindexPrev->GetBlockHash(), curSlot);
                    // Alternating PoW/PoS slot-opening priority: if previous block was PoS, give PoW coordinators a 1500ms priority window
                    if (pindexPrev->IsProofOfStake() && GetTimeMillis() - slotOpenedMs < ADAM_SLOT_PRIORITY_WINDOW_MS) {
                        MilliSleep(50);
                        continue;
                    }
                }
                uint256 adamSeed = GetAdamSeed(pindexPrev);
                std::vector<CPubKey> vExpectedMiners;
                std::vector<CPubKey> vStandbyMiners;
                CPubKey expectedCoordinator;
                int nHeight = pindexPrev->nHeight + 1;
                if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nHeight, nullptr, &vStandbyMiners)) {
                    MilliSleep(500);
                    continue;
                }
                CBlockHeader dummyHeader;
                dummyHeader.nVersion = 12;
                UpdateTime(&dummyHeader, pindexPrev);
                int64_t timeElapsed = std::max<int64_t>(0, dummyHeader.GetBlockTime() - pindexPrev->GetBlockTime());
                int threshold = consensus.GetAdamEffectiveThreshold(nHeight, timeElapsed);

                std::map<CPubKey, std::vector<unsigned char>> currentSols;
                {
                    LOCK(cs_adam_solutions);
                    auto itSol = mapAdamSolutionsCache.find(pindexPrev->GetBlockHash());
                    if (itSol != mapAdamSolutionsCache.end()) {
                        currentSols = itSol->second;
                    }
                }
                unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);
                std::vector<CPubKey> vResolvedMiners;
                std::vector<std::vector<unsigned char>> vResolvedSols;
                int nAvailSols = 0;
                ResolveAdamCommitteeForTime(
                    pindexPrev->GetBlockHash(), adamSeed, nHeight, timeElapsed,
                    nBits, dummyHeader.nVersion, vExpectedMiners, vStandbyMiners,
                    currentSols, vResolvedMiners, vResolvedSols, nAvailSols,
                    nullptr, nullptr);

                if (!Params().IsRegTestNet() && nHeight > consensus.nAdamQuorumEnforcementHeight && nAvailSols < threshold) {
                    MilliSleep(250);
                    continue;
                }

                const bool fFallbackWindow = !Params().IsRegTestNet() && (timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
                bool fAllowCoordinatorRotation = fFallbackWindow || (timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
                CKey coordKey;
                CBLSSecretKey coordBlsKey;
                bool fCoordOpOnly = false;
                bool isCoordinator = ResolveLocalSigningKey(expectedCoordinator, pwallet, nHeight, coordKey, coordBlsKey, fCoordOpOnly, pindexPrev);
                const bool fWasPrimaryCoordinator = isCoordinator;
                if ((fFallbackWindow || !isCoordinator) && fAllowCoordinatorRotation && timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                    const auto verifiedSols = BuildVerifiedSolutionsMap(vResolvedMiners, vResolvedSols);
                    CPubKey fallbackCoordinator;
                    bool ownsFallback = false;
                    int rotationIndex = 0;
                    const std::vector<CPubKey>& vFbPool = !vExpectedMiners.empty()
                        ? vExpectedMiners : vResolvedMiners;
                    const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
                        nHeight, expectedCoordinator, vFbPool, pindexPrev);
                    if (TrySelectFallbackSlotCoordinator(adamSeed, nHeight, timeElapsed, vFbCands, verifiedSols, pindexPrev, pwallet, fallbackCoordinator, ownsFallback, rotationIndex)) {
                        expectedCoordinator = fallbackCoordinator;
                        isCoordinator = ownsFallback;
                        if (isCoordinator && !fWasPrimaryCoordinator) {
                            static uint256 lastLoggedPoSTip;
                            static int lastLoggedPoSRot = -1;
                            if (lastLoggedPoSTip != pindexPrev->GetBlockHash() || lastLoggedPoSRot != rotationIndex) {
                                lastLoggedPoSTip = pindexPrev->GetBlockHash();
                                lastLoggedPoSRot = rotationIndex;
                                LogPrintf("BitcoinMiner: Elected coordinator is offline. Taking over as PoBLS XOR-ranked fallback coordinator (rotation index %d, address: %s).\n", 
                                    rotationIndex, expectedCoordinator.GetID().ToString());
                            }
                        }
                    }
                }
                if (!expectedCoordinator.IsValid() ||
                    (IsParentBlockProducedOrInFlight(pindexPrev->GetBlockHash(), expectedCoordinator) &&
                     (!HasOpenPoSCoordAuction(pindexPrev->GetBlockHash(), expectedCoordinator) ||
                      HasLocalCandidateInPoSCoordAuction(pindexPrev->GetBlockHash(), expectedCoordinator)))) {
                    MilliSleep(250);
                    continue;
                }
            }

        } else if (pindexPrev->nHeight > 6 &&
                   consensus.NetworkUpgradeActive(pindexPrev->nHeight - 6, Consensus::UPGRADE_MODELD) &&
                   !IsAdamActive(pindexPrev->nHeight + 1, consensus)) {
            // Late PoW: run for a little while longer, just in case there is a rewind on the chain.
            LogPrintf("%s: Exiting PoW Mining Thread at height: %d\n", __func__, pindexPrev->nHeight);
            return;
        }

        //
        // Create new block
        //
        unsigned int nTransactionsUpdatedLast = mempool.GetTransactionsUpdated();

        std::unique_ptr<CBlockTemplate> pblocktemplate((fProofOfStake ?
                                                            CreateNewBlock(CScript(), pwallet, true, &availableCoins) :
                                                            CreateNewBlockWithKey(*opReservekey, pwallet)));
        if (!pblocktemplate.get()) {
            MilliSleep(fHasUnsolvedLocalTasks.load() ? 50 : 1000);
            continue;
        }
        CBlock* pblock = &pblocktemplate->block;

        // POS - block found: process it
        if (fProofOfStake) {
            LogPrintf("%s : proof-of-stake block was signed %s \n", __func__, pblock->GetHash().ToString().c_str());
            SetThreadPriority(THREAD_PRIORITY_NORMAL);
            if (!ProcessBlockFound(pblock, *pwallet, opReservekey)) {
                LogPrintf("%s: New block orphaned\n", __func__);
                continue;
            }
            SetThreadPriority(THREAD_PRIORITY_LOWEST);
            continue;
        }

        // POW - miner main
        if (pblock->nVersion < 12) {
            IncrementExtraNonce(pblock, pindexPrev, nExtraNonce);
        }

        if (pblock->nVersion >= 12) {
            // CreateNewBlock already signed the block as coordinator (including VRF and LLMQ signatures)
            if (!pblock->vAdamCoordinatorSig.empty()) {
                LogPrintf("%s: Signed ADAM block found, submitting block %s\n", __func__, pblock->GetHash().ToString());
                SetThreadPriority(THREAD_PRIORITY_NORMAL);
                ProcessBlockFound(pblock, *pwallet, opReservekey);
                SetThreadPriority(THREAD_PRIORITY_LOWEST);

                if (Params().IsRegTestNet())
                    throw boost::thread_interrupted();
                continue;
            }
            MilliSleep(500);
            continue;
        }

        LogPrintf("Running Miner with %u transactions in block (%u bytes)\n", pblock->vtx.size(),
            ::GetSerializeSize(*pblock, SER_NETWORK, PROTOCOL_VERSION));

        //
        // Search
        //
        int64_t nStart = GetTime();
        uint256 hashTarget = uint256().SetCompact(pblock->nBits);
        while (true) {
            unsigned int nHashesDone = 0;

            uint256 hash;
            while (true) {
                hash = pblock->GetHash();
                if (hash <= hashTarget) {
                    // Found a solution
                    SetThreadPriority(THREAD_PRIORITY_NORMAL);
                    LogPrintf("%s:\n", __func__);
                    LogPrintf("proof-of-work found  \n  hash: %s  \ntarget: %s\n", hash.GetHex(), hashTarget.GetHex());
                    ProcessBlockFound(pblock, *pwallet, opReservekey);
                    SetThreadPriority(THREAD_PRIORITY_LOWEST);

                    // In regression test mode, stop mining after a block is found. This
                    // allows developers to controllably generate a block on demand.
                    if (Params().IsRegTestNet())
                        throw boost::thread_interrupted();

                    break;
                }
                pblock->nNonce += 1;
                nHashesDone += 1;
                if ((pblock->nNonce & 0xFF) == 0)
                    break;
            }

            // Meter hashes/sec
            static int64_t nHashCounter;
            if (nHPSTimerStart == 0) {
                nHPSTimerStart = GetTimeMillis();
                nHashCounter = 0;
            } else
                nHashCounter += nHashesDone;
            if (GetTimeMillis() - nHPSTimerStart > 4000) {
                static RecursiveMutex cs;
                {
                    LOCK(cs);
                    if (GetTimeMillis() - nHPSTimerStart > 4000) {
                        dHashesPerSec = 1000.0 * nHashCounter / (GetTimeMillis() - nHPSTimerStart);
                        nHPSTimerStart = GetTimeMillis();
                        nHashCounter = 0;
                        static int64_t nLogTime;
                        if (GetTime() - nLogTime > 30 * 60) {
                            nLogTime = GetTime();
                            LogPrintf("hashmeter %6.0f khash/s\n", dHashesPerSec / 1000.0);
                        }
                    }
                }
            }

            // Check for stop or if block needs to be rebuilt
            boost::this_thread::interruption_point();
            if ((g_connman && g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) == 0 && Params().MiningRequiresPeers()) || // Regtest mode doesn't require peers
                (pblock->nNonce >= 0xffff0000) ||
                (mempool.GetTransactionsUpdated() != nTransactionsUpdatedLast && GetTime() - nStart > 60) ||
                (pindexPrev != chainActive.Tip())) break;

            // Update nTime every few seconds
            UpdateTime(pblock, pindexPrev);
        }
    }
}

void static ThreadBitcoinMiner(void* parg)
{
    boost::this_thread::interruption_point();
    CWallet* pwallet = (CWallet*)parg;
    try {
        BitcoinMiner(pwallet, false);
        boost::this_thread::interruption_point();
    } catch (const boost::thread_interrupted&) {
        LogPrintf("ThreadBitcoinMiner interrupted\n");
    } catch (const std::exception& e) {
        LogPrintf("Miner exception: %s\n", e.what());
    } catch (...) {
        LogPrintf("Miner exception: unknown exception\n");
    }

    LogPrintf("Miner exiting\n");
}

static std::mutex cs_async_coord_thread;
static std::thread asyncCoordAssembleThread;
static std::atomic<bool> fAsyncCoordRunning{false};
static uint256 hashAsyncCoordTargetTip;

static bool SleepAsyncCoordMs(int64_t nTotalMs, const uint256& watchTip = uint256())
{
    int64_t nRemaining = nTotalMs;
    while (nRemaining > 0) {
        if (ShutdownRequested() || fGenerateBitcoins || fStopAsyncCoord.load(std::memory_order_acquire) || !g_wallet_manager.GetPrimaryWallet()) {
            return false;
        }
        if (!watchTip.IsNull()) {
            CBlockIndex* pTipNow = GetChainTip();
            if (!pTipNow || pTipNow->GetBlockHash() != watchTip) {
                return false;
            }
            std::lock_guard<std::mutex> lock(cs_async_coord_thread);
            if (hashAsyncCoordTargetTip != watchTip) {
                return false;
            }
        }
        const int64_t nStep = std::min<int64_t>(25, nRemaining);
        MilliSleep(nStep);
        nRemaining -= nStep;
    }
    return !ShutdownRequested() && !fGenerateBitcoins && !fStopAsyncCoord.load(std::memory_order_acquire) && g_wallet_manager.GetPrimaryWallet() != nullptr;
}

void TryAssembleCoordinatorBlockAsync(const uint256& tipHash)
{
    std::shared_ptr<CWallet> pCoordCheckWallet = g_wallet_manager.GetPrimaryWallet();
    if (fGenerateBitcoins || ShutdownRequested() || !pCoordCheckWallet || tipHash.IsNull()) {
        return;
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    CBlockIndex* pindexPrev = GetChainTip();
    if (!pindexPrev || pindexPrev->GetBlockHash() != tipHash) {
        return;
    }
    const int nNextHeight = pindexPrev->nHeight + 1;
    if (!IsAdamActive(nNextHeight, consensus)) {
        return;
    }
    if (!Params().IsRegTestNet() && (IsInitialBlockDownload() || (IsModelDActive(nNextHeight) && !masternodeSync.IsSynced()))) {
        return;
    }

    uint256 adamSeed = GetAdamSeed(pindexPrev);
    std::vector<CPubKey> vExpectedMiners;
    std::vector<CPubKey> vStandbyMiners;
    CPubKey expectedCoordinator;
    if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nNextHeight, nullptr, &vStandbyMiners)) {
        return;
    }

    CKey testKey;
    CBLSSecretKey testBlsKey;
    bool fTestOpOnly = false;
    bool fOwnsAnyCoordinatorCandidate = ResolveLocalSigningKey(expectedCoordinator, pCoordCheckWallet.get(), nNextHeight, testKey, testBlsKey, fTestOpOnly, pindexPrev);
    if (!fOwnsAnyCoordinatorCandidate) {
        for (const auto& k : GetAdamFallbackCoordinatorCandidates(nNextHeight, expectedCoordinator, vExpectedMiners, pindexPrev)) {
            if (ResolveLocalSigningKey(k, pCoordCheckWallet.get(), nNextHeight, testKey, testBlsKey, fTestOpOnly, pindexPrev)) {
                fOwnsAnyCoordinatorCandidate = true;
                break;
            }
        }
    }
    if (!fOwnsAnyCoordinatorCandidate) {
        return;
    }
    pCoordCheckWallet.reset();

    std::lock_guard<std::mutex> lock(cs_async_coord_thread);
    if (fGenerateBitcoins || ShutdownRequested() || !g_wallet_manager.GetPrimaryWallet()) {
        return;
    }
    hashAsyncCoordTargetTip = tipHash;
    if (fAsyncCoordRunning.load()) {
        return;
    }
    if (asyncCoordAssembleThread.joinable()) {
        asyncCoordAssembleThread.join();
    }

    fStopAsyncCoord.store(false, std::memory_order_release);
    fAsyncCoordRunning.store(true);
    asyncCoordAssembleThread = std::thread([]() {
        util::ThreadRename("kristatech-coord-asm");
        SetThreadPriority(THREAD_PRIORITY_LOWEST);
        const Consensus::Params& consensus = Params().GetConsensus();

        while (true) {
            uint256 currentTipHash;
            {
                std::lock_guard<std::mutex> lock(cs_async_coord_thread);
                if (ShutdownRequested() || fGenerateBitcoins || fStopAsyncCoord.load(std::memory_order_acquire) || !g_wallet_manager.GetPrimaryWallet()) {
                    fAsyncCoordRunning.store(false);
                    return;
                }
                currentTipHash = hashAsyncCoordTargetTip;
            }

            while (!ShutdownRequested() && !fGenerateBitcoins && !fStopAsyncCoord.load(std::memory_order_acquire)) {
                {
                    std::lock_guard<std::mutex> lock(cs_async_coord_thread);
                    if (hashAsyncCoordTargetTip != currentTipHash) {
                        break;
                    }
                }
                CBlockIndex* pindexPrev = GetChainTip();
                if (!pindexPrev || pindexPrev->GetBlockHash() != currentTipHash) {
                    break;
                }
                const int nNextHeight = pindexPrev->nHeight + 1;
                if (consensus.IsTimeProtocolV2(nNextHeight) &&
                    (pindexPrev->MinPastBlockTime() >= GetCurrentTimeSlot() ||
                     (!Params().IsRegTestNet() && GetCurrentTimeSlot() < pindexPrev->GetBlockTime() + consensus.nTargetSpacing))) {
                    const int64_t nSlotRem = consensus.nTimeSlotLength - (GetAdjustedTime() % consensus.nTimeSlotLength);
                    if (!SleepAsyncCoordMs(nSlotRem <= 2 ? 50 : 250, currentTipHash)) {
                        break;
                    }
                    continue;
                }
                if (!Params().IsRegTestNet() &&
                    consensus.IsTimeProtocolV2(nNextHeight) &&
                    consensus.NetworkUpgradeActive(nNextHeight, Consensus::UPGRADE_MODELD)) {
                    const int64_t curSlot = GetCurrentTimeSlot();
                    const int64_t slotOpenedMs = GetObservedSlotOpeningMs(pindexPrev->GetBlockHash(), curSlot);
                    if (!pindexPrev->IsProofOfStake() && GetTimeMillis() - slotOpenedMs < ADAM_SLOT_PRIORITY_WINDOW_MS) {
                        if (!SleepAsyncCoordMs(50, currentTipHash)) {
                            break;
                        }
                        continue;
                    }
                }

                uint256 adamSeed = GetAdamSeed(pindexPrev);
                std::vector<CPubKey> vExpectedMiners;
                std::vector<CPubKey> vStandbyMiners;
                CPubKey expectedCoordinator;
                if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nNextHeight, nullptr, &vStandbyMiners)) {
                    break;
                }

                CBlockHeader dummyHeader;
                dummyHeader.nVersion = 12;
                UpdateTime(&dummyHeader, pindexPrev);
                int64_t timeElapsed = std::max<int64_t>(0, dummyHeader.GetBlockTime() - pindexPrev->GetBlockTime());
                int threshold = consensus.GetAdamEffectiveThreshold(nNextHeight, timeElapsed);

                std::map<CPubKey, std::vector<unsigned char>> currentSols;
                {
                    LOCK(cs_adam_solutions);
                    auto itSol = mapAdamSolutionsCache.find(currentTipHash);
                    if (itSol != mapAdamSolutionsCache.end()) {
                        currentSols = itSol->second;
                    }
                }
                unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);
                std::vector<CPubKey> vResolvedMiners;
                std::vector<std::vector<unsigned char>> vResolvedSols;
                int nAvailSols = 0;
                ResolveAdamCommitteeForTime(
                    currentTipHash, adamSeed, nNextHeight, timeElapsed,
                    nBits, dummyHeader.nVersion, vExpectedMiners, vStandbyMiners,
                    currentSols, vResolvedMiners, vResolvedSols, nAvailSols,
                    nullptr, nullptr);

                if (!Params().IsRegTestNet() && nNextHeight > consensus.nAdamQuorumEnforcementHeight && nAvailSols < threshold) {
                    if (!SleepAsyncCoordMs(500, currentTipHash)) {
                        break;
                    }
                    continue;
                }

                std::shared_ptr<CWallet> pCoordWallet = g_wallet_manager.GetPrimaryWallet();
                if (!pCoordWallet) {
                    break;
                }

                const bool fFallbackWindow = !Params().IsRegTestNet() && (timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
                CKey coordKey;
                CBLSSecretKey coordBlsKey;
                bool fCoordOpOnly = false;
                bool isCoordinator = ResolveLocalSigningKey(expectedCoordinator, pCoordWallet.get(), nNextHeight, coordKey, coordBlsKey, fCoordOpOnly, pindexPrev);
                if ((fFallbackWindow || !isCoordinator) && timeElapsed >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                    const auto verifiedSols = BuildVerifiedSolutionsMap(vResolvedMiners, vResolvedSols);
                    CPubKey fallbackCoordinator;
                    bool ownsFallback = false;
                    int rotationIndex = 0;
                    const std::vector<CPubKey>& vFbPool = !vExpectedMiners.empty()
                        ? vExpectedMiners : vResolvedMiners;
                    const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
                        nNextHeight, expectedCoordinator, vFbPool, pindexPrev);
                    if (TrySelectFallbackSlotCoordinator(adamSeed, nNextHeight, timeElapsed, vFbCands, verifiedSols, pindexPrev, pCoordWallet.get(), fallbackCoordinator, ownsFallback, rotationIndex)) {
                        expectedCoordinator = fallbackCoordinator;
                        isCoordinator = ownsFallback;
                    }
                }

                if (!isCoordinator) {
                    pCoordWallet.reset();
                    if (!SleepAsyncCoordMs(500, currentTipHash)) {
                        break;
                    }
                    continue;
                }
                if (IsParentBlockProducedOrInFlight(currentTipHash, expectedCoordinator)) {
                    break;
                }
                if (ShutdownRequested() || fGenerateBitcoins || fStopAsyncCoord.load(std::memory_order_acquire)) {
                    break;
                }

                Optional<CReserveKey> opReservekey{CReserveKey(pCoordWallet.get())};
                std::unique_ptr<CBlockTemplate> pblocktemplate(CreateNewBlockWithKey(*opReservekey, pCoordWallet.get()));
                if (pblocktemplate && !pblocktemplate->block.vAdamCoordinatorSig.empty()) {
                    LogPrintf("TryAssembleCoordinatorBlockAsync: Assembled coordinator block %s in -gen=0 mode\n",
                        pblocktemplate->block.GetHash().ToString());
                    ProcessBlockFound(&pblocktemplate->block, *pCoordWallet, opReservekey);
                }
                break;
            }

            {
                std::lock_guard<std::mutex> lock(cs_async_coord_thread);
                if (!ShutdownRequested() && !fGenerateBitcoins && !fStopAsyncCoord.load(std::memory_order_acquire) && g_wallet_manager.GetPrimaryWallet() &&
                    hashAsyncCoordTargetTip != currentTipHash) {
                    continue;
                }
                fAsyncCoordRunning.store(false);
                return;
            }
        }
    });
}

void GenerateBitcoins(bool fGenerate, CWallet* pwallet, int nThreads)
{
    std::lock_guard<std::mutex> minerLock(cs_miner_threads);
    static boost::thread_group* minerThreads = NULL;
    if (fGenerate && nThreads < 0) {
        nThreads = std::min<int>(16, std::max<int>(1, GetNumCores()));
    }
    fGenerateBitcoins = fGenerate;
    g_nConfiguredMinerThreads.store((!fGenerate || nThreads == 0) ? 0 : nThreads);

    if (minerThreads != NULL) {
        minerThreads->interrupt_all();
        minerThreads->join_all();
        delete minerThreads;
        minerThreads = NULL;
    }
    g_adamSolverPool.Stop();

    fStopAsyncCoord.store(true, std::memory_order_release);
    NotifyQuorumSigShareArrived();
    std::thread coordThreadToJoin;
    {
        std::lock_guard<std::mutex> asyncLock(cs_async_coord_thread);
        if (asyncCoordAssembleThread.joinable()) {
            coordThreadToJoin = std::move(asyncCoordAssembleThread);
        }
    }
    // Join outside cs_async_coord_thread so ThreadMessageHandler is never blocked on asyncLock
    if (coordThreadToJoin.joinable()) {
        coordThreadToJoin.join();
    }
    fStopAsyncCoord.store(false, std::memory_order_release);

    if (nThreads == 0 || !fGenerate) {
        {
            std::lock_guard<std::mutex> lock(cs_auto_register_thread);
            if (autoRegisterThread.joinable()) {
                autoRegisterThread.join();
            }
        }
        return;
    }

    const CBlockIndex* pindexTip = GetChainTip();
    const int nSpawnThreads = (pindexTip && IsAdamActive(pindexTip->nHeight + 1, Params().GetConsensus())) ? 1 : nThreads;
    minerThreads = new boost::thread_group();
    for (int i = 0; i < nSpawnThreads; i++)
        minerThreads->create_thread(boost::bind(&ThreadBitcoinMiner, pwallet));
}

// ppcoin: stake minter thread
void ThreadStakeMinter()
{
    boost::this_thread::interruption_point();
    LogPrintf("ThreadStakeMinter started\n");
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    try {
        BitcoinMiner(pwallet.get(), true);
        boost::this_thread::interruption_point();
    } catch (const boost::thread_interrupted&) {
        LogPrintf("ThreadStakeMinter interrupted\n");
    } catch (const std::exception& e) {
        LogPrintf("ThreadStakeMinter() exception \n");
    } catch (...) {
        LogPrintf("ThreadStakeMinter() error \n");
    }
    LogPrintf("ThreadStakeMinter exiting,\n");
}

#else
int GetConfiguredMinerThreads() { return 0; }
void TryAssembleCoordinatorBlockAsync(const uint256&) {}
#endif // ENABLE_WALLET
