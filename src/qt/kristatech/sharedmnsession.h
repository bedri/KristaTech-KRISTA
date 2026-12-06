// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_SHAREDMNSESSION_H
#define KRISTATECH_QT_SHAREDMNSESSION_H

#include "amount.h"

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

enum class SharedMNRole {
    Coordinator = 0,
    CoOwner = 1,
};

enum class SharedMNStage {
    Setup = 0,
    Vault = 1,
    Psbt = 2,
    Register = 3,
    Active = 4,
    RotateOperator = 5,
    CoopExit = 6,
    CtvExit = 7,
};

struct SharedMNParticipantEntry {
    QString pubkey;
    QString payoutAddress;
    int shareBps{0};
    QString label;
    QString fundingTxid;
    int fundingVout{-1};
    qint64 fundingAmountSat{0};
    QString changeAddress;
    qint64 changeAmountSat{0};

    bool hasIdentity() const { return !pubkey.isEmpty() && !payoutAddress.isEmpty() && shareBps > 0; }
    bool hasFundingInput() const { return !fundingTxid.isEmpty() && fundingVout >= 0 && fundingAmountSat > 0; }
};

struct SharedMNVaultInfo {
    QString taprootAddress;
    QString taprootScriptPubKey;
    QString ownerPubKey;
    QString internalPubKey;
    QString outputPubKey;
    QString merkleRoot;
    QString ctvRefundHash;
    QString leaf0ScriptHex;
    QString leaf0ControlBlockHex;
    QString leaf1ScriptHex;
    QString leaf1ControlBlockHex;
    QStringList musig2PubKeys;
    bool verifiedLocally{false}; // Local-only verification gate; never trusted from network packages

    bool isPopulated() const
    {
        return !taprootAddress.isEmpty() && !ownerPubKey.isEmpty() && !merkleRoot.isEmpty();
    }
};

struct SharedMNProTxDraft {
    QString service;
    QString opBlsPub;
    QString opBlsPoP;
    QString voteAddr;
    int opRewardBps{0};
    QString txHex;
    QString inputsHash;
    QString signHash;
    QString keyPathMsgHash;
    QString proTxHash;
};

struct SharedMNRotationDraft {
    QString proTxHash;
    QString newOpBlsPub;
    QString newOpBlsPoP;
    QString newVoteAddr;
    QString txHex;
    QString signHash;
    QString leafHash;
    QString tapscriptMsgHash;
    QStringList leafSignatures;
};

struct SharedMNCoopExitDraft {
    QString txHex;
    QString txid;
    QString keyPathMsgHash;
    qint64 feeSat{0};
};

struct SharedMNSession {
    static constexpr int SESSION_VERSION = 1;
    static constexpr const char* PACKAGE_PREFIX = "KTSM1:";
    static constexpr int MAX_PACKAGE_BYTES = 512 * 1024;

    int version{SESSION_VERSION};
    QString network;
    QString sessionId;
    SharedMNRole role{SharedMNRole::Coordinator};
    SharedMNStage stage{SharedMNStage::Setup};

    quint32 csvLock{43200};
    int adminM{3};
    qint64 collateralSat{4200LL * COIN};
    qint64 refundFeeSat{100000};
    int totalSlots{5};
    QVector<int> slotSharesBps;

    QString offerId;
    QString offerPackage;
    QString offerContact;
    bool offerFilled{false}; // Local flag: coordinator stops re-publishing once all slots join

    qint64 createdTime{0};
    qint64 updatedTime{0};

    // Local identity (saved to local disk session file for resume; NOT sent as special private fields)
    QString myPubKey;
    QString myPayoutAddress;

    QVector<SharedMNParticipantEntry> participants;
    SharedMNVaultInfo vault;

    QString psbtBase64;
    QMap<QString, QString> partialPsbts; // participant pubkey -> base64 partial PSBT

    QString colTxid;
    int colVout{-1};

    SharedMNProTxDraft protx;
    SharedMNRotationDraft rotation;
    SharedMNCoopExitDraft coopExit;

    // Isolated MuSig2 signing maps (never mixed between ProRegTx and Cooperative Exit)
    QMap<QString, QString> protxPubNonces;
    QMap<QString, QString> protxPartialSigs;
    QMap<QString, QString> coopPubNonces;
    QMap<QString, QString> coopPartialSigs;

    // Strictly RAM-only transient handle; NEVER serialized to KTSM1 packages or disk files
    QString activeNonceHandle;
    QString activeNonceContext;

    static QString activeChainNetworkId();
    static QString generateNewSessionId();
    static QString roleToString(SharedMNRole role);
    static bool roleFromString(const QString& str, SharedMNRole& out);
    static QString stageToString(SharedMNStage stage);
    static bool stageFromString(const QString& str, SharedMNStage& out);
    static bool isForbiddenSecretKeyName(const QString& key);

    bool isParticipant(const QString& pubkey) const;
    int findParticipantIndex(const QString& pubkey) const;
    qint64 shareAmountForBps(int shareBps) const;
    qint64 exitPayoutForBps(int shareBps) const;

    QJsonObject toPackageJson(QString* errOut = nullptr) const;
    QJsonObject toDiskJson(QString* errOut = nullptr) const;
    static bool fromJsonObject(const QJsonObject& obj,
                               bool strictPackage,
                               const QString& expectedNetwork,
                               SharedMNSession& out,
                               QString& errOut);

    QString encodePackage(QString* errOut = nullptr) const;
    static bool decodePackage(const QString& packageText,
                              const QString& expectedNetwork,
                              SharedMNSession& out,
                              QString& errOut);

    bool mergeIncomingPackage(const SharedMNSession& incoming, QString& errOut);
};

class SharedMNSessionStore
{
public:
    static QString defaultStorageDir();
    static void setOverrideStorageDir(const QString& dirPath);

    static bool saveSession(const SharedMNSession& session, QString& errOut);
    static bool loadSession(const QString& sessionId,
                            const QString& expectedNetwork,
                            SharedMNSession& out,
                            QString& errOut);
    static QVector<SharedMNSession> listSessions(const QString& expectedNetwork);
    static bool findByCollateral(const QString& colTxid,
                                 int colVout,
                                 const QString& expectedNetwork,
                                 SharedMNSession& out);
    static bool findByProTxHash(const QString& proTxHash,
                                const QString& expectedNetwork,
                                SharedMNSession& out);
    static bool removeSession(const QString& sessionId);
};

#endif // KRISTATECH_QT_SHAREDMNSESSION_H
