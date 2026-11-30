// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "chain.h"
#include "chainparams.h"
#include "consensus/adam_state_machine.h"
#include "consensus/params.h"
#include "hash.h"
#include "key.h"
#include "llmq.h"
#include "main.h"
#include "masternode-payments.h"
#include "masternode.h"
#include "pubkey.h"
#include "test/test_kristatech.h"
#include "uint256.h"

#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <vector>

namespace {

struct ScopedChainParams {
    CBaseChainParams::Network prevNetwork;
    explicit ScopedChainParams(CBaseChainParams::Network target)
        : prevNetwork(Params().NetworkID())
    {
        SelectParams(target);
    }
    ~ScopedChainParams()
    {
        SelectParams(prevNetwork);
    }
};

struct ScopedAdamForkState {
    std::map<uint256, uint256> prevSeeds;
    std::map<uint256, uint256> prevSeedToBlockHash;
    std::map<uint256, std::vector<unsigned char>> prevRecentVRF;
    std::map<uint256, std::map<CPubKey, std::vector<unsigned char>>> prevSolutionsCache;
    std::map<uint256, std::map<CPubKey, int64_t>> prevSolutionFirstSeen;
    std::map<uint256, std::map<COutPoint, std::vector<unsigned char>>> prevQuorumSigs;
    std::map<uint256, std::map<COutPoint, int64_t>> prevQuorumSigFirstSeen;

    ScopedAdamForkState()
    {
        {
            LOCK(cs_adam_seeds);
            prevSeeds = mapAdamSeeds;
            prevSeedToBlockHash = mapSeedToBlockHash;
        }
        {
            LOCK(cs_recent_vrf_proofs);
            prevRecentVRF = mapRecentVRFProofs;
        }
        {
            LOCK(cs_adam_solutions);
            prevSolutionsCache = mapAdamSolutionsCache;
            prevSolutionFirstSeen = mapAdamSolutionFirstSeen;
        }
        {
            LOCK(cs_quorum_sigs);
            prevQuorumSigs = mapQuorumBlockSigs;
            prevQuorumSigFirstSeen = mapQuorumSigFirstSeen;
        }
    }

    ~ScopedAdamForkState()
    {
        {
            LOCK(cs_adam_seeds);
            mapAdamSeeds = std::move(prevSeeds);
            mapSeedToBlockHash = std::move(prevSeedToBlockHash);
        }
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs = std::move(prevRecentVRF);
        }
        {
            LOCK(cs_adam_solutions);
            mapAdamSolutionsCache = std::move(prevSolutionsCache);
            mapAdamSolutionFirstSeen = std::move(prevSolutionFirstSeen);
        }
        {
            LOCK(cs_quorum_sigs);
            mapQuorumBlockSigs = std::move(prevQuorumSigs);
            mapQuorumSigFirstSeen = std::move(prevQuorumSigFirstSeen);
        }
        BumpAdamStateGen();
        llmq::ClearQuorumCache();
    }
};

CPubKey MakeDeterministicTestPubKey(uint64_t seedVal)
{
    CHashWriter hw(SER_GETHASH, 0);
    hw << seedVal;
    uint256 digest = hw.GetHash();
    CKey key;
    key.Set(digest.begin(), digest.end(), true);
    return key.GetPubKey();
}

uint256 MakeDeterministicHash(uint64_t a, uint64_t b = 0)
{
    CHashWriter hw(SER_GETHASH, 0);
    hw << a << b;
    return hw.GetHash();
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(consensus_chaos_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(liveness_state_machine_invariants_test)
{
    using Consensus::AdamStateMachine::AdamLivenessPhase;
    using Consensus::AdamStateMachine::ClassifyAdamLivenessPhase;
    using Consensus::AdamStateMachine::ComputeAdamProposalSlot;

    BOOST_CHECK(ClassifyAdamLivenessPhase(0) == AdamLivenessPhase::PRIMARY);
    BOOST_CHECK(ClassifyAdamLivenessPhase(44) == AdamLivenessPhase::PRIMARY);
    BOOST_CHECK(ClassifyAdamLivenessPhase(45) == AdamLivenessPhase::COORD_FALLBACK);
    BOOST_CHECK(ClassifyAdamLivenessPhase(59) == AdamLivenessPhase::COORD_FALLBACK);
    BOOST_CHECK(ClassifyAdamLivenessPhase(60) == AdamLivenessPhase::COMMITTEE_FALLBACK);
    BOOST_CHECK(ClassifyAdamLivenessPhase(119) == AdamLivenessPhase::COMMITTEE_FALLBACK);
    BOOST_CHECK(ClassifyAdamLivenessPhase(120) == AdamLivenessPhase::THRESHOLD_RELAXATION);
    BOOST_CHECK(ClassifyAdamLivenessPhase(300) == AdamLivenessPhase::THRESHOLD_RELAXATION);

    const int64_t t0 = 1750000000;
    for (int64_t dt = -10; dt <= 600; ++dt) {
        BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + dt), llmq::ComputeQuorumProposalSlot(t0, t0 + dt));
    }
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 44), 0);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 45), 1);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 74), 1);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 75), 2);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 104), 2);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 105), 3);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 134), 3);
    BOOST_CHECK_EQUAL(ComputeAdamProposalSlot(t0, t0 + 135), 4);

    ScopedChainParams mainnetGuard(CBaseChainParams::MAIN);
    const Consensus::Params& mainnet = Params().GetConsensus();
    const std::vector<int> heights = {200, 10000, 50000, 100000};
    const std::vector<int> activeMnCounts = {0, 5, 15, 50};
    const std::vector<int64_t> elapsedSteps = {0, 44, 45, 59, 60, 119, 120, 180, 240, 300, 600};

    for (int h : heights) {
        for (int mns : activeMnCounts) {
            int prevEff = mainnet.GetAdamEffectiveThreshold(h, 0, mns);
            for (int64_t dt : elapsedSteps) {
                const int eff = mainnet.GetAdamEffectiveThreshold(h, dt, mns);
                BOOST_CHECK_LE(eff, prevEff);
                if (h >= mainnet.nAdamThresholdBootstrapLimit || mns >= Consensus::Params::ADAM_MODELD_MASTERNODE_TRACK_QUOTA) {
                    BOOST_CHECK_GE(eff, Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD);
                } else {
                    BOOST_CHECK_GE(eff, Consensus::Params::ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP);
                }
                prevEff = eff;
            }
        }
    }

    // Bootstrap period without 8 active MNs uses base 5 relaxing to floor 3 at >=120s.
    BOOST_CHECK_EQUAL(mainnet.GetAdamEffectiveThreshold(500, 0, 0), 5);
    BOOST_CHECK_EQUAL(mainnet.GetAdamEffectiveThreshold(500, 119, 0), 5);
    BOOST_CHECK_EQUAL(mainnet.GetAdamEffectiveThreshold(500, 120, 0), 4);
    BOOST_CHECK_EQUAL(mainnet.GetAdamEffectiveThreshold(500, 180, 0), 3);
    BOOST_CHECK_EQUAL(mainnet.GetAdamEffectiveThreshold(500, 600, 0), 3);
}

BOOST_AUTO_TEST_CASE(property_dualtrack_and_modeld_conservation_test)
{
    std::mt19937_64 rng(0x4B5249535441ULL);
    uint64_t nextKeyId = 1;

    for (int trial = 0; trial < 200; ++trial) {
        const int nMn = static_cast<int>(rng() % 31);        // 0..30
        const int nCoinLock = static_cast<int>(rng() % 11);  // 0..10
        const int nFundedPow = static_cast<int>(rng() % 21); // 0..20
        const int nZeroCoin = static_cast<int>(rng() % 11);  // 0..10

        std::vector<CPubKey> pool;
        std::set<CPubKey> mnSet;
        std::set<CPubKey> coinLockSet;
        std::set<CPubKey> fundedPowSet;
        std::set<CPubKey> bootstrapSet;
        std::set<CPubKey> zeroCoinSet;

        auto allocKey = [&]() -> CPubKey {
            CPubKey pk = MakeDeterministicTestPubKey(nextKeyId++);
            pool.push_back(pk);
            return pk;
        };

        for (int i = 0; i < nMn; ++i) mnSet.insert(allocKey());
        for (int i = 0; i < nCoinLock; ++i) coinLockSet.insert(allocKey());
        for (int i = 0; i < nFundedPow; ++i) fundedPowSet.insert(allocKey());
        for (int i = 0; i < nZeroCoin; ++i) zeroCoinSet.insert(allocKey());

        std::shuffle(pool.begin(), pool.end(), rng);
        const CPubKey coord = pool.empty() ? CPubKey() : pool[rng() % pool.size()];
        const uint256 seed = MakeDeterministicHash(trial, rng());

        std::vector<CPubKey> selected1, standby1, selected2, standby2;
        ElectDualTrackValidators(
            seed, pool, mnSet, coord, 15, selected1, coinLockSet, &standby1,
            &fundedPowSet, &bootstrapSet, true, 8, 2, 2);
        ElectDualTrackValidators(
            seed, pool, mnSet, coord, 15, selected2, coinLockSet, &standby2,
            &fundedPowSet, &bootstrapSet, true, 8, 2, 2);

        BOOST_CHECK(selected1 == selected2);
        BOOST_CHECK(standby1 == standby2);
        BOOST_CHECK_LE(selected1.size(), 15U);

        std::set<CPubKey> selectedUnique(selected1.begin(), selected1.end());
        std::set<CPubKey> standbyUnique(standby1.begin(), standby1.end());
        BOOST_CHECK_EQUAL(selectedUnique.size(), selected1.size());
        BOOST_CHECK_EQUAL(standbyUnique.size(), standby1.size());

        const size_t expectedNonCoordTotal = pool.empty() ? 0 : (coord.IsValid() ? (pool.size() - 1) : pool.size());
        BOOST_CHECK_EQUAL(selected1.size() + standby1.size(), expectedNonCoordTotal);

        if (coord.IsValid()) {
            BOOST_CHECK_EQUAL(selectedUnique.count(coord), 0U);
            BOOST_CHECK_EQUAL(standbyUnique.count(coord), 0U);
        }

        int zeroCoinSelected = 0;
        for (const CPubKey& pk : selected1) {
            BOOST_CHECK_EQUAL(standbyUnique.count(pk), 0U);
            if (zeroCoinSet.count(pk) > 0) {
                ++zeroCoinSelected;
            }
        }

        const int nonCoordMn = nMn - ((coord.IsValid() && mnSet.count(coord)) ? 1 : 0);
        const int nonCoordCl = nCoinLock - ((coord.IsValid() && coinLockSet.count(coord)) ? 1 : 0);
        const int nonCoordFp = nFundedPow - ((coord.IsValid() && fundedPowSet.count(coord)) ? 1 : 0);
        const int guaranteedFundedBeforeZeroSpill = nonCoordMn + std::min(nonCoordCl, 2) + nonCoordFp;
        if (guaranteedFundedBeforeZeroSpill >= 13) {
            BOOST_CHECK_LE(zeroCoinSelected, 2);
        }
    }

    ScopedChainParams mainnetGuard(CBaseChainParams::MAIN);
    const std::vector<int> rewardHeights = {200, 201, 500, 1000, 50000, 100000, 500000, 1000000, 2000000};
    for (int h : rewardHeights) {
        const CAmount nBlockValActual = CMasternode::GetBlockValue(h);
        BOOST_CHECK_GT(nBlockValActual, 0);

        const CAmount nTreasurySplit = nBlockValActual * 7 / 100;
        const CAmount nNet = nBlockValActual - nTreasurySplit;
        const CAmount nMN = nNet * 10 / 100;
        const CAmount nLLMQ = nNet * 10 / 100;
        const CAmount nPart = nNet * 60 / 100;
        const CAmount nPoWCoord = nNet - (nMN + nLLMQ + nPart);
        const CAmount nPoSCoord = nNet * 3 / 100;
        const CAmount nPoSStaker = nNet - (nMN + nLLMQ + nPart + nPoSCoord);

        BOOST_CHECK_EQUAL(nTreasurySplit + nMN + nLLMQ + nPart + nPoWCoord, nBlockValActual);
        BOOST_CHECK_EQUAL(nTreasurySplit + nMN + nLLMQ + nPart + nPoSCoord + nPoSStaker, nBlockValActual);
        BOOST_CHECK(IsBlockValueValid(h, nBlockValActual, nBlockValActual));
        BOOST_CHECK(!IsBlockValueValid(h, nBlockValActual, nBlockValActual + 1));
    }
}

BOOST_AUTO_TEST_CASE(deterministic_deep_reorg_cache_consistency_test)
{
    ScopedAdamForkState stateGuard;
    ScopedChainParams regtestGuard(CBaseChainParams::REGTEST);
    const Consensus::Params& consensus = Params().GetConsensus();

    const int nBaseHeight = consensus.vUpgrades[Consensus::UPGRADE_ADAM].nActivationHeight - 1;
    BOOST_REQUIRE(!IsAdamActive(nBaseHeight, consensus));

    uint256 anchorHash = MakeDeterministicHash(990001);
    CBlockIndex anchor;
    anchor.phashBlock = &anchorHash;
    anchor.nHeight = nBaseHeight;

    std::vector<uint256> hashA(8), hashB(10);
    std::vector<CBlockIndex> forkA(8), forkB(10);
    std::vector<std::vector<unsigned char>> vrfA(8), vrfB(10);

    uint256 manualSeedA = anchorHash;
    for (size_t i = 0; i < 8; ++i) {
        hashA[i] = MakeDeterministicHash(1000, i);
        forkA[i].phashBlock = &hashA[i];
        forkA[i].nHeight = nBaseHeight + 1 + static_cast<int>(i);
        forkA[i].pprev = (i == 0) ? &anchor : &forkA[i - 1];

        uint256 vrfToken = MakeDeterministicHash(2000, i);
        vrfA[i].assign(vrfToken.begin(), vrfToken.end());
        manualSeedA = ComputeNextAdamSeed(manualSeedA, vrfA[i]);
        LOCK(cs_recent_vrf_proofs);
        mapRecentVRFProofs[hashA[i]] = vrfA[i];
    }

    uint256 manualSeedB = anchorHash;
    for (size_t i = 0; i < 10; ++i) {
        hashB[i] = MakeDeterministicHash(3000, i);
        forkB[i].phashBlock = &hashB[i];
        forkB[i].nHeight = nBaseHeight + 1 + static_cast<int>(i);
        forkB[i].pprev = (i == 0) ? &anchor : &forkB[i - 1];

        uint256 vrfToken = MakeDeterministicHash(4000, i);
        vrfB[i].assign(vrfToken.begin(), vrfToken.end());
        manualSeedB = ComputeNextAdamSeed(manualSeedB, vrfB[i]);
        LOCK(cs_recent_vrf_proofs);
        mapRecentVRFProofs[hashB[i]] = vrfB[i];
    }

    const uint256 seedA1 = GetAdamSeed(&forkA.back());
    BOOST_CHECK(seedA1 == manualSeedA);

    std::vector<CPubKey> committeePool;
    std::set<CPubKey> mnSet, clSet;
    for (uint64_t k = 1; k <= 20; ++k) {
        CPubKey pk = MakeDeterministicTestPubKey(50000 + k);
        committeePool.push_back(pk);
        if (k <= 10) mnSet.insert(pk);
        else if (k <= 13) clSet.insert(pk);
    }
    const CPubKey coordA = committeePool.front();

    std::vector<CPubKey> selA1, standbyA1;
    ElectDualTrackValidators(seedA1, committeePool, mnSet, coordA, 15, selA1, clSet, &standbyA1);

    // Switch to Fork B (depth 10)
    BumpAdamStateGen();
    llmq::ClearQuorumCache();
    const uint256 seedB = GetAdamSeed(&forkB.back());
    BOOST_CHECK(seedB == manualSeedB);
    BOOST_CHECK(seedA1 != seedB);

    std::vector<CPubKey> selB, standbyB;
    ElectDualTrackValidators(seedB, committeePool, mnSet, coordA, 15, selB, clSet, &standbyB);

    // Populate solution caches for Fork A and Fork B tips and verify strict isolation
    const uint256& tipHashA = hashA.back();
    const uint256& tipHashB = hashB.back();
    const CPubKey minerA = MakeDeterministicTestPubKey(60001);
    const CPubKey minerB = MakeDeterministicTestPubKey(60002);
    {
        LOCK(cs_adam_solutions);
        mapAdamSolutionsCache[tipHashA][minerA] = std::vector<unsigned char>{1, 2, 3, 4};
        mapAdamSolutionsCache[tipHashB][minerB] = std::vector<unsigned char>{5, 6, 7, 8};
    }

    const auto cachedA = CollectCachedAdamSolutionsForTip(tipHashA, 32);
    const auto cachedB = CollectCachedAdamSolutionsForTip(tipHashB, 32);
    BOOST_REQUIRE_EQUAL(cachedA.size(), 1U);
    BOOST_REQUIRE_EQUAL(cachedB.size(), 1U);
    BOOST_CHECK(cachedA[0].hashPrevBlock == tipHashA);
    BOOST_CHECK(cachedA[0].minerKey == minerA);
    BOOST_CHECK(cachedB[0].hashPrevBlock == tipHashB);
    BOOST_CHECK(cachedB[0].minerKey == minerB);

    // Reorg back to Fork A: invalidate cached seed entry so path recomputes from VRF cache
    {
        LOCK(cs_adam_seeds);
        for (const uint256& h : hashA) {
            mapAdamSeeds.erase(h);
        }
    }
    BumpAdamStateGen();
    llmq::ClearQuorumCache();

    const uint256 seedA2 = GetAdamSeed(&forkA.back());
    BOOST_CHECK(seedA2 == seedA1);

    std::vector<CPubKey> selA2, standbyA2;
    ElectDualTrackValidators(seedA2, committeePool, mnSet, coordA, 15, selA2, clSet, &standbyA2);
    BOOST_CHECK(selA1 == selA2);
    BOOST_CHECK(standbyA1 == standbyA2);
}

BOOST_AUTO_TEST_CASE(adversarial_slot_rotation_and_equivocation_test)
{
    ScopedAdamForkState stateGuard;

    const CPubKey coord1 = MakeDeterministicTestPubKey(70001);
    const CPubKey coord2 = MakeDeterministicTestPubKey(70002);
    const uint256 prevHash = MakeDeterministicHash(71001);
    const uint256 blockHash1 = MakeDeterministicHash(71002);
    const uint256 blockHash2 = MakeDeterministicHash(71003);
    const int64_t t0 = 1750001000;

    // 1. Initial signature allowed; identical re-sign allowed
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coord1, blockHash1, 0, t0));
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coord1, blockHash1, 0, t0 + 5));

    // 2. Same-slot equivocation refused (same or different coordinator)
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coord1, blockHash2, 0, t0 + 10));
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coord2, blockHash2, 0, t0 + 10));

    // 3. Sub-settle slot jump (< QUORUM_MIN_SLOT_SETTLE_SECS = 15s) refused
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coord2, blockHash2, 1, t0 + 14));

    // 4. Valid view-change after >= 15s and strictly higher slot succeeds
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coord2, blockHash2, 1, t0 + 15));

    // 5. Previously displaced blockHash1 must remain permanently rejected
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coord1, blockHash1, 2, t0 + 60));

    // 6. Unmined quorum-share lock blocks before 90s and expires cleanly at >= 90s
    const uint256 prevHashLocked = MakeDeterministicHash(72001);
    const uint256 lockedBlock1 = MakeDeterministicHash(72002);
    const uint256 nextBlock2 = MakeDeterministicHash(72003);
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHashLocked, coord1, lockedBlock1, 0, t0));
    {
        LOCK(cs_quorum_sigs);
        auto& shareMap = mapQuorumBlockSigs[lockedBlock1];
        for (uint32_t s = 0; s < 5; ++s) {
            shareMap[COutPoint(MakeDeterministicHash(73000, s), 0)] = std::vector<unsigned char>{1};
        }
    }
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHashLocked, coord2, nextBlock2, 1, t0 + 30));
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHashLocked, coord2, nextBlock2, 2, t0 + Consensus::AdamStateMachine::QUORUM_UNMINED_LOCK_EXPIRY_SECS));

    // 7. PoBLS slot rotation and 5-second grace overlap
    std::vector<CPubKey> validators;
    validators.reserve(15);
    for (uint64_t i = 0; i < 15; ++i) {
        validators.push_back(MakeDeterministicTestPubKey(80000 + i));
    }
    const uint256 seed = MakeDeterministicHash(81000);
    const std::map<CPubKey, std::vector<unsigned char>> emptySols;

    CPubKey activeFb, prevFb;
    int rotIdx = -1;

    BOOST_CHECK(!GetAdamFallbackCoordinatorForSlot(seed, 500, 44, validators, emptySols, activeFb, prevFb, rotIdx));

    BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(seed, 500, 45, validators, emptySols, activeFb, prevFb, rotIdx));
    BOOST_CHECK_EQUAL(rotIdx, 0);
    BOOST_CHECK(activeFb.IsValid());
    BOOST_CHECK(prevFb == activeFb);
    const CPubKey rot0Coord = activeFb;

    BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(seed, 500, 75, validators, emptySols, activeFb, prevFb, rotIdx));
    BOOST_CHECK_EQUAL(rotIdx, 1);
    BOOST_CHECK(activeFb != rot0Coord);
    BOOST_CHECK(prevFb == rot0Coord); // < 5s into slot 1 keeps previous slot grace fallback
    const CPubKey rot1Coord = activeFb;

    BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(seed, 500, 81, validators, emptySols, activeFb, prevFb, rotIdx));
    BOOST_CHECK_EQUAL(rotIdx, 1);
    BOOST_CHECK(activeFb == rot1Coord);
    BOOST_CHECK(prevFb == rot1Coord); // >= 5s grace window closed

    BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(seed, 500, 105, validators, emptySols, activeFb, prevFb, rotIdx));
    BOOST_CHECK_EQUAL(rotIdx, 2);
    BOOST_CHECK(activeFb != rot1Coord);
    BOOST_CHECK(prevFb == rot1Coord);
}

BOOST_AUTO_TEST_SUITE_END()
