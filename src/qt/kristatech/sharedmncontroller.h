// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_SHAREDMNCONTROLLER_H
#define KRISTATECH_QT_SHAREDMNCONTROLLER_H

#include "qt/kristatech/sharedmnsession.h"
#include "qt/walletmodel.h"

#include <univalue.h>

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

class SharedMNController : public QObject
{
    Q_OBJECT

public:
    using RpcCallback = std::function<void(bool ok, const UniValue& result, const QString& errorMsg)>;

    explicit SharedMNController(WalletModel* walletModel = nullptr, QObject* parent = nullptr);
    ~SharedMNController() override;

    void setWalletModel(WalletModel* model);
    WalletModel* walletModel() const { return m_walletModel; }

    /** Execute a JSON-RPC method off the UI thread via tableRPC and invoke callback on the GUI thread.
     *  Optional unlockCtx is held exclusively on the GUI thread and released only after callback returns. */
    void callRpc(const QString& method,
                 const UniValue& params,
                 RpcCallback callback,
                 std::shared_ptr<WalletModel::UnlockContext> unlockCtx = nullptr);

    // High-level async RPC wrappers for KTIP-0013 Shared MN flows
    void generateParticipantIdentity(RpcCallback callback);
    void listSpendableUtxos(int minConfs, RpcCallback callback);
    void getTxOut(const QString& txid, int vout, bool includeMempool, RpcCallback callback);

    void publishOffer(const QString& fundsTxid,
                      int fundsVout,
                      const QVector<int>& slotSharesBps,
                      quint32 csvLock,
                      int adminM,
                      int openSlots,
                      qint64 lifetimeSecs,
                      const QString& contact,
                      qint64 refundFeeSat,
                      std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                      RpcCallback callback);
    void importOffer(const QString& packageText, RpcCallback callback);
    void listOffers(RpcCallback callback);
    void getOffer(const QString& offerId, RpcCallback callback);
    void cancelOffer(const QString& offerId,
                     std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                     RpcCallback callback);
    void sendJoinRequest(const QString& offerId,
                         int slotIndex,
                         const QString& fundsTxid,
                         int fundsVout,
                         const QString& participantPubKey,
                         const QString& payoutAddress,
                         const QString& contact,
                         std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                         RpcCallback callback);
    void listJoinRequests(const QString& offerIdFilter, RpcCallback callback);
    void importJoinRequest(const QString& packageText, RpcCallback callback);

    void createOrVerifyVault(bool fVerify,
                             quint32 csvLock,
                             int adminM,
                             const QVector<SharedMNParticipantEntry>& participants,
                             const QString& expectedTaprootAddr,
                             qint64 collateralSat,
                             qint64 refundFeeSat,
                             RpcCallback callback);

    void createPsbt(const UniValue& inputsArr, const UniValue& outputsObj, RpcCallback callback);
    void utxoUpdatePsbt(const QString& psbtBase64, RpcCallback callback);
    void decodePsbt(const QString& psbtBase64, RpcCallback callback);
    void walletProcessPsbt(const QString& psbtBase64,
                           bool sign,
                           std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                           RpcCallback callback,
                           const QStringList& signOutpoints = QStringList());
    void combinePsbt(const QStringList& psbts, RpcCallback callback);
    void finalizePsbt(const QString& psbtBase64, RpcCallback callback);
    void sendRawTransaction(const QString& txHex, RpcCallback callback);

    void protxRegisterSharedPrepare(const QString& colTxid,
                                    int colVout,
                                    const QString& service,
                                    const QString& ownerPubKey,
                                    const QString& opBlsPub,
                                    const QString& voteAddr,
                                    int opRewardBps,
                                    const QVector<SharedMNParticipantEntry>& participants,
                                    const QString& opBlsPoP,
                                    std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                    RpcCallback callback);
    void protxRegisterSharedKeypath(const QString& colTxid,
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
                                    RpcCallback callback);

    void protxUpdateRegistrarPrepare(const QString& proTxHash,
                                     const QString& opBlsPub,
                                     const QString& voteAddr,
                                     const QString& leafScriptHex,
                                     const QString& opBlsPoP,
                                     std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                     RpcCallback callback);
    void protxUpdateRegistrarTapscript(const QString& proTxHash,
                                       const QString& opBlsPub,
                                       const QString& voteAddr,
                                       const QString& txHex,
                                       const QString& leafScriptHex,
                                       const QString& controlBlockHex,
                                       const QStringList& signatures,
                                       const QString& opBlsPoP,
                                       std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                                       RpcCallback callback);

    void protxInfo(const QString& proTxHash, RpcCallback callback);
    void protxListDetailed(RpcCallback callback);

    void signProTxLeaf(const QString& signHashHex,
                       const QString& leafScriptHex,
                       const QString& controlBlockHex,
                       const QString& signerPubKey,
                       const QStringList& existingSigs,
                       std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                       RpcCallback callback);

    void musig2NonceGen(const QString& signerPubKey,
                        const QString& msg32Hex,
                        const QStringList& sortedPubKeys,
                        const QString& merkleRootHex,
                        std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                        RpcCallback callback);
    void musig2PartialSign(const QString& nonceHandle,
                           const QString& signerPubKey,
                           const QString& msg32Hex,
                           const QStringList& sortedPubKeys,
                           const QStringList& pubNonces,
                           const QString& merkleRootHex,
                           std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                           RpcCallback callback);
    void musig2Aggregate(const QStringList& sortedPubKeys,
                         const QStringList& pubNonces,
                         const QString& msg32Hex,
                         const QStringList& partialSigs,
                         const QString& merkleRootHex,
                         RpcCallback callback);

    void buildCoopExit(const QString& colTxid,
                       int colVout,
                       quint32 csvLock,
                       int adminM,
                       const QVector<SharedMNParticipantEntry>& participants,
                       qint64 refundFeeSat,
                       qint64 collateralSat,
                       RpcCallback callback);
    void finalizeCoopExit(const QString& txHex, const QString& sig64Hex, RpcCallback callback);
    void buildCtvExit(const QString& colTxid,
                      int colVout,
                      quint32 csvLock,
                      int adminM,
                      const QVector<SharedMNParticipantEntry>& participants,
                      qint64 refundFeeSat,
                      bool signWithWallet,
                      qint64 collateralSat,
                      std::shared_ptr<WalletModel::UnlockContext> unlockCtx,
                      RpcCallback callback);

    /** Mandatory client-side PSBT audit before signing: verifies exact vault output,
     *  absence of unknown outputs or unauthorized wallet inputs, and exact participant contribution + fee bounds. */
    static bool auditFundingPsbt(const UniValue& decodedPsbt,
                                 const SharedMNSession& session,
                                 const QString& myPubKey,
                                 QString& summaryOut,
                                 QString& errOut);

    /** Local cryptographic verification gates executed before blind MuSig2 or Tapscript signing. */
    static bool verifyProRegDraftForSigning(const SharedMNSession& session, QString& errOut);
    static bool verifyCoopExitDraftForSigning(const SharedMNSession& session, QString& errOut);
    static bool verifyRotationDraftForSigning(const SharedMNSession& session, QString& errOut);

    /** Maps raw JSON-RPC errors into concise localized user guidance. */
    static QString formatRpcErrorForUser(const QString& rawError);

    static UniValue participantsToRpcJson(const QVector<SharedMNParticipantEntry>& participants);
    static UniValue payeesToRpcJson(const QVector<SharedMNParticipantEntry>& participants);
    static UniValue amountValueFromSat(qint64 sat);

private:
    WalletModel* m_walletModel{nullptr};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
};

#endif // KRISTATECH_QT_SHAREDMNCONTROLLER_H
