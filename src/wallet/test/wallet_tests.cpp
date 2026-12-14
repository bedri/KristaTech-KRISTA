// Copyright (c) 2012-2014 The Bitcoin Core developers
// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/wallet.h"
#include "adam.h"
#include "base58.h"
#include "coincontrol.h"
#include "consensus/merkle.h"
#include "consensus/tx_verify.h"
#include "crypto/aes.h"
#include "crypto/musig2.h"
#include "external_signer.h"
#include "interface/wallet.h"
#include "key_io.h"
#include "policy/policy.h"
#include "policy/rbf.h"
#include "psbt.h"
#include "random.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "script/interpreter.h"
#include "script/mescal.h"
#include "script/sign.h"
#include "util.h"
#include "util/bip322.h"
#include "utilstrencodings.h"
#include "wallet/feebumper.h"
#include "wallet/sqlite.h"
#include "wallet/walletdb.h"
#include "wallet/walletmanager.h"

#include <fstream>
#include <limits>
#include <set>
#include <sqlite3.h>
#include <stdint.h>
#include <univalue.h>
#include <utility>
#include <vector>
#ifndef WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <boost/test/unit_test.hpp>
#include "wallet/test/wallet_test_fixture.h"

// how many times to run all the tests to have a chance to catch errors that only show up with particular random shuffles
#define RUN_TESTS 100

// some tests fail 1% of the time due to bad luck.
// we repeat those tests this many times and only complain if all iterations of the test fail
#define RANDOM_REPEATS 5


typedef std::set<std::pair<const CWalletTx*,unsigned int> > CoinSet;

extern void ListTransactions(CWallet* pwallet, const CWalletTx& wtx, const std::string& strAccount, int nMinDepth, bool fLong, UniValue& ret, const isminefilter& filter);

BOOST_FIXTURE_TEST_SUITE(wallet_tests, WalletTestingSetup)

static std::vector<COutput> vCoins;

static void add_coin(const CAmount& nValue, int nAge = 6*24, bool fIsFromMe = false, int nInput=0)
{
    static int nextLockTime = 0;
    CMutableTransaction tx;
    tx.nLockTime = nextLockTime++;        // so all transactions get different hashes
    tx.vout.resize(nInput+1);
    tx.vout[nInput].nValue = nValue;
    if (fIsFromMe) {
        // IsFromMe() returns (GetDebit() > 0), and GetDebit() is 0 if vin.empty(),
        // so stop vin being empty, and cache a non-zero Debit to fake out IsFromMe()
        tx.vin.resize(1);
    }
    CWalletTx* wtx = new CWalletTx(pwalletMain, tx);
    if (fIsFromMe) {
        wtx->m_amounts[CWalletTx::DEBIT].Set(ISMINE_SPENDABLE, 1);
    }
    COutput output(wtx, nInput, nAge, true, true);
    vCoins.push_back(output);
}

static void empty_wallet(void)
{
    for (COutput output : vCoins)
        delete output.tx;
    vCoins.clear();
}

static bool equal_sets(CoinSet a, CoinSet b)
{
    std::pair<CoinSet::iterator, CoinSet::iterator> ret = mismatch(a.begin(), a.end(), b.begin());
    return ret.first == a.end() && ret.second == b.end();
}

BOOST_AUTO_TEST_CASE(coin_selection_tests)
{
    CoinSet setCoinsRet, setCoinsRet2;
    CAmount nValueRet;

    LOCK(pwalletMain->cs_wallet);

    // test multiple times to allow for differences in the shuffle order
    for (int i = 0; i < RUN_TESTS; i++)
    {
        empty_wallet();

        // with an empty wallet we can't even pay one cent
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf( 1 * CENT, 1, 6, vCoins, setCoinsRet, nValueRet));

        add_coin(1*CENT, 4);        // add a new 1 cent coin

        // with a new 1 cent coin, we still can't find a mature 1 cent
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf( 1 * CENT, 1, 6, vCoins, setCoinsRet, nValueRet));

        // but we can find a new 1 cent
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf( 1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * CENT);

        add_coin(2*CENT);           // add a mature 2 cent coin

        // we can't make 3 cents of mature coins
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf( 3 * CENT, 1, 6, vCoins, setCoinsRet, nValueRet));

        // we can make 3 cents of new  coins
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf( 3 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 3 * CENT);

        add_coin(5*CENT);           // add a mature 5 cent coin,
        add_coin(10*CENT, 3, true); // a new 10 cent coin sent from one of our own addresses
        add_coin(20*CENT);          // and a mature 20 cent coin

        // now we have new: 1+10=11 (of which 10 was self-sent), and mature: 2+5+20=27.  total = 38

        // we can't make 38 cents only if we disallow new coins:
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf(38 * CENT, 1, 6, vCoins, setCoinsRet, nValueRet));
        // we can't even make 37 cents if we don't allow new coins even if they're from us
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf(38 * CENT, 6, 6, vCoins, setCoinsRet, nValueRet));
        // but we can make 37 cents if we accept new coins from ourself
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(37 * CENT, 1, 6, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 37 * CENT);
        // and we can make 38 cents if we accept all new coins
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(38 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 38 * CENT);

        // try making 34 cents from 1,2,5,10,20 - we can't do it exactly
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(34 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_GT(nValueRet, 34 * CENT);         // but should get more than 34 cents
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 3U);     // the best should be 20+10+5.  it's incredibly unlikely the 1 or 2 got included (but possible)

        // when we try making 7 cents, the smaller coins (1,2,5) are enough.  We should see just 2+5
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf( 7 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 7 * CENT);
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 2U);

        // when we try making 8 cents, the smaller coins (1,2,5) are exactly enough.
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf( 8 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK(nValueRet == 8 * CENT);
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 3U);

        // when we try making 9 cents, no subset of smaller coins is enough, and we get the next bigger coin (10)
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf( 9 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 10 * CENT);
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U);

        // now clear out the wallet and start again to test choosing between subsets of smaller coins and the next biggest coin
        empty_wallet();

        add_coin( 6*CENT);
        add_coin( 7*CENT);
        add_coin( 8*CENT);
        add_coin(20*CENT);
        add_coin(30*CENT); // now we have 6+7+8+20+30 = 71 cents total

        // check that we have 71 and not 72
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(71 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK(!pwalletMain->SelectCoinsMinConf(72 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));

        // now try making 16 cents.  the best smaller coins can do is 6+7+8 = 21; not as good at the next biggest coin, 20
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(16 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 20 * CENT); // we should get 20 in one coin
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U);

        add_coin( 5*CENT); // now we have 5+6+7+8+20+30 = 75 cents total

        // now if we try making 16 cents again, the smaller coins can make 5+6+7 = 18 cents, better than the next biggest coin, 20
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(16 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 18 * CENT); // we should get 18 in 3 coins
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 3U);

        add_coin( 18*CENT); // now we have 5+6+7+8+18+20+30

        // and now if we try making 16 cents again, the smaller coins can make 5+6+7 = 18 cents, the same as the next biggest coin, 18
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(16 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 18 * CENT);  // we should get 18 in 1 coin
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U); // because in the event of a tie, the biggest coin wins

        // now try making 11 cents.  we should get 5+6
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(11 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 11 * CENT);
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 2U);

        // check that the smallest bigger coin is used
        add_coin( 1*COIN);
        add_coin( 2*COIN);
        add_coin( 3*COIN);
        add_coin( 4*COIN); // now we have 5+6+7+8+18+20+30+100+200+300+400 = 1094 cents
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(95 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * COIN);  // we should get 1 BTC in 1 coin
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U);

        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(195 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 2 * COIN);  // we should get 2 BTC in 1 coin
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U);

        // empty the wallet and start again, now with fractions of a cent, to test sub-cent change avoidance
        empty_wallet();
        add_coin(0.1*CENT);
        add_coin(0.2*CENT);
        add_coin(0.3*CENT);
        add_coin(0.4*CENT);
        add_coin(0.5*CENT);

        // try making 1 cent from 0.1 + 0.2 + 0.3 + 0.4 + 0.5 = 1.5 cents
        // we'll get sub-cent change whatever happens, so can expect 1.0 exactly
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * CENT);

        // but if we add a bigger coin, making it possible to avoid sub-cent change, things change:
        add_coin(1111*CENT);

        // try making 1 cent from 0.1 + 0.2 + 0.3 + 0.4 + 0.5 + 1111 = 1112.5 cents
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * CENT); // we should get the exact amount

        // if we add more sub-cent coins:
        add_coin(0.6*CENT);
        add_coin(0.7*CENT);

        // and try again to make 1.0 cents, we can still make 1.0 cents
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * CENT); // we should get the exact amount

        // run the 'mtgox' test (see http://blockexplorer.com/tx/29a3efd3ef04f9153d47a990bd7b048a4b2d213daaa5fb8ed670fb85f13bdbcf)
        // they tried to consolidate 10 50k coins into one 500k coin, and ended up with 50k in change
        empty_wallet();
        for (int i = 0; i < 20; i++)
            add_coin(50000 * COIN);

        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(500000 * COIN, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 500000 * COIN); // we should get the exact amount
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 10U); // in ten coins

        // if there's not enough in the smaller coins to make at least 1 cent change (0.5+0.6+0.7 < 1.0+1.0),
        // we need to try finding an exact subset anyway

        // sometimes it will fail, and so we use the next biggest coin:
        empty_wallet();
        add_coin(0.5 * CENT);
        add_coin(0.6 * CENT);
        add_coin(0.7 * CENT);
        add_coin(1111 * CENT);
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1111 * CENT); // we get the bigger coin
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 1U);

        // but sometimes it's possible, and we use an exact subset (0.4 + 0.6 = 1.0)
        empty_wallet();
        add_coin(0.4 * CENT);
        add_coin(0.6 * CENT);
        add_coin(0.8 * CENT);
        add_coin(1111 * CENT);
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1 * CENT, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1 * CENT);   // we should get the exact amount
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 2U); // in two coins 0.4+0.6

        // test avoiding sub-cent change
        empty_wallet();
        add_coin(0.0005 * COIN);
        add_coin(0.01 * COIN);
        add_coin(1 * COIN);

        // trying to make 1.0001 from these three coins
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(1.0001 * COIN, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1.0105 * COIN);   // we should get all coins
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 3U);

        // but if we try to make 0.999, we should take the bigger of the two small coins to avoid sub-cent change
        BOOST_CHECK(pwalletMain->SelectCoinsMinConf(0.999 * COIN, 1, 1, vCoins, setCoinsRet, nValueRet));
        BOOST_CHECK_EQUAL(nValueRet, 1.01 * COIN);   // we should get 1 + 0.01
        BOOST_CHECK_EQUAL(setCoinsRet.size(), 2U);

        // test randomness
        {
            empty_wallet();
            for (int i2 = 0; i2 < 100; i2++)
                add_coin(COIN);

            // picking 50 from 100 coins doesn't depend on the shuffle,
            // but does depend on randomness in the stochastic approximation code
            BOOST_CHECK(pwalletMain->SelectCoinsMinConf(50 * COIN, 1, 6, vCoins, setCoinsRet , nValueRet));
            BOOST_CHECK(pwalletMain->SelectCoinsMinConf(50 * COIN, 1, 6, vCoins, setCoinsRet2, nValueRet));
            BOOST_CHECK(!equal_sets(setCoinsRet, setCoinsRet2));

            int fails = 0;
            for (int i = 0; i < RANDOM_REPEATS; i++)
            {
                // selecting 1 from 100 identical coins depends on the shuffle; this test will fail 1% of the time
                // run the test RANDOM_REPEATS times and only complain if all of them fail
                BOOST_CHECK(pwalletMain->SelectCoinsMinConf(COIN, 1, 6, vCoins, setCoinsRet , nValueRet));
                BOOST_CHECK(pwalletMain->SelectCoinsMinConf(COIN, 1, 6, vCoins, setCoinsRet2, nValueRet));
                if (equal_sets(setCoinsRet, setCoinsRet2))
                    fails++;
            }
            BOOST_CHECK_NE(fails, RANDOM_REPEATS);

            // add 75 cents in small change.  not enough to make 90 cents,
            // then try making 90 cents.  there are multiple competing "smallest bigger" coins,
            // one of which should be picked at random
            add_coin( 5*CENT); add_coin(10*CENT); add_coin(15*CENT); add_coin(20*CENT); add_coin(25*CENT);

            fails = 0;
            for (int i = 0; i < RANDOM_REPEATS; i++)
            {
                // selecting 1 from 100 identical coins depends on the shuffle; this test will fail 1% of the time
                // run the test RANDOM_REPEATS times and only complain if all of them fail
                BOOST_CHECK(pwalletMain->SelectCoinsMinConf(90*CENT, 1, 6, vCoins, setCoinsRet , nValueRet));
                BOOST_CHECK(pwalletMain->SelectCoinsMinConf(90*CENT, 1, 6, vCoins, setCoinsRet2, nValueRet));
                if (equal_sets(setCoinsRet, setCoinsRet2))
                    fails++;
            }
            BOOST_CHECK_NE(fails, RANDOM_REPEATS);
        }
    }
    empty_wallet();
}

void removeTxFromMempool(CWalletTx& wtx)
{
    LOCK(mempool.cs);
    if (mempool.exists(wtx.GetHash())) {
        auto it = mempool.mapTx.find(wtx.GetHash());
        if (it != mempool.mapTx.end()) {
            mempool.mapTx.erase(it);
        }
    }
}

/**
 * Mimic block creation.
 */
CBlockIndex* SimpleFakeMine(CWalletTx& wtx, CBlockIndex* pprev = nullptr)
{
    CBlock block;
    block.vtx.push_back(wtx);
    block.hashMerkleRoot = BlockMerkleRoot(block);
    if (pprev) block.hashPrevBlock = pprev->GetBlockHash();
    CBlockIndex* fakeIndex = new CBlockIndex(block);
    fakeIndex->pprev = pprev;
    if (pprev) fakeIndex->nHeight = pprev->nHeight + 1;
    mapBlockIndex.insert(std::make_pair(block.GetHash(), fakeIndex));
    fakeIndex->phashBlock = &mapBlockIndex.find(block.GetHash())->first;
    chainActive.SetTip(fakeIndex);
    BOOST_CHECK(chainActive.Contains(fakeIndex));
    wtx.SetMerkleBranch(fakeIndex, 0);
    removeTxFromMempool(wtx);
    if (pcoinsTip) {
        for (size_t i = 0; i < wtx.vout.size(); ++i) {
            pcoinsTip->AddCoin(COutPoint(wtx.GetHash(), i), Coin(wtx.vout[i], fakeIndex->nHeight, wtx.IsCoinBase(), wtx.IsCoinStake()), true);
        }
    }
    return fakeIndex;
}

void fakeMempoolInsertion(const CWalletTx& wtxCredit)
{
    CTxMemPoolEntry entry(wtxCredit, 0, 0, 0, 0, false, 0, false, 0);
    LOCK(mempool.cs);
    mempool.mapTx.insert(entry);
}

CWalletTx& BuildAndLoadTxToWallet(const std::vector<CTxIn>& vin,
                                  const std::vector<CTxOut>& vout,
                                  CWallet& wallet)
{
    CMutableTransaction mTx;
    mTx.vin = vin;
    mTx.vout = vout;
    CTransaction tx(mTx);
    wallet.LoadToWallet({&wallet, tx});
    return wallet.mapWallet[tx.GetHash()];
}

CWalletTx& ReceiveBalanceWith(const std::vector<CTxOut>& vout,
                          CWallet& wallet)
{
    std::vector<CTxIn> vin;
    vin.emplace_back(CTxIn(COutPoint(uint256(), 999)));
    return BuildAndLoadTxToWallet(vin, vout, wallet);
}

void CheckBalances(const CWalletTx& tx,
                   const CAmount& nCreditAll,
                   const CAmount& nCreditSpendable,
                   const CAmount& nAvailableCredit,
                   const CAmount& nDebitAll,
                   const CAmount& nDebitSpendable)
{
    BOOST_CHECK_EQUAL(tx.GetCredit(ISMINE_ALL), nCreditAll);
    BOOST_CHECK_EQUAL(tx.GetCredit(ISMINE_SPENDABLE), nCreditSpendable);
    BOOST_CHECK(tx.IsAmountCached(CWalletTx::CREDIT, ISMINE_SPENDABLE));
    BOOST_CHECK_EQUAL(tx.GetAvailableCredit(), nAvailableCredit);
    BOOST_CHECK(tx.IsAmountCached(CWalletTx::AVAILABLE_CREDIT, ISMINE_SPENDABLE));
    BOOST_CHECK_EQUAL(tx.GetDebit(ISMINE_ALL), nDebitAll);
    BOOST_CHECK_EQUAL(tx.GetDebit(ISMINE_SPENDABLE), nDebitSpendable);
    BOOST_CHECK(tx.IsAmountCached(CWalletTx::DEBIT, ISMINE_SPENDABLE));
}

/**
 * Validates the correct behaviour of the CWalletTx "standard" balance methods.
 * (where "standard" is defined by direct P2PKH scripts, no other types)
 *
 * 1) CWalletTx::GetCredit.
 * 2) CWalletTx::GetDebit.
 * 4) CWalletTx::GetAvailableCredit
 * 3) CWallet::GetUnconfirmedBalance.
 */
BOOST_AUTO_TEST_CASE(cached_balances_tests)
{
    // 1) Receive balance from an external source and verify:
    // * GetCredit(ISMINE_ALL) correctness (must be equal to 'nCredit' amount)
    // * GetCredit(ISMINE_SPENDABLE) correctness (must be equal to ISMINE_ALL) + must be cached.
    // * GetAvailableCredit() correctness (must be equal to ISMINE_ALL)
    // * GetDebit(ISMINE_ALL) correctness (must be 0)
    // * wallet.GetUnconfirmedBalance() correctness (must be equal 'nCredit')

    // 2) Confirm the tx and verify:
    // * wallet.GetUnconfirmedBalance() correctness (must be 0)
    // * GetAvailableCredit() correctness (must be equal to (1) ISMINE_ALL)

    // 3) Spend one of the two outputs of the receiving tx to an external source
    // and verify:
    // * creditTx.GetAvailableCredit() correctness (must be equal to 'nCredit' / 2) + must be cached.
    // * debitTx.GetDebit(ISMINE_ALL) correctness (must be equal to 'nCredit' / 2)
    // * debitTx.GetDebit(ISMINE_SPENDABLE) correctness (must be equal to 'nCredit' / 2) + must be cached.
    // * debitTx.GetAvailableCredit() correctness (must be 0).

    CAmount nCredit = 20 * COIN;

    // Setup wallet
    CWallet &wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    // Receive balance from an external source
    CTxDestination receivingAddr;
    BOOST_ASSERT(wallet.getNewAddress(receivingAddr, "receiving_address").result);
    CTxOut creditOut(nCredit/2, GetScriptForDestination(receivingAddr));
    CWalletTx& wtxCredit = ReceiveBalanceWith({creditOut, creditOut},wallet);

    // Validates (1)
    CheckBalances(
            wtxCredit,
            nCredit,            // CREDIT-ISMINE_ALL
            nCredit,            // CREDIT-ISMINE_SPENDABLE
            nCredit,            // AVAILABLE_CREDIT
            0,                  // DEBIT-ISMINE_ALL
            0                   // DEBIT-ISMINE_SPENDABLE
    );

    // GetUnconfirmedBalance requires tx in mempool.
    fakeMempoolInsertion(wtxCredit);
    BOOST_CHECK_EQUAL(wallet.GetUnconfirmedBalance(), nCredit);

    // 2) Confirm tx and verify
    SimpleFakeMine(wtxCredit);
    BOOST_CHECK_EQUAL(wallet.GetUnconfirmedBalance(), 0);
    BOOST_CHECK_EQUAL(wtxCredit.GetAvailableCredit(), nCredit);

    // 3) Spend one of the two outputs of the receiving tx to an external source and verify.
    // Create debit transaction.
    CAmount nDebit = nCredit / 2;
    std::vector<CTxIn> vinDebit = {CTxIn(COutPoint(wtxCredit.GetHash(), 0))};
    CKey key;
    key.MakeNewKey(true);
    std::vector<CTxOut> voutDebit = {CTxOut(nDebit, GetScriptForDestination(key.GetPubKey().GetID()))};
    CWalletTx& wtxDebit = BuildAndLoadTxToWallet(vinDebit, voutDebit, wallet);

    // Validates (3)

    // First the debit tx
    CheckBalances(
            wtxDebit,
            0,                   // CREDIT-ISMINE_ALL
            0,                   // CREDIT-ISMINE_SPENDABLE
            0,                   // AVAILABLE_CREDIT
            nDebit,              // DEBIT-ISMINE_ALL
            nDebit               // DEBIT-ISMINE_SPENDABLE
    );

    // Secondly the prev credit tx update

    // One output spent, the other one not. Force available credit recalculation.
    // If we don't request it, it will not happen.
    BOOST_CHECK_EQUAL(wtxCredit.GetAvailableCredit(false), nCredit - nDebit);
    BOOST_CHECK(wtxCredit.IsAmountCached(CWalletTx::AVAILABLE_CREDIT, ISMINE_SPENDABLE));

}

BOOST_AUTO_TEST_CASE(wallet_miner_registration_locked_coins_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CTxDestination minerDest;
    BOOST_ASSERT(wallet.getNewAddress(minerDest, "miner_reg_addr").result);
    const CKeyID* pKeyID = boost::get<CKeyID>(&minerDest);
    BOOST_REQUIRE(pKeyID != nullptr);
    CPubKey minerPubKey;
    BOOST_REQUIRE(wallet.GetPubKey(*pKeyID, minerPubKey));

    // Active Coin-Lock registration (locked until block 500)
    CScript activeCoinLockScript = CScript() << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                             << OP_DROP
                                             << CScriptNum(500) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                             << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    // Active PoW-Lock registration (locked until block 500)
    uint32_t nonce = 4242;
    CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
    ssNonce << nonce;
    uint256 challenge = uint256S("0102030405060708090a0b0c0d0e0f100102030405060708090a0b0c0d0e0f10");
    CScript activePoWLockScript = CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                            << std::vector<unsigned char>(challenge.begin(), challenge.end())
                                            << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                            << OP_DROP << OP_DROP << OP_DROP
                                            << CScriptNum(500) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                            << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    // Expired Coin-Lock registration (locked until block 1)
    CScript expiredCoinLockScript = CScript() << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                              << OP_DROP
                                              << static_cast<int64_t>(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                              << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    CTxOut outActiveCoinLock(1000 * COIN, activeCoinLockScript);
    CTxOut outActivePoWLock(100 * COIN, activePoWLockScript);
    CTxOut outExpiredCoinLock(250 * COIN, expiredCoinLockScript);
    CTxOut outStandardP2PKH(400 * COIN, GetScriptForDestination(minerDest));

    BOOST_CHECK(wallet.AddWatchOnly(activeCoinLockScript));
    BOOST_CHECK(wallet.AddWatchOnly(activePoWLockScript));
    BOOST_CHECK(wallet.AddWatchOnly(expiredCoinLockScript));

    CWalletTx& wtxReg = ReceiveBalanceWith({outActiveCoinLock, outActivePoWLock, outExpiredCoinLock, outStandardP2PKH}, wallet);
    CBlockIndex* pindex0 = SimpleFakeMine(wtxReg);

    // Advance chain height to 2 so the wtx has depth >= 1 and lockTime=1 is expired while lockTime=500 is active
    CWalletTx& wtxDummy1 = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
    CBlockIndex* pindex1 = SimpleFakeMine(wtxDummy1, pindex0);
    CWalletTx& wtxDummy2 = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
    SimpleFakeMine(wtxDummy2, pindex1);

    BOOST_CHECK_EQUAL(chainActive.Height(), 2);

    // 1. Test LockCoin / UnlockCoin with GetLockedCoins() and GetLockedCredit():
    // Active timelocked miner registrations (1000 COIN Coin-Lock + 100 COIN PoW-Lock = 1100 COIN)
    // are ISMINE_SPENDABLE and automatically counted in GetLockedCoins()/GetLockedCredit(),
    // while expired Coin-Lock (250 COIN, lockTime=1 <= height 2) is unlocked.
    COutPoint stdOutpoint(wtxReg.GetHash(), 3);
    BOOST_CHECK_EQUAL(wallet.GetLockedCoins(), 1100 * COIN);
    BOOST_CHECK_EQUAL(wtxReg.GetLockedCredit(), 1100 * COIN);
    wallet.LockCoin(stdOutpoint);
    BOOST_CHECK_EQUAL(wallet.GetLockedCoins(), 1500 * COIN);
    BOOST_CHECK_EQUAL(wtxReg.GetLockedCredit(), 1500 * COIN);
    wallet.UnlockCoin(stdOutpoint);
    BOOST_CHECK_EQUAL(wallet.GetLockedCoins(), 1100 * COIN);

    // 2. AvailableCoins (with watch-only enabled) must exclude the two active timelocked outputs (1000 & 100 COIN)
    // and include only the expired Coin-Lock output (250 COIN) and the unlocked P2PKH output (400 COIN)
    CCoinControl coinControl;
    coinControl.fAllowWatchOnly = true;
    std::vector<COutput> vAvailable;
    BOOST_CHECK(wallet.AvailableCoins(&vAvailable, &coinControl));
    BOOST_CHECK_EQUAL(vAvailable.size(), 2U);
    CAmount totalAvailable = 0;
    for (const auto& out : vAvailable) {
        totalAvailable += out.tx->vout[out.i].nValue;
    }
    BOOST_CHECK_EQUAL(totalAvailable, 650 * COIN);
}

BOOST_AUTO_TEST_CASE(wallet_interfaces_getbalances_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CTxDestination addr;
    BOOST_ASSERT(wallet.getNewAddress(addr, "iface_balance_addr").result);

    // 1. Confirmed spendable output (50 COIN)
    CWalletTx& wtxConfirmed = ReceiveBalanceWith({CTxOut(50 * COIN, GetScriptForDestination(addr))}, wallet);
    CBlockIndex* pindex0 = SimpleFakeMine(wtxConfirmed);
    CWalletTx& wtxNext = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_TRUE)}, wallet);
    SimpleFakeMine(wtxNext, pindex0);

    // 2. Unconfirmed mempool output (15 COIN)
    std::vector<CTxIn> vinUnconf = {CTxIn(COutPoint(uint256S("9999"), 1))};
    CWalletTx& wtxUnconf = BuildAndLoadTxToWallet(vinUnconf, {CTxOut(15 * COIN, GetScriptForDestination(addr))}, wallet);
    fakeMempoolInsertion(wtxUnconf);

    interfaces::Wallet ifaceWallet(wallet);
    interfaces::WalletBalances balances = ifaceWallet.getBalances();

    BOOST_CHECK_EQUAL(balances.balance, 50 * COIN);
    BOOST_CHECK_EQUAL(balances.unconfirmed_balance, 15 * COIN);
    BOOST_CHECK_EQUAL(balances.immature_balance, 0);
}

BOOST_AUTO_TEST_CASE(wallet_zerocoin_pow_no_false_conflict_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    auto makeZeroCoinScript = [](const CPubKey& pk, uint32_t nonce, int64_t locktime) {
        uint256 challenge = uint256S("11223344556677889900aabbccddeeff11223344556677889900aabbccddeeff");
        CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
        ssNonce << nonce;
        return CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                         << std::vector<unsigned char>(challenge.begin(), challenge.end())
                         << std::vector<unsigned char>(pk.begin(), pk.end())
                         << OP_DROP << OP_DROP << OP_DROP
                         << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                         << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    };

    CKey k1, k2;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    BOOST_CHECK(wallet.AddKeyPubKey(k1, k1.GetPubKey()));
    BOOST_CHECK(wallet.AddKeyPubKey(k2, k2.GetPubKey()));

    std::vector<CTxIn> vinSentinel = {
        CTxIn(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0))
    };

    CWalletTx& wtxZero1 = BuildAndLoadTxToWallet(vinSentinel, {CTxOut(0, makeZeroCoinScript(k1.GetPubKey(), 101, 3000))}, wallet);
    CWalletTx& wtxZero2 = BuildAndLoadTxToWallet(vinSentinel, {CTxOut(0, makeZeroCoinScript(k2.GetPubKey(), 202, 3001))}, wallet);
    fakeMempoolInsertion(wtxZero2);

    // Distinct Zero-Coin PoW registrations sharing sentinel 0x01:0 must never report conflicts with each other
    BOOST_CHECK(wallet.GetConflicts(wtxZero1.GetHash()).empty());
    BOOST_CHECK(wallet.GetConflicts(wtxZero2.GetHash()).empty());

    // Confirming wtxZero1 in a block must not mark wtxZero2 conflicted
    CBlockIndex* pindex1 = SimpleFakeMine(wtxZero1);
    wallet.AddToWalletIfInvolvingMe(wtxZero1, pindex1, 1, true);

    bool fConflicted2 = false;
    int depth2 = wtxZero2.GetDepthAndMempool(fConflicted2);
    BOOST_CHECK(!fConflicted2);
    BOOST_CHECK_EQUAL(depth2, 0);
    BOOST_CHECK_EQUAL(wtxZero2.GetDepthInMainChain(), 0);
}

BOOST_AUTO_TEST_CASE(wallet_stakeable_coins_excludes_expired_locks_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CTxDestination minerDest;
    BOOST_ASSERT(wallet.getNewAddress(minerDest, "stake_filter_addr").result);
    const CKeyID* pKeyID = boost::get<CKeyID>(&minerDest);
    BOOST_REQUIRE(pKeyID != nullptr);
    CPubKey minerPubKey;
    BOOST_REQUIRE(wallet.GetPubKey(*pKeyID, minerPubKey));

    // Expired Coin-Lock (lockTime=1)
    CScript expiredCoinLock = CScript() << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                        << OP_DROP
                                        << static_cast<int64_t>(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                        << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    // Expired Funded PoW-Lock (lockTime=1)
    uint32_t nonce = 777;
    CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
    ssNonce << nonce;
    uint256 challenge = uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CScript expiredPoWLock = CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                       << std::vector<unsigned char>(challenge.begin(), challenge.end())
                                       << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                       << OP_DROP << OP_DROP << OP_DROP
                                       << static_cast<int64_t>(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                       << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    CTxOut outExpCoinLock(250 * COIN, expiredCoinLock);
    CTxOut outExpPoWLock(10 * COIN, expiredPoWLock);
    CTxOut outStandardP2PKH(400 * COIN, GetScriptForDestination(minerDest));

    CWalletTx& wtx = ReceiveBalanceWith({outExpCoinLock, outExpPoWLock, outStandardP2PKH}, wallet);
    CBlockIndex* pTip = SimpleFakeMine(wtx);

    const int targetDepth = std::max(Params().GetConsensus().nStakeMinDepth, Params().GetConsensus().nStakeMinDepthV2) + 2;
    for (int i = 0; i < targetDepth; ++i) {
        CWalletTx& wtxEmpty = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
        pTip = SimpleFakeMine(wtxEmpty, pTip);
    }

    // Normal spending (ALL_COINS) must still see all 3 unlocked outputs (250 + 10 + 400 = 660 COIN)
    std::vector<COutput> vAll;
    BOOST_CHECK(wallet.AvailableCoins(&vAll, nullptr, ALL_COINS));
    BOOST_CHECK_EQUAL(vAll.size(), 3U);

    // Staking (STAKEABLE_COINS) must select ONLY the P2PKH output (400 COIN) and never TX_ADAM_COINLOCK / TX_ADAM_POWLOCK
    std::vector<COutput> vStakeable;
    BOOST_CHECK(wallet.StakeableCoins(&vStakeable));
    BOOST_CHECK_EQUAL(vStakeable.size(), 1U);
    BOOST_CHECK_EQUAL(vStakeable[0].tx->vout[vStakeable[0].i].nValue, 400 * COIN);
}

BOOST_AUTO_TEST_CASE(wallet_create_transaction_spends_expired_cltv_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CTxDestination minerDest;
    BOOST_ASSERT(wallet.getNewAddress(minerDest, "cltv_spend_addr").result);
    const CKeyID* pKeyID = boost::get<CKeyID>(&minerDest);
    BOOST_REQUIRE(pKeyID != nullptr);
    CPubKey minerPubKey;
    BOOST_REQUIRE(wallet.GetPubKey(*pKeyID, minerPubKey));

    // Expired Coin-Lock & PoW-Lock (>= 17 so lockTime is a data push, matching real lockheights)
    const int64_t expiredLockHeight = std::max<int64_t>(17, chainActive.Height());
    const CScript expiredCoinLock = CScript() << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                            << OP_DROP
                                            << CScriptNum(expiredLockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                            << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    const uint32_t nonce = 777;
    CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
    ssNonce << nonce;
    const uint256 challenge = uint256S("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    const CScript expiredPoWLock = CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                           << std::vector<unsigned char>(challenge.begin(), challenge.end())
                                           << std::vector<unsigned char>(minerPubKey.begin(), minerPubKey.end())
                                           << OP_DROP << OP_DROP << OP_DROP
                                           << CScriptNum(expiredLockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                           << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    CWalletTx& wtx = ReceiveBalanceWith({CTxOut(250 * COIN, expiredCoinLock), CTxOut(10 * COIN, expiredPoWLock)}, wallet);
    CBlockIndex* pTip = SimpleFakeMine(wtx);
    for (int i = 0; i < 20; ++i) {
        CWalletTx& wtxEmpty = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
        pTip = SimpleFakeMine(wtxEmpty, pTip);
    }

    CCoinControl coinControl;
    coinControl.fAllowOtherInputs = false;
    coinControl.Select(COutPoint(wtx.GetHash(), 0));
    coinControl.Select(COutPoint(wtx.GetHash(), 1));

    CTxDestination destOut;
    BOOST_ASSERT(wallet.getNewAddress(destOut, "cltv_spend_dest").result);
    std::vector<CRecipient> vecSend = {{GetScriptForDestination(destOut), 259 * COIN, false}};

    CWalletTx wtxSpend;
    CReserveKey reservekey(&wallet);
    CAmount nFeeRet = 0;
    int nChangePosInOut = -1;
    std::string strFailReason;
    BOOST_CHECK_MESSAGE(wallet.CreateTransaction(vecSend, wtxSpend, reservekey, nFeeRet, nChangePosInOut, strFailReason, &coinControl, ALL_COINS, true),
                        strFailReason);

    BOOST_CHECK_EQUAL(wtxSpend.nLockTime, static_cast<uint32_t>(expiredLockHeight));
    BOOST_REQUIRE_EQUAL(wtxSpend.vin.size(), 2U);
    const uint32_t expectedCltvSeq = GetBoolArg("-walletrbf", DEFAULT_WALLET_RBF) ? MAX_BIP125_RBF_SEQUENCE : (CTxIn::SEQUENCE_FINAL - 1);
    for (unsigned int i = 0; i < wtxSpend.vin.size(); ++i) {
        BOOST_CHECK_EQUAL(wtxSpend.vin[i].nSequence, expectedCltvSeq);
        BOOST_CHECK_LT(wtxSpend.vin[i].nSequence, static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
        const unsigned int voutIdx = wtxSpend.vin[i].prevout.n;
        BOOST_REQUIRE(voutIdx < wtx.vout.size());
        ScriptError serr = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(wtxSpend.vin[i].scriptSig, wtx.vout[voutIdx].scriptPubKey,
                                 &wtxSpend.vin[i].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&wtxSpend, i, wtx.vout[voutIdx].nValue), &serr));
        BOOST_CHECK_EQUAL(serr, SCRIPT_ERR_OK);
    }
}

BOOST_AUTO_TEST_CASE(wallet_bls_encryption_and_migration_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK(wallet.cs_wallet);

    CKey k1, k2;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    const CKeyID id1 = k1.GetPubKey().GetID();
    const CKeyID id2 = k2.GetPubKey().GetID();

    CBLSSecretKey sk1, sk2;
    sk1.MakeNewKey();
    sk2.MakeNewKey();
    BOOST_REQUIRE(sk1.IsValid() && sk2.IsValid());

    BOOST_REQUIRE(wallet.AddKeyPubKey(k1, k1.GetPubKey()));
    BOOST_REQUIRE(wallet.AddBLSKey(id1, sk1));

    // Encrypting wallet must encrypt mapBLSKeys into mapCryptedBLSKeys and clear plaintext mapBLSKeys while locked
    BOOST_REQUIRE(wallet.EncryptWallet("TestWalletPass#2026"));
    BOOST_CHECK(wallet.IsCrypted());
    BOOST_CHECK(wallet.IsLocked());
    BOOST_CHECK(wallet.mapBLSKeys.empty());
    BOOST_CHECK_EQUAL(wallet.mapCryptedBLSKeys.count(id1), 1U);

    CBLSSecretKey fetched;
    BOOST_CHECK(!wallet.GetBLSKey(id1, fetched));
    BOOST_CHECK(!wallet.AddBLSKey(id2, sk2)); // Refused while locked

    // Simulate legacy v1.5.8.0 unencrypted "blskey" record present on disk alongside encrypted wallet
    BOOST_REQUIRE(CWalletDB(wallet.strWalletFile).WriteBLSKey(id2, sk2));

    CWallet reloaded(wallet.strWalletFile);
    LOCK(reloaded.cs_wallet);
    BOOST_REQUIRE_EQUAL(CWalletDB(reloaded.strWalletFile).LoadWallet(&reloaded), DB_LOAD_OK);

    // After LoadWallet on an encrypted wallet: RAM plaintext map remains empty, legacy key queued for migration
    BOOST_CHECK(reloaded.mapBLSKeys.empty());
    BOOST_CHECK_EQUAL(reloaded.mapCryptedBLSKeys.count(id1), 1U);
    BOOST_CHECK_EQUAL(reloaded.setLegacyUnencryptedBLSKeys.count(id2), 1U);
    BOOST_CHECK(!reloaded.GetBLSKey(id1, fetched));
    BOOST_CHECK(!reloaded.GetBLSKey(id2, fetched));

    // Unlock must decrypt cblskey AND migrate legacy blskey -> cblskey while scrubbing disk blskey
    BOOST_REQUIRE(reloaded.Unlock(SecureString("TestWalletPass#2026")));
    BOOST_CHECK(reloaded.setLegacyUnencryptedBLSKeys.empty());
    BOOST_CHECK_EQUAL(reloaded.mapCryptedBLSKeys.count(id2), 1U);
    BOOST_CHECK(reloaded.GetBLSKey(id1, fetched) && std::memcmp(fetched.begin(), sk1.begin(), 32) == 0);
    BOOST_CHECK(reloaded.GetBLSKey(id2, fetched) && std::memcmp(fetched.begin(), sk2.begin(), 32) == 0);

    CBLSSecretKey diskPlain;
    BOOST_CHECK(!CWalletDB(reloaded.strWalletFile).ReadBLSKey(id1, diskPlain));
    BOOST_CHECK(!CWalletDB(reloaded.strWalletFile).ReadBLSKey(id2, diskPlain));

    // Relocking must cleanse/clear plaintext BLS keys from RAM
    BOOST_REQUIRE(reloaded.Lock());
    BOOST_CHECK(reloaded.mapBLSKeys.empty());
    BOOST_CHECK(!reloaded.GetBLSKey(id2, fetched));
}

BOOST_AUTO_TEST_CASE(wallet_backup_permissions_and_encrypted_bls_overwrite_test)
{
    CWallet& wallet = *pwalletMain;
    const fs::path srcWallet = GetDataDir() / "test_wallet_src.dat";
    const fs::path backupDest = GetDataDir() / "test_backup_0600.dat";
    const fs::path symlinkDest = GetDataDir() / "test_backup_symlink.dat";
    fs::remove(srcWallet);
    fs::remove(backupDest);
    fs::remove(symlinkDest);
    {
        std::ofstream ofs(srcWallet.string().c_str(), std::ios::binary | std::ios::trunc);
        BOOST_REQUIRE(ofs.good());
        ofs << "dummy_wallet_backup_source";
    }

    // Non-existent backup target must succeed (no ENOENT from fs::equivalent) and enforce 0600 mode
    BOOST_REQUIRE(AttemptBackupWallet(wallet, srcWallet, backupDest));
    BOOST_CHECK(fs::exists(backupDest));
    {
        const fs::path altSrc = GetDataDir() / "test_wallet_alt_src.dat";
        fs::remove(altSrc);
        {
            std::ofstream ofs2(altSrc.string().c_str(), std::ios::binary | std::ios::trunc);
            BOOST_REQUIRE(ofs2.good());
            ofs2 << "do_not_overwrite_existing_backup";
        }
        BOOST_CHECK(!AttemptBackupWallet(wallet, altSrc, backupDest));
        fs::remove(altSrc);
        std::ifstream ifs(backupDest.string().c_str(), std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        BOOST_CHECK_EQUAL(content, "dummy_wallet_backup_source");
    }
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(backupDest.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
        BOOST_REQUIRE_EQUAL(::symlink(backupDest.string().c_str(), symlinkDest.string().c_str()), 0);
        BOOST_CHECK(!AttemptBackupWallet(wallet, srcWallet, symlinkDest));
    }
#endif
    fs::remove(symlinkDest);
    fs::remove(backupDest);
    fs::remove(srcWallet);

    // Locked encrypted wallet must reject StoreMasternodeOperatorKeyPair without mutating metadata;
    // unlocked encrypted wallet must allow overwriting encrypted cblskey record cleanly.
    LOCK(wallet.cs_wallet);
    CKey seedKey;
    seedKey.MakeNewKey(true);
    BOOST_REQUIRE(wallet.AddKeyPubKey(seedKey, seedKey.GetPubKey()));

    CKey opKey;
    opKey.MakeNewKey(true);
    const CKeyID opKeyID = opKey.GetPubKey().GetID();
    if (!wallet.IsCrypted()) {
        BOOST_REQUIRE(wallet.EncryptWallet("BackupBlsPass#2026"));
    }
    if (!wallet.IsLocked()) {
        BOOST_REQUIRE(wallet.Lock());
    }
    CKeyID outId;
    std::string outBls;
    BOOST_CHECK(!wallet.StoreMasternodeOperatorKeyPair(opKey, outId, outBls));
    BOOST_CHECK_EQUAL(wallet.mapKeyMetadata.count(opKeyID), 0U);

    BOOST_REQUIRE(wallet.Unlock(SecureString("BackupBlsPass#2026")));
    BOOST_CHECK(wallet.StoreMasternodeOperatorKeyPair(opKey, outId, outBls));
    BOOST_CHECK(wallet.StoreMasternodeOperatorKeyPair(opKey, outId, outBls)); // idempotent overwrite
}

BOOST_AUTO_TEST_CASE(s3_wallet_keytime_pol_locked_and_fund_cltv_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);
    if (wallet.IsLocked()) {
        BOOST_REQUIRE(wallet.Unlock(SecureString("BackupBlsPass#2026")));
    }

    // 1. GetKeyCreationTime must not insert entries into mapKeyMetadata for unknown pubkeys
    CKey unknownKey;
    unknownKey.MakeNewKey(true);
    const size_t metaCountBefore = wallet.mapKeyMetadata.size();
    BOOST_CHECK_EQUAL(wallet.GetKeyCreationTime(unknownKey.GetPubKey()), 0);
    BOOST_CHECK_EQUAL(wallet.mapKeyMetadata.size(), metaCountBefore);

    // 2. Active PoL timelock script (28-35 bytes) must be counted in GetLockedCredit() and GetLockedCoins()
    CTxDestination dest;
    BOOST_ASSERT(wallet.getNewAddress(dest, "s3_pol_test").result);
    const CKeyID* pKeyID = boost::get<CKeyID>(&dest);
    BOOST_REQUIRE(pKeyID != nullptr);

    const CScript activePoLScript = CScript() << CScriptNum(500) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                              << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;
    BOOST_CHECK_LT(activePoLScript.size(), 60U);

    const CScript maturedCltvScript = CScript() << static_cast<int64_t>(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                                << OP_DUP << OP_HASH160 << ToByteVector(*pKeyID) << OP_EQUALVERIFY << OP_CHECKSIG;

    const CAmount lockedBefore = wallet.GetLockedCoins();
    CWalletTx& wtx = ReceiveBalanceWith({CTxOut(200 * COIN, activePoLScript), CTxOut(300 * COIN, maturedCltvScript)}, wallet);
    CBlockIndex* pindex0 = SimpleFakeMine(wtx);
    CWalletTx& wtxDummy1 = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
    CBlockIndex* pindex1 = SimpleFakeMine(wtxDummy1, pindex0);
    CWalletTx& wtxDummy2 = ReceiveBalanceWith({CTxOut(1 * COIN, CScript() << OP_RETURN)}, wallet);
    SimpleFakeMine(wtxDummy2, pindex1);

    BOOST_CHECK_GE(chainActive.Height(), 2);
    BOOST_CHECK_EQUAL(wtx.GetLockedCredit(), 200 * COIN);
    BOOST_CHECK_EQUAL(wallet.GetLockedCoins(), lockedBefore + 200 * COIN);

    // 3. FundTransaction must lower preset SEQUENCE_FINAL inputs when spending matured CLTV UTXOs
    CMutableTransaction mtx;
    mtx.vin.push_back(CTxIn(COutPoint(wtx.GetHash(), 1)));
    BOOST_CHECK_EQUAL(mtx.vin[0].nSequence, (CTxIn::SEQUENCE_FINAL + 0U));
    mtx.vout.push_back(CTxOut(10 * COIN, GetScriptForDestination(dest)));

    CAmount nFee = 0;
    int nChangePos = -1;
    std::string strFail;
    BOOST_REQUIRE_MESSAGE(wallet.FundTransaction(mtx, nFee, false, CFeeRate(0), nChangePos, strFail, false, false), strFail);
    BOOST_CHECK_EQUAL(mtx.vin[0].nSequence, (CTxIn::SEQUENCE_FINAL - 1U));
    BOOST_CHECK_GE(mtx.nLockTime, 1U);
}

BOOST_AUTO_TEST_CASE(mescal_bare_multisig_create_tx_fee_test)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);
    if (wallet.IsLocked()) {
        BOOST_REQUIRE(wallet.Unlock(SecureString("BackupBlsPass#2026")));
    }

    CTxDestination fundDest;
    BOOST_REQUIRE(wallet.getNewAddress(fundDest, "mescal_bare_multisig_fund").result);
    CWalletTx& wtxFund = ReceiveBalanceWith({CTxOut(100 * COIN, GetScriptForDestination(fundDest))}, wallet);
    SimpleFakeMine(wtxFund, chainActive.Tip());

    CKey sellerKey, buyerKey, mediatorKey;
    sellerKey.MakeNewKey(true);
    buyerKey.MakeNewKey(true);
    mediatorKey.MakeNewKey(true);
    const std::string sellerHex = HexStr(sellerKey.GetPubKey());
    const std::string buyerHex = HexStr(buyerKey.GetPubKey());
    const std::string mediatorHex = HexStr(mediatorKey.GetPubKey());

    const std::string tokenizedAssetJson = strprintf(R"({
        "basic": {
            "SellerSig": {
                "role": "check-signature-verification",
                "verify": false,
                "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
            },
            "Timeout": {
                "role": "lock-time",
                "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1798802260}]
            },
            "PushOne": {
                "role": "number",
                "inputs": [{"name": "Value", "type": "number", "value": 1}]
            },
            "EscrowMultisig": {
                "role": "multi-signature",
                "inputs": [
                    {"name": "m", "type": "number", "value": 2},
                    {"name": "n", "type": "number", "value": 3},
                    {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                ]
            }
        },
        "condition": {
            "AssetEscrow": {
                "role": "if-condition",
                "expressions": [{"type": "basic", "name": "SellerSig"}],
                "true": [
                    {"type": "basic", "name": "Timeout"},
                    {"type": "basic", "name": "PushOne"}
                ],
                "false": [
                    {"type": "basic", "name": "EscrowMultisig"}
                ]
            }
        },
        "contract": {
            "TokenizedAsset": {
                "actions": [{"type": "condition", "name": "AssetEscrow"}]
            }
        },
        "active_contract": "TokenizedAsset"
    })", sellerHex, sellerHex, buyerHex, mediatorHex);

    std::string err;
    const CScript mescalScript = CMescal::Compile(tokenizedAssetJson, err);
    BOOST_REQUIRE_MESSAGE(err.empty(), err);
    BOOST_CHECK_EQUAL(mescalScript.size(), 151U);

    CCoinControl coinControl;
    coinControl.fAllowOtherInputs = false;
    coinControl.Select(COutPoint(wtxFund.GetHash(), 0));

    std::vector<CRecipient> vecSend = {{mescalScript, 74 * COIN, false}};
    CWalletTx wtxPublish;
    CReserveKey reserveKey(&wallet);
    CAmount nFeeRequired = 0;
    int nChangePos = -1;
    std::string strFail;
    BOOST_REQUIRE_MESSAGE(wallet.CreateTransaction(vecSend, wtxPublish, reserveKey, nFeeRequired, nChangePos, strFail, &coinControl, ALL_COINS, true, 0),
                          strFail);

    std::string stdReason;
    BOOST_CHECK_MESSAGE(IsStandardTx(wtxPublish, stdReason), stdReason);
    BOOST_CHECK(stdReason.empty());

    const int64_t nSigOpCost = static_cast<int64_t>(GetLegacySigOpCount(wtxPublish)) * WITNESS_SCALE_FACTOR;
    const int64_t nMempoolVSize = GetVirtualTransactionSize(wtxPublish, nSigOpCost);
    const int64_t nWeightOnlyVSize = GetVirtualTransactionSize(wtxPublish, 0);
    BOOST_CHECK_GT(nMempoolVSize, nWeightOnlyVSize);
    BOOST_CHECK_GE(nFeeRequired, ::minRelayTxFee.GetFee(static_cast<size_t>(nMempoolVSize)));
}

static size_t g_nMuSig2WipeCallsForTest = 0;
static void CountMuSig2WipeHookForTest()
{
    ++g_nMuSig2WipeCallsForTest;
}

BOOST_AUTO_TEST_CASE(wallet_h12_h13_lock_clears_staking_and_wipes_musig2_nonces)
{
    musig2::RegisterSecNonceWiper(&CountMuSig2WipeHookForTest);

    CWallet& wallet = *pwalletMain;
    CKey kTest;
    kTest.MakeNewKey(true);
    const CKeyID kId = kTest.GetPubKey().GetID();
    {
        LOCK(wallet.cs_wallet);
        wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
        wallet.SetupSPKM(false);
        BOOST_REQUIRE(wallet.AddKeyPubKey(kTest, kTest.GetPubKey()));
    }

    const SecureString pass("LockAuditPass#2026");
    BOOST_REQUIRE(wallet.EncryptWallet(pass));
    BOOST_CHECK(wallet.IsCrypted());
    BOOST_CHECK(wallet.IsLocked());

    BOOST_REQUIRE(wallet.Unlock(pass, /*stakingOnly=*/true));
    BOOST_CHECK(!wallet.IsLocked());
    BOOST_CHECK(wallet.fWalletUnlockStaking);

    const size_t nBefore = g_nMuSig2WipeCallsForTest;
    BOOST_CHECK(wallet.Lock());
    BOOST_CHECK(wallet.IsLocked());
    BOOST_CHECK(!wallet.fWalletUnlockStaking);
    BOOST_CHECK_GT(g_nMuSig2WipeCallsForTest, nBefore);

    CKey fetched;
    BOOST_CHECK(!wallet.GetKey(kId, fetched));
}

BOOST_AUTO_TEST_CASE(available_coins_excludes_watch_only_by_default)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CKey watchKey;
    watchKey.MakeNewKey(true);
    const CScript watchScript = GetScriptForDestination(watchKey.GetPubKey().GetID());
    BOOST_REQUIRE(!wallet.HaveWatchOnly(watchScript));
    BOOST_REQUIRE(wallet.AddWatchOnly(watchScript));
    BOOST_CHECK(wallet.HaveWatchOnly(watchScript));

    CWalletTx& wtxWatch = ReceiveBalanceWith({CTxOut(50 * COIN, watchScript)}, wallet);
    SimpleFakeMine(wtxWatch, chainActive.Tip());
    const uint256 watchHash = wtxWatch.GetHash();

    auto containsOutpoint = [&](const std::vector<COutput>& coins, const uint256& txid, uint32_t vout) -> bool {
        for (const COutput& out : coins) {
            if (out.tx->GetHash() == txid && out.i == static_cast<int>(vout)) {
                return true;
            }
        }
        return false;
    };

    // Default AvailableCoins(..., nullptr) must NEVER return ISMINE_WATCH_ONLY outputs
    std::vector<COutput> vDefault;
    wallet.AvailableCoins(&vDefault, nullptr);
    BOOST_CHECK(!containsOutpoint(vDefault, watchHash, 0));

    // CoinControl with fAllowWatchOnly=false must also exclude watch-only outputs
    CCoinControl ccDisallow;
    ccDisallow.fAllowWatchOnly = false;
    std::vector<COutput> vDisallowed;
    wallet.AvailableCoins(&vDisallowed, &ccDisallow);
    BOOST_CHECK(!containsOutpoint(vDisallowed, watchHash, 0));

    // Only explicit CoinControl::fAllowWatchOnly=true may surface the watch-only UTXO (marked non-spendable)
    CCoinControl ccAllow;
    ccAllow.fAllowWatchOnly = true;
    std::vector<COutput> vAllowed;
    wallet.AvailableCoins(&vAllowed, &ccAllow);
    BOOST_CHECK(containsOutpoint(vAllowed, watchHash, 0));
    for (const COutput& out : vAllowed) {
        if (out.tx->GetHash() == watchHash && out.i == 0) {
            BOOST_CHECK(!out.fSpendable);
        }
    }
}

BOOST_AUTO_TEST_CASE(wallet_dalga2b_fundtx_keepkey_locked_and_addressbook)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    // 1. #23d: Consecutive FundTransaction calls must reserve distinct change addresses via KeepKey()
    CTxDestination recvDest1, recvDest2, sendDest;
    BOOST_REQUIRE(wallet.getNewAddress(recvDest1, "fund_keepkey_1").result);
    BOOST_REQUIRE(wallet.getNewAddress(recvDest2, "fund_keepkey_2").result);
    BOOST_REQUIRE(wallet.getNewAddress(sendDest, "fund_keepkey_dest").result);

    CWalletTx& wtx1 = ReceiveBalanceWith({CTxOut(50 * COIN, GetScriptForDestination(recvDest1))}, wallet);
    CBlockIndex* pIdx1 = SimpleFakeMine(wtx1, chainActive.Tip());
    CWalletTx& wtx2 = ReceiveBalanceWith({CTxOut(50 * COIN, GetScriptForDestination(recvDest2))}, wallet);
    CBlockIndex* pIdx2 = SimpleFakeMine(wtx2, pIdx1);

    CMutableTransaction mtxA;
    mtxA.nVersion = 2;
    mtxA.vout.emplace_back(10 * COIN, GetScriptForDestination(sendDest));
    CAmount feeA = 0;
    int changePosA = -1;
    std::string errA;
    BOOST_REQUIRE_MESSAGE(wallet.FundTransaction(mtxA, feeA, false, CFeeRate(1000), changePosA, errA, false, false), errA);
    BOOST_REQUIRE(changePosA >= 0 && static_cast<size_t>(changePosA) < mtxA.vout.size());
    const CScript changeSpkA = mtxA.vout[changePosA].scriptPubKey;

    CMutableTransaction mtxB;
    mtxB.nVersion = 2;
    mtxB.vout.emplace_back(10 * COIN, GetScriptForDestination(sendDest));
    CAmount feeB = 0;
    int changePosB = -1;
    std::string errB;
    BOOST_REQUIRE_MESSAGE(wallet.FundTransaction(mtxB, feeB, false, CFeeRate(1000), changePosB, errB, false, false), errB);
    BOOST_REQUIRE(changePosB >= 0 && static_cast<size_t>(changePosB) < mtxB.vout.size());
    const CScript changeSpkB = mtxB.vout[changePosB].scriptPubKey;
    BOOST_CHECK(changeSpkA != changeSpkB);

    // 2. #23e: Locking an immature coinstake must NOT count in GetLockedCredit() or GetLockedCoins()
    CTxDestination stakeDest;
    BOOST_REQUIRE(wallet.getNewAddress(stakeDest, "immature_coinstake").result);
    CMutableTransaction mtxCoinstake;
    mtxCoinstake.nVersion = 2;
    mtxCoinstake.vin.emplace_back(COutPoint(wtx1.GetHash(), 0));
    mtxCoinstake.vout.emplace_back(0, CScript()); // coinstake marker
    mtxCoinstake.vout.emplace_back(25 * COIN, GetScriptForDestination(stakeDest));
    const CTransaction txCs(mtxCoinstake);
    BOOST_REQUIRE(txCs.IsCoinStake());
    wallet.LoadToWallet({&wallet, txCs});
    CWalletTx& wtxCs = wallet.mapWallet[txCs.GetHash()];
    SimpleFakeMine(wtxCs, pIdx2);
    BOOST_REQUIRE_GT(wtxCs.GetBlocksToMaturity(), 0);

    const CAmount lockedBefore = wallet.GetLockedCoins();
    const COutPoint csOut(txCs.GetHash(), 1);
    wallet.LockCoin(csOut);
    BOOST_CHECK_EQUAL(wtxCs.GetLockedCredit(), 0);
    BOOST_CHECK_EQUAL(wallet.GetLockedCoins(), lockedBefore);
    wallet.UnlockCoin(csOut);

    // 3. Low: SetAddressBook updates name while preserving prior purpose cleanly
    CTxDestination abDest;
    BOOST_REQUIRE(wallet.getNewAddress(abDest, "initial").result);
    BOOST_CHECK(wallet.SetAddressBook(abDest, "label1", "receive"));
    BOOST_CHECK(wallet.SetAddressBook(abDest, "label2", ""));
    BOOST_CHECK_EQUAL(wallet.mapAddressBook[abDest].name, "label2");
    BOOST_CHECK_EQUAL(wallet.mapAddressBook[abDest].purpose, "receive");
}

BOOST_AUTO_TEST_CASE(wallet_bumpfee_and_psbtbumpfee)
{
    mempool.clear();
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CTxDestination fundDest, recvDest;
    BOOST_REQUIRE(wallet.getNewAddress(fundDest, "bump_fund").result);
    BOOST_REQUIRE(wallet.getNewAddress(recvDest, "bump_recv").result);

    CWalletTx& wtxFund = ReceiveBalanceWith({CTxOut(50 * COIN, GetScriptForDestination(fundDest))}, wallet);
    SimpleFakeMine(wtxFund, chainActive.Tip());

    // Ensure -walletrbf defaults to enabled and CreateTransaction opts into BIP-125 RBF
    CWalletTx wtxOrig(&wallet);
    CReserveKey reserveKey(&wallet);
    CAmount origFee = 0;
    int changePos = -1;
    std::string failReason;
    std::vector<CRecipient> vecSend = {{GetScriptForDestination(recvDest), 10 * COIN, false}};
    BOOST_REQUIRE_MESSAGE(wallet.CreateTransaction(vecSend, wtxOrig, reserveKey, origFee, changePos, failReason), failReason);
    BOOST_CHECK(SignalsOptInRBF(wtxOrig));

    CWallet::CommitResult commitOrig = wallet.CommitTransaction(wtxOrig, reserveKey, nullptr);
    BOOST_REQUIRE_EQUAL(commitOrig.status, CWallet::CommitStatus::OK);
    const uint256 origTxid = wtxOrig.GetHash();
    BOOST_REQUIRE(mempool.exists(origTxid));

    // 1. Bumping at or below old feerate (10 sat/vB) is rejected by BIP-125 rules
    feebumper::BumpFeeOptions optsLow;
    optsLow.feeRate = CFeeRate(10000);
    optsLow.replaceable = true;
    std::vector<std::string> errors;
    CAmount reportedOldFee = 0;
    CAmount newFee = 0;
    CMutableTransaction mtxBumped;
    feebumper::Result lowRes = feebumper::CreateRateBumpTransaction(wallet, origTxid, optsLow, errors, reportedOldFee, newFee, mtxBumped);
    BOOST_CHECK(lowRes == feebumper::Result::INVALID_PARAMETER);

    // 2. Bump fee at higher feerate (30 sat/vB) via CreateRateBumpTransaction + SignTransaction + CommitTransaction
    feebumper::BumpFeeOptions opts;
    opts.feeRate = CFeeRate(30000);
    opts.replaceable = true;
    feebumper::Result res = feebumper::CreateRateBumpTransaction(wallet, origTxid, opts, errors, reportedOldFee, newFee, mtxBumped);
    BOOST_REQUIRE_MESSAGE(res == feebumper::Result::OK, (errors.empty() ? std::string("CreateRateBumpTransaction failed") : errors.front()));
    BOOST_CHECK_EQUAL(reportedOldFee, origFee);
    BOOST_CHECK_GT(newFee, origFee);

    BOOST_REQUIRE(feebumper::SignTransaction(wallet, mtxBumped));
    uint256 bumpedTxid;
    res = feebumper::CommitTransaction(wallet, origTxid, std::move(mtxBumped), errors, bumpedTxid);
    BOOST_REQUIRE_MESSAGE(res == feebumper::Result::OK, (errors.empty() ? std::string("CommitTransaction failed") : errors.front()));

    BOOST_CHECK(!mempool.exists(origTxid));
    BOOST_CHECK(mempool.exists(bumpedTxid));
    BOOST_CHECK_EQUAL(wallet.mapWallet[bumpedTxid].mapValue["replaces_txid"], origTxid.GetHex());
    BOOST_CHECK_EQUAL(wallet.mapWallet[origTxid].mapValue["replaced_by_txid"], bumpedTxid.GetHex());

    // 3. Subsequent psbtbumpfee-style unsigned bump on bumpedTxid produces valid decodable PSBT
    feebumper::BumpFeeOptions opts2;
    opts2.feeRate = CFeeRate(60000);
    CMutableTransaction mtxPsbt;
    CAmount oldFee2 = 0;
    CAmount newFee2 = 0;
    res = feebumper::CreateRateBumpTransaction(wallet, bumpedTxid, opts2, errors, oldFee2, newFee2, mtxPsbt);
    BOOST_REQUIRE_MESSAGE(res == feebumper::Result::OK, (errors.empty() ? std::string("CreateRateBumpTransaction #2 failed") : errors.front()));
    BOOST_CHECK_GT(newFee2, oldFee2);

    PartiallySignedTransaction psbt(mtxPsbt);
    const std::string psbtStr = EncodeBase64PSBT(psbt);
    PartiallySignedTransaction decodedPsbt;
    std::string decodeErr;
    BOOST_REQUIRE_MESSAGE(DecodeBase64PSBT(decodedPsbt, psbtStr, decodeErr), decodeErr);
    BOOST_CHECK_EQUAL(decodedPsbt.tx.vin.size(), mtxPsbt.vin.size());
    BOOST_CHECK_EQUAL(decodedPsbt.tx.vout.size(), mtxPsbt.vout.size());

    mempool.clear();
}

BOOST_AUTO_TEST_CASE(sqlite_wallet_backend_crud_txn_cursor_rewrite_backup)
{
    const fs::path dbPath = GetDataDir() / "sqlite_unit.dat";
    const fs::path bakPath = GetDataDir() / "sqlite_unit_bak.dat";
    const fs::path symPath = GetDataDir() / "sqlite_unit_sym.dat";
    const std::string dbKey = "sqlite_unit.dat";

    fs::remove(dbPath);
    fs::remove(bakPath);
    fs::remove(symPath);
    g_sqlitedb.CloseDb(dbKey);
    g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::SQLITE);

    // 1. Direct SQLiteDatabase CRUD, transaction commit/abort, cursor, IntegrityCheck, and BackupTo
    {
        SQLiteDatabase db;
        std::string err;
        BOOST_REQUIRE_MESSAGE(db.Open(dbPath.string(), true, false, false, err), err);
        BOOST_CHECK(db.IsOpen());
        BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(dbPath)), static_cast<int>(WalletDBFormat::SQLITE));
        BOOST_CHECK(IsSQLiteWalletFile(dbPath));
        BOOST_CHECK(!IsBDBWalletFile(dbPath));

        const std::vector<unsigned char> k1{'k', '1'};
        const std::vector<unsigned char> v1{'v', '1'};
        const std::vector<unsigned char> v1b{'v', '1', 'b'};
        const std::vector<unsigned char> kAbort{'k', 'A'};
        const std::vector<unsigned char> vAbort{'v', 'A'};

        BOOST_REQUIRE(db.WriteRaw(k1.data(), k1.size(), v1.data(), v1.size(), false));
        BOOST_CHECK(!db.WriteRaw(k1.data(), k1.size(), v1b.data(), v1b.size(), false)); // refuse overwrite
        BOOST_CHECK(db.WriteRaw(k1.data(), k1.size(), v1b.data(), v1b.size(), true));   // allow overwrite
        BOOST_CHECK(db.ExistsRaw(k1.data(), k1.size()));

        std::vector<unsigned char> readVal;
        BOOST_REQUIRE(db.ReadRaw(k1.data(), k1.size(), readVal));
        BOOST_CHECK(readVal == v1b);

        // Transaction abort must roll back uncommitted writes
        BOOST_REQUIRE(db.TxnBegin());
        BOOST_REQUIRE(db.WriteRaw(kAbort.data(), kAbort.size(), vAbort.data(), vAbort.size(), false));
        BOOST_REQUIRE(db.TxnAbort());
        BOOST_CHECK(!db.ExistsRaw(kAbort.data(), kAbort.size()));

        // Transaction commit must persist writes
        BOOST_REQUIRE(db.TxnBegin());
        BOOST_REQUIRE(db.WriteRaw(kAbort.data(), kAbort.size(), vAbort.data(), vAbort.size(), false));
        BOOST_REQUIRE(db.TxnCommit());
        BOOST_CHECK(db.ExistsRaw(kAbort.data(), kAbort.size()));
        BOOST_REQUIRE(db.EraseRaw(kAbort.data(), kAbort.size()));
        BOOST_CHECK(!db.ExistsRaw(kAbort.data(), kAbort.size()));

        std::string integrityDetails;
        BOOST_CHECK_MESSAGE(db.IntegrityCheck(integrityDetails), integrityDetails);
        BOOST_REQUIRE(db.EraseRaw(k1.data(), k1.size()));

        // Cursor iteration over serialized keys (DB_SET_RANGE -> DB_NEXT)
        CDataStream sk1(SER_DISK, CLIENT_VERSION), sv1(SER_DISK, CLIENT_VERSION);
        CDataStream sk2(SER_DISK, CLIENT_VERSION), sv2(SER_DISK, CLIENT_VERSION);
        sk1 << std::make_pair(std::string("name"), std::string("addrA"));
        sv1 << std::string("lblA");
        sk2 << std::make_pair(std::string("name"), std::string("addrB"));
        sv2 << std::string("lblB");
        BOOST_REQUIRE(db.WriteRaw(reinterpret_cast<const unsigned char*>(&sk1[0]), sk1.size(),
                                  reinterpret_cast<const unsigned char*>(&sv1[0]), sv1.size(), false));
        BOOST_REQUIRE(db.WriteRaw(reinterpret_cast<const unsigned char*>(&sk2[0]), sk2.size(),
                                  reinterpret_cast<const unsigned char*>(&sv2[0]), sv2.size(), false));

        std::unique_ptr<SQLiteCursor> cur = db.CreateCursor();
        BOOST_REQUIRE(cur != nullptr);
        int curCount = 0;
        unsigned int fFlags = DB_SET_RANGE;
        while (true) {
            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            CDataStream ssValue(SER_DISK, CLIENT_VERSION);
            if (fFlags == DB_SET_RANGE) {
                ssKey << std::make_pair(std::string("name"), std::string());
            }
            const int ret = cur->ReadAt(ssKey, ssValue, fFlags);
            fFlags = DB_NEXT;
            if (ret == DB_NOTFOUND) break;
            BOOST_REQUIRE_EQUAL(ret, 0);
            std::string strType;
            ssKey >> strType;
            if (strType != "name") continue;
            std::string addr, label;
            ssKey >> addr;
            ssValue >> label;
            BOOST_CHECK(addr == "addrA" || addr == "addrB");
            ++curCount;
        }
        BOOST_CHECK_EQUAL(curCount, 2);
        BOOST_REQUIRE(db.EraseRaw(reinterpret_cast<const unsigned char*>(&sk1[0]), sk1.size()));
        BOOST_REQUIRE(db.EraseRaw(reinterpret_cast<const unsigned char*>(&sk2[0]), sk2.size()));
        cur->Close();
        db.Close();
    }

    // 2. CWalletDB layer over SQLiteEnv: address book, uncommitted txn abort, LoadWallet cursor read, Rewrite, and Backup
    CKey ck1, ck2, ck3, ckTmp;
    ck1.MakeNewKey(true);
    ck2.MakeNewKey(true);
    ck3.MakeNewKey(true);
    ckTmp.MakeNewKey(true);
    const std::string addr1 = EncodeDestination(ck1.GetPubKey().GetID());
    const std::string addr2 = EncodeDestination(ck2.GetPubKey().GetID());
    const std::string addr3 = EncodeDestination(ck3.GetPubKey().GetID());
    const std::string addrTmp = EncodeDestination(ckTmp.GetPubKey().GetID());
    {
        CWalletDB wdb(dbKey, "cr+", true, WalletDBBackend::SQLITE);
        BOOST_REQUIRE(wdb.WriteName(addr1, "alpha"));
        BOOST_REQUIRE(wdb.WriteName(addr2, "beta"));
        BOOST_REQUIRE(wdb.WritePurpose(addr1, "receive"));

        BOOST_REQUIRE(wdb.TxnBegin());
        BOOST_REQUIRE(wdb.WriteName(addrTmp, "rolled_back"));
        BOOST_REQUIRE(wdb.TxnAbort());

        BOOST_REQUIRE(wdb.TxnBegin());
        BOOST_REQUIRE(wdb.WriteName(addr3, "gamma"));
        BOOST_REQUIRE(wdb.TxnCommit());
    }
    {
        CWallet wCheck(dbKey);
        LOCK(wCheck.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(dbKey, "r+", true, WalletDBBackend::SQLITE).LoadWallet(&wCheck), DB_LOAD_OK);
        BOOST_CHECK_EQUAL(wCheck.mapAddressBook.size(), 3U);
        BOOST_CHECK_EQUAL(wCheck.mapAddressBook[ck1.GetPubKey().GetID()].name, "alpha");
        BOOST_CHECK_EQUAL(wCheck.mapAddressBook[ck2.GetPubKey().GetID()].name, "beta");
        BOOST_CHECK_EQUAL(wCheck.mapAddressBook[ck3.GetPubKey().GetID()].name, "gamma");
        BOOST_CHECK_EQUAL(wCheck.mapAddressBook.count(ckTmp.GetPubKey().GetID()), 0U);
    }
    {
        CWalletDB wdb(dbKey, "r+", true, WalletDBBackend::SQLITE);
        BOOST_REQUIRE(wdb.EraseName(addr3));
    }

    g_sqlitedb.CloseDb(dbKey);
    BOOST_CHECK(g_sqlitedb.Rewrite(dbKey));

    std::string err;
    BOOST_REQUIRE_MESSAGE(g_sqlitedb.Backup(dbKey, bakPath, err), err);
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(bakPath)), static_cast<int>(WalletDBFormat::SQLITE));
    BOOST_CHECK(!g_sqlitedb.Backup(dbKey, bakPath, err)); // refuse overwrite
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(bakPath.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
        BOOST_REQUIRE_EQUAL(::symlink(bakPath.string().c_str(), symPath.string().c_str()), 0);
        BOOST_CHECK(!g_sqlitedb.Backup(dbKey, symPath, err));
    }
#endif

    g_sqlitedb.CloseDb(dbKey);
    g_sqlitedb.ClearBackendRegistration(dbKey);
    fs::remove(symPath);
    fs::remove(bakPath);
    fs::remove(dbPath);
}

BOOST_AUTO_TEST_CASE(migratewallet_bdb_to_sqlite_unencrypted_and_encrypted)
{
    // Reset mock bitdb to test real on-disk BDB -> SQLite atomic migration & rollback
    if (pwalletMain) {
        UnregisterValidationInterface(pwalletMain);
        delete pwalletMain;
        pwalletMain = nullptr;
    }
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    BOOST_REQUIRE(bitdb.Open(GetDataDir()));

    std::string warn, err;
    int rpcErr = 0;
    boost::system::error_code ecClean;

    // A. Unencrypted BDB wallet with ECDSA key, BLS key, DIP3 mnmeta, label, and tx
    const std::string plainName = "bdb_plain.dat";
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / plainName, ecClean);

    std::shared_ptr<CWallet> pPlain = g_wallet_manager.CreateWallet(
        plainName, false, false, SecureString(), false, false, false,
        WalletDBBackend::BDB, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pPlain != nullptr, err);
    const fs::path plainPath = ResolveWalletDBPath(pPlain->strWalletFile);
    bitdb.Flush(false);
    BOOST_CHECK_EQUAL(pPlain->GetDBFormatName(), "bdb");
    BOOST_CHECK_EQUAL(pwalletMain, pPlain.get());
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(plainPath)), static_cast<int>(WalletDBFormat::BDB));

    CKey opKeyPlain;
    opKeyPlain.MakeNewKey(true);
    CKeyID opIdPlain;
    std::string blsPubPlain;
    CBLSSecretKey blsSecPlain;
    uint256 txHashPlain;
    COutPoint mnOutPlain(GetRandHash(), 1);
    {
        LOCK2(cs_main, pPlain->cs_wallet);
        CTxDestination recvDest;
        BOOST_REQUIRE(pPlain->getNewAddress(recvDest, "plain_label").result);
        BOOST_REQUIRE(pPlain->StoreMasternodeOperatorKeyPair(opKeyPlain, opIdPlain, blsPubPlain));
        BOOST_REQUIRE(pPlain->GetBLSKey(opIdPlain, blsSecPlain));

        CMasternodeWalletRecord mnRec;
        mnRec.collateralOutpoint = mnOutPlain;
        mnRec.strAlias = "mn_mig_plain";
        mnRec.strService = "127.0.0.1:27999";
        mnRec.operatorKeyID = opIdPlain;
        mnRec.strOperatorBlsPubKey = blsPubPlain;
        mnRec.proTxHash = GetRandHash();
        BOOST_REQUIRE(pPlain->AddOrUpdateMasternodeMeta(mnRec));

        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtx.vout.emplace_back(25 * COIN, GetScriptForDestination(recvDest));
        CWalletTx wtx(pPlain.get(), CTransaction(mtx));
        BOOST_REQUIRE(pPlain->LoadToWallet(wtx));
        BOOST_REQUIRE(CWalletDB(pPlain->strWalletFile).WriteTx(wtx));
        txHashPlain = wtx.GetHash();
    }

    UniValue resPlain;
    BOOST_REQUIRE_MESSAGE(g_wallet_manager.MigrateWallet(plainName, SecureString(), resPlain, err, rpcErr), err);
    BOOST_CHECK_EQUAL(pwalletMain, pPlain.get()); // zero-UAF primary pointer preserved
    BOOST_CHECK_EQUAL(pPlain->GetDBFormatName(), "sqlite");
    BOOST_CHECK_EQUAL(find_value(resPlain, "format").get_str(), "sqlite");
    BOOST_CHECK_EQUAL(find_value(resPlain, "sha256_verified").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(resPlain, "integrity_check").get_str(), "ok");
    BOOST_CHECK_GE(find_value(resPlain, "keys_verified").get_int64(), 1);
    BOOST_CHECK_EQUAL(find_value(resPlain, "bls_keys_verified").get_int64(), 1);
    BOOST_CHECK_EQUAL(find_value(resPlain, "mnmeta_verified").get_int64(), 1);
    BOOST_CHECK_EQUAL(find_value(resPlain, "txcount").get_int64(), 1);
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(plainPath)), static_cast<int>(WalletDBFormat::SQLITE));

    const fs::path bakPlain(find_value(resPlain, "backup_path").get_str());
    BOOST_REQUIRE(fs::exists(bakPlain));
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(bakPlain)), static_cast<int>(WalletDBFormat::BDB));
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(bakPlain.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
    }
#endif

    // Repeat migratewallet on SQLite wallet must fail cleanly
    UniValue resRepeat;
    BOOST_CHECK(!g_wallet_manager.MigrateWallet(plainName, SecureString(), resRepeat, err, rpcErr));

    // B. Encrypted BDB wallet with encrypted cblskey + DIP3 mnmeta + tx + wrong passphrase rejection
    const std::string encName = "bdb_enc.dat";
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / encName, ecClean);

    std::shared_ptr<CWallet> pEnc = g_wallet_manager.CreateWallet(
        encName, false, false, SecureString(), false, false, false,
        WalletDBBackend::BDB, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pEnc != nullptr, err);
    const fs::path encPath = ResolveWalletDBPath(pEnc->strWalletFile);
    BOOST_CHECK_EQUAL(pEnc->GetDBFormatName(), "bdb");

    CKey opKeyEnc;
    opKeyEnc.MakeNewKey(true);
    CKeyID opIdEnc;
    std::string blsPubEnc;
    CBLSSecretKey blsSecEnc;
    uint256 txHashEnc;
    COutPoint mnOutEnc(GetRandHash(), 2);
    const SecureString pass("MigTest#Pass2026!");
    {
        LOCK2(cs_main, pEnc->cs_wallet);
        CTxDestination recvDest;
        BOOST_REQUIRE(pEnc->getNewAddress(recvDest, "enc_label").result);
        BOOST_REQUIRE(pEnc->StoreMasternodeOperatorKeyPair(opKeyEnc, opIdEnc, blsPubEnc));
        BOOST_REQUIRE(pEnc->GetBLSKey(opIdEnc, blsSecEnc));

        CMasternodeWalletRecord mnRec;
        mnRec.collateralOutpoint = mnOutEnc;
        mnRec.strAlias = "mn_mig_enc";
        mnRec.strService = "127.0.0.1:28000";
        mnRec.operatorKeyID = opIdEnc;
        mnRec.strOperatorBlsPubKey = blsPubEnc;
        mnRec.proTxHash = GetRandHash();
        BOOST_REQUIRE(pEnc->AddOrUpdateMasternodeMeta(mnRec));

        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtx.vout.emplace_back(30 * COIN, GetScriptForDestination(recvDest));
        CWalletTx wtx(pEnc.get(), CTransaction(mtx));
        BOOST_REQUIRE(pEnc->LoadToWallet(wtx));
        BOOST_REQUIRE(CWalletDB(pEnc->strWalletFile).WriteTx(wtx));
        txHashEnc = wtx.GetHash();
    }
    BOOST_REQUIRE(pEnc->EncryptWallet(pass));
    BOOST_REQUIRE(pEnc->IsCrypted() && pEnc->IsLocked());
    bitdb.Flush(false);

    // Wrong passphrase must fail before touching disk
    UniValue resBad;
    BOOST_CHECK(!g_wallet_manager.MigrateWallet(encName, SecureString("WrongPass"), resBad, err, rpcErr));
    BOOST_CHECK_EQUAL(rpcErr, RPC_WALLET_PASSPHRASE_INCORRECT);
    bitdb.Flush(false);
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(encPath)), static_cast<int>(WalletDBFormat::BDB));

    // Correct passphrase migrates losslessly
    UniValue resEnc;
    BOOST_REQUIRE_MESSAGE(g_wallet_manager.MigrateWallet(encName, pass, resEnc, err, rpcErr), err);
    BOOST_CHECK_EQUAL(pEnc->GetDBFormatName(), "sqlite");
    BOOST_CHECK_EQUAL(find_value(resEnc, "format").get_str(), "sqlite");
    BOOST_CHECK_EQUAL(find_value(resEnc, "sha256_verified").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(resEnc, "integrity_check").get_str(), "ok");
    BOOST_CHECK_EQUAL(find_value(resEnc, "bls_keys_verified").get_int64(), 1);
    BOOST_CHECK_EQUAL(find_value(resEnc, "mnmeta_verified").get_int64(), 1);
    BOOST_CHECK_EQUAL(find_value(resEnc, "txcount").get_int64(), 1);
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(encPath)), static_cast<int>(WalletDBFormat::SQLITE));

    const fs::path bakEnc(find_value(resEnc, "backup_path").get_str());
    BOOST_REQUIRE(fs::exists(bakEnc));
    BOOST_CHECK_EQUAL(static_cast<int>(DetectWalletDBFormat(bakEnc)), static_cast<int>(WalletDBFormat::BDB));
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(bakEnc.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
    }
#endif

    // Unload and reload encrypted SQLite wallet; verify decryption & metadata roundtrip
    pEnc.reset();
    BOOST_REQUIRE_MESSAGE(g_wallet_manager.UnloadWallet(encName, warn, err, rpcErr), err);
    std::shared_ptr<CWallet> pReloaded = g_wallet_manager.LoadWallet(encName, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pReloaded != nullptr, err);
    BOOST_CHECK_EQUAL(pReloaded->GetDBFormatName(), "sqlite");
    {
        LOCK(pReloaded->cs_wallet);
        BOOST_CHECK(pReloaded->IsCrypted());
        BOOST_CHECK(pReloaded->IsLocked());
        BOOST_REQUIRE(pReloaded->Unlock(pass));

        CKey ecCheck;
        CBLSSecretKey blsCheck;
        BOOST_REQUIRE(pReloaded->GetKey(opIdEnc, ecCheck));
        BOOST_CHECK(ecCheck == opKeyEnc);
        BOOST_REQUIRE(pReloaded->GetBLSKey(opIdEnc, blsCheck));
        BOOST_CHECK_EQUAL(std::memcmp(blsCheck.begin(), blsSecEnc.begin(), 32), 0);

        CMasternodeWalletRecord mnCheck;
        BOOST_REQUIRE(pReloaded->GetMasternodeMetaByAlias("mn_mig_enc", mnCheck));
        BOOST_CHECK(mnCheck.collateralOutpoint == mnOutEnc);
        BOOST_CHECK(pReloaded->mapWallet.count(txHashEnc) == 1);
        BOOST_CHECK(pReloaded->mapWallet.count(txHashPlain) == 0);
    }

    pPlain.reset();
    pReloaded.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove(bakPlain, ecClean);
    fs::remove(bakEnc, ecClean);
    fs::remove_all(plainPath.parent_path(), ecClean);
    fs::remove_all(encPath.parent_path(), ecClean);
}

static UniValue CallWalletTestRPCRaw(const std::string& method, const UniValue& params, const std::string& uri = "")
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.URI = uri;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

static UniValue CallWalletTestRPC(const std::string& method, const UniValue& params, const std::string& uri = "")
{
    try {
        return CallWalletTestRPCRaw(method, params, uri);
    } catch (const UniValue& objErr) {
        throw std::runtime_error(method + " failed: " + objErr.write());
    }
}

struct SignerArgResetGuard {
    bool hadArg{false};
    std::string prevVal;
    SignerArgResetGuard()
    {
        hadArg = mapArgs.count("-signer") > 0;
        if (hadArg) prevVal = mapArgs["-signer"];
    }
    ~SignerArgResetGuard()
    {
        if (hadArg) mapArgs["-signer"] = prevVal;
        else mapArgs.erase("-signer");
    }
};

BOOST_AUTO_TEST_CASE(wallet_descriptor_lifecycle_and_encryption)
{
    if (pwalletMain) {
        if (!g_wallet_manager.HasPointer(pwalletMain)) {
            UnregisterValidationInterface(pwalletMain);
            delete pwalletMain;
        }
        pwalletMain = nullptr;
    }
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();

    const std::string wName = "desc_lifecycle";
    const std::string uri = "/wallet/" + wName;
    boost::system::error_code ecClean;
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);

    // 1. Create descriptor wallet via RPC
    {
        UniValue p(UniValue::VARR);
        p.push_back(wName);
        p.push_back(false); // disable_private_keys
        p.push_back(false); // blank
        p.push_back(NullUniValue); // passphrase
        p.push_back(false); // avoid_reuse
        p.push_back(true);  // descriptors
        const UniValue res = CallWalletTestRPC("createwallet", p);
        BOOST_CHECK_EQUAL(find_value(res, "name").get_str(), wName);
        BOOST_CHECK_EQUAL(find_value(res, "format").get_str(), "sqlite");
    }

    const UniValue wInfo = CallWalletTestRPC("getwalletinfo", UniValue(UniValue::VARR), uri);
    BOOST_CHECK_EQUAL(find_value(wInfo, "descriptors").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(wInfo, "private_keys_enabled").get_bool(), true);

    // 2. listdescriptors (public vs private)
    {
        const UniValue pubList = CallWalletTestRPC("listdescriptors", UniValue(UniValue::VARR), uri);
        const UniValue& descs = find_value(pubList, "descriptors");
        BOOST_REQUIRE(descs.isArray());
        BOOST_CHECK_EQUAL(descs.size(), 8U); // 4 receive + 4 internal (44/49/84/86)
        for (size_t i = 0; i < descs.size(); ++i) {
            const std::string d = find_value(descs[i], "desc").get_str();
            std::string perr;
            auto parsed = ParseDescriptor(d, perr, true);
            BOOST_REQUIRE_MESSAGE(parsed != nullptr, perr);
            BOOST_CHECK(!parsed->HasPrivateKeys());
        }

        UniValue pPriv(UniValue::VARR);
        pPriv.push_back(true);
        const UniValue privList = CallWalletTestRPC("listdescriptors", pPriv, uri);
        const UniValue& privDescs = find_value(privList, "descriptors");
        BOOST_REQUIRE_EQUAL(privDescs.size(), 8U);
        bool sawPrivKey = false;
        for (size_t i = 0; i < privDescs.size(); ++i) {
            std::string perr;
            auto parsed = ParseDescriptor(find_value(privDescs[i], "desc").get_str(), perr, true);
            BOOST_REQUIRE_MESSAGE(parsed != nullptr, perr);
            if (parsed->HasPrivateKeys()) {
                sawPrivKey = true;
            }
        }
        BOOST_CHECK(sawPrivKey);
    }

    // 3. getnewaddress + getaddressinfo for legacy, p2sh-segwit, bech32, bech32m
    std::string trAddr;
    for (const std::string& addrType : {"legacy", "p2sh-segwit", "bech32", "bech32m"}) {
        UniValue ga(UniValue::VARR);
        ga.push_back("lbl_" + addrType);
        ga.push_back(addrType);
        const std::string addr = CallWalletTestRPC("getnewaddress", ga, uri).get_str();
        if (addrType == "bech32m") trAddr = addr;

        UniValue gi(UniValue::VARR);
        gi.push_back(addr);
        const UniValue info = CallWalletTestRPC("getaddressinfo", gi, uri);
        BOOST_CHECK_EQUAL(find_value(info, "ismine").get_bool(), true);
        BOOST_CHECK(info.exists("desc"));
        BOOST_CHECK(!find_value(info, "desc").get_str().empty());
        BOOST_CHECK(info.exists("hdkeypath"));
    }

    // 4. importdescriptors (single static wpkh key)
    CKey impKey;
    impKey.MakeNewKey(true);
    {
        UniValue reqArr(UniValue::VARR);
        UniValue item(UniValue::VOBJ);
        item.pushKV("desc", AddDescriptorChecksum("wpkh(" + KeyIO::EncodeSecret(impKey) + ")"));
        item.pushKV("timestamp", "now");
        item.pushKV("active", false);
        item.pushKV("label", "imported_wpkh");
        reqArr.push_back(item);
        UniValue impParams(UniValue::VARR);
        impParams.push_back(reqArr);
        const UniValue impRes = CallWalletTestRPC("importdescriptors", impParams, uri);
        BOOST_REQUIRE_EQUAL(impRes.size(), 1U);
        BOOST_CHECK_EQUAL(find_value(impRes[0], "success").get_bool(), true);

        UniValue gi(UniValue::VARR);
        gi.push_back(EncodeDestination(WitnessV0KeyHash(impKey.GetPubKey().GetID())));
        const UniValue info = CallWalletTestRPC("getaddressinfo", gi, uri);
        BOOST_CHECK_EQUAL(find_value(info, "ismine").get_bool(), true);
    }

    // 5. EncryptWallet -> locked descriptor wallet preserves BIP-86 ISMINE_SPENDABLE and blocks private listing until unlocked
    {
        UniValue encP(UniValue::VARR);
        encP.push_back("Desc#Pass2026!");
        BOOST_CHECK_NO_THROW(CallWalletTestRPC("encryptwallet", encP, uri));
    }

    // Unload & reload from disk
    {
        UniValue unP(UniValue::VARR);
        CallWalletTestRPC("unloadwallet", unP, uri);
        UniValue ldP(UniValue::VARR);
        ldP.push_back(wName);
        CallWalletTestRPC("loadwallet", ldP);
    }

    // Private descriptor export must fail while locked
    {
        UniValue pPriv(UniValue::VARR);
        pPriv.push_back(true);
        BOOST_CHECK_THROW(CallWalletTestRPCRaw("listdescriptors", pPriv, uri), UniValue);
    }

    // Locked encrypted descriptor wallet must still recognize BIP-86 Taproot address as spendable
    {
        std::shared_ptr<CWallet> pw = g_wallet_manager.GetWallet(wName);
        BOOST_REQUIRE(pw != nullptr);
        LOCK(pw->cs_wallet);
        BOOST_CHECK(pw->IsCrypted() && pw->IsLocked());
        const CTxDestination dTr = DecodeDestination(trAddr);
        BOOST_CHECK_EQUAL(IsMine(*pw, dTr), ISMINE_SPENDABLE);
    }

    // Unlock allows private descriptor listing and deriving new addresses
    {
        {
            std::shared_ptr<CWallet> pw = g_wallet_manager.GetWallet(wName);
            BOOST_REQUIRE(pw != nullptr);
            LOCK(pw->cs_wallet);
            BOOST_REQUIRE(pw->Unlock(SecureString("Desc#Pass2026!")));
        }

        UniValue pPriv(UniValue::VARR);
        pPriv.push_back(true);
        const UniValue privList = CallWalletTestRPC("listdescriptors", pPriv, uri);
        const UniValue& privDescs = find_value(privList, "descriptors");
        BOOST_CHECK_GE(privDescs.size(), 9U);
        bool sawUnlockedPriv = false;
        for (size_t i = 0; i < privDescs.size(); ++i) {
            std::string perr;
            auto parsed = ParseDescriptor(find_value(privDescs[i], "desc").get_str(), perr, true);
            if (parsed && parsed->HasPrivateKeys()) {
                sawUnlockedPriv = true;
            }
        }
        BOOST_CHECK(sawUnlockedPriv);

        UniValue ga(UniValue::VARR);
        ga.push_back("after_unlock");
        ga.push_back("bech32m");
        const std::string nextTr = CallWalletTestRPC("getnewaddress", ga, uri).get_str();
        BOOST_CHECK(nextTr != trAddr);
        const CTxDestination nextDest = DecodeDestination(nextTr);
        BOOST_CHECK(boost::get<WitnessV1Taproot>(&nextDest) != nullptr);
    }

    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);
}

BOOST_AUTO_TEST_CASE(wallet_bip86_taproot_spendability_and_tx)
{
    mempool.clear();
    CWallet& wallet = *pwalletMain;
    CTxDestination trRecvDest, destOut;
    {
        LOCK2(cs_main, wallet.cs_wallet);
        wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
        wallet.SetupSPKM(false);

        CPubKey recvPub;
        BOOST_REQUIRE(wallet.GetKeyFromPool(recvPub, HDChain::ChangeType::EXTERNAL));
        const CXOnlyPubKey intX(recvPub);
        const CXOnlyPubKey outX(intX.CreateTapTweak(nullptr, nullptr));
        trRecvDest = WitnessV1Taproot(outX);
        BOOST_CHECK_EQUAL(IsMine(wallet, trRecvDest), ISMINE_SPENDABLE);

        BOOST_REQUIRE(wallet.getNewAddress(destOut, "tr_out").result);

        // Encrypt & lock wallet: BIP-86 output must remain ISMINE_SPENDABLE via AddCryptedKey -> RegisterKeyPathTaprootLocked
        const SecureString pass("TapPass2026!");
        BOOST_REQUIRE(wallet.EncryptWallet(pass));
        BOOST_CHECK(wallet.IsCrypted() && wallet.IsLocked());
        BOOST_CHECK_EQUAL(IsMine(wallet, trRecvDest), ISMINE_SPENDABLE);

        CWalletTx& wtxFund = ReceiveBalanceWith({CTxOut(50 * COIN, GetScriptForDestination(trRecvDest))}, wallet);
        SimpleFakeMine(wtxFund, chainActive.Tip());

        // Unlock to sign and spend the BIP-86 Taproot UTXO cleanly
        BOOST_REQUIRE(wallet.Unlock(pass));

        CWalletTx wtxSpend(&wallet);
        CReserveKey reserveKey(&wallet);
        CAmount fee = 0;
        int changePos = -1;
        std::string failReason;
        std::vector<CRecipient> vecSend = {{GetScriptForDestination(destOut), 20 * COIN, false}};
        BOOST_REQUIRE_MESSAGE(wallet.CreateTransaction(vecSend, wtxSpend, reserveKey, fee, changePos, failReason), failReason);

        // Verify the created Taproot-spending transaction passes consensus VerifyScript with STANDARD_SCRIPT_VERIFY_FLAGS
        const CTransaction txConst(wtxSpend);
        BOOST_REQUIRE_EQUAL(txConst.vin.size(), 1U);
        const CScript& prevSpk = wtxFund.vout[0].scriptPubKey;
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {CTxOut(50 * COIN, prevSpk)});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(
            VerifyScript(txConst.vin[0].scriptSig,
                         prevSpk,
                         &txConst.vin[0].scriptWitness,
                         STANDARD_SCRIPT_VERIFY_FLAGS,
                         TransactionSignatureChecker(&txConst, 0, 50 * COIN, precom),
                         &serror),
            ScriptErrorString(serror));

        // Also test walletprocesspsbt on a Taproot input (unsigned metadata population + signing)
        CMutableTransaction mtxPsbt;
        mtxPsbt.nVersion = 2;
        mtxPsbt.vin.emplace_back(COutPoint(wtxFund.GetHash(), 0));
        mtxPsbt.vout.emplace_back(49 * COIN, GetScriptForDestination(destOut));
        PartiallySignedTransaction psbt(mtxPsbt);
        psbt.inputs[0].witness_utxo = wtxFund.vout[0];

        UniValue metaParams(UniValue::VARR);
        metaParams.push_back(EncodeBase64PSBT(psbt));
        metaParams.push_back(false);
        metaParams.push_back("ALL");
        metaParams.push_back(true); // bip32derivs -> populate tap_internal_key prior to finalization
        const UniValue metaRes = CallWalletTestRPC("walletprocesspsbt", metaParams);
        BOOST_CHECK_EQUAL(find_value(metaRes, "complete").get_bool(), false);
        PartiallySignedTransaction metaPsbt;
        std::string decErr;
        BOOST_REQUIRE(DecodeBase64PSBT(metaPsbt, find_value(metaRes, "psbt").get_str(), decErr));
        BOOST_CHECK(!metaPsbt.inputs[0].tap_internal_key.IsNull());

        UniValue psbtParams(UniValue::VARR);
        psbtParams.push_back(EncodeBase64PSBT(psbt));
        psbtParams.push_back(true);
        const UniValue pRes = CallWalletTestRPC("walletprocesspsbt", psbtParams);
        BOOST_CHECK_EQUAL(find_value(pRes, "complete").get_bool(), true);

        PartiallySignedTransaction signedPsbt;
        BOOST_REQUIRE(DecodeBase64PSBT(signedPsbt, find_value(pRes, "psbt").get_str(), decErr));
        BOOST_CHECK(!signedPsbt.inputs[0].final_script_witness.IsNull());

        CMutableTransaction finalTx;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(signedPsbt, finalTx));
        const CTransaction finalConst(finalTx);
        PrecomputedTransactionData finalPrecom(finalConst);
        finalPrecom.Init(finalConst, {CTxOut(50 * COIN, prevSpk)});
        BOOST_CHECK(VerifyScript(finalConst.vin[0].scriptSig,
                                 prevSpk,
                                 &finalConst.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&finalConst, 0, 50 * COIN, finalPrecom),
                                 &serror));
    }
}

BOOST_AUTO_TEST_CASE(wallet_external_signer_hwi_end_to_end)
{
    if (pwalletMain) {
        if (!g_wallet_manager.HasPointer(pwalletMain)) {
            UnregisterValidationInterface(pwalletMain);
            delete pwalletMain;
        }
        pwalletMain = nullptr;
    }
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();

    SignerArgResetGuard argGuard;
    const fs::path tmpDir = GetDataDir() / ("mock_hwi_" + fs::unique_path().string());
    fs::create_directories(tmpDir);
    struct DirCleanup {
        fs::path p;
        ~DirCleanup()
        {
            boost::system::error_code ec;
            fs::remove_all(p, ec);
        }
    } dirCleanup{tmpDir};

    // 1. Verify shell-metacharacter rejection in ParseCommandArgv
    {
        std::vector<std::string> argvOut;
        std::string parseErr;
        BOOST_CHECK(!ExternalSigner::ParseCommandArgv("/usr/bin/hwi; id", argvOut, parseErr));
        BOOST_CHECK(!ExternalSigner::ParseCommandArgv("/usr/bin/hwi | cat", argvOut, parseErr));
        BOOST_CHECK(!ExternalSigner::ParseCommandArgv("/usr/bin/hwi $(id)", argvOut, parseErr));
        BOOST_CHECK(ExternalSigner::ParseCommandArgv("/usr/bin/python3 /tmp/hwi.py", argvOut, parseErr));
    }

    // 2. Derive real deterministic keys for the mock external signer (BIP-84 + BIP-86)
    std::vector<unsigned char> seed(32, 0x5A);
    CExtKey master;
    master.SetSeed(seed.data(), seed.size());
    const CKeyID rootId = master.Neuter().pubkey.GetID();
    const std::string fp = HexStr(rootId.begin(), rootId.begin() + 4);

    CExtKey acct84, acct86;
    BOOST_REQUIRE(master.Derive(acct84, 84 | 0x80000000U));
    BOOST_REQUIRE(master.Derive(acct86, 86 | 0x80000000U));
    const std::string xpub84 = KeyIO::EncodeExtPubKey(acct84.Neuter());
    const std::string xpub86 = KeyIO::EncodeExtPubKey(acct86.Neuter());

    const std::string descWpkhRecv = AddDescriptorChecksum("wpkh([" + fp + "/84h]" + xpub84 + "/0/*)");
    const std::string descWpkhInt = AddDescriptorChecksum("wpkh([" + fp + "/84h]" + xpub84 + "/1/*)");
    const std::string descTrRecv = AddDescriptorChecksum("tr([" + fp + "/86h]" + xpub86 + "/0/*)");
    const std::string descTrInt = AddDescriptorChecksum("tr([" + fp + "/86h]" + xpub86 + "/1/*)");

    // Build mock HWI Python executable & state file inside tmpDir
    const fs::path scriptPath = tmpDir / "mock_hwi.py";
    const fs::path cfgPath = tmpDir / "mock_cfg.json";
    {
        std::ofstream py(scriptPath.string());
        py << "#!/usr/bin/env python3\n"
           << "import json, sys\n"
           << "with open(" << UniValue(cfgPath.string()).write() << ", 'r') as f:\n"
           << "    cfg = json.load(f)\n"
           << "args = sys.argv[1:]\n"
           << "cmd = None\n"
           << "for a in args:\n"
           << "    if a in ('enumerate', 'getdescriptors', 'displayaddress', 'signtx'):\n"
           << "        cmd = a\n"
           << "        break\n"
           << "if cmd == 'enumerate':\n"
           << "    print(json.dumps([{'fingerprint': cfg['fp'], 'type': 'trezor', 'model': 'trezor_t', 'label': 'MockHWI'}]))\n"
           << "elif cmd == 'getdescriptors':\n"
           << "    print(json.dumps({'receive': cfg['receive'], 'internal': cfg['internal']}))\n"
           << "elif cmd == 'displayaddress':\n"
           << "    idx = args.index('--desc')\n"
           << "    desc = args[idx + 1]\n"
           << "    if cfg.get('force_bad_addr'):\n"
           << "        print(json.dumps({'address': cfg['bad_addr']}))\n"
           << "    else:\n"
           << "        print(json.dumps({'address': cfg['display_map'][desc]}))\n"
           << "elif cmd == 'signtx':\n"
           << "    assert '--stdin' in args, 'missing --stdin'\n"
           << "    assert not any(a.startswith('cHNid') for a in args), 'psbt passed in argv'\n"
           << "    psbt_in = sys.stdin.read().strip()\n"
           << "    assert psbt_in.startswith('cHNid'), 'missing psbt on stdin'\n"
           << "    if cfg.get('force_mutate_tx'):\n"
           << "        print(json.dumps({'psbt': cfg['mutated_psbt']}))\n"
           << "    else:\n"
           << "        print(json.dumps({'psbt': cfg['signed_psbt']}))\n"
           << "else:\n"
           << "    sys.exit(2)\n";
    }
#ifndef WIN32
    BOOST_REQUIRE_EQUAL(::chmod(scriptPath.string().c_str(), 0755), 0);
#endif

    auto writeCfg = [&](const UniValue& cfg) {
        std::ofstream out(cfgPath.string());
        out << cfg.write(2);
    };

    UniValue cfg(UniValue::VOBJ);
    cfg.pushKV("fp", fp);
    UniValue recArr(UniValue::VARR), intArr(UniValue::VARR);
    recArr.push_back(descWpkhRecv);
    recArr.push_back(descTrRecv);
    intArr.push_back(descWpkhInt);
    intArr.push_back(descTrInt);
    cfg.pushKV("receive", recArr);
    cfg.pushKV("internal", intArr);
    cfg.pushKV("display_map", UniValue(UniValue::VOBJ));
    cfg.pushKV("bad_addr", EncodeDestination(WitnessV0KeyHash(rootId)));
    cfg.pushKV("force_bad_addr", false);
    cfg.pushKV("force_mutate_tx", false);
    cfg.pushKV("signed_psbt", "");
    cfg.pushKV("mutated_psbt", "");
    writeCfg(cfg);

    mapArgs["-signer"] = scriptPath.string();

    // 3. enumeratesigners RPC
    {
        const UniValue res = CallWalletTestRPC("enumeratesigners", UniValue(UniValue::VARR));
        const UniValue& signers = find_value(res, "signers");
        BOOST_REQUIRE_EQUAL(signers.size(), 1U);
        BOOST_CHECK_EQUAL(find_value(signers[0], "fingerprint").get_str(), fp);
    }

    // 4. createwallet with external_signer=true
    const std::string extName = "hwi_watch";
    const std::string extUri = "/wallet/" + extName;
    boost::system::error_code ecClean;
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / extName, ecClean);
    {
        UniValue p(UniValue::VARR);
        p.push_back(extName);
        p.push_back(true);         // disable_private_keys
        p.push_back(false);        // blank
        p.push_back(NullUniValue); // passphrase
        p.push_back(false);        // avoid_reuse
        p.push_back(true);         // descriptors
        p.push_back(true);         // external_signer
        const UniValue res = CallWalletTestRPC("createwallet", p);
        BOOST_CHECK_EQUAL(find_value(res, "name").get_str(), extName);
    }

    const UniValue extInfo = CallWalletTestRPC("getwalletinfo", UniValue(UniValue::VARR), extUri);
    BOOST_CHECK_EQUAL(find_value(extInfo, "descriptors").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(extInfo, "external_signer").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(extInfo, "private_keys_enabled").get_bool(), false);

    // 5. Derive bech32m Taproot address from external-signer wallet & verify walletdisplayaddress + mismatch guard
    UniValue ga(UniValue::VARR);
    ga.push_back("hw_tr");
    ga.push_back("bech32m");
    const std::string hwTrAddr = CallWalletTestRPC("getnewaddress", ga, extUri).get_str();
    const CTxDestination hwDest = DecodeDestination(hwTrAddr);
    BOOST_REQUIRE(boost::get<WitnessV1Taproot>(&hwDest) != nullptr);

    std::shared_ptr<CWallet> pExtWallet = g_wallet_manager.GetWallet(extName);
    BOOST_REQUIRE(pExtWallet != nullptr);
    std::string concreteDesc, outFp;
    BOOST_REQUIRE(pExtWallet->FindDescriptorForScript(GetScriptForDestination(hwDest), concreteDesc, outFp));
    BOOST_CHECK_EQUAL(outFp, fp);

    {
        UniValue dMap(UniValue::VOBJ);
        dMap.pushKV(concreteDesc, hwTrAddr);
        cfg.pushKV("display_map", dMap);
        writeCfg(cfg);

        UniValue da(UniValue::VARR);
        da.push_back(hwTrAddr);
        const UniValue dispRes = CallWalletTestRPC("walletdisplayaddress", da, extUri);
        BOOST_CHECK_EQUAL(find_value(dispRes, "address").get_str(), hwTrAddr);

        // MITM mismatched address from hardware wallet must fail cleanly
        cfg.pushKV("force_bad_addr", true);
        writeCfg(cfg);
        BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletdisplayaddress", da, extUri), UniValue);
        cfg.pushKV("force_bad_addr", false);
    }

    // 6. External PSBT signing + transaction-mutation guard
    CExtKey chain0, child0;
    BOOST_REQUIRE(acct86.Derive(chain0, 0));
    BOOST_REQUIRE(chain0.Derive(child0, 0));
    CBasicKeyStore hwPrivStore;
    BOOST_REQUIRE(hwPrivStore.AddKey(child0.key));

    const CScript utxoSpk = GetScriptForDestination(hwDest);
    CMutableTransaction mtxPsbt;
    mtxPsbt.nVersion = 2;
    mtxPsbt.vin.emplace_back(COutPoint(GetRandHash(), 0));
    mtxPsbt.vout.emplace_back(9 * COIN, utxoSpk);
    PartiallySignedTransaction unsignedPsbt(mtxPsbt);
    unsignedPsbt.inputs[0].witness_utxo = CTxOut(10 * COIN, utxoSpk);

    PartiallySignedTransaction signedPsbt = unsignedPsbt;
    {
        LOCK(cs_main);
        // Wallet populates BIP-341 tap_internal_key / tap_bip32_paths via walletprocesspsbt(..., sign=false)
        UniValue ppMeta(UniValue::VARR);
        ppMeta.push_back(EncodeBase64PSBT(unsignedPsbt));
        ppMeta.push_back(false);
        const UniValue metaRes = CallWalletTestRPC("walletprocesspsbt", ppMeta, extUri);
        std::string dErr;
        BOOST_REQUIRE(DecodeBase64PSBT(signedPsbt, find_value(metaRes, "psbt").get_str(), dErr));
    }
    BOOST_REQUIRE(SignPSBTInput(hwPrivStore, signedPsbt, 0));
    BOOST_REQUIRE(FinalizePSBT(signedPsbt));

    // Also build a mutated-output PSBT to verify ExternalSigner::SignTransaction rejects topology/hash tampering
    CMutableTransaction mtxMut = mtxPsbt;
    mtxMut.vout[0].nValue -= 1000;
    PartiallySignedTransaction mutatedPsbt(mtxMut);
    mutatedPsbt.inputs[0].witness_utxo = CTxOut(10 * COIN, utxoSpk);

    cfg.pushKV("signed_psbt", EncodeBase64PSBT(signedPsbt));
    cfg.pushKV("mutated_psbt", EncodeBase64PSBT(mutatedPsbt));
    writeCfg(cfg);

    {
        UniValue ppSign(UniValue::VARR);
        ppSign.push_back(EncodeBase64PSBT(unsignedPsbt));
        ppSign.push_back(true);
        const UniValue signRes = CallWalletTestRPC("walletprocesspsbt", ppSign, extUri);
        BOOST_CHECK_EQUAL(find_value(signRes, "complete").get_bool(), true);

        PartiallySignedTransaction merged;
        std::string decErr;
        BOOST_REQUIRE(DecodeBase64PSBT(merged, find_value(signRes, "psbt").get_str(), decErr));
        CMutableTransaction finalTx;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(merged, finalTx));
        const CTransaction finalConst(finalTx);
        PrecomputedTransactionData precom(finalConst);
        precom.Init(finalConst, {CTxOut(10 * COIN, utxoSpk)});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(finalConst.vin[0].scriptSig,
                                 utxoSpk,
                                 &finalConst.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&finalConst, 0, 10 * COIN, precom),
                                 &serror));

        // Mutated tx returned by rogue signer must be rejected
        cfg.pushKV("force_mutate_tx", true);
        writeCfg(cfg);
        BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletprocesspsbt", ppSign, extUri), UniValue);
    }

    pExtWallet.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / extName, ecClean);
}

BOOST_AUTO_TEST_CASE(descriptor_hardened_lookahead_and_locked_failclosed)
{
    boost::system::error_code ecClean;
    const std::string wName = "desc_hardened_unit";
    const std::string uri = "/wallet/" + wName;
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);

    std::string err, warn;
    int rpcErr = 0;
    std::shared_ptr<CWallet> pw = g_wallet_manager.CreateWallet(
        wName, /*disablePrivateKeys=*/false, /*blank=*/true, SecureString(),
        /*avoidReuse=*/false, /*descriptors=*/true, /*externalSigner=*/false,
        WalletDBBackend::SQLITE, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pw != nullptr, err);

    std::vector<unsigned char> seed(32, 0x33);
    CExtKey master;
    master.SetSeed(seed.data(), seed.size());
    const std::string xprvRoot = KeyIO::EncodeExtKey(master);

    // 1. Hardened wildcard (*h / *') must be rejected cleanly on importdescriptors
    {
        UniValue reqArr(UniValue::VARR);
        UniValue item(UniValue::VOBJ);
        item.pushKV("desc", AddDescriptorChecksum("wpkh(" + xprvRoot + "/84h/0h/0h/0/*h)"));
        item.pushKV("timestamp", "now");
        item.pushKV("active", true);
        UniValue range(UniValue::VARR);
        range.push_back(0);
        range.push_back(2);
        item.pushKV("range", range);
        reqArr.push_back(item);
        UniValue p(UniValue::VARR);
        p.push_back(reqArr);
        const UniValue res = CallWalletTestRPC("importdescriptors", p, uri);
        BOOST_REQUIRE_EQUAL(res.size(), 1U);
        BOOST_CHECK_EQUAL(find_value(res[0], "success").get_bool(), false);
    }

    // 2. Hardened-prefix descriptor derives past range_end while unlocked with HaveKey() == true
    {
        UniValue reqArr(UniValue::VARR);
        UniValue item(UniValue::VOBJ);
        item.pushKV("desc", AddDescriptorChecksum("wpkh(" + xprvRoot + "/84h/0h/0h/0/*)"));
        item.pushKV("timestamp", "now");
        item.pushKV("active", true);
        UniValue range(UniValue::VARR);
        range.push_back(0);
        range.push_back(2);
        item.pushKV("range", range);
        reqArr.push_back(item);
        UniValue p(UniValue::VARR);
        p.push_back(reqArr);
        const UniValue res = CallWalletTestRPC("importdescriptors", p, uri);
        BOOST_REQUIRE_EQUAL(res.size(), 1U);
        BOOST_CHECK_EQUAL(find_value(res[0], "success").get_bool(), true);

        LOCK(pw->cs_wallet);
        for (int i = 0; i < 4; ++i) {
            CTxDestination d;
            std::string dErr;
            BOOST_REQUIRE_MESSAGE(pw->GetNewDescriptorDestination("bech32", false, d, dErr), dErr);
            const auto* wit = boost::get<WitnessV0KeyHash>(&d);
            BOOST_REQUIRE(wit != nullptr);
            BOOST_CHECK(pw->HaveKey(CKeyID(*wit)));
            BOOST_CHECK_EQUAL(IsMine(*pw, d), ISMINE_SPENDABLE);
        }
    }

    // 3. Re-import small range [0, 1], encrypt & lock, and verify fail-closed past pre-generated keys
    {
        std::vector<unsigned char> seed2(32, 0x34);
        CExtKey master2;
        master2.SetSeed(seed2.data(), seed2.size());
        const std::string xprv2 = KeyIO::EncodeExtKey(master2);

        UniValue reqArr(UniValue::VARR);
        UniValue item(UniValue::VOBJ);
        item.pushKV("desc", AddDescriptorChecksum("wpkh(" + xprv2 + "/84h/0h/0h/0/*)"));
        item.pushKV("timestamp", "now");
        item.pushKV("active", true);
        UniValue range(UniValue::VARR);
        range.push_back(0);
        range.push_back(1);
        item.pushKV("range", range);
        reqArr.push_back(item);
        UniValue p(UniValue::VARR);
        p.push_back(reqArr);
        const UniValue res = CallWalletTestRPC("importdescriptors", p, uri);
        BOOST_REQUIRE_EQUAL(find_value(res[0], "success").get_bool(), true);

        BOOST_REQUIRE(pw->EncryptWallet(SecureString("LockFailClosed#26")));
        LOCK(pw->cs_wallet);
        BOOST_REQUIRE(pw->IsCrypted() && pw->IsLocked());

        // Pre-generated lookahead [0, 1] succeeds while locked without adding watch-only
        for (int i = 0; i < 2; ++i) {
            CTxDestination d;
            std::string dErr;
            BOOST_REQUIRE_MESSAGE(pw->GetNewDescriptorDestination("bech32", false, d, dErr), dErr);
            BOOST_CHECK(!pw->HaveWatchOnly(GetScriptForDestination(d)));
        }

        // Index 2 (> range_end=1) while locked must fail closed
        CTxDestination exhaustedDest;
        std::string failErr;
        BOOST_CHECK(!pw->GetNewDescriptorDestination("bech32", false, exhaustedDest, failErr));
        BOOST_CHECK(!failErr.empty());
    }

    pw.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);
}

BOOST_AUTO_TEST_CASE(wallet_lifecycle_close_db_refcount_and_primary_wallet)
{
    BOOST_CHECK_EQUAL(g_wallet_manager.GetPrimaryWallet().get(), pwalletMain);

    const std::string dbKey = "refcount_guard_unit.dat";
    const fs::path dbPath = GetDataDir() / dbKey;
    fs::remove(dbPath);
    g_sqlitedb.CloseDb(dbKey);
    g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::SQLITE);

    SQLiteDatabase* pDb = nullptr;
    std::string err;
    BOOST_REQUIRE_MESSAGE(g_sqlitedb.OpenDb(dbKey, true, false, pDb, err), err);
    BOOST_REQUIRE(pDb != nullptr);

    // CloseDb must refuse to close or delete handle while refcount > 0
    g_sqlitedb.CloseDb(dbKey);
    {
        LOCK(g_sqlitedb.cs_db);
        BOOST_CHECK_GT(g_sqlitedb.mapFileUseCount[dbKey], 0);
        BOOST_CHECK(g_sqlitedb.mapDb.count(dbKey) == 1 && g_sqlitedb.mapDb[dbKey] != nullptr);
    }

    g_sqlitedb.ReleaseDb(dbKey);
    g_sqlitedb.CloseDb(dbKey);
    {
        LOCK(g_sqlitedb.cs_db);
        BOOST_CHECK(g_sqlitedb.mapDb.count(dbKey) == 0);
    }
    g_sqlitedb.ClearBackendRegistration(dbKey);
    fs::remove(dbPath);
}

BOOST_AUTO_TEST_CASE(feebumper_rejects_silent_payment_and_tracks_descriptor_change)
{
    mempool.clear();
    boost::system::error_code ecClean;
    const std::string wName = "feebump_desc_unit";
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);

    // 1. Reject fee-bumping Silent Payment tagged transaction
    {
        CWallet& wallet = *pwalletMain;
        LOCK2(cs_main, wallet.cs_wallet);
        wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
        wallet.SetupSPKM(false);

        CTxDestination spFund, spRecv;
        BOOST_REQUIRE(wallet.getNewAddress(spFund, "sp_fund").result);
        BOOST_REQUIRE(wallet.getNewAddress(spRecv, "sp_recv").result);
        CWalletTx& wtxFund = ReceiveBalanceWith({CTxOut(20 * COIN, GetScriptForDestination(spFund))}, wallet);
        SimpleFakeMine(wtxFund, chainActive.Tip());

        CWalletTx wtxSp(&wallet);
        CReserveKey rk(&wallet);
        CAmount fee = 0;
        int changePos = -1;
        std::string fail;
        std::vector<CRecipient> vecSend = {{GetScriptForDestination(spRecv), 5 * COIN, false}};
        BOOST_REQUIRE(wallet.CreateTransaction(vecSend, wtxSp, rk, fee, changePos, fail));
        wtxSp.mapValue["silent_payment"] = "1";
        BOOST_REQUIRE_EQUAL(wallet.CommitTransaction(wtxSp, rk, nullptr).status, CWallet::CommitStatus::OK);

        feebumper::BumpFeeOptions opts;
        opts.feeRate = CFeeRate(30000);
        std::vector<std::string> errors;
        CAmount oldFee = 0, newFee = 0;
        CMutableTransaction mtxOut;
        BOOST_CHECK(feebumper::CreateRateBumpTransaction(wallet, wtxSp.GetHash(), opts, errors, oldFee, newFee, mtxOut) ==
                    feebumper::Result::INVALID_REQUEST);
        mempool.clear();
    }

    // 2. Descriptor wallet fee bump without existing change allocates change from internal descriptor
    std::string err, warn;
    int rpcErr = 0;
    std::shared_ptr<CWallet> pw = g_wallet_manager.CreateWallet(
        wName, false, false, SecureString(), false, /*descriptors=*/true, false,
        WalletDBBackend::SQLITE, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pw != nullptr, err);
    {
        LOCK2(cs_main, pw->cs_wallet);
        CTxDestination d1, d2, dOut;
        std::string dErr;
        BOOST_REQUIRE_MESSAGE(pw->GetNewDescriptorDestination("bech32", false, d1, dErr), dErr);
        BOOST_REQUIRE_MESSAGE(pw->GetNewDescriptorDestination("bech32", false, d2, dErr), dErr);
        BOOST_REQUIRE_MESSAGE(pw->GetNewDescriptorDestination("bech32", false, dOut, dErr), dErr);

        CWalletTx& f1 = ReceiveBalanceWith({CTxOut(10 * COIN, GetScriptForDestination(d1))}, *pw);
        SimpleFakeMine(f1, chainActive.Tip());
        CWalletTx& f2 = ReceiveBalanceWith({CTxOut(10 * COIN, GetScriptForDestination(d2))}, *pw);
        SimpleFakeMine(f2, chainActive.Tip());

        // Send nearly full coin f1 (minus 2500 sat) so sub-dust remainder goes to fee and origTx has 1 output
        CCoinControl cc;
        cc.Select(COutPoint(f1.GetHash(), 0));
        CWalletTx wtxOrig(pw.get());
        CReserveKey rk(pw.get());
        CAmount origFee = 0;
        int changePos = -1;
        std::string fail;
        std::vector<CRecipient> vecSend = {{GetScriptForDestination(dOut), 10 * COIN - 2500, false}};
        BOOST_REQUIRE_MESSAGE(pw->CreateTransaction(vecSend, wtxOrig, rk, origFee, changePos, fail, &cc), fail);
        BOOST_REQUIRE_EQUAL(wtxOrig.vout.size(), 1U);
        BOOST_REQUIRE_EQUAL(pw->CommitTransaction(wtxOrig, rk, nullptr).status, CWallet::CommitStatus::OK);

        feebumper::BumpFeeOptions opts;
        opts.feeRate = CFeeRate(60000);
        opts.replaceable = true;
        std::vector<std::string> errors;
        CAmount repOldFee = 0, newFee = 0;
        CMutableTransaction mtxBumped;
        feebumper::Result res = feebumper::CreateRateBumpTransaction(*pw, wtxOrig.GetHash(), opts, errors, repOldFee, newFee, mtxBumped);
        BOOST_REQUIRE_MESSAGE(res == feebumper::Result::OK, (errors.empty() ? std::string("bump failed") : errors.front()));
        BOOST_REQUIRE_EQUAL(mtxBumped.vout.size(), 2U);

        const CScript& changeSpk = mtxBumped.vout[1].scriptPubKey;
        BOOST_CHECK_EQUAL(IsMine(*pw, changeSpk), ISMINE_SPENDABLE);
        std::string foundDesc, foundFp;
        BOOST_CHECK(pw->FindDescriptorForScript(changeSpk, foundDesc, foundFp));
    }

    mempool.clear();
    pw.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / wName, ecClean);
}

BOOST_AUTO_TEST_CASE(external_signer_walletprocesspsbt_isolation_and_guards)
{
    SignerArgResetGuard argGuard;
    boost::system::error_code ecClean;
    const std::string extName = "ext_psbt_iso_unit";
    const std::string extUri = "/wallet/" + extName;
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / extName, ecClean);

    const fs::path tmpDir = GetDataDir() / ("ext_psbt_iso_" + GetRandHash().ToString().substr(0, 8));
    fs::create_directories(tmpDir);
    struct DirCleanup {
        fs::path p;
        ~DirCleanup() {
            boost::system::error_code ec;
            fs::remove_all(p, ec);
        }
    } dirCleanup{tmpDir};

    std::vector<unsigned char> seed(32, 0x6B);
    CExtKey master;
    master.SetSeed(seed.data(), seed.size());
    const CKeyID rootId = master.Neuter().pubkey.GetID();
    const std::string fp = HexStr(rootId.begin(), rootId.begin() + 4);

    CExtKey acct84, acct86;
    BOOST_REQUIRE(master.Derive(acct84, 84 | 0x80000000U));
    BOOST_REQUIRE(master.Derive(acct86, 86 | 0x80000000U));
    const std::string xpub84 = KeyIO::EncodeExtPubKey(acct84.Neuter());
    const std::string xpub86 = KeyIO::EncodeExtPubKey(acct86.Neuter());

    const fs::path scriptPath = tmpDir / "mock_hwi.py";
    const fs::path cfgPath = tmpDir / "mock_cfg.json";
    {
        std::ofstream py(scriptPath.string());
        py << "#!/usr/bin/env python3\n"
           << "import json, sys\n"
           << "with open(" << UniValue(cfgPath.string()).write() << ", 'r') as f:\n"
           << "    cfg = json.load(f)\n"
           << "args = sys.argv[1:]\n"
           << "cmd = next((a for a in args if a in ('enumerate','getdescriptors','signtx')), None)\n"
           << "if cmd == 'enumerate':\n"
           << "    print(json.dumps([{'fingerprint': cfg['fp'], 'type': 'trezor', 'model': 't', 'label': 'Mock'}]))\n"
           << "elif cmd == 'getdescriptors':\n"
           << "    print(json.dumps({'receive': cfg['receive'], 'internal': cfg['internal']}))\n"
           << "elif cmd == 'signtx':\n"
           << "    assert '--stdin' in args, 'missing --stdin'\n"
           << "    assert not any(a.startswith('cHNid') for a in args), 'psbt passed in argv'\n"
           << "    psbt_in = sys.stdin.read().strip()\n"
           << "    assert psbt_in.startswith('cHNid'), 'missing psbt on stdin'\n"
           << "    print(json.dumps({'psbt': cfg['signed_psbt']}))\n"
           << "else:\n"
           << "    sys.exit(2)\n";
    }
#ifndef WIN32
    BOOST_REQUIRE_EQUAL(::chmod(scriptPath.string().c_str(), 0755), 0);
#endif
    auto writeCfg = [&](const UniValue& c) {
        std::ofstream out(cfgPath.string());
        out << c.write(2);
    };

    UniValue cfg(UniValue::VOBJ);
    cfg.pushKV("fp", fp);
    UniValue recArr(UniValue::VARR), intArr(UniValue::VARR);
    recArr.push_back(AddDescriptorChecksum("wpkh([" + fp + "/84h]" + xpub84 + "/0/*)"));
    recArr.push_back(AddDescriptorChecksum("tr([" + fp + "/86h]" + xpub86 + "/0/*)"));
    intArr.push_back(AddDescriptorChecksum("wpkh([" + fp + "/84h]" + xpub84 + "/1/*)"));
    intArr.push_back(AddDescriptorChecksum("tr([" + fp + "/86h]" + xpub86 + "/1/*)"));
    cfg.pushKV("receive", recArr);
    cfg.pushKV("internal", intArr);
    cfg.pushKV("signed_psbt", "");
    writeCfg(cfg);

    mapArgs["-signer"] = scriptPath.string();
    UniValue cwParams(UniValue::VARR);
    cwParams.push_back(extName);
    cwParams.push_back(true);         // disable_private_keys
    cwParams.push_back(false);        // blank
    cwParams.push_back(NullUniValue); // passphrase
    cwParams.push_back(false);        // avoid_reuse
    cwParams.push_back(true);         // descriptors
    cwParams.push_back(true);         // external_signer
    CallWalletTestRPC("createwallet", cwParams);

    std::shared_ptr<CWallet> pExt = g_wallet_manager.GetWallet(extName);
    BOOST_REQUIRE(pExt != nullptr);

    UniValue gaTr(UniValue::VARR);
    gaTr.push_back("");
    gaTr.push_back("bech32m");
    const std::string trAddr = CallWalletTestRPC("getnewaddress", gaTr, extUri).get_str();
    const CScript trSpk = GetScriptForDestination(DecodeDestination(trAddr));

    UniValue gaWp(UniValue::VARR);
    gaWp.push_back("");
    gaWp.push_back("bech32");
    const std::string wpAddr = CallWalletTestRPC("getnewaddress", gaWp, extUri).get_str();
    const CScript wpSpk = GetScriptForDestination(DecodeDestination(wpAddr));

    CExtKey chain0, child0;
    BOOST_REQUIRE(acct86.Derive(chain0, 0));
    BOOST_REQUIRE(chain0.Derive(child0, 0));
    CBasicKeyStore hwStore;
    BOOST_REQUIRE(hwStore.AddKey(child0.key));

    // Build 2-input Taproot PSBT
    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
    mtx.vin.emplace_back(COutPoint(GetRandHash(), 1));
    mtx.vout.emplace_back(18 * COIN, trSpk);
    PartiallySignedTransaction basePsbt(mtx);
    basePsbt.inputs[0].witness_utxo = CTxOut(10 * COIN, trSpk);
    basePsbt.inputs[1].witness_utxo = CTxOut(10 * COIN, trSpk);

    {
        UniValue ppMeta(UniValue::VARR);
        ppMeta.push_back(EncodeBase64PSBT(basePsbt));
        ppMeta.push_back(false);
        std::string err;
        BOOST_REQUIRE(DecodeBase64PSBT(basePsbt, find_value(CallWalletTestRPC("walletprocesspsbt", ppMeta, extUri), "psbt").get_str(), err));
    }

    // 1. Rogue signer signing unselected input 1 must be rejected
    PartiallySignedTransaction bothSigned = basePsbt;
    BOOST_REQUIRE(SignPSBTInput(hwStore, bothSigned, 0));
    BOOST_REQUIRE(SignPSBTInput(hwStore, bothSigned, 1));
    cfg.pushKV("signed_psbt", EncodeBase64PSBT(bothSigned));
    writeCfg(cfg);

    UniValue signOnly0(UniValue::VARR);
    signOnly0.push_back(EncodeBase64PSBT(basePsbt));
    signOnly0.push_back(true);
    signOnly0.push_back("ALL");
    signOnly0.push_back(true);
    UniValue only0Arr(UniValue::VARR);
    only0Arr.push_back(0);
    signOnly0.push_back(only0Arr);
    BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletprocesspsbt", signOnly0, extUri), UniValue);

    // 2. Clean signer signing only input 0 finalizes input 0 and leaves input 1 unfinalized (complete=false)
    PartiallySignedTransaction only0Signed = basePsbt;
    BOOST_REQUIRE(SignPSBTInput(hwStore, only0Signed, 0));
    cfg.pushKV("signed_psbt", EncodeBase64PSBT(only0Signed));
    writeCfg(cfg);

    const UniValue res0 = CallWalletTestRPC("walletprocesspsbt", signOnly0, extUri);
    BOOST_CHECK_EQUAL(find_value(res0, "complete").get_bool(), false);
    PartiallySignedTransaction decodedRes0;
    std::string decErr;
    BOOST_REQUIRE(DecodeBase64PSBT(decodedRes0, find_value(res0, "psbt").get_str(), decErr));
    BOOST_CHECK(!decodedRes0.inputs[0].final_script_witness.IsNull());
    BOOST_CHECK(decodedRes0.inputs[1].final_script_witness.IsNull());

    // 3. Locked UTXO in sign_inputs must fail
    {
        LOCK(pExt->cs_wallet);
        pExt->LockCoin(mtx.vin[0].prevout);
    }
    BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletprocesspsbt", signOnly0, extUri), UniValue);
    {
        LOCK(pExt->cs_wallet);
        pExt->UnlockCoin(mtx.vin[0].prevout);
    }

    // 4. Conflicting sighash_type on input must fail
    PartiallySignedTransaction conflictPsbt = basePsbt;
    conflictPsbt.inputs[0].sighash_type = SIGHASH_ALL;
    conflictPsbt.inputs[0].has_sighash_type = true;
    UniValue ppConflict(UniValue::VARR);
    ppConflict.push_back(EncodeBase64PSBT(conflictPsbt));
    ppConflict.push_back(true);
    ppConflict.push_back("SINGLE");
    ppConflict.push_back(true);
    ppConflict.push_back(only0Arr);
    BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletprocesspsbt", ppConflict, extUri), UniValue);

    // 5. SegWit v0 input missing non_witness_utxo must be rejected for external signing
    CMutableTransaction mtxWp;
    mtxWp.nVersion = 2;
    mtxWp.vin.emplace_back(COutPoint(GetRandHash(), 0));
    mtxWp.vout.emplace_back(9 * COIN, wpSpk);
    PartiallySignedTransaction wpPsbt(mtxWp);
    wpPsbt.inputs[0].witness_utxo = CTxOut(10 * COIN, wpSpk);
    UniValue ppWp(UniValue::VARR);
    ppWp.push_back(EncodeBase64PSBT(wpPsbt));
    ppWp.push_back(true);
    BOOST_CHECK_THROW(CallWalletTestRPCRaw("walletprocesspsbt", ppWp, extUri), UniValue);

    pExt.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / extName, ecClean);
}

BOOST_AUTO_TEST_CASE(migratewallet_preserves_locked_state_on_failure)
{
    boost::system::error_code ecClean;
    const std::string wName = "mig_lock_guard_unit";
    const fs::path wPath = WalletManager::GetWalletDir() / "wallets" / wName / "wallet.dat";
    fs::remove_all(wPath.parent_path(), ecClean);

    std::string err, warn;
    int rpcErr = 0;
    const SecureString pass("MigGuard#2026!");
    std::shared_ptr<CWallet> pEnc = g_wallet_manager.CreateWallet(
        wName, false, false, SecureString(), false, false, false,
        WalletDBBackend::BDB, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pEnc != nullptr, err);
    BOOST_REQUIRE(pEnc->EncryptWallet(pass));
    BOOST_REQUIRE(pEnc->IsCrypted() && pEnc->IsLocked());

    // Trigger mid-flight failure after Step 2 unlocks pEnc (e.g. unwritable wallet dir blocking Step 4 backup creation),
    // and verify RelockGuard re-locks before MigratingGuard releases migration lock.
    bitdb.Flush(false);
    {
        struct ChmodRestoreGuard {
            fs::path dir;
            bool active{false};
            ~ChmodRestoreGuard() {
#ifndef WIN32
                if (active) ::chmod(dir.string().c_str(), 0700);
#endif
            }
        } chmodGuard{wPath.parent_path(), false};
        struct BusyDbGuard {
            std::string dbKey;
            bool active{false};
            ~BusyDbGuard() {
                if (active) {
                    LOCK(bitdb.cs_db);
                    auto it = bitdb.mapFileUseCount.find(dbKey);
                    if (it != bitdb.mapFileUseCount.end() && it->second > 0) --it->second;
                }
            }
        } busyDbGuard{pEnc->strWalletFile, false};

#ifndef WIN32
        if (::geteuid() != 0) {
            BOOST_REQUIRE_EQUAL(::chmod(wPath.parent_path().string().c_str(), 0500), 0);
            chmodGuard.active = true;
        } else
#endif
        {
            LOCK(bitdb.cs_db);
            bitdb.mapFileUseCount[pEnc->strWalletFile]++;
            busyDbGuard.active = true;
        }

        UniValue res;
        BOOST_CHECK(!g_wallet_manager.MigrateWallet(wName, pass, res, err, rpcErr));
        BOOST_CHECK(pEnc->IsLocked());
        BOOST_CHECK(!g_wallet_manager.IsWalletMigrating(pEnc->strWalletFile));
        BOOST_CHECK(g_wallet_manager.GetWallet(wName) != nullptr);
    }

    pEnc.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(wPath.parent_path(), ecClean);
}

BOOST_AUTO_TEST_CASE(encrypted_bls_and_descriptor_tamper_and_legacy_upgrade)
{
    boost::system::error_code ecClean;
    const std::string wName = "auth_bls_desc_tamper_unit";
    const fs::path wPath = WalletManager::GetWalletDir() / "wallets" / wName / "wallet.dat";
    fs::remove_all(wPath.parent_path(), ecClean);

    std::string err, warn;
    int rpcErr = 0;
    const SecureString pass("AuthWalletPass#2026!");
    std::shared_ptr<CWallet> pWallet = g_wallet_manager.CreateWallet(
        wName, false, false, SecureString(), false, false, false,
        WalletDBBackend::BDB, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(pWallet != nullptr, err);

    CKey ecKey1;
    ecKey1.MakeNewKey(true);
    const CKeyID id1 = ecKey1.GetPubKey().GetID();
    CBLSSecretKey blsSk1;
    blsSk1.MakeNewKey();
    BOOST_REQUIRE(blsSk1.IsValid());

    std::vector<unsigned char> descSeed1(32, 0x3A);
    CExtKey masterExt1;
    masterExt1.SetSeed(descSeed1.data(), descSeed1.size());
    const std::string desc1 = AddDescriptorChecksum("wpkh(" + KeyIO::EncodeExtKey(masterExt1) + "/0/*)");

    CExtKey wrongMasterExt;
    std::vector<unsigned char> wrongSeed(32, 0x9F);
    wrongMasterExt.SetSeed(wrongSeed.data(), wrongSeed.size());

    uint256 descId1;
    {
        LOCK(pWallet->cs_wallet);
        BOOST_REQUIRE(pWallet->AddKeyPubKey(ecKey1, ecKey1.GetPubKey()));
        BOOST_REQUIRE(pWallet->AddBLSKey(id1, blsSk1));
        std::vector<std::string> warningsOut;
        std::string impErr;
        BOOST_REQUIRE_MESSAGE(
            pWallet->ImportDescriptorRecord(desc1, true, 0, 5, 0, 1, false, "", warningsOut, impErr),
            impErr);
        BOOST_REQUIRE_EQUAL(pWallet->mapDescriptors.size(), 1U);
        descId1 = pWallet->mapDescriptors.begin()->first;
        BOOST_REQUIRE(pWallet->EncryptWallet(pass));
    }

    // 1. Freshly encrypted cblskey and cdesckey must use authenticated "KTA1" format
    BOOST_REQUIRE_EQUAL(pWallet->mapCryptedBLSKeys.count(id1), 1U);
    BOOST_REQUIRE_EQUAL(pWallet->mapCryptedDescriptorExtKeys.count(descId1), 1U);
    const auto encBls1 = pWallet->mapCryptedBLSKeys.at(id1);
    const auto encDesc1 = pWallet->mapCryptedDescriptorExtKeys.at(descId1);
    BOOST_REQUIRE_GE(encBls1.size(), size_t(4 + AES_BLOCKSIZE + 32));
    BOOST_CHECK_EQUAL(encBls1.size() % AES_BLOCKSIZE, 4U);
    BOOST_CHECK(std::memcmp(encBls1.data(), "KTA1", 4) == 0);
    BOOST_REQUIRE_GE(encDesc1.size(), size_t(4 + AES_BLOCKSIZE + 32));
    BOOST_CHECK_EQUAL(encDesc1.size() % AES_BLOCKSIZE, 4U);
    BOOST_CHECK(std::memcmp(encDesc1.data(), "KTA1", 4) == 0);

    // Derive vMasterKey via public CCrypter to seed legacy raw-CBC test records later
    CKeyingMaterial recoveredMasterKey;
    {
        LOCK(pWallet->cs_wallet);
        BOOST_REQUIRE(!pWallet->mapMasterKeys.empty());
        const CMasterKey& mk = pWallet->mapMasterKeys.begin()->second;
        CCrypter crypter;
        BOOST_REQUIRE(crypter.SetKeyFromPassphrase(pass, mk.vchSalt, mk.nDeriveIterations, mk.nDerivationMethod));
        BOOST_REQUIRE(crypter.Decrypt(mk.vchCryptedKey, recoveredMasterKey));
    }

    // Sanity check unlocked read before tampering
    BOOST_REQUIRE(pWallet->Unlock(pass));
    {
        LOCK(pWallet->cs_wallet);
        CBLSSecretKey okBls;
        BOOST_CHECK(pWallet->GetBLSKey(id1, okBls));
        BOOST_CHECK_EQUAL(std::memcmp(okBls.begin(), blsSk1.begin(), 32), 0);
        std::vector<CExtKey> okExt;
        BOOST_CHECK(pWallet->GetDescriptorExtKeys(descId1, okExt));
        BOOST_REQUIRE_EQUAL(okExt.size(), 1U);
        BOOST_CHECK(okExt[0] == masterExt1);
    }
    BOOST_REQUIRE(pWallet->Lock());

    // 2. Tamper block 0 of cblskey and cdesckey on disk -> MAC fails; GetBLSKey/GetDescriptorExtKeys refuse
    {
        std::vector<unsigned char> tamperedBls = encBls1;
        tamperedBls[4] ^= 0x01;
        std::vector<unsigned char> tamperedDesc = encDesc1;
        tamperedDesc[4] ^= 0x01;
        CWalletDB db(pWallet->strWalletFile);
        BOOST_REQUIRE(db.WriteCryptedBLSKey(id1, tamperedBls));
        BOOST_REQUIRE(db.WriteCryptedDescExtKey(descId1, tamperedDesc));
    }

    {
        CWallet reloadedTamper(pWallet->strWalletFile);
        LOCK(reloadedTamper.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedTamper.strWalletFile).LoadWallet(&reloadedTamper), DB_LOAD_OK);
        BOOST_REQUIRE(reloadedTamper.Unlock(pass));

        BOOST_CHECK(reloadedTamper.HaveKey(id1));
        BOOST_CHECK_EQUAL(reloadedTamper.mapBLSKeys.count(id1), 0U);
        BOOST_CHECK_EQUAL(reloadedTamper.mapDescriptorExtKeys.count(descId1), 0U);

        CBLSSecretKey rejectedBls;
        BOOST_CHECK(!reloadedTamper.GetBLSKey(id1, rejectedBls));
        // Must NOT overwrite or fallback-derive when cblskey is present but tampered
        BOOST_CHECK_EQUAL(reloadedTamper.mapCryptedBLSKeys.at(id1).at(4), encBls1.at(4) ^ 0x01);

        std::vector<CExtKey> rejectedExt;
        BOOST_CHECK(!reloadedTamper.GetDescriptorExtKeys(descId1, rejectedExt));
    }

    // 3. Legacy raw-CBC cdesckey whose decrypted xprv does not match rec.descriptor -> rejected cleanly
    const uint256 descIV1 = (CHashWriter(SER_GETHASH, 0) << std::string("desckey") << descId1).GetHash();
    const uint256 blsIV1 = (CHashWriter(SER_GETHASH, 0) << std::string("blskey") << id1).GetHash();
    {
        std::vector<unsigned char> rawWrong(BIP32_EXTKEY_SIZE);
        wrongMasterExt.Encode(rawWrong.data());
        CKeyingMaterial wrongPlain(rawWrong.begin(), rawWrong.end());
        std::vector<unsigned char> wrongLegacyDesc;
        BOOST_REQUIRE(EncryptSecret(recoveredMasterKey, wrongPlain, descIV1, wrongLegacyDesc));
        CWalletDB db(pWallet->strWalletFile);
        BOOST_REQUIRE(db.WriteCryptedDescExtKey(descId1, wrongLegacyDesc));
    }
    {
        CWallet reloadedMismatch(pWallet->strWalletFile);
        LOCK(reloadedMismatch.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedMismatch.strWalletFile).LoadWallet(&reloadedMismatch), DB_LOAD_OK);
        BOOST_REQUIRE(reloadedMismatch.Unlock(pass));
        std::vector<CExtKey> mismatchedExt;
        BOOST_CHECK(!reloadedMismatch.GetDescriptorExtKeys(descId1, mismatchedExt));
    }

    // 4. Valid legacy raw-CBC cblskey & cdesckey decrypt cleanly AND auto-upgrade on disk to KTA1
    {
        CKeyingMaterial plainBls(blsSk1.begin(), blsSk1.begin() + 32);
        std::vector<unsigned char> legacyBls;
        BOOST_REQUIRE(EncryptSecret(recoveredMasterKey, plainBls, blsIV1, legacyBls));
        BOOST_CHECK_EQUAL(legacyBls.size() % AES_BLOCKSIZE, 0U);

        std::vector<unsigned char> rawExt1(BIP32_EXTKEY_SIZE);
        masterExt1.Encode(rawExt1.data());
        CKeyingMaterial plainDesc(rawExt1.begin(), rawExt1.end());
        std::vector<unsigned char> legacyDesc;
        BOOST_REQUIRE(EncryptSecret(recoveredMasterKey, plainDesc, descIV1, legacyDesc));
        BOOST_CHECK_EQUAL(legacyDesc.size() % AES_BLOCKSIZE, 0U);

        CWalletDB db(pWallet->strWalletFile);
        BOOST_REQUIRE(db.WriteCryptedBLSKey(id1, legacyBls));
        BOOST_REQUIRE(db.WriteCryptedDescExtKey(descId1, legacyDesc));
    }
    {
        CWallet reloadedUpgrade(pWallet->strWalletFile);
        LOCK(reloadedUpgrade.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedUpgrade.strWalletFile).LoadWallet(&reloadedUpgrade), DB_LOAD_OK);
        BOOST_REQUIRE(reloadedUpgrade.Unlock(pass));

        CBLSSecretKey upgradedBls;
        BOOST_CHECK(reloadedUpgrade.GetBLSKey(id1, upgradedBls));
        BOOST_CHECK_EQUAL(std::memcmp(upgradedBls.begin(), blsSk1.begin(), 32), 0);
        std::vector<CExtKey> upgradedExt;
        BOOST_CHECK(reloadedUpgrade.GetDescriptorExtKeys(descId1, upgradedExt));
        BOOST_REQUIRE_EQUAL(upgradedExt.size(), 1U);
        BOOST_CHECK(upgradedExt[0] == masterExt1);

        const auto& newEncBls = reloadedUpgrade.mapCryptedBLSKeys.at(id1);
        const auto& newEncDesc = reloadedUpgrade.mapCryptedDescriptorExtKeys.at(descId1);
        BOOST_CHECK(newEncBls.size() >= 4 + AES_BLOCKSIZE + 32 && std::memcmp(newEncBls.data(), "KTA1", 4) == 0);
        BOOST_CHECK(newEncDesc.size() >= 4 + AES_BLOCKSIZE + 32 && std::memcmp(newEncDesc.data(), "KTA1", 4) == 0);
    }
    {
        // Confirm upgraded KTA1 records were persisted to disk and survive a cold reload
        CWallet reloadedCold(pWallet->strWalletFile);
        LOCK(reloadedCold.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedCold.strWalletFile).LoadWallet(&reloadedCold), DB_LOAD_OK);
        const auto& diskBls = reloadedCold.mapCryptedBLSKeys.at(id1);
        const auto& diskDesc = reloadedCold.mapCryptedDescriptorExtKeys.at(descId1);
        BOOST_CHECK(diskBls.size() >= 4 + AES_BLOCKSIZE + 32 && std::memcmp(diskBls.data(), "KTA1", 4) == 0);
        BOOST_CHECK(diskDesc.size() >= 4 + AES_BLOCKSIZE + 32 && std::memcmp(diskDesc.data(), "KTA1", 4) == 0);
        BOOST_REQUIRE(reloadedCold.Unlock(pass));
        CBLSSecretKey diskFetchedBls;
        BOOST_CHECK(reloadedCold.GetBLSKey(id1, diskFetchedBls));
        BOOST_CHECK_EQUAL(std::memcmp(diskFetchedBls.begin(), blsSk1.begin(), 32), 0);
    }

    pWallet.reset();
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(wPath.parent_path(), ecClean);
}

BOOST_AUTO_TEST_CASE(wave3b_wallet_security_regressions)
{
    const fs::path tmpDir = GetDataDir() / ("wave3b_wallet_reg_" + GetRandHash().GetHex().substr(0, 12));
    fs::create_directories(tmpDir);
    boost::system::error_code ecClean;

#ifndef WIN32
    // 1. HasSymlinkInSubpath must detect dangling symlinks pointing to nonexistent targets
    {
        const fs::path missingTarget = tmpDir / "nonexistent_target.dat";
        const fs::path danglingLink = tmpDir / "dangling_wallet.dat";
        fs::create_symlink(missingTarget, danglingLink);
        std::string symErr;
        BOOST_CHECK(WalletManager::HasSymlinkInSubpath(danglingLink, tmpDir, symErr));
        BOOST_CHECK(symErr.find("symlink") != std::string::npos);

        const std::string linkWalletName = "dangling_reg_" + GetRandHash().GetHex().substr(0, 8);
        const fs::path linkInData = GetDataDir() / linkWalletName;
        fs::create_symlink(missingTarget, linkInData);
        std::string loadWarn, loadErr;
        int rpcErr = 0;
        BOOST_CHECK(g_wallet_manager.LoadWallet(linkWalletName, loadWarn, loadErr, rpcErr) == nullptr);
        fs::remove(linkInData, ecClean);
    }
#endif

    // 2. SQLiteDatabase::TxnCommit / TxnAbort syncs InTxn() with sqlite3_get_autocommit on failure
    {
        const fs::path dbPath = tmpDir / "sqlite_txn_state.dat";
        SQLiteDatabase db;
        std::string dbErr;
        BOOST_REQUIRE_MESSAGE(db.Open(dbPath.string(), /*fCreate=*/true, /*fReadOnly=*/false, /*fMock=*/false, dbErr), dbErr);
        BOOST_CHECK(!db.InTxn());
        BOOST_CHECK_NE(sqlite3_get_autocommit(db.RawHandle()), 0);

        BOOST_REQUIRE(db.TxnBegin());
        BOOST_CHECK(db.InTxn());
        BOOST_CHECK_EQUAL(sqlite3_get_autocommit(db.RawHandle()), 0);
        BOOST_REQUIRE(db.TxnAbort());
        BOOST_CHECK(!db.InTxn());
        BOOST_CHECK_NE(sqlite3_get_autocommit(db.RawHandle()), 0);

        // Trigger a COMMIT-time SQLITE_CONSTRAINT failure using deferred foreign keys
        char* sqlErr = nullptr;
        BOOST_REQUIRE_EQUAL(sqlite3_exec(db.RawHandle(),
            "PRAGMA foreign_keys = ON;"
            "CREATE TABLE fk_parent(id INTEGER PRIMARY KEY);"
            "CREATE TABLE fk_child(pid INTEGER REFERENCES fk_parent(id) DEFERRABLE INITIALLY DEFERRED);",
            nullptr, nullptr, &sqlErr), SQLITE_OK);
        if (sqlErr) sqlite3_free(sqlErr);

        BOOST_REQUIRE(db.TxnBegin());
        BOOST_CHECK(db.InTxn());
        BOOST_REQUIRE_EQUAL(sqlite3_exec(db.RawHandle(), "INSERT INTO fk_child VALUES(42);", nullptr, nullptr, &sqlErr), SQLITE_OK);
        if (sqlErr) sqlite3_free(sqlErr);

        BOOST_CHECK(!db.TxnCommit());
        BOOST_CHECK(!db.InTxn());
        BOOST_CHECK_NE(sqlite3_get_autocommit(db.RawHandle()), 0);
        db.Close();
    }

    // 3. WalletManager::LoadWallet honors -mnconflock via LockMasternodeCollaterals
    {
        const std::string mnWalletName = "mnconflock_w3b_" + GetRandHash().GetHex().substr(0, 8);
        std::string err, warn;
        int rpcErr = 0;
        std::shared_ptr<CWallet> pW = g_wallet_manager.CreateWallet(
            mnWalletName, false, false, SecureString(), false, false, false,
            WalletDBBackend::SQLITE, warn, err, rpcErr);
        BOOST_REQUIRE_MESSAGE(pW != nullptr, err);

        const COutPoint colOut(GetRandHash(), 1);
        CMasternodeWalletRecord mnRec;
        mnRec.collateralOutpoint = colOut;
        mnRec.strAlias = "mn-w3b";
        mnRec.nCreateTime = GetTime();
        {
            LOCK(pW->cs_wallet);
            BOOST_REQUIRE(pW->AddOrUpdateMasternodeMeta(mnRec));
            pW->UnlockCoin(colOut);
            BOOST_CHECK(!pW->IsLockedCoin(colOut.hash, colOut.n));
        }

        const fs::path wFilePath = GetDataDir() / mnWalletName;
        pW.reset();
        BOOST_REQUIRE_MESSAGE(g_wallet_manager.UnloadWallet(mnWalletName, warn, err, rpcErr), err);

        std::shared_ptr<CWallet> pReloaded = g_wallet_manager.LoadWallet(mnWalletName, warn, err, rpcErr);
        BOOST_REQUIRE_MESSAGE(pReloaded != nullptr, err);
        {
            LOCK(pReloaded->cs_wallet);
            BOOST_CHECK(pReloaded->IsLockedCoin(colOut.hash, colOut.n));
        }

        pReloaded.reset();
        g_wallet_manager.UnloadWallet(mnWalletName, warn, err, rpcErr);
        bitdb.Flush(true);
        bitdb.Reset();
        g_sqlitedb.Flush(true);
        g_sqlitedb.Reset();
        fs::remove_all(wFilePath, ecClean);
    }

    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    fs::remove_all(tmpDir, ecClean);
}

static CScript MakeCoinLockScript(const CPubKey& pubKey, int64_t lockHeight)
{
    return CScript() << std::vector<unsigned char>(pubKey.begin(), pubKey.end())
                     << OP_DROP
                     << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                     << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
}

BOOST_AUTO_TEST_CASE(listtransactions_self_send_fee_and_abandoned)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    // Internal key NOT added to mapAddressBook so IsChange(txout) evaluates to true
    CKey kInternal;
    kInternal.MakeNewKey(true);
    const CPubKey pkInternal = kInternal.GetPubKey();
    BOOST_REQUIRE(wallet.AddKeyPubKey(kInternal, pkInternal));
    const CScript p2pkhInternal = GetScriptForDestination(pkInternal.GetID());
    BOOST_CHECK(wallet.IsChange(CTxOut(1 * COIN, p2pkhInternal)));

    // Fund two separate 300 KRISTA outputs
    CWalletTx& wtxFund = ReceiveBalanceWith({CTxOut(300 * COIN, p2pkhInternal), CTxOut(300 * COIN, p2pkhInternal)}, wallet);
    SimpleFakeMine(wtxFund, chainActive.Tip());

    // 1. Unconfirmed pure self-send Coin-Lock + change with 1 KRISTA fee (listSent.empty())
    const CScript coinLockScript = MakeCoinLockScript(pkInternal, 5000);
    CWalletTx& wtxSelf = BuildAndLoadTxToWallet(
        {CTxIn(COutPoint(wtxFund.GetHash(), 0))},
        {CTxOut(250 * COIN, coinLockScript), CTxOut(49 * COIN, p2pkhInternal)},
        wallet);

    UniValue ret(UniValue::VARR);
    ListTransactions(&wallet, wtxSelf, "*", 0, true, ret, ISMINE_SPENDABLE);
    BOOST_REQUIRE_EQUAL(ret.size(), 1U);
    BOOST_CHECK_EQUAL(ret[0]["category"].get_str(), "send");
    BOOST_CHECK_EQUAL(ret[0]["amount"].get_real(), 0.0);
    BOOST_CHECK_EQUAL(ret[0]["fee"].get_real(), -1.0);
    BOOST_CHECK_EQUAL(ret[0]["fee"].getValStr(), "-1.00000000");
    BOOST_REQUIRE(ret[0].exists("abandoned"));
    BOOST_CHECK_EQUAL(ret[0]["abandoned"].get_bool(), false);

    // Abandoning the tx must expose abandoned=true on ListTransactions
    BOOST_REQUIRE(wallet.AbandonTransaction(wtxSelf.GetHash()));
    ret = UniValue(UniValue::VARR);
    ListTransactions(&wallet, wtxSelf, "*", 0, true, ret, ISMINE_SPENDABLE);
    BOOST_REQUIRE_EQUAL(ret.size(), 1U);
    BOOST_REQUIRE(ret[0].exists("abandoned"));
    BOOST_CHECK_EQUAL(ret[0]["abandoned"].get_bool(), true);

    // 2. Zero-fee pure self-send emits no entry when listSent.empty() && nFee == 0
    CWalletTx& wtxZeroFee = BuildAndLoadTxToWallet(
        {CTxIn(COutPoint(wtxFund.GetHash(), 1))},
        {CTxOut(250 * COIN, coinLockScript), CTxOut(50 * COIN, p2pkhInternal)},
        wallet);

    ret = UniValue(UniValue::VARR);
    ListTransactions(&wallet, wtxZeroFee, "*", 0, true, ret, ISMINE_SPENDABLE);
    BOOST_CHECK_EQUAL(ret.size(), 0U);
}

BOOST_AUTO_TEST_CASE(sweep_expired_coinlock_registrations)
{
    CWallet& wallet = *pwalletMain;
    LOCK2(cs_main, wallet.cs_wallet);
    wallet.SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    wallet.SetupSPKM(false);

    CKey kMine, kExternal;
    kMine.MakeNewKey(true);
    kExternal.MakeNewKey(true);
    const CPubKey pkMine = kMine.GetPubKey();
    BOOST_REQUIRE(wallet.AddKeyPubKey(kMine, pkMine));
    const CScript scriptMine = GetScriptForDestination(pkMine.GetID());
    const CScript scriptExternal = GetScriptForDestination(kExternal.GetPubKey().GetID());

    // Fund three independent confirmed UTXOs (distinct vouts on one confirmed tx)
    CWalletTx& wtxFund = ReceiveBalanceWith({
        CTxOut(300 * COIN, scriptMine),
        CTxOut(300 * COIN, scriptMine),
        CTxOut(300 * COIN, scriptMine),
    }, wallet);
    SimpleFakeMine(wtxFund, chainActive.Tip());

    const int nNextHeight = 5000;
    const int nCoinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET ||
                                  Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                 IsModelDActive(nNextHeight))
                                    ? 100
                                    : 2880;
    const int64_t expectedMinLock = static_cast<int64_t>(nNextHeight) + nCoinLockPeriod;

    // a. Expired self-send Coin-Lock (not in mempool, all outputs mine) -> must be auto-abandoned
    CWalletTx& wtxExpiredSelf = BuildAndLoadTxToWallet(
        {CTxIn(COutPoint(wtxFund.GetHash(), 0))},
        {CTxOut(250 * COIN, MakeCoinLockScript(pkMine, expectedMinLock - 1)), CTxOut(49 * COIN, scriptMine)},
        wallet);
    BOOST_CHECK(wallet.IsSpent(wtxFund.GetHash(), 0));

    // b. Valid future self-send Coin-Lock -> must NOT be abandoned
    CWalletTx& wtxValidSelf = BuildAndLoadTxToWallet(
        {CTxIn(COutPoint(wtxFund.GetHash(), 1))},
        {CTxOut(250 * COIN, MakeCoinLockScript(pkMine, expectedMinLock + 10)), CTxOut(49 * COIN, scriptMine)},
        wallet);

    // c. Expired Coin-Lock with an external output -> must NOT be abandoned
    CWalletTx& wtxExpiredExternal = BuildAndLoadTxToWallet(
        {CTxIn(COutPoint(wtxFund.GetHash(), 2))},
        {CTxOut(250 * COIN, MakeCoinLockScript(pkMine, expectedMinLock - 1)), CTxOut(49 * COIN, scriptExternal)},
        wallet);

    const int swept = wallet.SweepExpiredCoinLockRegistrations(nNextHeight);
    BOOST_CHECK_EQUAL(swept, 1);

    BOOST_CHECK(wtxExpiredSelf.isAbandoned());
    BOOST_CHECK(!wallet.IsSpent(wtxFund.GetHash(), 0));

    BOOST_CHECK(!wtxValidSelf.isAbandoned());
    BOOST_CHECK(wallet.IsSpent(wtxFund.GetHash(), 1));

    BOOST_CHECK(!wtxExpiredExternal.isAbandoned());
    BOOST_CHECK(wallet.IsSpent(wtxFund.GetHash(), 2));
}

BOOST_AUTO_TEST_SUITE_END()
