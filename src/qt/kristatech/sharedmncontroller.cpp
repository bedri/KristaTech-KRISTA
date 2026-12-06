// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmncontroller.h"

#include "qt/bitcoinunits.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "utilmoneystr.h"

#include <QMap>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QSet>
#include <QThreadPool>

namespace {

class RpcWorkerRunnable : public QRunnable
{
public:
    using DoneFn = std::function<void(bool ok, const UniValue& res, const QString& err)>;

    RpcWorkerRunnable(QString method, UniValue params, DoneFn onDone)
        : m_method(std::move(method)), m_params(std::move(params)), m_onDone(std::move(onDone))
    {
        setAutoDelete(true);
    }

    void run() override
    {
        bool ok = false;
        UniValue result(UniValue::VNULL);
        QString errMsg;
        try {
            JSONRPCRequest req;
            req.strMethod = m_method.toStdString();
            req.params = m_params;
            result = tableRPC.execute(req);
            ok = true;
        } catch (const UniValue& objError) {
            const UniValue& msgVal = find_value(objError, "message");
            errMsg = msgVal.isStr()
                ? QString::fromStdString(msgVal.get_str())
                : QString::fromStdString(objError.write());
        } catch (const std::exception& e) {
            errMsg = QString::fromStdString(e.what());
        } catch (...) {
            errMsg = QStringLiteral("Unknown RPC execution failure");
        }
        if (m_onDone) {
            m_onDone(ok, result, errMsg);
        }
    }

private:
    QString m_method;
    UniValue m_params;
    DoneFn m_onDone;
};

UniValue StringListToUniArray(const QStringList& items)
{
    UniValue arr(UniValue::VARR);
    for (const QString& s : items) {
        arr.push_back(s.toStdString());
    }
    return arr;
}

bool ExtractSingleAddressAndSatFromTxOut(const UniValue& outObj,
                                         QString& addrOut,
                                         qint64& amountSatOut,
                                         QString& errOut)
{
    const UniValue& valVal = find_value(outObj, "value");
    const UniValue& amountVal = !valVal.isNull() ? valVal : find_value(outObj, "amount");
    if (amountVal.isNull()) {
        errOut = QStringLiteral("PSBT output missing amount/value");
        return false;
    }
    try {
        amountSatOut = AmountFromValue(amountVal);
    } catch (const std::exception& e) {
        errOut = QStringLiteral("Invalid PSBT output amount: %1").arg(QString::fromStdString(e.what()));
        return false;
    } catch (const UniValue& uErr) {
        errOut = QStringLiteral("Invalid PSBT output amount: %1").arg(QString::fromStdString(find_value(uErr, "message").get_str()));
        return false;
    }

    const UniValue& spkObj = find_value(outObj, "scriptPubKey");
    if (!spkObj.isObject()) {
        errOut = QStringLiteral("PSBT output missing scriptPubKey");
        return false;
    }
    const UniValue& addrs = find_value(spkObj, "addresses");
    if (addrs.isArray() && addrs.size() == 1 && addrs[0].isStr()) {
        addrOut = QString::fromStdString(addrs[0].get_str());
        return true;
    }
    const UniValue& singleAddr = find_value(spkObj, "address");
    if (singleAddr.isStr()) {
        addrOut = QString::fromStdString(singleAddr.get_str());
        return true;
    }
    errOut = QStringLiteral("PSBT contains non-standard output without a single destination address");
    return false;
}

} // namespace

SharedMNController::SharedMNController(WalletModel* walletModel, QObject* parent)
    : QObject(parent), m_walletModel(walletModel)
{
}

SharedMNController::~SharedMNController()
{
    m_pendingUnlocks.clear();
}

void SharedMNController::setWalletModel(WalletModel* model)
{
    m_walletModel = model;
}

void SharedMNController::callRpc(const QString& method,
                                 const UniValue& params,
                                 RpcCallback callback,
                                 std::shared_ptr<WalletModel::UnlockContext> unlockCtx)
{
    const quint64 reqId = m_nextReqId++;
    if (unlockCtx) {
        m_pendingUnlocks.insert(reqId, std::move(unlockCtx));
    }

    QPointer<SharedMNController> self(this);
    auto* task = new RpcWorkerRunnable(
        method,
        params,
        [self, reqId, callback](bool ok, const UniValue& res, const QString& rawErr) {
            if (!self) return;
            QMetaObject::invokeMethod(
                self.data(),
                [self, reqId, callback, ok, res, rawErr]() {
                    if (!self) return;
                    const QString friendlyErr = ok ? QString() : formatRpcErrorForUser(rawErr);
                    if (callback) {
                        callback(ok, res, friendlyErr);
                    }
                    // Release UnlockContext on GUI thread AFTER callback completes.
                    self->m_pendingUnlocks.remove(reqId);
                },
                Qt::QueuedConnection);
        });
    QThreadPool::globalInstance()->start(task);
}

UniValue SharedMNController::participantsToRpcJson(const QVector<SharedMNParticipantEntry>& participants)
{
    UniValue arr(UniValue::VARR);
    for (const SharedMNParticipantEntry& p : participants) {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("pubkey", p.pubkey.trimmed().toLower().toStdString()));
        obj.push_back(Pair("payout", p.payoutAddress.trimmed().toStdString()));
        obj.push_back(Pair("share_bps", p.shareBps));
        arr.push_back(obj);
    }
    return arr;
}

UniValue SharedMNController::payeesToRpcJson(const QVector<SharedMNParticipantEntry>& participants)
{
    UniValue arr(UniValue::VARR);
    for (const SharedMNParticipantEntry& p : participants) {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("address", p.payoutAddress.trimmed().toStdString()));
        obj.push_back(Pair("share_bps", p.shareBps));
        arr.push_back(obj);
    }
    return arr;
}

UniValue SharedMNController::amountValueFromSat(qint64 sat)
{
    return UniValue(UniValue::VNUM, FormatMoney(static_cast<CAmount>(sat)));
}

void SharedMNController::generateParticipantIdentity(RpcCallback callback)
{
    QPointer<SharedMNController> self(this);
    UniValue addrParams(UniValue::VARR);
    addrParams.push_back("");
    addrParams.push_back("bech32");
    callRpc(QStringLiteral("getnewaddress"), addrParams, [self, callback](bool ok, const UniValue& addrRes, const QString& err) {
        if (!self) return;
        if (!ok || !addrRes.isStr()) {
            if (callback) callback(false, UniValue(UniValue::VNULL), ok ? tr("Unexpected getnewaddress response") : err);
            return;
        }
        const std::string addrStr = addrRes.get_str();
        UniValue valParams(UniValue::VARR);
        valParams.push_back(addrStr);
        self->callRpc(QStringLiteral("validateaddress"), valParams, [callback, addrStr](bool vOk, const UniValue& valRes, const QString& vErr) {
            if (!vOk || !valRes.isObject()) {
                if (callback) callback(false, UniValue(UniValue::VNULL), vOk ? tr("Unexpected validateaddress response") : vErr);
                return;
            }
            const UniValue& pkVal = find_value(valRes, "pubkey");
            if (!pkVal.isStr() || pkVal.get_str().size() != 66) {
                if (callback) callback(false, UniValue(UniValue::VNULL), tr("Address did not expose a compressed 33-byte public key"));
                return;
            }
            UniValue out(UniValue::VOBJ);
            out.push_back(Pair("address", addrStr));
            out.push_back(Pair("pubkey", pkVal.get_str()));
            if (callback) callback(true, out, QString());
        });
    });
}

void SharedMNController::listSpendableUtxos(int minConfs, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(minConfs);
    params.push_back(9999999);
    callRpc(QStringLiteral("listunspent"), params, std::move(callback));
}

void SharedMNController::getTxOut(const QString& txid, int vout, bool includeMempool, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(txid.trimmed().toStdString());
    params.push_back(vout);
    params.push_back(UniValue(includeMempool));
    callRpc(QStringLiteral("gettxout"), params, std::move(callback));
}

void SharedMNController::publishOffer(const QString& fundsTxid,
                                      int fundsVout,
                                      const QVector<int>& slotSharesBps,
                                      quint32 csvLock,
                                      int adminM,
                                      int openSlots,
                                      qint64 lifetimeSecs,
                                      const QString& contact,
                                      qint64 refundFeeSat,
                                      std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                      RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("publishoffer");
    params.push_back(fundsTxid.trimmed().toStdString());
    params.push_back(fundsVout);
    UniValue sharesArr(UniValue::VARR);
    for (int bps : slotSharesBps) sharesArr.push_back(bps);
    params.push_back(sharesArr);

    UniValue opts(UniValue::VOBJ);
    opts.push_back(Pair("csv_lock", static_cast<int64_t>(csvLock)));
    opts.push_back(Pair("admin_m", adminM));
    opts.push_back(Pair("open_slots", openSlots));
    opts.push_back(Pair("lifetime_secs", static_cast<int64_t>(lifetimeSecs)));
    opts.push_back(Pair("refund_fee_sat", static_cast<int64_t>(refundFeeSat)));
    if (!contact.trimmed().isEmpty()) {
        opts.push_back(Pair("contact", contact.trimmed().left(64).toStdString()));
    }
    params.push_back(opts);

    callRpc(QStringLiteral("sharedmn"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::importOffer(const QString& packageText, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("importoffer");
    params.push_back(packageText.trimmed().toStdString());
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::listOffers(RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("listoffers");
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::getOffer(const QString& offerId, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("getoffer");
    params.push_back(offerId.trimmed().toStdString());
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::createOrVerifyVault(bool fVerify,
                                             quint32 csvLock,
                                             int adminM,
                                             const QVector<SharedMNParticipantEntry>& participants,
                                             const QString& expectedTaprootAddr,
                                             qint64 collateralSat,
                                             qint64 refundFeeSat,
                                             RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(fVerify ? "verify_vault" : "create_vault");
    params.push_back("trustless");
    params.push_back(static_cast<int64_t>(csvLock));
    params.push_back(adminM);
    params.push_back(participantsToRpcJson(participants));
    if (fVerify) {
        params.push_back(expectedTaprootAddr.trimmed().toStdString());
    }
    params.push_back(amountValueFromSat(collateralSat));
    params.push_back(static_cast<int64_t>(refundFeeSat));
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::createPsbt(const UniValue& inputsArr, const UniValue& outputsObj, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(inputsArr);
    params.push_back(outputsObj);
    callRpc(QStringLiteral("createpsbt"), params, std::move(callback));
}

void SharedMNController::utxoUpdatePsbt(const QString& psbtBase64, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(psbtBase64.trimmed().toStdString());
    callRpc(QStringLiteral("utxoupdatepsbt"), params, std::move(callback));
}

void SharedMNController::decodePsbt(const QString& psbtBase64, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(psbtBase64.trimmed().toStdString());
    callRpc(QStringLiteral("decodepsbt"), params, std::move(callback));
}

void SharedMNController::walletProcessPsbt(const QString& psbtBase64,
                                           bool sign,
                                           std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                           RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(psbtBase64.trimmed().toStdString());
    params.push_back(UniValue(sign));
    params.push_back("ALL");
    callRpc(QStringLiteral("walletprocesspsbt"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::combinePsbt(const QStringList& psbts, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(StringListToUniArray(psbts));
    callRpc(QStringLiteral("combinepsbt"), params, std::move(callback));
}

void SharedMNController::finalizePsbt(const QString& psbtBase64, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(psbtBase64.trimmed().toStdString());
    params.push_back(UniValue(true));
    callRpc(QStringLiteral("finalizepsbt"), params, std::move(callback));
}

void SharedMNController::sendRawTransaction(const QString& txHex, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back(txHex.trimmed().toStdString());
    callRpc(QStringLiteral("sendrawtransaction"), params, std::move(callback));
}

void SharedMNController::protxRegisterSharedPrepare(const QString& colTxid,
                                                    int colVout,
                                                    const QString& service,
                                                    const QString& ownerPubKey,
                                                    const QString& opBlsPub,
                                                    const QString& voteAddr,
                                                    int opRewardBps,
                                                    const QVector<SharedMNParticipantEntry>& participants,
                                                    const QString& opBlsPoP,
                                                    RpcCallback callback)
{
    UniValue authObj(UniValue::VOBJ);
    authObj.push_back(Pair("mode", "prepare"));

    UniValue params(UniValue::VARR);
    params.push_back("register_shared");
    params.push_back(colTxid.trimmed().toStdString());
    params.push_back(colVout);
    params.push_back(service.trimmed().toStdString());
    params.push_back(ownerPubKey.trimmed().toStdString());
    params.push_back(opBlsPub.trimmed().toStdString());
    params.push_back(voteAddr.trimmed().toStdString());
    params.push_back(opRewardBps);
    params.push_back(payeesToRpcJson(participants));
    params.push_back(authObj);
    if (!opBlsPoP.trimmed().isEmpty()) {
        params.push_back(opBlsPoP.trimmed().toStdString());
    }
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::protxRegisterSharedKeypath(const QString& colTxid,
                                                    int colVout,
                                                    const QString& service,
                                                    const QString& ownerPubKey,
                                                    const QString& opBlsPub,
                                                    const QString& voteAddr,
                                                    int opRewardBps,
                                                    const QVector<SharedMNParticipantEntry>& participants,
                                                    const QString& txHex,
                                                    const QString& signature64Hex,
                                                    const QString& opBlsPoP,
                                                    RpcCallback callback)
{
    UniValue authObj(UniValue::VOBJ);
    authObj.push_back(Pair("mode", "keypath"));
    authObj.push_back(Pair("txHex", txHex.trimmed().toStdString()));
    authObj.push_back(Pair("signature", signature64Hex.trimmed().toStdString()));

    UniValue params(UniValue::VARR);
    params.push_back("register_shared");
    params.push_back(colTxid.trimmed().toStdString());
    params.push_back(colVout);
    params.push_back(service.trimmed().toStdString());
    params.push_back(ownerPubKey.trimmed().toStdString());
    params.push_back(opBlsPub.trimmed().toStdString());
    params.push_back(voteAddr.trimmed().toStdString());
    params.push_back(opRewardBps);
    params.push_back(payeesToRpcJson(participants));
    params.push_back(authObj);
    if (!opBlsPoP.trimmed().isEmpty()) {
        params.push_back(opBlsPoP.trimmed().toStdString());
    }
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::protxUpdateRegistrarPrepare(const QString& proTxHash,
                                                     const QString& opBlsPub,
                                                     const QString& voteAddr,
                                                     const QString& leafScriptHex,
                                                     const QString& opBlsPoP,
                                                     RpcCallback callback)
{
    UniValue authObj(UniValue::VOBJ);
    authObj.push_back(Pair("mode", "prepare"));
    authObj.push_back(Pair("leafScript", leafScriptHex.trimmed().toStdString()));

    UniValue params(UniValue::VARR);
    params.push_back("update_registrar_shared");
    params.push_back(proTxHash.trimmed().toStdString());
    params.push_back(opBlsPub.trimmed().toStdString());
    params.push_back(voteAddr.trimmed().toStdString());
    params.push_back(authObj);
    if (!opBlsPoP.trimmed().isEmpty()) {
        params.push_back(opBlsPoP.trimmed().toStdString());
    }
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::protxUpdateRegistrarTapscript(const QString& proTxHash,
                                                       const QString& opBlsPub,
                                                       const QString& voteAddr,
                                                       const QString& txHex,
                                                       const QString& leafScriptHex,
                                                       const QString& controlBlockHex,
                                                       const QStringList& signatures,
                                                       const QString& opBlsPoP,
                                                       RpcCallback callback)
{
    UniValue authObj(UniValue::VOBJ);
    authObj.push_back(Pair("mode", "tapscript"));
    authObj.push_back(Pair("txHex", txHex.trimmed().toStdString()));
    authObj.push_back(Pair("leafScript", leafScriptHex.trimmed().toStdString()));
    authObj.push_back(Pair("controlBlock", controlBlockHex.trimmed().toStdString()));
    authObj.push_back(Pair("signatures", StringListToUniArray(signatures)));

    UniValue params(UniValue::VARR);
    params.push_back("update_registrar_shared");
    params.push_back(proTxHash.trimmed().toStdString());
    params.push_back(opBlsPub.trimmed().toStdString());
    params.push_back(voteAddr.trimmed().toStdString());
    params.push_back(authObj);
    if (!opBlsPoP.trimmed().isEmpty()) {
        params.push_back(opBlsPoP.trimmed().toStdString());
    }
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::protxInfo(const QString& proTxHash, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("info");
    params.push_back(proTxHash.trimmed().toStdString());
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::protxListDetailed(RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("list");
    params.push_back("detailed");
    callRpc(QStringLiteral("protx"), params, std::move(callback));
}

void SharedMNController::signProTxLeaf(const QString& signHashHex,
                                       const QString& leafScriptHex,
                                       const QString& controlBlockHex,
                                       const QString& signerPubKey,
                                       const QStringList& existingSigs,
                                       std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                       RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("sign_protx_leaf");
    params.push_back(signHashHex.trimmed().toStdString());
    params.push_back(leafScriptHex.trimmed().toStdString());
    params.push_back(controlBlockHex.trimmed().toStdString());
    params.push_back(signerPubKey.trimmed().toStdString());
    if (!existingSigs.isEmpty()) {
        params.push_back(StringListToUniArray(existingSigs));
    }
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::musig2NonceGen(const QString& signerPubKey,
                                        const QString& msg32Hex,
                                        const QStringList& sortedPubKeys,
                                        const QString& merkleRootHex,
                                        std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                        RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("nonce_gen");
    params.push_back(signerPubKey.trimmed().toStdString());
    params.push_back(msg32Hex.trimmed().toStdString());
    params.push_back(StringListToUniArray(sortedPubKeys));
    if (!merkleRootHex.trimmed().isEmpty()) {
        params.push_back(merkleRootHex.trimmed().toStdString());
    }
    callRpc(QStringLiteral("musig2"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::musig2PartialSign(const QString& nonceHandle,
                                           const QString& signerPubKey,
                                           const QString& msg32Hex,
                                           const QStringList& sortedPubKeys,
                                           const QStringList& pubNonces,
                                           const QString& merkleRootHex,
                                           std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                           RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("partial_sign");
    params.push_back(nonceHandle.trimmed().toStdString());
    params.push_back(signerPubKey.trimmed().toStdString());
    params.push_back(msg32Hex.trimmed().toStdString());
    params.push_back(StringListToUniArray(sortedPubKeys));
    params.push_back(StringListToUniArray(pubNonces));
    if (!merkleRootHex.trimmed().isEmpty()) {
        params.push_back(merkleRootHex.trimmed().toStdString());
    }
    callRpc(QStringLiteral("musig2"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::musig2Aggregate(const QStringList& sortedPubKeys,
                                         const QStringList& pubNonces,
                                         const QString& msg32Hex,
                                         const QStringList& partialSigs,
                                         const QString& merkleRootHex,
                                         RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("aggregate");
    params.push_back(StringListToUniArray(sortedPubKeys));
    params.push_back(StringListToUniArray(pubNonces));
    params.push_back(msg32Hex.trimmed().toStdString());
    params.push_back(StringListToUniArray(partialSigs));
    if (!merkleRootHex.trimmed().isEmpty()) {
        params.push_back(merkleRootHex.trimmed().toStdString());
    }
    callRpc(QStringLiteral("musig2"), params, std::move(callback));
}

void SharedMNController::buildCoopExit(const QString& colTxid,
                                       int colVout,
                                       quint32 csvLock,
                                       int adminM,
                                       const QVector<SharedMNParticipantEntry>& participants,
                                       qint64 refundFeeSat,
                                       qint64 collateralSat,
                                       RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("build_coop_exit");
    params.push_back(colTxid.trimmed().toStdString());
    params.push_back(colVout);
    params.push_back(static_cast<int64_t>(csvLock));
    params.push_back(adminM);
    params.push_back(participantsToRpcJson(participants));
    params.push_back(static_cast<int64_t>(refundFeeSat));
    params.push_back(amountValueFromSat(collateralSat));
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::finalizeCoopExit(const QString& txHex, const QString& sig64Hex, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("finalize_coop_exit");
    params.push_back(txHex.trimmed().toStdString());
    params.push_back(sig64Hex.trimmed().toStdString());
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::buildCtvExit(const QString& colTxid,
                                      int colVout,
                                      quint32 csvLock,
                                      int adminM,
                                      const QVector<SharedMNParticipantEntry>& participants,
                                      qint64 refundFeeSat,
                                      bool signWithWallet,
                                      qint64 collateralSat,
                                      std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                      RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("build_ctv_exit");
    params.push_back(colTxid.trimmed().toStdString());
    params.push_back(colVout);
    params.push_back(static_cast<int64_t>(csvLock));
    params.push_back(adminM);
    params.push_back(participantsToRpcJson(participants));
    params.push_back(static_cast<int64_t>(refundFeeSat));
    params.push_back(UniValue(signWithWallet));
    params.push_back(amountValueFromSat(collateralSat));
    params.push_back("trustless");
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback), std::move(unlockCtx));
}

bool SharedMNController::auditFundingPsbt(const UniValue& decodedPsbt,
                                          const SharedMNSession& session,
                                          const QString& myPubKey,
                                          QString& summaryOut,
                                          QString& errOut)
{
    if (!decodedPsbt.isObject()) {
        errOut = QStringLiteral("Invalid decoded PSBT payload");
        return false;
    }
    if (!session.vault.isPopulated() || !session.vault.verifiedLocally) {
        errOut = QStringLiteral("Vault must be independently verified locally before auditing PSBT");
        return false;
    }
    const int myIdx = session.findParticipantIndex(myPubKey);
    if (myIdx < 0) {
        errOut = QStringLiteral("Local participant key is not part of this session");
        return false;
    }
    const SharedMNParticipantEntry& me = session.participants[myIdx];
    if (!me.hasFundingInput()) {
        errOut = QStringLiteral("Local funding UTXO has not been set");
        return false;
    }

    const UniValue& txObj = find_value(decodedPsbt, "tx");
    const UniValue& vinArr = find_value(txObj, "vin");
    const UniValue& voutArr = find_value(txObj, "vout");
    const UniValue& psbtInputs = find_value(decodedPsbt, "inputs");
    if (!txObj.isObject() || !vinArr.isArray() || !voutArr.isArray() || !psbtInputs.isArray() ||
        vinArr.size() != psbtInputs.size() || voutArr.empty()) {
        errOut = QStringLiteral("Malformed PSBT transaction structure");
        return false;
    }

    // Check 1 & 3: Outputs must contain exact collateral to verified vault + ONLY known change addresses
    QSet<QString> knownChangeAddrs;
    for (const SharedMNParticipantEntry& p : session.participants) {
        if (!p.changeAddress.trimmed().isEmpty()) {
            knownChangeAddrs.insert(p.changeAddress.trimmed());
        }
    }

    int vaultMatchCount = 0;
    qint64 myChangeOutSat = 0;
    qint64 totalOutSat = 0;
    QSet<QString> seenChangeAddrs;
    for (size_t i = 0; i < voutArr.size(); ++i) {
        QString outAddr;
        qint64 outSat = 0;
        if (!ExtractSingleAddressAndSatFromTxOut(voutArr[i], outAddr, outSat, errOut)) {
            return false;
        }
        if (outSat <= 0) {
            errOut = QStringLiteral("PSBT contains zero or negative output amount");
            return false;
        }
        totalOutSat += outSat;
        if (outAddr == session.vault.taprootAddress) {
            if (outSat != session.collateralSat) {
                errOut = QStringLiteral("Vault output amount (%1 sat) differs from agreed collateral (%2 sat)")
                             .arg(outSat)
                             .arg(session.collateralSat);
                return false;
            }
            ++vaultMatchCount;
        } else if (knownChangeAddrs.contains(outAddr)) {
            if (seenChangeAddrs.contains(outAddr)) {
                errOut = QStringLiteral("Duplicate change output to %1").arg(outAddr);
                return false;
            }
            seenChangeAddrs.insert(outAddr);
            if (!me.changeAddress.trimmed().isEmpty() && outAddr == me.changeAddress.trimmed()) {
                myChangeOutSat += outSat;
            }
        } else {
            errOut = QStringLiteral("Unknown output address detected in PSBT: %1").arg(outAddr);
            return false;
        }
    }
    if (vaultMatchCount != 1) {
        errOut = QStringLiteral("PSBT must pay verified vault address %1 exactly once (found %2)")
                     .arg(session.vault.taprootAddress)
                     .arg(vaultMatchCount);
        return false;
    }

    // Check 2: Verify local input is included with exact UTXO value and net outflow matches share + fee buffer
    bool foundMyInput = false;
    qint64 totalInSat = 0;
    for (size_t i = 0; i < vinArr.size(); ++i) {
        const QString inTxid = QString::fromStdString(find_value(vinArr[i], "txid").get_str()).toLower();
        const int inVout = find_value(vinArr[i], "vout").isNum() ? find_value(vinArr[i], "vout").get_int() : -1;

        qint64 inputSat = -1;
        const UniValue& witUtxo = find_value(psbtInputs[i], "witness_utxo");
        if (witUtxo.isObject() && !find_value(witUtxo, "amount").isNull()) {
            try {
                inputSat = AmountFromValue(find_value(witUtxo, "amount"));
            } catch (...) {
                errOut = QStringLiteral("Invalid witness_utxo amount in PSBT input %1").arg(static_cast<int>(i));
                return false;
            }
        } else {
            const UniValue& nonWit = find_value(psbtInputs[i], "non_witness_utxo");
            const UniValue& prevVoutArr = nonWit.isObject() ? find_value(nonWit, "vout") : NullUniValue;
            if (prevVoutArr.isArray() && inVout >= 0 && static_cast<size_t>(inVout) < prevVoutArr.size()) {
                const UniValue& prevVal = find_value(prevVoutArr[inVout], "value");
                if (!prevVal.isNull()) {
                    try {
                        inputSat = AmountFromValue(prevVal);
                    } catch (...) {
                        errOut = QStringLiteral("Invalid non_witness_utxo amount in PSBT input %1").arg(static_cast<int>(i));
                        return false;
                    }
                }
            }
        }
        if (inputSat <= 0) {
            errOut = QStringLiteral("PSBT input %1 is missing UTXO amount metadata (run utxoupdatepsbt)").arg(static_cast<int>(i));
            return false;
        }
        totalInSat += inputSat;

        if (inTxid == me.fundingTxid.trimmed().toLower() && inVout == me.fundingVout) {
            if (inputSat != me.fundingAmountSat) {
                errOut = QStringLiteral("Your PSBT input value (%1 sat) differs from selected UTXO (%2 sat)")
                             .arg(inputSat)
                             .arg(me.fundingAmountSat);
                return false;
            }
            foundMyInput = true;
        }
    }
    if (!foundMyInput) {
        errOut = QStringLiteral("Your selected funding UTXO (%1:%2) is missing from the PSBT")
                     .arg(me.fundingTxid.left(12))
                     .arg(me.fundingVout);
        return false;
    }

    const qint64 txFeeSat = totalInSat - totalOutSat;
    static constexpr qint64 MAX_AUDIT_TX_FEE_SAT = 5000000; // 0.05 KRISTA cap
    if (txFeeSat <= 0 || txFeeSat > MAX_AUDIT_TX_FEE_SAT) {
        errOut = QStringLiteral("Total PSBT fee (%1 sat) is outside safe bounds (1..%2 sat)")
                     .arg(txFeeSat)
                     .arg(MAX_AUDIT_TX_FEE_SAT);
        return false;
    }

    const qint64 myExpectedShareSat = session.shareAmountForBps(me.shareBps);
    const qint64 myNetOutflowSat = me.fundingAmountSat - myChangeOutSat;
    const qint64 myFeePaidSat = myNetOutflowSat - myExpectedShareSat;
    if (myFeePaidSat < 0 || myFeePaidSat > MAX_AUDIT_TX_FEE_SAT) {
        errOut = QStringLiteral("Your net PSBT outflow (%1 KRISTA) deviates from share (%2 KRISTA)")
                     .arg(BitcoinUnits::format(BitcoinUnits::PIV, myNetOutflowSat))
                     .arg(BitcoinUnits::format(BitcoinUnits::PIV, myExpectedShareSat));
        return false;
    }

    summaryOut = QStringLiteral(
        "✓ Kasa çıktısı: %1 KRISTA → %2\n"
        "✓ Senin girdin: %3 KRISTA | Para üstü: %4 KRISTA\n"
        "✓ Net çıkışın: %5 KRISTA (Pay: %6 + Ağ ücreti payı: %7)\n"
        "✓ Bilinmeyen veya fazladan çıktı yok (toplam %8 çıktı doğrulandı).")
                     .arg(BitcoinUnits::format(BitcoinUnits::PIV, session.collateralSat),
                          session.vault.taprootAddress,
                          BitcoinUnits::format(BitcoinUnits::PIV, me.fundingAmountSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myChangeOutSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myNetOutflowSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myExpectedShareSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myFeePaidSat))
                     .arg(static_cast<int>(voutArr.size()));
    return true;
}

QString SharedMNController::formatRpcErrorForUser(const QString& rawError)
{
    if (rawError.contains(QStringLiteral("Unknown, evicted, or already-used nonce_handle"), Qt::CaseInsensitive)) {
        return tr("MuSig2 nonce handle is no longer in memory (wallet closed, locked, or already used). Restart Round 1.");
    }
    if (rawError.contains(QStringLiteral("unlock"), Qt::CaseInsensitive) ||
        rawError.contains(QStringLiteral("passphrase"), Qt::CaseInsensitive) ||
        rawError.contains(QStringLiteral("wallet is locked"), Qt::CaseInsensitive)) {
        return tr("Wallet is locked. Please unlock your wallet with your passphrase and retry.");
    }
    if (rawError.contains(QStringLiteral("non-BIP68-final"), Qt::CaseInsensitive)) {
        return tr("CSV timelock has not matured yet. Wait until the required block confirmations are reached.");
    }
    return rawError;
}
