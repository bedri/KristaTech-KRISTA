// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "arith_uint256.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/validation.h"
#include "crypto/common.h"
#include "crypto/muhash.h"
#include "crypto/sha256.h"
#include "index/coinstatsindex.h"
#include "main.h"
#include "pow.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "script/script.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "txdb.h"
#include "uint256.h"
#include "undo.h"
#include "util.h"
#include "version.h"

#include <boost/test/unit_test.hpp>

#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

bool IsNumOne(const Num3072& n)
{
    unsigned char buf[Num3072::BYTE_SIZE];
    n.ToBytes(buf);
    if (ReadLE64(buf) != 1ULL) {
        return false;
    }
    for (size_t i = 1; i < Num3072::LIMBS; ++i) {
        if (ReadLE64(buf + i * 8) != 0ULL) {
            return false;
        }
    }
    return true;
}

bool NumBytesEqual(const Num3072& a, const Num3072& b)
{
    unsigned char ba[Num3072::BYTE_SIZE];
    unsigned char bb[Num3072::BYTE_SIZE];
    a.ToBytes(ba);
    b.ToBytes(bb);
    return std::memcmp(ba, bb, sizeof(ba)) == 0;
}

struct MuHashStateGuard {
    CBaseChainParams::Network prevNetwork;
    std::map<std::string, std::string> prevMapArgs;
    uint256 prevAssumeValid;
    arith_uint256 prevMinWork;
    CBlockIndex* prevBestHeader;
    bool prevVerifying;
    std::unique_ptr<CoinStatsIndex> prevCoinStats;

    MuHashStateGuard()
        : prevNetwork(Params().NetworkID()),
          prevMapArgs(mapArgs),
          prevAssumeValid(hashAssumeValid),
          prevMinWork(nMinimumChainWork),
          prevBestHeader(pindexBestHeader),
          prevVerifying(fVerifyingBlocks),
          prevCoinStats(std::move(g_coinstats_index))
    {
    }

    ~MuHashStateGuard()
    {
        if (g_coinstats_index) {
            g_coinstats_index->Flush();
            g_coinstats_index.reset();
        }
        g_coinstats_index = std::move(prevCoinStats);
        hashAssumeValid = prevAssumeValid;
        nMinimumChainWork = prevMinWork;
        pindexBestHeader = prevBestHeader;
        fVerifyingBlocks = prevVerifying;
        mapArgs = prevMapArgs;
        UnloadBlockIndex();
        SelectParams(prevNetwork);
    }
};

void ApplyBlockAndUndo(const CBlock& block, int nHeight, CBlockUndo& undoOut)
{
    undoOut.vtxundo.clear();
    for (size_t i = 0; i < block.vtx.size(); ++i) {
        const CTransaction& tx = block.vtx[i];
        if (i > 0) {
            undoOut.vtxundo.emplace_back();
            CTxUndo& txundo = undoOut.vtxundo.back();
            txundo.vprevout.reserve(tx.vin.size());
            for (const CTxIn& txin : tx.vin) {
                if (!txin.prevout.IsNull()) {
                    txundo.vprevout.push_back(pcoinsTip->AccessCoin(txin.prevout));
                } else {
                    txundo.vprevout.emplace_back();
                }
            }
        }
        UpdateCoins(tx, *pcoinsTip, nHeight);
    }
}

void ComputeLiveMuHashStats(uint64_t& txoutsOut, uint64_t& bogoOut, CAmount& amountOut, uint256& muhashOut)
{
    MuHash3072 mh;
    txoutsOut = 0;
    bogoOut = 0;
    amountOut = 0;
    std::unique_ptr<CCoinsViewCursor> pcursor(pcoinsTip->Cursor());
    BOOST_REQUIRE(pcursor != nullptr);
    while (pcursor->Valid()) {
        COutPoint key;
        Coin coin;
        BOOST_REQUIRE(pcursor->GetKey(key));
        BOOST_REQUIRE(pcursor->GetValue(coin));
        if (!coin.IsSpent() && !coin.out.scriptPubKey.IsUnspendable()) {
            ++txoutsOut;
            bogoOut += GetCoinBogoSize(coin.out.scriptPubKey);
            amountOut += coin.out.nValue;
            ApplyCoinToMuHash(mh, key, coin, /*fInsert=*/true);
        }
        pcursor->Next();
    }
    muhashOut = mh.GetHash();
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(muhash_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(num3072_arithmetic_and_inverse)
{
    Num3072 one;
    BOOST_CHECK(!one.IsOverflow());
    BOOST_CHECK(IsNumOne(one));

    // Exact prime modulus p = 2^3072 - 1103717 reduces to 0
    Num3072 primeMod;
    primeMod.limbs[0] = std::numeric_limits<uint64_t>::max() - Num3072::MAX_PRIME_DIFF + 1ULL;
    for (size_t i = 1; i < Num3072::LIMBS; ++i) {
        primeMod.limbs[i] = std::numeric_limits<uint64_t>::max();
    }
    BOOST_CHECK(primeMod.IsOverflow());
    primeMod.FullReduce();
    BOOST_CHECK(!primeMod.IsOverflow());
    for (size_t i = 0; i < Num3072::LIMBS; ++i) {
        BOOST_CHECK_EQUAL(primeMod.limbs[i], 0ULL);
    }

    // p - 1 must not trigger overflow
    Num3072 pMinusOne;
    pMinusOne.limbs[0] = std::numeric_limits<uint64_t>::max() - Num3072::MAX_PRIME_DIFF;
    for (size_t i = 1; i < Num3072::LIMBS; ++i) {
        pMinusOne.limbs[i] = std::numeric_limits<uint64_t>::max();
    }
    BOOST_CHECK(!pMinusOne.IsOverflow());

    // Multiplicative inverse (a * a^-1 == 1 mod p) and division identity across diverse inputs
    for (uint8_t seed = 1; seed <= 5; ++seed) {
        unsigned char rawA[Num3072::BYTE_SIZE];
        unsigned char rawB[Num3072::BYTE_SIZE];
        for (size_t i = 0; i < Num3072::BYTE_SIZE; i += 32) {
            uint256 hA, hB;
            unsigned char idxA[2] = {seed, static_cast<unsigned char>(i / 32)};
            unsigned char idxB[2] = {static_cast<unsigned char>(seed + 100), static_cast<unsigned char>(i / 32)};
            CSHA256().Write(idxA, sizeof(idxA)).Finalize(hA.begin());
            CSHA256().Write(idxB, sizeof(idxB)).Finalize(hB.begin());
            std::memcpy(rawA + i, hA.begin(), 32);
            std::memcpy(rawB + i, hB.begin(), 32);
        }
        Num3072 a(rawA);
        Num3072 b(rawB);
        Num3072 inv = a.GetInverse();
        Num3072 check = a;
        check.Multiply(inv);
        BOOST_CHECK(IsNumOne(check));

        Num3072 prod = a;
        prod.Multiply(b);
        prod.Divide(b);
        BOOST_CHECK(NumBytesEqual(prod, a));
    }
}

BOOST_AUTO_TEST_CASE(muhash3072_properties_and_serialization)
{
    MuHash3072 emptyA;
    MuHash3072 emptyB;
    BOOST_CHECK(emptyA.GetHash() == emptyB.GetHash());

    unsigned char oneBytes[Num3072::BYTE_SIZE];
    Num3072().ToBytes(oneBytes);
    uint256 expectedEmpty;
    CSHA256().Write(oneBytes, sizeof(oneBytes)).Finalize(expectedEmpty.begin());
    BOOST_CHECK(emptyA.GetHash() == expectedEmpty);

    // Zero-length nullptr input must match zero-length non-null pointer input
    const unsigned char dummy = 0x42;
    MuHash3072 zNull;
    MuHash3072 zNonNull;
    zNull.Insert(nullptr, 0);
    zNonNull.Insert(&dummy, 0);
    BOOST_CHECK(zNull.GetHash() == zNonNull.GetHash());

    const std::vector<unsigned char> item1 = {0x01, 0x02, 0x03, 0x04};
    const std::vector<unsigned char> item2 = {0xaa, 0xbb, 0xcc};
    const std::vector<unsigned char> item3 = {0x10, 0x20, 0x30, 0x40, 0x50};

    // Order independence (commutativity)
    MuHash3072 mh1;
    mh1.Insert(item1).Insert(item2).Insert(item3);
    MuHash3072 mh2;
    mh2.Insert(item3).Insert(item1).Insert(item2);
    BOOST_CHECK(mh1.GetHash() == mh2.GetHash());

    // Set multiplication and division
    MuHash3072 mhPart1(item1.data(), item1.size());
    MuHash3072 mhPart23;
    mhPart23.Insert(item2).Insert(item3);
    MuHash3072 mhCombined = mhPart1;
    mhCombined *= mhPart23;
    BOOST_CHECK(mhCombined.GetHash() == mh1.GetHash());
    mhCombined /= mhPart23;
    BOOST_CHECK(mhCombined.GetHash() == mhPart1.GetHash());

    // Serialization round-trip preserves both numerator and denominator state
    mh1.Remove(item2);
    CDataStream ss(SER_DISK, CLIENT_VERSION);
    ss << mh1;
    MuHash3072 mhRestored;
    ss >> mhRestored;
    BOOST_CHECK(mh1.GetHash() == mhRestored.GetHash());

    mh1.Remove(item1).Remove(item3);
    mhRestored.Remove(item3).Remove(item1);
    BOOST_CHECK(mh1.GetHash() == expectedEmpty);
    BOOST_CHECK(mhRestored.GetHash() == expectedEmpty);
}

BOOST_AUTO_TEST_CASE(coinstatsindex_blocks_and_reorg_parity)
{
    MuHashStateGuard guard;

    UnloadBlockIndex();
    SelectParams(CBaseChainParams::REGTEST);
    delete pcoinsTip;
    pcoinsTip = nullptr;
    delete pcoinsdbview;
    pcoinsdbview = nullptr;
    delete pblocktree;
    pblocktree = new CBlockTreeDB(1 << 20, true);
    pcoinsdbview = new CCoinsViewDB(1 << 23, true);
    pcoinsTip = new CCoinsViewCache(pcoinsdbview);

    BOOST_REQUIRE(InitBlockIndex());
    {
        CValidationState state;
        BOOST_REQUIRE(ActivateBestChain(state));
    }

    CBlockIndex* pindex0 = chainActive.Genesis();
    BOOST_REQUIRE(pindex0 != nullptr);

    CoinStatsIndex idx(DEFAULT_COINSTATS_INDEX_CACHE, /*f_memory=*/true, /*f_wipe=*/true);
    CBlockUndo emptyUndo;
    BOOST_REQUIRE(idx.WriteBlock(Params().GenesisBlock(), pindex0, &emptyUndo));
    BOOST_CHECK_EQUAL(idx.GetBestBlockHeight(), 0);

    auto makeP2PKH = [](unsigned char tag) {
        std::vector<unsigned char> h(20, tag);
        return CScript() << OP_DUP << OP_HASH160 << h << OP_EQUALVERIFY << OP_CHECKSIG;
    };

    std::vector<uint256> ownedHashes(3);
    std::vector<CBlockIndex*> ownedIdx;

    auto appendIndex = [&](CBlockIndex* pprev, int height, const uint256& blockHash) -> CBlockIndex* {
        CBlockIndex* pnode = new CBlockIndex();
        pnode->nHeight = height;
        pnode->pprev = pprev;
        pnode->nTime = pprev->nTime + 60;
        pnode->nBits = pprev->nBits;
        ownedHashes[height - 1] = blockHash;
        pnode->phashBlock = &ownedHashes[height - 1];
        pnode->nStatus = BLOCK_VALID_SCRIPTS;
        ownedIdx.push_back(pnode);
        chainActive.SetTip(pnode);
        return pnode;
    };

    // Block 1: Coinbase (50 KRISTA spendable + 1 KRISTA OP_RETURN unspendable)
    CMutableTransaction cb1;
    cb1.vin.resize(1);
    cb1.vin[0].prevout.SetNull();
    cb1.vout.emplace_back(50 * COIN, makeP2PKH(0x11));
    cb1.vout.emplace_back(1 * COIN, CScript() << OP_RETURN << std::vector<unsigned char>{0xde, 0xad});
    CBlock block1;
    block1.hashPrevBlock = pindex0->GetBlockHash();
    block1.vtx.emplace_back(cb1);
    const uint256 txidCb1 = block1.vtx[0].GetHash();
    CBlockIndex* pindex1 = appendIndex(pindex0, 1, block1.GetHash());
    CBlockUndo undo1;
    ApplyBlockAndUndo(block1, 1, undo1);
    BOOST_REQUIRE(idx.WriteBlock(block1, pindex1, &undo1));

    // Block 2: Coinbase (20 KRISTA) + regular spend (50 KRISTA -> 48 KRISTA + 1 KRISTA burn + 1 KRISTA fee)
    CMutableTransaction cb2;
    cb2.vin.resize(1);
    cb2.vin[0].prevout.SetNull();
    cb2.vout.emplace_back(20 * COIN, makeP2PKH(0x22));
    CMutableTransaction spend2;
    spend2.vin.emplace_back(COutPoint(txidCb1, 0));
    spend2.vout.emplace_back(48 * COIN, makeP2PKH(0x33));
    spend2.vout.emplace_back(1 * COIN, CScript() << OP_RETURN << std::vector<unsigned char>{0xbe, 0xef});
    CBlock block2;
    block2.hashPrevBlock = pindex1->GetBlockHash();
    block2.vtx.emplace_back(cb2);
    block2.vtx.emplace_back(spend2);
    CBlockIndex* pindex2 = appendIndex(pindex1, 2, block2.GetHash());
    CBlockUndo undo2;
    ApplyBlockAndUndo(block2, 2, undo2);
    BOOST_REQUIRE(idx.WriteBlock(block2, pindex2, &undo2));
    BOOST_REQUIRE(pcoinsTip->Flush());

    CoinStatsEntry stats2;
    BOOST_REQUIRE(idx.LookupStats(pindex2, stats2));
    uint64_t liveTxouts2 = 0, liveBogo2 = 0;
    CAmount liveAmt2 = 0;
    uint256 liveMh2;
    ComputeLiveMuHashStats(liveTxouts2, liveBogo2, liveAmt2, liveMh2);
    BOOST_CHECK_EQUAL(stats2.txouts, liveTxouts2);
    BOOST_CHECK_EQUAL(stats2.bogo_size, liveBogo2);
    BOOST_CHECK_EQUAL(stats2.total_amount, liveAmt2);
    BOOST_CHECK(stats2.muhash == liveMh2);
    BOOST_CHECK_EQUAL(stats2.total_amount + stats2.total_unspendable_amount, stats2.total_subsidy);

    // Block 3: Coinbase (10 KRISTA) + Zero-Coin PoW registration with null prevout
    CMutableTransaction cb3;
    cb3.vin.resize(1);
    cb3.vin[0].prevout.SetNull();
    cb3.vout.emplace_back(10 * COIN, makeP2PKH(0x44));
    CMutableTransaction zeroTx;
    zeroTx.vin.resize(1);
    zeroTx.vin[0].prevout.SetNull();
    zeroTx.vout.emplace_back(5 * COIN, makeP2PKH(0x55));
    CBlock block3;
    block3.hashPrevBlock = pindex2->GetBlockHash();
    block3.vtx.emplace_back(cb3);
    block3.vtx.emplace_back(zeroTx);
    CBlockIndex* pindex3 = appendIndex(pindex2, 3, block3.GetHash());
    CBlockUndo undo3;
    ApplyBlockAndUndo(block3, 3, undo3);
    pcoinsTip->SetBestBlock(pindex3->GetBlockHash());
    BOOST_REQUIRE(pcoinsTip->Flush());
    BOOST_REQUIRE(idx.WriteBlock(block3, pindex3, &undo3));

    CoinStatsEntry stats3;
    BOOST_REQUIRE(idx.LookupStats(pindex3, stats3));
    uint64_t liveTxouts3 = 0, liveBogo3 = 0;
    CAmount liveAmt3 = 0;
    uint256 liveMh3;
    ComputeLiveMuHashStats(liveTxouts3, liveBogo3, liveAmt3, liveMh3);
    BOOST_CHECK_EQUAL(stats3.txouts, liveTxouts3);
    BOOST_CHECK_EQUAL(stats3.bogo_size, liveBogo3);
    BOOST_CHECK_EQUAL(stats3.total_amount, liveAmt3);
    BOOST_CHECK(stats3.muhash == liveMh3);
    BOOST_CHECK_EQUAL(stats3.total_amount + stats3.total_unspendable_amount, stats3.total_subsidy);

    const CoinStatsIndex::Summary sum3 = idx.GetSummary();
    BOOST_CHECK_EQUAL(sum3.name, "coinstatsindex");
    BOOST_CHECK(sum3.synced);
    BOOST_CHECK_EQUAL(sum3.best_block_height, 3);

    // Undo block 3 -> index returns to exact block 2 state
    chainActive.SetTip(pindex2);
    BOOST_REQUIRE(idx.UndoBlock(block3, pindex3, &undo3));
    BOOST_CHECK_EQUAL(idx.GetBestBlockHeight(), 2);
    BOOST_CHECK(!idx.LookupStats(pindex3, stats3));
    CoinStatsEntry stats2After;
    BOOST_REQUIRE(idx.LookupStats(pindex2, stats2After));
    BOOST_CHECK(stats2After.muhash == stats2.muhash);
    BOOST_CHECK_EQUAL(stats2After.txouts, stats2.txouts);
    BOOST_CHECK_EQUAL(stats2After.total_amount, stats2.total_amount);

    // Failed WriteBlock mid-block (after coinbase mutates m_muhash, tx1 fails undo count check)
    // must cleanly roll back all in-memory MuHash/counter mutations
    {
        CBlock badBlock = block3;
        badBlock.vtx[1] = spend2; // 1 input tx
        CBlockUndo badUndo = undo3;
        badUndo.vtxundo.resize(1);
        badUndo.vtxundo[0].vprevout.clear(); // mismatched undo count triggers mid-block failure
        BOOST_CHECK(!idx.WriteBlock(badBlock, pindex3, &badUndo));
        BOOST_CHECK_EQUAL(idx.GetBestBlockHeight(), 2);
        // Re-applying valid block 3 afterwards must yield identical stats3
        pcoinsTip->SetBestBlock(pindex3->GetBlockHash());
        BOOST_REQUIRE(idx.WriteBlock(block3, pindex3, &undo3));
        CoinStatsEntry stats3Retry;
        BOOST_REQUIRE(idx.LookupStats(pindex3, stats3Retry));
        BOOST_CHECK(stats3Retry.muhash == stats3.muhash);
        BOOST_CHECK_EQUAL(stats3Retry.txouts, stats3.txouts);
        BOOST_CHECK_EQUAL(stats3Retry.total_amount, stats3.total_amount);
        BOOST_REQUIRE(idx.UndoBlock(block3, pindex3, &undo3));
        pcoinsTip->SetBestBlock(pindex2->GetBlockHash());
    }

    chainActive.SetTip(nullptr);
    for (CBlockIndex* p : ownedIdx) {
        delete p;
    }
}

BOOST_AUTO_TEST_CASE(assumevalid_should_verify_scripts_conditions)
{
    MuHashStateGuard guard;
    LOCK(cs_main);

    const uint256 h0 = uint256S("0x1000");
    const uint256 h1 = uint256S("0x1001");
    const uint256 h2 = uint256S("0x1002");
    const uint256 h3 = uint256S("0x1003");
    const uint256 h4 = uint256S("0x1004");
    const uint256 hFork = uint256S("0x2003");

    CBlockIndex b0, b1, b2, b3, b4, bFork;
    const uint256 hashes[6] = {h0, h1, h2, h3, h4, hFork};
    CBlockIndex* nodes[6] = {&b0, &b1, &b2, &b3, &b4, &bFork};
    for (int i = 0; i < 6; ++i) {
        nodes[i]->phashBlock = &hashes[i];
        nodes[i]->nStatus = BLOCK_VALID_TREE;
    }

    const int64_t tBase = 1700000000;
    const Consensus::Params& consensus = Params().GetConsensus();
    const uint32_t compactBits = 0x1e0ffff0U;
    CBlockIndex workProbe;
    workProbe.nBits = compactBits;
    const arith_uint256 stepWork = UintToArith256(GetBlockProof(workProbe));
    BOOST_REQUIRE(stepWork > 0);
    const int64_t spacing = std::max<int64_t>(1, consensus.nTargetSpacing);
    const uint64_t blocksOver14Days = (60ULL * 60ULL * 24ULL * 15ULL) / static_cast<uint64_t>(spacing) + 10ULL;

    for (int i = 0; i < 6; ++i) {
        nodes[i]->nBits = compactBits;
    }
    b0.pprev = nullptr; b0.nHeight = 0; b0.nTime = tBase; b0.nChainWork = ArithToUint256(stepWork * 1);
    b1.pprev = &b0;     b1.nHeight = 1; b1.nTime = tBase + 60; b1.nChainWork = ArithToUint256(stepWork * 2);
    b2.pprev = &b1;     b2.nHeight = 2; b2.nTime = tBase + 120; b2.nChainWork = ArithToUint256(stepWork * 3);
    b3.pprev = &b2;     b3.nHeight = 3; b3.nTime = tBase + 60 * 60 * 24 * 15; b3.nChainWork = ArithToUint256(stepWork * blocksOver14Days);
    b4.pprev = &b3;     b4.nHeight = 4; b4.nTime = tBase + 60 * 60 * 24 * 16; b4.nChainWork = ArithToUint256(stepWork * (blocksOver14Days + 100ULL));
    bFork.pprev = &b2;  bFork.nHeight = 3; bFork.nTime = tBase + 180; bFork.nChainWork = ArithToUint256(stepWork * (blocksOver14Days + 50ULL));
    for (int i = 1; i < 6; ++i) {
        nodes[i]->BuildSkip();
    }

    struct MapCleanup {
        std::vector<uint256> keys;
        ~MapCleanup()
        {
            for (const uint256& k : keys) {
                mapBlockIndex.erase(k);
            }
        }
    } cleanup;

    for (int i = 0; i < 6; ++i) {
        mapBlockIndex[hashes[i]] = nodes[i];
        cleanup.keys.push_back(hashes[i]);
    }

    fVerifyingBlocks = false;
    pindexBestHeader = &b4;
    hashAssumeValid = h3;
    const arith_uint256 validMinWork = stepWork * (blocksOver14Days + 50ULL);
    nMinimumChainWork = validMinWork;

    // All conditions satisfied for b1 (> 14 days work & time, ancestor of b3, b4 descendant of b3, work >= min)
    BOOST_CHECK(!ShouldVerifyScripts(&b1, consensus));
    // b2 also has > 14 days equivalent work & timestamp distance vs b4
    BOOST_CHECK(!ShouldVerifyScripts(&b2, consensus));
    // Genesis height 0 always returns true
    BOOST_CHECK(ShouldVerifyScripts(&b0, consensus));

    // Condition 0: nMinimumChainWork == 0 disables assumevalid bypass -> true
    nMinimumChainWork = 0;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    nMinimumChainWork = validMinWork;

    // Condition 1: hashAssumeValid disabled -> true
    hashAssumeValid.SetNull();
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    hashAssumeValid = h3;

    // Condition 2: fVerifyingBlocks (-checkblocks) -> true
    fVerifyingBlocks = true;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    fVerifyingBlocks = false;

    // Condition 3: block not an ancestor of hashAssumeValid (b4 is after b3; bFork is sibling) -> true
    BOOST_CHECK(ShouldVerifyScripts(&b4, consensus));
    BOOST_CHECK(ShouldVerifyScripts(&bFork, consensus));

    // Condition 4: pindexBestHeader not a descendant of hashAssumeValid OR failed flag -> true
    pindexBestHeader = &bFork;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    pindexBestHeader = &b4;
    b4.nStatus |= BLOCK_FAILED_VALID;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    b4.nStatus &= ~BLOCK_FAILED_VALID;

    // Condition 5: nMinimumChainWork above best header work -> true
    nMinimumChainWork = UintToArith256(b4.nChainWork) + 1;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    nMinimumChainWork = validMinWork;

    // Condition 6a: block within 14-day equivalent-work/time window of best header -> true
    BOOST_CHECK(ShouldVerifyScripts(&b3, consensus));

    // Condition 6b: forged +16d timestamp without >= 14d equivalent proof-of-work -> true
    b3.nChainWork = ArithToUint256(stepWork * 10);
    b4.nChainWork = ArithToUint256(stepWork * 11);
    nMinimumChainWork = stepWork * 5;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));

    // Condition 6c: zero nBits (GetBlockProof == 0) fails closed -> true
    b3.nChainWork = ArithToUint256(stepWork * blocksOver14Days);
    b4.nChainWork = ArithToUint256(stepWork * (blocksOver14Days + 100ULL));
    nMinimumChainWork = validMinWork;
    b4.nBits = 0;
    BOOST_CHECK(ShouldVerifyScripts(&b1, consensus));
    b4.nBits = compactBits;
}

BOOST_AUTO_TEST_SUITE_END()
