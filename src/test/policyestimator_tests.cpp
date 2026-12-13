// Copyright (c) 2011-2015 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "policy/fees.h"
#include "txmempool.h"
#include "uint256.h"
#include "util.h"

#include "test/test_kristatech.h"

#include <limits>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(policyestimator_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(BlockPolicyEstimates)
{
    CTxMemPool mpool(CFeeRate(1000));
    TestMemPoolEntryHelper entry;
    CAmount basefee(2000);
    CAmount deltaFee(100);
    std::vector<CAmount> feeV;

    // Populate vectors of increasing fees
    for (int j = 0; j < 10; j++) {
        feeV.push_back(basefee * (j+1));
    }

    // Store the hashes of transactions that have been
    // added to the mempool by their associate fee
    // txHashes[j] is populated with transactions either of
    // fee = basefee * (j+1)
    std::vector<uint256> txHashes[10];

    // Create a transaction template
    CScript garbage;
    for (unsigned int i = 0; i < 128; i++)
        garbage.push_back('X');
    CMutableTransaction tx;
    std::list<CTransaction> dummyConflicted;
    tx.vin.resize(1);
    tx.vin[0].scriptSig = garbage;
    tx.vout.resize(1);
    tx.vout[0].nValue=0LL;
    CFeeRate baseRate(basefee, ::GetSerializeSize(tx, SER_NETWORK, PROTOCOL_VERSION));

    // Create a fake block
    std::vector<CTransaction> block;
    int blocknum = 0;

    // Loop through 200 blocks
    // At a decay .998 and 4 fee transactions per block
    // This makes the tx count about 1.33 per bucket, above the 1 threshold
    while (blocknum < 200) {
        for (int j = 0; j < 10; j++) { // For each fee
            for (int k = 0; k < 4; k++) { // add 4 fee txs
                tx.vin[0].prevout.n = 10000*blocknum+100*j+k; // make transaction unique
                uint256 hash = tx.GetHash();
                mpool.addUnchecked(hash, entry.Fee(feeV[j]).Time(GetTime()).Priority(0).Height(blocknum).FromTx(tx, &mpool));
                txHashes[j].push_back(hash);
            }
        }
        //Create blocks where higher fee txs are included more often
        for (int h = 0; h <= blocknum%10; h++) {
            // 10/10 blocks add highest fee transactions
            // 9/10 blocks add 2nd highest and so on until ...
            // 1/10 blocks add lowest fee transactions
            while (txHashes[9-h].size()) {
                CTransaction btx;
                if (mpool.lookup(txHashes[9-h].back(), btx))
                    block.push_back(btx);
                txHashes[9-h].pop_back();
            }
        }
        mpool.removeForBlock(block, ++blocknum, dummyConflicted);
        block.clear();
        if (blocknum == 30) {
            // At this point we should need to combine 5 buckets to get enough data points
            // So estimateFee(1,2,3) should fail and estimateFee(4) should return somewhere around
            // 8*baserate.  estimateFee(4) %'s are 100,100,100,100,90 = average 98%
            BOOST_CHECK(mpool.estimateFee(1) == CFeeRate(0));
            BOOST_CHECK(mpool.estimateFee(2) == CFeeRate(0));
            BOOST_CHECK(mpool.estimateFee(3) == CFeeRate(0));
            BOOST_CHECK(mpool.estimateFee(4).GetFeePerK() < 8*baseRate.GetFeePerK() + deltaFee);
            BOOST_CHECK(mpool.estimateFee(4).GetFeePerK() > 8*baseRate.GetFeePerK() - deltaFee);
            int answerFound;
            BOOST_CHECK(mpool.estimateSmartFee(1, &answerFound) == mpool.estimateFee(4) && answerFound == 4);
            BOOST_CHECK(mpool.estimateSmartFee(3, &answerFound) == mpool.estimateFee(4) && answerFound == 4);
            BOOST_CHECK(mpool.estimateSmartFee(4, &answerFound) == mpool.estimateFee(4) && answerFound == 4);
            BOOST_CHECK(mpool.estimateSmartFee(8, &answerFound) == mpool.estimateFee(8) && answerFound == 8);
        }
    }

    std::vector<CAmount> origFeeEst;
    // Highest feerate is 10*baseRate and gets in all blocks,
    // second highest feerate is 9*baseRate and gets in 9/10 blocks = 90%,
    // third highest feerate is 8*base rate, and gets in 8/10 blocks = 80%,
    // so estimateFee(1) should return 10*baseRate.
    // Second highest feerate has 100% chance of being included by 2 blocks,
    // so estimateFee(2) should return 9*baseRate etc...
    for (int i = 1; i < 10;i++) {
        origFeeEst.push_back(mpool.estimateFee(i).GetFeePerK());
        if (i > 1) { // Fee estimates should be monotonically decreasing
            BOOST_CHECK(origFeeEst[i-1] <= origFeeEst[i-2]);
        }
        int mult = 11-i;
        BOOST_CHECK(origFeeEst[i-1] < mult*baseRate.GetFeePerK() + deltaFee);
        BOOST_CHECK(origFeeEst[i-1] > mult*baseRate.GetFeePerK() - deltaFee);
    }

    // Mine 50 more blocks with no transactions happening, estimates shouldn't change
    // We haven't decayed the moving average enough so we still have enough data points in every bucket
    while (blocknum < 250)
        mpool.removeForBlock(block, ++blocknum, dummyConflicted);

    for (int i = 1; i < 10;i++) {
        BOOST_CHECK(mpool.estimateFee(i).GetFeePerK() < origFeeEst[i-1] + deltaFee);
        BOOST_CHECK(mpool.estimateFee(i).GetFeePerK() > origFeeEst[i-1] - deltaFee);
    }


    // Mine 15 more blocks with lots of transactions happening and not getting mined
    // Estimates should go up
    while (blocknum < 265) {
        for (int j = 0; j < 10; j++) { // For each fee multiple
            for (int k = 0; k < 4; k++) { // add 4 fee txs
                tx.vin[0].prevout.n = 10000*blocknum+100*j+k;
                uint256 hash = tx.GetHash();
                mpool.addUnchecked(hash, entry.Fee(feeV[j]).Time(GetTime()).Priority(0).Height(blocknum).FromTx(tx, &mpool));
                txHashes[j].push_back(hash);
            }
        }
        mpool.removeForBlock(block, ++blocknum, dummyConflicted);
    }

    int answerFound;
    for (int i = 1; i < 10;i++) {
        BOOST_CHECK(mpool.estimateFee(i) == CFeeRate(0) || mpool.estimateFee(i).GetFeePerK() > origFeeEst[i-1] - deltaFee);
        BOOST_CHECK(mpool.estimateSmartFee(i, &answerFound).GetFeePerK() > origFeeEst[answerFound-1] - deltaFee);
    }

    // Mine all those transactions
    // Estimates should still not be below original
    for (int j = 0; j < 10; j++) {
        while(txHashes[j].size()) {
            CTransaction btx;
            if (mpool.lookup(txHashes[j].back(), btx))
                block.push_back(btx);
            txHashes[j].pop_back();
        }
    }
    mpool.removeForBlock(block, 265, dummyConflicted);
    block.clear();
    for (int i = 1; i < 10;i++) {
        BOOST_CHECK(mpool.estimateFee(i).GetFeePerK() > origFeeEst[i-1] - deltaFee);
    }

    // Mine 200 more blocks where everything is mined every block
    // Estimates should be below original estimates
    while (blocknum < 465) {
        for (int j = 0; j < 10; j++) { // For each fee multiple
            for (int k = 0; k < 4; k++) { // add 4 fee txs
                tx.vin[0].prevout.n = 10000*blocknum+100*j+k;
                uint256 hash = tx.GetHash();
                mpool.addUnchecked(hash, entry.Fee(feeV[j]).Time(GetTime()).Priority(0).Height(blocknum).FromTx(tx, &mpool));
                CTransaction btx;
                if (mpool.lookup(hash, btx))
                    block.push_back(btx);
            }
        }
        mpool.removeForBlock(block, ++blocknum, dummyConflicted);
        block.clear();
    }
    for (int i = 1; i < 10; i++) {
        BOOST_CHECK(mpool.estimateFee(i).GetFeePerK() < origFeeEst[i-1] - deltaFee);
    }

    // Test that if the mempool is limited, estimateSmartFee won't return a value below the mempool min fee
    // and that estimateSmartPriority returns essentially an infinite value
    mpool.addUnchecked(tx.GetHash(),  entry.Fee(feeV[5]).Time(GetTime()).Priority(0).Height(blocknum).FromTx(tx, &mpool));
    // evict that transaction which should set a mempool min fee of minRelayTxFee + feeV[5]
    mpool.TrimToSize(1);
    BOOST_CHECK(mpool.GetMinFee(1).GetFeePerK() > feeV[5]);
    for (int i = 1; i < 10; i++) {
        BOOST_CHECK(mpool.estimateSmartFee(i).GetFeePerK() >= mpool.estimateFee(i).GetFeePerK());
        BOOST_CHECK(mpool.estimateSmartFee(i).GetFeePerK() >= mpool.GetMinFee(1).GetFeePerK());
        BOOST_CHECK(mpool.estimateSmartPriority(i) == INF_PRIORITY);
    }
}

BOOST_AUTO_TEST_CASE(ThreeHorizonEstimatorAndPersistence)
{
    CTxMemPool mpool(CFeeRate(1000));
    TestMemPoolEntryHelper entry;

    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].scriptSig = CScript() << OP_11;
    tx.vout.resize(1);
    tx.vout[0].nValue = 0;

    std::vector<CAmount> rates = {2000, 10000, 40000, 100000};
    std::vector<std::vector<uint256>> hashes(rates.size());

    int blocknum = 0;
    std::vector<CTransaction> block;
    std::list<CTransaction> dummyConflicted;
    while (blocknum < 300) {
        for (size_t j = 0; j < rates.size(); ++j) {
            for (int k = 0; k < 4; ++k) {
                tx.vin[0].prevout.n = 50000 + blocknum * 100 + static_cast<uint32_t>(j) * 10 + k;
                const CTransaction ctx(tx);
                hashes[j].push_back(ctx.GetHash());
                mpool.addUnchecked(ctx.GetHash(), entry.Fee(rates[j]).Time(GetTime()).Height(blocknum).FromTx(tx, &mpool));
            }
        }
        ++blocknum;
        // High rate confirms in 1 block; medium in 4 blocks; slow in 30 blocks; lowest stays unconfirmed for long horizon
        for (const uint256& h : hashes[3]) {
            if (mpool.exists(h)) block.push_back(mpool.mapTx.find(h)->GetTx());
        }
        hashes[3].clear();
        if (blocknum % 4 == 0) {
            for (const uint256& h : hashes[2]) {
                if (mpool.exists(h)) block.push_back(mpool.mapTx.find(h)->GetTx());
            }
            hashes[2].clear();
        }
        if (blocknum % 30 == 0) {
            for (const uint256& h : hashes[1]) {
                if (mpool.exists(h)) block.push_back(mpool.mapTx.find(h)->GetTx());
            }
            hashes[1].clear();
        }
        mpool.removeForBlock(block, blocknum, dummyConflicted, true);
        block.clear();
    }

    FeeCalculation calcShortCons, calcShortEcon, calcLong;
    const CFeeRate rShortCons = mpool.estimateSmartFee(2, &calcShortCons, true);
    const CFeeRate rShortEcon = mpool.estimateSmartFee(2, &calcShortEcon, false);
    const CFeeRate rMed = mpool.estimateSmartFee(12, nullptr, true);
    const CFeeRate rLong = mpool.estimateSmartFee(240, &calcLong, false);
    const CFeeRate rMax = mpool.estimateSmartFee(1008, nullptr, true);

    BOOST_CHECK_GT(rShortCons.GetFeePerK(), 0);
    BOOST_CHECK_GT(rShortEcon.GetFeePerK(), 0);
    BOOST_CHECK_GE(rShortCons.GetFeePerK(), rShortEcon.GetFeePerK());
    BOOST_CHECK_GT(rMed.GetFeePerK(), 0);
    BOOST_CHECK_GT(rLong.GetFeePerK(), 0);
    BOOST_CHECK_GT(rMax.GetFeePerK(), 0);
    BOOST_CHECK_GE(calcShortCons.returnedTarget, 1);
    BOOST_CHECK_LE(calcLong.returnedTarget, 1008);

    // Test KTF2 persistence roundtrip via WriteFeeEstimates / ReadFeeEstimates
    const fs::path tempDir = GetTempPath() / strprintf("test_fee_ktf2_%lu", (unsigned long)GetTime());
    fs::create_directories(tempDir);
    const fs::path estPath = tempDir / "fee_estimates.dat";
    {
        CAutoFile fileout(fsbridge::fopen(estPath, "wb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!fileout.IsNull());
        mpool.WriteFeeEstimates(fileout);
    }

    CTxMemPool mpoolLoaded(CFeeRate(1000));
    {
        CAutoFile filein(fsbridge::fopen(estPath, "rb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!filein.IsNull());
        mpoolLoaded.ReadFeeEstimates(filein);
    }
    BOOST_CHECK_EQUAL(mpoolLoaded.estimateSmartFee(2, nullptr, true).GetFeePerK(), rShortCons.GetFeePerK());
    BOOST_CHECK_EQUAL(mpoolLoaded.estimateSmartFee(240, nullptr, false).GetFeePerK(), rLong.GetFeePerK());

    // Legacy v1-only file (truncated before KTF2 marker) must load cleanly and keep medium estimates
    const fs::path legacyPath = tempDir / "fee_estimates_v1.dat";
    {
        FILE* f = fsbridge::fopen(estPath, "rb");
        BOOST_REQUIRE(f != nullptr);
        std::string rawBytes;
        char buf[4096];
        size_t n = 0;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            rawBytes.append(buf, n);
        }
        fclose(f);
        const std::string marker("\x32\x46\x54\x4b", 4);
        const size_t pos = rawBytes.find(marker);
        BOOST_REQUIRE(pos != std::string::npos);
        FILE* fOut = fsbridge::fopen(legacyPath, "wb");
        BOOST_REQUIRE(fOut != nullptr);
        BOOST_REQUIRE_EQUAL(fwrite(rawBytes.data(), 1, pos, fOut), pos);
        fclose(fOut);
    }
    CTxMemPool mpoolLegacy(CFeeRate(1000));
    {
        CAutoFile filein(fsbridge::fopen(legacyPath, "rb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!filein.IsNull());
        mpoolLegacy.ReadFeeEstimates(filein);
    }
    BOOST_CHECK_GT(mpoolLegacy.estimateSmartFee(12, nullptr, true).GetFeePerK(), 0);

    // Legacy v1 file with custom non-default bucket count (e.g. from older -minrelaytxfee) must
    // align short/long horizon buckets so removeTx never indexes out-of-bounds
    {
        std::vector<double> customBuckets = {5000.0, 10000.0, 20000.0, INF_FEERATE};
        TxConfirmStats customFee;
        customFee.Initialize(customBuckets, MAX_BLOCK_CONFIRMS, DEFAULT_DECAY, 1);
        const fs::path v1CustomPath = tempDir / "fee_estimates_v1_custom.dat";
        {
            CAutoFile fileout(fsbridge::fopen(v1CustomPath, "wb"), SER_DISK, CLIENT_VERSION);
            BOOST_REQUIRE(!fileout.IsNull());
            fileout << 1000000 << CLIENT_VERSION << 10;
            customFee.Write(fileout);
        }
        CTxMemPool mpoolCustomV1(CFeeRate(1000));
        {
            CAutoFile filein(fsbridge::fopen(v1CustomPath, "rb"), SER_DISK, CLIENT_VERSION);
            BOOST_REQUIRE(!filein.IsNull());
            BOOST_CHECK(mpoolCustomV1.ReadFeeEstimates(filein));
        }
        // Removing an entry mapped to any valid bucket must stay in-bounds across all horizons
        mpoolCustomV1.addUnchecked(tx.GetHash(), entry.Fee(50000).Time(GetTime()).Priority(0).Height(10).FromTx(tx, &mpoolCustomV1));
        std::list<CTransaction> dummy;
        mpoolCustomV1.remove(tx, dummy, false);
    }

    // Out-of-range removeTx bucketIndex must safely no-op without OOB memory access
    {
        std::vector<double> b = {1000.0, 2000.0, INF_FEERATE};
        TxConfirmStats stats;
        stats.Initialize(b, 4, DEFAULT_DECAY, 1);
        stats.removeTx(1, 2, 9999);
        stats.removeTx(1, 10, 9999);
    }

    // Corrupt NaN decay must be rejected
    {
        const fs::path nanPath = tempDir / "fee_estimates_nan.dat";
        std::vector<double> b = {1000.0, 2000.0, INF_FEERATE};
        TxConfirmStats validStats;
        validStats.Initialize(b, 4, DEFAULT_DECAY, 1);
        {
            CAutoFile fileout(fsbridge::fopen(nanPath, "wb"), SER_DISK, CLIENT_VERSION);
            BOOST_REQUIRE(!fileout.IsNull());
            fileout << 1000000 << CLIENT_VERSION << 1;
            fileout << std::numeric_limits<double>::quiet_NaN();
            fileout << b;
            fileout << std::vector<double>(3, 0.0);
            fileout << std::vector<double>(3, 0.0);
            fileout << std::vector<std::vector<double>>(4, std::vector<double>(3, 0.0));
        }
        CTxMemPool mpoolNan(CFeeRate(1000));
        CAutoFile filein(fsbridge::fopen(nanPath, "rb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!filein.IsNull());
        BOOST_CHECK(!mpoolNan.ReadFeeEstimates(filein));
    }

    // Mismatched v2 horizon buckets must fail cleanly without leaving partial state
    {
        const fs::path mismatchPath = tempDir / "fee_estimates_mismatch.dat";
        std::vector<double> b1 = {1000.0, 2000.0, 4000.0, INF_FEERATE};
        std::vector<double> b2 = {1000.0, 4000.0, INF_FEERATE};
        TxConfirmStats med, shrt, lng;
        med.Initialize(b1, MAX_BLOCK_CONFIRMS, DEFAULT_DECAY, 1);
        shrt.Initialize(b2, SHORT_BLOCK_PERIODS, SHORT_DECAY, SHORT_SCALE);
        lng.Initialize(b1, LONG_BLOCK_PERIODS, LONG_DECAY, LONG_SCALE);
        {
            CAutoFile fileout(fsbridge::fopen(mismatchPath, "wb"), SER_DISK, CLIENT_VERSION);
            BOOST_REQUIRE(!fileout.IsNull());
            fileout << 1000000 << CLIENT_VERSION << 5;
            med.Write(fileout);
            fileout << static_cast<uint32_t>(0x4B544632U);
            shrt.Write(fileout);
            lng.Write(fileout);
        }
        CTxMemPool mpoolMismatch(CFeeRate(1000));
        CAutoFile filein(fsbridge::fopen(mismatchPath, "rb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!filein.IsNull());
        BOOST_CHECK(!mpoolMismatch.ReadFeeEstimates(filein));
    }

    fs::remove_all(tempDir);
}

BOOST_AUTO_TEST_SUITE_END()
