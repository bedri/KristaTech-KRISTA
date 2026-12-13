// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_ADAM_H
#define BITCOIN_ADAM_H

#include "pubkey.h"
#include "key.h"
#include "uint256.h"
#include "crypto/bls.h"
#include "consensus/params.h"
#include "primitives/block.h"
#include "netbase.h"
#include "sync.h"
#include "script/script.h"
#include "script/standard.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

class CBlockIndex;
class CCoinsViewCache;
class CKeyStore;
struct CPoSKernelScore;

extern RecursiveMutex cs_adam_seeds;
extern std::map<uint256, uint256> mapAdamSeeds;
extern std::map<uint256, uint256> mapSeedToBlockHash;
void CacheAdamSeedLocked(const uint256& blockHash, const uint256& seed);

extern RecursiveMutex cs_recent_vrf_proofs;
extern std::map<uint256, std::vector<unsigned char>> mapRecentVRFProofs;

struct CAdamBlsPinCache {
    uint256 hashBestBlock;
    std::map<CPubKey, std::pair<CBLSPubKey, int>> mapPinnedBLS;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(hashBestBlock);
        READWRITE(mapPinnedBLS);
    }
};

struct CCachedBlockRegEntry {
    bool isCoinLock{false};
    COutPoint outpoint;
    CAmount nValue{0};
    CPubKey pubkey;
    int64_t lockTime{0};
    uint256 challenge;
    CBLSPubKey blsPubKey;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(isCoinLock);
        READWRITE(outpoint);
        READWRITE(nValue);
        READWRITE(pubkey);
        READWRITE(lockTime);
        READWRITE(challenge);
        READWRITE(blsPubKey);
    }
};

struct CAdamBlockRegStateCache {
    uint256 hashBestBlock;
    uint256 cachedGenesisHash;
    std::vector<std::pair<uint256, CPubKey>> vBootstrapBlockKeys;
    std::vector<std::pair<uint256, std::vector<CCachedBlockRegEntry>>> vRecentBlockRegs;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(hashBestBlock);
        READWRITE(cachedGenesisHash);
        READWRITE(vBootstrapBlockKeys);
        READWRITE(vRecentBlockRegs);
    }
};

struct CAdamValidatorPoolInfo {
    CPubKey pubkey;
    std::string track;
    int64_t nUnlockHeight{0};
};

extern bool g_fAdamStateInitialized;
extern std::atomic<uint64_t> g_nAdamStateGen;
void InitializeAdamState(bool fForceRescan = false);
bool FlushAdamStateToDisk(const uint256& hashBestBlock);
void InitializeAdamMinerRegCache(bool fForceRescan = false);
bool FlushAdamMinerRegCacheToDisk(const uint256& hashBestBlock);
void SetAdamSeedForBlock(const uint256& blockHash, const uint256& seed);
void ClearAdamSeedCache();
bool ExportAdamMinerRegCacheSnapshot(const uint256& hashBestBlock, CAdamBlockRegStateCache& stateOut);
void ImportAdamSnapshotState(const CAdamBlsPinCache& blsPins, const CAdamBlockRegStateCache& regCache, const CBlockIndex* pindexSnapshot);
void BumpAdamStateGen();
PinActivePredicate MakeActiveChainPinPredicate(const CBlockIndex* pindexRef = nullptr);
PinActivePredicate MakeActiveChainPinPredicate(const uint256& prevBlockHash);
bool CheckRegistrationBlsBinding(const CPubKey& minerPubKey, const CBLSPubKey& blsPk, const CBLSSignature& blsPoP, int nHeight, const CBlockIndex* pindexPrev, const CCoinsViewCache* pView, bool fCheckUniqueness, std::string& strRejectReasonOut);
uint256 ComputeZeroCoinOwnerAuthHash(const CPubKey& minerPubKey, const CBLSPubKey& blsPk, const uint256& challengeHash, int64_t lockTime);
bool VerifyZeroCoinInputAuth(const CTransaction& tx, const CPubKey& minerPubKey, const CBLSPubKey& blsPk, const uint256& challengeHash, int64_t lockTime, bool fRequireOwnerSig, std::string& strRejectReasonOut);
void RegisterBlockAdamActivity(const CBlock& block, int nHeight, const CCoinsViewCache* pView = nullptr, bool fTrustedReplay = false);
uint256 ComputeNextAdamSeed(const uint256& prevSeed, const std::vector<unsigned char>& vAdamVRFProof);

#include "consensus/adam_state_machine.h"

// Helper functions for ADAM (A Decentralized Approach Model) cooperative consensus

static const CAmount MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN;
static const int64_t ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = Consensus::AdamStateMachine::FALLBACK_COORDINATOR_TIMEOUT_SECS;
static const int ADAM_MODELD_MINERS_COUNT = Consensus::Params::ADAM_MODELD_MINERS_COUNT;
static const int ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
static const int ADAM_MODELD_FREE_TRACK_QUOTA = Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA;
static const int64_t ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = Consensus::Params::ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS;
static const int64_t ADAM_COMMITTEE_FALLBACK_SLOT_SECS = Consensus::Params::ADAM_COMMITTEE_FALLBACK_SLOT_SECS;
static const int64_t ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = Consensus::Params::ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS;
static const int64_t ADAM_THRESHOLD_RELAXATION_SLOT_SECS = Consensus::Params::ADAM_THRESHOLD_RELAXATION_SLOT_SECS;
static const int ADAM_MODELD_MIN_RELAXED_THRESHOLD = Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD;
static const int64_t ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS = Consensus::Params::ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS;
static_assert(ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + ADAM_MODELD_FREE_TRACK_QUOTA == ADAM_MODELD_MINERS_COUNT,
              "Model D miner track quotas must sum to ADAM_MODELD_MINERS_COUNT");
static const int ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100;
static const int ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1;
static const size_t MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150;
static const int ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240;
static const int ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 = 10;
static const int ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20;
static const int ADAM_VRF_KEY_MATURITY = 100;

/**
 * Check if ADAM consensus is active at the given height.
 */
inline bool IsAdamActive(int nHeight, const Consensus::Params& params) {
    return params.NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD);
}

/**
 * Check if Model D reward split is active at the given height.
 */
bool IsModelDActive(int nHeight);

/**
 * Check if cooperative ADAM miner committee seat payouts (30% miner pool + unclaimed burn/treasury split)
 * are active at the given height (active in Model D).
 */
bool IsAdamValidatorSplitActive(int nHeight);

/**
 * Generate a deterministic private key from an index.
 */
CKey GetAdamDeterministicKey(int index);

/**
 * Generate a deterministic public key from an index.
 */
CPubKey GetAdamDeterministicPubKey(int index);

struct CAdamMinerPoolSnapshot {
    uint256 blockHash;
    int nHeight{-1};
    uint64_t nStateGen{0};
    std::vector<CPubKey> vPool;
    std::set<CPubKey> setMasternodeKeys;
    std::set<CPubKey> setCoinLockKeys;
    std::set<CPubKey> setBootstrapKeys;
    std::set<CPubKey> setMaturedKeys;
    std::map<CPubKey, CBLSPubKey> mapPoolBlsKeys;
    std::map<CBLSPubKey, CPubKey> mapBlsToOwner;
    size_t nExplicitValidatorCount{0};
    size_t nFundedValidatorCount{0};
    size_t nZeroCoinCount{0};
};
using CAdamMinerPoolSnapshotCPtr = std::shared_ptr<const CAdamMinerPoolSnapshot>;

class CBlockIndex;

/**
 * Get a shared immutable snapshot of the ADAM validator pool at nHeight.
 */
CAdamMinerPoolSnapshotCPtr GetAdamMinerPoolSnapshot(int nHeight = -1, const CCoinsViewCache* pView = nullptr, const CBlockIndex* pindexRef = nullptr);

/**
 * Get the pool of potential miners/coordinators, optionally outputting the sets of
 * Active Masternode keys (4,200 KRISTA — LLMQ/Passive/Coordinator only),
 * Coin-Lock miner keys (250 KRISTA), the count of explicitly registered validators,
 * and the count of funded validators (Active MNs + Coin-Lock).
 */
std::vector<CPubKey> GetAdamMinerPool(int nHeight = -1, const CCoinsViewCache* pView = nullptr, std::set<CPubKey>* pMasternodeKeysOut = nullptr, std::set<CPubKey>* pCoinLockKeysOut = nullptr, size_t* pExplicitCountOut = nullptr, size_t* pFundedCountOut = nullptr, std::set<CPubKey>* pBootstrapKeysOut = nullptr, std::set<CPubKey>* pMaturedKeysOut = nullptr, std::map<CPubKey, CBLSPubKey>* pPoolBlsKeysOut = nullptr, size_t* pZeroCoinCountOut = nullptr, const CBlockIndex* pindexRef = nullptr);

/**
 * Return detailed read-only validator pool entries (pubkey, track, unlock_height) for RPC / UI.
 */
std::vector<CAdamValidatorPoolInfo> GetAdamMinerPoolDetailed(int nHeight = -1);

/**
 * Return the number of funded validators (Active Masternodes + 250 KRISTA Coin-Lock,
 * excluding Zero-Coin PoW, Block 1..199 bootstrap, and Regtest synthetic keys) at nHeight.
 */
size_t GetFundedAdamMinerPoolCount(int nHeight = -1, const CCoinsViewCache* pView = nullptr);

/**
 * Return the number of Active Masternodes (4,200 KRISTA) at nHeight.
 */
int GetActiveMasternodePoolCount(int nHeight = -1, const CCoinsViewCache* pView = nullptr);

/**
 * Return deterministic PoBLS fallback coordinator candidates for nBlockHeight
 * (all active Masternodes except primaryCoordinator; falls back to vFallbackMiners when < 2 MNs exist).
 */
std::vector<CPubKey> GetAdamFallbackCoordinatorCandidates(
    int nBlockHeight,
    const CPubKey& primaryCoordinator,
    const std::vector<CPubKey>& vFallbackMiners,
    const CBlockIndex* pindexPrev = nullptr,
    const CCoinsViewCache* pView = nullptr);

/**
 * Pure helper to elect the 10-miner ADAM committee using the 6 Coin-Lock + 4 Free track quotas
 * with bidirectional spillover, optionally outputting the ordered standby miner list.
 */
void ElectDualTrackValidators(
    const uint256& hashAdamSeed,
    const std::vector<CPubKey>& pool,
    const std::set<CPubKey>& coinLockKeys,
    const CPubKey& excludeKey,
    int minCount,
    std::vector<CPubKey>& vSelectedMinersOut,
    std::vector<CPubKey>* pvStandbyMinersOut = nullptr,
    int nCoinLockQuota = -1,
    int nFreeQuota = -1);

/**
 * Get the ADAM rolling seed for a block index.
 */
uint256 GetAdamSeed(const CBlockIndex* pindex);

/**
 * Select n miners and 1 coordinator deterministically using the rolling seed,
 * optionally outputting the ordered standby validator list.
 */
bool SelectAdamNodes(
    const uint256& hashAdamSeed,
    const Consensus::Params& params,
    std::vector<CPubKey>& vSelectedMinersOut,
    CPubKey& coordinatorOut,
    int nBlockHeight = -1,
    const CCoinsViewCache* pView = nullptr,
    std::vector<CPubKey>* pvStandbyMinersOut = nullptr,
    const CBlockIndex* pindexRef = nullptr);

/**
 * Resolve the effective 10-miner committee and solution vector for a given elapsed block time,
 * substituting unlocked same-track standby miners in sequential rank order into silent primary seats
 * when nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS.
 */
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
    const std::set<CPubKey>* pCoinLockKeys = nullptr,
    const CCoinsViewCache* pView = nullptr);

/**
 * Validate a block's vAdamMiners against the primary committee and unlocked same-track standby miners.
 */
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
    const std::set<CPubKey>* pCoinLockKeys = nullptr,
    const CCoinsViewCache* pView = nullptr);



/**
 * Get the name of a puzzle hash algorithm.
 */
std::string GetAdamPuzzleAlgoName(int algoIndex);

/**
 * Get the deterministic 3-permutation algorithm indices for an elected miner based on hashPrevBlock.
 */
void GetAdam3PermutationAlgos(const uint256& hashPrevBlock, const CPubKey& minerKey, int& algo1, int& algo2, int& algo3);

/**
 * Calculate the puzzle hash using the chosen algorithm.
 */
uint256 CalculateAdamPuzzleHash(int algoIndex, const unsigned char* pbegin, const unsigned char* pend);

/**
 * Verify a partial PoW solution submitted by a miner.
 */
bool VerifyAdamSolution(const uint256& hashPrevBlock, const uint256& hashAdamSeed, const CPubKey& minerKey, const std::vector<unsigned char>& vchSolution, unsigned int nBits, int nVersion = 0, int nHeight = -1, int knownMinerIdx = -1, const CCoinsViewCache* pView = nullptr);
bool HasExactAdamSolutionEncoding(const std::vector<unsigned char>& vchSolution);

/**
 * Resolve KTDIP3 operator BLS public key or verify pure BLS / hybrid ECDSA+BLS signatures.
 */
bool ResolveDip3OperatorBlsPubKey(const CPubKey& ownerPubKey, int nHeight, CBLSPubKey& blsPubKeyOut, const CBlockIndex* pindexRef = nullptr);
bool ResolveDip3OwnerByOperatorBls(const CBLSPubKey& operatorBlsPubKey, int nHeight, CPubKey& ownerPubKeyOut, const CBlockIndex* pindexRef = nullptr);
bool VerifyAdamOrDip3Signature(const uint256& hash, const CPubKey& ownerPubKey, const std::vector<unsigned char>& vchSig, int nHeight, const CBlockIndex* pindexRef = nullptr, CBLSPubKey* pBlsPubKeyOut = nullptr, CBLSSignature* pBlsSigOut = nullptr, BLSDomain domain = BLSDomain::LEGACY_DEFAULT);

/**
 * Verify the Coordinator's VRF proof signature.
 */
bool VerifyAdamVRFProof(const uint256& prevSeed, const std::vector<unsigned char>& vchProof, const CPubKey& coordinatorKey, int nHeight = -1, const CBlockIndex* pindexRef = nullptr);

/**
 * Verify the Coordinator's signature on the block header hash.
 */
bool VerifyAdamCoordinatorSig(const CBlockHeader& block, const CPubKey& coordinatorKey, const uint256* pBlockHash = nullptr, int nHeight = -1, const CBlockIndex* pindexRef = nullptr);

struct CAdamSolutionMsg {
    uint256 hashPrevBlock;
    CPubKey minerKey;
    std::vector<unsigned char> vchSolution;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(hashPrevBlock);
        READWRITE(minerKey);
        READWRITE(LIMITED_VECTOR(vchSolution, 512));
    }
};

extern RecursiveMutex cs_adam_solutions;
extern std::map<uint256, std::map<CPubKey, std::vector<unsigned char>>> mapAdamSolutionsCache;
extern std::map<uint256, std::map<CPubKey, int64_t>> mapAdamSolutionFirstSeen;
extern std::map<uint256, std::vector<CAdamSolutionMsg>> mapOrphanAdamSolutions;

void RecordAdamSolutionTimestampLocked(const uint256& hashPrevBlock, const CPubKey& minerKey, int64_t nNow = 0);
bool EvictOldestAdamSolutionBlockLocked(const uint256& keepHash1, const uint256& keepHash2);
void ProcessOrphanAdamSolutions(const uint256& hash);

static constexpr size_t MAX_ADAMSOL_SYNC_PER_PEER = 32;
std::vector<CAdamSolutionMsg> CollectCachedAdamSolutionsForTip(const uint256& hashPrevBlock, size_t nMaxCount = MAX_ADAMSOL_SYNC_PER_PEER);

struct CAdamAdaptivePoWStats {
    int nTipHeight = 0;
    int nEvalHeight = 0;
    bool fAdaptiveActive = false;
    int nActivationHeight = 0;

    size_t nMasternodeCount = 0;
    size_t nCoinLockCount = 0;
    size_t nZeroCoinCount = 0;
    size_t nBootstrapCount = 0;
    size_t nTotalPoolCount = 0;

    int nZeroCoinBaseBits = 0;
    int nZeroCoinExtraBits = 0;
    int nZeroCoinBits = 0;
    uint64_t nZeroCoinMultiplier = 1;
    uint256 zeroCoinTarget;
    int nZeroCoinChallengeWindow = ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2;
};

uint256 GetZeroCoinPoWLimit(const std::string& networkId);
int GetZeroCoinRegPeriod(int nHeight);
int GetZeroCoinChallengeWindow(int nHeight);
int GetBasePoWLeadingZeroBits(const std::string& networkId, bool fZeroCoin = true);
int GetAdaptivePoWExtraBits(size_t nActiveTrackCount, bool fZeroCoin = true);
uint256 ComputeAdaptivePoWTarget(const std::string& networkId, size_t nActiveTrackCount, bool fZeroCoin = true);
uint256 GetAdaptiveZeroCoinPoWLimit(int nSpendHeight, const CBlockIndex* pindexChallenge, const CCoinsViewCache* pView = nullptr, int* pExtraBitsOut = nullptr, size_t* pActiveCountOut = nullptr);
struct CAdamTrackEstimate {
    int nSeats = 0;
    size_t nActivePool = 0;
    CAmount nSeatPayout = 0;
    int64_t nBlocksPerDay = 2880;
    double dSelectionProb = 0.0;
    double dEstDailyHits = 0.0;
    CAmount nEstDailyReward = 0;
};

CAmount GetModelDValidatorSeatPayout(int nHeight, int nActiveMNs = -1);
CAdamTrackEstimate EstimateAdamTrackEconomy(size_t nActivePool, int nSeats, int nRefHeight, int64_t nTargetSpacingSecs, int nActiveMNs = -1);
CAdamAdaptivePoWStats GetAdamAdaptivePoWStats(int nTipHeight = -1);
bool SolveMinerRegistrationPoW(const unsigned char prefix76[76], const uint256& target, int nThreads, uint32_t& nonceOut, uint256& hashOut, const std::function<bool()>& fnShouldAbort);
void BuildZeroCoinRegistrationHeaderPrefix(const uint256& challenge, const CPubKey& pubkey, unsigned char outPrefix76[76], const CBLSPubKey& blsPubKey);
uint256 ComputeZeroCoinRegistrationHash(uint32_t nNonce, const uint256& challenge, const CPubKey& pubkey, const CBLSPubKey& blsPubKey);

// Proof of BLS (PoBLS) Ticket & XOR Metric Distance Lottery functions
uint256 ComputePoBLSTicket(const CBLSPubKey& blsPubKey, const CBLSSignature& blsSig, int nBlockHeight);
bool ExtractPoBLSTicketFromSolution(const std::vector<unsigned char>& vchSolution, int nBlockHeight, uint256& ticketHashOut, const CPubKey* pMinerKey = nullptr, const CBlockIndex* pindexRef = nullptr);
uint256 ComputePoBLSTarget(const uint256& hashAdamSeed, int nBlockHeight);
uint256 ComputePoBLSXORDistance(const uint256& ticketHash, const uint256& targetHash);
std::vector<CPubKey> RankValidatorsByPoBLSDistance(
    const uint256& hashAdamSeed,
    int nBlockHeight,
    const std::vector<CPubKey>& vMiners,
    const std::map<CPubKey, std::vector<unsigned char>>& mapSolutions,
    const CBlockIndex* pindexPrev = nullptr);

bool GetAdamFallbackCoordinatorForSlot(
    const uint256& hashAdamSeed,
    int nBlockHeight,
    int64_t nTimeElapsed,
    const std::vector<CPubKey>& vMiners,
    const std::map<CPubKey, std::vector<unsigned char>>& mapSolutions,
    CPubKey& activeFallbackOut,
    CPubKey& prevFallbackOut,
    int& rotationIndexOut,
    const CBlockIndex* pindexPrev = nullptr);

// Decentralized Cooperative PoS Coordinator Co-Signing state & helpers
struct CPoSCoordSigEntry {
    CPubKey coordinatorPubKey;
    std::vector<unsigned char> vAdamVRFProof;
    std::vector<unsigned char> vAdamCoordinatorSig;
};

struct CSeenPoSCoordReqEntry {
    CPubKey targetCoordinator;
    CBlockHeader draftHeader;
    uint256 adamSeed;
    int64_t nTime = 0;
};

extern RecursiveMutex cs_pos_coord_sigs;
extern std::map<uint256, CPoSCoordSigEntry> mapPoSCoordSigs;
extern std::map<uint256, CSeenPoSCoordReqEntry> mapSeenPoSCoordReqs;

bool RecordSeenPoSCoordReq(const uint256& reqHash, const CPubKey& targetCoordinator, const CBlockHeader& draftHeader, const uint256& adamSeed);
void RecordPoSCoordSigLocked(const uint256& reqHash, const CPoSCoordSigEntry& entry);
uint256 ComputePoSCoordRequestHash(const CBlock& block, const CPubKey& targetCoordinator);
bool SignPoSCoordRequest(const CBlock& block, const uint256& reqHash, const CKeyStore& keystore, std::vector<unsigned char>& vchSigOut, int nHeight = -1);
bool VerifyPoSCoordRequestAuth(const CBlock& block, const uint256& reqHash, const std::vector<unsigned char>& vchSig, bool enableP2PKH, int nHeight = -1);

// Unified Coordinator PoS Auction (best normalized kernel score wins within a short collection window)
static constexpr int64_t DEFAULT_POS_COORD_AUCTION_WINDOW_MS = 800;
static constexpr int64_t MAX_POS_COORD_AUCTION_WINDOW_MS = 2000;
static constexpr int64_t POS_COORD_AUCTION_SLOT_ANCHOR_CAP_MS = 2000;
static constexpr size_t MAX_POS_COORD_AUCTION_CANDIDATES = 64;

int64_t GetPoSCoordAuctionWindowMs();
void SetPoSCoordAuctionWindowOverrideForTest(int64_t nMs);
void ResetPoSCoordAuctionForTest();
bool HasOpenPoSCoordAuction(const uint256& parentHash, const CPubKey& targetCoordinator);
bool HasLocalCandidateInPoSCoordAuction(const uint256& parentHash, const CPubKey& targetCoordinator);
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
    int64_t nNowMsOverride = -1);
bool WaitForLocalPoSCoordAuctionResult(
    const uint256& parentHash,
    const CPubKey& targetCoordinator,
    const uint256& localReqHash,
    const CBlockIndex* pindexPrev,
    std::vector<unsigned char>& vVRFProofOut,
    std::vector<unsigned char>& vCoordSigOut);
size_t FlushExpiredPoSCoordAuctions(int64_t nNowMsOverride = -1);
void NotifyPoSCoordAuction();
void ThreadPoSCoordAuction();

#endif // BITCOIN_ADAM_H
