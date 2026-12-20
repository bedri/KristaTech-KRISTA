// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmncontroller.h"

#include "base58.h"
#include "chainparams.h"
#include "core_io.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmn.h"
#include "netbase.h"
#include "qt/bitcoinunits.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "streams.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"
#include "version.h"
#ifdef ENABLE_WALLET
#include "script/ismine.h"
#include "wallet/wallet.h"
#endif

#include <QCoreApplication>
#include <QMap>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QSet>
#include <QThreadPool>

#include <algorithm>
#include <exception>
#include <map>
#include <set>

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
    m_alive->store(false);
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
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    auto* task = new RpcWorkerRunnable(
        method,
        params,
        [alive, callback = std::move(callback), unlockCtx = std::move(unlockCtx)](
            bool ok, const UniValue& res, const QString& rawErr) mutable {
            QCoreApplication* app = QCoreApplication::instance();
            if (!app) {
                return;
            }
            // Release UnlockContext strictly on the GUI thread AFTER the callback completes.
            QMetaObject::invokeMethod(
                app,
                [alive, callback = std::move(callback), unlockCtx = std::move(unlockCtx), ok, res, rawErr]() mutable {
                    if (alive->load() && callback) {
                        const QString friendlyErr = ok ? QString() : formatRpcErrorForUser(rawErr);
                        callback(ok, res, friendlyErr);
                    }
                    unlockCtx.reset();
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

void SharedMNController::cancelOffer(const QString& offerId,
                                     std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                     RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("canceloffer");
    params.push_back(offerId.trimmed().toStdString());
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::sendJoinRequest(const QString& offerId,
                                         int slotIndex,
                                         const QString& fundsTxid,
                                         int fundsVout,
                                         const QString& participantPubKey,
                                         const QString& payoutAddress,
                                         const QString& contact,
                                         std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                         RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("joinrequest");
    params.push_back(offerId.trimmed().toStdString());
    params.push_back(slotIndex);
    params.push_back(fundsTxid.trimmed().toStdString());
    params.push_back(fundsVout);
    params.push_back(participantPubKey.trimmed().toStdString());
    params.push_back(payoutAddress.trimmed().toStdString());
    if (!contact.trimmed().isEmpty()) {
        params.push_back(contact.trimmed().left(64).toStdString());
    }
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::listJoinRequests(const QString& offerIdFilter, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("listjoinrequests");
    if (!offerIdFilter.trimmed().isEmpty()) {
        params.push_back(offerIdFilter.trimmed().toStdString());
    }
    callRpc(QStringLiteral("sharedmn"), params, std::move(callback));
}

void SharedMNController::importJoinRequest(const QString& packageText, RpcCallback callback)
{
    UniValue params(UniValue::VARR);
    params.push_back("importjoinrequest");
    params.push_back(packageText.trimmed().toStdString());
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
                                           RpcCallback callback,
                                           const QStringList& signOutpoints)
{
    UniValue params(UniValue::VARR);
    params.push_back(psbtBase64.trimmed().toStdString());
    params.push_back(UniValue(sign));
    params.push_back("ALL");
    if (!signOutpoints.isEmpty()) {
        params.push_back(UniValue(true));
        params.push_back(StringListToUniArray(signOutpoints));
    }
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
                                                    std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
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
    callRpc(QStringLiteral("protx"), params, std::move(callback), std::move(unlockCtx));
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
                                                    std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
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
    callRpc(QStringLiteral("protx"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::protxUpdateRegistrarPrepare(const QString& proTxHash,
                                                     const QString& opBlsPub,
                                                     const QString& voteAddr,
                                                     const QString& leafScriptHex,
                                                     const QString& opBlsPoP,
                                                     std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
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
    callRpc(QStringLiteral("protx"), params, std::move(callback), std::move(unlockCtx));
}

void SharedMNController::protxUpdateRegistrarTapscript(const QString& proTxHash,
                                                       const QString& opBlsPub,
                                                       const QString& voteAddr,
                                                       const QString& txHex,
                                                       const QString& leafScriptHex,
                                                       const QString& controlBlockHex,
                                                       const QStringList& signatures,
                                                       const QString& opBlsPoP,
                                                       std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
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
    callRpc(QStringLiteral("protx"), params, std::move(callback), std::move(unlockCtx));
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

namespace {

bool IsHexStrFixedLen(const QString& hex, int expectedLen)
{
    const std::string s = hex.trimmed().toStdString();
    return static_cast<int>(s.size()) == expectedLen && IsHex(s);
}

#ifdef ENABLE_WALLET
bool IsPsbtInputOwnedByLocalWallet(const COutPoint& prevout, const UniValue& psbtInputObj, bool& isLockedOut)
{
    isLockedOut = false;
    if (!pwalletMain) {
        return false;
    }
    LOCK(pwalletMain->cs_wallet);
    isLockedOut = pwalletMain->IsLockedCoin(prevout.hash, prevout.n);
    const auto it = pwalletMain->mapWallet.find(prevout.hash);
    if (it != pwalletMain->mapWallet.end() && prevout.n < it->second.vout.size()) {
        if (pwalletMain->IsMine(it->second.vout[prevout.n]) != ISMINE_NO) {
            return true;
        }
    }
    auto checkSpkHex = [](const UniValue& spkObj) -> bool {
        if (!spkObj.isObject()) return false;
        const UniValue& hexVal = find_value(spkObj, "hex");
        if (!hexVal.isStr() || hexVal.get_str().empty() || (hexVal.get_str().size() % 2) != 0 || !IsHex(hexVal.get_str())) {
            return false;
        }
        const std::vector<unsigned char> raw = ParseHex(hexVal.get_str());
        if (raw.empty()) return false;
        const CScript spk(raw.begin(), raw.end());
        return IsMine(*pwalletMain, spk) != ISMINE_NO;
    };
    const UniValue& witUtxo = find_value(psbtInputObj, "witness_utxo");
    if (witUtxo.isObject() && checkSpkHex(find_value(witUtxo, "scriptPubKey"))) {
        return true;
    }
    const UniValue& nonWit = find_value(psbtInputObj, "non_witness_utxo");
    const UniValue& voutArr = nonWit.isObject() ? find_value(nonWit, "vout") : NullUniValue;
    if (voutArr.isArray() && prevout.n < voutArr.size()) {
        if (checkSpkHex(find_value(voutArr[prevout.n], "scriptPubKey"))) {
            return true;
        }
    }
    return false;
}
#endif

} // namespace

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

    // Build expected unique funding input & change address tables from session participants
    QMap<QString, int> expectedInputs;
    QMap<QString, int> changeAddrOwner;
    for (int idx = 0; idx < session.participants.size(); ++idx) {
        const SharedMNParticipantEntry& p = session.participants[idx];
        if (!p.hasFundingInput()) {
            errOut = QStringLiteral("Participant %1 funding input has not been set").arg(p.pubkey.left(12));
            return false;
        }
        const QString inKey = QStringLiteral("%1:%2").arg(p.fundingTxid.trimmed().toLower()).arg(p.fundingVout);
        if (expectedInputs.contains(inKey)) {
            errOut = QStringLiteral("Duplicate declared funding input %1 in session").arg(inKey);
            return false;
        }
        expectedInputs.insert(inKey, idx);
        const QString chgAddr = p.changeAddress.trimmed();
        if (!chgAddr.isEmpty()) {
            if (changeAddrOwner.contains(chgAddr)) {
                errOut = QStringLiteral("Duplicate participant change address %1 in session").arg(chgAddr);
                return false;
            }
            changeAddrOwner.insert(chgAddr, idx);
        }
    }

    // Check 1 & 3: Outputs must contain exact collateral to verified vault + ONLY known change addresses within contribution bounds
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
        } else if (changeAddrOwner.contains(outAddr)) {
            if (seenChangeAddrs.contains(outAddr)) {
                errOut = QStringLiteral("Duplicate change output to %1").arg(outAddr);
                return false;
            }
            seenChangeAddrs.insert(outAddr);
            const int ownerIdx = changeAddrOwner.value(outAddr);
            const SharedMNParticipantEntry& ownerPart = session.participants[ownerIdx];
            const qint64 maxExpectedChange = ownerPart.fundingAmountSat - session.shareAmountForBps(ownerPart.shareBps);
            if (outSat > maxExpectedChange) {
                errOut = QStringLiteral("Participant change output to %1 (%2 sat) exceeds contribution surplus (%3 sat)")
                             .arg(outAddr)
                             .arg(outSat)
                             .arg(maxExpectedChange);
                return false;
            }
            if (ownerIdx == myIdx) {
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

    // Check 2: Audit EVERY input — reject duplicates, unknown inputs, extra local wallet inputs, or locked collaterals
    bool foundMyInput = false;
    qint64 totalInSat = 0;
    QSet<QString> seenInputs;
    const QString myInputKey = QStringLiteral("%1:%2").arg(me.fundingTxid.trimmed().toLower()).arg(me.fundingVout);
    for (size_t i = 0; i < vinArr.size(); ++i) {
        const UniValue& txidVal = find_value(vinArr[i], "txid");
        const UniValue& voutVal = find_value(vinArr[i], "vout");
        const QString inTxid = txidVal.isStr() ? QString::fromStdString(txidVal.get_str()).trimmed().toLower() : QString();
        const int inVout = voutVal.isNum() ? voutVal.get_int() : -1;
        if (!IsHexStrFixedLen(inTxid, 64) || inVout < 0) {
            errOut = QStringLiteral("Malformed outpoint in PSBT input %1").arg(static_cast<int>(i));
            return false;
        }
        const QString inKey = QStringLiteral("%1:%2").arg(inTxid).arg(inVout);
        if (seenInputs.contains(inKey)) {
            errOut = QStringLiteral("Duplicate input outpoint %1 detected in PSBT").arg(inKey);
            return false;
        }
        seenInputs.insert(inKey);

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

#ifdef ENABLE_WALLET
        {
            bool isLocked = false;
            const COutPoint prevout(uint256S(inTxid.toStdString()), static_cast<uint32_t>(inVout));
            const bool isMineInput = IsPsbtInputOwnedByLocalWallet(prevout, psbtInputs[i], isLocked);
            if (inKey != myInputKey && (isMineInput || isLocked)) {
                errOut = QStringLiteral("Security violation: PSBT includes unauthorized extra local wallet input %1").arg(inKey);
                return false;
            }
            if (inKey == myInputKey && isLocked) {
                errOut = QStringLiteral("Security violation: funding input %1 is a locked UTXO (e.g. masternode collateral)").arg(inKey);
                return false;
            }
        }
#endif

        if (!expectedInputs.contains(inKey)) {
            errOut = QStringLiteral("Unauthorized extra input detected in PSBT: %1").arg(inKey);
            return false;
        }
        const int partIdx = expectedInputs.value(inKey);
        const SharedMNParticipantEntry& part = session.participants[partIdx];
        if (inputSat != part.fundingAmountSat) {
            errOut = (partIdx == myIdx)
                ? QStringLiteral("Your PSBT input value (%1 sat) differs from selected UTXO (%2 sat)")
                      .arg(inputSat)
                      .arg(me.fundingAmountSat)
                : QStringLiteral("Participant %1 PSBT input value (%2 sat) differs from declared UTXO (%3 sat)")
                      .arg(part.pubkey.left(12))
                      .arg(inputSat)
                      .arg(part.fundingAmountSat);
            return false;
        }
        if (partIdx == myIdx) {
            foundMyInput = true;
        }
    }
    if (!foundMyInput) {
        errOut = QStringLiteral("Your selected funding UTXO (%1:%2) is missing from the PSBT")
                     .arg(me.fundingTxid.left(12))
                     .arg(me.fundingVout);
        return false;
    }
    if (seenInputs.size() != expectedInputs.size()) {
        errOut = QStringLiteral("PSBT input count (%1) does not match declared participant inputs (%2)")
                     .arg(seenInputs.size())
                     .arg(expectedInputs.size());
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
        "✓ Tüm %8 girdi ve %9 çıktı doğrulandı; fazladan/kilitli yerel UTXO yok.")
                     .arg(BitcoinUnits::format(BitcoinUnits::PIV, session.collateralSat),
                          session.vault.taprootAddress,
                          BitcoinUnits::format(BitcoinUnits::PIV, me.fundingAmountSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myChangeOutSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myNetOutflowSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myExpectedShareSat),
                          BitcoinUnits::format(BitcoinUnits::PIV, myFeePaidSat))
                     .arg(vinArr.size())
                     .arg(static_cast<int>(voutArr.size()));
    return true;
}

bool SharedMNController::verifyProRegDraftForSigning(const SharedMNSession& session, QString& errOut)
{
    if (!session.vault.isPopulated() || !session.vault.verifiedLocally) {
        errOut = QStringLiteral("Vault must be independently verified locally before MuSig2 ProRegTx signing");
        return false;
    }
    if (!IsHexStrFixedLen(session.colTxid, 64) || session.colVout < 0) {
        errOut = QStringLiteral("Collateral outpoint is missing or invalid");
        return false;
    }
    if (session.protx.txHex.trimmed().isEmpty() || !IsHexStrFixedLen(session.protx.keyPathMsgHash, 64)) {
        errOut = QStringLiteral("Prepared ProRegTx draft (txHex / keyPathMsgHash) is incomplete");
        return false;
    }

    CTransaction tx;
    if (!DecodeHexTx(tx, session.protx.txHex.trimmed().toStdString(), true) || tx.vin.empty() || tx.vout.empty()) {
        errOut = QStringLiteral("Failed to decode prepared ProRegTx txHex");
        return false;
    }

    const COutPoint colOut(uint256S(session.colTxid.trimmed().toStdString()), static_cast<uint32_t>(session.colVout));
    for (const CTxIn& txin : tx.vin) {
        if (txin.prevout == colOut) {
            errOut = QStringLiteral("Security violation: prepared ProRegTx transaction attempts to spend the shared MN collateral");
            return false;
        }
    }

    size_t opRetCount = 0;
    for (const CTxOut& txout : tx.vout) {
        if (txout.nValue == 0 && !txout.scriptPubKey.empty() && txout.scriptPubKey[0] == OP_RETURN) {
            ++opRetCount;
        }
    }
    if (opRetCount != 1) {
        errOut = QStringLiteral("Prepared ProRegTx must contain exactly one OP_RETURN payload output");
        return false;
    }

    std::vector<unsigned char> vchPayload;
    bool fMalformed = false;
    const dip3::ProTxType proType = dip3::ExtractProTxPayload(tx, vchPayload, fMalformed);
    if (fMalformed || proType != dip3::PROTX_REG) {
        errOut = QStringLiteral("Prepared ProRegTx OP_RETURN payload is missing, malformed, or not PROTX_REG");
        return false;
    }

    dip3::CProRegTx ptx;
    try {
        CDataStream ss(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
        ss >> ptx;
        if (!ss.empty()) {
            errOut = QStringLiteral("Prepared ProRegTx payload has unexpected trailing bytes");
            return false;
        }
    } catch (const std::exception& e) {
        errOut = QStringLiteral("Failed to deserialize ProRegTx payload: %1").arg(QString::fromStdString(e.what()));
        return false;
    }

    if (ptx.nVersion != 3 || ptx.nAuthMode != dip3::PROTX_AUTH_TAPROOT_KEYPATH) {
        errOut = QStringLiteral("Prepared ProRegTx version/authMode must be v3 + Taproot key-path");
        return false;
    }
    if (ptx.collateralOutpoint != colOut) {
        errOut = QStringLiteral("Prepared ProRegTx collateral outpoint does not match session collateral");
        return false;
    }
    const std::string actualOwnerHex = HexStr(ptx.pubKeyOwner.begin(), ptx.pubKeyOwner.end());
    if (actualOwnerHex != session.vault.ownerPubKey.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProRegTx owner key does not match locally verified vault Taproot owner key");
        return false;
    }
    if (static_cast<int>(ptx.nOperatorReward) != session.protx.opRewardBps) {
        errOut = QStringLiteral("Prepared ProRegTx operatorReward differs from agreed session operator fee");
        return false;
    }

    const std::string expectedOpBlsHex = session.protx.opBlsPub.trimmed().toLower().toStdString();
    const std::string actualOpBlsHex = HexStr(ptx.blsPubKeyOperator.begin(), ptx.blsPubKeyOperator.end());
    if (!ptx.blsPubKeyOperator.IsValid() || actualOpBlsHex != expectedOpBlsHex) {
        errOut = QStringLiteral("Prepared ProRegTx operator BLS pubkey does not match agreed operator");
        return false;
    }
    if (!ptx.blsPoP.IsValid() || !ptx.blsPoP.VerifyPoP(ptx.blsPubKeyOperator)) {
        errOut = QStringLiteral("Prepared ProRegTx operator BLS proof-of-possession is invalid");
        return false;
    }
    if (!session.protx.opBlsPoP.trimmed().isEmpty() &&
        HexStr(ptx.blsPoP.begin(), ptx.blsPoP.end()) != session.protx.opBlsPoP.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProRegTx operator BLS PoP does not match session draft");
        return false;
    }

    const CTxDestination voteDest = DecodeDestination(session.protx.voteAddr.trimmed().toStdString());
    const CKeyID* voteKeyId = boost::get<CKeyID>(&voteDest);
    if (!voteKeyId || ptx.keyIDVoting != *voteKeyId) {
        errOut = QStringLiteral("Prepared ProRegTx voting keyID does not match agreed session voting address");
        return false;
    }

    CService expectedService;
    if (!Lookup(session.protx.service.trimmed().toStdString().c_str(), expectedService, Params().GetDefaultPort(), false) ||
        !expectedService.IsValid() || expectedService.GetPort() == 0 || ptx.addr != expectedService) {
        errOut = QStringLiteral("Prepared ProRegTx IP:port does not match agreed session service address");
        return false;
    }

    if (ptx.vPayees.size() != static_cast<size_t>(session.participants.size())) {
        errOut = QStringLiteral("Prepared ProRegTx payee count differs from session participants");
        return false;
    }
    std::map<CScript, uint16_t> expectedPayees;
    uint32_t expectedTotalBps = 0;
    for (const SharedMNParticipantEntry& p : session.participants) {
        const CTxDestination dest = DecodeDestination(p.payoutAddress.trimmed().toStdString());
        if (!IsValidDestination(dest) || p.shareBps <= 0) {
            errOut = QStringLiteral("Invalid participant payout address or share in session");
            return false;
        }
        const CScript spk = GetScriptForDestination(dest);
        if (!expectedPayees.emplace(spk, static_cast<uint16_t>(p.shareBps)).second) {
            errOut = QStringLiteral("Duplicate participant payout script in session");
            return false;
        }
        expectedTotalBps += static_cast<uint32_t>(p.shareBps);
    }
    if (expectedTotalBps != dip3::SHARED_MN_TOTAL_BPS) {
        errOut = QStringLiteral("Session participant shares do not sum to 10000 bps");
        return false;
    }
    std::set<CScript> seenActualPayees;
    for (const dip3::CMasternodePayeeShare& share : ptx.vPayees) {
        auto it = expectedPayees.find(share.scriptPubKey);
        if (it == expectedPayees.end() || it->second != share.nShareBps || !seenActualPayees.insert(share.scriptPubKey).second) {
            errOut = QStringLiteral("Security violation: prepared ProRegTx payees do not match agreed participant shares");
            return false;
        }
    }

    const uint256 actualInputsHash = dip3::CalcProTxInputsHash(tx);
    if (!session.protx.inputsHash.trimmed().isEmpty() &&
        actualInputsHash.ToString() != session.protx.inputsHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProRegTx inputsHash does not match transaction inputs");
        return false;
    }

    ptx.inputsHash = actualInputsHash;
    ptx.vchSig.clear();
    ptx.tapscriptAuth = dip3::CProTxTapscriptAuth();
    const uint256 expectedSignHash = ptx.GetSignHash();
    const uint256 expectedKeyPathHash = dip3::ComputeProTxKeyPathSigHash(expectedSignHash);
    if (HexStr(expectedKeyPathHash.begin(), expectedKeyPathHash.end()) !=
        session.protx.keyPathMsgHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Security violation: ProRegTx keyPathMsgHash does not match verified ProRegTx txHex");
        return false;
    }
    if (!session.protx.signHash.trimmed().isEmpty() &&
        HexStr(expectedSignHash.begin(), expectedSignHash.end()) != session.protx.signHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProRegTx signHash does not match verified ProRegTx payload");
        return false;
    }
    return true;
}

bool SharedMNController::verifyCoopExitDraftForSigning(const SharedMNSession& session, QString& errOut)
{
    if (!session.vault.isPopulated() || !session.vault.verifiedLocally) {
        errOut = QStringLiteral("Vault must be independently verified locally before MuSig2 Cooperative Exit signing");
        return false;
    }
    if (!IsHexStrFixedLen(session.colTxid, 64) || session.colVout < 0) {
        errOut = QStringLiteral("Collateral outpoint is missing or invalid");
        return false;
    }
    if (session.coopExit.txHex.trimmed().isEmpty() || !IsHexStrFixedLen(session.coopExit.keyPathMsgHash, 64)) {
        errOut = QStringLiteral("Prepared Cooperative Exit draft (txHex / keyPathMsgHash) is incomplete");
        return false;
    }

    std::vector<sharedmn::SharedMNParticipant> vParts;
    vParts.reserve(session.participants.size());
    for (const SharedMNParticipantEntry& p : session.participants) {
        if (!IsHexStrFixedLen(p.pubkey, 66)) {
            errOut = QStringLiteral("Invalid compressed participant pubkey in session");
            return false;
        }
        const std::vector<unsigned char> pkBytes = ParseHex(p.pubkey.trimmed().toStdString());
        const CPubKey pubkey(pkBytes.begin(), pkBytes.end());
        if (!pubkey.IsCompressed() || !pubkey.IsFullyValid()) {
            errOut = QStringLiteral("Invalid secp256k1 pubkey in session participants");
            return false;
        }
        const CTxDestination dest = DecodeDestination(p.payoutAddress.trimmed().toStdString());
        if (!IsValidDestination(dest) || p.shareBps <= 0) {
            errOut = QStringLiteral("Invalid participant payout destination or share in session");
            return false;
        }
        sharedmn::SharedMNParticipant sp;
        sp.controlPubKey = pubkey;
        sp.xOnlyPubKey = CXOnlyPubKey(pubkey);
        sp.nShareBps = static_cast<uint16_t>(p.shareBps);
        sp.payoutScript = GetScriptForDestination(dest);
        sp.refundScript = sp.payoutScript;
        vParts.push_back(std::move(sp));
    }

    const qint64 effectiveFee = (session.coopExit.feeSat > 0) ? session.coopExit.feeSat : session.refundFeeSat;
    if (effectiveFee <= 0 || effectiveFee > session.refundFeeSat || effectiveFee > sharedmn::MAX_CTV_REFUND_FEE) {
        errOut = QStringLiteral("Security violation: Cooperative Exit fee (%1 sat) exceeds agreed vault refund fee (%2 sat)")
                     .arg(effectiveFee)
                     .arg(session.refundFeeSat);
        return false;
    }

    sharedmn::SharedMNVault vault;
    std::string strErr;
    if (!sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::TRUSTLESS,
                                       session.csvLock,
                                       static_cast<uint16_t>(session.adminM),
                                       session.collateralSat,
                                       effectiveFee,
                                       vParts,
                                       vault,
                                       strErr)) {
        errOut = QString::fromStdString(strErr);
        return false;
    }

    if (QString::fromStdString(vault.taprootAddress) != session.vault.taprootAddress.trimmed() ||
        HexStr(vault.canonicalOwnerPubKey.begin(), vault.canonicalOwnerPubKey.end()) !=
            session.vault.ownerPubKey.trimmed().toLower().toStdString() ||
        HexStr(vault.merkleRoot.begin(), vault.merkleRoot.end()) !=
            session.vault.merkleRoot.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Security violation: reconstructed vault parameters do not match verified session vault");
        return false;
    }

    const COutPoint colOut(uint256S(session.colTxid.trimmed().toStdString()), static_cast<uint32_t>(session.colVout));
    CMutableTransaction expectedTx;
    uint256 expectedKeyPathSigHash;
    if (!sharedmn::BuildCoopExitTransaction(vault, colOut, expectedTx, expectedKeyPathSigHash, strErr)) {
        errOut = QString::fromStdString(strErr);
        return false;
    }

    CTransaction decodedTx;
    if (!DecodeHexTx(decodedTx, session.coopExit.txHex.trimmed().toStdString(), true)) {
        errOut = QStringLiteral("Failed to decode Cooperative Exit txHex");
        return false;
    }
    if (decodedTx.nVersion != expectedTx.nVersion || decodedTx.nLockTime != expectedTx.nLockTime ||
        decodedTx.vin.size() != 1 || decodedTx.vin[0].prevout != colOut ||
        decodedTx.vin[0].nSequence != expectedTx.vin[0].nSequence ||
        decodedTx.vout.size() != expectedTx.vout.size()) {
        errOut = QStringLiteral("Security violation: Cooperative Exit transaction structure differs from locally derived exit template");
        return false;
    }
    for (size_t i = 0; i < expectedTx.vout.size(); ++i) {
        if (decodedTx.vout[i].scriptPubKey != expectedTx.vout[i].scriptPubKey ||
            decodedTx.vout[i].nValue != expectedTx.vout[i].nValue) {
            errOut = QStringLiteral("Security violation: Cooperative Exit output %1 differs from agreed participant payout")
                         .arg(static_cast<int>(i));
            return false;
        }
    }

    if (HexStr(expectedKeyPathSigHash.begin(), expectedKeyPathSigHash.end()) !=
        session.coopExit.keyPathMsgHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Security violation: Cooperative Exit keyPathMsgHash does not match verified BIP-341 sighash");
        return false;
    }
    if (!session.coopExit.txid.trimmed().isEmpty() &&
        decodedTx.GetHash().ToString() != session.coopExit.txid.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Cooperative Exit txid mismatch");
        return false;
    }
    return true;
}

bool SharedMNController::verifyRotationDraftForSigning(const SharedMNSession& session, QString& errOut)
{
    if (!session.vault.isPopulated() || !session.vault.verifiedLocally) {
        errOut = QStringLiteral("Vault must be independently verified locally before operator rotation signing");
        return false;
    }
    if (!IsHexStrFixedLen(session.rotation.proTxHash, 64) ||
        session.rotation.txHex.trimmed().isEmpty() ||
        !IsHexStrFixedLen(session.rotation.signHash, 64)) {
        errOut = QStringLiteral("Prepared operator rotation draft (proTxHash / txHex / signHash) is incomplete");
        return false;
    }
    if (!session.protx.proTxHash.trimmed().isEmpty() &&
        session.rotation.proTxHash.trimmed().toLower() != session.protx.proTxHash.trimmed().toLower()) {
        errOut = QStringLiteral("Rotation target proTxHash does not match session registered ProTxHash");
        return false;
    }
    const std::string leafHex = session.vault.leaf1ScriptHex.trimmed().toStdString();
    if (leafHex.empty() || (leafHex.size() % 2) != 0 || !IsHex(leafHex)) {
        errOut = QStringLiteral("Locally verified vault admin leaf1 script is missing or invalid");
        return false;
    }

    CTransaction tx;
    if (!DecodeHexTx(tx, session.rotation.txHex.trimmed().toStdString(), true) || tx.vin.empty() || tx.vout.empty()) {
        errOut = QStringLiteral("Failed to decode prepared ProUpRegTx txHex");
        return false;
    }

    if (IsHexStrFixedLen(session.colTxid, 64) && session.colVout >= 0) {
        const COutPoint colOut(uint256S(session.colTxid.trimmed().toStdString()), static_cast<uint32_t>(session.colVout));
        for (const CTxIn& txin : tx.vin) {
            if (txin.prevout == colOut) {
                errOut = QStringLiteral("Security violation: prepared ProUpRegTx transaction attempts to spend the shared MN collateral");
                return false;
            }
        }
    }

    size_t opRetCount = 0;
    for (const CTxOut& txout : tx.vout) {
        if (txout.nValue == 0 && !txout.scriptPubKey.empty() && txout.scriptPubKey[0] == OP_RETURN) {
            ++opRetCount;
        }
    }
    if (opRetCount != 1) {
        errOut = QStringLiteral("Prepared ProUpRegTx must contain exactly one OP_RETURN payload output");
        return false;
    }

    std::vector<unsigned char> vchPayload;
    bool fMalformed = false;
    const dip3::ProTxType proType = dip3::ExtractProTxPayload(tx, vchPayload, fMalformed);
    if (fMalformed || proType != dip3::PROTX_UPREG) {
        errOut = QStringLiteral("Prepared ProUpRegTx OP_RETURN payload is missing, malformed, or not PROTX_UPREG");
        return false;
    }

    dip3::CProUpRegTx ptx;
    try {
        CDataStream ss(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
        ss >> ptx;
        if (!ss.empty()) {
            errOut = QStringLiteral("Prepared ProUpRegTx payload has unexpected trailing bytes");
            return false;
        }
    } catch (const std::exception& e) {
        errOut = QStringLiteral("Failed to deserialize ProUpRegTx payload: %1").arg(QString::fromStdString(e.what()));
        return false;
    }

    if (ptx.nVersion != 3) {
        errOut = QStringLiteral("Prepared ProUpRegTx must use v3");
        return false;
    }
    if (ptx.proTxHash != uint256S(session.rotation.proTxHash.trimmed().toStdString())) {
        errOut = QStringLiteral("Prepared ProUpRegTx proTxHash does not match agreed ProTxHash");
        return false;
    }
    if (!ptx.blsPubKeyOperator.IsValid() ||
        HexStr(ptx.blsPubKeyOperator.begin(), ptx.blsPubKeyOperator.end()) !=
            session.rotation.newOpBlsPub.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProUpRegTx new operator BLS pubkey does not match agreed rotation target");
        return false;
    }
    if (!ptx.blsPoP.IsValid() || !ptx.blsPoP.VerifyPoP(ptx.blsPubKeyOperator)) {
        errOut = QStringLiteral("Prepared ProUpRegTx new operator BLS proof-of-possession is invalid");
        return false;
    }
    if (!session.rotation.newOpBlsPoP.trimmed().isEmpty() &&
        HexStr(ptx.blsPoP.begin(), ptx.blsPoP.end()) != session.rotation.newOpBlsPoP.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProUpRegTx new operator BLS PoP does not match session draft");
        return false;
    }

    const CTxDestination voteDest = DecodeDestination(session.rotation.newVoteAddr.trimmed().toStdString());
    const CKeyID* voteKeyId = boost::get<CKeyID>(&voteDest);
    if (!voteKeyId || ptx.keyIDVoting != *voteKeyId) {
        errOut = QStringLiteral("Prepared ProUpRegTx voting keyID does not match agreed new voting address");
        return false;
    }

    ptx.inputsHash = dip3::CalcProTxInputsHash(tx);
    ptx.vchSig.clear();
    ptx.tapscriptAuth = dip3::CProTxTapscriptAuth();
    const uint256 expectedSignHash = ptx.GetSignHash();
    if (HexStr(expectedSignHash.begin(), expectedSignHash.end()) !=
        session.rotation.signHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Security violation: ProUpRegTx signHash does not match verified ProUpRegTx payload");
        return false;
    }

    const std::vector<unsigned char> leafBytes = ParseHex(leafHex);
    const uint256 expectedLeafHash = ComputeTapLeafHash(0xc0, CScript(leafBytes.begin(), leafBytes.end()));
    const uint256 expectedTapscriptMsgHash = dip3::ComputeProTxTapscriptSigHash(expectedLeafHash, expectedSignHash);
    if (!session.rotation.leafHash.trimmed().isEmpty() &&
        HexStr(expectedLeafHash.begin(), expectedLeafHash.end()) != session.rotation.leafHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Prepared ProUpRegTx leafHash does not match verified vault leaf1");
        return false;
    }
    if (!session.rotation.tapscriptMsgHash.trimmed().isEmpty() &&
        HexStr(expectedTapscriptMsgHash.begin(), expectedTapscriptMsgHash.end()) !=
            session.rotation.tapscriptMsgHash.trimmed().toLower().toStdString()) {
        errOut = QStringLiteral("Security violation: ProUpRegTx tapscriptMsgHash does not match verified leaf+signHash");
        return false;
    }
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
