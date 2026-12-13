// Copyright (c) 2011-2014 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "key.h"
#include "keystore.h"
#include "main.h"
#include "policy/packages.h"
#include "policy/policy.h"
#include "policy/rbf.h"
#include "policy/truc_policy.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "test_kristatech.h"
#include "txmempool.h"
#include "util.h"
#include "utiltime.h"

#include <boost/test/unit_test.hpp>
#include <list>
#include <vector>

BOOST_FIXTURE_TEST_SUITE(mempool_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(MempoolRemoveTest)
{
    // Test CTxMemPool::remove functionality

    TestMemPoolEntryHelper entry;
    // Parent transaction with three children,
    // and three grand-children:
    CMutableTransaction txParent;
    txParent.vin.resize(1);
    txParent.vin[0].scriptSig = CScript() << OP_11;
    txParent.vout.resize(3);
    for (int i = 0; i < 3; i++)
    {
        txParent.vout[i].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
        txParent.vout[i].nValue = 33000LL;
    }
    CMutableTransaction txChild[3];
    for (int i = 0; i < 3; i++)
    {
        txChild[i].vin.resize(1);
        txChild[i].vin[0].scriptSig = CScript() << OP_11;
        txChild[i].vin[0].prevout.hash = txParent.GetHash();
        txChild[i].vin[0].prevout.n = i;
        txChild[i].vout.resize(1);
        txChild[i].vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
        txChild[i].vout[0].nValue = 11000LL;
    }
    CMutableTransaction txGrandChild[3];
    for (int i = 0; i < 3; i++)
    {
        txGrandChild[i].vin.resize(1);
        txGrandChild[i].vin[0].scriptSig = CScript() << OP_11;
        txGrandChild[i].vin[0].prevout.hash = txChild[i].GetHash();
        txGrandChild[i].vin[0].prevout.n = 0;
        txGrandChild[i].vout.resize(1);
        txGrandChild[i].vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
        txGrandChild[i].vout[0].nValue = 11000LL;
    }


    CTxMemPool testPool(CFeeRate(0));
    std::list<CTransaction> removed;

    // Nothing in pool, remove should do nothing:
    testPool.remove(txParent, removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 0);

    // Just the parent:
    testPool.addUnchecked(txParent.GetHash(), entry.FromTx(txParent));
    testPool.remove(txParent, removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 1);
    removed.clear();
    
    // Parent, children, grandchildren:
    testPool.addUnchecked(txParent.GetHash(), entry.FromTx(txParent));
    for (int i = 0; i < 3; i++)
    {
        testPool.addUnchecked(txChild[i].GetHash(), entry.FromTx(txChild[i]));
        testPool.addUnchecked(txGrandChild[i].GetHash(), entry.FromTx(txGrandChild[i]));
    }
    // Remove Child[0], GrandChild[0] should be removed:
    testPool.remove(txChild[0], removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 2);
    removed.clear();
    // ... make sure grandchild and child are gone:
    testPool.remove(txGrandChild[0], removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 0);
    testPool.remove(txChild[0], removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 0);
    // Remove parent, all children/grandchildren should go:
    testPool.remove(txParent, removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 5);
    BOOST_CHECK_EQUAL(testPool.size(), 0);
    removed.clear();

    // Add children and grandchildren, but NOT the parent (simulate the parent being in a block)
    for (int i = 0; i < 3; i++)
    {
        testPool.addUnchecked(txChild[i].GetHash(), entry.FromTx(txChild[i]));
        testPool.addUnchecked(txGrandChild[i].GetHash(), entry.FromTx(txGrandChild[i]));
    }
    // Now remove the parent, as might happen if a block-re-org occurs but the parent cannot be
    // put into the mempool (maybe because it is non-standard):
    testPool.remove(txParent, removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 6);
    BOOST_CHECK_EQUAL(testPool.size(), 0);
    removed.clear();
}

template<int index>
void CheckSort(CTxMemPool &pool, std::vector<std::string> &sortedOrder)
{
    BOOST_CHECK_EQUAL(pool.size(), sortedOrder.size());
    typename CTxMemPool::indexed_transaction_set::nth_index<index>::type::iterator it = pool.mapTx.get<index>().begin();
    int count=0;
    for (; it != pool.mapTx.get<index>().end(); ++it, ++count) {
        BOOST_CHECK_EQUAL(it->GetTx().GetHash().ToString(), sortedOrder[count]);
    }
}

BOOST_AUTO_TEST_CASE(MempoolIndexingTest)
{
    CTxMemPool pool(CFeeRate(0));
    TestMemPoolEntryHelper entry;
    entry.hadNoDependencies = true;

    /* 3rd highest fee */
    CMutableTransaction tx1 = CMutableTransaction();
    tx1.vout.resize(1);
    tx1.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx1.vout[0].nValue = 10 * COIN;
    pool.addUnchecked(tx1.GetHash(), entry.Fee(10000LL).Priority(10.0).FromTx(tx1));

    /* highest fee */
    CMutableTransaction tx2 = CMutableTransaction();
    tx2.vout.resize(1);
    tx2.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx2.vout[0].nValue = 2 * COIN;
    pool.addUnchecked(tx2.GetHash(), entry.Fee(20000LL).Priority(9.0).FromTx(tx2));

    /* lowest fee */
    CMutableTransaction tx3 = CMutableTransaction();
    tx3.vout.resize(1);
    tx3.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx3.vout[0].nValue = 5 * COIN;
    pool.addUnchecked(tx3.GetHash(), entry.Fee(0LL).Priority(100.0).FromTx(tx3));

    /* 2nd highest fee */
    CMutableTransaction tx4 = CMutableTransaction();
    tx4.vout.resize(1);
    tx4.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx4.vout[0].nValue = 6 * COIN;
    pool.addUnchecked(tx4.GetHash(), entry.Fee(15000LL).Priority(1.0).FromTx(tx4));

    /* equal fee rate to tx1, but newer */
    CMutableTransaction tx5 = CMutableTransaction();
    tx5.vout.resize(1);
    tx5.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx5.vout[0].nValue = 11 * COIN;
    entry.nTime = 1;
    entry.dPriority = 10.0;
    pool.addUnchecked(tx5.GetHash(), entry.Fee(10000LL).FromTx(tx5));
    BOOST_CHECK_EQUAL(pool.size(), 5);

    std::vector<std::string> sortedOrder;
    sortedOrder.resize(5);
    sortedOrder[0] = tx3.GetHash().ToString(); // 0
    sortedOrder[1] = tx5.GetHash().ToString(); // 10000
    sortedOrder[2] = tx1.GetHash().ToString(); // 10000
    sortedOrder[3] = tx4.GetHash().ToString(); // 15000
    sortedOrder[4] = tx2.GetHash().ToString(); // 20000
    CheckSort<1>(pool, sortedOrder);

    /* low fee but with high fee child */
    /* tx6 -> tx7 -> tx8, tx9 -> tx10 */
    CMutableTransaction tx6 = CMutableTransaction();
    tx6.vout.resize(1);
    tx6.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx6.vout[0].nValue = 20 * COIN;
    pool.addUnchecked(tx6.GetHash(), entry.Fee(0LL).FromTx(tx6));
    BOOST_CHECK_EQUAL(pool.size(), 6);
    // Check that at this point, tx6 is sorted low
    sortedOrder.insert(sortedOrder.begin(), tx6.GetHash().ToString());
    CheckSort<1>(pool, sortedOrder);

    CTxMemPool::setEntries setAncestors;
    setAncestors.insert(pool.mapTx.find(tx6.GetHash()));
    CMutableTransaction tx7 = CMutableTransaction();
    tx7.vin.resize(1);
    tx7.vin[0].prevout = COutPoint(tx6.GetHash(), 0);
    tx7.vin[0].scriptSig = CScript() << OP_11;
    tx7.vout.resize(2);
    tx7.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx7.vout[0].nValue = 10 * COIN;
    tx7.vout[1].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx7.vout[1].nValue = 1 * COIN;

    CTxMemPool::setEntries setAncestorsCalculated;
    std::string dummy;
    BOOST_CHECK_EQUAL(pool.CalculateMemPoolAncestors(entry.Fee(2000000LL).FromTx(tx7), setAncestorsCalculated, 100, 1000000, 1000, 1000000, dummy), true);
    BOOST_CHECK(setAncestorsCalculated == setAncestors);

    pool.addUnchecked(tx7.GetHash(), entry.FromTx(tx7), setAncestors);
    BOOST_CHECK_EQUAL(pool.size(), 7);

    // Now tx6 should be sorted higher (high fee child): tx7, tx6, tx2, ...
    sortedOrder.erase(sortedOrder.begin());
    sortedOrder.push_back(tx6.GetHash().ToString());
    sortedOrder.push_back(tx7.GetHash().ToString());
    CheckSort<1>(pool, sortedOrder);

    /* low fee child of tx7 */
    CMutableTransaction tx8 = CMutableTransaction();
    tx8.vin.resize(1);
    tx8.vin[0].prevout = COutPoint(tx7.GetHash(), 0);
    tx8.vin[0].scriptSig = CScript() << OP_11;
    tx8.vout.resize(1);
    tx8.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx8.vout[0].nValue = 10 * COIN;
    setAncestors.insert(pool.mapTx.find(tx7.GetHash()));
    pool.addUnchecked(tx8.GetHash(), entry.Fee(0LL).Time(2).FromTx(tx8), setAncestors);

    // Now tx8 should be sorted low, but tx6/tx both high
    sortedOrder.insert(sortedOrder.begin(), tx8.GetHash().ToString());
    CheckSort<1>(pool, sortedOrder);

    /* low fee child of tx7 */
    CMutableTransaction tx9 = CMutableTransaction();
    tx9.vin.resize(1);
    tx9.vin[0].prevout = COutPoint(tx7.GetHash(), 1);
    tx9.vin[0].scriptSig = CScript() << OP_11;
    tx9.vout.resize(1);
    tx9.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx9.vout[0].nValue = 1 * COIN;
    pool.addUnchecked(tx9.GetHash(), entry.Fee(0LL).Time(3).FromTx(tx9), setAncestors);

    // tx9 should be sorted low
    BOOST_CHECK_EQUAL(pool.size(), 9);
    sortedOrder.insert(sortedOrder.begin(), tx9.GetHash().ToString());
    CheckSort<1>(pool, sortedOrder);

    std::vector<std::string> snapshotOrder = sortedOrder;

    setAncestors.insert(pool.mapTx.find(tx8.GetHash()));
    setAncestors.insert(pool.mapTx.find(tx9.GetHash()));
    /* tx10 depends on tx8 and tx9 and has a high fee*/
    CMutableTransaction tx10 = CMutableTransaction();
    tx10.vin.resize(2);
    tx10.vin[0].prevout = COutPoint(tx8.GetHash(), 0);
    tx10.vin[0].scriptSig = CScript() << OP_11;
    tx10.vin[1].prevout = COutPoint(tx9.GetHash(), 0);
    tx10.vin[1].scriptSig = CScript() << OP_11;
    tx10.vout.resize(1);
    tx10.vout[0].scriptPubKey = CScript() << OP_11 << OP_EQUAL;
    tx10.vout[0].nValue = 10 * COIN;

    setAncestorsCalculated.clear();
    BOOST_CHECK_EQUAL(pool.CalculateMemPoolAncestors(entry.Fee(200000LL).Time(4).FromTx(tx10), setAncestorsCalculated, 100, 1000000, 1000, 1000000, dummy), true);
    BOOST_CHECK(setAncestorsCalculated == setAncestors);

    pool.addUnchecked(tx10.GetHash(), entry.FromTx(tx10), setAncestors);

    /**
     *  tx8 and tx9 should both now be sorted higher
     *  Final order after tx10 is added:
     *
     *  tx3 = 0 (1)
     *  tx5 = 10000 (1)
     *  tx1 = 10000 (1)
     *  tx4 = 15000 (1)
     *  tx2 = 20000 (1)
     *  tx9 = 200k (2 txs)
     *  tx8 = 200k (2 txs)
     *  tx10 = 200k (1 tx)
     *  tx6 = 2.2M (5 txs)
     *  tx7 = 2.2M (4 txs)
     */
    sortedOrder.erase(sortedOrder.begin(), sortedOrder.begin()+2); // take out tx9, tx8 from the beginning
    sortedOrder.insert(sortedOrder.begin()+5, tx9.GetHash().ToString());
    sortedOrder.insert(sortedOrder.begin()+6, tx8.GetHash().ToString());
    sortedOrder.insert(sortedOrder.begin()+7, tx10.GetHash().ToString()); // tx10 is just before tx6
    CheckSort<1>(pool, sortedOrder);

    // there should be 10 transactions in the mempool
    BOOST_CHECK_EQUAL(pool.size(), 10);

    // Now try removing tx10 and verify the sort order returns to normal
    std::list<CTransaction> removed;
    pool.remove(pool.mapTx.find(tx10.GetHash())->GetTx(), removed, true);
    CheckSort<1>(pool, snapshotOrder);

    pool.remove(pool.mapTx.find(tx9.GetHash())->GetTx(), removed, true);
    pool.remove(pool.mapTx.find(tx8.GetHash())->GetTx(), removed, true);
    /* Now check the sort on the mining score index.
     * Final order should be:
     *
     * tx7 (2M)
     * tx2 (20k)
     * tx4 (15000)
     * tx1/tx5 (10000)
     * tx3/6 (0)
     * (Ties resolved by hash)
     */
    sortedOrder.clear();
    sortedOrder.push_back(tx7.GetHash().ToString());
    sortedOrder.push_back(tx2.GetHash().ToString());
    sortedOrder.push_back(tx4.GetHash().ToString());
    if (tx1.GetHash() < tx5.GetHash()) {
        sortedOrder.push_back(tx5.GetHash().ToString());
        sortedOrder.push_back(tx1.GetHash().ToString());
    } else {
        sortedOrder.push_back(tx1.GetHash().ToString());
        sortedOrder.push_back(tx5.GetHash().ToString());
    }
    if (tx3.GetHash() < tx6.GetHash()) {
        sortedOrder.push_back(tx6.GetHash().ToString());
        sortedOrder.push_back(tx3.GetHash().ToString());
    } else {
        sortedOrder.push_back(tx3.GetHash().ToString());
        sortedOrder.push_back(tx6.GetHash().ToString());
    }
    CheckSort<3>(pool, sortedOrder);
}


BOOST_AUTO_TEST_CASE(MempoolSizeLimitTest)
{
    CTxMemPool pool(CFeeRate(1000));
    TestMemPoolEntryHelper entry;
    entry.dPriority = 10.0;

    CMutableTransaction tx1 = CMutableTransaction();
    tx1.vin.resize(1);
    tx1.vin[0].scriptSig = CScript() << OP_1;
    tx1.vout.resize(1);
    tx1.vout[0].scriptPubKey = CScript() << OP_1 << OP_EQUAL;
    tx1.vout[0].nValue = 10 * COIN;
    pool.addUnchecked(tx1.GetHash(), entry.Fee(10000LL).FromTx(tx1, &pool));

    CMutableTransaction tx2 = CMutableTransaction();
    tx2.vin.resize(1);
    tx2.vin[0].scriptSig = CScript() << OP_2;
    tx2.vout.resize(1);
    tx2.vout[0].scriptPubKey = CScript() << OP_2 << OP_EQUAL;
    tx2.vout[0].nValue = 10 * COIN;
    pool.addUnchecked(tx2.GetHash(), entry.Fee(5000LL).FromTx(tx2, &pool));

    pool.TrimToSize(pool.DynamicMemoryUsage()); // should do nothing
    BOOST_CHECK(pool.exists(tx1.GetHash()));
    BOOST_CHECK(pool.exists(tx2.GetHash()));

    pool.TrimToSize(pool.DynamicMemoryUsage() * 3 / 4); // should remove the lower-feerate transaction
    BOOST_CHECK(pool.exists(tx1.GetHash()));
    BOOST_CHECK(!pool.exists(tx2.GetHash()));

    pool.addUnchecked(tx2.GetHash(), entry.FromTx(tx2, &pool));
    CMutableTransaction tx3 = CMutableTransaction();
    tx3.vin.resize(1);
    tx3.vin[0].prevout = COutPoint(tx2.GetHash(), 0);
    tx3.vin[0].scriptSig = CScript() << OP_2;
    tx3.vout.resize(1);
    tx3.vout[0].scriptPubKey = CScript() << OP_3 << OP_EQUAL;
    tx3.vout[0].nValue = 10 * COIN;
    pool.addUnchecked(tx3.GetHash(), entry.Fee(20000LL).FromTx(tx3, &pool));

    pool.TrimToSize(pool.DynamicMemoryUsage() * 3 / 4); // tx3 should pay for tx2 (CPFP)
    BOOST_CHECK(!pool.exists(tx1.GetHash()));
    BOOST_CHECK(pool.exists(tx2.GetHash()));
    BOOST_CHECK(pool.exists(tx3.GetHash()));

    pool.TrimToSize(::GetSerializeSize(CTransaction(tx1), SER_NETWORK, PROTOCOL_VERSION)); // mempool is limited to tx1's size in memory usage, so nothing fits
    BOOST_CHECK(!pool.exists(tx1.GetHash()));
    BOOST_CHECK(!pool.exists(tx2.GetHash()));
    BOOST_CHECK(!pool.exists(tx3.GetHash()));

    CFeeRate maxFeeRateRemoved(25000, ::GetSerializeSize(CTransaction(tx3), SER_NETWORK, PROTOCOL_VERSION) + ::GetSerializeSize(CTransaction(tx2), SER_NETWORK, PROTOCOL_VERSION));
    BOOST_CHECK_EQUAL(pool.GetMinFee(1).GetFeePerK(), maxFeeRateRemoved.GetFeePerK() + 1000);

    CMutableTransaction tx4 = CMutableTransaction();
    tx4.vin.resize(2);
    tx4.vin[0].prevout.SetNull();
    tx4.vin[0].scriptSig = CScript() << OP_4;
    tx4.vin[1].prevout.SetNull();
    tx4.vin[1].scriptSig = CScript() << OP_4;
    tx4.vout.resize(2);
    tx4.vout[0].scriptPubKey = CScript() << OP_4 << OP_EQUAL;
    tx4.vout[0].nValue = 10 * COIN;
    tx4.vout[1].scriptPubKey = CScript() << OP_4 << OP_EQUAL;
    tx4.vout[1].nValue = 10 * COIN;

    CMutableTransaction tx5 = CMutableTransaction();
    tx5.vin.resize(2);
    tx5.vin[0].prevout = COutPoint(tx4.GetHash(), 0);
    tx5.vin[0].scriptSig = CScript() << OP_4;
    tx5.vin[1].prevout.SetNull();
    tx5.vin[1].scriptSig = CScript() << OP_5;
    tx5.vout.resize(2);
    tx5.vout[0].scriptPubKey = CScript() << OP_5 << OP_EQUAL;
    tx5.vout[0].nValue = 10 * COIN;
    tx5.vout[1].scriptPubKey = CScript() << OP_5 << OP_EQUAL;
    tx5.vout[1].nValue = 10 * COIN;

    CMutableTransaction tx6 = CMutableTransaction();
    tx6.vin.resize(2);
    tx6.vin[0].prevout = COutPoint(tx4.GetHash(), 1);
    tx6.vin[0].scriptSig = CScript() << OP_4;
    tx6.vin[1].prevout.SetNull();
    tx6.vin[1].scriptSig = CScript() << OP_6;
    tx6.vout.resize(2);
    tx6.vout[0].scriptPubKey = CScript() << OP_6 << OP_EQUAL;
    tx6.vout[0].nValue = 10 * COIN;
    tx6.vout[1].scriptPubKey = CScript() << OP_6 << OP_EQUAL;
    tx6.vout[1].nValue = 10 * COIN;

    CMutableTransaction tx7 = CMutableTransaction();
    tx7.vin.resize(2);
    tx7.vin[0].prevout = COutPoint(tx5.GetHash(), 0);
    tx7.vin[0].scriptSig = CScript() << OP_5;
    tx7.vin[1].prevout = COutPoint(tx6.GetHash(), 0);
    tx7.vin[1].scriptSig = CScript() << OP_6;
    tx7.vout.resize(2);
    tx7.vout[0].scriptPubKey = CScript() << OP_7 << OP_EQUAL;
    tx7.vout[0].nValue = 10 * COIN;
    tx7.vout[1].scriptPubKey = CScript() << OP_7 << OP_EQUAL;
    tx7.vout[1].nValue = 10 * COIN;

    pool.addUnchecked(tx4.GetHash(), entry.Fee(7000LL).FromTx(tx4, &pool));
    pool.addUnchecked(tx5.GetHash(), entry.Fee(1000LL).FromTx(tx5, &pool));
    pool.addUnchecked(tx6.GetHash(), entry.Fee(1100LL).FromTx(tx6, &pool));
    pool.addUnchecked(tx7.GetHash(), entry.Fee(9000LL).FromTx(tx7, &pool));

    // we only require this remove, at max, 2 txn, because its not clear what we're really optimizing for aside from that
    pool.TrimToSize(pool.DynamicMemoryUsage() - 1);
    BOOST_CHECK(pool.exists(tx4.GetHash()));
    BOOST_CHECK(pool.exists(tx6.GetHash()));
    BOOST_CHECK(!pool.exists(tx7.GetHash()));

    if (!pool.exists(tx5.GetHash()))
        pool.addUnchecked(tx5.GetHash(), entry.Fee(1000LL).FromTx(tx5, &pool));
    pool.addUnchecked(tx7.GetHash(), entry.Fee(9000LL).FromTx(tx7, &pool));

    pool.TrimToSize(pool.DynamicMemoryUsage() / 2); // should maximize mempool size by only removing 5/7
    BOOST_CHECK(pool.exists(tx4.GetHash()));
    BOOST_CHECK(!pool.exists(tx5.GetHash()));
    BOOST_CHECK(pool.exists(tx6.GetHash()));
    BOOST_CHECK(!pool.exists(tx7.GetHash()));

    pool.addUnchecked(tx5.GetHash(), entry.Fee(1000LL).FromTx(tx5, &pool));
    pool.addUnchecked(tx7.GetHash(), entry.Fee(9000LL).FromTx(tx7, &pool));

    std::vector<CTransaction> vtx;
    std::list<CTransaction> conflicts;
    SetMockTime(42);
    SetMockTime(42 + CTxMemPool::ROLLING_FEE_HALFLIFE);
    BOOST_CHECK_EQUAL(pool.GetMinFee(1).GetFeePerK(), maxFeeRateRemoved.GetFeePerK() + 1000);
    // ... we should keep the same min fee until we get a block
    pool.removeForBlock(vtx, 1, conflicts);
    SetMockTime(42 + 2*CTxMemPool::ROLLING_FEE_HALFLIFE);
    BOOST_CHECK_EQUAL(pool.GetMinFee(1).GetFeePerK(), (maxFeeRateRemoved.GetFeePerK() + 1000)/2);
    // ... then feerate should drop 1/2 each halflife

    SetMockTime(42 + 2*CTxMemPool::ROLLING_FEE_HALFLIFE + CTxMemPool::ROLLING_FEE_HALFLIFE/2);
    BOOST_CHECK_EQUAL(pool.GetMinFee(pool.DynamicMemoryUsage() * 5 / 2).GetFeePerK(), (maxFeeRateRemoved.GetFeePerK() + 1000)/4);
    // ... with a 1/2 halflife when mempool is < 1/2 its target size

    SetMockTime(42 + 2*CTxMemPool::ROLLING_FEE_HALFLIFE + CTxMemPool::ROLLING_FEE_HALFLIFE/2 + CTxMemPool::ROLLING_FEE_HALFLIFE/4);
    BOOST_CHECK_EQUAL(pool.GetMinFee(pool.DynamicMemoryUsage() * 9 / 2).GetFeePerK(), (maxFeeRateRemoved.GetFeePerK() + 1000)/8);
    // ... with a 1/4 halflife when mempool is < 1/4 its target size

    SetMockTime(42 + 7*CTxMemPool::ROLLING_FEE_HALFLIFE + CTxMemPool::ROLLING_FEE_HALFLIFE/2 + CTxMemPool::ROLLING_FEE_HALFLIFE/4);
    BOOST_CHECK_EQUAL(pool.GetMinFee(1).GetFeePerK(), 1000);
    // ... but feerate should never drop below 1000

    SetMockTime(42 + 8*CTxMemPool::ROLLING_FEE_HALFLIFE + CTxMemPool::ROLLING_FEE_HALFLIFE/2 + CTxMemPool::ROLLING_FEE_HALFLIFE/4);
    BOOST_CHECK_EQUAL(pool.GetMinFee(1).GetFeePerK(), 0);
    // ... unless it has gone all the way to 0 (after getting past 1000/2)

    SetMockTime(0);
}

BOOST_AUTO_TEST_CASE(MempoolFeeComparatorOrderingAndEmptyTrimTest)
{
    // M-2: CompareTxMemPoolEntryByFee must satisfy strict weak ordering on equal fees/timestamps,
    // and TrimToSize(0) on empty or populated pools must terminate cleanly.
    CTxMemPool emptyPool(CFeeRate(0));
    emptyPool.TrimToSize(0);
    BOOST_CHECK_EQUAL(emptyPool.size(), 0U);

    TestMemPoolEntryHelper entry;
    std::vector<CTxMemPoolEntry> entries;
    for (int i = 0; i < 4; ++i) {
        CMutableTransaction mtx;
        mtx.vin.resize(1);
        mtx.vin[0].prevout = COutPoint(uint256S("0x1111"), i);
        mtx.vin[0].scriptSig = CScript() << OP_1;
        mtx.vout.resize(1);
        mtx.vout[0].nValue = 1 * COIN;
        mtx.vout[0].scriptPubKey = CScript() << OP_TRUE;
        entries.push_back(entry.Fee(1000LL).Time(1700000000LL + (i / 2)).FromTx(mtx));
    }

    CompareTxMemPoolEntryByFee cmp;
    for (size_t i = 0; i < entries.size(); ++i) {
        BOOST_CHECK(!cmp(entries[i], entries[i])); // Irreflexivity
        for (size_t j = 0; j < entries.size(); ++j) {
            if (i != j) {
                BOOST_CHECK(cmp(entries[i], entries[j]) != cmp(entries[j], entries[i])); // Asymmetry + total order on distinct hashes
            }
            for (size_t k = 0; k < entries.size(); ++k) {
                if (cmp(entries[i], entries[j]) && cmp(entries[j], entries[k])) {
                    BOOST_CHECK(cmp(entries[i], entries[k])); // Transitivity
                }
            }
        }
    }

    CTxMemPool pool(CFeeRate(0));
    for (const auto& e : entries) {
        pool.addUnchecked(e.GetTx().GetHash(), e);
    }
    BOOST_CHECK_EQUAL(pool.size(), 4U);
    pool.TrimToSize(0);
    BOOST_CHECK_EQUAL(pool.size(), 0U);
    pool.TrimToSize(0);
    BOOST_CHECK_EQUAL(pool.size(), 0U);
}

BOOST_AUTO_TEST_CASE(MempoolDumpLoadPersistenceTest)
{
    mempool.clear();

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint fundingOutpoint(GetRandHash(), 0);
    const COutPoint expiredOutpoint(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundingOutpoint, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(expiredOutpoint, Coin(CTxOut(10 * COIN, spk), 1, false, false), true);
    }

    auto makeSignedTx = [&](const COutPoint& inOut, const CAmount inVal, const CAmount outVal) -> CTransaction {
        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(inOut);
        mtx.vout.emplace_back(outVal, spk);
        BOOST_REQUIRE(SignSignature(keystore, spk, mtx, 0, inVal, SIGHASH_ALL));
        return CTransaction(mtx);
    };

    const CTransaction txParent = makeSignedTx(fundingOutpoint, 50 * COIN, 49 * COIN);
    const CTransaction txChild = makeSignedTx(COutPoint(txParent.GetHash(), 0), 49 * COIN, 48 * COIN);
    const CTransaction txExpired = makeSignedTx(expiredOutpoint, 10 * COIN, 9 * COIN);

    const int64_t now = GetTime();
    const int64_t tParent = now - 120;
    const int64_t tChild = now - 60;
    const int64_t tExpired = now - (DEFAULT_MEMPOOL_EXPIRY * 60 * 60 + 600);
    const CAmount kParentFeeDelta = 50000;

    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPoolWithTime(mempool, state, txParent, false, nullptr, tParent, true, false, false));
        BOOST_REQUIRE(AcceptToMemoryPoolWithTime(mempool, state, txChild, false, nullptr, tChild, true, false, false));
        BOOST_REQUIRE(AcceptToMemoryPoolWithTime(mempool, state, txExpired, false, nullptr, tExpired, true, false, false));
    }
    mempool.PrioritiseTransaction(txParent.GetHash(), txParent.GetHash().ToString(), 0.0, kParentFeeDelta);
    BOOST_CHECK_EQUAL(mempool.size(), 3U);

    const fs::path dumpPath = GetDataDir() / "test_mempool_persist.dat";
    BOOST_REQUIRE(DumpMempool(mempool, dumpPath));
    BOOST_CHECK(fs::exists(dumpPath));

    mempool.clear();
    mempool.ClearPrioritisation(txParent.GetHash());
    BOOST_CHECK_EQUAL(mempool.size(), 0U);

    // Reloading must restore parent + child (preserving nTime & feeDelta) and drop expired tx
    BOOST_REQUIRE(LoadMempool(mempool, dumpPath));
    BOOST_CHECK_EQUAL(mempool.size(), 2U);
    BOOST_CHECK(mempool.exists(txParent.GetHash()));
    BOOST_CHECK(mempool.exists(txChild.GetHash()));
    BOOST_CHECK(!mempool.exists(txExpired.GetHash()));

    {
        LOCK(mempool.cs);
        auto itP = mempool.mapTx.find(txParent.GetHash());
        auto itC = mempool.mapTx.find(txChild.GetHash());
        BOOST_REQUIRE(itP != mempool.mapTx.end());
        BOOST_REQUIRE(itC != mempool.mapTx.end());
        BOOST_CHECK_EQUAL(itP->GetTime(), tParent);
        BOOST_CHECK_EQUAL(itC->GetTime(), tChild);
        BOOST_CHECK_EQUAL(itP->GetModifiedFee(), itP->GetFee() + kParentFeeDelta);
    }

    // Wrong dump version must be rejected cleanly without disturbing mempool
    const fs::path badVerPath = GetDataDir() / "test_mempool_badver.dat";
    {
        CAutoFile fileout(fsbridge::fopen(badVerPath, "wb"), SER_DISK, CLIENT_VERSION);
        BOOST_REQUIRE(!fileout.IsNull());
        fileout << uint64_t{999};
        fileout << uint64_t{0};
    }
    BOOST_CHECK(!LoadMempool(mempool, badVerPath));
    BOOST_CHECK_EQUAL(mempool.size(), 2U);

    // Missing file returns false cleanly
    const fs::path missingPath = GetDataDir() / "does_not_exist_mempool.dat";
    BOOST_CHECK(!LoadMempool(mempool, missingPath));

    mempool.clear();
    mempool.ClearPrioritisation(txParent.GetHash());
    boost::system::error_code ec;
    fs::remove(dumpPath, ec);
    fs::remove(badVerPath, ec);
}

BOOST_AUTO_TEST_CASE(bip125_rbf_optin_and_fullrbf_rules)
{
    mempool.clear();
    const bool hadFullRbf = mapArgs.count("-mempoolfullrbf") > 0;
    const std::string prevFullRbf = hadFullRbf ? mapArgs["-mempoolfullrbf"] : "";

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint fundOut1(GetRandHash(), 0);
    const COutPoint fundOut2(GetRandHash(), 0);
    const COutPoint fundOut3(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundOut1, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(fundOut2, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(fundOut3, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
    }

    auto makeTx = [&](const std::vector<std::pair<COutPoint, CAmount>>& inputs,
                      CAmount outAmount, uint32_t seq, int32_t version = 2) -> CTransaction {
        CMutableTransaction mtx;
        mtx.nVersion = version;
        for (const auto& inp : inputs) {
            mtx.vin.emplace_back(inp.first, CScript(), seq);
        }
        mtx.vout.emplace_back(outAmount, spk);
        for (size_t i = 0; i < inputs.size(); ++i) {
            BOOST_REQUIRE(SignSignature(keystore, spk, mtx, static_cast<unsigned int>(i), inputs[i].second, SIGHASH_ALL));
        }
        return CTransaction(mtx);
    };

    // 1. With -mempoolfullrbf=0, a final tx (SEQUENCE_FINAL) cannot be replaced
    mapArgs["-mempoolfullrbf"] = "0";
    const CTransaction txFinal = makeTx({{fundOut1, 50 * COIN}}, 50 * COIN - 20000, CTxIn::SEQUENCE_FINAL);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txFinal, false, nullptr));
    }
    const CTransaction txFinalBump = makeTx({{fundOut1, 50 * COIN}}, 50 * COIN - 100000, CTxIn::SEQUENCE_FINAL);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, txFinalBump, false, nullptr));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "txn-mempool-conflict");
    }

    // 2. Switching to -mempoolfullrbf=1 allows replacing final tx when BIP-125 fee rules hold
    mapArgs["-mempoolfullrbf"] = "1";
    // Reject if fee bump < incrementalRelayFee or feerate doesn't strictly exceed
    const CTransaction txLowBump = makeTx({{fundOut1, 50 * COIN}}, 50 * COIN - 20050, CTxIn::SEQUENCE_FINAL);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, txLowBump, false, nullptr));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "insufficient fee");
    }
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txFinalBump, false, nullptr));
        BOOST_CHECK(!mempool.exists(txFinal.GetHash()));
        BOOST_CHECK(mempool.exists(txFinalBump.GetHash()));
    }

    // 3. Opt-in tx works even with -mempoolfullrbf=0
    mapArgs["-mempoolfullrbf"] = "0";
    const CTransaction txOptIn = makeTx({{fundOut2, 50 * COIN}}, 50 * COIN - 20000, MAX_BIP125_RBF_SEQUENCE);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txOptIn, false, nullptr));
    }
    // Unconfirmed parent tx3 cannot be added as a new unconfirmed input by a replacement (BIP-125 rule #2)
    const CTransaction txUnconf = makeTx({{fundOut3, 50 * COIN}}, 50 * COIN - 20000, MAX_BIP125_RBF_SEQUENCE);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txUnconf, false, nullptr));
    }
    const CTransaction txRule2Bad = makeTx({{fundOut2, 50 * COIN}, {COutPoint(txUnconf.GetHash(), 0), 50 * COIN - 20000}},
                                           100 * COIN - 220000, MAX_BIP125_RBF_SEQUENCE);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, txRule2Bad, false, nullptr));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "replacement-adds-unconfirmed");
    }

    const CTransaction txOptInBump = makeTx({{fundOut2, 50 * COIN}}, 50 * COIN - 120000, MAX_BIP125_RBF_SEQUENCE);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txOptInBump, false, nullptr));
        BOOST_CHECK(!mempool.exists(txOptIn.GetHash()));
        BOOST_CHECK(mempool.exists(txOptInBump.GetHash()));
    }

    // 4. Zero-Coin PoW registration shape is never replaceable
    CMutableTransaction mtxZero;
    mtxZero.nVersion = 2;
    mtxZero.vin.resize(1);
    mtxZero.vin[0].prevout = COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    mtxZero.vin[0].nSequence = 0;
    const CScript zeroPoWScript = CScript()
        << std::vector<unsigned char>{1, 2, 3, 4}
        << ToByteVector(uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))
        << ToByteVector(key.GetPubKey())
        << OP_DROP << OP_DROP << OP_DROP
        << CScriptNum(100) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
        << OP_DUP << OP_HASH160 << ToByteVector(key.GetPubKey().GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    mtxZero.vout.emplace_back(0, zeroPoWScript);
    const CTransaction txZero(mtxZero);
    BOOST_REQUIRE(IsZeroCoinPoWTransaction(txZero));
    BOOST_CHECK(!IsReplaceableByPolicy(txZero, mempool, true));

    if (hadFullRbf) {
        mapArgs["-mempoolfullrbf"] = prevFullRbf;
    } else {
        mapArgs.erase("-mempoolfullrbf");
    }
    mempool.clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(fundOut1);
        pcoinsTip->SpendCoin(fundOut2);
        pcoinsTip->SpendCoin(fundOut3);
    }
}

BOOST_AUTO_TEST_CASE(truc_v3_and_sibling_eviction)
{
    BOOST_CHECK_EQUAL(static_cast<int32_t>(CTransaction::CURRENT_VERSION), 2);
    BOOST_CHECK_EQUAL(static_cast<int32_t>(TRUC_VERSION), 3);
    mempool.clear();

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint fundOut(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundOut, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
    }

    // 1. v3 parent P with 2 spendable outputs
    CMutableTransaction mtxP;
    mtxP.nVersion = TRUC_VERSION;
    mtxP.vin.emplace_back(fundOut, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxP.vout.emplace_back(25 * COIN, spk);
    mtxP.vout.emplace_back(25 * COIN - 20000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxP, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txP(mtxP);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txP, false, nullptr));
    }

    // 2. Non-v3 child cannot spend v3 parent
    CMutableTransaction mtxNonV3;
    mtxNonV3.nVersion = 2;
    mtxNonV3.vin.emplace_back(COutPoint(txP.GetHash(), 0));
    mtxNonV3.vout.emplace_back(25 * COIN - 20000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxNonV3, 0, 25 * COIN, SIGHASH_ALL));
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, CTransaction(mtxNonV3), false, nullptr));
        BOOST_CHECK(state.GetRejectReason().find("TRUC-violation") != std::string::npos);
    }

    // 3. Oversize v3 child (> 4000 WU) is rejected
    CMutableTransaction mtxHugeChild;
    mtxHugeChild.nVersion = TRUC_VERSION;
    mtxHugeChild.vin.emplace_back(COutPoint(txP.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    for (int i = 0; i < 36; ++i) {
        mtxHugeChild.vout.emplace_back(0.5 * COIN, spk);
    }
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxHugeChild, 0, 25 * COIN, SIGHASH_ALL));
    BOOST_REQUIRE_GT(GetTransactionWeight(CTransaction(mtxHugeChild)), TRUC_CHILD_MAX_WEIGHT);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, CTransaction(mtxHugeChild), false, nullptr));
        BOOST_CHECK(state.GetRejectReason().find("TRUC-violation") != std::string::npos);
    }

    // 4. Valid v3 child C1 spending P:0
    CMutableTransaction mtxC1;
    mtxC1.nVersion = TRUC_VERSION;
    mtxC1.vin.emplace_back(COutPoint(txP.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxC1.vout.emplace_back(25 * COIN - 20000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxC1, 0, 25 * COIN, SIGHASH_ALL));
    const CTransaction txC1(mtxC1);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txC1, false, nullptr));
    }

    // 5. v3 grandchild GC spending C1:0 exceeds TRUC depth limit (2)
    CMutableTransaction mtxGC;
    mtxGC.nVersion = TRUC_VERSION;
    mtxGC.vin.emplace_back(COutPoint(txC1.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxGC.vout.emplace_back(25 * COIN - 40000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxGC, 0, 25 * COIN - 20000, SIGHASH_ALL));
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, CTransaction(mtxGC), false, nullptr));
        BOOST_CHECK(state.GetRejectReason().find("TRUC-violation") != std::string::npos);
    }

    // 6. TRUC sibling eviction: C2 spends P:1 (disjoint from C1's input P:0) with higher fee -> evicts C1
    CMutableTransaction mtxC2;
    mtxC2.nVersion = TRUC_VERSION;
    mtxC2.vin.emplace_back(COutPoint(txP.GetHash(), 1), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxC2.vout.emplace_back(25 * COIN - 120000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxC2, 0, 25 * COIN - 20000, SIGHASH_ALL));
    const CTransaction txC2(mtxC2);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txC2, false, nullptr));
        BOOST_CHECK(mempool.exists(txP.GetHash()));
        BOOST_CHECK(!mempool.exists(txC1.GetHash()));
        BOOST_CHECK(mempool.exists(txC2.GetHash()));
    }

    mempool.clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(fundOut);
    }
}

BOOST_AUTO_TEST_CASE(package_1p1c_and_ephemeral_anchors)
{
    mempool.clear();

    const CScript anchorScript = GetPayToAnchorScript();
    BOOST_CHECK(anchorScript.IsPayToAnchor());
    BOOST_CHECK_EQUAL(anchorScript.size(), 4U);
    BOOST_CHECK_EQUAL(CTxOut(0, anchorScript).GetDustThreshold(CFeeRate(1000)), 240);
    BOOST_CHECK(!CTxOut(240, anchorScript).IsDust(CFeeRate(1000)));
    BOOST_CHECK(CTxOut(0, anchorScript).IsDust(CFeeRate(1000)));

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint fundParent(GetRandHash(), 0);
    const COutPoint fundChildFee(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundParent, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(fundChildFee, Coin(CTxOut(10 * COIN, spk), 1, false, false), true);
    }

    // 0-fee v3 parent with 0-sat P2A anchor output
    CMutableTransaction mtxP;
    mtxP.nVersion = TRUC_VERSION;
    mtxP.vin.emplace_back(fundParent, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxP.vout.emplace_back(50 * COIN, spk);
    mtxP.vout.emplace_back(0, anchorScript);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxP, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txP(mtxP);

    // Standalone acceptance fails because of ephemeral dust / 0-fee
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, txP, false, nullptr));
    }

    // Child spending P:0 without spending P:1 (ephemeral anchor) must fail with missing-ephemeral-spends
    CMutableTransaction mtxChildMissingAnchor;
    mtxChildMissingAnchor.nVersion = TRUC_VERSION;
    mtxChildMissingAnchor.vin.emplace_back(COutPoint(txP.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxChildMissingAnchor.vout.emplace_back(50 * COIN - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxChildMissingAnchor, 0, 50 * COIN, SIGHASH_ALL));
    {
        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        BOOST_CHECK(!AcceptPackage(mempool, {txP, CTransaction(mtxChildMissingAnchor)}, res, false));
        BOOST_REQUIRE_EQUAL(res.txResults.size(), 1U);
        BOOST_CHECK_EQUAL(res.txResults[0].rejectReason, "missing-ephemeral-spends");
    }

    // Non-zero fee parent with ephemeral dust must fail with ephemeral-dust-nonzero-fee
    CMutableTransaction mtxNonZeroP = mtxP;
    mtxNonZeroP.vout[0].nValue = 50 * COIN - 1000;
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxNonZeroP, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txNonZeroP(mtxNonZeroP);
    CMutableTransaction mtxChildNonZeroP;
    mtxChildNonZeroP.nVersion = TRUC_VERSION;
    mtxChildNonZeroP.vin.emplace_back(COutPoint(txNonZeroP.GetHash(), 1), CScript(), MAX_BIP125_RBF_SEQUENCE); // P2A anchor
    mtxChildNonZeroP.vin.emplace_back(fundChildFee, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxChildNonZeroP.vout.emplace_back(10 * COIN - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxChildNonZeroP, 1, 10 * COIN, SIGHASH_ALL));
    {
        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        BOOST_CHECK(!AcceptPackage(mempool, {txNonZeroP, CTransaction(mtxChildNonZeroP)}, res, false));
        BOOST_REQUIRE_EQUAL(res.txResults.size(), 1U);
        BOOST_CHECK_EQUAL(res.txResults[0].rejectReason, "ephemeral-dust-nonzero-fee");
    }

    // Valid 1P1C with 0-fee v3 parent + child spending P2A anchor + fee-bumping input succeeds atomically
    CMutableTransaction mtxC;
    mtxC.nVersion = TRUC_VERSION;
    mtxC.vin.emplace_back(COutPoint(txP.GetHash(), 1), CScript(), MAX_BIP125_RBF_SEQUENCE); // keyless P2A anchor
    mtxC.vin.emplace_back(fundChildFee, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxC.vout.emplace_back(10 * COIN - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxC, 1, 10 * COIN, SIGHASH_ALL));
    const CTransaction txC(mtxC);
    {
        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        std::vector<CTransaction> accepted;
        BOOST_REQUIRE(AcceptPackage(mempool, {txP, txC}, res, false, CFeeRate(0), &accepted));
        BOOST_CHECK(res.fSuccess);
        BOOST_CHECK_EQUAL(res.packageMsg, "success");
        BOOST_CHECK_EQUAL(res.txResults.size(), 2U);
        BOOST_CHECK_EQUAL(accepted.size(), 2U);
        BOOST_CHECK(mempool.exists(txP.GetHash()));
        BOOST_CHECK(mempool.exists(txC.GetHash()));
    }

    mempool.clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(fundParent);
        pcoinsTip->SpendCoin(fundChildFee);
    }
}

BOOST_AUTO_TEST_CASE(accept_package_descendant_limit_and_truc_security)
{
    mempool.clear();

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());
    const CScript anchorScript = GetPayToAnchorScript();

    // Part A: Child's non-parent root mempool input must enforce exact descendant limits
    // without leaving inconsistent mapLinks/descendant counters across 1P1C acceptance/removal.
    const COutPoint fundRoot(GetRandHash(), 0);
    std::vector<COutPoint> fundParents(25);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundRoot, Coin(CTxOut(30 * COIN, spk), 1, false, false), true);
        for (size_t k = 0; k < fundParents.size(); ++k) {
            fundParents[k] = COutPoint(GetRandHash(), 0);
            pcoinsTip->AddCoin(fundParents[k], Coin(CTxOut(5 * COIN, spk), 1, false, false), true);
        }
    }

    CMutableTransaction mtxRoot;
    mtxRoot.nVersion = 2;
    mtxRoot.vin.emplace_back(fundRoot, CScript(), MAX_BIP125_RBF_SEQUENCE);
    for (size_t k = 0; k < 25; ++k) {
        mtxRoot.vout.emplace_back(1 * COIN, spk);
    }
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxRoot, 0, 30 * COIN, SIGHASH_ALL));
    const CTransaction txRoot(mtxRoot);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txRoot, false, nullptr));
    }

    std::vector<CTransaction> acceptedChildren;
    for (size_t k = 0; k < 25; ++k) {
        CMutableTransaction mtxP;
        mtxP.nVersion = 2;
        mtxP.vin.emplace_back(fundParents[k], CScript(), MAX_BIP125_RBF_SEQUENCE);
        mtxP.vout.emplace_back(5 * COIN, spk); // 0-fee parent requires 1P1C package path
        BOOST_REQUIRE(SignSignature(keystore, spk, mtxP, 0, 5 * COIN, SIGHASH_ALL));
        const CTransaction txP(mtxP);

        CMutableTransaction mtxC;
        mtxC.nVersion = 2;
        mtxC.vin.emplace_back(COutPoint(txP.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
        mtxC.vin.emplace_back(COutPoint(txRoot.GetHash(), static_cast<uint32_t>(k)), CScript(), MAX_BIP125_RBF_SEQUENCE);
        mtxC.vout.emplace_back(6 * COIN - 50000, spk);
        BOOST_REQUIRE(SignSignature(keystore, spk, mtxC, 0, 5 * COIN, SIGHASH_ALL));
        BOOST_REQUIRE(SignSignature(keystore, spk, mtxC, 1, 1 * COIN, SIGHASH_ALL));
        const CTransaction txC(mtxC);

        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        const bool ok = AcceptPackage(mempool, {txP, txC}, res, false);
        if (k < 24) {
            BOOST_REQUIRE(ok);
            BOOST_CHECK(mempool.exists(txP.GetHash()));
            BOOST_CHECK(mempool.exists(txC.GetHash()));
            acceptedChildren.push_back(txC);
        } else {
            // 25th child would push root txRoot to 26 descendants (> DEFAULT_DESCENDANT_LIMIT = 25)
            BOOST_CHECK(!ok);
            BOOST_CHECK(!mempool.exists(txP.GetHash()));
            BOOST_CHECK(!mempool.exists(txC.GetHash()));
            BOOST_REQUIRE_EQUAL(res.txResults.size(), 1U);
            BOOST_CHECK_EQUAL(res.txResults[0].rejectReason, "too-long-mempool-chain");
        }
    }

    {
        LOCK(mempool.cs);
        auto itRoot = mempool.mapTx.find(txRoot.GetHash());
        BOOST_REQUIRE(itRoot != mempool.mapTx.end());
        BOOST_CHECK_EQUAL(itRoot->GetCountWithDescendants(), 25U);
        for (const CTransaction& child : acceptedChildren) {
            std::list<CTransaction> removed;
            mempool.remove(child, removed, true);
        }
        BOOST_CHECK_EQUAL(itRoot->GetCountWithDescendants(), 1U);
    }

    mempool.clear();

    // Part B: Non-v3 1P1C package cannot spend an unconfirmed v3 (TRUC) mempool parent
    const COutPoint fundTruc(GetRandHash(), 0);
    const COutPoint fundNonTrucP(GetRandHash(), 0);
    const COutPoint fundNonTrucC(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundTruc, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(fundNonTrucP, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(fundNonTrucC, Coin(CTxOut(10 * COIN, spk), 1, false, false), true);
    }

    CMutableTransaction mtxTrucParent;
    mtxTrucParent.nVersion = TRUC_VERSION;
    mtxTrucParent.vin.emplace_back(fundTruc, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxTrucParent.vout.emplace_back(50 * COIN - 25000, spk);
    mtxTrucParent.vout.emplace_back(5000, anchorScript);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxTrucParent, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txTrucParent(mtxTrucParent);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, txTrucParent, false, nullptr));
    }

    // (b1) Non-v3 0-fee parent P_v2 spending txTrucParent's P2A anchor + non-v3 child C_v2
    CMutableTransaction mtxPv2FromTruc;
    mtxPv2FromTruc.nVersion = 2;
    mtxPv2FromTruc.vin.emplace_back(COutPoint(txTrucParent.GetHash(), 1), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxPv2FromTruc.vout.emplace_back(5000, anchorScript);
    const CTransaction txPv2FromTruc(mtxPv2FromTruc);

    CMutableTransaction mtxCv2FromTruc;
    mtxCv2FromTruc.nVersion = 2;
    mtxCv2FromTruc.vin.emplace_back(COutPoint(txPv2FromTruc.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxCv2FromTruc.vin.emplace_back(fundNonTrucC, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxCv2FromTruc.vout.emplace_back(10 * COIN + 5000 - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxCv2FromTruc, 1, 10 * COIN, SIGHASH_ALL));
    {
        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        BOOST_CHECK(!AcceptPackage(mempool, {txPv2FromTruc, CTransaction(mtxCv2FromTruc)}, res, false));
        BOOST_REQUIRE_EQUAL(res.txResults.size(), 1U);
        BOOST_CHECK(res.txResults[0].rejectReason.find("TRUC-violation") != std::string::npos);
    }

    // (b2) Non-v3 0-fee parent P_v2 + non-v3 child C_v2 additionally spending txTrucParent's P2A anchor
    CMutableTransaction mtxPv2Clean;
    mtxPv2Clean.nVersion = 2;
    mtxPv2Clean.vin.emplace_back(fundNonTrucP, CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxPv2Clean.vout.emplace_back(50 * COIN, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxPv2Clean, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txPv2Clean(mtxPv2Clean);

    CMutableTransaction mtxCv2Mixed;
    mtxCv2Mixed.nVersion = 2;
    mtxCv2Mixed.vin.emplace_back(COutPoint(txPv2Clean.GetHash(), 0), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxCv2Mixed.vin.emplace_back(COutPoint(txTrucParent.GetHash(), 1), CScript(), MAX_BIP125_RBF_SEQUENCE);
    mtxCv2Mixed.vout.emplace_back(50 * COIN + 5000 - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxCv2Mixed, 0, 50 * COIN, SIGHASH_ALL));
    {
        LOCK(cs_main);
        PackageMempoolAcceptResult res;
        BOOST_CHECK(!AcceptPackage(mempool, {txPv2Clean, CTransaction(mtxCv2Mixed)}, res, false));
        BOOST_REQUIRE_EQUAL(res.txResults.size(), 1U);
        BOOST_CHECK(res.txResults[0].rejectReason.find("TRUC-violation") != std::string::npos);
    }

    mempool.clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(fundRoot);
        for (const COutPoint& op : fundParents) {
            pcoinsTip->SpendCoin(op);
        }
        pcoinsTip->SpendCoin(fundTruc);
        pcoinsTip->SpendCoin(fundNonTrucP);
        pcoinsTip->SpendCoin(fundNonTrucC);
    }
}

BOOST_AUTO_TEST_SUITE_END()
