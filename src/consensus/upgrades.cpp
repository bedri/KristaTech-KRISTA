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
                /*.strInfo =*/ "KristaTech network",
        },
        {
                /*.strName =*/ "Hardening_v1",
                /*.strInfo =*/ "Rev 44 consensus, LLMQ, and validator pool hardening",
        },
        {
                /*.strName =*/ "Hardening_v2",
                /*.strInfo =*/ "Rev 45 Zero-Coin PoW Sybil defense and hierarchical validator priority",
        },
        {
                /*.strName =*/ "PoS",
                /*.strInfo =*/ "Proof of Stake Consensus activation",
        },
        {
                /*.strName =*/ "BIP65",
                /*.strInfo =*/ "CLTV (BIP65) activation - start block v5",
        },

        {
                /*.strName =*/ "time_protocol_v2",
                /*.strInfo =*/ "new message sigs - start block v7 - time protocol - zc spend v4",
        },
        {
                /*.strName =*/ "p2pkh_block_signatures",
                /*.strInfo =*/ "activation of p2pkh block signatures",
        },
        {
                /*.strName =*/ "Stake_min_depth_v2",
                /*.strInfo =*/ "Increases the stake min depth",
        },
        {
                /*.strName =*/ "ADAM",
                /*.strInfo =*/ "ADAM cooperative hybrid consensus activation",
        },
        {
                /*.strName =*/ "adam_v2",
                /*.strInfo =*/ "ADAM v2 (difficulty shift) consensus activation",
        },
        {
                /*.strName =*/ "POMBL",
                /*.strInfo =*/ "Multi-Proof-Algorithm (PoMBL) consensus activation",
        },
        {
                /*.strName =*/ "ModelD",
                /*.strInfo =*/ "Model D reward distribution model activation",
        },
        {
                /*.strName =*/ "DIP3",
                /*.strInfo =*/ "KTIP-0014 Deterministic On-Chain Masternodes, Hot/Cold operator BLS separation & payout routing",
        },
        {
                /*.strName =*/ "Fairness",
                /*.strInfo =*/ "Equal-work validator payouts, uniform 17-algo puzzles, signer-only LLMQ rewards, PoS coordinator/fee symmetry, live PoL renewal & anti-eviction Zero-Coin pool",
        },
        {
                /*.strName =*/ "Hardening_v3",
                /*.strInfo =*/ "Faz 2 security hardening: pre-seed LLMQ snapshot, KTDIP3 v2 BLS PoP, 10-domain BLS DST, strict DER, deterministic fallback coordinator, BIP341 Taproot sighash, StakeModifier V2",
        },
        {
                /*.strName =*/ "Hardening_v4",
                /*.strInfo =*/ "V4 security hardening: VRF key maturity & ProUpReg cooldown, BLS-pinned miner registrations, Model D threshold 8, LLMQ 2/3 BFT, PoW coinstake ban, BIP341 TapBranch memcmp, PoSe fairness",
        },
        {
                /*.strName =*/ "SegWit",
                /*.strInfo =*/ "BIP141/143/144 Segregated Witness and native witness BIP340/341/342 Taproot",
        },
        {
                /*.strName =*/ "LLMQ_Receipt",
                /*.strInfo =*/ "Hash-committed 99-byte lag-1 KTLQ quorum receipt for signer-only LLMQ payouts",
        },
        {
                /*.strName =*/ "UTXO_Hygiene",
                /*.strInfo =*/ "OP_RETURN zero-UTXO protocol burn, intra-block recipient coalescing, and height-pure 2h epoch base treasury payout",
        },
        {
                /*.strName =*/ "Adaptive_PoW",
                /*.strInfo =*/ "Dynamic pool-scaled adaptive registration PoW difficulty for Zero-Coin and Funded PoW-Lock tracks with 20-block Zero-Coin challenge window",
        },
        {
                /*.strName =*/ "Reward_Ledger",
                /*.strInfo =*/ "KTIP-0015 deterministic accrued reward ledger with emission-scaled threshold (4.20 KRISTA at Period 0) and 24h inactivity auto-flush",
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
