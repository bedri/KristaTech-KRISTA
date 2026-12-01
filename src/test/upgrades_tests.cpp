// Copyright (c) 2017 The Zcash Core developers
// Copyright (c) 2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "chainparams.h"
#include "consensus/upgrades.h"
#include "evo/rewardledger.h"
#include "masternode-payments.h"
#include "optional.h"
#include "test/test_kristatech.h"

#include <boost/test/unit_test.hpp>

struct UpgradesTest : public TestingSetup
{
    int DefaultActivation[Consensus::MAX_NETWORK_UPGRADES];
    UpgradesTest()
    {
        SelectParams(CBaseChainParams::REGTEST);
        // Save activation heights in DefaultActivation and set all upgrades to inactive.
        for (uint32_t idx = Consensus::BASE_NETWORK + 1; idx < Consensus::MAX_NETWORK_UPGRADES; idx++) {
            DefaultActivation[idx] = Params().GetConsensus().vUpgrades[idx].nActivationHeight;
            UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex(idx), Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        }
    }
    ~UpgradesTest()
    {
        // Revert to default
        for (uint32_t idx = Consensus::BASE_NETWORK + 1; idx < Consensus::MAX_NETWORK_UPGRADES; idx++) {
            UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex(idx), DefaultActivation[idx]);
        }
        SelectParams(CBaseChainParams::MAIN);
    }
};

BOOST_FIXTURE_TEST_SUITE(network_upgrades_tests, UpgradesTest)

BOOST_AUTO_TEST_CASE(networkUpgradeStateTest)
{
    const Consensus::Params& params = Params().GetConsensus();

    // Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(0, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_DISABLED);
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(1000000, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_DISABLED);

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, Consensus::NetworkUpgrade::ALWAYS_ACTIVE);

    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(0, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_ACTIVE);
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(1000000, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_ACTIVE);

    int nActivationHeight = 100;
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, nActivationHeight);

    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(0, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_PENDING);
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(nActivationHeight - 1, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_PENDING);
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(nActivationHeight, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_ACTIVE);
    BOOST_CHECK_EQUAL(
            NetworkUpgradeState(1000000, params, Consensus::UPGRADE_TESTDUMMY),
            UPGRADE_ACTIVE);
}

BOOST_AUTO_TEST_CASE(IsActivationHeightTest)
{
    const Consensus::Params& params = Params().GetConsensus();

    // Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT
    BOOST_CHECK(!IsActivationHeight(-1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(0, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1000000, params, Consensus::UPGRADE_TESTDUMMY));

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, Consensus::NetworkUpgrade::ALWAYS_ACTIVE);

    BOOST_CHECK(!IsActivationHeight(-1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(IsActivationHeight(0, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1000000, params, Consensus::UPGRADE_TESTDUMMY));

    int nActivationHeight = 100;
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, nActivationHeight);

    BOOST_CHECK(!IsActivationHeight(-1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(0, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(nActivationHeight - 1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(IsActivationHeight(nActivationHeight, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(nActivationHeight + 1, params, Consensus::UPGRADE_TESTDUMMY));
    BOOST_CHECK(!IsActivationHeight(1000000, params, Consensus::UPGRADE_TESTDUMMY));
}

BOOST_AUTO_TEST_CASE(IsActivationHeightForAnyUpgradeTest)
{
    const Consensus::Params& params = Params().GetConsensus();

    // Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(-1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(0, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1000000, params));

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, Consensus::NetworkUpgrade::ALWAYS_ACTIVE);

    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(-1, params));
    BOOST_CHECK(IsActivationHeightForAnyUpgrade(0, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1000000, params));

    int nActivationHeight = 100;
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, nActivationHeight);

    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(-1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(0, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(nActivationHeight - 1, params));
    BOOST_CHECK(IsActivationHeightForAnyUpgrade(nActivationHeight, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(nActivationHeight + 1, params));
    BOOST_CHECK(!IsActivationHeightForAnyUpgrade(1000000, params));
}

BOOST_AUTO_TEST_CASE(NextActivationHeightTest)
{
    const Consensus::Params& params = Params().GetConsensus();

    // Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT
    BOOST_CHECK(NextActivationHeight(-1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(0, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(1000000, params) == nullopt);

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, Consensus::NetworkUpgrade::ALWAYS_ACTIVE);

    BOOST_CHECK(NextActivationHeight(-1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(0, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(1000000, params) == nullopt);

    int nActivationHeight = 100;
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_TESTDUMMY, nActivationHeight);

    BOOST_CHECK(NextActivationHeight(-1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(0, params) == nActivationHeight);
    BOOST_CHECK(NextActivationHeight(1, params) == nActivationHeight);
    BOOST_CHECK(NextActivationHeight(nActivationHeight - 1, params) == nActivationHeight);
    BOOST_CHECK(NextActivationHeight(nActivationHeight, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(nActivationHeight + 1, params) == nullopt);
    BOOST_CHECK(NextActivationHeight(1000000, params) == nullopt);
}

BOOST_AUTO_TEST_CASE(ProtocolHardeningDefaultsTest)
{
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nPoseReviveCooldownBlocks, 120);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::TESTNET).GetConsensus().nPoseReviveCooldownBlocks, 12);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nProUpRegCooldownBlocks, 100);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::TESTNET).GetConsensus().nProUpRegCooldownBlocks, 100);

    SelectParams(CBaseChainParams::REGTEST);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nPoseReviveCooldownBlocks, 12);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nProUpRegCooldownBlocks, 100);
}

BOOST_AUTO_TEST_CASE(ConsolidatedThreeUpgradeLayoutTest)
{
    BOOST_CHECK_EQUAL(static_cast<uint32_t>(Consensus::MAX_NETWORK_UPGRADES), 3U);
    BOOST_CHECK_EQUAL(std::string(NetworkUpgradeInfo[Consensus::BASE_NETWORK].strName), "Base");
    BOOST_CHECK_EQUAL(std::string(NetworkUpgradeInfo[Consensus::UPGRADE_MODELD].strName), "ModelD");
    BOOST_CHECK_EQUAL(std::string(NetworkUpgradeInfo[Consensus::UPGRADE_TESTDUMMY].strName), "Test_dummy");
    BOOST_CHECK_EQUAL(DefaultActivation[Consensus::UPGRADE_MODELD], 200);

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, DefaultActivation[Consensus::UPGRADE_MODELD]);
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(net);
        const Consensus::Params& consensus = Params().GetConsensus();
        BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::BASE_NETWORK].nActivationHeight,
                          (int)Consensus::NetworkUpgrade::ALWAYS_ACTIVE);
        BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight, 200);
        BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight,
                          (int)Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
        BOOST_CHECK(consensus.NetworkUpgradeActive(0, Consensus::BASE_NETWORK));
        BOOST_CHECK(!consensus.NetworkUpgradeActive(199, Consensus::UPGRADE_MODELD));
        BOOST_CHECK(consensus.NetworkUpgradeActive(200, Consensus::UPGRADE_MODELD));

        // Permanent Block-1 rules: UTXO Hygiene, Adaptive Registration PoW window, and Reward Ledger
        BOOST_CHECK(!IsUtxoHygieneActive(0));
        BOOST_CHECK(IsUtxoHygieneActive(1));
        BOOST_CHECK(!rewardledger::IsRewardLedgerActive(0));
        BOOST_CHECK(rewardledger::IsRewardLedgerActive(1));
        BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(0), 10);
        BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(1), 20);
    }
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);

    SelectParams(CBaseChainParams::MAIN);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nTreasuryPayoutInterval, 240);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushNumerator, 21);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushDenominator, 85);
    BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(1), 420000000LL);
    BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(2), 420000000LL);

    SelectParams(CBaseChainParams::TESTNET);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nTreasuryPayoutInterval, 20);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushNumerator, 1);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushDenominator, 10);
    BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(2), 170000000LL);

    SelectParams(CBaseChainParams::REGTEST);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nTreasuryPayoutInterval, 10);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushNumerator, 1);
    BOOST_CHECK_EQUAL(Params().GetConsensus().nRewardFlushDenominator, 10);
    BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(1), 170000000LL);
}

BOOST_AUTO_TEST_CASE(OutOfOrderEpochProgressionTest)
{
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, DefaultActivation[Consensus::UPGRADE_MODELD]);
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        const Consensus::Params& params = Params(net).GetConsensus();
        BOOST_CHECK_EQUAL(CurrentEpoch(0, params), (int)Consensus::BASE_NETWORK);
        BOOST_CHECK_EQUAL(CurrentEpoch(1, params), (int)Consensus::BASE_NETWORK);
        BOOST_CHECK_EQUAL(CurrentEpoch(199, params), (int)Consensus::BASE_NETWORK);
        BOOST_CHECK(NextEpoch(0, params) == Optional<int>(Consensus::UPGRADE_MODELD));
        BOOST_CHECK(NextEpoch(1, params) == Optional<int>(Consensus::UPGRADE_MODELD));
        BOOST_CHECK(NextEpoch(199, params) == Optional<int>(Consensus::UPGRADE_MODELD));
        BOOST_CHECK(NextActivationHeight(0, params) == Optional<int>(200));
        BOOST_CHECK(NextActivationHeight(1, params) == Optional<int>(200));
        BOOST_CHECK(NextActivationHeight(199, params) == Optional<int>(200));
        BOOST_CHECK_EQUAL(CurrentEpoch(200, params), (int)Consensus::UPGRADE_MODELD);
        BOOST_CHECK(NextEpoch(200, params) == nullopt);
        BOOST_CHECK(NextActivationHeight(200, params) == nullopt);
    }
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);

    const Consensus::Params& mainParams = Params(CBaseChainParams::MAIN).GetConsensus();
    BOOST_CHECK_EQUAL(mainParams.nAdamBootstrapLimit, 2500);
    BOOST_CHECK_EQUAL(mainParams.nTreasuryGovernanceStartHeight, 200);
}

BOOST_AUTO_TEST_CASE(RegtestExplicitUpgradeDefaultsTest)
{
    BOOST_CHECK_EQUAL(DefaultActivation[Consensus::UPGRADE_MODELD], 200);
    BOOST_CHECK_EQUAL(DefaultActivation[Consensus::UPGRADE_TESTDUMMY],
                      (int)Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);

    const Consensus::Params& regParams = Params(CBaseChainParams::REGTEST).GetConsensus();
    BOOST_CHECK_EQUAL(regParams.nStakeMinDepth, 2);
    BOOST_CHECK_EQUAL(regParams.nStakeMinDepthV2, 2);
}

BOOST_AUTO_TEST_CASE(StakeMinDepthV2ConsensusTest)
{
    const Consensus::Params& mainParams = Params(CBaseChainParams::MAIN).GetConsensus();
    BOOST_CHECK(!mainParams.HasStakeMinAgeOrDepth(199, 5000, 99, 5000 - 3599));
    BOOST_CHECK(mainParams.HasStakeMinAgeOrDepth(199, 5000, 99, 5000 - 3600));
    BOOST_CHECK(!mainParams.HasStakeMinAgeOrDepth(200, 100000, 1, 0));
    BOOST_CHECK(!mainParams.HasStakeMinAgeOrDepth(600, 100000, 1, 0));
    BOOST_CHECK(mainParams.HasStakeMinAgeOrDepth(601, 100000, 1, 100000));

    const Consensus::Params& testParams = Params(CBaseChainParams::TESTNET).GetConsensus();
    BOOST_CHECK(testParams.HasStakeMinAgeOrDepth(199, 100, 198, 100));
    BOOST_CHECK(!testParams.HasStakeMinAgeOrDepth(200, 100000, 200 - 29, 0));
    BOOST_CHECK(testParams.HasStakeMinAgeOrDepth(200, 100000, 200 - 30, 100000));

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, DefaultActivation[Consensus::UPGRADE_MODELD]);
    const Consensus::Params& regParams = Params(CBaseChainParams::REGTEST).GetConsensus();
    BOOST_CHECK(regParams.HasStakeMinAgeOrDepth(199, 100, 198, 100));
    BOOST_CHECK(!regParams.HasStakeMinAgeOrDepth(200, 100, 199, 100));
    BOOST_CHECK(regParams.HasStakeMinAgeOrDepth(200, 100, 198, 100));
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_MODELD, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
}

BOOST_AUTO_TEST_SUITE_END()
