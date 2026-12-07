// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2016-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_MINER_H
#define BITCOIN_MINER_H

#include "crypto/bls.h"
#include "primitives/block.h"

#include <atomic>
#include <stdint.h>

class CBlock;
class CBlockHeader;
class CBlockIndex;
class CKey;
class CKeyID;
class COutput;
class CReserveKey;
class CScript;
class CWallet;

static const bool DEFAULT_PRINTPRIORITY = false;

struct CBlockTemplate;

/** Generate a new block, without valid proof-of-work */
CBlockTemplate* CreateNewBlock(const CScript& scriptPubKeyIn, CWallet* pwallet, bool fProofOfStake, std::vector<COutput>* availableCoins = nullptr);
/** Modify the extranonce in a block */
void IncrementExtraNonce(CBlock* pblock, CBlockIndex* pindexPrev, unsigned int& nExtraNonce);
/** Check mined block */
void UpdateTime(CBlockHeader* block, const CBlockIndex* pindexPrev);

#ifdef ENABLE_WALLET
    /** Run the miner threads */
    void GenerateBitcoins(bool fGenerate, CWallet* pwallet, int nThreads);
    /** Generate a new block, without valid proof-of-work */
    CBlockTemplate* CreateNewBlockWithKey(CReserveKey& reservekey, CWallet* pwallet);

    void BitcoinMiner(CWallet* pwallet, bool fProofOfStake);
    void ThreadStakeMinter();
#endif // ENABLE_WALLET

extern std::atomic<bool> fGenerateBitcoins;
extern std::atomic<double> dHashesPerSec;
extern std::atomic<int64_t> nHPSTimerStart;
extern std::atomic<int> nMintableLastCheck;

int GetGenProcLimit();
void SetGenProcLimit(int nLimit);
int GetConfiguredMinerThreads();
bool TryAcquireMinerRegistrationSlot();
void ReleaseMinerRegistrationSlot();
struct CMinerRegistrationSlotGuard {
    bool fAcquired{false};
    CMinerRegistrationSlotGuard() : fAcquired(TryAcquireMinerRegistrationSlot()) {}
    ~CMinerRegistrationSlotGuard() {
        if (fAcquired) ReleaseMinerRegistrationSlot();
    }
    CMinerRegistrationSlotGuard(const CMinerRegistrationSlotGuard&) = delete;
    CMinerRegistrationSlotGuard& operator=(const CMinerRegistrationSlotGuard&) = delete;
};
bool HasCoordinatorKey(const CPubKey& coordinatorPubKey, CWallet* pwallet, CKey& coordKeyOut);
bool ResolveLocalSigningKey(const CPubKey& targetPubKey, CWallet* pwallet, int nHeight, CKey& ecdsaKeyOut, CBLSSecretKey& blsKeyOut, bool& fOperatorBlsOnlyOut, const CBlockIndex* pindexRef = nullptr);
bool SignAdamOrDip3(const uint256& hash, const CKey& ecdsaKey, const CBLSSecretKey& blsKey, bool fOperatorBlsOnly, std::vector<unsigned char>& vchSigOut, const std::string& dst = BLS_DST);
bool AcquireCoordinatorProposalSlot(const uint256& parentHash, const CPubKey& coordKey, const uint256& requestId, bool fMarkProduced = false);
class RemoteCoordinatorProposalGuard {
public:
    RemoteCoordinatorProposalGuard() = default;
    ~RemoteCoordinatorProposalGuard();

    RemoteCoordinatorProposalGuard(const RemoteCoordinatorProposalGuard&) = delete;
    RemoteCoordinatorProposalGuard& operator=(const RemoteCoordinatorProposalGuard&) = delete;

    bool Acquire(const uint256& parentHash, const CPubKey& coordKey, const uint256& requestId);
    void SetRequestId(const uint256& reqId) { m_requestId = reqId; }
    void MarkProduced();

private:
    bool m_active{false};
    bool m_produced{false};
    uint256 m_parentHash;
    CPubKey m_coordKey;
    uint256 m_requestId;
};
void AgeCoordinatorProposalSlotsForTest(int64_t nSeconds);
void TryAssembleCoordinatorBlockAsync(const uint256& tipHash);

enum class ExternalMinerKind : uint8_t {
    UNKNOWN = 0,
    CPUMINER = 1,
    CCMINER = 2,
};

struct ExternalAdamMinerInfo {
    CKeyID keyId;
    ExternalMinerKind kind = ExternalMinerKind::UNKNOWN;
};

void RecordExternalAdamMinerPoll(const CKeyID& targetKeyId, bool fWildcardWalletPoll, ExternalMinerKind kind = ExternalMinerKind::UNKNOWN);
bool IsExternalAdamMinerActive(const CKeyID& keyId, int64_t nMaxAgeSecs = 25);
bool HasAnyActiveExternalAdamMiner(int64_t nMaxAgeSecs = 25);
std::vector<ExternalAdamMinerInfo> GetActiveExternalAdamMiners(int64_t nMaxAgeSecs = 25);
ExternalMinerKind GetExternalAdamMinerKind(const CKeyID& keyId, int64_t nMaxAgeSecs = 25);
int64_t GetExternalAdamMinerAgeSecs(const CKeyID& keyId, int64_t nMaxAgeSecs = 25);
uint64_t GetExternalAdamMinerActivityDigest(int64_t nMaxAgeSecs = 25);

struct CBlockTemplate {
    CBlock block;
    std::vector<CAmount> vTxFees;
    std::vector<int64_t> vTxSigOps;
    std::vector<unsigned char> vchCoinbaseCommitment;
};

#endif // BITCOIN_MINER_H
