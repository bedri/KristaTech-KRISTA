// Copyright (c) 2011-2013 The PPCoin developers
// Copyright (c) 2013-2014 The NovaCoin Developers
// Copyright (c) 2014-2018 The BlackCoin Developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_KERNEL_H
#define KRISTATECH_KERNEL_H

#include "main.h"
#include "stakeinput.h"

#define HASH_DRIFT 45

class CStakeKernel {
public:
    /**
     * CStakeKernel Constructor
     *
     * @param[in]   pindexPrev      index of the parent of the kernel block
     * @param[in]   stakeInput      input for the coinstake of the kernel block
     * @param[in]   nBits           target difficulty bits of the kernel block
     * @param[in]   nTimeTx         time of the kernel block
     */
    CStakeKernel(const CBlockIndex* const pindexPrev, CStakeInput* stakeInput, unsigned int nBits, int nTimeTx, const CCoinsViewCache* pView = nullptr);

    // Return stake kernel hash
    uint256 GetHash() const;

    // Set time for iterative time slot evaluation
    void SetTime(int nTimeIn) { nTime = nTimeIn; }

    // Check that the kernel hash meets the target required
    bool CheckKernelHash(bool fSkipLog = false) const;

    // Return MPA-weighted stake amount (including PoL multiplier if active)
    CAmount GetStakeValue() const { return stakeValue; }

private:
    const CBlockIndex* pindexPrev{nullptr};
    // kernel message hashed
    CDataStream stakeModifier{CDataStream(SER_GETHASH, 0)};
    int nTimeBlockFrom{0};
    CDataStream stakeUniqueness{CDataStream(SER_GETHASH, 0)};
    int nTime{0};
    // hash target
    unsigned int nBits{0};     // difficulty for the target
    CAmount stakeValue{0};     // target multiplier
};

/* PoS Validation */

/*
 * Stake                Check if stakeInput can stake a block on top of pindexPrev
 *
 * @param[in]   pindexPrev      index of the parent block of the block being staked
 * @param[in]   stakeInput      input for the coinstake
 * @param[in]   nBits           target difficulty bits
 * @param[in]   nTimeTx         new blocktime
 * @return      bool            true if stake kernel hash meets target protocol
 */
bool Stake(const CBlockIndex* pindexPrev, CStakeInput* stakeInput, unsigned int nBits, int64_t& nTimeTx);

/*
 * CheckProofOfStake    Check if block has valid proof of stake
 *
 * @param[in]   block           block with the proof being verified
 * @param[out]  strError        string returning error message (if any, else empty)
 * @param[in]   pindexPrev      index of the parent block
 *                              (if nullptr, it will be searched in mapBlockIndex)
 * @return      bool            true if the block has a valid proof of stake
 */
bool CheckProofOfStake(const CBlock& block, std::string& strError, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);

/*
 * GetStakeKernelHash   Return stake kernel of a block
 *
 * @param[out]  hashRet         hash of the kernel (set by this function)
 * @param[in]   block           block with the kernel to return
 * @param[in]   pindexPrev      index of the parent block
 *                              (if nullptr, it will be searched in mapBlockIndex)
 * @return      bool            false if kernel cannot be initialized, true otherwise
 */
bool GetStakeKernelHash(uint256& hashRet, const CBlock& block, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);

enum MPAWeightType {
    MPA_WEIGHT_POS = 0,
    MPA_WEIGHT_POL = 1
};

bool GetTransactionBurnAmount(const CTransaction& tx, int nHeight, CAmount& nBurnAmountOut);
bool ResolveCoinOnBranch(const COutPoint& prevout, CTxOut& txoutOut, int& nHeightOut, CBlockIndex** ppindexFromOut = nullptr, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);
bool IsValidPoLSelfRenewal(const CTransaction& tx, unsigned int nIn, const CTxOut& prevout, int nSpendHeight);
CAmount CalculateMPAWeight(const COutPoint& prevout, CAmount nAmount, int nTimeTx, const CBlockIndex* pindexPrev, int& nWeightType, const CCoinsViewCache* pView = nullptr);

/** Normalized PoS kernel score for fair best-kernel selection and coordinator auction comparison. */
struct CPoSKernelScore {
    int64_t nTime{0};
    uint256 hashKernel;
    CAmount nStakeWeight{0};
    COutPoint prevout;
};

/** Compute the V2 stake modifier matching CStakeKernel's initialization for pindexPrev. */
uint256 ComputeStakeModifierV2ForKernel(const CBlockIndex* pindexPrev);

/** Compute the PoS kernel hash directly from pre-resolved inputs without temporary CDataStream allocations. */
uint256 ComputeStakeKernelHash(const uint256& modV2, int nTimeBlockFrom, const COutPoint& outpoint, int nTime);

/** Verify whether hashProofOfStake meets the weighted PoS target for nBits / stakeValue at nNextHeight. */
bool CheckStakeKernelTarget(const uint256& hashProofOfStake, unsigned int nBits, CAmount stakeValue, int nNextHeight, uint256* pbnTargetOut = nullptr);

/** Return true iff score a is strictly better than score b (earlier slot wins, then exact 320-bit H/weight). */
bool IsBetterPoSKernelScore(const CPoSKernelScore& a, const CPoSKernelScore& b);

/** Compute the PoS kernel score of a PoS block relative to pindexPrev. */
bool ComputeBlockPoSKernelScore(const CBlock& block, const CBlockIndex* pindexPrev, const CCoinsViewCache* pView, CPoSKernelScore& scoreOut);

#endif // KRISTATECH_KERNEL_H
