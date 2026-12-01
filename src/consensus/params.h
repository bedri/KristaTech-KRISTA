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
* Activation heights may differ in relative order across networks (for example
* Mainnet vs Regtest); CurrentEpoch() and NextEpoch() compare the actual
* nActivationHeight values directly rather than relying on enum ordering.
*/
enum UpgradeIndex : uint32_t {
    BASE_NETWORK,
    UPGRADE_HARDENING_V1,
    UPGRADE_HARDENING_V2,
    UPGRADE_POS,
    UPGRADE_BIP65,
    UPGRADE_TIME_PROTOCOL_V2,
    UPGRADE_P2PKH_BLOCK_SIGNATURES,
    UPGRADE_STAKE_MIN_DEPTH_V2,
    UPGRADE_ADAM,
    UPGRADE_ADAM_V2,
    UPGRADE_POMBL,
    UPGRADE_MODELD,
    UPGRADE_DIP3,
    UPGRADE_FAIRNESS,
    UPGRADE_HARDENING_V3,
    UPGRADE_HARDENING_V4,
    UPGRADE_SEGWIT,
    UPGRADE_LLMQ_RECEIPT,
    UPGRADE_UTXO_HYGIENE,
    UPGRADE_ADAPTIVE_POW,
    UPGRADE_REWARD_LEDGER,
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

    // ADAM consensus parameters (Model D unified 15-seat committee: 8 MN + 2 Coin-Lock + 5 Open PoW)
    static constexpr int ADAM_MODELD_MINERS_COUNT = 15;
    static constexpr int ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA = 10;
    static constexpr int ADAM_MODELD_MASTERNODE_TRACK_QUOTA = 8;
    static constexpr int ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 2;
    static constexpr int ADAM_MODELD_OPEN_POW_TRACK_QUOTA = 5;
    static constexpr int ADAM_MODELD_ZERO_COIN_OPEN_SEATS = 2;
    static constexpr uint64_t ADAM_COORD_WEIGHT_MASTERNODE = 65; // round(sqrt(4200))
    static constexpr uint64_t ADAM_COORD_WEIGHT_COIN_LOCK = 16;  // legacy pre-V2 Coin-Lock weight
    static constexpr uint64_t ADAM_COORD_WEIGHT_POW_LOCK = 4;    // legacy pre-V2 PoW-Lock weight
    static constexpr uint64_t ADAM_COORD_WEIGHT_COIN_LOCK_V2 = 8; // V2 Sybil-hardened Coin-Lock weight
    static constexpr uint64_t ADAM_COORD_WEIGHT_POW_LOCK_V2 = 2;  // V2 Sybil-hardened PoW-Lock weight
    static constexpr int ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8;
    static constexpr int64_t ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = Consensus::AdamStateMachine::COMMITTEE_FALLBACK_TIMEOUT_SECS;
    static constexpr int64_t ADAM_COMMITTEE_FALLBACK_SLOT_SECS = Consensus::AdamStateMachine::COMMITTEE_FALLBACK_SLOT_SECS;
    static constexpr int64_t ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = Consensus::AdamStateMachine::THRESHOLD_RELAXATION_TIMEOUT_SECS;
    static constexpr int64_t ADAM_THRESHOLD_RELAXATION_SLOT_SECS = Consensus::AdamStateMachine::THRESHOLD_RELAXATION_SLOT_SECS;
    static constexpr int ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8;
    static constexpr int ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3;

    int nAdamThresholdModelD;
    int nAdamDifficultyShiftV2;
    int nAdamBootstrapLimit;
    int nAdamThresholdBootstrapLimit;
    int nAdamCoordWeightV2Height;

    int GetAdamMinersCount(int /*nHeight*/) const {
        return ADAM_MODELD_MINERS_COUNT;
    }

    void GetAdamTrackQuotas(int /*nHeight*/, int& nMnOut, int& nCoinLockOut, int& nOpenPoWOut, int& nZeroCoinMaxOut) const {
        nMnOut = ADAM_MODELD_MASTERNODE_TRACK_QUOTA;
        nCoinLockOut = ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
        nOpenPoWOut = ADAM_MODELD_OPEN_POW_TRACK_QUOTA;
        nZeroCoinMaxOut = ADAM_MODELD_ZERO_COIN_OPEN_SEATS;
    }

    int nAdamQuorumEnforcementHeight;
    int nAdamDualTrackHeight;
    int nAdamOpenEntryHeight;
    int nLlmqWitnessIsolationHeight;

    bool IsAdamOpenEntryActive(int nHeight) const {
        return nAdamOpenEntryHeight > 0 && nHeight >= nAdamOpenEntryHeight;
    }

    bool IsLlmqWitnessIsolated(int nHeight) const {
        return nLlmqWitnessIsolationHeight > 0 && nHeight >= nLlmqWitnessIsolationHeight;
    }

    int GetAdamThreshold(int nHeight, int nActiveMasternodes = -1) const {
        if (nHeight >= 0 && nHeight < nAdamThresholdBootstrapLimit) {
            // Under Model D, enforce 8 > 7 non-MN seats as soon as the active MN quota exists.
            if (nActiveMasternodes >= ADAM_MODELD_MASTERNODE_TRACK_QUOTA) {
                return nAdamThresholdModelD;
            }
            return (nAdamThresholdModelD < 5) ? nAdamThresholdModelD : 5;
        }
        return nAdamThresholdModelD;
    }

    int GetAdamEffectiveThreshold(int nHeight, int64_t nTimeElapsed, int nActiveMasternodes = -1) const {
        int baseThreshold = GetAdamThreshold(nHeight, nActiveMasternodes);
        if (nTimeElapsed < ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS) {
            return baseThreshold;
        }
        int64_t nRelaxSteps = 1 + ((nTimeElapsed - ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS) / ADAM_THRESHOLD_RELAXATION_SLOT_SECS);
        const bool fUseBootstrapFloor = (nHeight >= 0 && nHeight < nAdamThresholdBootstrapLimit) &&
                                        (nActiveMasternodes < 0 || nActiveMasternodes < ADAM_MODELD_MASTERNODE_TRACK_QUOTA);
        int floorThreshold = fUseBootstrapFloor
                                 ? ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP
                                 : ADAM_MODELD_MIN_RELAXED_THRESHOLD;
        int minThreshold = (baseThreshold < floorThreshold) ? baseThreshold : floorThreshold;
        if (nRelaxSteps >= (int64_t)(baseThreshold - minThreshold)) {
            return minThreshold;
        }
        int relaxed = baseThreshold - (int)nRelaxSteps;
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
    bool IsTimeProtocolV2(const int nHeight) const { return NetworkUpgradeActive(nHeight, UPGRADE_TIME_PROTOCOL_V2); }

    int FutureBlockTimeDrift(const int nHeight) const
    {
        // PoS (TimeV2): 14 seconds
        if (IsTimeProtocolV2(nHeight)) return nTimeSlotLength - 1;
        // PoS (TimeV1): 3 minutes - PoW: 2 hours
        return (NetworkUpgradeActive(nHeight, UPGRADE_POS) ? nFutureTimeDriftPoS : nFutureTimeDriftPoW);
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
        if (NetworkUpgradeActive(contextHeight, UPGRADE_STAKE_MIN_DEPTH_V2)) {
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
