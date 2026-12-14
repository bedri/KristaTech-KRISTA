// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "base58.h"
#include "blocksignature.h"
#include "chainparams.h"
#include "consensus/merkle.h"
#include "consensus/upgrades.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "key.h"
#include "key_io.h"
#include "keystore.h"
#include "llmq.h"
#include "main.h"
#include "masternode-payments.h"
#include "masternode.h"
#include "primitives/block.h"
#include "rpc/server.h"
#include "script/script.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "uint256.h"
#include "util.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

struct ScopedRewardChainParams {
    CBaseChainParams::Network prevNetwork;
    explicit ScopedRewardChainParams(CBaseChainParams::Network target)
        : prevNetwork(Params().NetworkID())
    {
        SelectParams(target);
        ClearDatadirCache();
    }
    ~ScopedRewardChainParams()
    {
        SelectParams(prevNetwork);
        ClearDatadirCache();
    }
};

uint256 MakeSyntheticHash(int nTag, int nHeight)
{
    CHashWriter hw(SER_GETHASH, 0);
    hw << std::string("ktip0015-reward-ledger-test") << nTag << nHeight;
    return hw.GetHash();
}

CScript MakeKeyScript(int nSeed, CKey* pKeyOut = nullptr)
{
    CKey k = GetAdamDeterministicKey(nSeed);
    if (pKeyOut) {
        *pKeyOut = k;
    }
    return GetScriptForDestination(k.GetPubKey().GetID());
}

void CommitLedgerStep(
    rewardledger::CRewardLedgerManager& mgr,
    const uint256& blockHash,
    const uint256& prevHash,
    int nHeight,
    const std::vector<std::pair<CScript, CAmount>>& vCredits,
    const rewardledger::CRewardFlushSelection& flushes)
{
    rewardledger::CRewardLedgerDiff diff;
    std::string strErr;
    BOOST_REQUIRE_MESSAGE(
        mgr.PrepareBlock(blockHash, prevHash, nHeight, vCredits, flushes, diff, &strErr),
        strErr);
    BOOST_REQUIRE(mgr.CommitBlock(diff, false, false));
}

UniValue InvokeLedgerRPC(const std::string& strMethod, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = strMethod;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[strMethod] != nullptr);
    return (*tableRPC[strMethod]->actor)(req);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(rewardledger_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(threshold_formula_and_decay_test)
{
    {
        ScopedRewardChainParams mainScope(CBaseChainParams::MAIN);
        const Consensus::Params& consensus = Params().GetConsensus();
        BOOST_CHECK(!rewardledger::IsRewardLedgerActive(0));
        BOOST_CHECK(rewardledger::IsRewardLedgerActive(1));
        BOOST_CHECK_EQUAL(consensus.nRewardFlushNumerator, 21);
        BOOST_CHECK_EQUAL(consensus.nRewardFlushDenominator, 85);
        BOOST_CHECK_EQUAL(consensus.nRewardFlushFloor, COIN / 100);
        BOOST_CHECK_EQUAL(consensus.nRewardInactivityFlushBlocks, 2880);
        BOOST_CHECK_EQUAL(consensus.nRewardMinInactivityFlush, 10000);
        BOOST_CHECK_EQUAL(consensus.nRewardDustPruneBlocks, 259200);
        BOOST_CHECK_EQUAL(consensus.nRewardMaxFlushesPerBlock, 16);

        // Period 0 (17.00 KRISTA): exact 4.20000000 KRISTA across heights 0..259201
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(0), 420000000LL);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(1), 420000000LL);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(2), 420000000LL);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(259201), 420000000LL);

        // Period 1 (16.6345 KRISTA): 1,663,450,000 * 21 / 85 = 410,970,000 sat = 4.10970000 KRISTA
        const CAmount nValPeriod1 = CMasternode::GetBlockValue(259202);
        const CAmount nExpectedPeriod1 = static_cast<CAmount>((static_cast<unsigned __int128>(nValPeriod1) * 21U) / 85U);
        BOOST_CHECK_EQUAL(nExpectedPeriod1, 410970000LL);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(259202), nExpectedPeriod1);

        // Deep-tail clamp (GetBlockValue > 0, scaled < COIN / 100) and post-exhaustion floor (GetBlockValue == 0)
        const int nTailClampHeight = 2 + 280 * 259200;
        const CAmount nTailClampVal = CMasternode::GetBlockValue(nTailClampHeight);
        BOOST_CHECK_GT(nTailClampVal, 0);
        BOOST_CHECK_LT((nTailClampVal * 21) / 85, COIN / 100);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(nTailClampHeight), COIN / 100);

        const int nTailZeroHeight = 2 + 1050 * 259200;
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(nTailZeroHeight), 0);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(nTailZeroHeight), COIN / 100);
    }

    {
        ScopedRewardChainParams testScope(CBaseChainParams::TESTNET);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(1), 170000000LL);
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(2), 170000000LL);
    }

    {
        ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
        BOOST_CHECK(!rewardledger::IsRewardLedgerActive(0));
        BOOST_CHECK(rewardledger::IsRewardLedgerActive(1));
        BOOST_CHECK_EQUAL(rewardledger::GetRewardFlushThreshold(1), 170000000LL);
    }
}

BOOST_AUTO_TEST_CASE(fifo_no_starvation_and_cap_test)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    rewardledger::CRewardLedgerManager mgr(1 << 20, true, true);
    const CAmount nThresh = rewardledger::GetRewardFlushThreshold(850);
    BOOST_REQUIRE_EQUAL(nThresh, 170000000LL); // 1.70 KRISTA

    // Initialize ledger at Block-1 activation before advancing to height 850
    const uint256 h1 = MakeSyntheticHash(1, 1);
    CommitLedgerStep(mgr, h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());
    const uint256 h850 = MakeSyntheticHash(1, 850);
    CommitLedgerStep(mgr, h850, h1, 850, {}, rewardledger::CRewardFlushSelection());
    uint256 prevHash = h850;

    // Account 0 starts accruing at height 851 with 1.00 KRISTA (below 1.70 threshold)
    CKey kStarve;
    const CScript scrStarve = MakeKeyScript(100, &kStarve);
    const uint256 h851 = MakeSyntheticHash(1, 851);
    CommitLedgerStep(mgr, h851, prevHash, 851, {{scrStarve, 1 * COIN}}, rewardledger::CRewardFlushSelection());
    prevHash = h851;

    // Insert 5 Tier-1 spendable accounts at height 860 (0.50 KRISTA >= 10,000 sat min inactivity flush)
    std::vector<CScript> vTier1Scripts;
    std::vector<std::pair<CScript, CAmount>> vTier1Credits;
    for (int i = 0; i < 5; ++i) {
        CScript scr = MakeKeyScript(200 + i);
        vTier1Scripts.push_back(scr);
        vTier1Credits.emplace_back(scr, COIN / 2);
    }
    const uint256 h860 = MakeSyntheticHash(1, 860);
    CommitLedgerStep(mgr, h860, prevHash, 860, vTier1Credits, rewardledger::CRewardFlushSelection());
    prevHash = h860;

    // Insert 40 Tier-0 threshold-ready accounts across heights 861..880 (2 per height -> varied nFirstCreditHeight & script tiebreaks)
    std::vector<CScript> vTier0Scripts;
    for (int idx = 0; idx < 40; ++idx) {
        const int h = 861 + (idx / 2);
        CScript scr = MakeKeyScript(300 + idx);
        vTier0Scripts.push_back(scr);
        std::vector<std::pair<CScript, CAmount>> vCreds;
        if (idx % 2 == 1) {
            vCreds.emplace_back(vTier0Scripts[idx - 1], nThresh + 1000 * (idx - 1));
            vCreds.emplace_back(scr, nThresh + 1000 * idx);
            const uint256 hCur = MakeSyntheticHash(1, h);
            CommitLedgerStep(mgr, hCur, prevHash, h, vCreds, rewardledger::CRewardFlushSelection());
            prevHash = hCur;
        }
    }

    // Continuously credit scrStarve at height 894 so it reaches >= threshold (nLastCreditHeight updates to 894,
    // but nFirstCreditHeight MUST remain 851 so continuous earners are never starved!).
    const uint256 h894 = MakeSyntheticHash(1, 894);
    CommitLedgerStep(mgr, h894, prevHash, 894, {{scrStarve, COIN}}, rewardledger::CRewardFlushSelection());
    prevHash = h894;

    rewardledger::CAccruedRewardEntry starveEntry;
    BOOST_REQUIRE(mgr.GetEntry(scrStarve, starveEntry));
    BOOST_CHECK_EQUAL(starveEntry.nBalance, 2 * COIN);
    BOOST_CHECK_EQUAL(starveEntry.nFirstCreditHeight, 851);
    BOOST_CHECK_EQUAL(starveEntry.nLastCreditHeight, 894);

    // Next height 895: both scrStarve and 40 Tier-0 accounts are ready, AND 5 Tier-1 accounts are past 20-block inactivity (895 - 860 = 35 >= 20).
    // Selection MUST cap at 16, place scrStarve FIRST (nFirstCreditHeight = 851), pick remaining 15 from Tier 0 in strict
    // (nFirstCreditHeight ASC, scriptPubKey ASC) order, and strictly defer Tier 1 until Tier 0 < 16!
    rewardledger::CRewardFlushSelection sel895;
    mgr.SelectFlushesForHeight(895, sel895);
    BOOST_REQUIRE_EQUAL(sel895.vFlushes.size(), 16U);
    BOOST_CHECK(sel895.vFlushes[0].first == scrStarve);
    BOOST_CHECK_EQUAL(sel895.vFlushes[0].second, 2 * COIN);
    for (size_t i = 0; i < sel895.vFlushes.size(); ++i) {
        BOOST_CHECK_GE(sel895.vFlushes[i].second, nThresh);
        BOOST_CHECK(std::find(vTier1Scripts.begin(), vTier1Scripts.end(), sel895.vFlushes[i].first) == vTier1Scripts.end());
    }
    for (size_t i = 1; i < sel895.vFlushes.size(); ++i) {
        rewardledger::CAccruedRewardEntry ePrev, eCur;
        BOOST_REQUIRE(mgr.GetEntry(sel895.vFlushes[i - 1].first, ePrev));
        BOOST_REQUIRE(mgr.GetEntry(sel895.vFlushes[i].first, eCur));
        BOOST_CHECK(ePrev.nFirstCreditHeight < eCur.nFirstCreditHeight ||
                    (ePrev.nFirstCreditHeight == eCur.nFirstCreditHeight && sel895.vFlushes[i - 1].first < sel895.vFlushes[i].first));
    }

    // Drain two batches of 16 -> remaining Tier-0 = 9 (< 16). Block 897 must flush all 9 Tier-0 first, plus all 5 Tier-1 = 14 outputs!
    const uint256 h895 = MakeSyntheticHash(1, 895);
    CommitLedgerStep(mgr, h895, prevHash, 895, {}, sel895);
    prevHash = h895;

    rewardledger::CRewardFlushSelection sel896;
    mgr.SelectFlushesForHeight(896, sel896);
    BOOST_REQUIRE_EQUAL(sel896.vFlushes.size(), 16U);
    const uint256 h896 = MakeSyntheticHash(1, 896);
    CommitLedgerStep(mgr, h896, prevHash, 896, {}, sel896);
    prevHash = h896;

    rewardledger::CRewardFlushSelection sel897;
    mgr.SelectFlushesForHeight(897, sel897);
    BOOST_REQUIRE_EQUAL(sel897.vFlushes.size(), 14U); // 9 remaining Tier-0 + 5 Tier-1
    for (size_t i = 0; i < 9; ++i) {
        BOOST_CHECK_GE(sel897.vFlushes[i].second, nThresh);
    }
    for (size_t i = 9; i < 14; ++i) {
        BOOST_CHECK_EQUAL(sel897.vFlushes[i].second, COIN / 2);
        if (i > 9) {
            BOOST_CHECK(sel897.vFlushes[i - 1].first < sel897.vFlushes[i].first);
        }
    }
}

BOOST_AUTO_TEST_CASE(inactivity_flush_and_dust_prune_test)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    const Consensus::Params& consensus = Params().GetConsensus();
    BOOST_REQUIRE_EQUAL(consensus.nRewardInactivityFlushBlocks, 20);
    BOOST_REQUIRE_EQUAL(consensus.nRewardMinInactivityFlush, 10000);
    BOOST_REQUIRE_EQUAL(consensus.nRewardDustPruneBlocks, 200);

    rewardledger::CRewardLedgerManager mgr(1 << 20, true, true);
    const CScript scrSpendable = MakeKeyScript(401);
    const CScript scrDust = MakeKeyScript(402);

    const uint256 h1 = MakeSyntheticHash(2, 1);
    CommitLedgerStep(mgr, h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());

    const uint256 h850 = MakeSyntheticHash(2, 850);
    CommitLedgerStep(
        mgr,
        h850,
        h1,
        850,
        {{scrSpendable, 10000}, {scrDust, 9999}},
        rewardledger::CRewardFlushSelection());

    // At height 869 (19 blocks since last credit < 20): neither flushes nor prunes
    rewardledger::CRewardFlushSelection sel869;
    mgr.SelectFlushesForHeight(869, sel869);
    BOOST_CHECK(sel869.vFlushes.empty());
    BOOST_CHECK(sel869.vDustPrunes.empty());

    // At height 870 (20 blocks == nRewardInactivityFlushBlocks): ONLY scrSpendable (>= 10,000 sat) inactivity-flushes; scrDust stays!
    rewardledger::CRewardFlushSelection sel870;
    mgr.SelectFlushesForHeight(870, sel870);
    BOOST_REQUIRE_EQUAL(sel870.vFlushes.size(), 1U);
    BOOST_CHECK(sel870.vFlushes[0].first == scrSpendable);
    BOOST_CHECK_EQUAL(sel870.vFlushes[0].second, 10000);
    BOOST_CHECK_EQUAL(sel870.nTotalFlushed, 10000);
    BOOST_CHECK(sel870.vDustPrunes.empty());

    const uint256 h870 = MakeSyntheticHash(2, 870);
    CommitLedgerStep(mgr, h870, h850, 870, {}, sel870);
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 9999);

    // At height 1049 (199 blocks since last credit < 200): scrDust does not prune yet
    rewardledger::CRewardFlushSelection sel1049;
    mgr.SelectFlushesForHeight(1049, sel1049);
    BOOST_CHECK(sel1049.vFlushes.empty());
    BOOST_CHECK(sel1049.vDustPrunes.empty());

    // At height 1050 (200 blocks == nRewardDustPruneBlocks): scrDust prunes into nTotalDustBurned
    rewardledger::CRewardFlushSelection sel1050;
    mgr.SelectFlushesForHeight(1050, sel1050);
    BOOST_CHECK(sel1050.vFlushes.empty());
    BOOST_REQUIRE_EQUAL(sel1050.vDustPrunes.size(), 1U);
    BOOST_CHECK(sel1050.vDustPrunes[0].first == scrDust);
    BOOST_CHECK_EQUAL(sel1050.vDustPrunes[0].second, 9999);
    BOOST_CHECK_EQUAL(sel1050.nTotalDustBurned, 9999);

    const uint256 h1050 = MakeSyntheticHash(2, 1050);
    CommitLedgerStep(mgr, h1050, h870, 1050, {}, sel1050);
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 0);
    BOOST_CHECK_EQUAL(mgr.GetAccountCount(), 0U);
}

BOOST_AUTO_TEST_CASE(same_block_flush_and_credit_undo_test)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    rewardledger::CRewardLedgerManager mgr(1 << 20, true, true);
    const CScript scr = MakeKeyScript(501);

    const uint256 h1 = MakeSyntheticHash(3, 1);
    CommitLedgerStep(mgr, h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());

    const uint256 h850 = MakeSyntheticHash(3, 850);
    CommitLedgerStep(mgr, h850, h1, 850, {{scr, 1 * COIN}}, rewardledger::CRewardFlushSelection());

    const uint256 h855 = MakeSyntheticHash(3, 855);
    CommitLedgerStep(mgr, h855, h850, 855, {{scr, 80000000LL}}, rewardledger::CRewardFlushSelection());

    rewardledger::CAccruedRewardEntry preFlush;
    BOOST_REQUIRE(mgr.GetEntry(scr, preFlush));
    BOOST_CHECK_EQUAL(preFlush.nBalance, 180000000LL);
    BOOST_CHECK_EQUAL(preFlush.nFirstCreditHeight, 850);
    BOOST_CHECK_EQUAL(preFlush.nLastCreditHeight, 855);

    // Block 856 flushes the full 1.80 KRISTA AND credits 0.25 KRISTA to the SAME script in the same block!
    rewardledger::CRewardFlushSelection sel856;
    mgr.SelectFlushesForHeight(856, sel856);
    BOOST_REQUIRE_EQUAL(sel856.vFlushes.size(), 1U);
    BOOST_CHECK(sel856.vFlushes[0].first == scr);
    BOOST_CHECK_EQUAL(sel856.vFlushes[0].second, 180000000LL);

    const uint256 h856 = MakeSyntheticHash(3, 856);
    CommitLedgerStep(mgr, h856, h855, 856, {{scr, 25000000LL}}, sel856);

    rewardledger::CAccruedRewardEntry postFlushCredit;
    BOOST_REQUIRE(mgr.GetEntry(scr, postFlushCredit));
    BOOST_CHECK_EQUAL(postFlushCredit.nBalance, 25000000LL);
    BOOST_CHECK_EQUAL(postFlushCredit.nFirstCreditHeight, 856);
    BOOST_CHECK_EQUAL(postFlushCredit.nLastCreditHeight, 856);
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 25000000LL);
    BOOST_CHECK_EQUAL(mgr.GetTipHeight(), 856);
    BOOST_CHECK(mgr.GetTipBlockHash() == h856);

    // Out-of-order UndoBlock must be rejected
    BOOST_CHECK(!mgr.UndoBlock(h855, h850, false));
    BOOST_CHECK_EQUAL(mgr.GetTipHeight(), 856);

    // Valid tip UndoBlock must restore pre-856 state bit-for-bit
    BOOST_REQUIRE(mgr.UndoBlock(h856, h855, false));
    rewardledger::CAccruedRewardEntry restored;
    BOOST_REQUIRE(mgr.GetEntry(scr, restored));
    BOOST_CHECK(restored == preFlush);
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 180000000LL);
    BOOST_CHECK_EQUAL(mgr.GetTipHeight(), 855);
    BOOST_CHECK(mgr.GetTipBlockHash() == h855);

    // Test Undoing down across 855 -> 850 -> activation block 1 -> empty null tip
    BOOST_REQUIRE(mgr.UndoBlock(h855, h850, false));
    BOOST_REQUIRE(mgr.GetEntry(scr, restored));
    BOOST_CHECK_EQUAL(restored.nBalance, 1 * COIN);
    BOOST_REQUIRE(mgr.UndoBlock(h850, h1, false));
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 0);
    BOOST_CHECK_EQUAL(mgr.GetTipHeight(), 1);
    BOOST_REQUIRE(mgr.UndoBlock(h1, uint256(), false));
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 0);
    BOOST_CHECK_EQUAL(mgr.GetTipHeight(), -1);
    BOOST_CHECK(mgr.GetTipBlockHash().IsNull());
}

BOOST_AUTO_TEST_CASE(decay_boundary_promotion_test)
{
    ScopedRewardChainParams mainScope(CBaseChainParams::MAIN);
    rewardledger::CRewardLedgerManager mgr(1 << 20, true, true);
    const CScript scr = MakeKeyScript(601);

    BOOST_REQUIRE_EQUAL(rewardledger::GetRewardFlushThreshold(259201), 420000000LL); // 4.20 KRISTA
    BOOST_REQUIRE_EQUAL(rewardledger::GetRewardFlushThreshold(259202), 410970000LL); // 4.1097 KRISTA

    const uint256 h1 = MakeSyntheticHash(4, 1);
    CommitLedgerStep(mgr, h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());

    const uint256 h259200 = MakeSyntheticHash(4, 259200);
    CommitLedgerStep(mgr, h259200, h1, 259200, {{scr, 415000000LL}}, rewardledger::CRewardFlushSelection());

    const uint256 h259201 = MakeSyntheticHash(4, 259201);
    CommitLedgerStep(mgr, h259201, h259200, 259201, {}, rewardledger::CRewardFlushSelection());

    // At height 259201 (threshold 4.20), 4.15 KRISTA is NOT threshold-ready
    size_t nThreshReady = 99, nInactReady = 99;
    mgr.GetPendingQueueCounts(259201, nThreshReady, nInactReady);
    BOOST_CHECK_EQUAL(nThreshReady, 0U);
    rewardledger::CRewardFlushSelection sel259201;
    mgr.SelectFlushesForHeight(259201, sel259201);
    BOOST_CHECK(sel259201.vFlushes.empty());

    // At height 259202 (Period 1 threshold 4.1097), 4.15 KRISTA automatically promotes WITHOUT any new credit!
    mgr.GetPendingQueueCounts(259202, nThreshReady, nInactReady);
    BOOST_CHECK_EQUAL(nThreshReady, 1U);
    rewardledger::CRewardFlushSelection sel259202;
    mgr.SelectFlushesForHeight(259202, sel259202);
    BOOST_REQUIRE_EQUAL(sel259202.vFlushes.size(), 1U);
    BOOST_CHECK(sel259202.vFlushes[0].first == scr);
    BOOST_CHECK_EQUAL(sel259202.vFlushes[0].second, 415000000LL);

    // Advance into 259202 (flushes scr and realigns nIndexedThreshold down), then test Undo back to 259201 (realigns index up)
    const uint256 h259202 = MakeSyntheticHash(4, 259202);
    CommitLedgerStep(mgr, h259202, h259201, 259202, {}, sel259202);
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 0);

    BOOST_REQUIRE(mgr.UndoBlock(h259202, h259201, false));
    BOOST_CHECK_EQUAL(mgr.GetTotalAccrued(), 415000000LL);
    mgr.SelectFlushesForHeight(259201, sel259201);
    BOOST_CHECK(sel259201.vFlushes.empty());
    mgr.SelectFlushesForHeight(259202, sel259202);
    BOOST_REQUIRE_EQUAL(sel259202.vFlushes.size(), 1U);
}

BOOST_AUTO_TEST_CASE(end_to_end_pow_pos_conservation_and_reorg_test)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    const bool origPingInit = g_fAdamStateInitialized;
    const CAmount origMoneySupply = nMoneySupply;
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        bool origPing;
        CAmount origSupply;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            nMoneySupply = origSupply;
            g_fAdamStateInitialized = origPing;
            curReward = std::move(savedReward);
            curDip3 = std::move(savedDip3);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origBestBlock, deterministicMNManager, rewardLedgerManager,
              std::move(origDip3), std::move(origReward), origPingInit, origMoneySupply,
              vHashes, vIndices, vAddedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    g_fAdamStateInitialized = true;
    nMoneySupply = 0;

    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextBlkPos = 4096U;

    auto registerSyntheticBlockIndex = [&](CBlock& blk, int h, CBlockIndex* pParent) -> CBlockIndex* {
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 blkHash = blk.GetHash();
        vHashes.push_back(blkHash);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(blkHash, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos diskPos(0, nextBlkPos);
        BOOST_REQUIRE(WriteBlockToDisk(blk, diskPos));
        nextBlkPos = diskPos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
        pIdx->nFile = diskPos.nFile;
        pIdx->nDataPos = diskPos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vIndices.push_back(pIdx);
        return pIdx;
    };

    std::map<CPubKey, CBLSSecretKey> mapMnOpKeys;
    // Build minimal pre-ledger chain 1..849, registering 5 DIP3 MNs at height 820
    while (pPrev->nHeight < 849) {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);

        if (h == 820) {
            for (int i = 0; i < 5; ++i) {
                CKey k = GetAdamDeterministicKey(i);
                CPubKey pk = k.GetPubKey();
                COutPoint colOut(uint256S("d100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
                COutPoint feeOut(uint256S("d200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
                CScript payoutScript = GetScriptForDestination(pk.GetID());
                pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, payoutScript), 10, false, false), true);
                pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, payoutScript), 10, false, false), true);
                vAddedCoins.push_back(colOut);
                vAddedCoins.push_back(feeOut);

                CBLSSecretKey opSk;
                opSk.MakeNewKey();
                mapMnOpKeys[pk] = opSk;

                CMutableTransaction mtx;
                mtx.vin.push_back(CTxIn(feeOut));
                dip3::CProRegTx ptx;
                ptx.nVersion = 2;
                ptx.collateralOutpoint = colOut;
                ptx.addr = LookupNumeric("192.168.60.10", 27900 + i);
                ptx.pubKeyOwner = pk;
                ptx.blsPubKeyOperator = CBLSPubKey(opSk);
                BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
                ptx.keyIDVoting = pk.GetID();
                ptx.nOperatorReward = 0;
                ptx.scriptPayout = payoutScript;
                ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
                BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
                mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
                blk.vtx.push_back(CTransaction(mtx));
            }
        }

        CBlockIndex* pIdx = registerSyntheticBlockIndex(blk, h, pPrev);
        pIdx->SetNewStakeModifier(blk.GetHash());
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        const uint256 prevL = (h > 1) ? pPrev->GetBlockHash() : uint256();
        CommitLedgerStep(*rewardLedgerManager, pIdx->GetBlockHash(), prevL, h, {}, rewardledger::CRewardFlushSelection());
        pPrev = pIdx;
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 20; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };
    auto makeQsig = [&](const uint256& blockHash, const llmq::CQuorum& q, const std::vector<size_t>& signerIndices) -> llmq::CQuorumSignature {
        llmq::CQuorumSignature qsig;
        qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        const std::string& dst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        std::vector<CBLSSignature> vSigs;
        for (size_t idx : signerIndices) {
            const CBLSSecretKey& opSk = mapMnOpKeys.at(q.members[idx].pubKeyMasternode);
            CBLSSignature sig;
            BOOST_REQUIRE(sig.Sign(opSk, blockHash, dst));
            vSigs.push_back(sig);
            qsig.nSignerMask |= static_cast<uint16_t>(1u << idx);
        }
        qsig.nAggMask = qsig.nSignerMask;
        qsig.aggSig = CBLSSignature::Aggregate(vSigs);
        return qsig;
    };
    auto buildSolvedCommittee = [&](CBlockIndex* pParent, int nHeight, const uint256& seed,
                                    const std::vector<CPubKey>& vMiners, size_t nSolveCount,
                                    std::vector<std::vector<unsigned char>>& vSolsOut,
                                    std::vector<CPubKey>& vSolvedOut) {
        vSolsOut.assign(vMiners.size(), {});
        vSolvedOut.clear();
        for (size_t seat = 0; seat < nSolveCount && seat < vMiners.size(); ++seat) {
            const CPubKey& seatPk = vMiners[seat];
            CKey seatKey = findDetKey(seatPk);
            BOOST_REQUIRE(seatKey.IsValid());
            auto itMap = mapMnOpKeys.find(seatPk);
            const bool fDip3 = (itMap != mapMnOpKeys.end());
            CBLSSecretKey blsSk = fDip3 ? itMap->second : DeriveBLSFromCKey(seatKey);
            const uint32_t nNonce = 1000 + static_cast<uint32_t>(nHeight * 20 + seat);
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << seed << seatPk << nNonce;
            int a1 = -1, a2 = -1, a3 = -1;
            GetAdam3PermutationAlgos(pParent->GetBlockHash(), seatPk, a1, a2, a3);
            const int i_factor = static_cast<int>(seat) + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(a3, reinterpret_cast<const unsigned char*>(&ssIn[0]), reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(fDip3 ? SignBLSOperatorOnly(pHash, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL))
                                : SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            vSolsOut[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            vSolvedOut.push_back(seatPk);
        }
    };

    // Seed parent LLMQ signature on block 849 (4-of-5)
    {
        const llmq::CQuorum q849 = llmq::GetActiveQuorum(849, pPrev->pprev, nullptr);
        LOCK(cs_quorum_sigs);
        for (size_t i = 0; i < 4; ++i) {
            std::vector<unsigned char> s;
            BOOST_REQUIRE(SignBLSOperatorOnly(pPrev->GetBlockHash(), mapMnOpKeys.at(q849.members[i].pubKeyMasternode), s, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            mapQuorumBlockSigs[pPrev->GetBlockHash()][q849.members[i].collateralOutpoint] = s;
        }
    }

    // Track exact L-1 conservation across heights 850..885 (interval 10 -> epochs at 850, 860, 870, 880)
    // Prior to 850, nMoneySupply baseline = 0; heights 841..849 accrued 9 * baseTreasurySplit under epoch batching. Account for that exact opening pending balance!
    __int128 nCumScheduledEmission = 0;
    __int128 nPendingEpochTreasury = 0;
    for (int h = 841; h <= 849; ++h) {
        nPendingEpochTreasury += GetBlockBaseTreasurySplit(h);
        nCumScheduledEmission += GetBlockBaseTreasurySplit(h);
    }
    __int128 nCumBurns = 0;

    std::vector<CBlock> vConnectedBlocks;
    std::vector<CBlockIndex*> vConnectedIndices;
    std::map<CScript, rewardledger::CAccruedRewardEntry> snapMap870;
    CAmount snapTotalAccrued870 = 0;
    uint256 snapTipHash870;
    int snapTipHeight870 = -1;
    CAmount snapSupply870 = 0;

    std::map<CScript, rewardledger::CAccruedRewardEntry> snapMap885;
    CAmount snapTotalAccrued885 = 0;
    uint256 snapTipHash885;
    int snapTipHeight885 = -1;
    CAmount snapSupply885 = 0;

    auto captureLedgerSnapshot = [&](std::map<CScript, rewardledger::CAccruedRewardEntry>& mapOut) {
        mapOut.clear();
        rewardLedgerManager->ForEachEntry([&](const CScript& s, const rewardledger::CAccruedRewardEntry& e) {
            mapOut.emplace(s, e);
        });
    };

    bool fTestedFlushRejection = false;
    bool fTestedWrongAmountRejection = false;
    bool fTestedOvermintRejection = false;

    const CScript burnScript = BuildProtocolBurnScript();
    for (int h = 850; h <= 885; ++h) {
        const llmq::CQuorum qPrev = llmq::GetActiveQuorum(h - 1, pPrev->pprev, nullptr);
        const std::vector<size_t> prevSigners = (h % 2 == 0) ? std::vector<size_t>{0, 1, 2, 3} : std::vector<size_t>{0, 1, 2, 3, 4};
        const llmq::CQuorumSignature qsigPrev = makeQsig(pPrev->GetBlockHash(), qPrev, prevSigners);
        const uint256 seed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners, coord, h, pcoinsTip));
        // Exercise partial seats on even blocks (3 of 5), full active seats on odd blocks
        const size_t nSolveCount = (h % 2 == 0) ? std::min<size_t>(3, vMiners.size()) : vMiners.size();
        std::vector<std::vector<unsigned char>> vSols;
        std::vector<CPubKey> vSolved;
        buildSolvedCommittee(pPrev, h, seed, vMiners, nSolveCount, vSols, vSolved);

        const CScript producerScript = GetScriptForDestination(coord.GetID());
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, producerScript));
        FillBlockPayee(cb, pPrev, false, &vSolved, &coord, &qsigPrev);

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        blk.vAdamMiners = vMiners;
        blk.vAdamSolutions = vSols;
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        blk.fChecked = true;

        rewardledger::CRewardFlushSelection expectedFlushes;
        rewardLedgerManager->SelectFlushesForHeight(h, expectedFlushes);

        if (!expectedFlushes.vFlushes.empty() && !fTestedFlushRejection) {
            // 1. Missing flush output rejected
            CBlock badMissing = blk;
            CMutableTransaction badCb(badMissing.vtx[0]);
            if (badCb.vout.size() > 1 && badCb.vout[1].scriptPubKey != burnScript && !llmq::IsLlmqReceiptScript(badCb.vout[1].scriptPubKey)) {
                badCb.vout.erase(badCb.vout.begin() + 1);
            } else {
                badCb.vout[0].nValue -= expectedFlushes.vFlushes[0].second;
            }
            badMissing.vtx[0] = badCb;
            badMissing.hashMerkleRoot = BlockMerkleRoot(badMissing);
            BOOST_CHECK(!IsBlockPayeeValid(badMissing, h, pcoinsTip));
            fTestedFlushRejection = true;

            // 2. Wrong flush amount (-1 sat) rejected
            CBlock badWrongAmt = blk;
            CMutableTransaction badCb2(badWrongAmt.vtx[0]);
            badCb2.vout[0].nValue -= 1;
            for (size_t oi = 1; oi < badCb2.vout.size(); ++oi) {
                if (badCb2.vout[oi].scriptPubKey == expectedFlushes.vFlushes[0].first) {
                    badCb2.vout[oi].nValue -= 1;
                    break;
                }
            }
            badWrongAmt.vtx[0] = badCb2;
            badWrongAmt.hashMerkleRoot = BlockMerkleRoot(badWrongAmt);
            if (badWrongAmt.vtx[0].vout[0].scriptPubKey != expectedFlushes.vFlushes[0].first) {
                BOOST_CHECK(!IsBlockPayeeValid(badWrongAmt, h, pcoinsTip));
                fTestedWrongAmountRejection = true;
            }
        }

        if (!fTestedOvermintRejection) {
            // 3. +1 satoshi overmint rejected by ConnectBlock against GetExpectedBlockMintLimit
            CBlock badOver = blk;
            CMutableTransaction badCbOver(badOver.vtx[0]);
            badCbOver.vout[0].nValue += 1;
            badOver.vtx[0] = badCbOver;
            badOver.hashMerkleRoot = BlockMerkleRoot(badOver);
            badOver.fChecked = true;
            CBlockIndex idxOver(badOver);
            idxOver.nHeight = h;
            idxOver.pprev = pPrev;
            const uint256 hashOver = badOver.GetHash();
            idxOver.phashBlock = &hashOver;
            CCoinsViewCache viewOver(pcoinsTip);
            CValidationState stOver;
            BOOST_CHECK(!ConnectBlock(badOver, stOver, &idxOver, viewOver, true, true));
            BOOST_CHECK_EQUAL(stOver.GetRejectReason(), "bad-cb-amount");
            fTestedOvermintRejection = true;
        }

        CBlockIndex* pIdx = registerSyntheticBlockIndex(blk, h, pPrev);
        CValidationState stCon;
        BOOST_REQUIRE_MESSAGE(ConnectBlock(blk, stCon, pIdx, *pcoinsTip, false, true), stCon.GetRejectReason());
        chainActive.SetTip(pIdx);
        pPrev = pIdx;
        vConnectedBlocks.push_back(blk);
        vConnectedIndices.push_back(pIdx);

        // Verify exact L-1 monetary conservation at height h
        nCumScheduledEmission += CMasternode::GetBlockValue(h);
        nPendingEpochTreasury += GetBlockBaseTreasurySplit(h);
        nPendingEpochTreasury -= GetEpochBaseTreasuryPayout(h);
        for (const CTxOut& o : blk.vtx[0].vout) {
            if (o.scriptPubKey == burnScript) {
                nCumBurns += o.nValue;
            }
        }
        const __int128 lhs = (__int128)nMoneySupply +
                             (__int128)rewardLedgerManager->GetTotalAccrued() +
                             nPendingEpochTreasury +
                             nCumBurns;
        BOOST_CHECK(lhs == nCumScheduledEmission);
        BOOST_CHECK_EQUAL(static_cast<CAmount>(lhs), static_cast<CAmount>(nCumScheduledEmission));

        if (h == 870) {
            captureLedgerSnapshot(snapMap870);
            snapTotalAccrued870 = rewardLedgerManager->GetTotalAccrued();
            snapTipHash870 = rewardLedgerManager->GetTipBlockHash();
            snapTipHeight870 = rewardLedgerManager->GetTipHeight();
            snapSupply870 = nMoneySupply;
        } else if (h == 885) {
            captureLedgerSnapshot(snapMap885);
            snapTotalAccrued885 = rewardLedgerManager->GetTotalAccrued();
            snapTipHash885 = rewardLedgerManager->GetTipBlockHash();
            snapTipHeight885 = rewardLedgerManager->GetTipHeight();
            snapSupply885 = nMoneySupply;
        }
    }

    BOOST_CHECK(fTestedFlushRejection);
    BOOST_CHECK(fTestedOvermintRejection);

    // 0-block DisconnectBlocks is a no-op (885 -> 885)
    BOOST_REQUIRE(DisconnectBlocks(0));
    BOOST_REQUIRE_EQUAL(chainActive.Height(), 885);

    // 15-block DisconnectBlock reorg (885 -> 870)
    BOOST_REQUIRE(DisconnectBlocks(15));
    BOOST_REQUIRE_EQUAL(chainActive.Height(), 870);
    pPrev = chainActive.Tip();

    std::map<CScript, rewardledger::CAccruedRewardEntry> mapAfterDisconnect;
    captureLedgerSnapshot(mapAfterDisconnect);
    BOOST_CHECK(mapAfterDisconnect == snapMap870);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), snapTotalAccrued870);
    BOOST_CHECK(rewardLedgerManager->GetTipBlockHash() == snapTipHash870);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTipHeight(), snapTipHeight870);
    BOOST_CHECK_EQUAL(nMoneySupply, snapSupply870);

    // Reconnect 871..885 -> verify bit-identical restoration at height 885
    for (int h = 871; h <= 885; ++h) {
        const size_t idx = static_cast<size_t>(h - 850);
        CBlock& blk = vConnectedBlocks[idx];
        CBlockIndex* pIdx = vConnectedIndices[idx];
        CValidationState stRecon;
        BOOST_REQUIRE_MESSAGE(ConnectBlock(blk, stRecon, pIdx, *pcoinsTip, false, true), stRecon.GetRejectReason());
        chainActive.SetTip(pIdx);
        pPrev = pIdx;
    }

    std::map<CScript, rewardledger::CAccruedRewardEntry> mapAfterReconnect;
    captureLedgerSnapshot(mapAfterReconnect);
    BOOST_CHECK(mapAfterReconnect == snapMap885);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), snapTotalAccrued885);
    BOOST_CHECK(rewardLedgerManager->GetTipBlockHash() == snapTipHash885);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTipHeight(), snapTipHeight885);
    BOOST_CHECK_EQUAL(nMoneySupply, snapSupply885);

    // Dedicated PoS large-flush (> 17 KRISTA = nBlockValActual) targeting the staker's own script at height 886:
    // verify staker split outputs (17% + principal) and large flush co-exist and pass IsBlockPayeeValid + ConnectBlock(fJustCheck=true).
    {
        const int h = 886;
        CKey stakerKey;
        stakerKey.MakeNewKey(true);
        const CScript stakerScript = GetScriptForDestination(stakerKey.GetPubKey().GetID());
        // Credit 18.50 KRISTA to stakerScript at height 885..885? Actually commit an extra empty-wait block? No:
        // prepare a child at 886 where 18.50 KRISTA was credited prior to 886 via an alternate ledger step on pPrev's chain?
        // Instead, commit block 886 crediting 18.50 KRISTA (say across prior height 885 -> no, commit 886 with credit and test PoS at 887!).
        const llmq::CQuorum q885 = llmq::GetActiveQuorum(885, pPrev->pprev, nullptr);
        const llmq::CQuorumSignature qsig885 = makeQsig(pPrev->GetBlockHash(), q885, {0, 1, 2, 3, 4});
        const uint256 seed886 = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners886;
        CPubKey coord886;
        BOOST_REQUIRE(SelectAdamNodes(seed886, Params().GetConsensus(), vMiners886, coord886, h, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSols886;
        std::vector<CPubKey> vSolved886;
        buildSolvedCommittee(pPrev, h, seed886, vMiners886, vMiners886.size(), vSols886, vSolved886);

        CBlock blk886;
        blk886.nVersion = 12;
        blk886.hashPrevBlock = pPrev->GetBlockHash();
        blk886.nTime = pPrev->nTime + 30;
        blk886.nBits = 0x207fffff;
        blk886.nNonce = static_cast<uint32_t>(h);
        blk886.vAdamMiners = vMiners886;
        blk886.vAdamSolutions = vSols886;
        CMutableTransaction cb886;
        cb886.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb886.vout.push_back(CTxOut(0, GetScriptForDestination(coord886.GetID())));
        FillBlockPayee(cb886, pPrev, false, &vSolved886, &coord886, &qsig885);
        blk886.vtx.push_back(cb886);
        CBlockIndex* pIdx886 = registerSyntheticBlockIndex(blk886, h, pPrev);
        blk886.fChecked = true;
        CValidationState st886;
        BOOST_REQUIRE(ConnectBlock(blk886, st886, pIdx886, *pcoinsTip, false, true));
        chainActive.SetTip(pIdx886);

        // Now advance a clean standalone ledger state on top of pIdx886 for PoS large-flush check:
        // Queue 18.50 KRISTA onto stakerScript at height 886 so height 887 selects >17 KRISTA flush to stakerScript!
        rewardledger::CRewardLedgerManager posMgr(1 << 20, true, true);
        CommitLedgerStep(posMgr, pIdx886->pprev->GetBlockHash(), uint256(), 885, {}, rewardledger::CRewardFlushSelection());
        // Switch posMgr's parent to pIdx886 while keeping stakerScript's 18.50 KRISTA oldest (firstCreditHeight = 886)
        CommitLedgerStep(posMgr, pIdx886->GetBlockHash(), pIdx886->pprev->GetBlockHash(), 886,
                         {{stakerScript, 1850 * (COIN / 100)}}, rewardledger::CRewardFlushSelection());
        // Swap into global rewardLedgerManager for FillBlockPayee / IsBlockPayeeValid / ComputeBlockRewardLedgerAccounting at height 887
        struct ScopedPosMgrRestore {
            std::unique_ptr<rewardledger::CRewardLedgerManager> saved;
            CBlockIndex* origTip;
            explicit ScopedPosMgrRestore(rewardledger::CRewardLedgerManager* pTmp, CBlockIndex* pTipIn)
                : saved(std::move(rewardLedgerManager)), origTip(pTipIn)
            {
                rewardLedgerManager.reset(pTmp);
            }
            ~ScopedPosMgrRestore()
            {
                rewardLedgerManager.release();
                rewardLedgerManager = std::move(saved);
                chainActive.SetTip(origTip);
            }
        } posScope(&posMgr, pPrev);

        const int hPos = 887;
        const llmq::CQuorum q886 = llmq::GetActiveQuorum(886, pIdx886->pprev, nullptr);
        const llmq::CQuorumSignature qsig886 = makeQsig(pIdx886->GetBlockHash(), q886, {0, 1, 2, 3, 4});
        const uint256 seed887 = GetAdamSeed(pIdx886);
        std::vector<CPubKey> vMiners887;
        CPubKey coord887;
        BOOST_REQUIRE(SelectAdamNodes(seed887, Params().GetConsensus(), vMiners887, coord887, hPos, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSols887;
        std::vector<CPubKey> vSolved887;
        buildSolvedCommittee(pIdx886, hPos, seed887, vMiners887, vMiners887.size(), vSols887, vSolved887);

        const CAmount nStakeInAmt = 1000 * COIN;
        const COutPoint stakeOut(uint256S("d900000000000000000000000000000000000000000000000000000000000000"), 0);
        pcoinsTip->AddCoin(stakeOut, Coin(CTxOut(nStakeInAmt, stakerScript), 800, false, false), true);
        vAddedCoins.push_back(stakeOut);

        const CAmount nValPos = CMasternode::GetBlockValue(hPos);
        CMutableTransaction cbPos;
        cbPos.vin.push_back(CTxIn(COutPoint(), CScript() << hPos << OP_0));
        cbPos.vout.push_back(CTxOut(0, CScript()));

        CMutableTransaction csPos;
        csPos.vin.push_back(CTxIn(stakeOut));
        csPos.vout.push_back(CTxOut(0, CScript()));
        // Mirror CreateCoinStake: 2 equal staker split outputs holding stake + nValPos (then FillBlockPayee subtracts non-staker 83%!)
        const CAmount nCreditSplit = nStakeInAmt + nValPos;
        csPos.vout.push_back(CTxOut(nCreditSplit / 2, stakerScript));
        csPos.vout.push_back(CTxOut(nCreditSplit - (nCreditSplit / 2), stakerScript));
        FillBlockPayee(csPos, pIdx886, true, &vSolved887, &coord887, &qsig886);

        CBlock blkPos;
        blkPos.nVersion = 12;
        blkPos.hashPrevBlock = pIdx886->GetBlockHash();
        blkPos.nTime = pIdx886->nTime + 30;
        blkPos.nBits = 0x207fffff;
        blkPos.vAdamMiners = vMiners887;
        blkPos.vAdamSolutions = vSols887;
        blkPos.vtx.push_back(cbPos);
        blkPos.vtx.push_back(csPos);
        blkPos.hashMerkleRoot = BlockMerkleRoot(blkPos);

        // Staker split outputs preserved AND >17 KRISTA flush output present for stakerScript
        BOOST_REQUIRE(IsBlockPayeeValid(blkPos, hPos, pcoinsTip));
        bool foundLargeFlushOut = false;
        for (size_t oi = 3; oi < blkPos.vtx[1].vout.size(); ++oi) {
            if (blkPos.vtx[1].vout[oi].scriptPubKey == stakerScript &&
                blkPos.vtx[1].vout[oi].nValue == 1850 * (COIN / 100)) {
                foundLargeFlushOut = true;
            }
        }
        BOOST_CHECK(foundLargeFlushOut);

        CModelDBlockAccounting acctPos;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkPos, hPos, pIdx886, pcoinsTip, acctPos, &posMgr, true));
        const CAmount nExpectedLimit = GetExpectedBlockMintLimit(hPos, &acctPos);
        const CAmount nActualMint = blkPos.vtx[1].GetValueOut() - nStakeInAmt;
        BOOST_CHECK_EQUAL(nActualMint, nExpectedLimit);
    }
}

BOOST_AUTO_TEST_CASE(rpc_reward_ledger_test)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    const bool origPingInit = g_fAdamStateInitialized;
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;

    struct Cleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        bool origPing;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        ~Cleanup() {
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            g_fAdamStateInitialized = origPing;
            curReward = std::move(savedReward);
            curDip3 = std::move(savedDip3);
        }
    } cleanup{pOrigTip, deterministicMNManager, rewardLedgerManager,
              std::move(origDip3), std::move(origReward), origPingInit, vHashes, vIndices};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    g_fAdamStateInitialized = true;

    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextPos = 4096U;
    CBlock blk850;
    uint256 hash850;
    CKey kRpc;
    const CScript scrRpc = MakeKeyScript(701, &kRpc);
    const std::string strRpcAddr = EncodeDestination(kRpc.GetPubKey().GetID());

    for (int h = 1; h <= 850; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, scrRpc));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(bh, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        if (h == 850) {
            CDiskBlockPos pos(0, nextPos);
            BOOST_REQUIRE(WriteBlockToDisk(blk, pos));
            nextPos = pos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
            pIdx->nFile = pos.nFile;
            pIdx->nDataPos = pos.nPos;
            pIdx->nStatus |= BLOCK_HAVE_DATA;
            blk850 = blk;
            hash850 = bh;
        }
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        if (h == 850) {
            // Credit scrRpc cleanly at 850 with 0.85 KRISTA (50% of 1.70 KRISTA threshold)
            CommitLedgerStep(*rewardLedgerManager, bh, pPrev->GetBlockHash(), 850, {{scrRpc, 85000000LL}}, rewardledger::CRewardFlushSelection());
        } else {
            const uint256 prevL = (h > 1) ? pPrev->GetBlockHash() : uint256();
            CommitLedgerStep(*rewardLedgerManager, bh, prevL, h, {}, rewardledger::CRewardFlushSelection());
        }
        pPrev = pIdx;
    }

    // 1. getrewardledgerinfo
    UniValue info = InvokeLedgerRPC("getrewardledgerinfo", UniValue(UniValue::VARR));
    BOOST_CHECK_EQUAL(find_value(info, "active").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(info, "activationHeight").get_int(), 1);
    BOOST_CHECK_EQUAL(find_value(info, "tipHeight").get_int(), 850);
    BOOST_CHECK_EQUAL(find_value(info, "tipBlockHash").get_str(), hash850.GetHex());
    BOOST_CHECK_CLOSE(find_value(info, "flushThreshold").get_real(), 1.7, 1e-6);
    BOOST_CHECK_EQUAL(find_value(info, "accountCount").get_int64(), 1);
    BOOST_CHECK_CLOSE(find_value(info, "totalAccrued").get_real(), 0.85, 1e-6);

    // 2. getaccruedreward
    UniValue addrParams(UniValue::VARR);
    addrParams.push_back(strRpcAddr);
    UniValue addrRes = InvokeLedgerRPC("getaccruedreward", addrParams);
    BOOST_CHECK_EQUAL(find_value(addrRes, "hasEntry").get_bool(), true);
    BOOST_CHECK_CLOSE(find_value(addrRes, "balance").get_real(), 0.85, 1e-6);
    BOOST_CHECK_CLOSE(find_value(addrRes, "flushThreshold").get_real(), 1.7, 1e-6);
    BOOST_CHECK_CLOSE(find_value(addrRes, "progressPct").get_real(), 50.0, 1e-3);
    BOOST_CHECK_EQUAL(find_value(addrRes, "firstCreditHeight").get_int(), 850);
    BOOST_CHECK_EQUAL(find_value(addrRes, "eligibleForNextFlush").get_bool(), false);

    // 3. getblock <hash850> 1 -> rewardLedger JSON object present
    UniValue blkParams(UniValue::VARR);
    blkParams.push_back(hash850.GetHex());
    blkParams.push_back(1);
    UniValue blkRes = InvokeLedgerRPC("getblock", blkParams);
    UniValue rlObj = find_value(blkRes, "rewardLedger");
    BOOST_CHECK(rlObj.isObject());
    BOOST_CHECK_CLOSE(find_value(rlObj, "flushThreshold").get_real(), 1.7, 1e-6);
    BOOST_CHECK(find_value(rlObj, "credits").isArray());
    BOOST_CHECK_EQUAL(find_value(rlObj, "flushedOutputs").get_int(), 0);
}

BOOST_AUTO_TEST_CASE(reward_ledger_breakdown_flush_undo_prune_backfill)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    struct Cleanup {
        CBlockIndex* origTip;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        ~Cleanup() {
            chainActive.SetTip(origTip);
            curReward = std::move(savedReward);
        }
    } cleanup{pOrigTip, rewardLedgerManager, std::move(origReward)};

    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    rewardledger::CRewardLedgerManager& mgr = *rewardLedgerManager;

    CKey kMn;
    const CScript scrMn = MakeKeyScript(901, &kMn);
    const std::string strMnAddr = EncodeDestination(kMn.GetPubKey().GetID());

    const uint256 h1 = MakeSyntheticHash(99, 1);
    const uint256 h2 = MakeSyntheticHash(99, 2);
    const uint256 h3 = MakeSyntheticHash(99, 3);
    const uint256 h4 = MakeSyntheticHash(99, 4);
    const uint256 h5 = MakeSyntheticHash(99, 5);

    auto commitWithBreakdown = [&](const uint256& bh,
                                   const uint256& prevH,
                                   int height,
                                   const std::vector<std::pair<CScript, CAmount>>& credits,
                                   const rewardledger::CRewardFlushSelection& flushes,
                                   const std::map<CScript, rewardledger::CRewardBreakdown>* pBreakdowns,
                                   bool fMemOnly = false) {
        rewardledger::CRewardLedgerDiff diff;
        std::string strErr;
        BOOST_REQUIRE_MESSAGE(
            mgr.PrepareBlock(bh, prevH, height, credits, flushes, diff, &strErr, pBreakdowns),
            strErr);
        BOOST_REQUIRE(mgr.CommitBlock(diff, false, fMemOnly));
    };

    // 1. Block 1 activation, then accumulate across blocks 2 and 3 to reach >= 1.70 KRISTA
    commitWithBreakdown(h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection(), nullptr);

    std::map<CScript, rewardledger::CRewardBreakdown> bdMap2;
    bdMap2[scrMn].nPassiveMn = 60000000LL;
    bdMap2[scrMn].nLlmq = 40000000LL;
    bdMap2[scrMn].nCoordPos = 10000000LL;
    commitWithBreakdown(h2, h1, 2, {{scrMn, 110000000LL}}, rewardledger::CRewardFlushSelection(), &bdMap2);

    std::map<CScript, rewardledger::CRewardBreakdown> bdMap3;
    bdMap3[scrMn].nPassiveMn = 50000000LL;
    bdMap3[scrMn].nLlmq = 30000000LL;
    commitWithBreakdown(h3, h2, 3, {{scrMn, 80000000LL}}, rewardledger::CRewardFlushSelection(), &bdMap3);

    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h3);
    rewardledger::CRewardBreakdown liveBd;
    BOOST_REQUIRE(mgr.GetAccruedBreakdown(scrMn, liveBd));
    BOOST_CHECK_EQUAL(liveBd.nPassiveMn, 110000000LL);
    BOOST_CHECK_EQUAL(liveBd.nLlmq, 70000000LL);
    BOOST_CHECK_EQUAL(liveBd.nCoordPos, 10000000LL);
    BOOST_CHECK_EQUAL(liveBd.nAdam, 0);
    BOOST_CHECK_EQUAL(liveBd.nTreasury, 0);
    BOOST_CHECK_EQUAL(liveBd.Total(), 190000000LL);

    // 2. Threshold flush at block 4 (1.90 KRISTA flushed) + fresh LLMQ credit (0.25 KRISTA)
    rewardledger::CRewardFlushSelection sel4;
    mgr.SelectFlushesForHeight(4, sel4);
    BOOST_REQUIRE_EQUAL(sel4.vFlushes.size(), 1U);
    BOOST_CHECK_EQUAL(sel4.vFlushes[0].second, 190000000LL);

    std::map<CScript, rewardledger::CRewardBreakdown> bdMap4;
    bdMap4[scrMn].nLlmq = 25000000LL;
    commitWithBreakdown(h4, h3, 4, {{scrMn, 25000000LL}}, sel4, &bdMap4);

    rewardledger::CRewardBreakdown flushedBd4;
    BOOST_REQUIRE(mgr.GetFlushBreakdown(h4, scrMn, flushedBd4));
    BOOST_CHECK_EQUAL(flushedBd4.nPassiveMn, 110000000LL);
    BOOST_CHECK_EQUAL(flushedBd4.nLlmq, 70000000LL);
    BOOST_CHECK_EQUAL(flushedBd4.nCoordPos, 10000000LL);
    BOOST_CHECK_EQUAL(flushedBd4.Total(), 190000000LL);

    BOOST_REQUIRE(mgr.GetAccruedBreakdown(scrMn, liveBd));
    BOOST_CHECK_EQUAL(liveBd.nPassiveMn, 0);
    BOOST_CHECK_EQUAL(liveBd.nLlmq, 25000000LL);
    BOOST_CHECK_EQUAL(liveBd.nCoordPos, 0);

    // Verify getaccruedreward RPC exposes live "breakdown"
    UniValue addrParams(UniValue::VARR);
    addrParams.push_back(strMnAddr);
    UniValue rpcRes = InvokeLedgerRPC("getaccruedreward", addrParams);
    UniValue rpcBd = find_value(rpcRes, "breakdown");
    BOOST_REQUIRE(rpcBd.isObject());
    BOOST_CHECK_CLOSE(find_value(rpcBd, "llmq").get_real(), 0.25, 1e-6);
    BOOST_CHECK_CLOSE(find_value(rpcBd, "passiveMn").get_real(), 0.0, 1e-6);

    // 3. Ephemeral fMemoryOnly Commit + Undo + ReloadFromDiskIfDirty must preserve disk h4 state
    std::map<CScript, rewardledger::CRewardBreakdown> bdMap5;
    bdMap5[scrMn].nPassiveMn = 5000000LL;
    commitWithBreakdown(h5, h4, 5, {{scrMn, 5000000LL}}, rewardledger::CRewardFlushSelection(), &bdMap5, /*fMemOnly=*/true);
    BOOST_REQUIRE(mgr.GetAccruedBreakdown(scrMn, liveBd));
    BOOST_CHECK_EQUAL(liveBd.nPassiveMn, 5000000LL);
    BOOST_CHECK_EQUAL(liveBd.nLlmq, 25000000LL);
    BOOST_REQUIRE(mgr.UndoBlock(h5, h4, /*fMemoryOnly=*/true));
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h4);
    BOOST_REQUIRE(mgr.ReloadFromDiskIfDirty());
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h4);
    BOOST_REQUIRE(mgr.GetAccruedBreakdown(scrMn, liveBd));
    BOOST_CHECK_EQUAL(liveBd.nPassiveMn, 0);
    BOOST_CHECK_EQUAL(liveBd.nLlmq, 25000000LL);

    // 4. Real disk UndoBlock(h4 -> h3) erases flush breakdown at h4 and restores pre-flush live breakdown
    BOOST_REQUIRE(mgr.UndoBlock(h4, h3, /*fMemoryOnly=*/false));
    rewardledger::CRewardBreakdown erasedFlush;
    BOOST_CHECK(!mgr.GetFlushBreakdown(h4, scrMn, erasedFlush));
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h3);
    BOOST_REQUIRE(mgr.GetAccruedBreakdown(scrMn, liveBd));
    BOOST_CHECK_EQUAL(liveBd.nPassiveMn, 110000000LL);
    BOOST_CHECK_EQUAL(liveBd.nLlmq, 70000000LL);
    BOOST_CHECK_EQUAL(liveBd.nCoordPos, 10000000LL);

    // 5. Re-commit h4, advance to h5, then PruneUndos(h1..h4): permanent 'F' flush record at h4 MUST survive
    commitWithBreakdown(h4, h3, 4, {{scrMn, 25000000LL}}, sel4, &bdMap4);
    commitWithBreakdown(h5, h4, 5, {}, rewardledger::CRewardFlushSelection(), nullptr);
    BOOST_REQUIRE(mgr.PruneUndos({h1, h2, h3, h4}));
    rewardledger::CRewardBreakdown survivedFlush;
    BOOST_REQUIRE(mgr.GetFlushBreakdown(h4, scrMn, survivedFlush));
    BOOST_CHECK_EQUAL(survivedFlush.nPassiveMn, 110000000LL);
    BOOST_CHECK_EQUAL(survivedFlush.nLlmq, 70000000LL);
    BOOST_CHECK_EQUAL(survivedFlush.nCoordPos, 10000000LL);

    // 6. ApplyBackfill populates live & flush breakdowns on a legacy manager and validates tip + balance cap
    rewardledger::CRewardLedgerManager legacyMgr(1 << 20, true, true);
    auto commitLegacy = [&](const uint256& bh, const uint256& prevH, int height,
                            const std::vector<std::pair<CScript, CAmount>>& credits,
                            const rewardledger::CRewardFlushSelection& flushes) {
        CommitLedgerStep(legacyMgr, bh, prevH, height, credits, flushes);
    };
    commitLegacy(h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());
    commitLegacy(h2, h1, 2, {{scrMn, 110000000LL}}, rewardledger::CRewardFlushSelection());
    commitLegacy(h3, h2, 3, {{scrMn, 80000000LL}}, rewardledger::CRewardFlushSelection());
    commitLegacy(h4, h3, 4, {{scrMn, 25000000LL}}, sel4);

    // Mismatched tip hash is rejected
    BOOST_CHECK(!legacyMgr.ApplyBackfill(h3, {}, {}));

    rewardledger::CRewardBreakdown overshootBd;
    overshootBd.nLlmq = 999999999LL; // exceeds 25000000 balance -> dropped by ApplyBackfill invariant
    const CScript scrUnknown = MakeKeyScript(902);
    std::map<CScript, rewardledger::CRewardBreakdown> backfillLive;
    backfillLive[scrMn] = bdMap4[scrMn];
    backfillLive[scrUnknown] = overshootBd;

    std::vector<std::tuple<uint256, CScript, rewardledger::CRewardBreakdown>> backfillFlushed;
    backfillFlushed.emplace_back(h4, scrMn, flushedBd4);
    BOOST_REQUIRE(legacyMgr.ApplyBackfill(h4, backfillLive, backfillFlushed));
    BOOST_CHECK(legacyMgr.GetAttrTipBlockHash() == h4);

    rewardledger::CRewardBreakdown backfilledLive;
    BOOST_REQUIRE(legacyMgr.GetAccruedBreakdown(scrMn, backfilledLive));
    BOOST_CHECK_EQUAL(backfilledLive.nLlmq, 25000000LL);
    BOOST_CHECK(!legacyMgr.GetAccruedBreakdown(scrUnknown, backfilledLive));

    rewardledger::CRewardBreakdown backfilledFlush;
    BOOST_REQUIRE(legacyMgr.GetFlushBreakdown(h4, scrMn, backfilledFlush));
    BOOST_CHECK_EQUAL(backfilledFlush.nPassiveMn, 110000000LL);
    BOOST_CHECK_EQUAL(backfilledFlush.nLlmq, 70000000LL);
    BOOST_CHECK_EQUAL(backfilledFlush.nCoordPos, 10000000LL);
}

BOOST_AUTO_TEST_CASE(shared_mn_v3_rewarddb_split_conservation_and_breakdown)
{
    ScopedRewardChainParams regScope(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    const bool origPingInit = g_fAdamStateInitialized;
    const CAmount origMoneySupply = nMoneySupply;
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        bool origPing;
        CAmount origSupply;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            nMoneySupply = origSupply;
            g_fAdamStateInitialized = origPing;
            curReward = std::move(savedReward);
            curDip3 = std::move(savedDip3);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origBestBlock, deterministicMNManager, rewardLedgerManager,
              std::move(origDip3), std::move(origReward), origPingInit, origMoneySupply,
              vHashes, vIndices, vAddedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    g_fAdamStateInitialized = true;
    nMoneySupply = 0;

    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextBlkPos = 4096U;
    auto registerSyntheticBlockIndex = [&](CBlock& blk, int h, CBlockIndex* pParent) -> CBlockIndex* {
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 blkHash = blk.GetHash();
        vHashes.push_back(blkHash);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(blkHash, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos diskPos(0, nextBlkPos);
        BOOST_REQUIRE(WriteBlockToDisk(blk, diskPos));
        nextBlkPos = diskPos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
        pIdx->nFile = diskPos.nFile;
        pIdx->nDataPos = diskPos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vIndices.push_back(pIdx);
        return pIdx;
    };

    auto makeP2PKH = [](int seed) -> CScript {
        return GetScriptForDestination(GetAdamDeterministicKey(seed).GetPubKey().GetID());
    };
    auto makeP2SH = [](int seed) -> CScript {
        CScript redeem = CScript() << ToByteVector(GetAdamDeterministicKey(seed).GetPubKey()) << OP_CHECKSIG;
        return GetScriptForDestination(CScriptID(redeem));
    };
    auto makeP2WPKH = [](int seed) -> CScript {
        return GetScriptForDestination(WitnessV0KeyHash(GetAdamDeterministicKey(seed).GetPubKey().GetID()));
    };
    auto makeP2WSH = [](int seed) -> CScript {
        CScript witnessScript = CScript() << ToByteVector(GetAdamDeterministicKey(seed).GetPubKey()) << OP_CHECKSIG;
        return GetScriptForDestination(WitnessV0ScriptHash(witnessScript));
    };
    auto makeP2TR = [](int seed) -> CScript {
        CXOnlyPubKey xpk(GetAdamDeterministicKey(seed).GetPubKey());
        return GetScriptForDestination(WitnessV1Taproot(xpk));
    };

    const CScript opPayoutScript = makeP2PKH(90);
    std::vector<std::vector<dip3::CMasternodePayeeShare>> mnPayeeConfigs = {
        // MN 0 (Taproot, 5.01% operator reward -> non-divisible remainder guaranteed -> vPayees[0])
        {{makeP2PKH(30), 3334}, {makeP2WPKH(31), 3333}, {makeP2TR(32), 3333}},
        // MN 1 (Taproot): 5 payees at minimum 2000 bps each
        {{makeP2PKH(33), 2000}, {makeP2SH(34), 2000}, {makeP2WPKH(35), 2000}, {makeP2WSH(36), 2000}, {makeP2TR(37), 2000}},
        // MN 2 (Taproot): 3 payees 4000 / 3500 / 2500
        {{makeP2TR(38), 4000}, {makeP2WPKH(39), 3500}, {makeP2PKH(40), 2500}},
        // MN 3 (P2PKH v3): 3 payees 5000 / 3000 / 2000
        {{makeP2PKH(41), 5000}, {makeP2SH(42), 3000}, {makeP2TR(43), 2000}},
        // MN 4 (P2PKH v3): 2 payees 6000 / 4000
        {{makeP2WPKH(44), 6000}, {makeP2PKH(45), 4000}},
    };

    std::map<CPubKey, CBLSSecretKey> mapMnOpKeys;
    std::vector<uint256> vMnProTxHashes(5);
    while (pPrev->nHeight < 849) {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);

        if (h == 820) {
            for (int i = 0; i < 5; ++i) {
                CKey k = GetAdamDeterministicKey(i);
                const bool fTap = (i < 3);
                COutPoint colOut(uint256S("e100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
                COutPoint feeOut(uint256S("e200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));

                CPubKey ownerPubKey;
                CScript colScript;
                if (fTap) {
                    const CXOnlyPubKey internalPk(k.GetPubKey());
                    bool parity = false;
                    const CXOnlyPubKey q(internalPk.CreateTapTweak(nullptr, &parity));
                    std::vector<unsigned char> ownerRaw(33);
                    ownerRaw[0] = 0x02;
                    std::memcpy(ownerRaw.data() + 1, q.begin(), 32);
                    ownerPubKey = CPubKey(ownerRaw);
                    colScript = GetScriptForDestination(WitnessV1Taproot(q));
                } else {
                    ownerPubKey = k.GetPubKey();
                    colScript = GetScriptForDestination(ownerPubKey.GetID());
                }
                pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, colScript), 10, false, false), true);
                pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, colScript), 10, false, false), true);
                vAddedCoins.push_back(colOut);
                vAddedCoins.push_back(feeOut);

                CBLSSecretKey opSk;
                opSk.MakeNewKey();
                mapMnOpKeys[ownerPubKey] = opSk;

                CMutableTransaction mtx;
                mtx.vin.push_back(CTxIn(feeOut));
                dip3::CProRegTx ptx;
                ptx.nVersion = 3;
                ptx.collateralOutpoint = colOut;
                ptx.addr = LookupNumeric("192.168.70.10", 27900 + i);
                ptx.pubKeyOwner = ownerPubKey;
                ptx.blsPubKeyOperator = CBLSPubKey(opSk);
                BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
                ptx.keyIDVoting = ownerPubKey.GetID();
                ptx.nOperatorReward = (i == 0) ? 501 : 0;
                ptx.vPayees = mnPayeeConfigs[i];
                ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
                if (fTap) {
                    ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
                    BOOST_REQUIRE(k.SignTaprootKeyPath(dip3::ComputeProTxKeyPathSigHash(ptx.GetSignHash()), ptx.vchSig, nullptr));
                } else {
                    ptx.nAuthMode = dip3::PROTX_AUTH_ECDSA_P2PKH;
                    BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
                }
                mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
                const CTransaction txReg(mtx);
                vMnProTxHashes[i] = txReg.GetHash();
                blk.vtx.push_back(txReg);
            }
        } else if (h == 821) {
            const dip3::CDeterministicMNList prevList = deterministicMNManager->GetListForBlock(pPrev);
            const dip3::CDeterministicMN* dmn0 = prevList.GetMN(vMnProTxHashes[0]);
            BOOST_REQUIRE(dmn0 != nullptr);
            CMutableTransaction mtxServ;
            mtxServ.vin.push_back(CTxIn(COutPoint(uint256S("e300000000000000000000000000000000000000000000000000000000000000"), 0)));
            dip3::CProUpServTx pServ;
            pServ.nVersion = 1;
            pServ.proTxHash = dmn0->proTxHash;
            pServ.addr = LookupNumeric("192.168.70.10", 27900);
            pServ.scriptOperatorPayout = opPayoutScript;
            pServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ));
            BOOST_REQUIRE(pServ.blsSig.Sign(mapMnOpKeys.at(dmn0->state.pubKeyOwner), pServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
            mtxServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, pServ)));
            blk.vtx.push_back(CTransaction(mtxServ));
        }

        CBlockIndex* pIdx = registerSyntheticBlockIndex(blk, h, pPrev);
        pIdx->SetNewStakeModifier(blk.GetHash());
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE_MESSAGE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false), st.GetRejectReason());
        const uint256 prevL = (h > 1) ? pPrev->GetBlockHash() : uint256();
        CommitLedgerStep(*rewardLedgerManager, pIdx->GetBlockHash(), prevL, h, {}, rewardledger::CRewardFlushSelection());
        pPrev = pIdx;
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 20; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };
    auto makeQsig = [&](const uint256& blockHash, const llmq::CQuorum& q, const std::vector<size_t>& signerIndices) -> llmq::CQuorumSignature {
        llmq::CQuorumSignature qsig;
        qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        const std::string& dst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        std::vector<CBLSSignature> vSigs;
        for (size_t idx : signerIndices) {
            const CBLSSecretKey& opSk = mapMnOpKeys.at(q.members[idx].pubKeyMasternode);
            CBLSSignature sig;
            BOOST_REQUIRE(sig.Sign(opSk, blockHash, dst));
            vSigs.push_back(sig);
            qsig.nSignerMask |= static_cast<uint16_t>(1u << idx);
        }
        qsig.nAggMask = qsig.nSignerMask;
        qsig.aggSig = CBLSSignature::Aggregate(vSigs);
        return qsig;
    };
    auto buildSolvedCommittee = [&](CBlockIndex* pParent, int nHeight, const uint256& seed,
                                    const std::vector<CPubKey>& vMiners,
                                    std::vector<std::vector<unsigned char>>& vSolsOut,
                                    std::vector<CPubKey>& vSolvedOut) {
        vSolsOut.assign(vMiners.size(), {});
        vSolvedOut.clear();
        for (size_t seat = 0; seat < vMiners.size(); ++seat) {
            const CPubKey& seatPk = vMiners[seat];
            auto itMap = mapMnOpKeys.find(seatPk);
            const bool fDip3 = (itMap != mapMnOpKeys.end());
            CKey seatKey;
            if (!fDip3) {
                seatKey = findDetKey(seatPk);
                BOOST_REQUIRE(seatKey.IsValid());
            }
            const CBLSSecretKey blsSk = fDip3 ? itMap->second : DeriveBLSFromCKey(seatKey);
            const uint32_t nNonce = 2000 + static_cast<uint32_t>(nHeight * 20 + seat);
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << seed << seatPk << nNonce;
            int a1 = -1, a2 = -1, a3 = -1;
            GetAdam3PermutationAlgos(pParent->GetBlockHash(), seatPk, a1, a2, a3);
            const int i_factor = static_cast<int>(seat) + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(a3, reinterpret_cast<const unsigned char*>(&ssIn[0]), reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(fDip3 ? SignBLSOperatorOnly(pHash, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL))
                                : SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            vSolsOut[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            vSolvedOut.push_back(seatPk);
        }
    };

    {
        const llmq::CQuorum q849 = llmq::GetActiveQuorum(849, pPrev->pprev, nullptr);
        LOCK(cs_quorum_sigs);
        for (size_t i = 0; i < q849.members.size(); ++i) {
            std::vector<unsigned char> s;
            BOOST_REQUIRE(SignBLSOperatorOnly(pPrev->GetBlockHash(), mapMnOpKeys.at(q849.members[i].pubKeyMasternode), s, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            mapQuorumBlockSigs[pPrev->GetBlockHash()][q849.members[i].collateralOutpoint] = s;
        }
    }

    auto addExpectedSplit = [&](const dip3::CDeterministicMN* dmn, CAmount nTotal,
                                std::map<CScript, CAmount>& mapExpAmt,
                                std::map<CScript, rewardledger::CRewardBreakdown>& mapExpBd,
                                int streamKind) {
        BOOST_REQUIRE(dmn != nullptr);
        BOOST_REQUIRE(!dmn->state.vPayees.empty());
        CAmount nOwnerAmt = nTotal;
        auto creditScript = [&](const CScript& spk, CAmount amt) {
            if (amt <= 0) return;
            mapExpAmt[spk] += amt;
            if (streamKind == 0) mapExpBd[spk].nPassiveMn += amt;
            else if (streamKind == 1) mapExpBd[spk].nLlmq += amt;
            else mapExpBd[spk].nCoordPos += amt;
        };
        if (dmn->state.nOperatorReward > 0 && !dmn->state.scriptOperatorPayout.empty()) {
            const CAmount nOpAmt = static_cast<CAmount>((static_cast<unsigned __int128>(nTotal) * dmn->state.nOperatorReward) / dip3::SHARED_MN_TOTAL_BPS);
            nOwnerAmt = nTotal - nOpAmt;
            creditScript(dmn->state.scriptOperatorPayout, nOpAmt);
        }
        std::vector<CAmount> amts(dmn->state.vPayees.size(), 0);
        CAmount sumDist = 0;
        for (size_t i = 0; i < dmn->state.vPayees.size(); ++i) {
            amts[i] = static_cast<CAmount>((static_cast<unsigned __int128>(nOwnerAmt) * dmn->state.vPayees[i].nShareBps) / dip3::SHARED_MN_TOTAL_BPS);
            sumDist += amts[i];
        }
        amts[0] += (nOwnerAmt - sumDist);
        CAmount sumCheck = (nTotal - nOwnerAmt);
        for (size_t i = 0; i < dmn->state.vPayees.size(); ++i) {
            creditScript(dmn->state.vPayees[i].scriptPubKey, amts[i]);
            sumCheck += amts[i];
        }
        BOOST_CHECK_EQUAL(sumCheck, nTotal);
    };

    const dip3::CDeterministicMNList activeList849 = deterministicMNManager->GetListForBlock(pPrev);

    // 1. PoW Block at h = 850: Passive MN + LLMQ shared v3 splits + 128-bit conservation in rewarddb
    std::map<CScript, CAmount> mapExpPow;
    std::map<CScript, rewardledger::CRewardBreakdown> mapExpPowBd;
    CBlockIndex* pIdx850 = nullptr;
    {
        const int h = 850;
        const llmq::CQuorum q849 = llmq::GetActiveQuorum(849, pPrev->pprev, nullptr);
        const llmq::CQuorumSignature qsig849 = makeQsig(pPrev->GetBlockHash(), q849, {0, 1, 2, 3, 4});
        const uint256 seed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners, coord, h, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSols;
        std::vector<CPubKey> vSolved;
        buildSolvedCommittee(pPrev, h, seed, vMiners, vSols, vSolved);

        const CScript producerScript = GetScriptForDestination(coord.GetID());
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, producerScript));
        FillBlockPayee(cb, pPrev, false, &vSolved, &coord, &qsig849);

        // #17 check: PoW Coordinator Shared MN v3 (co-owners + operator reward) splits the 20% producer reward across all payees
        {
            const dip3::CDeterministicMN* powCoordDmn = activeList849.GetMNByOwner(coord);
            BOOST_REQUIRE(powCoordDmn != nullptr);
            BOOST_REQUIRE_GT(powCoordDmn->state.vPayees.size(), 1U);
            const CAmount nValPow = CMasternode::GetBlockValue(h);
            const CAmount nNetPow = nValPow - GetBlockBaseTreasurySplit(h);
            const CAmount nExpProducer20 = (nNetPow * 20) / 100;
            std::map<CScript, CAmount> mapExpCoordOut;
            CAmount nOwnerCoordAmt = nExpProducer20;
            if (powCoordDmn->state.nOperatorReward > 0 && !powCoordDmn->state.scriptOperatorPayout.empty()) {
                const CAmount nOp = static_cast<CAmount>(
                    (static_cast<unsigned __int128>(nExpProducer20) * powCoordDmn->state.nOperatorReward) / dip3::SHARED_MN_TOTAL_BPS);
                mapExpCoordOut[powCoordDmn->state.scriptOperatorPayout] += nOp;
                nOwnerCoordAmt -= nOp;
            }
            CAmount sumDist = 0;
            std::vector<CAmount> payeeAmts(powCoordDmn->state.vPayees.size(), 0);
            for (size_t pi = 0; pi < powCoordDmn->state.vPayees.size(); ++pi) {
                payeeAmts[pi] = static_cast<CAmount>(
                    (static_cast<unsigned __int128>(nOwnerCoordAmt) * powCoordDmn->state.vPayees[pi].nShareBps) / dip3::SHARED_MN_TOTAL_BPS);
                sumDist += payeeAmts[pi];
            }
            payeeAmts[0] += (nOwnerCoordAmt - sumDist);
            for (size_t pi = 0; pi < powCoordDmn->state.vPayees.size(); ++pi) {
                mapExpCoordOut[powCoordDmn->state.vPayees[pi].scriptPubKey] += payeeAmts[pi];
            }
            BOOST_REQUIRE_GE(cb.vout.size(), mapExpCoordOut.size());
            CAmount sumLeadOut = 0;
            for (size_t oi = 0; oi < mapExpCoordOut.size(); ++oi) {
                BOOST_CHECK_EQUAL(cb.vout[oi].nValue, mapExpCoordOut.at(cb.vout[oi].scriptPubKey));
                sumLeadOut += cb.vout[oi].nValue;
            }
            BOOST_CHECK_EQUAL(sumLeadOut, nExpProducer20);
        }

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        blk.vAdamMiners = vMiners;
        blk.vAdamSolutions = vSols;
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        blk.fChecked = true;
        BOOST_CHECK(IsBlockPayeeValid(blk, h, pcoinsTip));

        CModelDBlockAccounting acctPow;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acctPow, rewardLedgerManager.get(), true));

        pIdx850 = registerSyntheticBlockIndex(blk, h, pPrev);
        CValidationState stCon;
        BOOST_REQUIRE_MESSAGE(ConnectBlock(blk, stCon, pIdx850, *pcoinsTip, false, true), stCon.GetRejectReason());
        chainActive.SetTip(pIdx850);

        const CAmount nVal850 = CMasternode::GetBlockValue(h);
        const CAmount nTreas850 = GetBlockBaseTreasurySplit(h);
        const CAmount nNet850 = nVal850 - nTreas850;
        const CAmount nPassiveAmt = (nNet850 * 10) / 100;
        const CAmount nLlmqPool = ((nNet850 * 35) / 100 * 5) / 25;

        std::vector<std::pair<COutPoint, CPubKey>> vSortedMns;
        for (const auto& kv : activeList849.mapMNs) {
            vSortedMns.emplace_back(kv.second.collateralOutpoint, kv.second.state.pubKeyOwner);
        }
        std::sort(vSortedMns.begin(), vSortedMns.end());
        addExpectedSplit(activeList849.GetMNByOwner(vSortedMns[seed.GetUint64(0) % vSortedMns.size()].second), nPassiveAmt, mapExpPow, mapExpPowBd, 0);

        const CAmount perSigner = nLlmqPool / 5;
        const CAmount signerRem = nLlmqPool % 5;
        for (size_t qi = 0; qi < q849.members.size(); ++qi) {
            addExpectedSplit(activeList849.GetMNByOwner(q849.members[qi].pubKeyMasternode), perSigner + (qi == 0 ? signerRem : 0), mapExpPow, mapExpPowBd, 1);
        }

        BOOST_CHECK_GT(mapExpPow[opPayoutScript], 0);
        CAmount sumExpectedPow = 0;
        for (const auto& kv : mapExpPow) {
            sumExpectedPow += kv.second;
            rewardledger::CAccruedRewardEntry entry;
            BOOST_REQUIRE(rewardLedgerManager->GetEntry(kv.first, entry));
            BOOST_CHECK_EQUAL(entry.nBalance, kv.second);
            rewardledger::CRewardBreakdown gotBd;
            BOOST_REQUIRE(rewardLedgerManager->GetAccruedBreakdown(kv.first, gotBd));
            BOOST_CHECK_EQUAL(gotBd.nPassiveMn, mapExpPowBd[kv.first].nPassiveMn);
            BOOST_CHECK_EQUAL(gotBd.nLlmq, mapExpPowBd[kv.first].nLlmq);
            BOOST_CHECK_EQUAL(gotBd.nCoordPos, 0);
            BOOST_CHECK_EQUAL(gotBd.Total(), kv.second);
        }
        BOOST_CHECK_EQUAL(sumExpectedPow, nPassiveAmt + nLlmqPool);
        BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), acctPow.nTotalDeferredCredits);
    }

    // 2. PoS Block at h = 851: exercises all 3 Model D streams (Passive MN + LLMQ + PoS Coordinator)
    {
        const int hPos = 851;
        const llmq::CQuorum q850 = llmq::GetActiveQuorum(850, pIdx850->pprev, nullptr);
        const llmq::CQuorumSignature qsig850 = makeQsig(pIdx850->GetBlockHash(), q850, {0, 1, 2, 3, 4});
        const uint256 seedPos = GetAdamSeed(pIdx850);
        std::vector<CPubKey> vMinersPos;
        CPubKey coordPos;
        BOOST_REQUIRE(SelectAdamNodes(seedPos, Params().GetConsensus(), vMinersPos, coordPos, hPos, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSolsPos;
        std::vector<CPubKey> vSolvedPos;
        buildSolvedCommittee(pIdx850, hPos, seedPos, vMinersPos, vSolsPos, vSolvedPos);

        CKey stakerKey;
        stakerKey.MakeNewKey(true);
        const CScript stakerScript = GetScriptForDestination(stakerKey.GetPubKey().GetID());
        const COutPoint stakeOut(uint256S("e900000000000000000000000000000000000000000000000000000000000000"), 0);
        const CAmount nStakeIn = 1000 * COIN;
        pcoinsTip->AddCoin(stakeOut, Coin(CTxOut(nStakeIn, stakerScript), 800, false, false), true);
        vAddedCoins.push_back(stakeOut);

        const CAmount nValPos = CMasternode::GetBlockValue(hPos);
        CMutableTransaction cbPos;
        cbPos.vin.push_back(CTxIn(COutPoint(), CScript() << hPos << OP_0));
        cbPos.vout.push_back(CTxOut(0, CScript()));

        CMutableTransaction csPos;
        csPos.vin.push_back(CTxIn(stakeOut));
        csPos.vout.push_back(CTxOut(0, CScript()));
        const CAmount nCreditSplit = nStakeIn + nValPos;
        csPos.vout.push_back(CTxOut(nCreditSplit / 2, stakerScript));
        csPos.vout.push_back(CTxOut(nCreditSplit - (nCreditSplit / 2), stakerScript));
        FillBlockPayee(csPos, pIdx850, true, &vSolvedPos, &coordPos, &qsig850);

        CBlock blkPos;
        blkPos.nVersion = 12;
        blkPos.hashPrevBlock = pIdx850->GetBlockHash();
        blkPos.nTime = pIdx850->nTime + 30;
        blkPos.nBits = 0x207fffff;
        blkPos.vAdamMiners = vMinersPos;
        blkPos.vAdamSolutions = vSolsPos;
        blkPos.vtx.push_back(cbPos);
        blkPos.vtx.push_back(csPos);
        blkPos.hashMerkleRoot = BlockMerkleRoot(blkPos);

        BOOST_REQUIRE(IsBlockPayeeValid(blkPos, hPos, pcoinsTip));
        CModelDBlockAccounting acctPos;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkPos, hPos, pIdx850, pcoinsTip, acctPos, rewardLedgerManager.get(), true));

        const dip3::CDeterministicMNList list850 = deterministicMNManager->GetListForBlock(pIdx850);
        const dip3::CDeterministicMN* coordDmn = list850.GetMNByOwner(coordPos);
        BOOST_REQUIRE(coordDmn != nullptr);
        const CAmount nNetPos = nValPos - GetBlockBaseTreasurySplit(hPos);
        const CAmount nPassivePos = (nNetPos * 10) / 100;
        const CAmount nLlmqPos = ((nNetPos * 35) / 100 * 5) / 25;
        const CAmount nCoordPosAmt = (nNetPos * 3) / 100;

        std::map<CScript, CAmount> mapExpPosStep;
        std::map<CScript, rewardledger::CRewardBreakdown> mapExpPosStepBd;
        std::vector<std::pair<COutPoint, CPubKey>> vSorted850;
        for (const auto& kv : list850.mapMNs) {
            vSorted850.emplace_back(kv.second.collateralOutpoint, kv.second.state.pubKeyOwner);
        }
        std::sort(vSorted850.begin(), vSorted850.end());
        addExpectedSplit(list850.GetMNByOwner(vSorted850[seedPos.GetUint64(0) % vSorted850.size()].second), nPassivePos, mapExpPosStep, mapExpPosStepBd, 0);
        for (size_t qi = 0; qi < q850.members.size(); ++qi) {
            const CAmount memAmt = (nLlmqPos / 5) + (qi == 0 ? (nLlmqPos % 5) : 0);
            addExpectedSplit(list850.GetMNByOwner(q850.members[qi].pubKeyMasternode), memAmt, mapExpPosStep, mapExpPosStepBd, 1);
        }
        addExpectedSplit(coordDmn, nCoordPosAmt, mapExpPosStep, mapExpPosStepBd, 2);

        const uint256 hPosHash = blkPos.GetHash();
        rewardledger::CRewardLedgerDiff diffPos;
        std::string strErr;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(hPosHash, pIdx850->GetBlockHash(), hPos,
                                              acctPos.vCreditedPayments, acctPos.flushes,
                                              diffPos, &strErr, &acctPos.mapCreditBreakdowns),
            strErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diffPos, false, false));

        for (const auto& share : coordDmn->state.vPayees) {
            rewardledger::CRewardBreakdown gotBd;
            BOOST_REQUIRE(rewardLedgerManager->GetAccruedBreakdown(share.scriptPubKey, gotBd));
            const CAmount expTotal = mapExpPow[share.scriptPubKey] + mapExpPosStep[share.scriptPubKey];
            rewardledger::CAccruedRewardEntry entry;
            BOOST_REQUIRE(rewardLedgerManager->GetEntry(share.scriptPubKey, entry));
            BOOST_CHECK_EQUAL(entry.nBalance, expTotal);
            BOOST_CHECK_EQUAL(gotBd.nCoordPos, mapExpPosStepBd[share.scriptPubKey].nCoordPos);
            BOOST_CHECK_GT(gotBd.nCoordPos, 0);
            BOOST_CHECK_EQUAL(gotBd.Total(), expTotal);
        }

        BOOST_REQUIRE(rewardLedgerManager->UndoBlock(hPosHash, pIdx850->GetBlockHash(), false));
        for (const auto& kv : mapExpPow) {
            rewardledger::CRewardBreakdown gotBd;
            BOOST_REQUIRE(rewardLedgerManager->GetAccruedBreakdown(kv.first, gotBd));
            BOOST_CHECK_EQUAL(gotBd.nCoordPos, 0);
            rewardledger::CAccruedRewardEntry entry;
            BOOST_REQUIRE(rewardLedgerManager->GetEntry(kv.first, entry));
            BOOST_CHECK_EQUAL(entry.nBalance, kv.second);
        }
    }

    // 3. DisconnectBlock (850 -> 849) cleanly restores rewarddb & breakdowns back to zero
    BOOST_REQUIRE(DisconnectBlocks(1));
    BOOST_REQUIRE_EQUAL(chainActive.Height(), 849);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), 0);

    // 4. Overlapping rewarddb flush to Shared MN vPayees[0] during PoW Coordinator split
    //    must remain separate (not merged into vout[0]) and still pass IsBlockPayeeValid.
    {
        const int h = 850;
        const llmq::CQuorum q849 = llmq::GetActiveQuorum(849, pPrev->pprev, nullptr);
        const llmq::CQuorumSignature qsig849 = makeQsig(pPrev->GetBlockHash(), q849, {0, 1, 2, 3, 4});
        const uint256 seed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners, coord, h, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSols;
        std::vector<CPubKey> vSolved;
        buildSolvedCommittee(pPrev, h, seed, vMiners, vSols, vSolved);

        const dip3::CDeterministicMN* coordDmn = activeList849.GetMNByOwner(coord);
        BOOST_REQUIRE(coordDmn != nullptr && coordDmn->state.vPayees.size() > 1);
        const CScript overlapScript = coordDmn->state.vPayees[0].scriptPubKey;
        const CAmount nThresh = rewardledger::GetRewardFlushThreshold(h);
        const CAmount nFlushAmt = nThresh + COIN;

        // Seed rewardLedgerManager with an accrued balance >= threshold on overlapScript at h-1 state
        const uint256 prevLedgerTip = rewardLedgerManager->GetTipBlockHash();
        const uint256 synSeedHash = uint256S("f800000000000000000000000000000000000000000000000000000000000000");
        rewardledger::CRewardLedgerDiff seedDiff;
        std::string seedErr;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(synSeedHash, prevLedgerTip, pPrev->nHeight,
                                              {{overlapScript, nFlushAmt}}, rewardledger::CRewardFlushSelection(),
                                              seedDiff, &seedErr),
            seedErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(seedDiff, false, false));

        CMutableTransaction cbFlush;
        cbFlush.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cbFlush.vout.push_back(CTxOut(0, GetScriptForDestination(coord.GetID())));
        FillBlockPayee(cbFlush, pPrev, false, &vSolved, &coord, &qsig849);

        CBlock blkFlush;
        blkFlush.nVersion = 12;
        blkFlush.hashPrevBlock = pPrev->GetBlockHash();
        blkFlush.nTime = pPrev->nTime + 30;
        blkFlush.nBits = 0x207fffff;
        blkFlush.nNonce = static_cast<uint32_t>(h);
        blkFlush.vAdamMiners = vMiners;
        blkFlush.vAdamSolutions = vSols;
        blkFlush.vtx.push_back(cbFlush);
        blkFlush.hashMerkleRoot = BlockMerkleRoot(blkFlush);

        // Verify the flush stayed a separate output (did NOT merge into vout[0]) and validation passes
        int overlapMatches = 0;
        for (const CTxOut& out : blkFlush.vtx[0].vout) {
            if (out.scriptPubKey == overlapScript && out.nValue == nFlushAmt) {
                ++overlapMatches;
            }
        }
        BOOST_CHECK_EQUAL(overlapMatches, 1);
        BOOST_CHECK(IsBlockPayeeValid(blkFlush, h, pcoinsTip));
        BOOST_REQUIRE(rewardLedgerManager->UndoBlock(synSeedHash, prevLedgerTip, false));
    }
}

BOOST_AUTO_TEST_CASE(reward_ledger_attr_tip_requires_aligned_breakdown)
{
    ScopedRewardChainParams chainScope(CBaseChainParams::REGTEST);
    rewardledger::CRewardLedgerManager mgr(1 << 20, true, true);

    const CScript scrMn = MakeKeyScript(910);
    const uint256 h1 = MakeSyntheticHash(101, 1);
    const uint256 h2 = MakeSyntheticHash(102, 2);
    const uint256 h3 = MakeSyntheticHash(103, 3);

    // Block 1 (empty credits) advances attr_tip to h1
    CommitLedgerStep(mgr, h1, uint256(), 1, {}, rewardledger::CRewardFlushSelection());
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h1);

    // Block 2 (non-empty credits with nullptr breakdown) must NOT advance attr_tip beyond h1
    CommitLedgerStep(mgr, h2, h1, 2, {{scrMn, 50000000LL}}, rewardledger::CRewardFlushSelection());
    BOOST_CHECK(mgr.GetTipBlockHash() == h2);
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h1);

    // Block 3 with valid breakdown while attr_tip != h2 must still NOT mask BackfillRewardBreakdownHistory
    std::map<CScript, rewardledger::CRewardBreakdown> bdMap3;
    bdMap3[scrMn].nPassiveMn = 50000000LL;
    rewardledger::CRewardLedgerDiff diff3;
    std::string strErr;
    BOOST_REQUIRE_MESSAGE(
        mgr.PrepareBlock(h3, h2, 3, {{scrMn, 50000000LL}}, rewardledger::CRewardFlushSelection(), diff3, &strErr, &bdMap3),
        strErr);
    BOOST_CHECK(!diff3.fAdvanceAttrTip);
    BOOST_REQUIRE(mgr.CommitBlock(diff3, false, false));
    BOOST_CHECK(mgr.GetTipBlockHash() == h3);
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h1);

    // Full backfill advances attr_tip to h3
    rewardledger::CRewardBreakdown fullBd;
    fullBd.nPassiveMn = 100000000LL;
    BOOST_REQUIRE(mgr.ApplyBackfill(h3, {{scrMn, fullBd}}, {}));
    BOOST_CHECK(mgr.GetAttrTipBlockHash() == h3);
}

BOOST_AUTO_TEST_CASE(reward_ledger_backfill_exact_simulation_test)
{
    ScopedRewardChainParams chainScope(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    const bool origPingInit = g_fAdamStateInitialized;
    const CAmount origMoneySupply = nMoneySupply;
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        bool origPing;
        CAmount origSupply;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            nMoneySupply = origSupply;
            g_fAdamStateInitialized = origPing;
            curReward = std::move(savedReward);
            curDip3 = std::move(savedDip3);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origBestBlock, deterministicMNManager, rewardLedgerManager,
              std::move(origDip3), std::move(origReward), origPingInit, origMoneySupply,
              vHashes, vIndices, vAddedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    g_fAdamStateInitialized = true;
    nMoneySupply = 0;

    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextBlkPos = 131072U;
    std::vector<CBlock> vChainBlocks;
    std::vector<CBlockIndex*> vChainIndices;

    auto registerSyntheticBlockIndex = [&](CBlock& blk, int h, CBlockIndex* pParent) -> CBlockIndex* {
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 blkHash = blk.GetHash();
        vHashes.push_back(blkHash);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(blkHash, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos diskPos(0, nextBlkPos);
        BOOST_REQUIRE(WriteBlockToDisk(blk, diskPos));
        nextBlkPos = diskPos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
        pIdx->nFile = diskPos.nFile;
        pIdx->nDataPos = diskPos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vIndices.push_back(pIdx);
        vChainBlocks.push_back(blk);
        vChainIndices.push_back(pIdx);
        return pIdx;
    };

    llmq::ClearQuorumCache();
    InitializeAdamMinerRegCache(true);

    std::map<CPubKey, CBLSSecretKey> mapMnOpKeys;
    while (pPrev->nHeight < 849) {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        if (h >= 822) {
            llmq::CQuorumSignature qsigStub;
            qsigStub.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            qsigStub.nSignerMask = 0x0F;
            qsigStub.nAggMask = 0x0F;
            BOOST_REQUIRE(qsigStub.aggSig.Sign(mapMnOpKeys.begin()->second, pPrev->GetBlockHash(), GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            cb.vout.push_back(CTxOut(0, llmq::BuildLlmqReceiptScript(qsigStub)));
        }
        blk.vtx.push_back(cb);

        if (h == 820) {
            for (int i = 0; i < 5; ++i) {
                CKey k = GetAdamDeterministicKey(i);
                CPubKey pk = k.GetPubKey();
                COutPoint colOut(uint256S("e100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
                COutPoint feeOut(uint256S("e200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
                CScript payoutScript = GetScriptForDestination(pk.GetID());
                pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, payoutScript), 10, false, false), true);
                pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, payoutScript), 10, false, false), true);
                vAddedCoins.push_back(colOut);
                vAddedCoins.push_back(feeOut);

                CBLSSecretKey opSk;
                opSk.MakeNewKey();
                mapMnOpKeys[pk] = opSk;

                CMutableTransaction mtx;
                mtx.vin.push_back(CTxIn(feeOut));
                dip3::CProRegTx ptx;
                ptx.nVersion = 2;
                ptx.collateralOutpoint = colOut;
                ptx.addr = LookupNumeric("192.168.70.10", 27900 + i);
                ptx.pubKeyOwner = pk;
                ptx.blsPubKeyOperator = CBLSPubKey(opSk);
                BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
                ptx.keyIDVoting = pk.GetID();
                ptx.nOperatorReward = 0;
                ptx.scriptPayout = payoutScript;
                ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
                BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
                mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
                blk.vtx.push_back(CTransaction(mtx));
            }
        }

        CBlockIndex* pIdx = registerSyntheticBlockIndex(blk, h, pPrev);
        pIdx->SetNewStakeModifier(blk.GetHash());
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        CModelDBlockAccounting acctPre;
        std::string strPreErr;
        BOOST_REQUIRE_MESSAGE(
            ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acctPre, rewardLedgerManager.get(), true, &strPreErr, /*fSkipLlmqSigVerify=*/true),
            strPreErr);
        rewardledger::CRewardLedgerDiff diffPre;
        const uint256 prevL = (h > 1) ? pPrev->GetBlockHash() : uint256();
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(pIdx->GetBlockHash(), prevL, h,
                                              acctPre.vCreditedPayments, acctPre.flushes, diffPre, &strPreErr,
                                              &acctPre.mapCreditBreakdowns),
            strPreErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diffPre, false, false));
        pPrev = pIdx;
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 20; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };
    auto makeQsig = [&](const uint256& blockHash, const llmq::CQuorum& q) -> llmq::CQuorumSignature {
        llmq::CQuorumSignature qsig;
        qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        const std::string& dst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        std::vector<CBLSSignature> vSigs;
        for (size_t idx = 0; idx < 4 && idx < q.members.size(); ++idx) {
            const CBLSSecretKey& opSk = mapMnOpKeys.at(q.members[idx].pubKeyMasternode);
            CBLSSignature sig;
            BOOST_REQUIRE(sig.Sign(opSk, blockHash, dst));
            vSigs.push_back(sig);
            qsig.nSignerMask |= static_cast<uint16_t>(1u << idx);
        }
        qsig.nAggMask = qsig.nSignerMask;
        qsig.aggSig = CBLSSignature::Aggregate(vSigs);
        return qsig;
    };
    auto buildSolvedCommittee = [&](CBlockIndex* pParent, int nHeight, const uint256& seed,
                                    const std::vector<CPubKey>& vMiners,
                                    std::vector<std::vector<unsigned char>>& vSolsOut,
                                    std::vector<CPubKey>& vSolvedOut) {
        vSolsOut.assign(vMiners.size(), {});
        vSolvedOut.clear();
        for (size_t seat = 0; seat < vMiners.size(); ++seat) {
            const CPubKey& seatPk = vMiners[seat];
            CKey seatKey = findDetKey(seatPk);
            BOOST_REQUIRE(seatKey.IsValid());
            auto itMap = mapMnOpKeys.find(seatPk);
            const bool fDip3 = (itMap != mapMnOpKeys.end());
            CBLSSecretKey blsSk = fDip3 ? itMap->second : DeriveBLSFromCKey(seatKey);
            const uint32_t nNonce = 2000 + static_cast<uint32_t>(nHeight * 20 + seat);
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << seed << seatPk << nNonce;
            int a1 = -1, a2 = -1, a3 = -1;
            GetAdam3PermutationAlgos(pParent->GetBlockHash(), seatPk, a1, a2, a3);
            const int i_factor = static_cast<int>(seat) + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(a3, reinterpret_cast<const unsigned char*>(&ssIn[0]), reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(fDip3 ? SignBLSOperatorOnly(pHash, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL))
                                : SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            vSolsOut[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            vSolvedOut.push_back(seatPk);
        }
    };

    // Track flushes seen during authoritative ConnectBlock run on heights 850..875
    struct FlushedExpectation {
        uint256 blkHash;
        CScript script;
        rewardledger::CRewardBreakdown bd;
    };
    std::vector<FlushedExpectation> vExpectedFlushed;

    for (int h = 850; h <= 875; ++h) {
        dip3::CDeterministicMNListCPtr prevPrevList =
            (pPrev->pprev && pPrev->pprev->nHeight > 0 && deterministicMNManager->HasListForBlock(pPrev->pprev->GetBlockHash()))
                ? deterministicMNManager->GetListForBlockPtr(pPrev->pprev)
                : nullptr;
        llmq::CQuorumSignature qsigPrev;
        const llmq::CQuorumSignature* pQsigPrev = nullptr;
        if (prevPrevList && prevPrevList->GetValidMNsCount() >= 5) {
            const llmq::CQuorum qPrev = llmq::GetActiveQuorum(h - 1, pPrev->pprev, nullptr);
            qsigPrev = makeQsig(pPrev->GetBlockHash(), qPrev);
            pQsigPrev = &qsigPrev;
        }
        const uint256 seed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners, coord, h, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSols;
        std::vector<CPubKey> vSolved;
        buildSolvedCommittee(pPrev, h, seed, vMiners, vSols, vSolved);

        const CScript producerScript = GetScriptForDestination(coord.GetID());
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, producerScript));
        FillBlockPayee(cb, pPrev, false, &vSolved, &coord, pQsigPrev);

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        blk.vAdamMiners = vMiners;
        blk.vAdamSolutions = vSols;
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        blk.fChecked = true;

        rewardledger::CRewardFlushSelection flBefore;
        rewardLedgerManager->SelectFlushesForHeight(h, flBefore);
        std::map<CScript, rewardledger::CRewardBreakdown> preFlushBds;
        for (const auto& fl : flBefore.vFlushes) {
            rewardledger::CRewardBreakdown bd;
            if (rewardLedgerManager->GetAccruedBreakdown(fl.first, bd)) {
                preFlushBds.emplace(fl.first, bd);
            }
        }

        CBlockIndex* pIdx = registerSyntheticBlockIndex(blk, h, pPrev);
        CValidationState stCon;
        BOOST_REQUIRE_MESSAGE(ConnectBlock(blk, stCon, pIdx, *pcoinsTip, false, true), stCon.GetRejectReason());
        chainActive.SetTip(pIdx);
        pPrev = pIdx;

        for (const auto& fl : flBefore.vFlushes) {
            rewardledger::CRewardBreakdown gotFl;
            if (rewardLedgerManager->GetFlushBreakdown(pIdx->GetBlockHash(), fl.first, gotFl)) {
                BOOST_CHECK(gotFl == preFlushBds[fl.first]);
                vExpectedFlushed.push_back({pIdx->GetBlockHash(), fl.first, gotFl});
            }
        }
    }
    BOOST_REQUIRE(!vExpectedFlushed.empty());

    // Snapshot authoritative live entries and breakdowns from ConnectBlock run
    std::map<CScript, rewardledger::CAccruedRewardEntry> expEntries;
    std::map<CScript, rewardledger::CRewardBreakdown> expLiveBds;
    rewardLedgerManager->ForEachEntry([&](const CScript& s, const rewardledger::CAccruedRewardEntry& e) {
        expEntries.emplace(s, e);
        rewardledger::CRewardBreakdown bd;
        if (rewardLedgerManager->GetAccruedBreakdown(s, bd)) {
            expLiveBds.emplace(s, bd);
        }
    });
    BOOST_REQUIRE(!expLiveBds.empty());

    // Simulate upgraded DB carrying consensus reward entries up to tip 875 WITHOUT attribution history (nullptr breakdowns),
    // then run BackfillRewardBreakdownHistory() and verify bit-identical restoration of live & flushed breakdowns.
    std::unique_ptr<rewardledger::CRewardLedgerManager> staleAttrMgr(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    for (size_t i = 0; i < vChainBlocks.size(); ++i) {
        const CBlock& blk = vChainBlocks[i];
        const CBlockIndex* pIdx = vChainIndices[i];
        const int h = pIdx->nHeight;
        CModelDBlockAccounting acct;
        std::string err;
        BOOST_REQUIRE_MESSAGE(
            ComputeBlockRewardLedgerAccounting(blk, h, pIdx->pprev, pcoinsTip, acct, staleAttrMgr.get(), true, &err, /*fSkipLlmqSigVerify=*/true),
            err);
        rewardledger::CRewardLedgerDiff diff;
        BOOST_REQUIRE_MESSAGE(
            staleAttrMgr->PrepareBlock(pIdx->GetBlockHash(), pIdx->pprev->GetBlockHash(), h,
                                       acct.vCreditedPayments, acct.flushes, diff, &err, nullptr),
            err);
        BOOST_REQUIRE(staleAttrMgr->CommitBlock(diff, false, false));
    }
    BOOST_REQUIRE(staleAttrMgr->GetTipBlockHash() == pPrev->GetBlockHash());
    BOOST_REQUIRE(staleAttrMgr->GetAttrTipBlockHash() != pPrev->GetBlockHash());

    rewardLedgerManager.swap(staleAttrMgr);
    BackfillRewardBreakdownHistory();

    BOOST_CHECK(rewardLedgerManager->GetAttrTipBlockHash() == pPrev->GetBlockHash());
    for (const auto& kv : expLiveBds) {
        rewardledger::CRewardBreakdown gotBd;
        BOOST_REQUIRE(rewardLedgerManager->GetAccruedBreakdown(kv.first, gotBd));
        BOOST_CHECK(gotBd == kv.second);
    }
    for (const auto& fl : vExpectedFlushed) {
        rewardledger::CRewardBreakdown gotFl;
        BOOST_REQUIRE(rewardLedgerManager->GetFlushBreakdown(fl.blkHash, fl.script, gotFl));
        BOOST_CHECK(gotFl == fl.bd);
    }

    // Simulate crash-ahead unindexed blocks committed to rewarddb beyond chainActive.Tip()/mapBlockIndex,
    // and verify ReplayAuxDatabasesForward unwinds them back to the exact chainstate tip state.
    const uint256 snapTipHash = rewardLedgerManager->GetTipBlockHash();
    const int snapTipHeight = rewardLedgerManager->GetTipHeight();
    const CAmount snapTotalAccrued = rewardLedgerManager->GetTotalAccrued();
    std::map<CScript, rewardledger::CAccruedRewardEntry> snapEntries;
    rewardLedgerManager->ForEachEntry([&](const CScript& s, const rewardledger::CAccruedRewardEntry& e) {
        snapEntries.emplace(s, e);
    });
    BOOST_REQUIRE(snapTipHash == pPrev->GetBlockHash());
    BOOST_REQUIRE_EQUAL(snapTipHeight, pPrev->nHeight);

    const CScript crashScript = MakeKeyScript(901);
    const uint256 unindexed1 = MakeSyntheticHash(901, snapTipHeight + 1);
    const uint256 unindexed2 = MakeSyntheticHash(901, snapTipHeight + 2);
    const uint256 unindexed3 = MakeSyntheticHash(901, snapTipHeight + 3);
    CommitLedgerStep(*rewardLedgerManager, unindexed1, snapTipHash, snapTipHeight + 1,
                     {{crashScript, 15000000LL}}, rewardledger::CRewardFlushSelection());
    CommitLedgerStep(*rewardLedgerManager, unindexed2, unindexed1, snapTipHeight + 2,
                     {{crashScript, 25000000LL}}, rewardledger::CRewardFlushSelection());
    CommitLedgerStep(*rewardLedgerManager, unindexed3, unindexed2, snapTipHeight + 3,
                     {{crashScript, 35000000LL}}, rewardledger::CRewardFlushSelection());
    BOOST_REQUIRE_EQUAL(mapBlockIndex.count(unindexed3), 0U);
    BOOST_REQUIRE(rewardLedgerManager->GetTipBlockHash() == unindexed3);

    BOOST_REQUIRE(ReplayAuxDatabasesForward(pPrev, /*fReplayEvo=*/false, /*fReplayReward=*/true));
    BOOST_CHECK(rewardLedgerManager->GetTipBlockHash() == snapTipHash);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTipHeight(), snapTipHeight);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), snapTotalAccrued);
    std::map<CScript, rewardledger::CAccruedRewardEntry> recoveredEntries;
    rewardLedgerManager->ForEachEntry([&](const CScript& s, const rewardledger::CAccruedRewardEntry& e) {
        recoveredEntries.emplace(s, e);
    });
    BOOST_CHECK(recoveredEntries == snapEntries);

    // Negative fail-closed check: if an intermediate unindexed block lacks its 'U' undo record,
    // ReplayAuxDatabasesForward unwinds the newer tip cleanly and returns false without looping.
    const uint256 unindexedA = MakeSyntheticHash(902, snapTipHeight + 1);
    const uint256 unindexedB = MakeSyntheticHash(902, snapTipHeight + 2);
    CommitLedgerStep(*rewardLedgerManager, unindexedA, snapTipHash, snapTipHeight + 1,
                     {{crashScript, 11000000LL}}, rewardledger::CRewardFlushSelection());
    CommitLedgerStep(*rewardLedgerManager, unindexedB, unindexedA, snapTipHeight + 2,
                     {{crashScript, 12000000LL}}, rewardledger::CRewardFlushSelection());
    BOOST_REQUIRE(rewardLedgerManager->PruneUndos({unindexedA}));
    BOOST_CHECK(!ReplayAuxDatabasesForward(pPrev, /*fReplayEvo=*/false, /*fReplayReward=*/true));
    BOOST_CHECK(rewardLedgerManager->GetTipBlockHash() == unindexedA);
}

BOOST_AUTO_TEST_SUITE_END()
