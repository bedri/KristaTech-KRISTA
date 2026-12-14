// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "uritests.h"

#include "bitcoinaddressvalidator.h"
#include "bitcoinunits.h"
#include "chainparams.h"
#include "coincontrol.h"
#include "guiutil.h"
#include "key.h"
#include "key_io.h"
#include "main.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "adam.h"
#include "consensus/merkle.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "netbase.h"
#include "pubkey.h"
#include "random.h"
#include "transactionrecord.h"
#include "transactiontablemodel.h"
#include "wallet/wallet.h"
#include "walletmodel.h"
#include "psbt.h"
#include "script/mescal.h"
#include "guiinterface.h"
#include "utilitydialog.h"
#include "qt/kristatech/defaultdialog.h"
#include "qt/kristatech/dashboardwidget.h"
#include "qt/kristatech/kristatechgui.h"
#include "qt/kristatech/masternodeswidget.h"
#include "qt/kristatech/masternodewizarddialog.h"
#include "qt/kristatech/minerhubwidget.h"
#include "qt/kristatech/mnrow.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/receivewidget.h"
#include "qt/kristatech/send.h"
#include "qt/kristatech/sendconfirmdialog.h"
#include "qt/kristatech/sendmultirow.h"
#include "qt/kristatech/settings/settingsaboutwidget.h"
#include "qt/kristatech/settings/settingsconsolewidget.h"
#include "qt/kristatech/settings/settingsdisplayoptionswidget.h"
#include "qt/kristatech/settings/settingsfaqwidget.h"
#include "qt/kristatech/settings/settingsinformationwidget.h"
#include "qt/kristatech/settings/settingsmainoptionswidget.h"
#include "qt/kristatech/settings/settingswalletoptionswidget.h"
#include "qt/kristatech/settings/settingswalletrepairwidget.h"
#include "qt/kristatech/smartcontractwidget.h"
#include "qt/kristatech/snackbar.h"
#include "qt/kristatech/topbar.h"
#include "qt/kristatech/txrow.h"
#include "qt/kristatech/visualdesignerdialog.h"
#include "optionsmodel.h"
#include "paymentserver.h"
#include "script/descriptor.h"
#include "util.h"
#include "utilstrencodings.h"
#include <univalue.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFontDatabase>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTest>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <functional>

void URITests::uriTests()
{
    SendCoinsRecipient rv;
    QUrl uri;
    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?req-dontexist="));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?dontexist="));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?label=Some Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString("Some Example Address"));
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?amount=0.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100000);

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?amount=1.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100100000);

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?amount=100&label=Some Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("Some Example"));

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?message=Some Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString());

    QVERIFY(GUIUtil::parseBitcoinURI("kristatech://D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?message=Some Example Address", &rv));
    QVERIFY(rv.address == QString("D72dLgywmL73JyTwQBfuU29CADz9yCJ99v"));
    QVERIFY(rv.label == QString());

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?req-message=Some Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?amount=1,000&label=Some Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("kristatech:D72dLgywmL73JyTwQBfuU29CADz9yCJ99v?amount=1,000.0&label=Some Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // BIP70 ?r= URI must be rejected cleanly with a warning, while valid BIP21 URI is emitted
    SelectParams(CBaseChainParams::MAIN);
    PaymentServer server(nullptr, false);
    server.uiReady();
    int msgCount = 0;
    QString lastMsg;
    int reqCount = 0;
    SendCoinsRecipient receivedRcp;
    QObject::connect(&server, &PaymentServer::message, [&](const QString&, const QString& msg, unsigned int) {
        ++msgCount;
        lastMsg = msg;
    });
    QObject::connect(&server, &PaymentServer::receivedPaymentRequest, [&](SendCoinsRecipient rcp) {
        ++reqCount;
        receivedRcp = rcp;
    });
    server.handleURIOrFile(QStringLiteral("kristatech:?r=https://merchant.example/pay"));
    QCOMPARE(msgCount, 1);
    QCOMPARE(reqCount, 0);
    QVERIFY(lastMsg.contains(QStringLiteral("BIP70")));

    const QString mainAddr = QString::fromStdString(EncodeDestination(CKeyID(uint160S("0101010101010101010101010101010101010101"))));
    server.handleURIOrFile(QString("kristatech:%1?amount=1.5&label=BIP21Test").arg(mainAddr));
    QCOMPARE(reqCount, 1);
    QCOMPARE(msgCount, 1);
    QCOMPARE(receivedRcp.address, mainAddr);
    QCOMPARE(receivedRcp.amount, CAmount(150000000));
    QCOMPARE(receivedRcp.label, QStringLiteral("BIP21Test"));

    // L-10: Strict URI and BitcoinUnits::parse bounds (reject comma, negative, '+', bare '.', and > nMaxMoneyOut)
    for (const char* badAmt : {"1,000", "-1", "+1", ".", "210000001"}) {
        QVERIFY(!GUIUtil::parseBitcoinURI(
            QString("kristatech:%1?amount=%2").arg(mainAddr, QLatin1String(badAmt)), &rv));
        CAmount badParsed = -1;
        QVERIFY(!BitcoinUnits::parse(BitcoinUnits::PIV, QLatin1String(badAmt), &badParsed));
    }
    CAmount okParsed = -1;
    QVERIFY(BitcoinUnits::parse(BitcoinUnits::PIV, QStringLiteral("0"), &okParsed));
    QCOMPARE(okParsed, CAmount(0));
    QVERIFY(BitcoinUnits::parse(BitcoinUnits::PIV, QStringLiteral("1.5"), &okParsed));
    QCOMPARE(okParsed, CAmount(150000000));
    QVERIFY(BitcoinUnits::parse(BitcoinUnits::PIV, QStringLiteral("210000000"), &okParsed));
    QCOMPARE(okParsed, CAmount(210000000LL * COIN));
}

void URITests::transactionRecordTests()
{
    RandomInit();
    ECC_Start();
    ECCVerifyHandle verifyHandle;
    SelectParams(CBaseChainParams::MAIN);

    CWallet wallet;
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.AddKeyPubKey(key, pubkey));
    }

    // 1. Test MinerRegistration decomposition (Coin-Lock registration output)
    CScript coinLockScript = CScript() << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                       << OP_DROP
                                       << CScriptNum(5000) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                       << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.AddWatchOnly(coinLockScript));
    }

    CMutableTransaction mtxReg;
    mtxReg.vin.push_back(CTxIn(COutPoint(uint256S("1111"), 0)));
    mtxReg.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, coinLockScript));
    CWalletTx wtxReg(&wallet, CTransaction(mtxReg));

    QList<TransactionRecord> regRecords = TransactionRecord::decomposeTransaction(&wallet, wtxReg);
    QCOMPARE(regRecords.size(), 1);
    QCOMPARE((int)regRecords[0].type, (int)TransactionRecord::MinerRegistration);
    QCOMPARE(regRecords[0].credit, MINER_REGISTRATION_LOCK_AMOUNT);
    QCOMPARE(QString::fromStdString(regRecords[0].address), QString::fromStdString(EncodeDestination(pubkey.GetID())));

    // 2. Test KTIP-0016 Model D reward classification (AdamReward 3.5%+, MNReward 10%, LlmqReward 35%/N, StakeMint 17%/20%) in CoinStake
    const int nTestHeight = 50000;
    CAmount nBlockValActual = CMasternode::GetBlockValue(nTestHeight);
    CAmount nTreasurySplit = nBlockValActual * 7 / 100;
    CAmount nBlockVal = nBlockValActual - nTreasurySplit;
    CAmount nMNSplit = 0;
    CAmount nLLMQSplitTotal = 0;
    CAmount nParticipantSplit = 0;
    ComputeModelDNetSplits(nBlockVal, MODEL_D_LLMQ_RAMP_MNS, nMNSplit, nLLMQSplitTotal, nParticipantSplit);
    CAmount llmqBase = nLLMQSplitTotal / 5;
    CAmount adamSeatShare = nParticipantSplit / 10; // 3.50% equal share across 10 seats

    CScript p2pkhScript = GetScriptForDestination(pubkey.GetID());
    CMutableTransaction mtxStake;
    mtxStake.vin.push_back(CTxIn(COutPoint(uint256S("2222"), 0)));
    mtxStake.vout.push_back(CTxOut(0, CScript())); // Empty vout[0] marks coinstake
    mtxStake.vout.push_back(CTxOut(adamSeatShare, p2pkhScript));
    mtxStake.vout.push_back(CTxOut(adamSeatShare, p2pkhScript));
    mtxStake.vout.push_back(CTxOut(adamSeatShare, p2pkhScript));
    mtxStake.vout.push_back(CTxOut(nMNSplit, p2pkhScript));
    mtxStake.vout.push_back(CTxOut(llmqBase, p2pkhScript));

    CWalletTx wtxStake(&wallet, CTransaction(mtxStake));
    uint256 fakeBlockHash = uint256S("3333333333333333333333333333333333333333333333333333333333333333");
    wtxStake.hashBlock = fakeBlockHash;

    // 2a. Simulate -resync startup where mapBlockIndex does not yet contain fakeBlockHash
    QList<TransactionRecord> resyncRecords = TransactionRecord::decomposeTransaction(&wallet, wtxStake);
    QCOMPARE(resyncRecords.size(), 5);
    QCOMPARE((int)resyncRecords[0].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)resyncRecords[1].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)resyncRecords[2].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)resyncRecords[3].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)resyncRecords[4].type, (int)TransactionRecord::MNReward);

    CBlockIndex fakeBlockIndex;
    fakeBlockIndex.nHeight = nTestHeight;
    {
        LOCK(cs_main);
        mapBlockIndex[fakeBlockHash] = &fakeBlockIndex;
        for (TransactionRecord& rec : resyncRecords) {
            rec.updateStatus(wtxStake);
        }
    }
    QCOMPARE((int)resyncRecords[0].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)resyncRecords[1].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)resyncRecords[2].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)resyncRecords[3].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)resyncRecords[4].type, (int)TransactionRecord::LlmqReward);

    QList<TransactionRecord> stakeRecords = TransactionRecord::decomposeTransaction(&wallet, wtxStake);
    QCOMPARE(stakeRecords.size(), 5);
    QCOMPARE((int)stakeRecords[0].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)stakeRecords[1].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)stakeRecords[2].type, (int)TransactionRecord::AdamReward);
    QCOMPARE((int)stakeRecords[3].type, (int)TransactionRecord::MNReward);
    QCOMPARE((int)stakeRecords[4].type, (int)TransactionRecord::LlmqReward);

    // 4a. Staker CoinStake with co-owned MN + LLMQ + ADAM payouts must NOT double-count into StakeMint
    CAmount producerShare = nBlockVal * 17 / 100; // 17% PoS Staker share under KTIP-0016 Model D
    CMutableTransaction mtxFund;
    mtxFund.vin.push_back(CTxIn(COutPoint(uint256S("aaaa"), 0)));
    mtxFund.vout.push_back(CTxOut(100 * COIN, p2pkhScript));
    CWalletTx wtxFund(&wallet, CTransaction(mtxFund));
    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.LoadToWallet(wtxFund));
    }

    CMutableTransaction mtxStaker;
    mtxStaker.vin.push_back(CTxIn(COutPoint(wtxFund.GetHash(), 0)));
    mtxStaker.vout.push_back(CTxOut(0, CScript()));
    mtxStaker.vout.push_back(CTxOut(100 * COIN + producerShare, p2pkhScript));
    mtxStaker.vout.push_back(CTxOut(nMNSplit, p2pkhScript));
    mtxStaker.vout.push_back(CTxOut(llmqBase, p2pkhScript));
    mtxStaker.vout.push_back(CTxOut(adamSeatShare, p2pkhScript));
    CWalletTx wtxStaker(&wallet, CTransaction(mtxStaker));
    wtxStaker.hashBlock = fakeBlockHash;

    // 4b. Split-output Staker CoinStake must merge split stake outputs for StakeMint and still separate MNReward
    CMutableTransaction mtxFundSplit;
    mtxFundSplit.vin.push_back(CTxIn(COutPoint(uint256S("bbbb"), 0)));
    mtxFundSplit.vout.push_back(CTxOut(2000 * COIN, p2pkhScript));
    CWalletTx wtxFundSplit(&wallet, CTransaction(mtxFundSplit));
    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.LoadToWallet(wtxFundSplit));
    }

    CAmount totalSplitReturn = 2000 * COIN + producerShare;
    CAmount halfSplit = totalSplitReturn / 2;
    CMutableTransaction mtxSplit;
    mtxSplit.vin.push_back(CTxIn(COutPoint(wtxFundSplit.GetHash(), 0)));
    mtxSplit.vout.push_back(CTxOut(0, CScript()));
    mtxSplit.vout.push_back(CTxOut(halfSplit, p2pkhScript));
    mtxSplit.vout.push_back(CTxOut(totalSplitReturn - halfSplit, p2pkhScript));
    mtxSplit.vout.push_back(CTxOut(nMNSplit, p2pkhScript));
    CWalletTx wtxSplit(&wallet, CTransaction(mtxSplit));
    wtxSplit.hashBlock = fakeBlockHash;

    {
        LOCK(cs_main);
        mapBlockIndex[fakeBlockHash] = &fakeBlockIndex;
        QList<TransactionRecord> stakerRecords = TransactionRecord::decomposeTransaction(&wallet, wtxStaker);
        QCOMPARE(stakerRecords.size(), 4);
        QCOMPARE((int)stakerRecords[0].type, (int)TransactionRecord::StakeMint);
        QCOMPARE(stakerRecords[0].credit, producerShare);
        QCOMPARE((int)stakerRecords[1].type, (int)TransactionRecord::MNReward);
        QCOMPARE(stakerRecords[1].credit, nMNSplit);
        QCOMPARE((int)stakerRecords[2].type, (int)TransactionRecord::LlmqReward);
        QCOMPARE(stakerRecords[2].credit, llmqBase);
        QCOMPARE((int)stakerRecords[3].type, (int)TransactionRecord::AdamReward);
        QCOMPARE(stakerRecords[3].credit, adamSeatShare);

        QList<TransactionRecord> splitRecords = TransactionRecord::decomposeTransaction(&wallet, wtxSplit);
        QCOMPARE(splitRecords.size(), 2);
        QCOMPARE((int)splitRecords[0].type, (int)TransactionRecord::StakeMint);
        QCOMPARE(splitRecords[0].credit, producerShare);
        QCOMPARE((int)splitRecords[1].type, (int)TransactionRecord::MNReward);
        QCOMPARE(splitRecords[1].credit, nMNSplit);

        mapBlockIndex.erase(fakeBlockHash);
    }

    // 2b. Shared MN v3 multi-payee reward flush must be tagged MNReward for every non-primary co-owner
    {
        CKey k0, k1, k2;
        k0.MakeNewKey(true);
        k1.MakeNewKey(true);
        k2.MakeNewKey(true);
        {
            LOCK(wallet.cs_wallet);
            QVERIFY(wallet.AddKeyPubKey(k1, k1.GetPubKey()));
        }

        const CScript spk0 = GetScriptForDestination(k0.GetPubKey().GetID());
        const CScript spk1 = GetScriptForDestination(k1.GetPubKey().GetID());
        const CScript spk2 = GetScriptForDestination(k2.GetPubKey().GetID());

        const uint256 sharedBlkHash = uint256S("5555555555555555555555555555555555555555555555555555555555555555");
        CBlockIndex sharedIdx;
        sharedIdx.nHeight = nTestHeight;
        sharedIdx.phashBlock = &sharedBlkHash;

        CBlockIndex* pPrevTip = nullptr;
        std::unique_ptr<dip3::CDeterministicMNManager> origDetMgr;
        {
            LOCK(cs_main);
            pPrevTip = chainActive.Tip();
            origDetMgr = std::move(deterministicMNManager);
        }
        struct SharedMnQtCleanup {
            CBlockIndex* prevTip;
            uint256 blkHash;
            std::unique_ptr<dip3::CDeterministicMNManager> savedMgr;
            ~SharedMnQtCleanup()
            {
                LOCK(cs_main);
                mapBlockIndex.erase(blkHash);
                chainActive.SetTip(prevTip);
                deterministicMNManager = std::move(savedMgr);
            }
        } sharedCleanup{pPrevTip, sharedBlkHash, std::move(origDetMgr)};

        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

        dip3::CDeterministicMN sharedMn;
        sharedMn.proTxHash = uint256S("6666666666666666666666666666666666666666666666666666666666666666");
        sharedMn.internalId = 1;
        sharedMn.collateralOutpoint = COutPoint(uint256S("7777"), 0);
        const CXOnlyPubKey qOwner(k0.GetPubKey());
        std::vector<unsigned char> rawOwner(33);
        rawOwner[0] = 0x02;
        std::memcpy(rawOwner.data() + 1, qOwner.begin(), 32);
        sharedMn.state.pubKeyOwner = CPubKey(rawOwner);
        sharedMn.state.fTaprootCollateral = true;
        sharedMn.state.vPayees = {
            dip3::CMasternodePayeeShare(spk0, 5000),
            dip3::CMasternodePayeeShare(spk1, 3000),
            dip3::CMasternodePayeeShare(spk2, 2000),
        };
        sharedMn.state.scriptPayout = spk0; // Primary script != co-owner spk1

        dip3::CDeterministicMNList mnList;
        mnList.blockHash = sharedBlkHash;
        mnList.nHeight = nTestHeight;
        mnList.AddMN(sharedMn);
        QVERIFY(deterministicMNManager->CommitBlockList(sharedBlkHash, mnList, uint256()));

        CMutableTransaction mtxSharedFlush;
        mtxSharedFlush.vin.push_back(CTxIn(COutPoint()));
        mtxSharedFlush.vout.push_back(CTxOut(producerShare, GetScriptForDestination(k2.GetPubKey().GetID())));
        mtxSharedFlush.vout.push_back(CTxOut(420000000LL, spk1));
        CWalletTx wtxSharedFlush(&wallet, CTransaction(mtxSharedFlush));
        wtxSharedFlush.hashBlock = sharedBlkHash;

        {
            LOCK(cs_main);
            chainActive.SetTip(&sharedIdx);
            mapBlockIndex[sharedBlkHash] = &sharedIdx;
            QList<TransactionRecord> sharedRecs = TransactionRecord::decomposeTransaction(&wallet, wtxSharedFlush);
            QCOMPARE(sharedRecs.size(), 1);
            QCOMPARE((int)sharedRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE(sharedRecs[0].credit, CAmount(420000000LL));
            mapBlockIndex.erase(sharedBlkHash);
        }
    }

    // 3. Test TransactionRecord::statusUpdateNeeded() fast-path for already-Confirmed records
    {
        LOCK(cs_main);
        CBlockIndex idx0, idx10, idx15;
        idx0.nHeight = 0;
        idx10.nHeight = 10;
        idx10.pprev = &idx0;
        idx15.nHeight = 15;
        idx15.pprev = &idx10;

        chainActive.SetTip(&idx10);
        QCOMPARE(chainActive.Height(), 10);

        TransactionRecord confirmedRec(uint256S("4444"), 1700000000, 250);
        confirmedRec.status.status = TransactionStatus::Confirmed;
        confirmedRec.status.cur_num_blocks = 10;
        confirmedRec.status.depth = 20;

        // Same block height -> no update needed
        QVERIFY(!confirmedRec.statusUpdateNeeded());

        // Advance chain to height 15 -> Confirmed record fast-updates depth in O(1) and returns false
        chainActive.SetTip(&idx15);
        QCOMPARE(chainActive.Height(), 15);
        QVERIFY(!confirmedRec.statusUpdateNeeded());
        QCOMPARE(confirmedRec.status.depth, 25);
        QCOMPARE(confirmedRec.status.cur_num_blocks, 15);

        // Unconfirmed record at height 10 must return true when chain advances to 15
        TransactionRecord unconfRec(uint256S("5555"), 1700000000, 250);
        unconfRec.status.status = TransactionStatus::Unconfirmed;
        unconfRec.status.cur_num_blocks = 10;
        unconfRec.status.depth = 0;
        QVERIFY(unconfRec.statusUpdateNeeded());

        // During sync (IsInitialBlockDownload() == true), an un-synced transaction must report Unconfirmed / "Syncing..." instead of Conflicted
        TransactionRecord syncRec(uint256S("6666"), 1700000000, 250, TransactionRecord::MinerRegistration, "", -MINER_REGISTRATION_LOCK_AMOUNT, 0);
        syncRec.updateStatus(wtxReg);
        QCOMPARE((int)syncRec.status.status, (int)TransactionStatus::Unconfirmed);
        QVERIFY(syncRec.status.fSyncing);
        QCOMPARE(QString::fromStdString(syncRec.statusToString()), QString("Syncing..."));

        // Once synced (e.g. recent tip on Regtest where IsInitialBlockDownload() == false), an abandoned tx must report "Abandoned" (not "Syncing...")
        SelectParams(CBaseChainParams::REGTEST);
        idx15.nTime = GetTime();
        idx15.nStatus = BLOCK_VALID_TREE;
        pindexBestHeader = &idx15;
        CWalletTx wtxAbandoned = wtxReg;
        wtxAbandoned.setAbandoned();
        TransactionRecord abandonedRec(uint256S("7777"), 1700000000, 250, TransactionRecord::MinerRegistration, "", 0, 0);
        abandonedRec.updateStatus(wtxAbandoned);
        QVERIFY(!abandonedRec.status.fSyncing);
        QVERIFY(abandonedRec.status.fAbandoned);
        QCOMPARE((int)abandonedRec.status.status, (int)TransactionStatus::Conflicted);
        QCOMPARE(QString::fromStdString(abandonedRec.statusToString()), QString("Abandoned"));
        pindexBestHeader = nullptr;
        SelectParams(CBaseChainParams::MAIN);

        chainActive.SetTip(nullptr);
    }

    // 4. Test KTDIP3 Masternode payout attribution (Pre-Model D, MN Coordinator, Model D qSize=3 LLMQ) & WalletActivitySummary tx/fee accounting
    {
        CWallet mnWallet;
        CKey mnPayoutKey;
        mnPayoutKey.MakeNewKey(true);
        CPubKey mnPayoutPub = mnPayoutKey.GetPubKey();
        CScript mnScript = GetScriptForDestination(mnPayoutPub.GetID());

        CKey regularMinerKey;
        regularMinerKey.MakeNewKey(true);
        CPubKey regularMinerPub = regularMinerKey.GetPubKey();
        CScript minerScript = GetScriptForDestination(regularMinerPub.GetID());

        CMasternodeWalletRecord mnMeta;
        mnMeta.collateralOutpoint = COutPoint(uint256S("8888888888888888888888888888888888888888888888888888888888888888"), 0);
        mnMeta.strAlias = "unit_mn_payout";
        mnMeta.strPayoutAddress = EncodeDestination(mnPayoutPub.GetID());

        std::vector<CBlockIndex> fakeChain(3251);
        uint256 preBlockHash = uint256S("9999999999999999999999999999999999999999999999999999999999993250");
        for (int h = 0; h <= 3250; ++h) {
            fakeChain[h].nHeight = h;
            fakeChain[h].nTime = 1700000000 + h * 30;
            fakeChain[h].pprev = (h > 0) ? &fakeChain[h - 1] : nullptr;
        }
        fakeChain[3250].phashBlock = &preBlockHash;

        CBlockIndex modelDIdx;
        modelDIdx.nHeight = 50000;
        modelDIdx.nTime = 1701500000;
        uint256 modelDHash = uint256S("9999999999999999999999999999999999999999999999999999999999950000");
        modelDIdx.phashBlock = &modelDHash;

        {
            LOCK2(cs_main, mnWallet.cs_wallet);
            QVERIFY(mnWallet.AddKeyPubKey(mnPayoutKey, mnPayoutPub));
            QVERIFY(mnWallet.AddKeyPubKey(regularMinerKey, regularMinerPub));
            QVERIFY(mnWallet.LoadMasternodeMeta(mnMeta.collateralOutpoint, mnMeta));

            chainActive.SetTip(&fakeChain[3250]);
            mapBlockIndex[preBlockHash] = &fakeChain[3250];
            mapBlockIndex[modelDHash] = &modelDIdx;

            // 4a. Pre-Model D (height 3250): CoinBase paying MN Coordinator (vout[0]) & MN validator seat (vout[1]) vs regular miner (vout[2])
            CMutableTransaction mtxPreCb;
            mtxPreCb.vin.push_back(CTxIn(COutPoint(), CScript() << 3250 << OP_0));
            mtxPreCb.vout.push_back(CTxOut(395250000, mnScript));
            mtxPreCb.vout.push_back(CTxOut(107795454, mnScript));
            mtxPreCb.vout.push_back(CTxOut(107795454, minerScript));
            CWalletTx wtxPreCb(&mnWallet, CTransaction(mtxPreCb));
            wtxPreCb.hashBlock = preBlockHash;
            wtxPreCb.nIndex = 0;
            QVERIFY(mnWallet.LoadToWallet(wtxPreCb));

            QList<TransactionRecord> preRecs = TransactionRecord::decomposeTransaction(&mnWallet, wtxPreCb);
            QCOMPARE(preRecs.size(), 3);
            QCOMPARE((int)preRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE((int)preRecs[1].type, (int)TransactionRecord::MNReward);
            QCOMPARE((int)preRecs[2].type, (int)TransactionRecord::AdamReward);

            // 4b. Model D (height 50000): CoinStake verifying MN flush, LLMQ qSize=3, MN 10-signer 3.50% LLMQ, and non-MN 3.50% ADAM seat
            const CAmount llmqBase3 = nLLMQSplitTotal / 3;
            CMutableTransaction mtxModelD;
            mtxModelD.vin.push_back(CTxIn(COutPoint(uint256S("bbbb"), 0)));
            mtxModelD.vout.push_back(CTxOut(0, CScript()));
            mtxModelD.vout.push_back(CTxOut(450 * CENT, mnScript));
            mtxModelD.vout.push_back(CTxOut(llmqBase3, minerScript));
            mtxModelD.vout.push_back(CTxOut(adamSeatShare, mnScript));
            mtxModelD.vout.push_back(CTxOut(adamSeatShare, minerScript));
            CWalletTx wtxModelD(&mnWallet, CTransaction(mtxModelD));
            wtxModelD.hashBlock = modelDHash;
            QList<TransactionRecord> modelDRecs = TransactionRecord::decomposeTransaction(&mnWallet, wtxModelD);
            QCOMPARE(modelDRecs.size(), 4);
            QCOMPARE((int)modelDRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE((int)modelDRecs[1].type, (int)TransactionRecord::LlmqReward);
            QCOMPARE((int)modelDRecs[2].type, (int)TransactionRecord::LlmqReward);
            QCOMPARE((int)modelDRecs[3].type, (int)TransactionRecord::AdamReward);

            // 4c. WalletActivitySummary counts unique wallet txs (not outputs) and captures SendToSelf fee without inflating sent
            CMutableTransaction mtxFundSelf;
            mtxFundSelf.vin.push_back(CTxIn(COutPoint(uint256S("7777"), 0)));
            mtxFundSelf.vout.push_back(CTxOut(10 * COIN, minerScript));
            CWalletTx wtxFundSelf(&mnWallet, CTransaction(mtxFundSelf));
            wtxFundSelf.hashBlock = preBlockHash;
            wtxFundSelf.nIndex = 1;
            QVERIFY(mnWallet.LoadToWallet(wtxFundSelf));

            CMutableTransaction mtxSendSelf;
            mtxSendSelf.vin.push_back(CTxIn(COutPoint(wtxFundSelf.GetHash(), 0)));
            mtxSendSelf.vout.push_back(CTxOut(999 * CENT, mnScript)); // 0.01 KRISTA fee
            CWalletTx wtxSendSelf(&mnWallet, CTransaction(mtxSendSelf));
            wtxSendSelf.hashBlock = preBlockHash;
            wtxSendSelf.nIndex = 2;
            QVERIFY(mnWallet.LoadToWallet(wtxSendSelf));

            OptionsModel opts;
            WalletModel wmodel(&mnWallet, &opts);
            WalletModel::WalletActivitySummary act;
            QVERIFY(wmodel.getWalletActivitySummary(act, false));
            QCOMPARE(act.countTotalTx, 3);
            QCOMPARE(static_cast<int>(act.rewards.size()), 3);
            QCOMPARE(act.totalFees, static_cast<CAmount>(1000000));
            QCOMPARE(act.totalSent, static_cast<CAmount>(0));
            QCOMPARE(act.totalReceived, 10 * COIN);

            mapBlockIndex.erase(preBlockHash);
            mapBlockIndex.erase(modelDHash);
            chainActive.SetTip(nullptr);
        }

        // 5. KTIP-0015 rewarddb flush breakdown decomposition (PoS flush & folded PoW vout[0] flush)
        {
            LOCK(cs_main);
            std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
            struct RewardMgrRestore {
                std::unique_ptr<rewardledger::CRewardLedgerManager>& cur;
                std::unique_ptr<rewardledger::CRewardLedgerManager> saved;
                ~RewardMgrRestore() {
                    cur = std::move(saved);
                    chainActive.SetTip(nullptr);
                }
            } rewardRestore{rewardLedgerManager, std::move(origReward)};

            rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));

            CKey ledgerMnKey;
            ledgerMnKey.MakeNewKey(true);
            const CPubKey ledgerMnPub = ledgerMnKey.GetPubKey();
            const CScript ledgerMnScript = GetScriptForDestination(ledgerMnPub.GetID());

            CWallet ledgerWallet;
            LOCK(ledgerWallet.cs_wallet);
            QVERIFY(ledgerWallet.AddKeyPubKey(ledgerMnKey, ledgerMnPub));
            CMasternodeWalletRecord ledgerMeta;
            ledgerMeta.collateralOutpoint = COutPoint(uint256S("d1d2d3d4"), 0);
            ledgerMeta.strAlias = "ledger_test_mn";
            ledgerMeta.strPayoutAddress = EncodeDestination(ledgerMnPub.GetID());
            QVERIFY(ledgerWallet.LoadMasternodeMeta(ledgerMeta.collateralOutpoint, ledgerMeta));

            CBlockIndex idxAccrue, idxPosFlush, idxPowFlush;
            const uint256 hashH1 = uint256S("1111111111111111111111111111111111111111111111111111111111110001");
            const uint256 hashH2 = uint256S("1111111111111111111111111111111111111111111111111111111111110002");
            const uint256 hashPosFlush = uint256S("1111111111111111111111111111111111111111111111111111111111110003");
            const uint256 hashPowFlush = uint256S("1111111111111111111111111111111111111111111111111111111111110004");

            idxAccrue.nHeight = 2;
            idxAccrue.nTime = 1796000060;
            idxPosFlush.nHeight = 3100;
            idxPosFlush.nTime = 1796093000;
            idxPosFlush.pprev = &idxAccrue;
            idxPowFlush.nHeight = 3101;
            idxPowFlush.nTime = 1796093030;
            idxPowFlush.pprev = &idxPosFlush;

            auto insPos = mapBlockIndex.insert(std::make_pair(hashPosFlush, &idxPosFlush));
            idxPosFlush.phashBlock = &(insPos.first->first);
            auto insPow = mapBlockIndex.insert(std::make_pair(hashPowFlush, &idxPowFlush));
            idxPowFlush.phashBlock = &(insPow.first->first);
            chainActive.SetTip(&idxPowFlush);

            const CAmount passivePart = 158100000LL; // 1.5810 KRISTA
            const CAmount llmqPart = 268770000LL;    // 2.6877 KRISTA
            const CAmount flushTotal = passivePart + llmqPart; // 4.2687 KRISTA (>= 4.20 threshold)
            const CAmount powCoordShare = 316200000LL; // 3.1620 KRISTA

            auto stepLedger = [&](const uint256& bh, const uint256& prevH, int h,
                                  const std::vector<std::pair<CScript, CAmount>>& credits,
                                  const rewardledger::CRewardFlushSelection& flushes,
                                  const std::map<CScript, rewardledger::CRewardBreakdown>* pBd) {
                rewardledger::CRewardLedgerDiff diff;
                std::string strErr;
                QVERIFY2(rewardLedgerManager->PrepareBlock(bh, prevH, h, credits, flushes, diff, &strErr, pBd),
                         strErr.c_str());
                QVERIFY(rewardLedgerManager->CommitBlock(diff, false, false));
            };

            stepLedger(hashH1, uint256(), 1, {}, rewardledger::CRewardFlushSelection(), nullptr);

            std::map<CScript, rewardledger::CRewardBreakdown> bdStep2;
            bdStep2[ledgerMnScript].nPassiveMn = passivePart;
            bdStep2[ledgerMnScript].nLlmq = llmqPart;
            stepLedger(hashH2, hashH1, 2, {{ledgerMnScript, flushTotal}}, rewardledger::CRewardFlushSelection(), &bdStep2);

            // Commit PoS flush at height 3 AND re-credit flushTotal for subsequent PoW flush test
            rewardledger::CRewardFlushSelection selPos;
            rewardLedgerManager->SelectFlushesForHeight(3, selPos);
            QCOMPARE(selPos.vFlushes.size(), static_cast<size_t>(1));
            stepLedger(hashPosFlush, hashH2, 3, {{ledgerMnScript, flushTotal}}, selPos, &bdStep2);

            rewardledger::CRewardFlushSelection selPow;
            rewardLedgerManager->SelectFlushesForHeight(4, selPow);
            QCOMPARE(selPow.vFlushes.size(), static_cast<size_t>(1));
            stepLedger(hashPowFlush, hashPosFlush, 4, {}, selPow, nullptr);

            // 5a. PoS CoinStake flush UTXO (4.2687 KRISTA) splits into MNReward + LlmqReward and survives updateStatus
            CMutableTransaction mtxPosFlush;
            mtxPosFlush.vin.push_back(CTxIn(COutPoint(uint256S("eeee"), 0)));
            mtxPosFlush.vout.push_back(CTxOut(0, CScript()));
            mtxPosFlush.vout.push_back(CTxOut(flushTotal, ledgerMnScript));
            CWalletTx wtxPosFlush(&ledgerWallet, CTransaction(mtxPosFlush));
            wtxPosFlush.hashBlock = hashPosFlush;
            wtxPosFlush.nIndex = 1;
            QVERIFY(ledgerWallet.LoadToWallet(wtxPosFlush));

            QList<TransactionRecord> posRecs = TransactionRecord::decomposeTransaction(&ledgerWallet, wtxPosFlush);
            QCOMPARE(posRecs.size(), 2);
            QCOMPARE((int)posRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE(posRecs[0].credit, passivePart);
            QCOMPARE(posRecs[0].subIdx, 0);
            QVERIFY(posRecs[0].fLedgerAttributed);
            QCOMPARE((int)posRecs[1].type, (int)TransactionRecord::LlmqReward);
            QCOMPARE(posRecs[1].credit, llmqPart);
            QCOMPARE(posRecs[1].subIdx, 1);
            QVERIFY(posRecs[1].fLedgerAttributed);

            posRecs[0].updateStatus(wtxPosFlush);
            posRecs[1].updateStatus(wtxPosFlush);
            QCOMPARE((int)posRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE((int)posRecs[1].type, (int)TransactionRecord::LlmqReward);
            QVERIFY(posRecs[0].status.sortKey != posRecs[1].status.sortKey);

            // 5b. Folded PoW CoinBase vout[0] flush (3.1620 + 4.2687 = 7.4307 KRISTA) splits cleanly without double-counting
            CMutableTransaction mtxPowFold;
            mtxPowFold.vin.push_back(CTxIn(COutPoint(), CScript() << 3101 << OP_0));
            mtxPowFold.vout.push_back(CTxOut(powCoordShare + flushTotal, ledgerMnScript));
            CWalletTx wtxPowFold(&ledgerWallet, CTransaction(mtxPowFold));
            wtxPowFold.hashBlock = hashPowFlush;
            wtxPowFold.nIndex = 0;
            QVERIFY(ledgerWallet.LoadToWallet(wtxPowFold));

            QList<TransactionRecord> powRecs = TransactionRecord::decomposeTransaction(&ledgerWallet, wtxPowFold);
            QCOMPARE(powRecs.size(), 2);
            QCOMPARE((int)powRecs[0].type, (int)TransactionRecord::MNReward);
            QCOMPARE(powRecs[0].credit, powCoordShare + passivePart);
            QVERIFY(powRecs[0].fLedgerAttributed);
            QCOMPARE((int)powRecs[1].type, (int)TransactionRecord::LlmqReward);
            QCOMPARE(powRecs[1].credit, llmqPart);
            QVERIFY(powRecs[1].fLedgerAttributed);
            QCOMPARE(powRecs[0].credit + powRecs[1].credit, powCoordShare + flushTotal);

            // 5c. WalletModel::getWalletActivitySummary aggregates both MNReward and LlmqReward accurately
            OptionsModel ledgerOpts;
            WalletModel ledgerModel(&ledgerWallet, &ledgerOpts);
            WalletModel::WalletActivitySummary ledgerAct;
            QVERIFY(ledgerModel.getWalletActivitySummary(ledgerAct, false));
            CAmount sumMn = 0;
            CAmount sumLlmq = 0;
            for (const auto& entry : ledgerAct.rewards) {
                if (entry.type == TransactionRecord::MNReward) sumMn += entry.amount;
                else if (entry.type == TransactionRecord::LlmqReward) sumLlmq += entry.amount;
            }
            QCOMPARE(sumMn, passivePart + powCoordShare + passivePart);
            QCOMPARE(sumLlmq, llmqPart * 2);

            mapBlockIndex.erase(hashPosFlush);
            mapBlockIndex.erase(hashPowFlush);
        }
    }

    ECC_Stop();
}

void URITests::taprootAndPsbtUiTests()
{
    RandomInit();
    ECC_Start();
    ECCVerifyHandle verifyHandle;
    SelectParams(CBaseChainParams::MAIN);

    // 1. Taproot address generation & IsMine check
    CWallet wallet;
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.AddKeyPubKey(key, pubkey));
        WitnessV1Taproot taprootDest{CXOnlyPubKey(pubkey)};
        std::string taprootAddr = EncodeDestination(taprootDest);
        QVERIFY(taprootAddr.rfind("kt1p", 0) == 0);
        CTxDestination decoded = DecodeDestination(taprootAddr);
        QVERIFY(IsValidDestination(decoded));
        CScript tapScript = GetScriptForDestination(decoded);
        QVERIFY(wallet.IsMine(CTxOut(COIN, tapScript)) == ISMINE_WATCH_ONLY);
    }

    // 1b. Bech32 (kt1q...) & Bech32m (kt1p...) validator acceptance with '0' and 'l' chars + URI parsing
    {
        BitcoinAddressEntryValidator entryVal(nullptr);
        BitcoinAddressCheckValidator checkVal(nullptr);

        QString segwitWith0AndL;
        for (uint32_t i = 0; i < 10000; ++i) {
            std::vector<unsigned char> h(20, 0);
            h[0] = static_cast<unsigned char>(i & 0xff);
            h[1] = static_cast<unsigned char>((i >> 8) & 0xff);
            const std::string candidate = EncodeDestination(WitnessV0KeyHash(uint160(h)));
            if (candidate.find('0') != std::string::npos && candidate.find('l') != std::string::npos) {
                segwitWith0AndL = QString::fromStdString(candidate);
                break;
            }
        }
        QVERIFY(!segwitWith0AndL.isEmpty());
        QVERIFY(segwitWith0AndL.startsWith("kt1q"));

        QString taprootWith0AndL;
        for (uint32_t i = 0; i < 10000; ++i) {
            std::vector<unsigned char> h(32, 0x02);
            h[0] = static_cast<unsigned char>(i & 0xff);
            h[1] = static_cast<unsigned char>((i >> 8) & 0xff);
            const std::string candidate = EncodeDestination(WitnessV1Taproot(CXOnlyPubKey(h.data(), 32)));
            if (candidate.find('0') != std::string::npos && candidate.find('l') != std::string::npos) {
                taprootWith0AndL = QString::fromStdString(candidate);
                break;
            }
        }
        QVERIFY(!taprootWith0AndL.isEmpty());
        QVERIFY(taprootWith0AndL.startsWith("kt1p"));

        int pos = 0;
        QString s1 = segwitWith0AndL;
        QString s2 = taprootWith0AndL;
        QCOMPARE(entryVal.validate(s1, pos), QValidator::Acceptable);
        QCOMPARE(checkVal.validate(s1, pos), QValidator::Acceptable);
        QCOMPARE(entryVal.validate(s2, pos), QValidator::Acceptable);
        QCOMPARE(checkVal.validate(s2, pos), QValidator::Acceptable);

        SendCoinsRecipient rv;
        QUrl segwitUri(QString("kristatech:%1?amount=1.5&label=SegWitTest").arg(segwitWith0AndL));
        QVERIFY(GUIUtil::parseBitcoinURI(segwitUri, &rv));
        QCOMPARE(rv.address, segwitWith0AndL);
        QCOMPARE(rv.amount, static_cast<CAmount>(150000000));
        QCOMPARE(rv.label, QString("SegWitTest"));
    }

    // 2. PSBT Base64 encode/decode roundtrip and malformed input rejection
    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.vin.emplace_back(uint256S("1111111111111111111111111111111111111111111111111111111111111111"), 0);
    mtx.vout.emplace_back(10 * COIN, GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(pubkey))));
    PartiallySignedTransaction psbt(mtx);
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << psbt;
    std::string ssStr = ss.str();
    std::string b64 = EncodeBase64((const unsigned char*)ssStr.data(), ssStr.size());
    PartiallySignedTransaction decodedPsbt;
    std::string err;
    QVERIFY(DecodeBase64PSBT(decodedPsbt, b64, err));
    QCOMPARE((int)decodedPsbt.tx.vin.size(), 1);
    QCOMPARE((int)decodedPsbt.tx.vout.size(), 1);
    QCOMPARE((int)decodedPsbt.inputs.size(), 1);
    QCOMPARE((int)decodedPsbt.outputs.size(), 1);
    QVERIFY(!DecodeBase64PSBT(decodedPsbt, "not_valid_psbt!!", err));

    // 3. Interactive Command-line options dialog smoke test (when QApplication is available)
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        HelpMessageDialog helpDlg(nullptr, false);
        QLineEdit* searchEdit = helpDlg.findChild<QLineEdit*>();
        QComboBox* categoryCombo = helpDlg.findChild<QComboBox*>();
        QTableWidget* optTable = helpDlg.findChild<QTableWidget*>();
        QVERIFY(searchEdit != nullptr);
        QVERIFY(categoryCombo != nullptr);
        QVERIFY(optTable != nullptr);
        int totalRows = optTable->rowCount();
        QVERIFY(totalRows > 10);
        searchEdit->setText("-rpcauth");
        QVERIFY(optTable->rowCount() >= 1);
        QVERIFY(optTable->rowCount() < totalRows);
    }

    ECC_Stop();
}

void URITests::wizardAndConsolidationTests()
{
    RandomInit();
    ECC_Start();
    ECCVerifyHandle verifyHandle;
    SelectParams(CBaseChainParams::MAIN);

    // 1. MasterNodeWizardDialog step flow & validation tests
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        MasterNodeWizardDialog dlg(nullptr, nullptr);
        QStackedWidget* stack = dlg.findChild<QStackedWidget*>(QStringLiteral("stackedWidget"));
        QPushButton* btnNext = dlg.findChild<QPushButton*>(QStringLiteral("btnNext"));
        QPushButton* btnBack = dlg.findChild<QPushButton*>(QStringLiteral("btnBack"));
        QLineEdit* editName = dlg.findChild<QLineEdit*>(QStringLiteral("lineEditName"));
        QLineEdit* editIp = dlg.findChild<QLineEdit*>(QStringLiteral("lineEditIpAddress"));
        QLineEdit* editPort = dlg.findChild<QLineEdit*>(QStringLiteral("lineEditPort"));

        QVERIFY(stack != nullptr);
        QVERIFY(btnNext != nullptr);
        QVERIFY(btnBack != nullptr);
        QVERIFY(editName != nullptr);
        QVERIFY(editIp != nullptr);
        QVERIFY(editPort != nullptr);

        QCOMPARE(stack->currentIndex(), 0);
        QCOMPARE(btnNext->text(), QStringLiteral("NEXT"));
        QCOMPARE(editPort->text(), QString::number(Params().GetDefaultPort()));

        // Step 1 -> Step 2
        btnNext->click();
        QCOMPARE(stack->currentIndex(), 1);
        QCOMPARE(btnNext->text(), QStringLiteral("NEXT"));

        // Reject empty and whitespace aliases
        editName->setText(QStringLiteral(""));
        btnNext->click();
        QCOMPARE(stack->currentIndex(), 1);

        editName->setText(QStringLiteral("mn 01"));
        btnNext->click();
        QCOMPARE(stack->currentIndex(), 1);

        // Valid unique alias advances to Step 3 with CREATE button
        editName->setText(QStringLiteral("unit_test_mn_99"));
        btnNext->click();
        QCOMPARE(stack->currentIndex(), 2);
        QCOMPARE(btnNext->text(), QStringLiteral("CREATE"));

        // Step 3 subtitle must never clip vertically inside stackedWidget
        QLabel* lblAddrSub = dlg.findChild<QLabel*>(QStringLiteral("labelSubtitleAddressIp"));
        QVERIFY(lblAddrSub != nullptr);
        QVERIFY(stack->maximumHeight() >= 440);
        dlg.show();
        dlg.adjustSize();
        if (dlg.layout()) dlg.layout()->activate();
        QCoreApplication::processEvents();
        QVERIFY(lblAddrSub->width() > 200);
        QVERIFY(lblAddrSub->height() >= lblAddrSub->fontMetrics().height());
        if (lblAddrSub->hasHeightForWidth()) {
            QVERIFY(lblAddrSub->height() >= lblAddrSub->heightForWidth(lblAddrSub->width()));
        }
        dlg.hide();

        // Reject invalid IP and stay on Step 3
        editIp->setText(QStringLiteral("not_an_ip"));
        btnNext->click();
        QCOMPARE(stack->currentIndex(), 2);

        // Back button returns to Step 2 and restores NEXT
        btnBack->click();
        QCOMPARE(stack->currentIndex(), 1);
        QCOMPARE(btnNext->text(), QStringLiteral("NEXT"));
    }

    // 2. WalletModel::previewConsolidation batching test
    CWallet wallet;
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    {
        LOCK(wallet.cs_wallet);
        QVERIFY(wallet.AddKeyPubKey(key, pubkey));
        CScript p2pkh = GetScriptForDestination(pubkey.GetID());

        CBlockIndex tipIndex;
        tipIndex.nHeight = 100;
        tipIndex.pprev = nullptr;
        chainActive.SetTip(&tipIndex);

        for (int i = 0; i < 3; ++i) {
            CMutableTransaction mtx;
            mtx.vin.emplace_back(COutPoint(uint256S(strprintf("000000000000000000000000000000000000000000000000000000000000000%d", i + 1)), 0));
            mtx.vout.emplace_back(10 * COIN, p2pkh);
            CWalletTx wtx(&wallet, CTransaction(mtx));
            wtx.hashBlock = uint256S("0000000000000000000000000000000000000000000000000000000000000abc");
            wtx.nIndex = 0;
            tipIndex.phashBlock = &wtx.hashBlock;
            mapBlockIndex[wtx.hashBlock] = &tipIndex;
            wallet.AddToWallet(wtx);
        }

        OptionsModel optionsModel;
        WalletModel walletModel(&wallet, &optionsModel);
        WalletModel::ConsolidationPlan plan;
        QString err;
        QVERIFY2(walletModel.previewConsolidation(25 * COIN, plan, err), err.toUtf8().constData());
        QCOMPARE(plan.batchCount, 1);
        QCOMPARE(plan.inputCount, 3);
        QCOMPARE(plan.totalInputAmount, 30 * COIN);
        QVERIFY(plan.estimatedFee > 0);
        QVERIFY(plan.totalBytes > 0);

        mapBlockIndex.erase(uint256S("0000000000000000000000000000000000000000000000000000000000000abc"));
        chainActive.SetTip(nullptr);
    }

    // 3. Oversized UTXO set returns TransactionTooLarge silently (no blocking popup)
    {
        CWallet bigWallet;
        CKey bigKey;
        bigKey.MakeNewKey(true);
        CPubKey bigPubkey = bigKey.GetPubKey();
        uint256 bigBlockHash = uint256S("0000000000000000000000000000000000000000000000000000000000000def");
        CBlockIndex bigTip;
        bigTip.nHeight = 100;
        bigTip.pprev = nullptr;
        bigTip.phashBlock = &bigBlockHash;

        {
            LOCK(bigWallet.cs_wallet);
            QVERIFY(bigWallet.AddKeyPubKey(bigKey, bigPubkey));
            CScript p2pkh = GetScriptForDestination(bigPubkey.GetID());
            chainActive.SetTip(&bigTip);
            mapBlockIndex[bigBlockHash] = &bigTip;

            for (int i = 0; i < 1050; ++i) {
                CMutableTransaction mtx;
                mtx.vin.emplace_back(COutPoint(uint256S(strprintf("000000000000000000000000000000000000000000000000000000000000%04x", i + 1)), 0));
                mtx.vout.emplace_back(1 * COIN, p2pkh);
                CWalletTx wtx(&bigWallet, CTransaction(mtx));
                wtx.hashBlock = bigBlockHash;
                wtx.nIndex = 0;
                bigWallet.AddToWallet(wtx);
            }

            OptionsModel optionsModel;
            WalletModel bigModel(&bigWallet, &optionsModel);
            QSignalSpy msgSpy(&bigModel, &WalletModel::message);
            SendCoinsRecipient rcp(QString::fromStdString(EncodeDestination(bigPubkey.GetID())), QString(), 1040 * COIN, QString());
            QList<SendCoinsRecipient> rcps;
            rcps.append(rcp);
            WalletModelTransaction tx(rcps);
            WalletModel::SendCoinsReturn prepRes = bigModel.prepareTransaction(tx, nullptr);
            QCOMPARE(prepRes.status, WalletModel::TransactionTooLarge);
            QCOMPARE(msgSpy.count(), 0);

            mapBlockIndex.erase(bigBlockHash);
            chainActive.SetTip(nullptr);
        }
    }

    // 4. MNRow collateral confirmation progress display
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        MNRow row;
        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("MISSING"),
                       false, QStringLiteral("6ebd2a85f97a633d"), true, true, false, 0, 0, -1, 7, 15);
        QLabel* statusLabel = row.findChild<QLabel*>(QStringLiteral("labelDate"));
        QVERIFY(statusLabel != nullptr);
        QCOMPARE(statusLabel->text(), QStringLiteral("Confirming (7/15)"));

        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("MISSING"),
                       false, QStringLiteral("6ebd2a85f97a633d"), true, true, false, 0, 0, -1, -1, 15);
        QCOMPARE(statusLabel->text(), QStringLiteral("Collateral tx not found"));

        QPushButton* startBtn = row.findChild<QPushButton*>(QStringLiteral("pushButtonStart"));
        QLabel* paidPoseLabel = row.findChild<QLabel*>(QStringLiteral("labelPaidPose"));
        QVERIFY(startBtn != nullptr);
        QVERIFY(paidPoseLabel != nullptr);

        // PoSe-banned with cooldown remaining -> Revive button visible + cooldown text
        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("POSE_BAN"),
                       true, QStringLiteral("6ebd2a85f97a633d"), true, false, true, 0, 100, 3827, 15, 15, 42, false);
        QVERIFY(!startBtn->isHidden());
        QCOMPARE(startBtn->text(), QStringLiteral("Revive"));
        QVERIFY(paidPoseLabel->text().contains(QStringLiteral("42 blk")));
        QCOMPARE(statusLabel->text(), QStringLiteral("POSE_BAN"));

        // PoSe-banned with cooldown cleared -> Revive button visible + Ready text
        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("POSE_BAN"),
                       true, QStringLiteral("6ebd2a85f97a633d"), true, true, true, 0, 100, 3827, 15, 15, 0, false);
        QVERIFY(!startBtn->isHidden());
        QCOMPARE(startBtn->text(), QStringLiteral("Revive"));
        QVERIFY(paidPoseLabel->text().contains(QStringLiteral("Ready")));

        // PoSe-banned with pending ProUpServTx in mempool -> REVIVING pill and hidden action button
        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("POSE_BAN"),
                       true, QStringLiteral("6ebd2a85f97a633d"), true, true, true, 0, 100, 3827, 15, 15, 0, true);
        QVERIFY(startBtn->isHidden());
        QCOMPARE(statusLabel->text(), QStringLiteral("REVIVING"));

        // Cached row reuse back to normal Start row must restore "Start" label
        row.updateView(QStringLiteral("157.90.130.224:27999"), QStringLiteral("qt_mn3"), QStringLiteral("MISSING"),
                       true, QStringLiteral("6ebd2a85f97a633d"), true, true, false, 0, 0, -1, 15, 15, 0, false);
        QVERIFY(!startBtn->isHidden());
        QCOMPARE(startBtn->text(), QStringLiteral("Start"));
    }

    // 5. Targeted consolidation skips UTXOs >= target and prioritizes largest sub-target inputs
    {
        CWallet targetedWallet;
        CKey targetedKey;
        targetedKey.MakeNewKey(true);
        CPubKey targetedPubkey = targetedKey.GetPubKey();
        uint256 targetedBlockHash = uint256S("0000000000000000000000000000000000000000000000000000000000000fed");
        CBlockIndex targetedTip;
        targetedTip.nHeight = 100;
        targetedTip.pprev = nullptr;
        targetedTip.phashBlock = &targetedBlockHash;

        {
            LOCK(targetedWallet.cs_wallet);
            QVERIFY(targetedWallet.AddKeyPubKey(targetedKey, targetedPubkey));
            CScript p2pkh = GetScriptForDestination(targetedPubkey.GetID());
            chainActive.SetTip(&targetedTip);
            mapBlockIndex[targetedBlockHash] = &targetedTip;

            int txSeq = 1;
            auto addUtxo = [&](CAmount amt) {
                CMutableTransaction mtx;
                mtx.vin.emplace_back(COutPoint(uint256S(strprintf("000000000000000000000000000000000000000000000000000000000001%04x", txSeq++)), 0));
                mtx.vout.emplace_back(amt, p2pkh);
                CWalletTx wtx(&targetedWallet, CTransaction(mtx));
                wtx.hashBlock = targetedBlockHash;
                wtx.nIndex = 0;
                targetedWallet.AddToWallet(wtx);
            };
            for (int i = 0; i < 50; ++i) addUtxo(1 * COIN);
            for (int i = 0; i < 3; ++i) addUtxo(100 * COIN);
            addUtxo(300 * COIN);

            OptionsModel optionsModel;
            WalletModel targetedModel(&targetedWallet, &optionsModel);
            WalletModel::ConsolidationPlan plan;
            QString err;
            const bool ok = targetedModel.previewConsolidation(250 * COIN, plan, err);
            mapBlockIndex.erase(targetedBlockHash);
            chainActive.SetTip(nullptr);
            QVERIFY2(ok, err.toUtf8().constData());
            QCOMPARE(plan.batchCount, 1);
            QCOMPARE(plan.inputCount, 3);
            QCOMPARE(plan.totalInputAmount, 300 * COIN);
        }
    }

    // 6. Fragmented wallet with enough large UTXOs prepares 4,200 KRISTA via largest-first fallback
    {
        CWallet fragWallet;
        CKey fragKey;
        fragKey.MakeNewKey(true);
        CPubKey fragPubkey = fragKey.GetPubKey();
        uint256 fragBlockHash = uint256S("0000000000000000000000000000000000000000000000000000000000000bad");
        CBlockIndex fragTip;
        fragTip.nHeight = 100;
        fragTip.pprev = nullptr;
        fragTip.phashBlock = &fragBlockHash;

        {
            LOCK(fragWallet.cs_wallet);
            QVERIFY(fragWallet.AddKeyPubKey(fragKey, fragPubkey));
            CScript p2pkh = GetScriptForDestination(fragPubkey.GetID());
            chainActive.SetTip(&fragTip);
            mapBlockIndex[fragBlockHash] = &fragTip;

            int txSeq = 1;
            auto addUtxo = [&](CAmount amt) {
                CMutableTransaction mtx;
                mtx.vin.emplace_back(COutPoint(uint256S(strprintf("000000000000000000000000000000000000000000000000000000000002%04x", txSeq++)), 0));
                mtx.vout.emplace_back(amt, p2pkh);
                CWalletTx wtx(&fragWallet, CTransaction(mtx));
                wtx.hashBlock = fragBlockHash;
                wtx.nIndex = 0;
                fragWallet.AddToWallet(wtx);
            };
            for (int i = 0; i < 50; ++i) addUtxo(100 * COIN);
            for (int i = 0; i < 1200; ++i) addUtxo(1 * COIN);

            OptionsModel optionsModel;
            WalletModel fragModel(&fragWallet, &optionsModel);
            SendCoinsRecipient rcp(QString::fromStdString(EncodeDestination(fragPubkey.GetID())), QString(), 4200 * COIN, QString());
            QList<SendCoinsRecipient> rcps;
            rcps.append(rcp);
            WalletModelTransaction tx(rcps);
            CCoinControl cc;
            cc.destChange = fragPubkey.GetID();
            WalletModel::SendCoinsReturn prepRes = fragModel.prepareTransaction(tx, &cc);
            mapBlockIndex.erase(fragBlockHash);
            chainActive.SetTip(nullptr);
            QCOMPARE(prepRes.status, WalletModel::OK);
            QVERIFY(tx.getTransaction() != nullptr);
            QVERIFY(tx.getTransaction()->vin.size() <= 45);
        }
    }

    // 7. DefaultDialog sets OS window title instead of leaving "Form"
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        DefaultDialog dlg;
        dlg.setText(QStringLiteral("Consolidate Fragmented UTXOs"), QStringLiteral("Test message"));
        QCOMPARE(dlg.windowTitle(), QStringLiteral("Consolidate Fragmented UTXOs"));
    }

    ECC_Stop();
}

void URITests::visualDesignerLifecycleTests()
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return;
    }

    // Build initial 2-block flow matching SmartContractWidget customActions
    UniValue actions(UniValue::VARR);

    UniValue lockNode(UniValue::VOBJ);
    lockNode.pushKV("role", "lock-time");
    UniValue lockInputs(UniValue::VARR);
    UniValue lockInp(UniValue::VOBJ);
    lockInp.pushKV("name", "Lock-Until");
    lockInp.pushKV("type", "timestamp-or-block-height");
    lockInp.pushKV("value", 250000);
    lockInputs.push_back(lockInp);
    lockNode.pushKV("inputs", lockInputs);
    actions.push_back(lockNode);

    UniValue sigNode(UniValue::VOBJ);
    sigNode.pushKV("role", "check-signature-verification");
    UniValue sigInputs(UniValue::VARR);
    UniValue sigInp(UniValue::VOBJ);
    sigInp.pushKV("name", "Pubkey");
    sigInp.pushKV("type", "pubkey");
    sigInp.pushKV("value", "02ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660f");
    sigInputs.push_back(sigInp);
    sigNode.pushKV("inputs", sigInputs);
    actions.push_back(sigNode);

    struct ThemeGuard {
        bool prevLight;
        explicit ThemeGuard(bool prev) : prevLight(prev) {}
        ~ThemeGuard() { setTheme(prevLight); }
    } themeGuard(isLightTheme());

    // 1. Dark theme lifecycle + Block Library card theme integrity
    setTheme(false);
    {
        VisualDesignerDialog dlg(actions, nullptr);
        QCOMPARE((int)dlg.getActions().size(), 2);

        int libCardCount = 0;
        QPushButton* firstLibBtn = nullptr;
        const QList<QPushButton*> buttons = dlg.findChildren<QPushButton*>();
        for (QPushButton* btn : buttons) {
            if (btn->property("vdLibCard").toBool()) {
                ++libCardCount;
                QVERIFY(btn->styleSheet().contains(QStringLiteral("#182238")));
                if (!firstLibBtn) {
                    firstLibBtn = btn;
                }
            }
        }
        QVERIFY(libCardCount >= 9);
        QVERIFY(firstLibBtn != nullptr);
        firstLibBtn->click();
        QCOMPARE((int)dlg.getActions().size(), 3);

        QWidget* vdRoot = dlg.findChild<QWidget*>(QStringLiteral("vdDialogRoot"));
        QVERIFY(vdRoot != nullptr);
        const QString darkCss = vdRoot->styleSheet();
        QVERIFY(darkCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::up-button")));
        QVERIFY(darkCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::down-button")));
        QVERIFY(darkCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::up-arrow")));
        QVERIFY(darkCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::down-arrow")));
        QVERIFY(darkCss.contains(QStringLiteral("://ic-arrow-drop-up-purple")));
        QVERIFY(darkCss.contains(QStringLiteral("://ic-arrow-drop-down-purple")));
    }

    // Verify SVG arrow icon assets render non-transparent pixels for both themes
    for (const char* iconRes : {
             "://ic-arrow-drop-up",
             "://ic-arrow-drop-down",
             "://ic-arrow-drop-up-purple",
             "://ic-arrow-drop-down-purple"}) {
        const QPixmap pm = QIcon(QString::fromLatin1(iconRes)).pixmap(16, 16);
        QVERIFY(!pm.isNull());
        const QImage img = pm.toImage();
        bool hasVisiblePixel = false;
        for (int y = 0; y < img.height() && !hasVisiblePixel; ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (qAlpha(img.pixel(x, y)) > 0) {
                    hasVisiblePixel = true;
                    break;
                }
            }
        }
        QVERIFY2(hasVisiblePixel, iconRes);
    }

    // 2. Light theme + empty dialog lifecycle
    setTheme(true);
    {
        VisualDesignerDialog emptyDlg(UniValue(UniValue::VARR), nullptr);
        QCOMPARE((int)emptyDlg.getActions().size(), 0);
        bool sawLightCard = false;
        const QList<QPushButton*> buttons = emptyDlg.findChildren<QPushButton*>();
        for (QPushButton* btn : buttons) {
            if (btn->property("vdLibCard").toBool()) {
                QVERIFY(btn->styleSheet().contains(QStringLiteral("#F8FAFC")));
                sawLightCard = true;
                break;
            }
        }
        QVERIFY(sawLightCard);

        QWidget* vdRoot = emptyDlg.findChild<QWidget*>(QStringLiteral("vdDialogRoot"));
        QVERIFY(vdRoot != nullptr);
        const QString lightCss = vdRoot->styleSheet();
        QVERIFY(lightCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::up-button")));
        QVERIFY(lightCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::down-button")));
        QVERIFY(lightCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::up-arrow")));
        QVERIFY(lightCss.contains(QStringLiteral("QSpinBox[vdSpin=\"true\"]::down-arrow")));
        QVERIFY(lightCss.contains(QStringLiteral("://ic-arrow-drop-up\"")));
        QVERIFY(lightCss.contains(QStringLiteral("://ic-arrow-drop-down\"")));
    }

    // 3. Locale selector display label helper (CJK fallback when CJK font missing + preserved native Latin/Cyrillic)
    {
        const QString trLabel = formatLocaleDisplayName(QStringLiteral("tr"));
        QVERIFY(trLabel.contains(QStringLiteral("Türkçe")));
        QVERIFY(trLabel.endsWith(QStringLiteral("(tr)")));

        const QString ruLabel = formatLocaleDisplayName(QStringLiteral("ru"));
        QVERIFY(ruLabel.contains(QStringLiteral("русский")));
        QVERIFY(ruLabel.endsWith(QStringLiteral("(ru)")));

        const QString koLabel = formatLocaleDisplayName(QStringLiteral("ko_KR"));
        QVERIFY(koLabel.endsWith(QStringLiteral("(ko_KR)")));
        if (QFontDatabase::families(QFontDatabase::Korean).isEmpty()) {
            QVERIFY(koLabel.contains(QStringLiteral("Korean")));
        }

        const QString zhLabel = formatLocaleDisplayName(QStringLiteral("zh_CN"));
        QVERIFY(zhLabel.endsWith(QStringLiteral("(zh_CN)")));
        if (QFontDatabase::families(QFontDatabase::SimplifiedChinese).isEmpty()) {
            QVERIFY(zhLabel.contains(QStringLiteral("Chinese")));
        }
    }

    // 4. Cached stylesheet consistency across Light and Dark themes
    {
        Q_INIT_RESOURCE(kristatech);
        setTheme(false);
        const QString dark1 = GUIUtil::loadStyleSheet();
        const QString dark2 = GUIUtil::loadStyleSheet();
        QVERIFY(!dark1.isEmpty());
        QCOMPARE(dark1, dark2);

        setTheme(true);
        const QString light1 = GUIUtil::loadStyleSheet();
        const QString light2 = GUIUtil::loadStyleSheet();
        QVERIFY(!light1.isEmpty());
        QCOMPARE(light1, light2);
        QVERIFY(light1 != dark1);
        for (const QString& themed : {dark1, light1}) {
            QVERIFY(themed.contains(QStringLiteral("QFileDialog {")));
            QVERIFY(themed.contains(QStringLiteral("QFileDialog QTreeView")));
            QVERIFY(themed.contains(QStringLiteral("QFileDialog QLineEdit")));
            QVERIFY(themed.contains(QStringLiteral("QFileDialog QHeaderView")));
        }

        const QString sLight1 = buildSettingsPageStyleSheet(true);
        const QString sLight2 = buildSettingsPageStyleSheet(true);
        const QString sDark1  = buildSettingsPageStyleSheet(false);
        const QString sDark2  = buildSettingsPageStyleSheet(false);
        QVERIFY(!sLight1.isEmpty());
        QVERIFY(!sDark1.isEmpty());
        QCOMPARE(sLight1, sLight2);
        QCOMPARE(sDark1, sDark2);
        QVERIFY(sLight1 != sDark1);
    }

    // 5. H-04 VisualDesignerDialog IF-Condition & Valid On-Curve Key Compilation without ECC_Start()
    {
        UniValue ifActions(UniValue::VARR);

        UniValue condNode(UniValue::VOBJ);
        condNode.pushKV("role", "if-condition");
        UniValue expr(UniValue::VOBJ);
        expr.pushKV("role", "check-signature-verification");
        UniValue exprInps(UniValue::VARR);
        UniValue exprInp(UniValue::VOBJ);
        exprInp.pushKV("name", "Pubkey");
        exprInp.pushKV("type", "pubkey");
        exprInp.pushKV("value", "02ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660f");
        exprInps.push_back(exprInp);
        expr.pushKV("inputs", exprInps);
        condNode.pushKV("expression", expr);
        condNode.pushKV("true_action", UniValue(UniValue::VARR)); // Auto-filled with number 1

        UniValue falseAct(UniValue::VOBJ);
        falseAct.pushKV("role", "multi-signature");
        UniValue falseInps(UniValue::VARR);
        UniValue inpM(UniValue::VOBJ); inpM.pushKV("name", "m"); inpM.pushKV("type", "number"); inpM.pushKV("value", 2); falseInps.push_back(inpM);
        UniValue inpN(UniValue::VOBJ); inpN.pushKV("name", "n"); inpN.pushKV("type", "number"); inpN.pushKV("value", 3); falseInps.push_back(inpN);
        UniValue sigArr(UniValue::VARR);
        sigArr.push_back("03de76ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1201");
        sigArr.push_back("02ef54ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1201");
        sigArr.push_back("03fa32ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1200");
        UniValue inpSigs(UniValue::VOBJ); inpSigs.pushKV("name", "Signatures"); inpSigs.pushKV("type", "array"); inpSigs.pushKV("value", sigArr); falseInps.push_back(inpSigs);
        falseAct.pushKV("inputs", falseInps);
        condNode.pushKV("false_action", falseAct);
        ifActions.push_back(condNode);

        VisualDesignerDialog condDlg(ifActions, nullptr);
        bool sawSuccessStatus = false;
        QString statusMsgs;
        const QList<QLabel*> labels = condDlg.findChildren<QLabel*>();
        for (QLabel* lbl : labels) {
            const QString tone = lbl->property("vdStatusTone").toString();
            if (!tone.isEmpty()) {
                statusMsgs += QStringLiteral("[%1] %2 | ").arg(tone, lbl->text());
            }
            if (tone == QStringLiteral("success") &&
                lbl->text().contains(QStringLiteral("Valid MESCAL Contract"))) {
                sawSuccessStatus = true;
                break;
            }
        }
        QVERIFY2(sawSuccessStatus, qPrintable(statusMsgs));

        // Verify expression branch selector excludes non-boolean lock-time role
        bool foundExprCombo = false;
        const QList<QComboBox*> combos = condDlg.findChildren<QComboBox*>();
        for (QComboBox* cb : combos) {
            if (cb->property("vdCombo").toBool() && cb->findData(QStringLiteral("number")) >= 0) {
                QCOMPARE(cb->findData(QStringLiteral("lock-time")), -1);
                foundExprCombo = true;
            }
        }
        QVERIFY(foundExprCombo);

        // Verify lock-time inside IF expression is flagged as error
        UniValue badIfActions(UniValue::VARR);
        UniValue badCond(UniValue::VOBJ);
        badCond.pushKV("role", "if-condition");
        badCond.pushKV("expression", lockNode);
        badCond.pushKV("true_action", sigNode);
        badIfActions.push_back(badCond);

        VisualDesignerDialog badDlg(badIfActions, nullptr);
        bool sawErrorStatus = false;
        const QList<QLabel*> badLabels = badDlg.findChildren<QLabel*>();
        for (QLabel* lbl : badLabels) {
            if (lbl->property("vdStatusTone").toString() == QStringLiteral("error")) {
                sawErrorStatus = true;
                break;
            }
        }
        QVERIFY(sawErrorStatus);
    }

    // 6. VisualDesignerDialog inline edits persist across IF/ELSE Multi-Signature keys, Pubkey QLineEdit, SpinBox, and Apply
    {
        const std::string defaultPub = "02ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660f";
        const std::string key2 = "02ef54ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1201";
        const std::string key3 = "03fa32ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1200";
        const std::string newMultisigKey1 = "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798";
        const std::string newExprPub = "02c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5";

        UniValue editActions(UniValue::VARR);
        UniValue condNode(UniValue::VOBJ);
        condNode.pushKV("role", "if-condition");

        UniValue expr(UniValue::VOBJ);
        expr.pushKV("role", "check-signature-verification");
        UniValue exprInps(UniValue::VARR);
        UniValue exprInp(UniValue::VOBJ);
        exprInp.pushKV("name", "Pubkey");
        exprInp.pushKV("type", "pubkey");
        exprInp.pushKV("value", defaultPub);
        exprInps.push_back(exprInp);
        expr.pushKV("inputs", exprInps);
        condNode.pushKV("expression", expr);

        UniValue trueBranch(UniValue::VARR);
        UniValue numAct(UniValue::VOBJ);
        numAct.pushKV("role", "number");
        UniValue numInps(UniValue::VARR);
        UniValue numInp(UniValue::VOBJ);
        numInp.pushKV("name", "Value");
        numInp.pushKV("type", "number");
        numInp.pushKV("value", 1);
        numInps.push_back(numInp);
        numAct.pushKV("inputs", numInps);
        trueBranch.push_back(lockNode);
        trueBranch.push_back(numAct);
        condNode.pushKV("true_action", trueBranch);

        UniValue falseAct(UniValue::VOBJ);
        falseAct.pushKV("role", "multi-signature");
        UniValue falseInps(UniValue::VARR);
        UniValue inpM(UniValue::VOBJ); inpM.pushKV("name", "m"); inpM.pushKV("type", "number"); inpM.pushKV("value", 2); falseInps.push_back(inpM);
        UniValue inpN(UniValue::VOBJ); inpN.pushKV("name", "n"); inpN.pushKV("type", "number"); inpN.pushKV("value", 3); falseInps.push_back(inpN);
        UniValue sigArr(UniValue::VARR);
        sigArr.push_back(defaultPub);
        sigArr.push_back(key2);
        sigArr.push_back(key3);
        UniValue inpSigs(UniValue::VOBJ); inpSigs.pushKV("name", "Signatures"); inpSigs.pushKV("type", "array"); inpSigs.pushKV("value", sigArr); falseInps.push_back(inpSigs);
        falseAct.pushKV("inputs", falseInps);
        UniValue falseBranch(UniValue::VARR);
        falseBranch.push_back(falseAct);
        condNode.pushKV("false_action", falseBranch);
        editActions.push_back(condNode);

        VisualDesignerDialog editDlg(editActions, nullptr);

        QPlainTextEdit* pteSigs = nullptr;
        for (QPlainTextEdit* pte : editDlg.findChildren<QPlainTextEdit*>()) {
            if (pte->property("vdTextArea").toBool() && !pte->isReadOnly()) {
                pteSigs = pte;
                break;
            }
        }
        QVERIFY(pteSigs != nullptr);
        pteSigs->setPlainText(QString::fromStdString(newMultisigKey1 + "\n" + key2 + "\n" + key3));

        QLineEdit* editExprPub = nullptr;
        for (QLineEdit* le : editDlg.findChildren<QLineEdit*>()) {
            if (le->property("vdInput").toBool() && le->text().trimmed() == QString::fromStdString(defaultPub)) {
                editExprPub = le;
                break;
            }
        }
        QVERIFY(editExprPub != nullptr);
        editExprPub->setText(QString::fromStdString(newExprPub));

        QPushButton* btnApply = nullptr;
        for (QPushButton* btn : editDlg.findChildren<QPushButton*>()) {
            if (btn->text().contains(QStringLiteral("Apply"))) {
                btnApply = btn;
                break;
            }
        }
        QVERIFY(btnApply != nullptr);
        btnApply->click();

        const UniValue result = editDlg.getActions();
        QCOMPARE((int)result.size(), 1);
        QCOMPARE(result[0]["expression"]["inputs"][0]["value"].get_str(), newExprPub);
        QCOMPARE(result[0]["false_action"][0]["inputs"][1]["value"].get_int(), 3);
        QCOMPARE(result[0]["false_action"][0]["inputs"][2]["value"][0].get_str(), newMultisigKey1);
        const std::string serialized = result.write();
        QVERIFY(serialized.find(defaultPub) == std::string::npos);

        // Standalone basic multi-signature block: deleting a key auto-updates n=2 and removes deleted key
        UniValue msActions(UniValue::VARR);
        msActions.push_back(falseAct);
        VisualDesignerDialog msDlg(msActions, nullptr);
        QPlainTextEdit* pteBasicSigs = nullptr;
        for (QPlainTextEdit* pte : msDlg.findChildren<QPlainTextEdit*>()) {
            if (pte->property("vdTextArea").toBool() && !pte->isReadOnly()) {
                pteBasicSigs = pte;
                break;
            }
        }
        QVERIFY(pteBasicSigs != nullptr);
        pteBasicSigs->setPlainText(QString::fromStdString(newMultisigKey1 + "\n" + key2));

        QPushButton* btnApplyMs = nullptr;
        for (QPushButton* btn : msDlg.findChildren<QPushButton*>()) {
            if (btn->text().contains(QStringLiteral("Apply"))) {
                btnApplyMs = btn;
                break;
            }
        }
        QVERIFY(btnApplyMs != nullptr);
        btnApplyMs->click();

        const UniValue msResult = msDlg.getActions();
        QCOMPARE((int)msResult.size(), 1);
        QCOMPARE(msResult[0]["inputs"][1]["value"].get_int(), 2);
        QCOMPARE((int)msResult[0]["inputs"][2]["value"].size(), 2);
        QCOMPARE(msResult[0]["inputs"][2]["value"][0].get_str(), newMultisigKey1);
        QCOMPARE(msResult[0]["inputs"][2]["value"][1].get_str(), key2);
        QVERIFY(msResult.write().find(defaultPub) == std::string::npos);
        QVERIFY(msResult.write().find(key3) == std::string::npos);

        // Verify QSpinBox controls inside Multi-Signature card render cleanly in both light & dark themes
        auto verifySpinBoxes = [](VisualDesignerDialog& d) {
            int spinCount = 0;
            for (QSpinBox* sp : d.findChildren<QSpinBox*>()) {
                if (sp->property("vdSpin").toBool()) {
                    ++spinCount;
                    QCOMPARE(sp->height(), 34);
                    const QPixmap grabPm = sp->grab();
                    QVERIFY(!grabPm.isNull());
                }
            }
            QVERIFY(spinCount >= 2);
        };
        verifySpinBoxes(msDlg);
        setTheme(false);
        VisualDesignerDialog msDarkDlg(msActions, nullptr);
        verifySpinBoxes(msDarkDlg);
    }
}

void URITests::securityUiHardeningTests()
{
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        DefaultDialog dlgPlain(nullptr);
        dlgPlain.setText(QStringLiteral("<b>Title</b>"), QStringLiteral("<b>alert</b><script>x</script>"));
        QLabel* titleLabel = dlgPlain.findChild<QLabel*>(QStringLiteral("labelTitle"));
        QVERIFY(titleLabel != nullptr);
        QCOMPARE(titleLabel->textFormat(), Qt::PlainText);
        QTextEdit* plainBrowser = dlgPlain.findChild<QTextEdit*>(QStringLiteral("defaultDialogMessageBrowser"));
        QVERIFY(plainBrowser != nullptr);
        QCOMPARE(plainBrowser->toPlainText(), QStringLiteral("<b>alert</b><script>x</script>"));
        QVERIFY(!plainBrowser->toHtml().contains(QStringLiteral("<b>alert</b>")));

        DefaultDialog dlgRich(nullptr);
        dlgRich.setText(QStringLiteral("Title"), QStringLiteral("<b>alert</b>"), QStringLiteral("OK"), QStringLiteral("Cancel"), true);
        QTextEdit* richBrowser = dlgRich.findChild<QTextEdit*>(QStringLiteral("defaultDialogMessageBrowser"));
        QVERIFY(richBrowser != nullptr);
        QCOMPARE(richBrowser->toPlainText(), QStringLiteral("alert"));

        if (QClipboard* clipboard = QApplication::clipboard()) {
            GUIUtil::setSensitiveClipboard(QStringLiteral("sensitive_secret_1"), 40);
            QCOMPARE(clipboard->text(QClipboard::Clipboard), QStringLiteral("sensitive_secret_1"));
            QTest::qWait(120);
            QVERIFY(clipboard->text(QClipboard::Clipboard).isEmpty());

            GUIUtil::setSensitiveClipboard(QStringLiteral("sensitive_secret_2"), 40);
            clipboard->setText(QStringLiteral("other_public_text"), QClipboard::Clipboard);
            QTest::qWait(120);
            QCOMPARE(clipboard->text(QClipboard::Clipboard), QStringLiteral("other_public_text"));
            clipboard->clear(QClipboard::Clipboard);
        }

        // Verify ToolTipToRichTextFilter escapes untrusted rich tooltips (short & long) while preserving GUIUtil::setRichToolTip()
        {
            QCoreApplication* app = QCoreApplication::instance();
            QVERIFY(app != nullptr);
            GUIUtil::ToolTipToRichTextFilter filter(80);
            struct FilterGuard {
                QCoreApplication* app;
                QObject* filter;
                ~FilterGuard() { if (app && filter) app->removeEventFilter(filter); }
            } guard{app, &filter};
            app->installEventFilter(&filter);

            QLabel lbl;
            // 1. Long untrusted HTML passed to setToolTip must be escaped
            lbl.setToolTip(QStringLiteral("<qt><b>evil</b><img src=x></qt>") + QString(90, QLatin1Char('a')));
            QVERIFY(lbl.toolTip().contains(QStringLiteral("&lt;qt&gt;&lt;b&gt;evil&lt;/b&gt;&lt;img")));

            // 2. Short untrusted HTML passed to setToolTip must also be escaped
            lbl.setToolTip(QStringLiteral("<img src=x>"));
            QVERIFY(lbl.toolTip().contains(QStringLiteral("&lt;img")));

            // 3. Trusted rich tooltip via GUIUtil::setRichToolTip must not be double-escaped
            const QString trustedHtml = QStringLiteral("<qt><b>Model D</b><br/>M &lt; 25</qt>") + QString(90, QLatin1Char(' '));
            GUIUtil::setRichToolTip(&lbl, trustedHtml);
            QVERIFY(lbl.toolTip().startsWith(QStringLiteral("<qt><b>Model D</b>")));
            QVERIFY(!lbl.toolTip().contains(QStringLiteral("&lt;b&gt;")));

            // 4. Subsequent untrusted setToolTip on the same widget must still be escaped
            lbl.setToolTip(QStringLiteral("<qt><b>injected</b></qt>") + QString(90, QLatin1Char('b')));
            QVERIFY(lbl.toolTip().contains(QStringLiteral("&lt;b&gt;injected")));

            // 5. Clearing tooltip resets trusted marker so re-passing the same HTML via setToolTip is escaped
            lbl.setToolTip(QString());
            lbl.setToolTip(trustedHtml);
            QVERIFY(lbl.toolTip().contains(QStringLiteral("&lt;b&gt;Model&nbsp;D")));
        }

        // Dynamic TxRow and SnackBar labels must always enforce Qt::PlainText against HTML payloads
        {
            TxRow row(nullptr);
            row.setLabel(QStringLiteral("<b>evil</b><script>x</script>"));
            row.setAmount(QStringLiteral("<i>10</i>"));
            row.setStatus(QStringLiteral("<u>ok</u>"), 0);
            const QList<QLabel*> rowLabels = row.findChildren<QLabel*>();
            QVERIFY(rowLabels.size() >= 5);
            for (QLabel* lbl : rowLabels) {
                QCOMPARE(lbl->textFormat(), Qt::PlainText);
            }

            SnackBar bar(nullptr, nullptr);
            bar.setText(QStringLiteral("<img src=x>hello"));
            const QList<QLabel*> barLabels = bar.findChildren<QLabel*>();
            QVERIFY(!barLabels.isEmpty());
            for (QLabel* lbl : barLabels) {
                QCOMPARE(lbl->textFormat(), Qt::PlainText);
            }
        }

        // Wave 3C: RPC console descriptor/signing redaction, BIP-21 URI row validation & no thin-space formatting, and PaymentServer slot check
        {
            for (const char* cmd : {"listdescriptors", "importdescriptors", "getdescriptorinfo", "signmessagewithprivkey"}) {
                const QString fullCmd = QString::fromLatin1(cmd) + QStringLiteral(" secret_arg");
                QVERIFY(SettingsConsoleWidget::isSensitiveCommand(fullCmd));
                QCOMPARE(SettingsConsoleWidget::redactCommand(fullCmd), QString::fromLatin1(cmd) + QStringLiteral(" ***"));
            }

            ECC_Start();
            struct EccTestGuard {
                ECCVerifyHandle verifyHandle;
                ~EccTestGuard() { ECC_Stop(); }
            } eccGuard;

            SelectParams(CBaseChainParams::MAIN);
            CKey destKey;
            destKey.MakeNewKey(true);
            const QString validAddr = QString::fromStdString(EncodeDestination(destKey.GetPubKey().GetID()));

            CWallet uriWallet;
            OptionsModel opts;
            WalletModel wmodel(&uriWallet, &opts);

            SendWidget sendW(nullptr);
            sendW.setWalletModel(&wmodel);

            SendMultiRow row(&sendW);
            row.setWalletModel(&wmodel);
            row.setAddress(QStringLiteral("kristatech:invalid_addr_here?amount=10"));
            QVERIFY(row.isAddressInvalid());

            row.setAddress(QStringLiteral("kristatech:%1?amount=12345.5").arg(validAddr));
            QVERIFY(!row.isAddressInvalid());
            QVERIFY(!row.getAmountText().contains(QChar(0x2009)));
            QCOMPARE(row.getAmountValue(), static_cast<CAmount>(1234550000000LL));

            SendCoinsRecipient badRcp;
            badRcp.address = QStringLiteral("invalid_address");
            QVERIFY(!sendW.handlePaymentRequest(badRcp));

            SendCoinsRecipient goodRcp;
            goodRcp.address = validAddr;
            goodRcp.amount = 15000 * COIN;
            goodRcp.label = QStringLiteral("Donor");
            QVERIFY(sendW.handlePaymentRequest(goodRcp));

            QVERIFY(KRISTATECHGUI::staticMetaObject.indexOfSlot("handlePaymentRequest(SendCoinsRecipient)") >= 0);
        }
    }
}

void URITests::faqAndAboutUiTests()
{
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        SelectParams(CBaseChainParams::MAIN);

        SettingsFaqWidget faq(nullptr, nullptr);
        QVERIFY(faq.styleSheet().isEmpty());
        for (int i = 1; i <= 14; ++i) {
            QVERIFY(faq.findChild<QWidget*>(QString("faqCard_%1").arg(i)) != nullptr);
        }
        QPushButton* tocBtn2 = faq.findChild<QPushButton*>(QStringLiteral("faqTocBtn_2"));
        QVERIFY(tocBtn2 != nullptr);
        QVERIFY(tocBtn2->text().contains(QStringLiteral("&&")));

        QWidget* details1 = faq.findChild<QWidget*>(QStringLiteral("faqDetails_1"));
        QWidget* details2 = faq.findChild<QWidget*>(QStringLiteral("faqDetails_2"));
        QWidget* tech1 = faq.findChild<QWidget*>(QStringLiteral("faqTechContainer_1"));
        QPushButton* hdrBtn2 = faq.findChild<QPushButton*>(QStringLiteral("faqHeaderBtn_2"));
        QVERIFY(details1 != nullptr && details2 != nullptr && tech1 != nullptr && hdrBtn2 != nullptr);
        QVERIFY(!details1->isHidden());
        QVERIFY(details2->isHidden());
        QVERIFY(tech1->isHidden());

        // Accordion toggle click on card 2
        hdrBtn2->click();
        QVERIFY(!details2->isHidden());
        hdrBtn2->click();
        QVERIFY(details2->isHidden());

        // Search inside technical details auto-opens both card body and technical drawer
        QLineEdit* searchEdit = faq.findChild<QLineEdit*>(QStringLiteral("faqSearchEdit"));
        QVERIFY(searchEdit != nullptr);
        searchEdit->setText(QStringLiteral("protx"));

        QWidget* card1 = faq.findChild<QWidget*>(QStringLiteral("faqCard_1"));
        QWidget* card14 = faq.findChild<QWidget*>(QStringLiteral("faqCard_14"));
        QWidget* details14 = faq.findChild<QWidget*>(QStringLiteral("faqDetails_14"));
        QWidget* tech14 = faq.findChild<QWidget*>(QStringLiteral("faqTechContainer_14"));
        QPushButton* techBtn14 = faq.findChild<QPushButton*>(QStringLiteral("faqTechBtn_14"));
        QVERIFY(card1 != nullptr && card14 != nullptr && details14 != nullptr && tech14 != nullptr && techBtn14 != nullptr);
        QVERIFY(card1->isHidden());
        QVERIFY(!card14->isHidden());
        QVERIFY(!details14->isHidden());
        QVERIFY(!tech14->isHidden());
        QVERIFY(techBtn14->isChecked());

        // Verify Card #14 exposes clickable links for all 8 Explorer pages & is searchable by mempool/openapi
        const QList<QLabel*> detail14Labels = details14->findChildren<QLabel*>();
        QVERIFY(!detail14Labels.isEmpty());
        QLabel* bodyLbl14 = detail14Labels.first();
        QVERIFY(bodyLbl14->openExternalLinks());
        const QString bodyHtml14 = bodyLbl14->text();
        for (const char* url : {
                 "https://explorer.kristalteknoloji.com/",
                 "https://explorer.kristalteknoloji.com/blocks",
                 "https://explorer.kristalteknoloji.com/transactions",
                 "https://explorer.kristalteknoloji.com/validators",
                 "https://explorer.kristalteknoloji.com/mempool",
                 "https://explorer.kristalteknoloji.com/richlist",
                 "https://explorer.kristalteknoloji.com/network",
                 "https://explorer.kristalteknoloji.com/api-docs"
             }) {
            QVERIFY2(bodyHtml14.contains(QString::fromLatin1(url)), url);
        }

        for (const char* kw : {"mempool", "openapi"}) {
            searchEdit->setText(QString::fromLatin1(kw));
            QVERIFY(!card14->isHidden());
            QVERIFY(!details14->isHidden());
        }

        // Category pill filter & setSection deep-link
        searchEdit->clear();
        QPushButton* basicsFilter = faq.findChild<QPushButton*>(QStringLiteral("faqFilter_basics"));
        QPushButton* allFilter = faq.findChild<QPushButton*>(QStringLiteral("faqFilter_all"));
        QWidget* card6 = faq.findChild<QWidget*>(QStringLiteral("faqCard_6"));
        QVERIFY(basicsFilter != nullptr && allFilter != nullptr && card6 != nullptr);
        basicsFilter->click();
        QVERIFY(!card1->isHidden());
        QVERIFY(card6->isHidden());
        allFilter->click();
        QVERIFY(!card6->isHidden());

        faq.setSection(4);
        QWidget* card4 = faq.findChild<QWidget*>(QStringLiteral("faqCard_4"));
        QWidget* details4 = faq.findChild<QWidget*>(QStringLiteral("faqDetails_4"));
        QVERIFY(card4 != nullptr && details4 != nullptr);
        QVERIFY(!card4->isHidden());
        QVERIFY(!details4->isHidden());

        QString faqTheme;
        faq.changeTheme(true, faqTheme);
        faq.changeTheme(false, faqTheme);

        // About widget structure, theme switching, and Copy Info button
        SettingsAboutWidget about(nullptr, nullptr);
        QVERIFY(about.findChild<QWidget*>(QStringLiteral("aboutHeroCard")) != nullptr);
        QVERIFY(about.findChild<QWidget*>(QStringLiteral("aboutLicenseCard")) != nullptr);
        QPushButton* copyBtn = about.findChild<QPushButton*>(QStringLiteral("aboutCopyInfoBtn"));
        QVERIFY(copyBtn != nullptr);

        QString aboutTheme;
        about.changeTheme(true, aboutTheme);
        about.changeTheme(false, aboutTheme);

        if (QClipboard* clipboard = QApplication::clipboard()) {
            clipboard->clear(QClipboard::Clipboard);
            copyBtn->click();
            const QString copied = clipboard->text(QClipboard::Clipboard);
            QVERIFY(copied.contains(QStringLiteral("Protocol")));
            QVERIFY(copied.contains(QStringLiteral("MIT")));
            QVERIFY(copied.contains(QStringLiteral("Copyright (C) 2020-")));
            clipboard->clear(QClipboard::Clipboard);
        }
    }
}

void URITests::topBarMoreMenuAndPinOptionTests()
{
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        SelectParams(CBaseChainParams::MAIN);

        struct SettingsRestorer {
            bool origPinned;
            bool origLight;
            SettingsRestorer(bool pinned, bool light) : origPinned(pinned), origLight(light) {}
            ~SettingsRestorer() {
                setPinAdvancedTabs(origPinned);
                setTheme(origLight);
            }
        } guard(isPinAdvancedTabs(), isLightTheme());

        setPinAdvancedTabs(false);
        setTheme(true);

        TopBar topBar(nullptr, nullptr);

        QToolButton* btnDash = topBar.findChild<QToolButton*>(QStringLiteral("btnNavDashboard"));
        QToolButton* btnMiner = topBar.findChild<QToolButton*>(QStringLiteral("btnNavMinerHub"));
        QToolButton* btnContract = topBar.findChild<QToolButton*>(QStringLiteral("btnNavSmartContract"));
        QToolButton* btnMaster = topBar.findChild<QToolButton*>(QStringLiteral("btnNavMaster"));
        QToolButton* btnStats = topBar.findChild<QToolButton*>(QStringLiteral("btnNavStats"));
        QToolButton* btnMore = topBar.findChild<QToolButton*>(QStringLiteral("btnNavMore"));
        QToolButton* btnSettings = topBar.findChild<QToolButton*>(QStringLiteral("btnNavSettings"));
        QVERIFY(btnDash && btnMiner && btnContract && btnMaster && btnStats && btnMore && btnSettings);

        // Default unpinned layout keeps Miner Hub + More visible and hides the 3 advanced tabs
        QVERIFY(!topBar.isAdvancedTabsPinned());
        QVERIFY(!btnDash->isHidden());
        QVERIFY(!btnMiner->isHidden());
        QVERIFY(!btnMore->isHidden());
        QVERIFY(!btnSettings->isHidden());
        QVERIFY(btnContract->isHidden());
        QVERIFY(btnMaster->isHidden());
        QVERIFY(btnStats->isHidden());
        QVERIFY(btnDash->isChecked());
        QVERIFY(!btnMore->isChecked());

        QMenu* moreMenu = topBar.findChild<QMenu*>(QStringLiteral("topBarMoreMenu"));
        QVERIFY(moreMenu != nullptr);
        QAction* actMaster = moreMenu->findChild<QAction*>(QStringLiteral("actMoreMasternodes"));
        QAction* actContract = moreMenu->findChild<QAction*>(QStringLiteral("actMoreSmartContracts"));
        QAction* actStats = moreMenu->findChild<QAction*>(QStringLiteral("actMoreStats"));
        QVERIFY(actMaster && actContract && actStats);
        QVERIFY(actContract->text().contains(QStringLiteral("&&")));
        QVERIFY(actStats->text().contains(QStringLiteral("&&")));

        const QString checkPrefix = QString::fromUtf8("\xE2\x9C\x93 ");

        // Selecting an advanced tab via selectTab highlights MORE ▾ and marks its menu item
        topBar.selectTab(QStringLiteral("master"));
        QVERIFY(btnMore->isChecked());
        QVERIFY(!btnDash->isChecked());
        QVERIFY(actMaster->text().startsWith(checkPrefix));
        QVERIFY(!actContract->text().startsWith(checkPrefix));
        QVERIFY(!actStats->text().startsWith(checkPrefix));

        // Triggering an action inside MORE ▾ selects that view and moves the checkmark
        actStats->trigger();
        QVERIFY(btnMore->isChecked());
        QVERIFY(actStats->text().startsWith(checkPrefix));
        QVERIFY(!actMaster->text().startsWith(checkPrefix));

        // Pinning advanced tabs shows all 9 classic tabs, hides MORE ▾, and preserves active highlight
        topBar.setAdvancedTabsPinned(true);
        QVERIFY(topBar.isAdvancedTabsPinned());
        QVERIFY(btnMore->isHidden());
        QVERIFY(!btnContract->isHidden());
        QVERIFY(!btnMaster->isHidden());
        QVERIFY(!btnStats->isHidden());
        QVERIFY(btnStats->isChecked());

        // Unpinning restores MORE ▾ and highlights MORE ▾ while an advanced view is active
        topBar.setAdvancedTabsPinned(false);
        QVERIFY(!btnMore->isHidden());
        QVERIFY(btnContract->isHidden());
        QVERIFY(btnMaster->isHidden());
        QVERIFY(btnStats->isHidden());
        QVERIFY(btnMore->isChecked());

        // Switching back to a primary tab clears the MORE highlight and menu checkmark
        topBar.selectTab(QStringLiteral("dash"));
        QVERIFY(btnDash->isChecked());
        QVERIFY(!btnMore->isChecked());
        QVERIFY(!actMaster->text().startsWith(checkPrefix));
        QVERIFY(!actContract->text().startsWith(checkPrefix));
        QVERIFY(!actStats->text().startsWith(checkPrefix));

        // Theme updates restyle the More menu without losing state
        QString dummyTheme;
        setTheme(false);
        QVERIFY(QMetaObject::invokeMethod(&topBar, "changeTheme", Qt::DirectConnection,
                                          Q_ARG(bool, false), Q_ARG(QString&, dummyTheme)));
        const QString darkMenuCss = moreMenu->styleSheet();
        setTheme(true);
        QVERIFY(QMetaObject::invokeMethod(&topBar, "changeTheme", Qt::DirectConnection,
                                          Q_ARG(bool, true), Q_ARG(QString&, dummyTheme)));
        const QString lightMenuCss = moreMenu->styleSheet();
        QVERIFY(!darkMenuCss.isEmpty());
        QVERIFY(!lightMenuCss.isEmpty());
        QVERIFY(darkMenuCss != lightMenuCss);

        // Display & Units preference toggle updates persisted QSettings immediately
        SettingsDisplayOptionsWidget displayOpts(nullptr, nullptr);
        QCheckBox* checkPin = displayOpts.findChild<QCheckBox*>(QStringLiteral("checkPinAdvancedTabs"));
        QVERIFY(checkPin != nullptr);
        QVERIFY(!checkPin->isChecked());
        QVERIFY(!isPinAdvancedTabs());

        checkPin->setChecked(true);
        QVERIFY(isPinAdvancedTabs());
        checkPin->setChecked(false);
        QVERIFY(!isPinAdvancedTabs());
    }
}

void URITests::masternodeClickResetCrashTests()
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return;
    }

    RandomInit();
    ECC_Start();
    ECCVerifyHandle verifyHandle;
    SelectParams(CBaseChainParams::MAIN);

    const uint256 colBlockHash = uint256S("0000000000000000000000000000000000000000000000000000000000000010");
    const uint256 tipBlockHash = uint256S("0000000000000000000000000000000000000000000000000000000000000029");

    struct TestChainCleanup {
        CWallet* origWallet{nullptr};
        uint256 h1;
        uint256 h2;
        ~TestChainCleanup()
        {
            pwalletMain = origWallet;
            {
                LOCK(cs_main);
                mapBlockIndex.erase(h1);
                mapBlockIndex.erase(h2);
                chainActive.SetTip(nullptr);
            }
            ECC_Stop();
        }
    } cleanup{pwalletMain, colBlockHash, tipBlockHash};

    std::vector<CBlockIndex> fakeChain(30);
    for (int h = 0; h < 30; ++h) {
        fakeChain[h].nHeight = h;
        fakeChain[h].nTime = 1700000000 + h * 30;
        fakeChain[h].pprev = (h > 0) ? &fakeChain[h - 1] : nullptr;
    }
    fakeChain[10].phashBlock = &colBlockHash;
    fakeChain[29].phashBlock = &tipBlockHash;

    CWallet mnWallet;
    CKey colKey;
    colKey.MakeNewKey(true);
    CPubKey colPub = colKey.GetPubKey();
    CScript colScript = GetScriptForDestination(colPub.GetID());

    CMutableTransaction mtxCol;
    mtxCol.vin.push_back(CTxIn(COutPoint(uint256S("1111"), 0)));
    mtxCol.vout.push_back(CTxOut(CMasternode::GetMasternodeNodeCollateral(29), colScript));
    CWalletTx wtxCol(&mnWallet, CTransaction(mtxCol));
    wtxCol.hashBlock = colBlockHash;
    wtxCol.nIndex = 0;

    CMasternodeWalletRecord rec;
    rec.collateralOutpoint = COutPoint(wtxCol.GetHash(), 0);
    rec.strAlias = "mn-start-test";
    rec.strService = "127.0.0.1:42420";

    {
        LOCK2(cs_main, mnWallet.cs_wallet);
        mapBlockIndex[colBlockHash] = &fakeChain[10];
        mapBlockIndex[tipBlockHash] = &fakeChain[29];
        chainActive.SetTip(&fakeChain[29]);

        QVERIFY(mnWallet.AddKeyPubKey(colKey, colPub));
        QVERIFY(mnWallet.LoadToWallet(wtxCol));
        QVERIFY(mnWallet.LoadMasternodeMeta(rec.collateralOutpoint, rec));
    }

    pwalletMain = &mnWallet;
    OptionsModel opts;
    WalletModel wmodel(&mnWallet, &opts);

    MasterNodesWidget widget(nullptr);
    widget.resize(1200, 700);
    widget.setWalletModel(&wmodel);
    widget.show();
    QCoreApplication::processEvents();

    QListView* listMn = widget.findChild<QListView*>(QStringLiteral("listMn"));
    QVERIFY(listMn != nullptr);
    QVERIFY(listMn->model() != nullptr);
    QCOMPARE(listMn->model()->rowCount(), 1);

    const QModelIndex proxyIdx = listMn->model()->index(0, MNModel::ALIAS);
    QVERIFY(proxyIdx.isValid());
    QCOMPARE(proxyIdx.data(Qt::DisplayRole).toString(), QStringLiteral("mn-start-test"));
    QVERIFY(proxyIdx.sibling(proxyIdx.row(), MNModel::WAS_COLLATERAL_ACCEPTED).data(Qt::DisplayRole).toBool());

    const QRect rowRect = listMn->visualRect(proxyIdx);
    QVERIFY(!rowRect.isEmpty());

    MNRow probeRow;
    probeRow.updateView(
        proxyIdx.sibling(proxyIdx.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString(),
        proxyIdx.data(Qt::DisplayRole).toString(),
        proxyIdx.sibling(proxyIdx.row(), MNModel::STATUS).data(Qt::DisplayRole).toString(),
        proxyIdx.sibling(proxyIdx.row(), MNModel::WAS_COLLATERAL_ACCEPTED).data(Qt::DisplayRole).toBool(),
        proxyIdx.sibling(proxyIdx.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString(),
        proxyIdx.data(Qt::UserRole + 1).toBool(),
        proxyIdx.data(Qt::UserRole + 3).toBool(),
        proxyIdx.data(Qt::UserRole + 2).toBool(),
        proxyIdx.data(Qt::UserRole + 6).toInt(),
        proxyIdx.data(Qt::UserRole + 5).toInt(),
        proxyIdx.data(Qt::UserRole + 10).toInt(),
        proxyIdx.data(Qt::UserRole + 13).toInt(),
        proxyIdx.data(Qt::UserRole + 14).toInt());
    probeRow.setGeometry(rowRect);
    probeRow.resize(rowRect.size());
    if (probeRow.layout()) probeRow.layout()->activate();
    if (QWidget* frame2 = probeRow.findChild<QWidget*>(QStringLiteral("frame_2"))) {
        if (frame2->layout()) frame2->layout()->activate();
    }
    if (QWidget* actionsWrap = probeRow.findChild<QWidget*>(QStringLiteral("actionsContainer"))) {
        if (actionsWrap->layout()) actionsWrap->layout()->activate();
    }
    QPushButton* btnStart = probeRow.findChild<QPushButton*>(QStringLiteral("pushButtonStart"));
    QVERIFY(btnStart != nullptr);
    QVERIFY(!btnStart->isHidden());
    const QPoint btnStartCenter = QRect(btnStart->mapTo(&probeRow, QPoint(0, 0)), btnStart->size()).center();

    int askCount = 0;
    bool clearMetaOnAsk = false;
    QStringList informMessages;
    QObject::connect(&widget, &PWidget::message, &widget,
        [&](const QString&, const QString& body, unsigned int style, bool* ret) {
            if ((style & CClientUIInterface::BTN_MASK) && ret) {
                ++askCount;
                *ret = true;
                if (clearMetaOnAsk) {
                    LOCK(mnWallet.cs_wallet);
                    mnWallet.mapMasternodeMeta.clear();
                }
            } else {
                informMessages.append(body);
            }
        });

    // Subtest 1: exact coredump 308710 path (Start click triggers startAlias -> updateMNList reset before scrollTo)
    widget.handleMNRowClick(proxyIdx, btnStartCenter);
    QCOMPARE(askCount, 1);
    QVERIFY(!informMessages.isEmpty());
    QVERIFY(informMessages.last().contains(QStringLiteral("mn-start-test")));
    QCOMPARE(listMn->model()->rowCount(), 1);

    // Subtest 2: row disappears while confirming Start -> updateMNList resets to empty model before scrollTo
    const QModelIndex proxyIdx2 = listMn->model()->index(0, MNModel::ALIAS);
    QVERIFY(proxyIdx2.isValid());
    clearMetaOnAsk = true;
    widget.handleMNRowClick(proxyIdx2, btnStartCenter);
    QCOMPARE(askCount, 2);
    QCOMPARE(listMn->model()->rowCount(), 0);
    QVERIFY(listMn->isHidden());

    // Subtest 3: invalid model index is a safe no-op
    widget.handleMNRowClick(QModelIndex(), QPoint(0, 0));

    // Subtest 4: PoSe-banned on-chain DIP3 MN without local mnmeta shows Revive and reports cooldown safely
    {
        struct Dip3MgrRestore {
            std::unique_ptr<dip3::CDeterministicMNManager> orig;
            ~Dip3MgrRestore() { deterministicMNManager = std::move(orig); }
        } mgrRestore{std::move(deterministicMNManager)};

        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
        CBLSSecretKey opSk;
        opSk.MakeNewKey();

        dip3::CDeterministicMN bannedMn;
        bannedMn.proTxHash = GetRandHash();
        bannedMn.collateralOutpoint = rec.collateralOutpoint;
        bannedMn.state.nRegisteredHeight = 15;
        bannedMn.state.addr = LookupNumeric("127.0.0.1", 27999);
        bannedMn.state.pubKeyOwner = colPub;
        bannedMn.state.blsPubKeyOperator = CBLSPubKey(opSk);
        bannedMn.state.keyIDVoting = colPub.GetID();
        bannedMn.state.scriptPayout = colScript;
        bannedMn.state.nPoSePenalty = 100;
        bannedMn.state.nPoSeBanHeight = 25; // tip is 29 (next 30), mainnet cooldown 120 -> 115 blocks remaining

        dip3::CDeterministicMNList tipList;
        tipList.blockHash = tipBlockHash;
        tipList.nHeight = 29;
        tipList.AddMN(bannedMn);
        QVERIFY(deterministicMNManager->CommitBlockList(tipBlockHash, tipList, uint256()));

        MNModel* mnModelPtr = widget.findChild<MNModel*>();
        QVERIFY(mnModelPtr != nullptr);
        mnModelPtr->updateMNList();
        QCoreApplication::processEvents();

        QCOMPARE(listMn->model()->rowCount(), 1);
        const QModelIndex bannedIdx = listMn->model()->index(0, MNModel::ALIAS);
        QVERIFY(bannedIdx.isValid());
        QCOMPARE(bannedIdx.sibling(bannedIdx.row(), MNModel::STATUS).data(Qt::DisplayRole).toString(), QStringLiteral("POSE_BAN"));
        QCOMPARE(bannedIdx.data(Qt::UserRole + 15).toInt(), 115);

        const QRect bannedRect = listMn->visualRect(bannedIdx);
        QVERIFY(!bannedRect.isEmpty());
        MNRow reviveProbeRow;
        reviveProbeRow.updateView(
            bannedIdx.sibling(bannedIdx.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString(),
            bannedIdx.data(Qt::DisplayRole).toString(),
            bannedIdx.sibling(bannedIdx.row(), MNModel::STATUS).data(Qt::DisplayRole).toString(),
            bannedIdx.sibling(bannedIdx.row(), MNModel::WAS_COLLATERAL_ACCEPTED).data(Qt::DisplayRole).toBool(),
            bannedIdx.sibling(bannedIdx.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString(),
            bannedIdx.data(Qt::UserRole + 1).toBool(),
            bannedIdx.data(Qt::UserRole + 3).toBool(),
            bannedIdx.data(Qt::UserRole + 2).toBool(),
            bannedIdx.data(Qt::UserRole + 6).toInt(),
            bannedIdx.data(Qt::UserRole + 5).toInt(),
            bannedIdx.data(Qt::UserRole + 10).toInt(),
            bannedIdx.data(Qt::UserRole + 13).toInt(),
            bannedIdx.data(Qt::UserRole + 14).toInt(),
            bannedIdx.data(Qt::UserRole + 15).toInt(),
            bannedIdx.data(Qt::UserRole + 16).toBool());
        reviveProbeRow.setGeometry(bannedRect);
        reviveProbeRow.resize(bannedRect.size());
        if (reviveProbeRow.layout()) reviveProbeRow.layout()->activate();
        if (QWidget* frame2 = reviveProbeRow.findChild<QWidget*>(QStringLiteral("frame_2"))) {
            if (frame2->layout()) frame2->layout()->activate();
        }
        if (QWidget* actionsWrap = reviveProbeRow.findChild<QWidget*>(QStringLiteral("actionsContainer"))) {
            if (actionsWrap->layout()) actionsWrap->layout()->activate();
        }
        QPushButton* btnRevive = reviveProbeRow.findChild<QPushButton*>(QStringLiteral("pushButtonStart"));
        QVERIFY(btnRevive != nullptr);
        QVERIFY(!btnRevive->isHidden());
        QCOMPARE(btnRevive->text(), QStringLiteral("Revive"));
        const QPoint btnReviveCenter = QRect(btnRevive->mapTo(&reviveProbeRow, QPoint(0, 0)), btnRevive->size()).center();

        const int beforeAsk = askCount;
        const int beforeInform = informMessages.size();
        widget.handleMNRowClick(bannedIdx, btnReviveCenter);
        QCOMPARE(askCount, beforeAsk);
        QCOMPARE(informMessages.size(), beforeInform + 1);
        QVERIFY(informMessages.last().contains(QStringLiteral("cooldown")));
        QVERIFY(informMessages.last().contains(QStringLiteral("115")));
        opSk.Reset();

        // Regression test: ReviveMNDialog IP:Port service validation must accept routable IPv4/IPv6 with ports
        QVERIFY(MNModel::validateMNService(QStringLiteral("167.233.98.102:27999")));
        QVERIFY(MNModel::validateMNService(QStringLiteral("157.90.130.224:27999")));
        QVERIFY(MNModel::validateMNService(QStringLiteral("167.233.98.102")));
        QVERIFY(MNModel::validateMNService(QStringLiteral("[2a01:4f8::1]:27999")));
        QVERIFY(!MNModel::validateMNService(QStringLiteral("127.0.0.1:27999")));
        QVERIFY(!MNModel::validateMNService(QStringLiteral("167.233.98.102:0")));
        QVERIFY(!MNModel::validateMNService(QStringLiteral("167.233.98.102:99999")));
        QVERIFY(!MNModel::validateMNService(QStringLiteral("not-an-ip:27999")));
        QVERIFY(!MNModel::validateMNService(QString()));

        // Regression test: SnackBar must grow vertically for multi-line / wrapped text without clipping
        {
            QWidget host;
            host.resize(900, 600);
            SnackBar sb(nullptr, &host);
            QLabel* sbLabel = sb.findChild<QLabel*>(QStringLiteral("label"));
            QVERIFY(sbLabel != nullptr);
            QVERIFY(sbLabel->wordWrap());

            sb.setText(QStringLiteral("Short notification"));
            QCOMPARE(sb.width(), 900);
            QCOMPARE(sb.height(), 60);

            sb.setText(QStringLiteral(
                "Masternode 'mn5' revive transaction (ProUpServTx) broadcast!\n"
                "TxID: 87263fd3df76731419c3f993c6a3cc99758d4d3418102e4126fe2376c9c7ca40\n\n"
                "Once confirmed in the next block, status will return to ENABLED."));
            QVERIFY(sb.height() > 60);
            QVERIFY(sb.height() >= sbLabel->heightForWidth(sbLabel->width() > 0 ? sbLabel->width() : 700) + 20);

            host.resize(360, 600);
            sb.setText(QStringLiteral(
                "This is a very long unwrapped single-line notification message that should wrap automatically cleanly inside the toast container"));
            sb.updateGeometryForHost(&host);
            QCOMPARE(sb.width(), 360);
            QVERIFY(sb.height() > 60);

            host.resize(900, 600);
            sb.setText(QStringLiteral("Back to one line"));
            sb.updateGeometryForHost(&host);
            QCOMPARE(sb.height(), 60);
        }
    }
}

void URITests::dashboardLifecycleAndTxClickTests()
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return;
    }

    // Subtest 1: reproduce coredump 4168833 (QStackedWidget destroys MinerHubWidget before DashboardWidget)
    {
        QStackedWidget stack;
        DashboardWidget* dash = new DashboardWidget(nullptr);
        QWidget* minerHub = dash->getMinerHubPage();
        QVERIFY(minerHub != nullptr);
        stack.addWidget(dash);
        stack.addWidget(minerHub);
        // Raising DashboardWidget places it after MinerHubWidget or triggers reverse destruction order checks
        stack.setCurrentWidget(dash);
        dash->raise();
    }

    {
        DashboardWidget dash2(nullptr);
        QWidget* minerHub2 = dash2.getMinerHubPage();
        QVERIFY(minerHub2 != nullptr);
        delete minerHub2;
        QVERIFY(dash2.getMinerHubPage() == nullptr);
        dash2.shutdownMinerWorkers();
        dash2.setMinerHubFullScreenMode(false);
        QVERIFY(!dash2.isMinerHubFullScreenMode());
    }

    // Subtest 1b: MinerHubWidget defaults to Active tab and isolates Expired rows into dedicated tab
    {
        MinerHubWidget hub(nullptr);
        QPushButton* btnActive = hub.findChild<QPushButton*>(QStringLiteral("btnFilterActive"));
        QPushButton* btnExpired = hub.findChild<QPushButton*>(QStringLiteral("btnFilterExpired"));
        QPushButton* btnAll = hub.findChild<QPushButton*>(QStringLiteral("btnFilterAll"));
        QTableWidget* tbl = hub.findChild<QTableWidget*>(QStringLiteral("tableMyMiners"));
        QVERIFY(btnActive != nullptr);
        QVERIFY(btnExpired != nullptr);
        QVERIFY(btnAll != nullptr);
        QVERIFY(tbl != nullptr);
        QVERIFY(btnActive->isChecked());
        QVERIFY(!btnExpired->isChecked());
        QVERIFY(!btnAll->isChecked());

        tbl->setRowCount(2);
        QTableWidgetItem* activeItem = new QTableWidgetItem(QStringLiteral("active_seat"));
        activeItem->setData(Qt::UserRole + 1, false);
        activeItem->setData(Qt::UserRole + 5, 3);
        tbl->setItem(0, 0, activeItem);

        QTableWidgetItem* expiredItem = new QTableWidgetItem(QStringLiteral("expired_seat"));
        expiredItem->setData(Qt::UserRole + 1, true);
        expiredItem->setData(Qt::UserRole + 5, 1);
        tbl->setItem(1, 0, expiredItem);

        btnActive->click();
        QVERIFY(!tbl->isRowHidden(0));
        QVERIFY(tbl->isRowHidden(1));
        QVERIFY(btnExpired->text().contains(QStringLiteral("(1)")));

        btnExpired->click();
        QVERIFY(tbl->isRowHidden(0));
        QVERIFY(!tbl->isRowHidden(1));

        btnAll->click();
        QVERIFY(!tbl->isRowHidden(0));
        QVERIFY(!tbl->isRowHidden(1));
    }

    // Subtest 2: handleTransactionClicked safely handles proxy filter invalidation during modal TxDetailDialog
    RandomInit();
    ECC_Start();
    ECCVerifyHandle verifyHandle;
    SelectParams(CBaseChainParams::MAIN);

    const uint256 blkHash = uint256S("0000000000000000000000000000000000000000000000000000000000000042");
    const uint256 tipHash = uint256S("0000000000000000000000000000000000000000000000000000000000000050");

    std::vector<uint256> fakeHashes(19);
    std::vector<CBlockIndex> fakeChain(19);
    for (int h = 0; h < 19; ++h) {
        fakeHashes[h] = uint256S(strprintf("%064x", h + 1));
        fakeChain[h].nHeight = h;
        fakeChain[h].nTime = 1700000000 + h * 30;
        fakeChain[h].pprev = (h > 0) ? &fakeChain[h - 1] : nullptr;
        fakeChain[h].phashBlock = &fakeHashes[h];
    }
    fakeHashes[10] = blkHash;
    fakeHashes[15] = tipHash;

    struct DashTestCleanup {
        CWallet* origWallet{nullptr};
        uint256 h1;
        uint256 h2;
        ~DashTestCleanup()
        {
            pwalletMain = origWallet;
            {
                LOCK(cs_main);
                mapBlockIndex.erase(h1);
                mapBlockIndex.erase(h2);
                chainActive.SetTip(nullptr);
            }
            ECC_Stop();
        }
    } cleanup{pwalletMain, blkHash, tipHash};

    CWallet txWallet;
    CKey recvKey;
    recvKey.MakeNewKey(true);
    CPubKey recvPub = recvKey.GetPubKey();
    CScript recvScript = GetScriptForDestination(recvPub.GetID());

    CMutableTransaction mtx;
    mtx.vin.push_back(CTxIn(COutPoint(uint256S("aaaa"), 0)));
    mtx.vout.push_back(CTxOut(25 * COIN, recvScript));
    CWalletTx wtx(&txWallet, CTransaction(mtx));
    wtx.hashBlock = blkHash;
    wtx.nIndex = 0;

    {
        LOCK2(cs_main, txWallet.cs_wallet);
        mapBlockIndex[blkHash] = &fakeChain[10];
        mapBlockIndex[tipHash] = &fakeChain[15];
        chainActive.SetTip(&fakeChain[15]);

        QVERIFY(txWallet.AddKeyPubKey(recvKey, recvPub));
        QVERIFY(txWallet.LoadToWallet(wtx));
    }

    pwalletMain = &txWallet;
    OptionsModel opts;
    WalletModel wmodel(&txWallet, &opts);

    {
        QStackedWidget hostStack;
        DashboardWidget* dash = new DashboardWidget(nullptr);
        QWidget* minerHub = dash->getMinerHubPage();
        QVERIFY(minerHub != nullptr);
        hostStack.addWidget(dash);
        hostStack.addWidget(minerHub);
        dash->setWalletModel(&wmodel);
        dash->resize(1200, 700);
        hostStack.resize(1200, 700);
        hostStack.show();
        QCoreApplication::processEvents();

        QListView* listTx = dash->findChild<QListView*>(QStringLiteral("homeListTransactions"));
        QVERIFY(listTx != nullptr);
        QVERIFY(listTx->model() != nullptr);
        QVERIFY(listTx->model()->rowCount() >= 1);

        const QModelIndex proxyIdx = listTx->model()->index(0, 0);
        QVERIFY(proxyIdx.isValid());

        bool modalClosed = false;
        int tries = 0;
        std::function<void()> closeWhenOpen;
        closeWhenOpen = [&]() {
            QDialog* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) {
                for (QWidget* w : QApplication::topLevelWidgets()) {
                    if (QDialog* candidate = qobject_cast<QDialog*>(w)) {
                        if (candidate->isVisible()) {
                            dlg = candidate;
                            break;
                        }
                    }
                }
            }
            if (dlg) {
                QVERIFY(QMetaObject::invokeMethod(dash, "onSearchTxChanged", Qt::DirectConnection,
                                                  Q_ARG(QString, QStringLiteral("__no_such_tx_match__"))));
                QCOMPARE(listTx->model()->rowCount(), 0);
                modalClosed = true;
                dlg->reject();
                return;
            }
            if (++tries < 50) {
                QTimer::singleShot(10, dash, closeWhenOpen);
            }
        };
        QTimer::singleShot(0, dash, closeWhenOpen);

        QVERIFY(QMetaObject::invokeMethod(dash, "handleTransactionClicked", Qt::DirectConnection,
                                          Q_ARG(QModelIndex, proxyIdx)));
        QVERIFY(modalClosed);
        QCOMPARE(listTx->model()->rowCount(), 0);

        // Invalid index must remain a safe no-op
        QVERIFY(QMetaObject::invokeMethod(dash, "handleTransactionClicked", Qt::DirectConnection,
                                          Q_ARG(QModelIndex, QModelIndex())));

        QCoreApplication::processEvents();
    }

    // Subtest 3: TxDetailDialog and TransactionTableModel increment confirmations live past Confirmed threshold (6+)
    {
        {
            LOCK(cs_main);
            chainActive.SetTip(&fakeChain[14]);
        }
        wmodel.pollBalanceChanged();

        TransactionTableModel* txModel = wmodel.getTransactionTableModel();
        QVERIFY(txModel != nullptr);
        const QModelIndex srcIdx = txModel->index(0, 0);
        QVERIFY(srcIdx.isValid());

        TxDetailDialog detailDlg(nullptr, false);
        detailDlg.setData(&wmodel, srcIdx);

        QLabel* lblConf = detailDlg.findChild<QLabel*>(QStringLiteral("textConfirmations"));
        QLabel* lblStatus = detailDlg.findChild<QLabel*>(QStringLiteral("textStatus"));
        QVERIFY(lblConf != nullptr);
        QVERIFY(lblStatus != nullptr);
        QCOMPARE(lblConf->text(), QStringLiteral("5"));
        QCOMPARE(lblStatus->text(), QStringLiteral("Confirming"));

        {
            LOCK(cs_main);
            chainActive.SetTip(&fakeChain[15]);
        }
        wmodel.pollBalanceChanged();
        QCOMPARE(lblConf->text(), QStringLiteral("6"));
        QCOMPARE(lblStatus->text(), QStringLiteral("Confirmed"));

        {
            LOCK(cs_main);
            chainActive.SetTip(&fakeChain[18]);
        }
        wmodel.pollBalanceChanged();
        QCOMPARE(lblConf->text(), QStringLiteral("9"));
        QCOMPARE(lblStatus->text(), QStringLiteral("Confirmed"));

        TransactionRecord* cachedRec = static_cast<TransactionRecord*>(txModel->index(0, 0).internalPointer());
        QVERIFY(cachedRec != nullptr);
        QCOMPARE(cachedRec->status.depth, static_cast<qint64>(9));
    }
}

static void assertNoMojibake(const QString& s)
{
    QVERIFY2(!s.contains(QChar(0x00C2)) && !s.contains(QChar(0x00E2)) && !s.contains(QChar(0x0080)),
             qPrintable(s));
}

void URITests::smartContractFriendlyListingTests()
{
    SelectParams(CBaseChainParams::MAIN);

    const std::string pub1 = "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798";
    const std::string pub2 = "02c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5";
    const std::string pub3 = "02f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9";

    // 1. Conditional HTLC (if-condition with hash160 expression + lock-time false branch)
    {
        ContractUtxo utxo;
        utxo.txid = uint256S("ea9dab5500112233445566778899aabbccddeeff00112233445566778899aabb");
        utxo.vout = 1;
        utxo.amount = 73 * COIN;
        utxo.depth = 1;
        utxo.txTime = 1776000000;

        UniValue hashAct(UniValue::VOBJ);
        hashAct.pushKV("role", "hash160");
        UniValue exprArr(UniValue::VARR);
        exprArr.push_back(hashAct);

        UniValue trueSig(UniValue::VOBJ);
        trueSig.pushKV("role", "check-signature-verification");
        UniValue trueArr(UniValue::VARR);
        trueArr.push_back(trueSig);

        UniValue lockInp(UniValue::VOBJ);
        lockInp.pushKV("name", "Time");
        lockInp.pushKV("value", static_cast<int64_t>(LOCKTIME_THRESHOLD + 7200));
        UniValue lockInps(UniValue::VARR);
        lockInps.push_back(lockInp);
        UniValue falseLock(UniValue::VOBJ);
        falseLock.pushKV("role", "lock-time");
        falseLock.pushKV("inputs", lockInps);
        UniValue falseArr(UniValue::VARR);
        falseArr.push_back(falseLock);

        UniValue ifAct(UniValue::VOBJ);
        ifAct.pushKV("role", "if-condition");
        ifAct.pushKV("expressions", exprArr);
        ifAct.pushKV("true", trueArr);
        ifAct.pushKV("false", falseArr);
        UniValue actions(UniValue::VARR);
        actions.push_back(ifAct);
        utxo.decompiled = UniValue(UniValue::VOBJ);
        utxo.decompiled.pushKV("actions", actions);

        const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
        QCOMPARE(info.title, QStringLiteral("Hash Time-Locked Swap (HTLC)"));
        QVERIFY(!info.title.contains(QStringLiteral("[IF-Cond]")));
        QVERIFY(!info.title.contains(QStringLiteral("ea9dab55")));
        QVERIFY(!info.title.contains(QStringLiteral("confs")));
        QVERIFY(!info.subtitle.contains(QStringLiteral("ea9dab55")));
        QVERIFY(!info.subtitle.contains(QStringLiteral("confs")));
        QCOMPARE(info.amountText, QStringLiteral("73 KRISTA"));
        QCOMPARE(info.statusText, QStringLiteral("Needs Secret"));
        QVERIFY(info.createdText.contains(QChar(0x00B7)));
        QVERIFY(info.subtitle.contains(QChar(0x00B7)));
        assertNoMojibake(info.createdText);
        assertNoMojibake(info.subtitle);
        assertNoMojibake(info.statusText);
        assertNoMojibake(info.tooltip);
        QVERIFY(info.tooltip.contains(QStringLiteral("ea9dab55")));
    }

    // 2. Saved custom contract name with active Time-Lock
    {
        ContractUtxo utxo;
        utxo.txid = uint256S("11223344556677889900aabbccddeeff00112233445566778899aabbccddeeff");
        utxo.vout = 0;
        utxo.amount = 250 * COIN + 50000000; // 250.5 KRISTA
        utxo.depth = 5;
        utxo.savedName = QStringLiteral("MySavingsVault");

        UniValue tlInp(UniValue::VOBJ);
        tlInp.pushKV("name", "Time");
        tlInp.pushKV("value", static_cast<int64_t>(1504));
        UniValue tlInps(UniValue::VARR);
        tlInps.push_back(tlInp);
        UniValue tlAct(UniValue::VOBJ);
        tlAct.pushKV("role", "lock-time");
        tlAct.pushKV("inputs", tlInps);
        UniValue actions(UniValue::VARR);
        actions.push_back(tlAct);
        utxo.decompiled = UniValue(UniValue::VOBJ);
        utxo.decompiled.pushKV("actions", actions);

        const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
        QCOMPARE(info.title, QStringLiteral("MySavingsVault"));
        QVERIFY(info.subtitle.contains(QStringLiteral("Time-Locked Deposit")));
        QCOMPARE(info.statusTone, QStringLiteral("locked"));
        QVERIFY(info.statusText.startsWith(QStringLiteral("Locked")));
        QVERIFY(info.statusText.contains(QChar(0x00B7)));
        QCOMPARE(info.createdText, QStringLiteral("\u2014"));
        assertNoMojibake(info.createdText);
        assertNoMojibake(info.subtitle);
        assertNoMojibake(info.statusText);
        assertNoMojibake(info.tooltip);
        QCOMPARE(info.amountText, QStringLiteral("250.5 KRISTA"));
    }

    // 3. Multi-Signature 2-of-3: Ready vs partial keys (1/2 Keys)
    {
        ContractUtxo utxo;
        utxo.txid = uint256S("22334455667788990011aabbccddeeff00112233445566778899aabbccddeeff");
        utxo.amount = 100 * COIN;
        utxo.depth = 3;

        UniValue sigsArr(UniValue::VARR);
        sigsArr.push_back(pub1);
        sigsArr.push_back(pub2);
        sigsArr.push_back(pub3);
        UniValue iM(UniValue::VOBJ); iM.pushKV("name", "m"); iM.pushKV("value", 2);
        UniValue iN(UniValue::VOBJ); iN.pushKV("name", "n"); iN.pushKV("value", 3);
        UniValue iS(UniValue::VOBJ); iS.pushKV("name", "Signatures"); iS.pushKV("value", sigsArr);
        UniValue inps(UniValue::VARR);
        inps.push_back(iM);
        inps.push_back(iN);
        inps.push_back(iS);
        UniValue msAct(UniValue::VOBJ);
        msAct.pushKV("role", "multi-signature");
        msAct.pushKV("inputs", inps);
        UniValue actions(UniValue::VARR);
        actions.push_back(msAct);
        utxo.decompiled = UniValue(UniValue::VOBJ);
        utxo.decompiled.pushKV("actions", actions);

        const ContractDisplayInfo readyInfo = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 2, BitcoinUnits::PIV);
        QCOMPARE(readyInfo.typeLabel, QStringLiteral("Escrow Multi-Signature (2-of-3)"));
        QCOMPARE(readyInfo.statusText, QStringLiteral("Ready"));
        QCOMPARE(readyInfo.statusTone, QStringLiteral("ready"));

        const ContractDisplayInfo partialInfo = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, false, 1, BitcoinUnits::PIV);
        QCOMPARE(partialInfo.statusText, QStringLiteral("1/2 Keys"));
        QCOMPARE(partialInfo.statusTone, QStringLiteral("action"));

        // Explicit templateName + userNote overrides inferred name & shows both
        utxo.templateName = QStringLiteral("Rental Deposit Trust");
        utxo.userNote = QStringLiteral("Kadikoy Apartment Deposit");
        const ContractDisplayInfo rentalInfo = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 2, BitcoinUnits::PIV);
        QCOMPARE(rentalInfo.title, QStringLiteral("Kadikoy Apartment Deposit"));
        QCOMPARE(rentalInfo.typeLabel, QStringLiteral("Rental Deposit Trust"));
        QVERIFY(rentalInfo.subtitle.contains(QStringLiteral("Rental Deposit Trust")));
        QVERIFY(rentalInfo.tooltip.contains(QStringLiteral("Template: Rental Deposit Trust")));
        QVERIFY(rentalInfo.tooltip.contains(QStringLiteral("Label: Kadikoy Apartment Deposit")));
    }

    // 4. Zero-Coin PoW Miner Registration (0 KRISTA)
    {
        ContractUtxo utxo;
        utxo.txid = uint256S("33445566778899001122aabbccddeeff00112233445566778899aabbccddeeff");
        utxo.amount = 0;
        utxo.depth = 12;

        UniValue powAct(UniValue::VOBJ);
        powAct.pushKV("role", "pow-miner");
        UniValue actions(UniValue::VARR);
        actions.push_back(powAct);
        utxo.decompiled = UniValue(UniValue::VOBJ);
        utxo.decompiled.pushKV("actions", actions);

        const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
        QCOMPARE(info.title, QStringLiteral("Miner Registration (Zero-Coin PoW)"));
        QCOMPARE(info.amountText, QStringLiteral("0 KRISTA"));
        QCOMPARE(info.statusText, QStringLiteral("Record Only"));
    }

    // 5. Unconfirmed contract (depth == 0) & default auto-name suppression
    {
        ContractUtxo utxo;
        utxo.txid = uint256S("44556677889900112233aabbccddeeff00112233445566778899aabbccddeeff");
        utxo.amount = 10 * COIN;
        utxo.depth = 0;
        utxo.savedName = QStringLiteral("TimeLockedDeposit");

        UniValue tlInp(UniValue::VOBJ);
        tlInp.pushKV("name", "Lock-Until");
        tlInp.pushKV("value", static_cast<int64_t>(1800));
        UniValue tlInps(UniValue::VARR);
        tlInps.push_back(tlInp);
        UniValue tlAct(UniValue::VOBJ);
        tlAct.pushKV("role", "lock-time");
        tlAct.pushKV("inputs", tlInps);
        UniValue sigAct(UniValue::VOBJ);
        sigAct.pushKV("role", "check-signature-verification");
        UniValue actions(UniValue::VARR);
        actions.push_back(tlAct);
        actions.push_back(sigAct);
        utxo.decompiled = UniValue(UniValue::VOBJ);
        utxo.decompiled.pushKV("actions", actions);

        const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
            utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
        QCOMPARE(info.statusText, QStringLiteral("Pending"));
        QCOMPARE(info.statusTone, QStringLiteral("pending"));
        QCOMPARE(info.title, QStringLiteral("Time-Locked Deposit"));
        QCOMPARE(info.typeLabel, QStringLiteral("Time-Locked Deposit"));
        QVERIFY(!info.title.contains(QStringLiteral("TimeLockedDeposit")));
    }

    // 6. Creation-list template inference: Dead Man's Switch, Tokenized Asset, Social Recovery, 2FA
    {
        auto makePubInput = [](const std::string& pk) {
            UniValue inp(UniValue::VOBJ);
            inp.pushKV("name", "Pubkey");
            inp.pushKV("value", pk);
            UniValue arr(UniValue::VARR);
            arr.push_back(inp);
            return arr;
        };
        auto makeLockNode = [](int64_t val) {
            UniValue inp(UniValue::VOBJ);
            inp.pushKV("name", "Lock-Until");
            inp.pushKV("value", val);
            UniValue arr(UniValue::VARR);
            arr.push_back(inp);
            UniValue act(UniValue::VOBJ);
            act.pushKV("role", "lock-time");
            act.pushKV("inputs", arr);
            return act;
        };
        auto makeMultiSigNode = [](int m, int n, const std::vector<std::string>& pks) {
            UniValue sigs(UniValue::VARR);
            for (const std::string& pk : pks) sigs.push_back(pk);
            UniValue iM(UniValue::VOBJ); iM.pushKV("name", "m"); iM.pushKV("value", m);
            UniValue iN(UniValue::VOBJ); iN.pushKV("name", "n"); iN.pushKV("value", n);
            UniValue iS(UniValue::VOBJ); iS.pushKV("name", "Signatures"); iS.pushKV("value", sigs);
            UniValue inps(UniValue::VARR);
            inps.push_back(iM);
            inps.push_back(iN);
            inps.push_back(iS);
            UniValue act(UniValue::VOBJ);
            act.pushKV("role", "multi-signature");
            act.pushKV("inputs", inps);
            return act;
        };

        // 6a. Dead Man's Switch (Inheritance)
        {
            ContractUtxo utxo;
            utxo.txid = uint256S("55667788990011223344aabbccddeeff00112233445566778899aabbccddeeff");
            utxo.amount = 50 * COIN;
            utxo.depth = 4;

            UniValue expr(UniValue::VOBJ);
            expr.pushKV("role", "check-signature-verification");
            expr.pushKV("inputs", makePubInput(pub1));
            UniValue trueArr(UniValue::VARR);
            trueArr.push_back(makeLockNode(2500));
            UniValue falseAct(UniValue::VOBJ);
            falseAct.pushKV("role", "check-signature-verification");
            falseAct.pushKV("inputs", makePubInput(pub2));

            UniValue ifAct(UniValue::VOBJ);
            ifAct.pushKV("role", "if-condition");
            ifAct.pushKV("expression", expr);
            ifAct.pushKV("true_action", trueArr);
            ifAct.pushKV("false_action", falseAct);
            UniValue actions(UniValue::VARR);
            actions.push_back(ifAct);
            utxo.decompiled = UniValue(UniValue::VOBJ);
            utxo.decompiled.pushKV("actions", actions);

            const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
                utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
            QCOMPARE(info.title, QStringLiteral("Dead Man's Switch (Inheritance)"));
            QCOMPARE(info.typeLabel, QStringLiteral("Dead Man's Switch (Inheritance)"));
            QVERIFY(info.conditionSummary.contains(QStringLiteral("block #2")));
        }

        // 6b. Tokenized Asset (Escrow & Compliance)
        {
            ContractUtxo utxo;
            utxo.txid = uint256S("66778899001122334455aabbccddeeff00112233445566778899aabbccddeeff");
            utxo.amount = 75 * COIN;
            utxo.depth = 2;

            UniValue expr(UniValue::VOBJ);
            expr.pushKV("role", "check-signature-verification");
            expr.pushKV("inputs", makePubInput(pub1));
            UniValue trueArr(UniValue::VARR);
            trueArr.push_back(makeLockNode(static_cast<int64_t>(LOCKTIME_THRESHOLD + 86400)));
            UniValue falseArr(UniValue::VARR);
            falseArr.push_back(makeMultiSigNode(2, 3, {pub1, pub2, pub3}));

            UniValue exprArr(UniValue::VARR);
            exprArr.push_back(expr);
            UniValue ifAct(UniValue::VOBJ);
            ifAct.pushKV("role", "if-condition");
            ifAct.pushKV("expressions", exprArr);
            ifAct.pushKV("true", trueArr);
            ifAct.pushKV("false", falseArr);
            UniValue actions(UniValue::VARR);
            actions.push_back(ifAct);
            utxo.decompiled = UniValue(UniValue::VOBJ);
            utxo.decompiled.pushKV("actions", actions);

            const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
                utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
            QCOMPARE(info.typeLabel, QStringLiteral("Tokenized Asset (Escrow & Compliance)"));
        }

        // 6c. Social Recovery Wallet
        {
            ContractUtxo utxo;
            utxo.txid = uint256S("77889900112233445566aabbccddeeff00112233445566778899aabbccddeeff");
            utxo.amount = 90 * COIN;
            utxo.depth = 6;

            UniValue expr(UniValue::VOBJ);
            expr.pushKV("role", "check-signature-verification");
            expr.pushKV("inputs", makePubInput(pub1));
            UniValue falseArr(UniValue::VARR);
            falseArr.push_back(makeMultiSigNode(3, 5, {pub1, pub2, pub3, pub1, pub2}));
            falseArr.push_back(makeLockNode(static_cast<int64_t>(LOCKTIME_THRESHOLD + 172800)));

            UniValue ifAct(UniValue::VOBJ);
            ifAct.pushKV("role", "if-condition");
            ifAct.pushKV("expression", expr);
            ifAct.pushKV("false_action", falseArr);
            UniValue actions(UniValue::VARR);
            actions.push_back(ifAct);
            utxo.decompiled = UniValue(UniValue::VOBJ);
            utxo.decompiled.pushKV("actions", actions);

            const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
                utxo, 1000, 1776000000, true, 0, BitcoinUnits::PIV);
            QCOMPARE(info.typeLabel, QStringLiteral("Social Recovery Wallet"));
        }

        // 6d. 2-Factor Authentication (2FA) Wallet
        {
            ContractUtxo utxo;
            utxo.txid = uint256S("88990011223344556677aabbccddeeff00112233445566778899aabbccddeeff");
            utxo.amount = 40 * COIN;
            utxo.depth = 2;

            UniValue actions(UniValue::VARR);
            actions.push_back(makeMultiSigNode(2, 2, {pub1, pub2}));
            utxo.decompiled = UniValue(UniValue::VOBJ);
            utxo.decompiled.pushKV("actions", actions);

            const ContractDisplayInfo info = SmartContractWidget::describeContractForDisplay(
                utxo, 1000, 1776000000, true, 2, BitcoinUnits::PIV);
            QCOMPARE(info.typeLabel, QStringLiteral("2-Factor Authentication (2FA) Wallet"));
            QCOMPARE(info.statusText, QStringLiteral("Ready"));
        }
    }

    // 7. SmartContractWidget Build & Run tab widget wiring in Dark & Light themes
    if (qobject_cast<QApplication*>(QCoreApplication::instance())) {
        for (bool isLight : {false, true}) {
            setTheme(isLight);
            SmartContractWidget scw(nullptr);

            QLineEdit* noteEdit = scw.findChild<QLineEdit*>(QStringLiteral("lineEditContractNote"));
            QVERIFY(noteEdit != nullptr);
            noteEdit->setText(QStringLiteral("Studio Rent Deposit"));

            QFrame* summaryCard = scw.findChild<QFrame*>(QStringLiteral("scSummaryCard"));
            QVERIFY(summaryCard != nullptr);
            bool foundSummaryHeadline = false;
            for (QLabel* lbl : summaryCard->findChildren<QLabel*>()) {
                if (lbl->text().contains(QStringLiteral("Studio Rent Deposit"))) {
                    foundSummaryHeadline = true;
                    QVERIFY(lbl->text().contains(QChar(0x2022)));
                    assertNoMojibake(lbl->text());
                }
            }
            QVERIFY(foundSummaryHeadline);

            QPushButton* editNoteBtn = scw.findChild<QPushButton*>(QStringLiteral("btnEditRunNote"));
            QVERIFY(editNoteBtn != nullptr);
            QVERIFY(!editNoteBtn->isEnabled());

            QListWidget* list = scw.findChild<QListWidget*>(QStringLiteral("listContracts"));
            QVERIFY(list != nullptr);
            QCOMPARE(list->property("scLightTheme").toBool(), isLight);

            QComboBox* legacyCombo = scw.findChild<QComboBox*>(QStringLiteral("comboContracts"));
            QVERIFY(legacyCombo != nullptr);
            QVERIFY(legacyCombo->isHidden());

            QFrame* frameUtxo = scw.findChild<QFrame*>(QStringLiteral("frameUtxoInfo"));
            QVERIFY(frameUtxo != nullptr);
            QWidget* runTechContainer = frameUtxo->parentWidget();
            QVERIFY(runTechContainer != nullptr);
            QVERIFY(runTechContainer->isHidden());

            QPushButton* btnToggleRunTech = nullptr;
            for (QPushButton* btn : scw.findChildren<QPushButton*>()) {
                if (btn->text().contains(QStringLiteral("Technical Details"))) {
                    btnToggleRunTech = btn;
                    break;
                }
            }
            QVERIFY(btnToggleRunTech != nullptr);
            btnToggleRunTech->click();
            QVERIFY(!runTechContainer->isHidden());
            btnToggleRunTech->click();
            QVERIFY(runTechContainer->isHidden());
        }
    }
}

void URITests::silentPaymentsAndSqliteUiTests()
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return;
    }

    SelectParams(CBaseChainParams::MAIN);

    struct ThemeGuard {
        bool prevLight;
        explicit ThemeGuard(bool prev) : prevLight(prev) {}
        ~ThemeGuard() { setTheme(prevLight); }
    } themeGuard(isLightTheme());

    for (bool isLight : {false, true}) {
        setTheme(isLight);

        // 1. ReceiveWidget BIP-352 Silent Payment mode toggle & controls in Dark & Light themes
        ReceiveWidget rw(nullptr);
        QPushButton* btnStd = rw.findChild<QPushButton*>(QStringLiteral("btnReceiveModeStandard"));
        QPushButton* btnSp = rw.findChild<QPushButton*>(QStringLiteral("btnReceiveModeSilent"));
        QFrame* reqCard = rw.findChild<QFrame*>(QStringLiteral("receiveRequestCard"));
        QFrame* spCard = rw.findChild<QFrame*>(QStringLiteral("receiveSilentCard"));
        QPushButton* btnScanSp = rw.findChild<QPushButton*>(QStringLiteral("btnScanSilentPayments"));
        QVERIFY(btnStd != nullptr);
        QVERIFY(btnSp != nullptr);
        QVERIFY(reqCard != nullptr);
        QVERIFY(spCard != nullptr);
        QVERIFY(btnScanSp != nullptr);
        QVERIFY(btnStd->isChecked());
        QVERIFY(!btnSp->isChecked());
        QVERIFY(!reqCard->isHidden());
        QVERIFY(spCard->isHidden());

        btnSp->click();
        QVERIFY(!btnStd->isChecked());
        QVERIFY(btnSp->isChecked());
        QVERIFY(reqCard->isHidden());
        QVERIFY(!spCard->isHidden());

        for (QLabel* lbl : spCard->findChildren<QLabel*>()) {
            assertNoMojibake(lbl->text());
        }

        btnStd->click();
        QVERIFY(btnStd->isChecked());
        QVERIFY(!btnSp->isChecked());
        QVERIFY(!reqCard->isHidden());
        QVERIFY(spCard->isHidden());

        // 2. SettingsWalletRepairWidget SQLite3 backend status & migration button in Dark & Light themes
        SettingsWalletRepairWidget repair(nullptr);
        QLabel* dbBadge = repair.findChild<QLabel*>(QStringLiteral("dbBackendBadge"));
        QPushButton* btnMigrate = repair.findChild<QPushButton*>(QStringLiteral("btnMigrateSqlite"));
        QVERIFY(dbBadge != nullptr);
        QVERIFY(btnMigrate != nullptr);
        QVERIFY(!dbBadge->text().isEmpty());
        assertNoMojibake(dbBadge->text());
        assertNoMojibake(btnMigrate->text());

        // 3. SendMultiRow ktsp1q placeholder hint
        SendWidget sendW(nullptr);
        SendMultiRow row(&sendW);
        QLineEdit* addrEdit = nullptr;
        for (QLineEdit* edit : row.findChildren<QLineEdit*>()) {
            if (edit->placeholderText().contains(QStringLiteral("ktsp1q"))) {
                addrEdit = edit;
                break;
            }
        }
        QVERIFY(addrEdit != nullptr);
    }
}

void URITests::pruningSnapshotDescriptorSignerUiTests()
{
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return;
    }

    SelectParams(CBaseChainParams::MAIN);

    struct EnvStateGuard {
        bool prevLight;
        bool prevPruneMode;
        uint64_t prevPruneTarget;
        bool hadPruneArg;
        std::string prevPruneArg;
        bool hadSignerArg;
        std::string prevSignerArg;
        struct SavedSetting {
            QString key;
            bool present;
            QVariant value;
        };
        QList<SavedSetting> savedSettings;

        explicit EnvStateGuard()
            : prevLight(isLightTheme()),
              prevPruneMode(fPruneMode),
              prevPruneTarget(nPruneTarget),
              hadPruneArg(mapArgs.count("-prune") > 0),
              prevPruneArg(hadPruneArg ? mapArgs["-prune"] : std::string()),
              hadSignerArg(mapArgs.count("-signer") > 0),
              prevSignerArg(hadSignerArg ? mapArgs["-signer"] : std::string())
        {
            QSettings s;
            for (const QString& key : {QStringLiteral("bPrune"),
                                       QStringLiteral("nPruneSize"),
                                       QStringLiteral("strExternalSigner"),
                                       QStringLiteral("fRestartRequired")}) {
                savedSettings.append({key, s.contains(key), s.value(key)});
            }
        }

        ~EnvStateGuard()
        {
            setTheme(prevLight);
            fPruneMode = prevPruneMode;
            nPruneTarget = prevPruneTarget;
            if (hadPruneArg) mapArgs["-prune"] = prevPruneArg;
            else mapArgs.erase("-prune");
            if (hadSignerArg) mapArgs["-signer"] = prevSignerArg;
            else mapArgs.erase("-signer");

            QSettings s;
            for (const auto& entry : savedSettings) {
                if (entry.present) s.setValue(entry.key, entry.value);
                else s.remove(entry.key);
            }
        }
    } guard;

    // 1. Dark & Light UI tests across Main Options, Wallet Repair, Node Info, Wallet Options
    for (bool isLight : {false, true}) {
        setTheme(isLight);

        // 1a. SettingsMainOptionsWidget Pruning card
        SettingsMainOptionsWidget mainOpts(nullptr);
        QCheckBox* chkPrune = mainOpts.findChild<QCheckBox*>(QStringLiteral("checkBoxPrune"));
        QSpinBox* spinPrune = mainOpts.findChild<QSpinBox*>(QStringLiteral("spinBoxPruneSize"));
        QVERIFY(chkPrune != nullptr);
        QVERIFY(spinPrune != nullptr);
        QCOMPARE(spinPrune->minimum(), static_cast<int>(MIN_DISK_SPACE_FOR_BLOCK_FILES / 1024 / 1024));
        const bool initialChecked = chkPrune->isChecked();
        QCOMPARE(spinPrune->isEnabled(), initialChecked);
        chkPrune->setChecked(!initialChecked);
        QCOMPARE(spinPrune->isEnabled(), !initialChecked);
        for (QLabel* lbl : mainOpts.findChildren<QLabel*>()) {
            assertNoMojibake(lbl->text());
        }

        // 1b. SettingsWalletRepairWidget Pruning & AssumeUTXO Snapshot card
        fPruneMode = false;
        nPruneTarget = 0;
        SettingsWalletRepairWidget repair(nullptr);
        QLabel* pruneStatus = repair.findChild<QLabel*>(QStringLiteral("pruneSnapshotStatus"));
        QPushButton* btnPrune = repair.findChild<QPushButton*>(QStringLiteral("btnPruneNow"));
        QPushButton* btnDump = repair.findChild<QPushButton*>(QStringLiteral("btnDumpSnapshot"));
        QPushButton* btnVerify = repair.findChild<QPushButton*>(QStringLiteral("btnVerifyLoadSnapshot"));
        QVERIFY(pruneStatus != nullptr);
        QVERIFY(btnPrune != nullptr);
        QVERIFY(btnDump != nullptr);
        QVERIFY(btnVerify != nullptr);
        QVERIFY(!btnPrune->isEnabled());
        QVERIFY(pruneStatus->text().contains(QStringLiteral("Disabled")));

        fPruneMode = true;
        nPruneTarget = 1200ULL * 1024ULL * 1024ULL;
        repair.updateSafetyBanner();
        QVERIFY(btnPrune->isEnabled());
        QVERIFY(pruneStatus->text().contains(QStringLiteral("Enabled")));
        for (QLabel* lbl : repair.findChildren<QLabel*>()) {
            assertNoMojibake(lbl->text());
        }
        fPruneMode = false;
        nPruneTarget = 0;

        // 1c. SettingsInformationWidget Storage & Pruning status row
        SettingsInformationWidget infoW(nullptr);
        QLabel* infoPruneLbl = infoW.findChild<QLabel*>(QStringLiteral("labelInfoPruning"));
        QVERIFY(infoPruneLbl != nullptr);
        QVERIFY(!infoPruneLbl->text().isEmpty());
        assertNoMojibake(infoPruneLbl->text());

        // 1d. SettingsWalletOptionsWidget Descriptors & HWI Hardware Signer card
        SettingsWalletOptionsWidget walletOpts(nullptr);
        QLabel* descStatus = walletOpts.findChild<QLabel*>(QStringLiteral("labelWalletDescriptorStatus"));
        QLineEdit* signerEdit = walletOpts.findChild<QLineEdit*>(QStringLiteral("lineEditExternalSigner"));
        QPushButton* btnDetect = walletOpts.findChild<QPushButton*>(QStringLiteral("btnDetectSigners"));
        QPushButton* btnView = walletOpts.findChild<QPushButton*>(QStringLiteral("btnViewDescriptors"));
        QPushButton* btnImport = walletOpts.findChild<QPushButton*>(QStringLiteral("btnImportDescriptor"));
        QVERIFY(descStatus != nullptr);
        QVERIFY(signerEdit != nullptr);
        QVERIFY(btnDetect != nullptr);
        QVERIFY(btnView != nullptr);
        QVERIFY(btnImport != nullptr);
        for (QLabel* lbl : walletOpts.findChildren<QLabel*>()) {
            assertNoMojibake(lbl->text());
        }
    }

    // 2. OptionsModel Prune / PruneSize / ExternalSignerPath validation
    {
        OptionsModel opts;
        const QModelIndex idxPrune = opts.index(OptionsModel::Prune);
        const QModelIndex idxPruneSize = opts.index(OptionsModel::PruneSize);
        const QModelIndex idxSigner = opts.index(OptionsModel::ExternalSignerPath);

        QVERIFY(opts.setData(idxPrune, true, Qt::EditRole));
        QCOMPARE(opts.data(idxPrune, Qt::EditRole).toBool(), true);

        // Values below 550 MiB must clamp to MIN_DISK_SPACE_FOR_BLOCK_FILES / 1024 / 1024
        QVERIFY(opts.setData(idxPruneSize, 100, Qt::EditRole));
        QCOMPARE(opts.data(idxPruneSize, Qt::EditRole).toInt(), 550);
        QVERIFY(opts.setData(idxPruneSize, 2500, Qt::EditRole));
        QCOMPARE(opts.data(idxPruneSize, Qt::EditRole).toInt(), 2500);

        // Unclosed quote must be rejected cleanly by ExternalSigner::ParseCommandArgv
        QVERIFY(!opts.setData(idxSigner, QStringLiteral("\"hwi --bad"), Qt::EditRole));
        QVERIFY(opts.setData(idxSigner, QStringLiteral("/usr/bin/hwi"), Qt::EditRole));
        QCOMPARE(opts.data(idxSigner, Qt::EditRole).toString(), QStringLiteral("/usr/bin/hwi"));
    }

    // 3. WalletModel public-only descriptor listing & import verification
    {
        RandomInit();
        ECC_Start();
        ECCVerifyHandle verifyHandle;
        CWallet descWallet;
        {
            LOCK(descWallet.cs_wallet);
            descWallet.SetWalletFlag(WALLET_FLAG_DESCRIPTORS);
            descWallet.SetWalletFlag(WALLET_FLAG_DISABLE_PRIVATE_KEYS);
        }
        OptionsModel opts;
        WalletModel wmodel(&descWallet, &opts);
        QVERIFY(wmodel.isDescriptorWallet());
        QVERIFY(wmodel.isPrivateKeysDisabled());

        CKey testKey;
        testKey.MakeNewKey(true);
        const std::string pubHex = HexStr(testKey.GetPubKey());
        const QString descWithoutPriv = QString::fromStdString(AddDescriptorChecksum(strprintf("wpkh(%s)", pubHex)));

        QStringList warnings;
        QString errOut;
        QVERIFY(wmodel.importDescriptor(descWithoutPriv, /*active=*/false, /*internal=*/false, 0, 0, QStringLiteral("DescWatchTest"), warnings, errOut));
        QCOMPARE(wmodel.getDescriptorCount(), 1);

        QList<WalletModel::DescriptorInfo> descs;
        QVERIFY(wmodel.listPublicDescriptors(descs, errOut));
        QCOMPARE(descs.size(), 1);
        QVERIFY(descs[0].desc.contains(QChar('#')));
        QVERIFY(!descs[0].desc.contains(QStringLiteral("xprv")));
        QCOMPARE(descs[0].desc, descWithoutPriv);
        ECC_Stop();
    }
}
