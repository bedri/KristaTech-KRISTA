// Copyright (c) 2018 The Zcash developers
// Copyright (c) 2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "consensus/upgrades.h"

/**
 * General information about each network upgrade.
 * Ordered by Consensus::UpgradeIndex.
 *
 * If the upgrade name has many words, use the '_' character to divide them.
 * We are using it in the -nuparams startup arg and input it with spaces is just ugly.
 */
const struct NUInfo NetworkUpgradeInfo[Consensus::MAX_NETWORK_UPGRADES] = {
        {
                /*.strName =*/ "Base",
                /*.strInfo =*/ "KristaTech base network (SegWit/Taproot, UTXO Hygiene, Adaptive Registration PoW, and Reward Ledger active from Block 1)",
        },
        {
                /*.strName =*/ "ModelD",
                /*.strInfo =*/ "Unified Hybrid Transition Epoch (v12 PoS/PoL, BIP65 CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, 10-seat ADAM/PoMBL, and KTIP-0016 Model D; lag-1 KTLQ receipts active from activation + 1)",
        },
        {
                /*.strName =*/ "Test_dummy",
                /*.strInfo =*/ "Test dummy info",
        },
};

UpgradeState NetworkUpgradeState(
        int nHeight,
        const Consensus::Params& params,
        Consensus::UpgradeIndex idx)
{
    assert(nHeight >= 0);
    assert(idx >= Consensus::BASE_NETWORK && idx < Consensus::MAX_NETWORK_UPGRADES);
    auto nActivationHeight = params.vUpgrades[idx].nActivationHeight;

    if (nActivationHeight == Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT) {
        return UPGRADE_DISABLED;
    } else if (nHeight >= nActivationHeight) {
        // From ZIP200:
        //
        // ACTIVATION_HEIGHT
        //     The block height at which the network upgrade rules will come into effect.
        //
        //     For removal of ambiguity, the block at height ACTIVATION_HEIGHT - 1 is
        //     subject to the pre-upgrade consensus rules.
        return UPGRADE_ACTIVE;
    } else {
        return UPGRADE_PENDING;
    }
}

bool NetworkUpgradeActive(
        int nHeight,
        const Consensus::Params& params,
        Consensus::UpgradeIndex idx)
{
    return NetworkUpgradeState(nHeight, params, idx) == UPGRADE_ACTIVE;
}

int CurrentEpoch(int nHeight, const Consensus::Params& params) {
    int bestIdx = Consensus::BASE_NETWORK;
    int bestHeight = Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
    for (int idxInt = Consensus::BASE_NETWORK + 1; idxInt < (int)Consensus::MAX_NETWORK_UPGRADES; idxInt++) {
        Consensus::UpgradeIndex idx = Consensus::UpgradeIndex(idxInt);
        if (NetworkUpgradeActive(nHeight, params, idx)) {
            int h = params.vUpgrades[idx].nActivationHeight;
            if (bestIdx == Consensus::BASE_NETWORK || h >= bestHeight) {
                bestHeight = h;
                bestIdx = idxInt;
            }
        }
    }
    return bestIdx;
}

bool IsActivationHeight(
        int nHeight,
        const Consensus::Params& params,
        Consensus::UpgradeIndex idx)
{
    assert(idx >= Consensus::BASE_NETWORK && idx < Consensus::MAX_NETWORK_UPGRADES);

    // Don't count BASE_NETWORK as an activation height
    if (idx == Consensus::BASE_NETWORK) {
        return false;
    }

    return nHeight >= 0 && nHeight == params.vUpgrades[idx].nActivationHeight;
}

bool IsActivationHeightForAnyUpgrade(
        int nHeight,
        const Consensus::Params& params)
{
    if (nHeight < 0) {
        return false;
    }

    for (int idx = Consensus::BASE_NETWORK + 1; idx < (int) Consensus::MAX_NETWORK_UPGRADES; idx++) {
        if (nHeight == params.vUpgrades[idx].nActivationHeight)
            return true;
    }

    return false;
}

Optional<int> NextEpoch(int nHeight, const Consensus::Params& params) {
    if (nHeight < 0) {
        return nullopt;
    }

    Optional<int> bestIdx = nullopt;
    int bestHeight = 0;
    // BASE_NETWORK is never pending
    for (int idxInt = Consensus::BASE_NETWORK + 1; idxInt < (int)Consensus::MAX_NETWORK_UPGRADES; idxInt++) {
        Consensus::UpgradeIndex idx = Consensus::UpgradeIndex(idxInt);
        if (NetworkUpgradeState(nHeight, params, idx) == UPGRADE_PENDING) {
            int h = params.vUpgrades[idx].nActivationHeight;
            if (!bestIdx || h < bestHeight) {
                bestHeight = h;
                bestIdx = idxInt;
            }
        }
    }

    return bestIdx;
}

Optional<int> NextActivationHeight(
        int nHeight,
        const Consensus::Params& params)
{
    auto idx = NextEpoch(nHeight, params);
    if (idx) {
        return params.vUpgrades[idx.get()].nActivationHeight;
    }
    return nullopt;
}
