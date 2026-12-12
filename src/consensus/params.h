// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2016 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CONSENSUS_PARAMS_H
#define BITCOIN_CONSENSUS_PARAMS_H

#include "amount.h"
#include "optional.h"
#include "uint256.h"
#include "consensus/adam_state_machine.h"
#include <map>
#include <string>

namespace Consensus {

/**
* Index into Params.vUpgrades and NetworkUpgradeInfo
*
* Being array indices, these MUST be numbered consecutively and kept in sync
* with NetworkUpgradeInfo in upgrades.cpp.
*
* Consolidated 3-epoch layout:
* - BASE_NETWORK: Base network + permanent Block-1 rules (SegWit/Taproot,
*   UTXO Hygiene, Adaptive Registration PoW, and Reward Ledger active at >= 1).
* - UPGRADE_MODELD: Unified Block-200 Hybrid Transition Epoch (PoS/PoL v12,
*   BIP65 CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2,
*   ADAM/PoMBL, and KTIP-0016 Model D; lag-1 KTLQ receipts at activation + 1).
* - UPGRADE_TESTDUMMY: Test/upgrade harness placeholder.
*/
enum UpgradeIndex : uint32_t {
    BASE_NETWORK,
    UPGRADE_MODELD,
    // NOTE: Also add new upgrades to NetworkUpgradeInfo in upgrades.cpp
    UPGRADE_TESTDUMMY,
    MAX_NETWORK_UPGRADES,
};

struct NetworkUpgrade {
    /**
     * Height of the first block for which the new consensus rules will be active
     */
    int nActivationHeight;

    /**
     * Special value for nActivationHeight indicating that the upgrade is always active.
     * This is useful for testing, as it means tests don't need to deal with the activation
     * process (namely, faking a chain of somewhat-arbitrary length).
     *
     * New blockchains that want to enable upgrade rules from the beginning can also use
     * this value. However, additional care must be taken to ensure the genesis block
     * satisfies the enabled rules.
     */
    static constexpr int ALWAYS_ACTIVE = 0;

    /**
     * Special value for nActivationHeight indicating that the upgrade will never activate.
     * This is useful when adding upgrade code that has a testnet activation height, but
     * should remain disabled on mainnet.
     */
    static constexpr int NO_ACTIVATION_HEIGHT = -1;
};

/**
 * Parameters that influence chain consensus.
 */
struct Params {
    uint256 hashGenesisBlock;
    uint256 powLimit;
    uint256 posLimit;
    int nCoinbaseMaturity;
    int nFutureTimeDriftPoW;
    int nFutureTimeDriftPoS;
    CAmount nMaxMoneyOut;
    int nPoolMaxTransactions;
    int nStakeMinAge;
    int nStakeMinDepth;
    int nStakeMinDepthV2;
    int64_t nTargetTimespan;
    int64_t nTargetSpacing;
    int nTimeSlotLength;

    // ADAM consensus parameters (KTIP-0016 3-tier role separation: 10-seat miner committee = 5 Coin-Lock + 5 Free; MNs in LLMQ/Passive/Coord only)
    static constexpr int ADAM_MODELD_MINERS_COUNT = 10;
    static constexpr int ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5;
    static constexpr int ADAM_MODELD_FREE_TRACK_QUOTA = 5;
    static constexpr int64_t ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = Consensus::AdamStateMachine::COMMITTEE_FALLBACK_TIMEOUT_SECS;
    static constexpr int64_t ADAM_COMMITTEE_FALLBACK_SLOT_SECS = Consensus::AdamStateMachine::COMMITTEE_FALLBACK_SLOT_SECS;
    static constexpr int64_t ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = Consensus::AdamStateMachine::THRESHOLD_RELAXATION_TIMEOUT_SECS;
    static constexpr int64_t ADAM_THRESHOLD_RELAXATION_SLOT_SECS = Consensus::AdamStateMachine::THRESHOLD_RELAXATION_SLOT_SECS;
    static constexpr int ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3;
    static constexpr int64_t ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS = Consensus::AdamStateMachine::EMERGENCY_LIVENESS_TIMEOUT_SECS;

    int nAdamThresholdModelD;
    int nAdamDifficultyShiftV2;
    int nAdamBootstrapLimit;
    int nAdamQuorumEnforcementHeight;
    int nZeroCoinOwnerAuthHeight{1};
    int nAdamEmergencyLivenessHeight{1};
    int nAdamQuorumResilienceHeight{1};

    int GetAdamMinersCount(int /*nHeight*/) const {
        return ADAM_MODELD_MINERS_COUNT;
    }

    void GetAdamTrackQuotas(int /*nHeight*/, int& nCoinLockOut, int& nFreeOut) const {
        nCoinLockOut = ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
        nFreeOut = ADAM_MODELD_FREE_TRACK_QUOTA;
    }

    int GetAdamThreshold(int /*nHeight*/, int /*nActiveMasternodes*/ = -1) const {
        return nAdamThresholdModelD;
    }

    int GetAdamEffectiveThreshold(int nHeight, int64_t nTimeElapsed, int /*nActiveMasternodes*/ = -1) const {
        const int baseThreshold = GetAdamThreshold(nHeight);
        if (nTimeElapsed < ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS) {
            return baseThreshold;
        }
        const int64_t nRelaxSteps = 1 + ((nTimeElapsed - ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS) / ADAM_THRESHOLD_RELAXATION_SLOT_SECS);
        const int minThreshold = (baseThreshold < ADAM_MODELD_MIN_RELAXED_THRESHOLD)
            ? baseThreshold
            : ADAM_MODELD_MIN_RELAXED_THRESHOLD;
        if (nHeight >= nAdamEmergencyLivenessHeight && nTimeElapsed >= ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS) {
            const int64_t nEmergencySteps = 1 + ((nTimeElapsed - ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS) / ADAM_THRESHOLD_RELAXATION_SLOT_SECS);
            if (nEmergencySteps >= (int64_t)minThreshold) {
                return 0;
            }
            return minThreshold - (int)nEmergencySteps;
        }
        if (nRelaxSteps >= (int64_t)(baseThreshold - minThreshold)) {
            return minThreshold;
        }
        const int relaxed = baseThreshold - (int)nRelaxSteps;
        return (relaxed < minThreshold) ? minThreshold : relaxed;
    }

    // KTDIP3 parameters
    int nPoseReviveCooldownBlocks;
    int nProUpRegCooldownBlocks;

    // Treasury governance parameters
    int nTreasuryGovernanceStartHeight;
    int nTreasuryPayoutInterval{240};

    // KTIP-0015 Reward Ledger parameters
    int64_t nRewardFlushNumerator{21};
    int64_t nRewardFlushDenominator{85};
    CAmount nRewardFlushFloor{COIN / 100};
    int nRewardInactivityFlushBlocks{2880};
    CAmount nRewardMinInactivityFlush{10000};
    int nRewardDustPruneBlocks{259200};
    int nRewardMaxFlushesPerBlock{16};

    // burn addresses
    std::map<std::string, int> mBurnAddresses = {};

    // developer treasury key
    std::string strTreasuryPubKey;

    // Map with network updates
    NetworkUpgrade vUpgrades[MAX_NETWORK_UPGRADES];

    int64_t TargetTimespan() const { return nTargetTimespan; }
    uint256 ProofOfStakeLimit() const { return posLimit; }
    bool MoneyRange(const CAmount& nValue) const { return (nValue >= 0 && nValue <= nMaxMoneyOut); }
    bool IsTimeProtocolV2(const int nHeight) const { return NetworkUpgradeActive(nHeight, UPGRADE_MODELD); }

    int FutureBlockTimeDrift(const int nHeight) const
    {
        // PoS (TimeV2): 14 seconds
        if (IsTimeProtocolV2(nHeight)) return nTimeSlotLength - 1;
        // Pre-ModelD PoW: 2 hours
        return nFutureTimeDriftPoW;
    }

    bool IsValidBlockTimeStamp(const int64_t nTime, const int nHeight) const
    {
        // Before time protocol V2, blocks can have arbitrary timestamps
        if (!IsTimeProtocolV2(nHeight)) return true;
        // Time protocol v2 requires time in slots
        return (nTime % nTimeSlotLength) == 0;
    }

    bool HasStakeMinAgeOrDepth(const int contextHeight, const uint32_t contextTime,
            const int utxoFromBlockHeight, const uint32_t utxoFromBlockTime) const
    {
        if (NetworkUpgradeActive(contextHeight, UPGRADE_MODELD)) {
            return (contextHeight - utxoFromBlockHeight >= nStakeMinDepthV2);
        }
        return (utxoFromBlockTime + nStakeMinAge <= contextTime);
    }

    bool IsBurnAddress(const std::string strAddress, const int nHeight) const
    {
        auto it = mBurnAddresses.find(strAddress);
        return it != mBurnAddresses.end() && it->second < nHeight;
    }

    /**
     * Returns true if the given network upgrade is active as of the given block
     * height. Caller must check that the height is >= 0 (and handle unknown
     * heights).
     */
    bool NetworkUpgradeActive(int nHeight, Consensus::UpgradeIndex idx) const;
};
} // namespace Consensus

#endif // BITCOIN_CONSENSUS_PARAMS_H
