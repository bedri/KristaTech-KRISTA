// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/test/sharedmnsessiontests.h"

#include "base58.h"
#include "chainparams.h"
#include "core_io.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmn.h"
#include "key.h"
#include "netbase.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "qt/kristatech/kristatechgui.h"
#include "qt/kristatech/masternodeswidget.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/sharedmncontroller.h"
#include "qt/kristatech/sharedmnofferswidget.h"
#include "qt/kristatech/sharedmnsession.h"
#include "qt/kristatech/sharedmnwizarddialog.h"
#include "qt/networkstyle.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "streams.h"
#include "utilstrencodings.h"
#include "version.h"

#include <univalue.h>

#include <cmath>

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>

#include <memory>

namespace {

SharedMNSession MakeSampleSession()
{
    SharedMNSession s;
    s.version = SharedMNSession::SESSION_VERSION;
    s.network = SharedMNSession::activeChainNetworkId();
    s.sessionId = QStringLiteral("0123456789abcdef0123456789abcdef");
    s.role = SharedMNRole::Coordinator;
    s.stage = SharedMNStage::Setup;
    s.csvLock = 43200;
    s.adminM = 2;
    s.collateralSat = 4200LL * COIN;
    s.refundFeeSat = 100000;
    s.totalSlots = 2;
    s.slotSharesBps = {5000, 5000};
    s.myPubKey = QStringLiteral("0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798");
    s.myPayoutAddress = QStringLiteral("kt1qalicepayoutaddress0000000000000000000000");

    SharedMNParticipantEntry p1;
    p1.pubkey = s.myPubKey;
    p1.payoutAddress = s.myPayoutAddress;
    p1.shareBps = 5000;
    p1.fundingTxid = QString(64, QLatin1Char('1'));
    p1.fundingVout = 0;
    p1.fundingAmountSat = 2101LL * COIN;
    p1.changeAddress = QStringLiteral("kt1qalicechange0000000000000000000000000");
    p1.changeAmountSat = 99950000; // 0.9995 KRISTA

    SharedMNParticipantEntry p2;
    p2.pubkey = QStringLiteral("02c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5");
    p2.payoutAddress = QStringLiteral("kt1qbobpayoutaddress000000000000000000000000");
    p2.shareBps = 5000;
    p2.fundingTxid = QString(64, QLatin1Char('2'));
    p2.fundingVout = 1;
    p2.fundingAmountSat = 2105LL * COIN;
    p2.changeAddress = QStringLiteral("kt1qbobchange000000000000000000000000000");
    p2.changeAmountSat = 499950000; // 4.9995 KRISTA

    s.participants = {p1, p2};
    s.vault.taprootAddress = QStringLiteral("kt1pvaulttaprootaddress0000000000000000000000");
    s.vault.ownerPubKey = QStringLiteral("02") + QString(64, QLatin1Char('a'));
    s.vault.merkleRoot = QString(64, QLatin1Char('b'));
    s.vault.musig2PubKeys = {p1.pubkey, p2.pubkey};
    s.vault.verifiedLocally = true;
    return s;
}

QString EncodeRawObjAsPackage(const QJsonObject& obj)
{
    const QByteArray rawJson = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    const QByteArray sum = QCryptographicHash::hash(rawJson, QCryptographicHash::Sha256).left(8).toHex();
    return QString::fromLatin1(SharedMNSession::PACKAGE_PREFIX) +
           QString::fromLatin1(rawJson.toBase64()) +
           QStringLiteral(":") +
           QString::fromLatin1(sum);
}

UniValue BuildSampleDecodedPsbt(const SharedMNSession& s,
                                qint64 vaultOutSat,
                                qint64 aliceChangeSat,
                                qint64 bobChangeSat,
                                const QString& extraAddr = QString(),
                                qint64 extraSat = 0)
{
    UniValue decoded(UniValue::VOBJ);
    UniValue txObj(UniValue::VOBJ);

    UniValue vin(UniValue::VARR);
    UniValue psbtIns(UniValue::VARR);
    for (const SharedMNParticipantEntry& p : s.participants) {
        UniValue inObj(UniValue::VOBJ);
        inObj.pushKV("txid", p.fundingTxid.toStdString());
        inObj.pushKV("vout", p.fundingVout);
        vin.push_back(inObj);

        UniValue pIn(UniValue::VOBJ);
        UniValue wu(UniValue::VOBJ);
        wu.push_back(Pair("amount", SharedMNController::amountValueFromSat(p.fundingAmountSat)));
        pIn.pushKV("witness_utxo", wu);
        psbtIns.push_back(pIn);
    }
    txObj.pushKV("vin", vin);

    auto makeVout = [](const QString& addr, qint64 sat, int n) {
        UniValue o(UniValue::VOBJ);
        o.push_back(Pair("value", SharedMNController::amountValueFromSat(sat)));
        o.pushKV("n", n);
        UniValue spk(UniValue::VOBJ);
        UniValue addrs(UniValue::VARR);
        addrs.push_back(addr.toStdString());
        spk.pushKV("addresses", addrs);
        o.pushKV("scriptPubKey", spk);
        return o;
    };

    UniValue vout(UniValue::VARR);
    int nIdx = 0;
    vout.push_back(makeVout(s.vault.taprootAddress, vaultOutSat, nIdx++));
    vout.push_back(makeVout(s.participants[0].changeAddress, aliceChangeSat, nIdx++));
    vout.push_back(makeVout(s.participants[1].changeAddress, bobChangeSat, nIdx++));
    if (!extraAddr.isEmpty() && extraSat > 0) {
        vout.push_back(makeVout(extraAddr, extraSat, nIdx++));
    }
    txObj.pushKV("vout", vout);

    decoded.pushKV("tx", txObj);
    decoded.pushKV("inputs", psbtIns);
    return decoded;
}

} // namespace

void SharedMNSessionTests::packageCodecAndValidationTests()
{
    SelectParams(CBaseChainParams::MAIN);
    const SharedMNSession orig = MakeSampleSession();
    QString err;
    const QString pkg = orig.encodePackage(&err);
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(pkg.startsWith(QStringLiteral("KTSM1:")));

    // Line-wrapped copy/paste round-trip must decode cleanly and clear verifiedLocally
    QString wrapped = pkg.left(40) + QStringLiteral("\n  ") + pkg.mid(40, 40) + QStringLiteral("\r\n") + pkg.mid(80);
    SharedMNSession decoded;
    QVERIFY2(SharedMNSession::decodePackage(wrapped, QStringLiteral("main"), decoded, err), qPrintable(err));
    QCOMPARE(decoded.sessionId, orig.sessionId);
    QCOMPARE(decoded.csvLock, orig.csvLock);
    QCOMPARE(decoded.adminM, orig.adminM);
    QCOMPARE(decoded.collateralSat, orig.collateralSat);
    QCOMPARE(decoded.participants.size(), 2);
    QCOMPARE(decoded.vault.taprootAddress, orig.vault.taprootAddress);
    QVERIFY(!decoded.vault.verifiedLocally); // Remote vault must never be pre-trusted

    // Wrong network rejection
    QVERIFY(!SharedMNSession::decodePackage(pkg, QStringLiteral("regtest"), decoded, err));
    QVERIFY(err.contains(QStringLiteral("Network mismatch")));

    // Checksum tamper rejection
    QString tampered = pkg;
    const QChar last = tampered.at(tampered.size() - 1);
    tampered[tampered.size() - 1] = (last == QLatin1Char('a')) ? QLatin1Char('b') : QLatin1Char('a');
    QVERIFY(!SharedMNSession::decodePackage(tampered, QStringLiteral("main"), decoded, err));
    QVERIFY(err.contains(QStringLiteral("checksum"), Qt::CaseInsensitive));

    // Missing required field / unsupported version
    QJsonObject badVer = orig.toPackageJson();
    badVer.insert(QStringLiteral("version"), 99);
    QVERIFY(!SharedMNSession::decodePackage(EncodeRawObjAsPackage(badVer), QStringLiteral("main"), decoded, err));
}

void SharedMNSessionTests::secretInjectionRejectionTests()
{
    SelectParams(CBaseChainParams::MAIN);
    const SharedMNSession base = MakeSampleSession();
    SharedMNSession decoded;
    QString err;

    const QStringList secretKeys = {
        QStringLiteral("privkey"),
        QStringLiteral("wif"),
        QStringLiteral("secNonce"),
        QStringLiteral("nonceHandle"),
        QStringLiteral("opBlsSecret"),
        QStringLiteral("seedPhrase"),
    };
    for (const QString& key : secretKeys) {
        QJsonObject obj = base.toPackageJson();
        obj.insert(key, QStringLiteral("should_never_be_allowed"));
        QVERIFY(!SharedMNSession::decodePackage(EncodeRawObjAsPackage(obj), QStringLiteral("main"), decoded, err));
        QVERIFY2(err.contains(QStringLiteral("secret/forbidden"), Qt::CaseInsensitive), qPrintable(err));
    }

    // Nested unknown / injected key inside protx object must also fail
    QJsonObject nested = base.toPackageJson();
    QJsonObject pto = nested.value(QStringLiteral("protx")).toObject();
    pto.insert(QStringLiteral("unexpectedField"), QStringLiteral("abc"));
    nested.insert(QStringLiteral("protx"), pto);
    QVERIFY(!SharedMNSession::decodePackage(EncodeRawObjAsPackage(nested), QStringLiteral("main"), decoded, err));
}

void SharedMNSessionTests::mergeAndReplayProtectionTests()
{
    SelectParams(CBaseChainParams::MAIN);
    SharedMNSession coord = MakeSampleSession();
    coord.protx.keyPathMsgHash = QString(64, QLatin1Char('c'));
    coord.coopExit.keyPathMsgHash = QString(64, QLatin1Char('d'));
    coord.activeNonceHandle = QStringLiteral("sn_ram_only_handle");
    coord.activeNonceContext = QStringLiteral("protx:") + coord.protx.keyPathMsgHash;

    // 1. Mismatched sessionId must be rejected
    SharedMNSession other = coord;
    other.sessionId = QStringLiteral("ffffffffffffffffffffffffffffffff");
    QString err;
    QVERIFY(!coord.mergeIncomingPackage(other, err));

    // 2. PartialSig for a different ProRegTx keyPathMsgHash must be rejected (replay guard)
    SharedMNSession replayProtx = coord;
    replayProtx.protx.keyPathMsgHash = QString(64, QLatin1Char('e'));
    replayProtx.protxPartialSigs.insert(coord.participants[1].pubkey, QString(64, QLatin1Char('1')));
    // Because keyPathMsgHash changed in replayProtx, merge accepts the NEW msgHash, OR verify stale sig guard:
    // Test opposite order: incoming has a partialSig bound to a DIFFERENT keyPathMsgHash while draft has NONE
    SharedMNSession staleSig = coord;
    staleSig.protx.keyPathMsgHash.clear();
    staleSig.protxPartialSigs.insert(coord.participants[1].pubkey, QString(64, QLatin1Char('1')));
    QVERIFY(!coord.mergeIncomingPackage(staleSig, err));
    QVERIFY(err.contains(QStringLiteral("keyPathMsgHash")));

    // 3. Matching keyPathMsgHash partialSigs merge cleanly without touching coopExit maps
    SharedMNSession validCoop = MakeSampleSession();
    validCoop.coopExit.keyPathMsgHash = coord.coopExit.keyPathMsgHash;
    validCoop.coopExit.txHex = QStringLiteral("02000000");
    validCoop.coopPubNonces.insert(coord.participants[1].pubkey, QString(132, QLatin1Char('2')));
    validCoop.coopPartialSigs.insert(coord.participants[1].pubkey, QString(64, QLatin1Char('3')));
    QVERIFY2(coord.mergeIncomingPackage(validCoop, err), qPrintable(err));
    QVERIFY(coord.protxPartialSigs.isEmpty());
    QCOMPARE(coord.coopPartialSigs.value(coord.participants[1].pubkey), QString(64, QLatin1Char('3')));
}

void SharedMNSessionTests::sessionStorePersistenceTests()
{
    SelectParams(CBaseChainParams::MAIN);
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNSession s = MakeSampleSession();
    s.colTxid = QString(64, QLatin1Char('9'));
    s.colVout = 0;
    s.protx.proTxHash = QString(64, QLatin1Char('8'));
    s.activeNonceHandle = QStringLiteral("sn_secret_never_write_to_disk");
    s.activeNonceContext = QStringLiteral("protx:test");

    QString err;
    QVERIFY2(SharedMNSessionStore::saveSession(s, err), qPrintable(err));

    // Verify RAM-only handle was NEVER written to the JSON file on disk
    QFile rawFile(QDir(tmpDir.path()).filePath(s.sessionId + QStringLiteral(".json")));
    QVERIFY(rawFile.open(QIODevice::ReadOnly));
    const QByteArray diskBytes = rawFile.readAll();
    QVERIFY(!diskBytes.contains("sn_secret_never_write_to_disk"));
    QVERIFY(!diskBytes.contains("activeNonceHandle"));

    SharedMNSession loaded;
    QVERIFY2(SharedMNSessionStore::loadSession(s.sessionId, QStringLiteral("main"), loaded, err), qPrintable(err));
    QCOMPARE(loaded.sessionId, s.sessionId);
    QVERIFY(loaded.activeNonceHandle.isEmpty());
    QVERIFY(loaded.vault.verifiedLocally);

    QVERIFY(SharedMNSessionStore::findByCollateral(s.colTxid, 0, QStringLiteral("main"), loaded));
    QVERIFY(SharedMNSessionStore::findByProTxHash(s.protx.proTxHash, QStringLiteral("main"), loaded));
    QCOMPARE(SharedMNSessionStore::listSessions(QStringLiteral("main")).size(), 1);
    QVERIFY(SharedMNSessionStore::removeSession(s.sessionId));
    QCOMPARE(SharedMNSessionStore::listSessions(QStringLiteral("main")).size(), 0);

    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::psbtAuditSafetyTests()
{
    SelectParams(CBaseChainParams::MAIN);
    SharedMNSession s = MakeSampleSession();
    QString summary, err;

    // 1. Valid balanced PSBT (collateral 4200, Alice in 2101 -> out 0.9995, Bob in 2105 -> out 4.9995, fee 0.001)
    const UniValue validPsbt = BuildSampleDecodedPsbt(s, 4200LL * COIN, 99950000, 499950000);
    QVERIFY2(SharedMNController::auditFundingPsbt(validPsbt, s, s.myPubKey, summary, err), qPrintable(err));
    QVERIFY(summary.contains(s.vault.taprootAddress));

    // 2. Reject unknown attacker output
    const UniValue thiefPsbt = BuildSampleDecodedPsbt(
        s, 4200LL * COIN, 49950000, 499950000, QStringLiteral("kt1qattacker00000000000000000000000000000"), 50000000);
    QVERIFY(!SharedMNController::auditFundingPsbt(thiefPsbt, s, s.myPubKey, summary, err));
    QVERIFY(err.contains(QStringLiteral("Unknown output")));

    // 3. Reject wrong vault amount
    const UniValue shortVault = BuildSampleDecodedPsbt(s, 4199LL * COIN, 99950000, 499950000);
    QVERIFY(!SharedMNController::auditFundingPsbt(shortVault, s, s.myPubKey, summary, err));

    // 4. Reject siphon via inflated fee / missing Alice change
    const UniValue hugeFeePsbt = BuildSampleDecodedPsbt(s, 4200LL * COIN, 10000000, 499950000);
    QVERIFY(!SharedMNController::auditFundingPsbt(hugeFeePsbt, s, s.myPubKey, summary, err));

    // 5. Reject duplicate vin outpoint in PSBT
    {
        const UniValue basePsbt = BuildSampleDecodedPsbt(s, 4200LL * COIN, 99950000, 499950000);
        const UniValue& txObj = find_value(basePsbt, "tx");
        UniValue vinArr = find_value(txObj, "vin");
        UniValue psbtIns = find_value(basePsbt, "inputs");
        vinArr.push_back(vinArr[0]);
        psbtIns.push_back(psbtIns[0]);

        UniValue dupTx(UniValue::VOBJ);
        dupTx.pushKV("vin", vinArr);
        dupTx.pushKV("vout", find_value(txObj, "vout"));
        UniValue dupVin(UniValue::VOBJ);
        dupVin.pushKV("tx", dupTx);
        dupVin.pushKV("inputs", psbtIns);
        QVERIFY(!SharedMNController::auditFundingPsbt(dupVin, s, s.myPubKey, summary, err));
        QVERIFY(err.contains(QStringLiteral("Duplicate input")));
    }

    // 6. Reject unauthorized extra vin input in PSBT
    {
        const UniValue basePsbt = BuildSampleDecodedPsbt(s, 4200LL * COIN, 99950000, 499950000);
        const UniValue& txObj = find_value(basePsbt, "tx");
        UniValue vinArr = find_value(txObj, "vin");
        UniValue psbtIns = find_value(basePsbt, "inputs");
        UniValue extraIn(UniValue::VOBJ);
        extraIn.pushKV("txid", QString(64, QLatin1Char('3')).toStdString());
        extraIn.pushKV("vout", 0);
        vinArr.push_back(extraIn);
        UniValue extraPIn(UniValue::VOBJ);
        UniValue wu(UniValue::VOBJ);
        wu.push_back(Pair("amount", SharedMNController::amountValueFromSat(COIN)));
        extraPIn.pushKV("witness_utxo", wu);
        psbtIns.push_back(extraPIn);

        UniValue extraTx(UniValue::VOBJ);
        extraTx.pushKV("vin", vinArr);
        extraTx.pushKV("vout", find_value(txObj, "vout"));
        UniValue extraVin(UniValue::VOBJ);
        extraVin.pushKV("tx", extraTx);
        extraVin.pushKV("inputs", psbtIns);
        QVERIFY(!SharedMNController::auditFundingPsbt(extraVin, s, s.myPubKey, summary, err));
        QVERIFY(err.contains(QStringLiteral("Unauthorized extra input")));
    }

    // 7. Reject inflated other-participant change exceeding declared funding - share
    {
        UniValue inflatedBob = BuildSampleDecodedPsbt(s, 4200LL * COIN, 99950000, 500000001);
        QVERIFY(!SharedMNController::auditFundingPsbt(inflatedBob, s, s.myPubKey, summary, err));
        QVERIFY(err.contains(QStringLiteral("exceeds contribution surplus")));
    }
}

void SharedMNSessionTests::wizardSteps0to2GateAndThemeTests()
{
    SelectParams(CBaseChainParams::MAIN);
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNWizardDialog dlg(nullptr);
    dlg.applyModernTheme(true);
    dlg.applyModernTheme(false);

    // UI regression checks: hidden vertical table headers & escaped button ampersands
    const auto wizTables = dlg.findChildren<QTableWidget*>();
    QCOMPARE(wizTables.size(), 5);
    for (QTableWidget* tbl : wizTables) {
        QVERIFY(!tbl->verticalHeader()->isVisible());
    }
    const auto wizButtons = dlg.findChildren<QPushButton*>();
    QVERIFY(!wizButtons.isEmpty());
    QVector<QPushButton*> presetButtons;
    for (QPushButton* btn : wizButtons) {
        QCOMPARE(btn->cursor().shape(), Qt::PointingHandCursor);
        QString stripped = btn->text();
        stripped.replace(QStringLiteral("&&"), QString());
        QVERIFY2(!stripped.contains(QLatin1Char('&')), qPrintable(btn->text()));
        if (btn->property("smwPreset").toBool()) {
            QVERIFY(btn->isCheckable());
            presetButtons.append(btn);
        }
    }
    QCOMPARE(presetButtons.size(), 4);
    QPushButton* preset5 = nullptr;
    QPushButton* preset2 = nullptr;
    for (QPushButton* pb : presetButtons) {
        const int slots = pb->property("smwPresetSlots").toInt();
        if (slots == 5) preset5 = pb;
        if (slots == 2) preset2 = pb;
    }
    QVERIFY(preset5 != nullptr);
    QVERIFY(preset2 != nullptr);
    QVERIFY(preset5->isChecked());
    QVERIFY(!preset2->isChecked());
    preset2->click();
    QCOMPARE(dlg.session().totalSlots, 2);
    QVERIFY(preset2->isChecked());
    QVERIFY(!preset5->isChecked());

    // Step 0 Coach Bar & collapsible panel checks
    QLabel* coachLbl = dlg.findChild<QLabel*>(QStringLiteral("lblSmwCoachText"));
    QVERIFY(coachLbl != nullptr);
    const QString coachStep0Coord = coachLbl->text();
    QVERIFY(!coachStep0Coord.isEmpty());

    QWidget* advWrap = dlg.findChild<QWidget*>(QStringLiteral("smwAdvParamsWrap"));
    QWidget* manualWrap = dlg.findChild<QWidget*>(QStringLiteral("smwManualAddWrap"));
    QWidget* offerWrap = dlg.findChild<QWidget*>(QStringLiteral("smwOfferBodyWrap"));
    QWidget* techWrap = dlg.findChild<QWidget*>(QStringLiteral("smwVaultTechWrap"));
    QFrame* paramCard = dlg.findChild<QFrame*>(QStringLiteral("smwParamCard"));
    QFrame* coOwnerRulesCard = dlg.findChild<QFrame*>(QStringLiteral("smwCoOwnerRulesCard"));
    QVERIFY(advWrap != nullptr);
    QVERIFY(manualWrap != nullptr);
    QVERIFY(offerWrap != nullptr);
    QVERIFY(techWrap != nullptr);
    QVERIFY(paramCard != nullptr);
    QVERIFY(coOwnerRulesCard != nullptr);
    QVERIFY(advWrap->isHidden());
    QVERIFY(manualWrap->isHidden());
    QVERIFY(offerWrap->isHidden());
    QVERIFY(techWrap->isHidden());
    QVERIFY(!paramCard->isHidden());
    QVERIFY(coOwnerRulesCard->isHidden());

    QPushButton* advBtn = dlg.findChild<QPushButton*>(QStringLiteral("btnSmwAdvParamsToggle"));
    QPushButton* manualBtn = dlg.findChild<QPushButton*>(QStringLiteral("btnSmwManualAddToggle"));
    QPushButton* techBtn = dlg.findChild<QPushButton*>(QStringLiteral("btnSmwVaultTechToggle"));
    QGroupBox* offerGrp = qobject_cast<QGroupBox*>(offerWrap->parentWidget());
    QVERIFY(advBtn != nullptr);
    QVERIFY(manualBtn != nullptr);
    QVERIFY(techBtn != nullptr);
    QVERIFY(offerGrp != nullptr);
    advBtn->click();
    manualBtn->click();
    offerGrp->setChecked(true);
    techBtn->click();
    QVERIFY(!advWrap->isHidden());
    QVERIFY(!manualWrap->isHidden());
    QVERIFY(!offerWrap->isHidden());
    QVERIFY(!techWrap->isHidden());

    // Step 0 gate: empty identity cannot advance
    dlg.navigateToStep(0);
    QCOMPARE(dlg.currentStep(), 0);
    QVERIFY(!dlg.isNextButtonEnabled());

    // Step 1 gate: unverified vault MUST block advancing from Step 1
    SharedMNSession s = MakeSampleSession();
    s.vault.verifiedLocally = false;
    s.psbtBase64 = QStringLiteral("cHNidP8BAHECAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAQAAAAD/////AQAAAAAAAAAA");
    dlg.setSessionForTesting(s, -1);
    QTableWidget* partTbl = nullptr;
    for (QTableWidget* t : wizTables) {
        if (t->columnCount() == 6) {
            partTbl = t;
            break;
        }
    }
    QVERIFY(partTbl != nullptr);
    QCOMPARE(partTbl->rowCount(), 2);
    for (int r = 0; r < partTbl->rowCount(); ++r) {
        QWidget* shareCell = partTbl->cellWidget(r, 3);
        QWidget* delCell = partTbl->cellWidget(r, 5);
        QVERIFY(shareCell != nullptr);
        QVERIFY(delCell != nullptr);
        QDoubleSpinBox* sp = shareCell->findChild<QDoubleSpinBox*>();
        QPushButton* btn = delCell->findChild<QPushButton*>();
        QVERIFY(sp != nullptr);
        QVERIFY(btn != nullptr);
        sp->ensurePolished();
        btn->ensurePolished();
        shareCell->resize(97, 31);
        shareCell->layout()->activate();
        delCell->resize(97, 31);
        delCell->layout()->activate();
        QCOMPARE(sp->width(), 92);
        QCOMPARE(sp->height(), 26);
        QCOMPARE(btn->width(), 90);
        QCOMPARE(btn->height(), 26);
        QVERIFY(shareCell->rect().contains(sp->geometry()));
        QVERIFY(delCell->rect().contains(btn->geometry()));
        QVERIFY(btn->fontMetrics().horizontalAdvance(QStringLiteral("Remove")) <= btn->width() - 14);
        QVERIFY(btn->fontMetrics().horizontalAdvance(QStringLiteral("Kaldır")) <= btn->width() - 14);
        QVERIFY(btn->fontMetrics().height() <= btn->height() - 2);
    }
    dlg.navigateToStep(1);
    QCOMPARE(dlg.currentStep(), 1);
    QVERIFY(!dlg.isVaultVerifiedLocally());
    QVERIFY(!dlg.isNextButtonEnabled());
    const QString coachStep1Unverified = coachLbl->text();
    QVERIFY(!coachStep1Unverified.isEmpty());
    QVERIFY(coachStep1Unverified != coachStep0Coord);

    // Step 1 unlocked once locally verified
    s.vault.verifiedLocally = true;
    dlg.setSessionForTesting(s, -1);
    QVERIFY(dlg.isVaultVerifiedLocally());
    QVERIFY(dlg.isNextButtonEnabled());
    const QString coachStep1Verified = coachLbl->text();
    QVERIFY(!coachStep1Verified.isEmpty());
    QVERIFY(coachStep1Verified != coachStep1Unverified);

    // Step 2 gate: Sign PSBT MUST remain disabled prior to independent auditFundingPsbt pass,
    // and Next stays disabled until 15 confirmations on collateral.
    dlg.navigateToStep(2);
    QCOMPARE(dlg.currentStep(), 2);
    QVERIFY(!dlg.isPsbtAuditPassed());
    QVERIFY(!dlg.isSignPsbtEnabled());
    QVERIFY(!dlg.isNextButtonEnabled());
    const QString coachStep2 = coachLbl->text();
    QVERIFY(!coachStep2.isEmpty());
    QVERIFY(coachStep2 != coachStep1Verified);

    s.colTxid = QString(64, QLatin1Char('9'));
    s.colVout = 0;
    dlg.setSessionForTesting(s, 14);
    QVERIFY(!dlg.isNextButtonEnabled());
    dlg.setSessionForTesting(s, 15);
    QVERIFY(dlg.isNextButtonEnabled());

    // Role switch: Co-Owner hides Coordinator parameters card and reveals read-only rules card
    s.role = SharedMNRole::CoOwner;
    dlg.setSessionForTesting(s, 15);
    dlg.navigateToStep(0);
    QVERIFY(paramCard->isHidden());
    QVERIFY(!coOwnerRulesCard->isHidden());
    const QString coachStep0CoOwner = coachLbl->text();
    QVERIFY(!coachStep0CoOwner.isEmpty());
    QVERIFY(coachStep0CoOwner != coachStep0Coord);

    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::wizardSteps3to4AndCloseGuardTests()
{
    SelectParams(CBaseChainParams::MAIN);
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNWizardDialog dlg(nullptr);
    SharedMNSession s = MakeSampleSession();
    s.colTxid = QString(64, QLatin1Char('9'));
    s.colVout = 0;
    s.protx.txHex = QStringLiteral("0200");
    s.protx.keyPathMsgHash = QString(64, QLatin1Char('c'));

    // Step 3 Round 2 disabled before all N pubNonces + hash-bound activeNonceContext
    s.protxPubNonces.insert(s.participants[0].pubkey, QString(132, QLatin1Char('1')));
    s.activeNonceHandle = QStringLiteral("sn_active_1");
    s.activeNonceContext = QStringLiteral("protx:") + QString(64, QLatin1Char('d')); // mismatched msgHash
    dlg.setSessionForTesting(s, 15);
    dlg.navigateToStep(3);
    QVERIFY(!dlg.isStep3Round2Enabled());

    // Mismatched hash context stays disabled even after all N pubNonces arrive
    s.protxPubNonces.insert(s.participants[1].pubkey, QString(132, QLatin1Char('2')));
    dlg.setSessionForTesting(s, 15);
    QVERIFY(!dlg.isStep3Round2Enabled());

    // Round 2 enabled once all N pubNonces arrive and activeNonceContext matches keyPathMsgHash
    s.activeNonceContext = QStringLiteral("protx:") + s.protx.keyPathMsgHash;
    dlg.setSessionForTesting(s, 15);
    QVERIFY(dlg.isStep3Round2Enabled());

    // Step 4 CTV exit disabled below csvLock (43199 < 43200), enabled at csvLock (43200)
    dlg.navigateToStep(4);
    dlg.setSessionForTesting(s, 43199);
    QVERIFY(!dlg.isStep4CtvExitEnabled());
    dlg.setSessionForTesting(s, 43200);
    QVERIFY(dlg.isStep4CtvExitEnabled());

    // Close guard when activeNonceHandle is present: cancelling confirmation preserves handle and blocks close
    dlg.show();
    QTest::qWait(10);
    QTimer::singleShot(15, []() {
        if (QDialog* activeModal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            activeModal->reject();
        }
    });
    QVERIFY(!dlg.close());
    QVERIFY(dlg.isVisible());
    QCOMPARE(dlg.session().activeNonceHandle, QStringLiteral("sn_active_1"));

    // Accepting confirmation clears activeNonceHandle and closes cleanly
    QTimer::singleShot(15, []() {
        if (QDialog* activeModal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            activeModal->accept();
        }
    });
    QVERIFY(dlg.close());
    QVERIFY(dlg.session().activeNonceHandle.isEmpty());

    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::sharedOffersUiAndMasterNodesScopeTests()
{
    SelectParams(CBaseChainParams::MAIN);
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNOffersWidget widget;
    QFrame* rootContainer = widget.findChild<QFrame*>(QStringLiteral("shmnRootContainer"));
    QVERIFY(rootContainer != nullptr);
    widget.applyModernTheme(true);
    QVERIFY(rootContainer->styleSheet().contains(QStringLiteral("QDialog#shmnModalDialog")));
    QVERIFY(rootContainer->styleSheet().contains(QStringLiteral("QComboBox QAbstractItemView")));
    widget.applyModernTheme(false);
    QVERIFY(rootContainer->styleSheet().contains(QStringLiteral("QDialog#shmnModalDialog")));
    QVERIFY(rootContainer->styleSheet().contains(QStringLiteral("QComboBox QAbstractItemView")));

    // 3 sub-tabs, defaulting to Tab 0 (Open Offers Marketplace)
    QCOMPARE(widget.currentSubTabIndex(), 0);
    QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("btnShmnSubTabOffers")) != nullptr);
    QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("btnShmnSubTabActive")) != nullptr);
    QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("btnShmnSubTabSessions")) != nullptr);
    QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("btnShmnQuickPublish")) != nullptr);

    const auto offerTables = widget.findChildren<QTableWidget*>();
    QCOMPARE(offerTables.size(), 4); // activeShared + incomingJoins + outgoingJoins + localDrafts
    for (QTableWidget* tbl : offerTables) {
        QVERIFY(!tbl->verticalHeader()->isVisible());
    }

    auto makeOfferObj = [](const QString& id, const QString& source, int csvLock, double csvDays, const QString& contact) {
        UniValue o(UniValue::VOBJ);
        o.push_back(Pair("offerId", id.toStdString()));
        o.push_back(Pair("source", source.toStdString()));
        o.push_back(Pair("isMine", false));
        o.push_back(Pair("coordinatorPubKey", QStringLiteral("02").append(QString(64, QLatin1Char('1'))).toStdString()));
        o.push_back(Pair("csvLock", csvLock));
        o.push_back(Pair("csvLockDays", csvDays));
        o.push_back(Pair("adminM", 3));
        o.push_back(Pair("collateralAmountSat", static_cast<int64_t>(4200LL * COIN)));
        o.push_back(Pair("refundFeeSat", static_cast<int64_t>(100000)));
        o.push_back(Pair("totalSlots", 5));
        o.push_back(Pair("openSlots", 4));
        o.push_back(Pair("expiresInSecs", 7200));
        o.push_back(Pair("contact", contact.toStdString()));
        UniValue slots(UniValue::VARR);
        for (int i = 0; i < 5; ++i) {
            UniValue s(UniValue::VOBJ);
            s.push_back(Pair("slot", i));
            s.push_back(Pair("shareBps", 2000));
            s.push_back(Pair("amountSat", static_cast<int64_t>(840LL * COIN)));
            slots.push_back(s);
        }
        o.push_back(Pair("slots", slots));
        return o;
    };

    // Row 0: csvLock = 8640 blocks = 12.0 days (> 7.0d threshold) -> stall warning MUST appear
    // Also inject malicious <a href="..."> HTML in contact to verify Qt::PlainText sanitization
    // Row 1: csvLock = 5040 blocks = 7.0 days (<= 7.0d threshold) -> NO stall warning
    const QString evilHtml = QStringLiteral("<a href=\"https://evil.invalid\">@alice</a>");
    const QString offerAId = QString(64, QLatin1Char('a'));
    UniValue offers(UniValue::VARR);
    offers.push_back(makeOfferObj(offerAId, QStringLiteral("p2p"), 8640, 12.0, evilHtml));
    offers.push_back(makeOfferObj(QString(64, QLatin1Char('b')), QStringLiteral("imported"), 5040, 7.0, QStringLiteral("@bob:matrix")));
    widget.populateOffersFromJson(offers);

    QCOMPARE(widget.openOffersRowCount(), 2);
    QVERIFY(widget.offerRowHasStallWarning(0));
    QVERIFY(!widget.offerRowHasStallWarning(1));
    QVERIFY(widget.offerRowContactIsPlainText(0));
    QCOMPARE(widget.offerRowContactDisplayText(0), evilHtml);

    // Join requests: verify incoming/outgoing counts, Qt::PlainText defense, and 1-click accept into session
    const QString joinInId = QString(64, QLatin1Char('e'));
    const QString joinOutId = QString(64, QLatin1Char('f'));
    const QString joinPartPk = QStringLiteral("02c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5");
    UniValue joins(UniValue::VARR);
    {
        UniValue jIn(UniValue::VOBJ);
        jIn.push_back(Pair("joinId", joinInId.toStdString()));
        jIn.push_back(Pair("offerId", offerAId.toStdString()));
        jIn.push_back(Pair("slotIndex", 1));
        jIn.push_back(Pair("shareBps", 2000));
        jIn.push_back(Pair("slotAmountSat", static_cast<int64_t>(840LL * COIN)));
        jIn.push_back(Pair("fundsAmountSat", static_cast<int64_t>(900LL * COIN)));
        jIn.push_back(Pair("fundsTxid", QString(64, QLatin1Char('7')).toStdString()));
        jIn.push_back(Pair("fundsVout", 0));
        jIn.push_back(Pair("participantPubKey", joinPartPk.toStdString()));
        jIn.push_back(Pair("payoutAddress", "kt1qbobpayoutaddress000000000000000000000000"));
        jIn.push_back(Pair("contact", evilHtml.toStdString()));
        jIn.push_back(Pair("expiresInSecs", 3600));
        jIn.push_back(Pair("isMine", false));
        jIn.push_back(Pair("isForMyOffer", true));
        joins.push_back(jIn);

        UniValue jOut(UniValue::VOBJ);
        jOut.push_back(Pair("joinId", joinOutId.toStdString()));
        jOut.push_back(Pair("offerId", QString(64, QLatin1Char('b')).toStdString()));
        jOut.push_back(Pair("slotIndex", 2));
        jOut.push_back(Pair("shareBps", 2000));
        jOut.push_back(Pair("slotAmountSat", static_cast<int64_t>(840LL * COIN)));
        jOut.push_back(Pair("fundsAmountSat", static_cast<int64_t>(850LL * COIN)));
        jOut.push_back(Pair("participantPubKey", joinPartPk.toStdString()));
        jOut.push_back(Pair("payoutAddress", "kt1qbobpayoutaddress000000000000000000000000"));
        jOut.push_back(Pair("contact", "<b>out</b>"));
        jOut.push_back(Pair("expiresInSecs", 3600));
        jOut.push_back(Pair("isMine", true));
        jOut.push_back(Pair("isForMyOffer", false));
        joins.push_back(jOut);
    }
    widget.populateJoinRequestsFromJson(joins);
    QCOMPARE(widget.incomingJoinRequestsCount(), 1);
    QCOMPARE(widget.outgoingJoinRequestsCount(), 1);
    QVERIFY(widget.joinRequestContactIsPlainText(0, /*incoming=*/true));
    QVERIFY(widget.joinRequestContactIsPlainText(0, /*incoming=*/false));

    // Accept incoming join request creates/updates coordinator session on disk with the verified participant
    QString acceptedSessionId;
    QVERIFY(widget.acceptJoinRequestForTesting(joinInId, &acceptedSessionId));
    QVERIFY(!acceptedSessionId.isEmpty());
    SharedMNSession savedCoord;
    QString loadErr;
    QVERIFY(SharedMNSessionStore::loadSession(acceptedSessionId, QStringLiteral("main"), savedCoord, loadErr));
    QCOMPARE(savedCoord.role, SharedMNRole::Coordinator);
    QCOMPARE(savedCoord.offerId, offerAId);
    QCOMPARE(savedCoord.participants.size(), 1);
    QCOMPARE(savedCoord.participants[0].pubkey, joinPartPk);
    QCOMPARE(savedCoord.participants[0].fundingAmountSat, static_cast<qint64>(900LL * COIN));

    widget.setCurrentSubTab(2);
    QCOMPARE(widget.currentSubTabIndex(), 2);
    widget.setCurrentSubTab(0);

    QLabel* offersBanner = widget.findChild<QLabel*>(QStringLiteral("lblShmnStatusBanner"));
    QVERIFY(offersBanner != nullptr);
    QCOMPARE(offersBanner->textFormat(), Qt::PlainText);

    // SharedMNWizardDialog dynamic banners/labels must force Qt::PlainText for untrusted offerContact payloads
    {
        SharedMNWizardDialog wiz(nullptr);
        SharedMNSession sHtml = MakeSampleSession();
        sHtml.role = SharedMNRole::CoOwner;
        sHtml.offerContact = QStringLiteral("<b>phish</b><a href=\"https://evil.invalid\">click</a>");
        wiz.setSessionForTesting(sHtml, 0);

        QLabel* wizBanner = wiz.findChild<QLabel*>(QStringLiteral("lblSmwBanner"));
        QLabel* wizCoach = wiz.findChild<QLabel*>(QStringLiteral("lblSmwCoachText"));
        QLabel* wizCoRules = wiz.findChild<QLabel*>(QStringLiteral("lblSmwCoOwnerRulesSummary"));
        QLabel* wizVaultSt = wiz.findChild<QLabel*>(QStringLiteral("lblSmwVaultVerifyStatus"));
        QVERIFY(wizBanner != nullptr && wizCoach != nullptr && wizCoRules != nullptr && wizVaultSt != nullptr);
        QCOMPARE(wizBanner->textFormat(), Qt::PlainText);
        QCOMPARE(wizCoach->textFormat(), Qt::PlainText);
        QCOMPARE(wizCoRules->textFormat(), Qt::PlainText);
        QCOMPARE(wizVaultSt->textFormat(), Qt::PlainText);
        QVERIFY(wizCoRules->text().contains(sHtml.offerContact));
    }

    // Active shared MN population check
    UniValue activeList(UniValue::VARR);
    UniValue mnObj(UniValue::VOBJ);
    mnObj.push_back(Pair("proTxHash", QString(64, QLatin1Char('c')).toStdString()));
    mnObj.push_back(Pair("collateralHash", QString(64, QLatin1Char('d')).toStdString()));
    mnObj.push_back(Pair("collateralIndex", 0));
    mnObj.push_back(Pair("shared", true));
    mnObj.push_back(Pair("service", "127.0.0.1:29999"));
    mnObj.push_back(Pair("registeredHeight", 100));
    mnObj.push_back(Pair("PoSeBanHeight", -1));
    mnObj.push_back(Pair("valid", true));
    UniValue payees(UniValue::VARR);
    for (int i = 0; i < 2; ++i) {
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("address", "KRqDemoAddr0000000000000000000000000"));
        p.push_back(Pair("shareBps", 5000));
        payees.push_back(p);
    }
    mnObj.push_back(Pair("payees", payees));
    activeList.push_back(mnObj);
    widget.populateActiveSharedMNsFromJson(activeList);
    QCOMPARE(widget.activeSharedRowCount(), 1);

    // MasterNodesWidget scope switcher toggle (0 -> 2 -> 0) and compact header buttons
    MasterNodesWidget mnWidget(nullptr);
    mnWidget.resize(1280, 760);
    mnWidget.show();
    QTest::qWait(10);

    QPushButton* btnActiveConf = mnWidget.findChild<QPushButton*>(QStringLiteral("btnOpenActiveMNConf"));
    QPushButton* btnRefresh = mnWidget.findChild<QPushButton*>(QStringLiteral("btnRefreshMNs"));
    QVERIFY(btnActiveConf != nullptr);
    QVERIFY(btnRefresh != nullptr);
    QCOMPARE(btnActiveConf->sizePolicy().horizontalPolicy(), QSizePolicy::Maximum);
    QCOMPARE(btnRefresh->sizePolicy().horizontalPolicy(), QSizePolicy::Maximum);
    QVERIFY(btnActiveConf->width() <= btnActiveConf->sizeHint().width() + 24);
    QVERIFY(btnRefresh->width() <= btnRefresh->sizeHint().width() + 24);

    QPushButton* btnShared = mnWidget.findChild<QPushButton*>(QStringLiteral("btnScopeShared"));
    QPushButton* btnMine = mnWidget.findChild<QPushButton*>(QStringLiteral("btnScopeMine"));
    QWidget* embeddedOffers = mnWidget.findChild<QWidget*>(QStringLiteral("sharedOffersWidget"));
    QVERIFY(btnShared != nullptr);
    QVERIFY(btnMine != nullptr);
    QVERIFY(embeddedOffers != nullptr);
    QVERIFY(embeddedOffers->isHidden());

    btnShared->click();
    QVERIFY(btnShared->isChecked());
    QVERIFY(!embeddedOffers->isHidden());

    btnMine->click();
    QVERIFY(btnMine->isChecked());
    QVERIFY(embeddedOffers->isHidden());

    mnWidget.close();
    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::nestedOpaqueDialogOverlayTests()
{
    SelectParams(CBaseChainParams::MAIN);
    std::unique_ptr<const NetworkStyle> netStyle(NetworkStyle::instantiate(QStringLiteral("main")));
    QVERIFY(netStyle != nullptr);

    KRISTATECHGUI gui(netStyle.get());
    gui.show();
    QTest::qWait(10);
    QVERIFY(!gui.isOpaqueOverlayVisible());

    QPointer<QDialog> outer = new QDialog(&gui);
    outer->resize(520, 360);

    bool outerOverlayOk = false;
    bool nestedOverlayOk = false;
    bool nestedZOrderOk = false;
    bool restoredOverlayOk = false;
    bool restoredZOrderOk = false;

    QTimer::singleShot(25, [&]() {
        QLabel* op = gui.findChild<QLabel*>(QStringLiteral("opaqueOverlayBackdrop"), Qt::FindDirectChildrenOnly);
        const auto children1 = gui.children();
        outerOverlayOk = gui.isOpaqueOverlayVisible() && op != nullptr && outer != nullptr &&
                         children1.indexOf(op) >= 0 && children1.indexOf(outer) > children1.indexOf(op);

        QTimer::singleShot(25, [&]() {
            QLabel* innerOp = gui.findChild<QLabel*>(QStringLiteral("opaqueOverlayBackdrop"), Qt::FindDirectChildrenOnly);
            QDialog* inner = nullptr;
            for (QDialog* cand : gui.findChildren<QDialog*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (cand && cand != outer && cand->isVisible()) {
                    inner = cand;
                }
            }
            const auto children2 = gui.children();
            nestedOverlayOk = gui.isOpaqueOverlayVisible();
            nestedZOrderOk = (innerOp != nullptr && outer != nullptr && inner != nullptr &&
                              children2.indexOf(outer) >= 0 &&
                              children2.indexOf(innerOp) > children2.indexOf(outer) &&
                              children2.indexOf(inner) > children2.indexOf(innerOp));
            if (inner) {
                inner->reject();
            }
        });

        showThemedConfirm(
            outer,
            QStringLiteral("Confirm"),
            QStringLiteral("Nested test"),
            QStringLiteral("OK"),
            QStringLiteral("Cancel"),
            true);

        const auto children3 = gui.children();
        restoredOverlayOk = gui.isOpaqueOverlayVisible();
        restoredZOrderOk = (op != nullptr && outer != nullptr && outer->isVisible() &&
                            children3.indexOf(op) >= 0 && children3.indexOf(outer) > children3.indexOf(op));

        if (outer) {
            outer->reject();
        }
    });

    openDialogWithOpaqueBackgroundY(outer, &gui, 5, 7);

    QVERIFY(outerOverlayOk);
    QVERIFY(nestedOverlayOk);
    QVERIFY(nestedZOrderOk);
    QVERIFY(restoredOverlayOk);
    QVERIFY(restoredZOrderOk);
    QVERIFY(!gui.isOpaqueOverlayVisible());

    if (outer) {
        outer->deleteLater();
    }
    gui.prepareForShutdown();
    gui.close();
}

void SharedMNSessionTests::savedSessionFirstOptionSelectAndDeleteTests()
{
    SelectParams(CBaseChainParams::MAIN);
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNSession s1 = MakeSampleSession();
    s1.sessionId = QStringLiteral("aaaa1111222233334444555566667777");
    SharedMNSession s2 = MakeSampleSession();
    s2.sessionId = QStringLiteral("bbbb1111222233334444555566668888");
    QString err;
    QVERIFY2(SharedMNSessionStore::saveSession(s1, err), qPrintable(err));
    QTest::qWait(15);
    QVERIFY2(SharedMNSessionStore::saveSession(s2, err), qPrintable(err));

    SharedMNWizardDialog dlg(nullptr);
    dlg.show();
    QTest::qWait(10);

    QComboBox* combo = dlg.findChild<QComboBox*>(QStringLiteral("savedSessionsCombo"));
    QPushButton* btnDelete = dlg.findChild<QPushButton*>(QStringLiteral("deleteSessionButton"));
    QVERIFY(combo != nullptr);
    QVERIFY(btnDelete != nullptr);
    QCOMPARE(combo->count(), 2);
    QCOMPARE(combo->currentIndex(), 0);
    QVERIFY(btnDelete->isEnabled());

    const QString firstSid = combo->itemData(0).toString();
    const QString secondSid = combo->itemData(1).toString();
    const QString initialDraftSid = dlg.session().sessionId;
    QVERIFY(firstSid == s1.sessionId || firstSid == s2.sessionId);
    QVERIFY(secondSid == s1.sessionId || secondSid == s2.sessionId);
    QVERIFY(firstSid != secondSid);
    QVERIFY(initialDraftSid != firstSid && initialDraftSid != secondSid);

    // Clicking Delete while initial unsaved draft is open must target and delete option #0 (firstSid)
    auto readModalText = [](QDialog* modal) {
        QString out;
        if (!modal) return out;
        for (QLabel* lbl : modal->findChildren<QLabel*>()) {
            out += lbl->text() + QLatin1Char('\n');
        }
        for (QTextEdit* edit : modal->findChildren<QTextEdit*>()) {
            out += edit->toPlainText() + QLatin1Char('\n');
        }
        return out;
    };

    QString confirmTextFirst;
    QTimer::singleShot(15, [&confirmTextFirst, &readModalText]() {
        if (QDialog* activeModal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            confirmTextFirst = readModalText(activeModal);
            activeModal->accept();
        }
    });
    btnDelete->click();

    QVERIFY2(confirmTextFirst.contains(firstSid.left(8)), qPrintable(confirmTextFirst));
    QVERIFY2(!confirmTextFirst.contains(initialDraftSid.left(8)), qPrintable(confirmTextFirst));

    QVector<SharedMNSession> remaining = SharedMNSessionStore::listSessions(QStringLiteral("main"));
    QCOMPARE(remaining.size(), 1);
    QCOMPARE(remaining[0].sessionId, secondSid);
    QCOMPARE(combo->count(), 1);
    QCOMPARE(combo->itemData(0).toString(), secondSid);
    QCOMPARE(dlg.session().sessionId, initialDraftSid);
    QVERIFY(btnDelete->isEnabled());

    // Clicking option #0 in popup (activated signal without index change) must load secondSid
    Q_EMIT combo->activated(0);
    QCOMPARE(dlg.session().sessionId, secondSid);

    // Deleting the now-active session removes it from disk, empties combo, disables Delete, and resets draft
    QString confirmTextSecond;
    QTimer::singleShot(15, [&confirmTextSecond, &readModalText]() {
        if (QDialog* activeModal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            confirmTextSecond = readModalText(activeModal);
            activeModal->accept();
        }
    });
    btnDelete->click();

    QVERIFY2(confirmTextSecond.contains(secondSid.left(8)), qPrintable(confirmTextSecond));
    QVERIFY(SharedMNSessionStore::listSessions(QStringLiteral("main")).isEmpty());
    QCOMPARE(combo->count(), 0);
    QVERIFY(!btnDelete->isEnabled());
    QVERIFY(dlg.session().sessionId != secondSid);

    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::csvTimeBasedCalculationTests()
{
    SelectParams(CBaseChainParams::MAIN);
    const quint32 timeLock15d = CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG | 2531U; // 2531 * 512s / 86400s ≈ 15.0 days
    const double days = SharedMNWizardDialog::csvLockToDays(timeLock15d);
    QVERIFY(std::abs(days - 15.0) < 0.05);

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    SharedMNSessionStore::setOverrideStorageDir(tmpDir.path());

    SharedMNWizardDialog dlg(nullptr);
    SharedMNSession s = MakeSampleSession();
    s.csvLock = timeLock15d;
    s.colTxid = QString(64, QLatin1Char('9'));
    s.colVout = 0;

    // 100 confs is sufficient for block-based 2531 units? No, AND time-based needs elapsedSeconds >= 2531 * 512
    dlg.navigateToStep(4);
    dlg.setSessionForTesting(s, 3000, 3600);
    QVERIFY(!dlg.isStep4CtvExitEnabled());

    dlg.setSessionForTesting(s, 100, 2531LL * 512LL - 1);
    QVERIFY(!dlg.isStep4CtvExitEnabled());

    dlg.setSessionForTesting(s, 100, 2531LL * 512LL);
    QVERIFY(dlg.isStep4CtvExitEnabled());

    SharedMNSessionStore::setOverrideStorageDir(QString());
}

void SharedMNSessionTests::draftSigningVerificationTests()
{
    SelectParams(CBaseChainParams::MAIN);
    struct ScopedEcc {
        std::unique_ptr<ECCVerifyHandle> verifyHandle;
        ScopedEcc()
        {
            ECC_Start();
            verifyHandle.reset(new ECCVerifyHandle());
        }
        ~ScopedEcc()
        {
            verifyHandle.reset();
            ECC_Stop();
        }
    } eccGuard;

    CKey k1, k2, payoutK1, payoutK2, voteKey, feeKey;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    payoutK1.MakeNewKey(true);
    payoutK2.MakeNewKey(true);
    voteKey.MakeNewKey(true);
    feeKey.MakeNewKey(true);

    const std::string addr1 = EncodeDestination(WitnessV0KeyHash(payoutK1.GetPubKey().GetID()));
    const std::string addr2 = EncodeDestination(WitnessV0KeyHash(payoutK2.GetPubKey().GetID()));
    const std::string voteAddr = EncodeDestination(voteKey.GetPubKey().GetID());

    std::vector<sharedmn::SharedMNParticipant> vParts(2);
    vParts[0].controlPubKey = k1.GetPubKey();
    vParts[0].xOnlyPubKey = CXOnlyPubKey(k1.GetPubKey());
    vParts[0].nShareBps = 5000;
    vParts[0].payoutScript = GetScriptForDestination(DecodeDestination(addr1));
    vParts[0].refundScript = vParts[0].payoutScript;

    vParts[1].controlPubKey = k2.GetPubKey();
    vParts[1].xOnlyPubKey = CXOnlyPubKey(k2.GetPubKey());
    vParts[1].nShareBps = 5000;
    vParts[1].payoutScript = GetScriptForDestination(DecodeDestination(addr2));
    vParts[1].refundScript = vParts[1].payoutScript;

    sharedmn::SharedMNVault vault;
    std::string strErr;
    QVERIFY2(sharedmn::DeriveSharedMNVault(
        sharedmn::VaultMode::TRUSTLESS, 43200, 2, 4200LL * COIN, 100000, vParts, vault, strErr),
        strErr.c_str());

    const CPubKey k1Pk = k1.GetPubKey();
    const CPubKey k2Pk = k2.GetPubKey();
    SharedMNSession s = MakeSampleSession();
    s.participants[0].pubkey = QString::fromStdString(HexStr(k1Pk.begin(), k1Pk.end()));
    s.participants[0].payoutAddress = QString::fromStdString(addr1);
    s.participants[1].pubkey = QString::fromStdString(HexStr(k2Pk.begin(), k2Pk.end()));
    s.participants[1].payoutAddress = QString::fromStdString(addr2);
    s.myPubKey = s.participants[0].pubkey;
    s.myPayoutAddress = s.participants[0].payoutAddress;
    s.vault.taprootAddress = QString::fromStdString(vault.taprootAddress);
    s.vault.taprootScriptPubKey = QString::fromStdString(HexStr(vault.taprootScriptPubKey.begin(), vault.taprootScriptPubKey.end()));
    s.vault.ownerPubKey = QString::fromStdString(HexStr(vault.canonicalOwnerPubKey.begin(), vault.canonicalOwnerPubKey.end()));
    s.vault.internalPubKey = QString::fromStdString(HexStr(vault.internalPubKey.begin(), vault.internalPubKey.end()));
    s.vault.outputPubKey = QString::fromStdString(HexStr(vault.outputPubKey.begin(), vault.outputPubKey.end()));
    s.vault.merkleRoot = QString::fromStdString(HexStr(vault.merkleRoot.begin(), vault.merkleRoot.end()));
    s.vault.ctvRefundHash = QString::fromStdString(HexStr(vault.ctvRefundHash.begin(), vault.ctvRefundHash.end()));
    s.vault.leaf1ScriptHex = QString::fromStdString(HexStr(vault.leaf1AdminScript.begin(), vault.leaf1AdminScript.end()));
    s.vault.leaf1ControlBlockHex = QString::fromStdString(HexStr(vault.leaf1ControlBlock.begin(), vault.leaf1ControlBlock.end()));
    s.vault.musig2PubKeys.clear();
    for (const CPubKey& pk : vault.musig2SortedPubKeys) {
        s.vault.musig2PubKeys.append(QString::fromStdString(HexStr(pk.begin(), pk.end())));
    }
    s.vault.verifiedLocally = true;
    s.colTxid = QString(64, QLatin1Char('9'));
    s.colVout = 0;

    CBLSSecretKey opSk, rotOpSk;
    opSk.MakeNewKey();
    rotOpSk.MakeNewKey();
    const CBLSPubKey opPk(opSk);
    const CBLSPubKey rotOpPk(rotOpSk);

    CService svcAddr;
    QVERIFY(Lookup("127.0.0.1:27999", svcAddr, Params().GetDefaultPort(), false));

    const COutPoint colOut(uint256S(s.colTxid.toStdString()), 0);
    const COutPoint feeOut(uint256S(std::string(64, '7')), 0);
    const CScript changeSpk = GetScriptForDestination(feeKey.GetPubKey().GetID());

    // --- 1. PROTX_REG verification tests ---
    dip3::CProRegTx ptxReg;
    ptxReg.nVersion = 3;
    ptxReg.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
    ptxReg.collateralOutpoint = colOut;
    ptxReg.addr = svcAddr;
    ptxReg.pubKeyOwner = vault.canonicalOwnerPubKey;
    ptxReg.blsPubKeyOperator = opPk;
    QVERIFY(ptxReg.blsPoP.SignPoP(opSk));
    ptxReg.keyIDVoting = voteKey.GetPubKey().GetID();
    ptxReg.nOperatorReward = 0;
    ptxReg.vPayees.emplace_back(vParts[0].payoutScript, 5000);
    ptxReg.vPayees.emplace_back(vParts[1].payoutScript, 5000);
    ptxReg.scriptPayout = ptxReg.vPayees[0].scriptPubKey;
    ptxReg.vchSig.resize(64, 0);

    CMutableTransaction mtxReg;
    mtxReg.nVersion = 2;
    mtxReg.vin.emplace_back(feeOut);
    mtxReg.vout.emplace_back(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptxReg));
    mtxReg.vout.emplace_back(COIN / 2, changeSpk);
    const CTransaction txReg(mtxReg);
    const uint256 regInputsHash = dip3::CalcProTxInputsHash(txReg);
    ptxReg.inputsHash = regInputsHash;
    ptxReg.vchSig.clear();
    const uint256 regSignHash = ptxReg.GetSignHash();
    const uint256 regKeyPathHash = dip3::ComputeProTxKeyPathSigHash(regSignHash);

    s.protx.service = QStringLiteral("127.0.0.1:27999");
    s.protx.opBlsPub = QString::fromStdString(HexStr(opPk.begin(), opPk.end()));
    s.protx.opBlsPoP = QString::fromStdString(HexStr(ptxReg.blsPoP.begin(), ptxReg.blsPoP.end()));
    s.protx.voteAddr = QString::fromStdString(voteAddr);
    s.protx.opRewardBps = 0;
    s.protx.txHex = QString::fromStdString(EncodeHexTx(txReg));
    s.protx.inputsHash = QString::fromStdString(regInputsHash.ToString());
    s.protx.signHash = QString::fromStdString(HexStr(regSignHash.begin(), regSignHash.end()));
    s.protx.keyPathMsgHash = QString::fromStdString(HexStr(regKeyPathHash.begin(), regKeyPathHash.end()));

    QString err;
    QVERIFY2(SharedMNController::verifyProRegDraftForSigning(s, err), qPrintable(err));

    {
        SharedMNSession bad = s;
        bad.vault.verifiedLocally = false;
        QVERIFY(!SharedMNController::verifyProRegDraftForSigning(bad, err));
    }
    {
        SharedMNSession bad = s;
        bad.protx.keyPathMsgHash = QString(64, QLatin1Char('f'));
        QVERIFY(!SharedMNController::verifyProRegDraftForSigning(bad, err));
    }
    {
        SharedMNSession bad = s;
        bad.protx.opBlsPub = QString::fromStdString(HexStr(rotOpPk.begin(), rotOpPk.end()));
        QVERIFY(!SharedMNController::verifyProRegDraftForSigning(bad, err));
    }
    {
        // Transaction attempting to spend collateral outpoint must be rejected
        CMutableTransaction badMtx = mtxReg;
        badMtx.vin.emplace_back(colOut);
        SharedMNSession bad = s;
        bad.protx.txHex = QString::fromStdString(EncodeHexTx(CTransaction(badMtx)));
        QVERIFY(!SharedMNController::verifyProRegDraftForSigning(bad, err));
    }

    // --- 2. Cooperative Exit verification tests ---
    CMutableTransaction mtxCoop;
    uint256 coopSigHash;
    QVERIFY2(sharedmn::BuildCoopExitTransaction(vault, colOut, mtxCoop, coopSigHash, strErr), strErr.c_str());
    const CTransaction txCoop(mtxCoop);
    s.coopExit.txHex = QString::fromStdString(EncodeHexTx(txCoop));
    s.coopExit.txid = QString::fromStdString(txCoop.GetHash().ToString());
    s.coopExit.keyPathMsgHash = QString::fromStdString(HexStr(coopSigHash.begin(), coopSigHash.end()));
    s.coopExit.feeSat = 100000;

    QVERIFY2(SharedMNController::verifyCoopExitDraftForSigning(s, err), qPrintable(err));
    {
        SharedMNSession bad = s;
        bad.coopExit.feeSat = 200000;
        QVERIFY(!SharedMNController::verifyCoopExitDraftForSigning(bad, err));
    }
    {
        CMutableTransaction tampered = mtxCoop;
        tampered.vout[0].nValue -= 1000;
        SharedMNSession bad = s;
        bad.coopExit.txHex = QString::fromStdString(EncodeHexTx(CTransaction(tampered)));
        QVERIFY(!SharedMNController::verifyCoopExitDraftForSigning(bad, err));
    }
    {
        SharedMNSession bad = s;
        bad.coopExit.keyPathMsgHash = QString(64, QLatin1Char('e'));
        QVERIFY(!SharedMNController::verifyCoopExitDraftForSigning(bad, err));
    }

    // --- 3. Operator Rotation (PROTX_UPREG Tapscript) verification tests ---
    dip3::CProUpRegTx ptxUp;
    ptxUp.nVersion = 3;
    ptxUp.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
    ptxUp.proTxHash = txReg.GetHash();
    ptxUp.blsPubKeyOperator = rotOpPk;
    QVERIFY(ptxUp.blsPoP.SignPoP(rotOpSk));
    ptxUp.keyIDVoting = voteKey.GetPubKey().GetID();
    ptxUp.vchSig.resize(64, 0);

    CMutableTransaction mtxUp;
    mtxUp.nVersion = 2;
    mtxUp.vin.emplace_back(feeOut);
    mtxUp.vout.emplace_back(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, ptxUp));
    mtxUp.vout.emplace_back(COIN / 2, changeSpk);
    const CTransaction txUp(mtxUp);
    ptxUp.inputsHash = dip3::CalcProTxInputsHash(txUp);
    ptxUp.vchSig.clear();
    const uint256 upSignHash = ptxUp.GetSignHash();
    const uint256 leafHash = ComputeTapLeafHash(0xc0, vault.leaf1AdminScript);
    const uint256 tapMsgHash = dip3::ComputeProTxTapscriptSigHash(leafHash, upSignHash);

    s.protx.proTxHash = QString::fromStdString(txReg.GetHash().ToString());
    s.rotation.proTxHash = s.protx.proTxHash;
    s.rotation.newOpBlsPub = QString::fromStdString(HexStr(rotOpPk.begin(), rotOpPk.end()));
    s.rotation.newOpBlsPoP = QString::fromStdString(HexStr(ptxUp.blsPoP.begin(), ptxUp.blsPoP.end()));
    s.rotation.newVoteAddr = QString::fromStdString(voteAddr);
    s.rotation.txHex = QString::fromStdString(EncodeHexTx(txUp));
    s.rotation.signHash = QString::fromStdString(HexStr(upSignHash.begin(), upSignHash.end()));
    s.rotation.leafHash = QString::fromStdString(HexStr(leafHash.begin(), leafHash.end()));
    s.rotation.tapscriptMsgHash = QString::fromStdString(HexStr(tapMsgHash.begin(), tapMsgHash.end()));

    QVERIFY2(SharedMNController::verifyRotationDraftForSigning(s, err), qPrintable(err));
    {
        SharedMNSession bad = s;
        bad.rotation.signHash = QString(64, QLatin1Char('1'));
        QVERIFY(!SharedMNController::verifyRotationDraftForSigning(bad, err));
    }
    {
        SharedMNSession bad = s;
        bad.rotation.tapscriptMsgHash = QString(64, QLatin1Char('2'));
        QVERIFY(!SharedMNController::verifyRotationDraftForSigning(bad, err));
    }
    {
        SharedMNSession bad = s;
        bad.rotation.newOpBlsPub = s.protx.opBlsPub;
        QVERIFY(!SharedMNController::verifyRotationDraftForSigning(bad, err));
    }
}
