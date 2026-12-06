// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmnsession.h"

#include "chainparams.h"
#include "random.h"
#include "util.h"
#include "utilstrencodings.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

namespace {

QString& OverrideDirStorage()
{
    static QString overrideDir;
    return overrideDir;
}

QByteArray ComputePackageChecksum(const QByteArray& rawJson)
{
    const QByteArray digest = QCryptographicHash::hash(rawJson, QCryptographicHash::Sha256);
    return digest.left(8).toHex();
}

bool IsValidSessionIdFormat(const QString& id)
{
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{16,64}$"));
    return rx.match(id).hasMatch();
}

bool IsCompressedPubKeyHex(const QString& pk)
{
    if (pk.size() != 66) return false;
    if (!(pk.startsWith(QStringLiteral("02")) || pk.startsWith(QStringLiteral("03")))) return false;
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{66}$"));
    return rx.match(pk).hasMatch();
}

bool ContainsForbiddenSecretKeys(const QJsonValue& val, QString& badKeyOut)
{
    if (val.isObject()) {
        const QJsonObject obj = val.toObject();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (SharedMNSession::isForbiddenSecretKeyName(it.key())) {
                badKeyOut = it.key();
                return true;
            }
            if (ContainsForbiddenSecretKeys(it.value(), badKeyOut)) {
                return true;
            }
        }
    } else if (val.isArray()) {
        const QJsonArray arr = val.toArray();
        for (const QJsonValue& item : arr) {
            if (ContainsForbiddenSecretKeys(item, badKeyOut)) {
                return true;
            }
        }
    }
    return false;
}

bool CheckAllowedKeys(const QJsonObject& obj, const QSet<QString>& allowed, const QString& context, QString& errOut)
{
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!allowed.contains(it.key())) {
            errOut = QStringLiteral("Unexpected field '%1' in %2").arg(it.key(), context);
            return false;
        }
    }
    return true;
}

bool ReadStringMap(const QJsonObject& parent,
                   const QString& key,
                   bool requirePubKeyKeys,
                   QMap<QString, QString>& mapOut,
                   QString& errOut)
{
    mapOut.clear();
    if (!parent.contains(key)) return true;
    if (!parent.value(key).isObject()) {
        errOut = QStringLiteral("Field '%1' must be a JSON object").arg(key);
        return false;
    }
    const QJsonObject obj = parent.value(key).toObject();
    if (obj.size() > 16) {
        errOut = QStringLiteral("Map '%1' exceeds maximum entry count").arg(key);
        return false;
    }
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!it.value().isString()) {
            errOut = QStringLiteral("Entry '%1.%2' must be a string").arg(key, it.key());
            return false;
        }
        if (requirePubKeyKeys && !IsCompressedPubKeyHex(it.key())) {
            errOut = QStringLiteral("Invalid compressed public key '%1' in %2").arg(it.key(), key);
            return false;
        }
        mapOut.insert(it.key().toLower(), it.value().toString().trimmed());
    }
    return true;
}

QJsonObject WriteStringMap(const QMap<QString, QString>& m)
{
    QJsonObject obj;
    for (auto it = m.constBegin(); it != m.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            obj.insert(it.key(), it.value());
        }
    }
    return obj;
}

} // namespace

QString SharedMNSession::activeChainNetworkId()
{
    return QString::fromStdString(Params().NetworkIDString());
}

QString SharedMNSession::generateNewSessionId()
{
    unsigned char rnd[16];
    GetRandBytes(rnd, sizeof(rnd));
    return QString::fromStdString(HexStr(rnd, rnd + sizeof(rnd)));
}

QString SharedMNSession::roleToString(SharedMNRole r)
{
    return r == SharedMNRole::Coordinator ? QStringLiteral("coordinator") : QStringLiteral("co_owner");
}

bool SharedMNSession::roleFromString(const QString& str, SharedMNRole& out)
{
    if (str == QStringLiteral("coordinator")) {
        out = SharedMNRole::Coordinator;
        return true;
    }
    if (str == QStringLiteral("co_owner")) {
        out = SharedMNRole::CoOwner;
        return true;
    }
    return false;
}

QString SharedMNSession::stageToString(SharedMNStage s)
{
    switch (s) {
    case SharedMNStage::Setup: return QStringLiteral("setup");
    case SharedMNStage::Vault: return QStringLiteral("vault");
    case SharedMNStage::Psbt: return QStringLiteral("psbt");
    case SharedMNStage::Register: return QStringLiteral("register");
    case SharedMNStage::Active: return QStringLiteral("active");
    case SharedMNStage::RotateOperator: return QStringLiteral("rotate_operator");
    case SharedMNStage::CoopExit: return QStringLiteral("coop_exit");
    case SharedMNStage::CtvExit: return QStringLiteral("ctv_exit");
    }
    return QStringLiteral("setup");
}

bool SharedMNSession::stageFromString(const QString& str, SharedMNStage& out)
{
    if (str == QStringLiteral("setup")) { out = SharedMNStage::Setup; return true; }
    if (str == QStringLiteral("vault")) { out = SharedMNStage::Vault; return true; }
    if (str == QStringLiteral("psbt")) { out = SharedMNStage::Psbt; return true; }
    if (str == QStringLiteral("register")) { out = SharedMNStage::Register; return true; }
    if (str == QStringLiteral("active")) { out = SharedMNStage::Active; return true; }
    if (str == QStringLiteral("rotate_operator")) { out = SharedMNStage::RotateOperator; return true; }
    if (str == QStringLiteral("coop_exit")) { out = SharedMNStage::CoopExit; return true; }
    if (str == QStringLiteral("ctv_exit")) { out = SharedMNStage::CtvExit; return true; }
    return false;
}

bool SharedMNSession::isForbiddenSecretKeyName(const QString& key)
{
    const QString lower = key.toLower();
    static const char* const kForbiddenFragments[] = {
        "privkey",
        "privatekey",
        "private_key",
        "wif",
        "secnonce",
        "sec_nonce",
        "noncehandle",
        "nonce_handle",
        "activemasternode",
        "secret",
        "seed",
        "mnemonic",
        "passphrase",
        "password",
        "xprv",
        "hdseed",
        "masterkey",
    };
    for (const char* frag : kForbiddenFragments) {
        if (lower.contains(QLatin1String(frag))) {
            return true;
        }
    }
    return false;
}

bool SharedMNSession::isParticipant(const QString& pubkey) const
{
    return findParticipantIndex(pubkey) >= 0;
}

int SharedMNSession::findParticipantIndex(const QString& pubkey) const
{
    const QString norm = pubkey.trimmed().toLower();
    if (norm.isEmpty()) return -1;
    for (int i = 0; i < participants.size(); ++i) {
        if (participants[i].pubkey.trimmed().toLower() == norm) {
            return i;
        }
    }
    return -1;
}

qint64 SharedMNSession::shareAmountForBps(int shareBps) const
{
    if (collateralSat <= 0 || shareBps <= 0) return 0;
    return static_cast<qint64>((__int128(collateralSat) * shareBps) / 10000);
}

qint64 SharedMNSession::exitPayoutForBps(int shareBps) const
{
    if (collateralSat <= refundFeeSat || shareBps <= 0) return 0;
    const __int128 distributable = collateralSat - refundFeeSat;
    return static_cast<qint64>((distributable * shareBps) / 10000);
}

QJsonObject SharedMNSession::toPackageJson(QString* errOut) const
{
    if (network.isEmpty() || sessionId.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("Session requires network and sessionId");
        return QJsonObject();
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), version);
    root.insert(QStringLiteral("network"), network);
    root.insert(QStringLiteral("sessionId"), sessionId);
    root.insert(QStringLiteral("stage"), stageToString(stage));
    root.insert(QStringLiteral("csvLock"), static_cast<qint64>(csvLock));
    root.insert(QStringLiteral("adminM"), adminM);
    root.insert(QStringLiteral("collateral"), collateralSat);
    root.insert(QStringLiteral("refundFee"), refundFeeSat);
    root.insert(QStringLiteral("totalSlots"), totalSlots);

    QJsonArray sharesArr;
    for (int bps : slotSharesBps) {
        sharesArr.append(bps);
    }
    root.insert(QStringLiteral("slotSharesBps"), sharesArr);

    if (!offerId.isEmpty()) root.insert(QStringLiteral("offerId"), offerId);
    if (!offerContact.isEmpty()) root.insert(QStringLiteral("offerContact"), offerContact.left(64));

    QJsonArray partsArr;
    for (const SharedMNParticipantEntry& p : participants) {
        QJsonObject po;
        po.insert(QStringLiteral("pubkey"), p.pubkey.trimmed().toLower());
        po.insert(QStringLiteral("payout"), p.payoutAddress.trimmed());
        po.insert(QStringLiteral("share_bps"), p.shareBps);
        if (!p.label.isEmpty()) po.insert(QStringLiteral("label"), p.label.left(64));
        if (!p.fundingTxid.isEmpty() && p.fundingVout >= 0) {
            po.insert(QStringLiteral("fundingTxid"), p.fundingTxid.trimmed().toLower());
            po.insert(QStringLiteral("fundingVout"), p.fundingVout);
            po.insert(QStringLiteral("fundingAmountSat"), p.fundingAmountSat);
        }
        if (!p.changeAddress.isEmpty()) {
            po.insert(QStringLiteral("changeAddress"), p.changeAddress.trimmed());
            if (p.changeAmountSat > 0) {
                po.insert(QStringLiteral("changeAmountSat"), p.changeAmountSat);
            }
        }
        partsArr.append(po);
    }
    root.insert(QStringLiteral("participants"), partsArr);

    if (vault.isPopulated()) {
        QJsonObject vo;
        vo.insert(QStringLiteral("taprootAddress"), vault.taprootAddress);
        if (!vault.taprootScriptPubKey.isEmpty()) vo.insert(QStringLiteral("taprootScriptPubKey"), vault.taprootScriptPubKey);
        vo.insert(QStringLiteral("ownerPubKey"), vault.ownerPubKey);
        if (!vault.internalPubKey.isEmpty()) vo.insert(QStringLiteral("internalPubKey"), vault.internalPubKey);
        if (!vault.outputPubKey.isEmpty()) vo.insert(QStringLiteral("outputPubKey"), vault.outputPubKey);
        vo.insert(QStringLiteral("merkleRoot"), vault.merkleRoot);
        if (!vault.ctvRefundHash.isEmpty()) vo.insert(QStringLiteral("ctvRefundHash"), vault.ctvRefundHash);
        if (!vault.leaf0ScriptHex.isEmpty()) vo.insert(QStringLiteral("leaf0ScriptHex"), vault.leaf0ScriptHex);
        if (!vault.leaf0ControlBlockHex.isEmpty()) vo.insert(QStringLiteral("leaf0ControlBlockHex"), vault.leaf0ControlBlockHex);
        if (!vault.leaf1ScriptHex.isEmpty()) vo.insert(QStringLiteral("leaf1ScriptHex"), vault.leaf1ScriptHex);
        if (!vault.leaf1ControlBlockHex.isEmpty()) vo.insert(QStringLiteral("leaf1ControlBlockHex"), vault.leaf1ControlBlockHex);
        if (!vault.musig2PubKeys.isEmpty()) {
            QJsonArray mArr;
            for (const QString& pk : vault.musig2PubKeys) mArr.append(pk);
            vo.insert(QStringLiteral("musig2PubKeys"), mArr);
        }
        root.insert(QStringLiteral("vault"), vo);
    }

    if (!psbtBase64.isEmpty()) {
        root.insert(QStringLiteral("psbt"), psbtBase64);
    }
    if (!partialPsbts.isEmpty()) {
        root.insert(QStringLiteral("partialPsbts"), WriteStringMap(partialPsbts));
    }
    if (!colTxid.isEmpty() && colVout >= 0) {
        QJsonObject co;
        co.insert(QStringLiteral("txid"), colTxid);
        co.insert(QStringLiteral("vout"), colVout);
        root.insert(QStringLiteral("colOutpoint"), co);
    }

    if (!protx.opBlsPub.isEmpty() || !protx.txHex.isEmpty() || !protx.proTxHash.isEmpty() || !protx.service.isEmpty()) {
        QJsonObject pto;
        if (!protx.service.isEmpty()) pto.insert(QStringLiteral("service"), protx.service);
        if (!protx.opBlsPub.isEmpty()) pto.insert(QStringLiteral("opBlsPub"), protx.opBlsPub);
        if (!protx.opBlsPoP.isEmpty()) pto.insert(QStringLiteral("opBlsPoP"), protx.opBlsPoP);
        if (!protx.voteAddr.isEmpty()) pto.insert(QStringLiteral("voteAddr"), protx.voteAddr);
        pto.insert(QStringLiteral("opRewardBps"), protx.opRewardBps);
        if (!protx.txHex.isEmpty()) pto.insert(QStringLiteral("txHex"), protx.txHex);
        if (!protx.inputsHash.isEmpty()) pto.insert(QStringLiteral("inputsHash"), protx.inputsHash);
        if (!protx.signHash.isEmpty()) pto.insert(QStringLiteral("signHash"), protx.signHash);
        if (!protx.keyPathMsgHash.isEmpty()) pto.insert(QStringLiteral("keyPathMsgHash"), protx.keyPathMsgHash);
        if (!protx.proTxHash.isEmpty()) pto.insert(QStringLiteral("proTxHash"), protx.proTxHash);
        root.insert(QStringLiteral("protx"), pto);
    }

    if (!rotation.txHex.isEmpty() || !rotation.newOpBlsPub.isEmpty() || !rotation.proTxHash.isEmpty()) {
        QJsonObject ro;
        if (!rotation.proTxHash.isEmpty()) ro.insert(QStringLiteral("proTxHash"), rotation.proTxHash);
        if (!rotation.newOpBlsPub.isEmpty()) ro.insert(QStringLiteral("newOpBlsPub"), rotation.newOpBlsPub);
        if (!rotation.newOpBlsPoP.isEmpty()) ro.insert(QStringLiteral("newOpBlsPoP"), rotation.newOpBlsPoP);
        if (!rotation.newVoteAddr.isEmpty()) ro.insert(QStringLiteral("newVoteAddr"), rotation.newVoteAddr);
        if (!rotation.txHex.isEmpty()) ro.insert(QStringLiteral("txHex"), rotation.txHex);
        if (!rotation.signHash.isEmpty()) ro.insert(QStringLiteral("signHash"), rotation.signHash);
        if (!rotation.leafHash.isEmpty()) ro.insert(QStringLiteral("leafHash"), rotation.leafHash);
        if (!rotation.tapscriptMsgHash.isEmpty()) ro.insert(QStringLiteral("tapscriptMsgHash"), rotation.tapscriptMsgHash);
        if (!rotation.leafSignatures.isEmpty()) {
            QJsonArray sigArr;
            for (const QString& s : rotation.leafSignatures) sigArr.append(s);
            ro.insert(QStringLiteral("leafSignatures"), sigArr);
        }
        root.insert(QStringLiteral("rotation"), ro);
    }

    if (!coopExit.txHex.isEmpty() || !coopExit.keyPathMsgHash.isEmpty() || !coopExit.txid.isEmpty()) {
        QJsonObject ce;
        if (!coopExit.txHex.isEmpty()) ce.insert(QStringLiteral("txHex"), coopExit.txHex);
        if (!coopExit.txid.isEmpty()) ce.insert(QStringLiteral("txid"), coopExit.txid);
        if (!coopExit.keyPathMsgHash.isEmpty()) ce.insert(QStringLiteral("keyPathMsgHash"), coopExit.keyPathMsgHash);
        if (coopExit.feeSat > 0) ce.insert(QStringLiteral("feeSat"), coopExit.feeSat);
        root.insert(QStringLiteral("coopExit"), ce);
    }

    if (!protxPubNonces.isEmpty()) root.insert(QStringLiteral("pubNonces"), WriteStringMap(protxPubNonces));
    if (!protxPartialSigs.isEmpty()) root.insert(QStringLiteral("partialSigs"), WriteStringMap(protxPartialSigs));
    if (!coopPubNonces.isEmpty()) root.insert(QStringLiteral("coopPubNonces"), WriteStringMap(coopPubNonces));
    if (!coopPartialSigs.isEmpty()) root.insert(QStringLiteral("coopPartialSigs"), WriteStringMap(coopPartialSigs));

    return root;
}

QJsonObject SharedMNSession::toDiskJson(QString* errOut) const
{
    QJsonObject obj = toPackageJson(errOut);
    if (obj.isEmpty()) return obj;
    obj.insert(QStringLiteral("role"), roleToString(role));
    obj.insert(QStringLiteral("verifiedLocally"), vault.verifiedLocally);
    obj.insert(QStringLiteral("offerFilled"), offerFilled);
    if (!offerPackage.isEmpty()) obj.insert(QStringLiteral("offerPackage"), offerPackage);
    if (!myPubKey.isEmpty()) obj.insert(QStringLiteral("myPubKey"), myPubKey);
    if (!myPayoutAddress.isEmpty()) obj.insert(QStringLiteral("myPayoutAddress"), myPayoutAddress);
    if (createdTime > 0) obj.insert(QStringLiteral("createdTime"), createdTime);
    if (updatedTime > 0) obj.insert(QStringLiteral("updatedTime"), updatedTime);
    return obj;
}

bool SharedMNSession::fromJsonObject(const QJsonObject& obj,
                                     bool strictPackage,
                                     const QString& expectedNetwork,
                                     SharedMNSession& out,
                                     QString& errOut)
{
    QString badKey;
    if (ContainsForbiddenSecretKeys(obj, badKey)) {
        errOut = QStringLiteral("Security check failed: secret/forbidden field '%1' is not permitted").arg(badKey);
        return false;
    }

    static const QSet<QString> kPackageKeys = {
        QStringLiteral("version"),
        QStringLiteral("network"),
        QStringLiteral("sessionId"),
        QStringLiteral("stage"),
        QStringLiteral("csvLock"),
        QStringLiteral("adminM"),
        QStringLiteral("collateral"),
        QStringLiteral("refundFee"),
        QStringLiteral("totalSlots"),
        QStringLiteral("slotSharesBps"),
        QStringLiteral("offerId"),
        QStringLiteral("offerContact"),
        QStringLiteral("participants"),
        QStringLiteral("vault"),
        QStringLiteral("psbt"),
        QStringLiteral("partialPsbts"),
        QStringLiteral("colOutpoint"),
        QStringLiteral("protx"),
        QStringLiteral("rotation"),
        QStringLiteral("coopExit"),
        QStringLiteral("pubNonces"),
        QStringLiteral("partialSigs"),
        QStringLiteral("coopPubNonces"),
        QStringLiteral("coopPartialSigs"),
    };
    QSet<QString> allowedTop = kPackageKeys;
    if (!strictPackage) {
        allowedTop.insert(QStringLiteral("role"));
        allowedTop.insert(QStringLiteral("verifiedLocally"));
        allowedTop.insert(QStringLiteral("offerFilled"));
        allowedTop.insert(QStringLiteral("offerPackage"));
        allowedTop.insert(QStringLiteral("myPubKey"));
        allowedTop.insert(QStringLiteral("myPayoutAddress"));
        allowedTop.insert(QStringLiteral("createdTime"));
        allowedTop.insert(QStringLiteral("updatedTime"));
    }
    if (!CheckAllowedKeys(obj, allowedTop, QStringLiteral("root"), errOut)) {
        return false;
    }

    SharedMNSession s;
    if (!obj.contains(QStringLiteral("version")) || !obj.value(QStringLiteral("version")).isDouble()) {
        errOut = QStringLiteral("Missing or invalid version");
        return false;
    }
    s.version = obj.value(QStringLiteral("version")).toInt(-1);
    if (s.version != SESSION_VERSION) {
        errOut = QStringLiteral("Unsupported session package version %1").arg(s.version);
        return false;
    }

    s.network = obj.value(QStringLiteral("network")).toString().trimmed();
    if (s.network.isEmpty()) {
        errOut = QStringLiteral("Missing network");
        return false;
    }
    if (!expectedNetwork.isEmpty() && s.network != expectedNetwork) {
        errOut = QStringLiteral("Network mismatch (package is '%1', node is '%2')").arg(s.network, expectedNetwork);
        return false;
    }

    s.sessionId = obj.value(QStringLiteral("sessionId")).toString().trimmed();
    if (!IsValidSessionIdFormat(s.sessionId)) {
        errOut = QStringLiteral("Invalid or missing sessionId");
        return false;
    }

    if (!stageFromString(obj.value(QStringLiteral("stage")).toString().trimmed(), s.stage)) {
        errOut = QStringLiteral("Invalid or missing stage");
        return false;
    }

    if (!obj.contains(QStringLiteral("csvLock")) || !obj.contains(QStringLiteral("adminM")) ||
        !obj.contains(QStringLiteral("collateral")) || !obj.contains(QStringLiteral("refundFee"))) {
        errOut = QStringLiteral("Missing required vault parameters");
        return false;
    }
    const qint64 csv64 = static_cast<qint64>(obj.value(QStringLiteral("csvLock")).toDouble(-1));
    if (csv64 <= 0 || csv64 > 65535) {
        errOut = QStringLiteral("Invalid csvLock");
        return false;
    }
    s.csvLock = static_cast<quint32>(csv64);
    s.totalSlots = obj.value(QStringLiteral("totalSlots")).toInt(0);
    s.adminM = obj.value(QStringLiteral("adminM")).toInt(0);
    s.collateralSat = static_cast<qint64>(obj.value(QStringLiteral("collateral")).toDouble(0));
    s.refundFeeSat = static_cast<qint64>(obj.value(QStringLiteral("refundFee")).toDouble(0));
    if (s.totalSlots < 2 || s.totalSlots > 5 || s.adminM < 1 || s.adminM > s.totalSlots ||
        s.collateralSat <= 0 || s.refundFeeSat <= 0 || s.refundFeeSat >= s.collateralSat) {
        errOut = QStringLiteral("Invalid slots, adminM, collateral, or refundFee");
        return false;
    }

    if (obj.contains(QStringLiteral("slotSharesBps"))) {
        if (!obj.value(QStringLiteral("slotSharesBps")).isArray()) {
            errOut = QStringLiteral("slotSharesBps must be an array");
            return false;
        }
        const QJsonArray sa = obj.value(QStringLiteral("slotSharesBps")).toArray();
        if (sa.size() != s.totalSlots) {
            errOut = QStringLiteral("slotSharesBps length must match totalSlots");
            return false;
        }
        int sum = 0;
        for (const QJsonValue& sv : sa) {
            const int bps = sv.toInt(0);
            if (bps < 2000 || bps > 10000) {
                errOut = QStringLiteral("Each slot share must be 2000..10000 bps");
                return false;
            }
            sum += bps;
            s.slotSharesBps.append(bps);
        }
        if (sum != 10000) {
            errOut = QStringLiteral("slotSharesBps must sum to 10000");
            return false;
        }
    }

    s.offerId = obj.value(QStringLiteral("offerId")).toString().trimmed();
    s.offerContact = obj.value(QStringLiteral("offerContact")).toString().left(64);

    if (obj.contains(QStringLiteral("participants"))) {
        if (!obj.value(QStringLiteral("participants")).isArray()) {
            errOut = QStringLiteral("participants must be an array");
            return false;
        }
        static const QSet<QString> kPartKeys = {
            QStringLiteral("pubkey"), QStringLiteral("payout"), QStringLiteral("share_bps"),
            QStringLiteral("label"), QStringLiteral("fundingTxid"), QStringLiteral("fundingVout"),
            QStringLiteral("fundingAmountSat"), QStringLiteral("changeAddress"), QStringLiteral("changeAmountSat"),
        };
        const QJsonArray pa = obj.value(QStringLiteral("participants")).toArray();
        if (pa.size() > 5) {
            errOut = QStringLiteral("Too many participants (max 5)");
            return false;
        }
        for (const QJsonValue& pv : pa) {
            if (!pv.isObject()) {
                errOut = QStringLiteral("Participant entry must be an object");
                return false;
            }
            const QJsonObject po = pv.toObject();
            if (!CheckAllowedKeys(po, kPartKeys, QStringLiteral("participants[]"), errOut)) {
                return false;
            }
            SharedMNParticipantEntry p;
            p.pubkey = po.value(QStringLiteral("pubkey")).toString().trimmed().toLower();
            p.payoutAddress = po.value(QStringLiteral("payout")).toString().trimmed();
            p.shareBps = po.value(QStringLiteral("share_bps")).toInt(0);
            if (!IsCompressedPubKeyHex(p.pubkey) || p.payoutAddress.isEmpty() || p.shareBps < 2000 || p.shareBps > 10000) {
                errOut = QStringLiteral("Invalid participant pubkey, payout, or share_bps");
                return false;
            }
            p.label = po.value(QStringLiteral("label")).toString().left(64);
            p.fundingTxid = po.value(QStringLiteral("fundingTxid")).toString().trimmed().toLower();
            p.fundingVout = po.value(QStringLiteral("fundingVout")).toInt(-1);
            p.fundingAmountSat = static_cast<qint64>(po.value(QStringLiteral("fundingAmountSat")).toDouble(0));
            p.changeAddress = po.value(QStringLiteral("changeAddress")).toString().trimmed();
            p.changeAmountSat = static_cast<qint64>(po.value(QStringLiteral("changeAmountSat")).toDouble(0));
            s.participants.append(p);
        }
    }

    if (obj.contains(QStringLiteral("vault"))) {
        if (!obj.value(QStringLiteral("vault")).isObject()) {
            errOut = QStringLiteral("vault must be an object");
            return false;
        }
        static const QSet<QString> kVaultKeys = {
            QStringLiteral("taprootAddress"), QStringLiteral("taprootScriptPubKey"), QStringLiteral("ownerPubKey"),
            QStringLiteral("internalPubKey"), QStringLiteral("outputPubKey"), QStringLiteral("merkleRoot"),
            QStringLiteral("ctvRefundHash"), QStringLiteral("leaf0ScriptHex"), QStringLiteral("leaf0ControlBlockHex"),
            QStringLiteral("leaf1ScriptHex"), QStringLiteral("leaf1ControlBlockHex"), QStringLiteral("musig2PubKeys"),
        };
        const QJsonObject vo = obj.value(QStringLiteral("vault")).toObject();
        if (!CheckAllowedKeys(vo, kVaultKeys, QStringLiteral("vault"), errOut)) {
            return false;
        }
        s.vault.taprootAddress = vo.value(QStringLiteral("taprootAddress")).toString().trimmed();
        s.vault.taprootScriptPubKey = vo.value(QStringLiteral("taprootScriptPubKey")).toString().trimmed();
        s.vault.ownerPubKey = vo.value(QStringLiteral("ownerPubKey")).toString().trimmed();
        s.vault.internalPubKey = vo.value(QStringLiteral("internalPubKey")).toString().trimmed();
        s.vault.outputPubKey = vo.value(QStringLiteral("outputPubKey")).toString().trimmed();
        s.vault.merkleRoot = vo.value(QStringLiteral("merkleRoot")).toString().trimmed();
        s.vault.ctvRefundHash = vo.value(QStringLiteral("ctvRefundHash")).toString().trimmed();
        s.vault.leaf0ScriptHex = vo.value(QStringLiteral("leaf0ScriptHex")).toString().trimmed();
        s.vault.leaf0ControlBlockHex = vo.value(QStringLiteral("leaf0ControlBlockHex")).toString().trimmed();
        s.vault.leaf1ScriptHex = vo.value(QStringLiteral("leaf1ScriptHex")).toString().trimmed();
        s.vault.leaf1ControlBlockHex = vo.value(QStringLiteral("leaf1ControlBlockHex")).toString().trimmed();
        if (vo.contains(QStringLiteral("musig2PubKeys"))) {
            const QJsonArray ma = vo.value(QStringLiteral("musig2PubKeys")).toArray();
            for (const QJsonValue& mv : ma) {
                const QString pk = mv.toString().trimmed().toLower();
                if (!IsCompressedPubKeyHex(pk)) {
                    errOut = QStringLiteral("Invalid compressed pubkey in vault.musig2PubKeys");
                    return false;
                }
                s.vault.musig2PubKeys.append(pk);
            }
        }
        s.vault.verifiedLocally = false; // MUST be verified locally after receiving package
    }

    s.psbtBase64 = obj.value(QStringLiteral("psbt")).toString().trimmed();
    if (!ReadStringMap(obj, QStringLiteral("partialPsbts"), true, s.partialPsbts, errOut)) {
        return false;
    }

    if (obj.contains(QStringLiteral("colOutpoint"))) {
        const QJsonObject co = obj.value(QStringLiteral("colOutpoint")).toObject();
        static const QSet<QString> kColKeys = {QStringLiteral("txid"), QStringLiteral("vout")};
        if (!CheckAllowedKeys(co, kColKeys, QStringLiteral("colOutpoint"), errOut)) return false;
        s.colTxid = co.value(QStringLiteral("txid")).toString().trimmed();
        s.colVout = co.value(QStringLiteral("vout")).toInt(-1);
    }

    if (obj.contains(QStringLiteral("protx"))) {
        const QJsonObject pto = obj.value(QStringLiteral("protx")).toObject();
        static const QSet<QString> kProTxKeys = {
            QStringLiteral("service"), QStringLiteral("opBlsPub"), QStringLiteral("opBlsPoP"),
            QStringLiteral("voteAddr"), QStringLiteral("opRewardBps"), QStringLiteral("txHex"),
            QStringLiteral("inputsHash"), QStringLiteral("signHash"), QStringLiteral("keyPathMsgHash"),
            QStringLiteral("proTxHash"),
        };
        if (!CheckAllowedKeys(pto, kProTxKeys, QStringLiteral("protx"), errOut)) return false;
        s.protx.service = pto.value(QStringLiteral("service")).toString().trimmed();
        s.protx.opBlsPub = pto.value(QStringLiteral("opBlsPub")).toString().trimmed();
        s.protx.opBlsPoP = pto.value(QStringLiteral("opBlsPoP")).toString().trimmed();
        s.protx.voteAddr = pto.value(QStringLiteral("voteAddr")).toString().trimmed();
        s.protx.opRewardBps = pto.value(QStringLiteral("opRewardBps")).toInt(0);
        s.protx.txHex = pto.value(QStringLiteral("txHex")).toString().trimmed();
        s.protx.inputsHash = pto.value(QStringLiteral("inputsHash")).toString().trimmed();
        s.protx.signHash = pto.value(QStringLiteral("signHash")).toString().trimmed();
        s.protx.keyPathMsgHash = pto.value(QStringLiteral("keyPathMsgHash")).toString().trimmed();
        s.protx.proTxHash = pto.value(QStringLiteral("proTxHash")).toString().trimmed();
    }

    if (obj.contains(QStringLiteral("rotation"))) {
        const QJsonObject ro = obj.value(QStringLiteral("rotation")).toObject();
        static const QSet<QString> kRotKeys = {
            QStringLiteral("proTxHash"), QStringLiteral("newOpBlsPub"), QStringLiteral("newOpBlsPoP"),
            QStringLiteral("newVoteAddr"), QStringLiteral("txHex"), QStringLiteral("signHash"),
            QStringLiteral("leafHash"), QStringLiteral("tapscriptMsgHash"), QStringLiteral("leafSignatures"),
        };
        if (!CheckAllowedKeys(ro, kRotKeys, QStringLiteral("rotation"), errOut)) return false;
        s.rotation.proTxHash = ro.value(QStringLiteral("proTxHash")).toString().trimmed();
        s.rotation.newOpBlsPub = ro.value(QStringLiteral("newOpBlsPub")).toString().trimmed();
        s.rotation.newOpBlsPoP = ro.value(QStringLiteral("newOpBlsPoP")).toString().trimmed();
        s.rotation.newVoteAddr = ro.value(QStringLiteral("newVoteAddr")).toString().trimmed();
        s.rotation.txHex = ro.value(QStringLiteral("txHex")).toString().trimmed();
        s.rotation.signHash = ro.value(QStringLiteral("signHash")).toString().trimmed();
        s.rotation.leafHash = ro.value(QStringLiteral("leafHash")).toString().trimmed();
        s.rotation.tapscriptMsgHash = ro.value(QStringLiteral("tapscriptMsgHash")).toString().trimmed();
        if (ro.contains(QStringLiteral("leafSignatures"))) {
            const QJsonArray sa = ro.value(QStringLiteral("leafSignatures")).toArray();
            for (const QJsonValue& sv : sa) s.rotation.leafSignatures.append(sv.toString().trimmed());
        }
    }

    if (obj.contains(QStringLiteral("coopExit"))) {
        const QJsonObject ce = obj.value(QStringLiteral("coopExit")).toObject();
        static const QSet<QString> kCoopKeys = {
            QStringLiteral("txHex"), QStringLiteral("txid"), QStringLiteral("keyPathMsgHash"), QStringLiteral("feeSat"),
        };
        if (!CheckAllowedKeys(ce, kCoopKeys, QStringLiteral("coopExit"), errOut)) return false;
        s.coopExit.txHex = ce.value(QStringLiteral("txHex")).toString().trimmed();
        s.coopExit.txid = ce.value(QStringLiteral("txid")).toString().trimmed();
        s.coopExit.keyPathMsgHash = ce.value(QStringLiteral("keyPathMsgHash")).toString().trimmed();
        s.coopExit.feeSat = static_cast<qint64>(ce.value(QStringLiteral("feeSat")).toDouble(0));
    }

    if (!ReadStringMap(obj, QStringLiteral("pubNonces"), true, s.protxPubNonces, errOut) ||
        !ReadStringMap(obj, QStringLiteral("partialSigs"), true, s.protxPartialSigs, errOut) ||
        !ReadStringMap(obj, QStringLiteral("coopPubNonces"), true, s.coopPubNonces, errOut) ||
        !ReadStringMap(obj, QStringLiteral("coopPartialSigs"), true, s.coopPartialSigs, errOut)) {
        return false;
    }

    if (!strictPackage) {
        if (obj.contains(QStringLiteral("role"))) {
            SharedMNRole r;
            if (!roleFromString(obj.value(QStringLiteral("role")).toString(), r)) {
                errOut = QStringLiteral("Invalid local role");
                return false;
            }
            s.role = r;
        }
        s.vault.verifiedLocally = obj.value(QStringLiteral("verifiedLocally")).toBool(false);
        s.offerFilled = obj.value(QStringLiteral("offerFilled")).toBool(false);
        s.offerPackage = obj.value(QStringLiteral("offerPackage")).toString().trimmed();
        s.myPubKey = obj.value(QStringLiteral("myPubKey")).toString().trimmed().toLower();
        s.myPayoutAddress = obj.value(QStringLiteral("myPayoutAddress")).toString().trimmed();
        s.createdTime = static_cast<qint64>(obj.value(QStringLiteral("createdTime")).toDouble(0));
        s.updatedTime = static_cast<qint64>(obj.value(QStringLiteral("updatedTime")).toDouble(0));
    }

    out = std::move(s);
    return true;
}

QString SharedMNSession::encodePackage(QString* errOut) const
{
    const QJsonObject obj = toPackageJson(errOut);
    if (obj.isEmpty()) return QString();
    const QByteArray rawJson = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    const QByteArray checksum = ComputePackageChecksum(rawJson);
    const QString result = QString::fromLatin1(PACKAGE_PREFIX) +
                           QString::fromLatin1(rawJson.toBase64()) +
                           QStringLiteral(":") +
                           QString::fromLatin1(checksum);
    if (result.size() > MAX_PACKAGE_BYTES) {
        if (errOut) *errOut = QStringLiteral("Encoded KTSM1 package exceeds maximum allowed size");
        return QString();
    }
    return result;
}

bool SharedMNSession::decodePackage(const QString& packageText,
                                    const QString& expectedNetwork,
                                    SharedMNSession& out,
                                    QString& errOut)
{
    QString clean = packageText;
    clean.remove(QRegularExpression(QStringLiteral("\\s+")));
    if (clean.isEmpty() || clean.size() > MAX_PACKAGE_BYTES) {
        errOut = QStringLiteral("Empty or oversized KTSM1 package");
        return false;
    }
    const QString prefix = QString::fromLatin1(PACKAGE_PREFIX);
    if (!clean.startsWith(prefix)) {
        errOut = QStringLiteral("Invalid package prefix (expected KTSM1:)");
        return false;
    }
    const QString body = clean.mid(prefix.size());
    const int colonPos = body.lastIndexOf(QLatin1Char(':'));
    if (colonPos <= 0 || body.size() - colonPos - 1 != 16) {
        errOut = QStringLiteral("Malformed KTSM1 package (missing 8-byte checksum)");
        return false;
    }
    const QString b64Part = body.left(colonPos);
    const QString checksumHex = body.mid(colonPos + 1).toLower();
    const QByteArray rawJson = QByteArray::fromBase64(b64Part.toLatin1());
    if (rawJson.isEmpty() || rawJson.toBase64() != b64Part.toLatin1()) {
        errOut = QStringLiteral("Malformed Base64 payload in KTSM1 package");
        return false;
    }
    if (QString::fromLatin1(ComputePackageChecksum(rawJson)) != checksumHex) {
        errOut = QStringLiteral("KTSM1 checksum verification failed (copy error or tampering)");
        return false;
    }

    QJsonParseError jErr;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &jErr);
    if (jErr.error != QJsonParseError::NoError || !doc.isObject()) {
        errOut = QStringLiteral("Invalid JSON in KTSM1 package: %1").arg(jErr.errorString());
        return false;
    }
    return fromJsonObject(doc.object(), /*strictPackage=*/true, expectedNetwork, out, errOut);
}

bool SharedMNSession::mergeIncomingPackage(const SharedMNSession& incoming, QString& errOut)
{
    if (incoming.version != version) {
        errOut = QStringLiteral("Session version mismatch");
        return false;
    }
    if (!network.isEmpty() && incoming.network != network) {
        errOut = QStringLiteral("Session network mismatch");
        return false;
    }
    if (!sessionId.isEmpty() && incoming.sessionId != sessionId) {
        errOut = QStringLiteral("Session ID mismatch (package belongs to another Shared MN session)");
        return false;
    }
    if (csvLock != incoming.csvLock || adminM != incoming.adminM ||
        collateralSat != incoming.collateralSat || refundFeeSat != incoming.refundFeeSat ||
        totalSlots != incoming.totalSlots) {
        errOut = QStringLiteral("Vault rules mismatch (csvLock/adminM/collateral/totalSlots cannot change mid-session)");
        return false;
    }
    if (!slotSharesBps.isEmpty() && !incoming.slotSharesBps.isEmpty() && slotSharesBps != incoming.slotSharesBps) {
        errOut = QStringLiteral("Slot share schedule mismatch");
        return false;
    }

    if (slotSharesBps.isEmpty() && !incoming.slotSharesBps.isEmpty()) {
        slotSharesBps = incoming.slotSharesBps;
    }
    if (static_cast<int>(incoming.stage) > static_cast<int>(stage)) {
        stage = incoming.stage;
    }

    // Merge participants: preserve coordinator's canonical order when incoming adds missing peers,
    // and merge funding UTXO / change fields per participant pubkey.
    for (const SharedMNParticipantEntry& incP : incoming.participants) {
        const int idx = findParticipantIndex(incP.pubkey);
        if (idx < 0) {
            if (participants.size() >= totalSlots) {
                errOut = QStringLiteral("Too many participants: session slots are already full");
                return false;
            }
            participants.append(incP);
        } else {
            SharedMNParticipantEntry& cur = participants[idx];
            if (cur.payoutAddress != incP.payoutAddress || cur.shareBps != incP.shareBps) {
                errOut = QStringLiteral("Conflicting payout address or share_bps for participant %1").arg(incP.pubkey.left(12));
                return false;
            }
            if (!incP.label.isEmpty() && cur.label.isEmpty()) cur.label = incP.label;
            if (incP.hasFundingInput() && !cur.hasFundingInput()) {
                cur.fundingTxid = incP.fundingTxid;
                cur.fundingVout = incP.fundingVout;
                cur.fundingAmountSat = incP.fundingAmountSat;
            }
            if (!incP.changeAddress.isEmpty() && cur.changeAddress.isEmpty()) {
                cur.changeAddress = incP.changeAddress;
                cur.changeAmountSat = incP.changeAmountSat;
            }
        }
    }

    // Merge vault info; any change forces independent local verify_vault again.
    if (incoming.vault.isPopulated()) {
        if (vault.taprootAddress != incoming.vault.taprootAddress ||
            vault.ownerPubKey != incoming.vault.ownerPubKey ||
            vault.merkleRoot != incoming.vault.merkleRoot) {
            vault = incoming.vault;
            vault.verifiedLocally = false;
        }
    }

    if (!incoming.psbtBase64.isEmpty() && psbtBase64.isEmpty()) {
        psbtBase64 = incoming.psbtBase64;
    }
    for (auto it = incoming.partialPsbts.constBegin(); it != incoming.partialPsbts.constEnd(); ++it) {
        if (!it.value().isEmpty() && !partialPsbts.contains(it.key())) {
            partialPsbts.insert(it.key(), it.value());
        }
    }
    if (!incoming.colTxid.isEmpty() && incoming.colVout >= 0 && colTxid.isEmpty()) {
        colTxid = incoming.colTxid;
        colVout = incoming.colVout;
    }

    // Merge ProRegTx draft and its isolated MuSig2 artifacts
    const bool newProtxMsg = !incoming.protx.keyPathMsgHash.isEmpty() &&
                             incoming.protx.keyPathMsgHash != protx.keyPathMsgHash;
    if (newProtxMsg) {
        protxPubNonces.clear();
        protxPartialSigs.clear();
        if (activeNonceContext.startsWith(QStringLiteral("protx:"))) {
            activeNonceHandle.clear();
            activeNonceContext.clear();
        }
    }
    if (!incoming.protx.txHex.isEmpty()) {
        if (protx.txHex.isEmpty() || newProtxMsg) {
            protx = incoming.protx;
        } else if (!incoming.protx.proTxHash.isEmpty() && protx.proTxHash.isEmpty()) {
            protx.proTxHash = incoming.protx.proTxHash;
        }
    } else if (!incoming.protx.proTxHash.isEmpty() && protx.proTxHash.isEmpty()) {
        protx.proTxHash = incoming.protx.proTxHash;
    }
    for (auto it = incoming.protxPubNonces.constBegin(); it != incoming.protxPubNonces.constEnd(); ++it) {
        if (!protx.keyPathMsgHash.isEmpty() && !it.value().isEmpty() && !protxPubNonces.contains(it.key())) {
            protxPubNonces.insert(it.key(), it.value());
        }
    }
    if (!incoming.protxPartialSigs.isEmpty()) {
        if (protx.keyPathMsgHash.isEmpty() || incoming.protx.keyPathMsgHash != protx.keyPathMsgHash) {
            errOut = QStringLiteral("Rejected ProRegTx partial signature: keyPathMsgHash mismatch");
            return false;
        }
        for (auto it = incoming.protxPartialSigs.constBegin(); it != incoming.protxPartialSigs.constEnd(); ++it) {
            if (!it.value().isEmpty()) {
                protxPartialSigs.insert(it.key(), it.value());
            }
        }
    }

    // Merge 3-of-5 rotation draft
    const bool newRotMsg = !incoming.rotation.tapscriptMsgHash.isEmpty() &&
                           incoming.rotation.tapscriptMsgHash != rotation.tapscriptMsgHash;
    if (!incoming.rotation.tapscriptMsgHash.isEmpty()) {
        if (rotation.tapscriptMsgHash.isEmpty() || newRotMsg) {
            rotation = incoming.rotation;
        } else {
            for (int i = 0; i < incoming.rotation.leafSignatures.size(); ++i) {
                while (rotation.leafSignatures.size() <= i) rotation.leafSignatures.append(QString());
                if (!incoming.rotation.leafSignatures[i].isEmpty() && rotation.leafSignatures[i].isEmpty()) {
                    rotation.leafSignatures[i] = incoming.rotation.leafSignatures[i];
                }
            }
        }
    }

    // Merge Cooperative Exit draft and its isolated MuSig2 artifacts
    const bool newCoopMsg = !incoming.coopExit.keyPathMsgHash.isEmpty() &&
                            incoming.coopExit.keyPathMsgHash != coopExit.keyPathMsgHash;
    if (newCoopMsg) {
        coopPubNonces.clear();
        coopPartialSigs.clear();
        if (activeNonceContext.startsWith(QStringLiteral("coop:"))) {
            activeNonceHandle.clear();
            activeNonceContext.clear();
        }
    }
    if (!incoming.coopExit.txHex.isEmpty()) {
        if (coopExit.txHex.isEmpty() || newCoopMsg) {
            coopExit = incoming.coopExit;
        }
    }
    for (auto it = incoming.coopPubNonces.constBegin(); it != incoming.coopPubNonces.constEnd(); ++it) {
        if (!coopExit.keyPathMsgHash.isEmpty() && !it.value().isEmpty() && !coopPubNonces.contains(it.key())) {
            coopPubNonces.insert(it.key(), it.value());
        }
    }
    if (!incoming.coopPartialSigs.isEmpty()) {
        if (coopExit.keyPathMsgHash.isEmpty() || incoming.coopExit.keyPathMsgHash != coopExit.keyPathMsgHash) {
            errOut = QStringLiteral("Rejected cooperative exit partial signature: keyPathMsgHash mismatch");
            return false;
        }
        for (auto it = incoming.coopPartialSigs.constBegin(); it != incoming.coopPartialSigs.constEnd(); ++it) {
            if (!it.value().isEmpty()) {
                coopPartialSigs.insert(it.key(), it.value());
            }
        }
    }

    updatedTime = QDateTime::currentSecsSinceEpoch();
    return true;
}

QString SharedMNSessionStore::defaultStorageDir()
{
    if (!OverrideDirStorage().isEmpty()) {
        return OverrideDirStorage();
    }
    const QString dataDir = QString::fromStdString(GetDataDir().string());
    return QDir(dataDir).filePath(QStringLiteral("sharedmn_sessions"));
}

void SharedMNSessionStore::setOverrideStorageDir(const QString& dirPath)
{
    OverrideDirStorage() = dirPath;
}

bool SharedMNSessionStore::saveSession(const SharedMNSession& sessionIn, QString& errOut)
{
    if (!IsValidSessionIdFormat(sessionIn.sessionId)) {
        errOut = QStringLiteral("Invalid sessionId");
        return false;
    }
    SharedMNSession copy = sessionIn;
    copy.activeNonceHandle.clear();
    copy.activeNonceContext.clear();
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    if (copy.createdTime <= 0) copy.createdTime = nowSecs;
    copy.updatedTime = nowSecs;

    const QString dirPath = defaultStorageDir();
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        errOut = QStringLiteral("Failed to create session storage directory: %1").arg(dirPath);
        return false;
    }
    QFile::setPermissions(dirPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    const QJsonObject obj = copy.toDiskJson(&errOut);
    if (obj.isEmpty()) return false;

    const QString filePath = dir.filePath(copy.sessionId + QStringLiteral(".json"));
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        errOut = QStringLiteral("Unable to open session file for write: %1").arg(file.errorString());
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        errOut = QStringLiteral("Failed to commit session file: %1").arg(file.errorString());
        return false;
    }
    QFile::setPermissions(filePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

bool SharedMNSessionStore::loadSession(const QString& sessionId,
                                       const QString& expectedNetwork,
                                       SharedMNSession& out,
                                       QString& errOut)
{
    if (!IsValidSessionIdFormat(sessionId)) {
        errOut = QStringLiteral("Invalid sessionId");
        return false;
    }
    const QString filePath = QDir(defaultStorageDir()).filePath(sessionId + QStringLiteral(".json"));
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        errOut = QStringLiteral("Session file not found");
        return false;
    }
    const QByteArray raw = f.read(SharedMNSession::MAX_PACKAGE_BYTES);
    QJsonParseError jErr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &jErr);
    if (jErr.error != QJsonParseError::NoError || !doc.isObject()) {
        errOut = QStringLiteral("Corrupt session JSON: %1").arg(jErr.errorString());
        return false;
    }
    return SharedMNSession::fromJsonObject(doc.object(), /*strictPackage=*/false, expectedNetwork, out, errOut);
}

QVector<SharedMNSession> SharedMNSessionStore::listSessions(const QString& expectedNetwork)
{
    QVector<SharedMNSession> list;
    QDir dir(defaultStorageDir());
    if (!dir.exists()) return list;

    const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    for (const QString& fname : files) {
        const QString sid = QFileInfo(fname).completeBaseName();
        SharedMNSession s;
        QString err;
        if (loadSession(sid, expectedNetwork, s, err)) {
            list.append(s);
        }
    }
    return list;
}

bool SharedMNSessionStore::findByCollateral(const QString& colTxid,
                                            int colVout,
                                            const QString& expectedNetwork,
                                            SharedMNSession& out)
{
    const QString normTx = colTxid.trimmed().toLower();
    if (normTx.isEmpty() || colVout < 0) return false;
    for (const SharedMNSession& s : listSessions(expectedNetwork)) {
        if (s.colTxid.trimmed().toLower() == normTx && s.colVout == colVout) {
            out = s;
            return true;
        }
    }
    return false;
}

bool SharedMNSessionStore::findByProTxHash(const QString& proTxHash,
                                           const QString& expectedNetwork,
                                           SharedMNSession& out)
{
    const QString norm = proTxHash.trimmed().toLower();
    if (norm.isEmpty()) return false;
    for (const SharedMNSession& s : listSessions(expectedNetwork)) {
        if (s.protx.proTxHash.trimmed().toLower() == norm) {
            out = s;
            return true;
        }
    }
    return false;
}

bool SharedMNSessionStore::removeSession(const QString& sessionId)
{
    if (!IsValidSessionIdFormat(sessionId)) return false;
    return QFile::remove(QDir(defaultStorageDir()).filePath(sessionId + QStringLiteral(".json")));
}
