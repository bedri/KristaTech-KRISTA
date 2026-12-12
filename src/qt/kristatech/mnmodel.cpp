// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/mnmodel.h"

#include "chainparams.h"
#include "evo/deterministicmns.h"
#include "key_io.h"
#include "main.h"
#include "masternode-sync.h"
#include "net.h"        // for validateMasternodeIP
#include "netbase.h"
#include "qt/kristatech/sharedmnsession.h"
#include "sync.h"
#include "uint256.h"
#include "utilstrencodings.h"
#include "wallet/wallet.h"

#include <QStringList>
#include <algorithm>

MNModel::MNModel(QObject *parent) : QAbstractTableModel(parent)
{
    updateMNList();
}

void MNModel::clearNodes()
{
    nodes.clear();
    walletOwnedAliases.clear();
    dip3RegisteredAliases.clear();
    walletMetaAliases.clear();
    localOperatorKeyAliases.clear();
    pendingReviveAliases.clear();
    dip3Meta.clear();
    collateralTxConfs.clear();
}

int MNModel::getCollateralConfirmations(const uint256& txHash, int& requiredConfsOut) const
{
    LOCK(cs_main);
    requiredConfsOut = dip3::PROTX_MIN_COLLATERAL_CONFS;

    if (pwalletMain) {
        LOCK(pwalletMain->cs_wallet);
        const CWalletTx* walletTx = pwalletMain->GetWalletTx(txHash);
        if (walletTx) {
            const int depth = walletTx->GetDepthInMainChain();
            if (depth > 0 || walletTx->InMempool()) {
                return depth;
            }
        }
    }

    {
        LOCK(mempool.cs);
        if (mempool.exists(txHash)) {
            return 0;
        }
    }

    CTransaction tx;
    uint256 hashBlock;
    if (GetTransaction(txHash, tx, hashBlock, true)) {
        if (hashBlock.IsNull()) {
            return 0;
        }
        BlockMap::iterator mi = mapBlockIndex.find(hashBlock);
        if (mi != mapBlockIndex.end() && chainActive.Contains(mi->second)) {
            return chainActive.Height() - mi->second->nHeight + 1;
        }
    }

    return -1;
}

bool MNModel::isMNWalletOwned(const QString& alias) const
{
    return walletOwnedAliases.contains(alias);
}

bool MNModel::isMNOnChainDip3(const QString& alias) const
{
    return dip3RegisteredAliases.contains(alias);
}

bool MNModel::isMNInWalletMeta(const QString& alias) const
{
    return walletMetaAliases.contains(alias);
}

bool MNModel::hasLocalOperatorKey(const QString& alias) const
{
    return localOperatorKeyAliases.contains(alias);
}

bool MNModel::isMNPendingRevive(const QString& alias) const
{
    return pendingReviveAliases.contains(alias);
}

bool MNModel::getDip3Meta(const QString& alias, Dip3Meta& out) const
{
    auto it = dip3Meta.constFind(alias);
    if (it == dip3Meta.constEnd()) {
        return false;
    }
    out = it.value();
    return true;
}

void MNModel::updateMNList()
{
    beginResetModel();
    clearNodes();
    collateralTxAccepted.clear();
    collateralTxConfs.clear();
    {
        LOCK(cs_main);
        chainTipHeight = chainActive.Height();
    }
    const dip3::CDeterministicMNList dip3List = deterministicMNManager
        ? deterministicMNManager->GetListAtChainTip()
        : dip3::CDeterministicMNList();
    const QVector<SharedMNSession> savedSharedSessions =
        SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId());
    std::set<COutPoint> seenDip3Collaterals;

    auto extractDip3Meta = [this, &savedSharedSessions](const dip3::CDeterministicMN& dmn) -> Dip3Meta {
        Dip3Meta meta;
        meta.isDip3 = true;
        meta.proTxHash = QString::fromStdString(dmn.proTxHash.ToString());
        meta.operatorBlsPubKey = QString::fromStdString(HexStr(dmn.state.blsPubKeyOperator.begin(), dmn.state.blsPubKeyOperator.end()));
        meta.isShared = (dmn.state.vPayees.size() > 1);
        meta.shareCount = static_cast<int>(dmn.state.vPayees.size());
        if (dmn.state.fTaprootCollateral && dmn.state.pubKeyOwner.IsCompressed() && dmn.state.pubKeyOwner.size() == 33) {
            const CXOnlyPubKey q(dmn.state.pubKeyOwner.begin() + 1, 32);
            meta.taprootCollateralAddress = QString::fromStdString(EncodeDestination(WitnessV1Taproot(q)));
        }
        if (dmn.state.vPayees.size() > 1) {
            QStringList payeeParts;
            for (const auto& payee : dmn.state.vPayees) {
                CTxDestination pDest;
                const QString addrStr = ExtractDestination(payee.scriptPubKey, pDest)
                    ? QString::fromStdString(EncodeDestination(pDest))
                    : QString::fromStdString(HexStr(payee.scriptPubKey.begin(), payee.scriptPubKey.end()).substr(0, 16));
                payeeParts.append(QString("%1 (%2%)")
                    .arg(addrStr)
                    .arg(QString::number(static_cast<double>(payee.nShareBps) / 100.0, 'f', 2)));
            }
            meta.payoutAddress = QString("Shared (%1): %2")
                .arg(static_cast<int>(dmn.state.vPayees.size()))
                .arg(payeeParts.join(", "));
        } else {
            CTxDestination payoutDest;
            if (ExtractDestination(dmn.state.scriptPayout, payoutDest)) {
                meta.payoutAddress = QString::fromStdString(EncodeDestination(payoutDest));
            }
        }
        meta.posePenalty = dmn.state.nPoSePenalty;
        meta.poseBanHeight = dmn.state.nPoSeBanHeight;
        meta.poseCooldownRemaining = 0;
        if (dmn.state.IsBanned() && dmn.state.nPoSeBanHeight >= 0) {
            const int nCooldown = Params().GetConsensus().nPoseReviveCooldownBlocks;
            const int nNextHeight = chainTipHeight + 1;
            meta.poseCooldownRemaining = std::max(0, (dmn.state.nPoSeBanHeight + nCooldown) - nNextHeight);
        }
        meta.lastPaidHeight = dmn.state.nLastPaidHeight;
        meta.registeredHeight = dmn.state.nRegisteredHeight;
        meta.operatorRewardBps = dmn.state.nOperatorReward;

        // Acquire cs_main first (if needed) to read collateral height, BEFORE cs_wallet
        int coinHeight = -1;
        {
            LOCK(cs_main);
            Coin colCoin;
            if (pcoinsTip && pcoinsTip->GetCoin(dmn.collateralOutpoint, colCoin) && !colCoin.IsSpent()) {
                coinHeight = static_cast<int>(colCoin.nHeight);
                CTxDestination colDest;
                if (meta.taprootCollateralAddress.isEmpty() && ExtractDestination(colCoin.out.scriptPubKey, colDest)) {
                    meta.taprootCollateralAddress = QString::fromStdString(EncodeDestination(colDest));
                }
            }
        }

        if (pwalletMain && !dmn.state.vPayees.empty()) {
            LOCK(pwalletMain->cs_wallet);
            int ownedBps = 0;
            for (const auto& payee : dmn.state.vPayees) {
                if (::IsMine(*pwalletMain, payee.scriptPubKey) == ISMINE_SPENDABLE) {
                    ownedBps += static_cast<int>(payee.nShareBps);
                }
            }
            meta.myShareBps = ownedBps;
        }

        const QString colHashStr = QString::fromStdString(dmn.collateralOutpoint.hash.ToString());
        const int colIdx = static_cast<int>(dmn.collateralOutpoint.n);
        for (const SharedMNSession& sess : savedSharedSessions) {
            const bool proTxMatch = !sess.protx.proTxHash.isEmpty() &&
                                    sess.protx.proTxHash.compare(meta.proTxHash, Qt::CaseInsensitive) == 0;
            const bool colMatch = !sess.colTxid.isEmpty() && sess.colVout == colIdx &&
                                  sess.colTxid.compare(colHashStr, Qt::CaseInsensitive) == 0;
            if (proTxMatch || colMatch) {
                meta.matchedSessionId = sess.sessionId;
                if (coinHeight > 0 && chainTipHeight >= coinHeight) {
                    const int confs = chainTipHeight - coinHeight + 1;
                    meta.ctvBlocksRemaining = std::max(0, static_cast<int>(sess.csvLock) - confs);
                }
                break;
            }
        }
        return meta;
    };

    std::set<COutPoint> mempoolPendingOutpoints;
    std::set<uint256> mempoolPendingUpServProTx;
    {
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            std::vector<unsigned char> vchPayload;
            bool fMalformed = false;
            const uint8_t nProTxType = dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed);
            if (fMalformed) {
                continue;
            }
            if (nProTxType == dip3::PROTX_REG) {
                try {
                    CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                    dip3::CProRegTx pendingPtx;
                    ds >> pendingPtx;
                    mempoolPendingOutpoints.insert(pendingPtx.collateralOutpoint);
                } catch (...) {
                }
            } else if (nProTxType == dip3::PROTX_UPSERV) {
                try {
                    CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                    dip3::CProUpServTx pendingUpServ;
                    ds >> pendingUpServ;
                    mempoolPendingUpServProTx.insert(pendingUpServ.proTxHash);
                } catch (...) {
                }
            }
        }
    }

    const std::vector<CMasternodeWalletRecord> walletMetaList = pwalletMain
        ? pwalletMain->GetAllMasternodeMeta()
        : std::vector<CMasternodeWalletRecord>();

    for (const CMasternodeWalletRecord& rec : walletMetaList) {
        const COutPoint& colOut = rec.collateralOutpoint;
        if (colOut.IsNull())
            continue;

        const uint256& txHash = colOut.hash;
        const dip3::CDeterministicMN* dip3Mn = dip3List.GetMNByCollateral(colOut);
        MNEntry entry;
        entry.collateralOutpoint = colOut;
        if (dip3Mn) {
            seenDip3Collaterals.insert(colOut);
            entry.addr = dip3Mn->state.addr;
            entry.pubKeyOwner = dip3Mn->state.pubKeyOwner;
            entry.activeState = dip3Mn->state.IsValid()
                ? STATE_ENABLED
                : (dip3Mn->state.IsBanned() ? STATE_POSE_BAN : STATE_EXPIRED);
        } else {
            const bool pendingInMempool = mempoolPendingOutpoints.count(colOut) > 0;
            entry.activeState = pendingInMempool ? STATE_PRE_ENABLED : STATE_MISSING;
        }
        QString aliasKey = QString::fromStdString(rec.strAlias);
        if (aliasKey.isEmpty()) {
            const uint256 hashHint = dip3Mn ? dip3Mn->proTxHash : rec.proTxHash;
            if (!hashHint.IsNull()) {
                aliasKey = QString("dip3-%1").arg(QString::fromStdString(hashHint.ToString().substr(0, 8)));
            } else {
                aliasKey = QString("draft-%1").arg(QString::fromStdString(txHash.ToString().substr(0, 8)));
            }
        }
        const QString displayAddr = dip3Mn
            ? QString::fromStdString(dip3Mn->state.addr.ToString())
            : QString::fromStdString(rec.strService);
        nodes.insert(aliasKey, std::make_pair(displayAddr, entry));

        const std::string outpointKey = txHash.ToString() + ":" + std::to_string(colOut.n);
        int reqConfs = MASTERNODE_MIN_CONFIRMATIONS;
        const int txConfs = getCollateralConfirmations(txHash, reqConfs);
        requiredCollateralConfs = reqConfs;
        bool txAccepted = (txConfs >= reqConfs);
        if (entry.isEnabled() || entry.activeState == STATE_PRE_ENABLED) {
            txAccepted = true;
        }
        collateralTxConfs.insert(outpointKey, (txConfs < 0 && txAccepted) ? reqConfs : txConfs);
        collateralTxAccepted.insert(outpointKey, txAccepted);
        walletOwnedAliases.insert(aliasKey);
        walletMetaAliases.insert(aliasKey);
        if (pwalletMain && pwalletMain->HasMasternodeOperatorKey(colOut)) {
            localOperatorKeyAliases.insert(aliasKey);
        }
        if (dip3Mn) {
            dip3RegisteredAliases.insert(aliasKey);
            dip3Meta.insert(aliasKey, extractDip3Meta(*dip3Mn));
            if (mempoolPendingUpServProTx.count(dip3Mn->proTxHash) > 0) {
                pendingReviveAliases.insert(aliasKey);
            }
        }
    }

    // Also show on-chain KTDIP3 masternodes without a wallet mnmeta record
    for (const auto& kv : dip3List.mapMNs) {
        const dip3::CDeterministicMN& dmn = kv.second;
        if (seenDip3Collaterals.count(dmn.collateralOutpoint)) {
            continue;
        }
        MNEntry entry;
        entry.collateralOutpoint = dmn.collateralOutpoint;
        entry.addr = dmn.state.addr;
        entry.pubKeyOwner = dmn.state.pubKeyOwner;
        entry.activeState = dmn.state.IsValid()
            ? STATE_ENABLED
            : (dmn.state.IsBanned() ? STATE_POSE_BAN : STATE_EXPIRED);
        QString aliasKey = QString("dip3-%1").arg(QString::fromStdString(dmn.proTxHash.ToString().substr(0, 8)));
        bool isWalletOwned = false;
        if (pwalletMain) {
            LOCK(pwalletMain->cs_wallet);
            const CWalletTx* colWtx = pwalletMain->GetWalletTx(dmn.collateralOutpoint.hash);
            const bool hasColTx = (colWtx && dmn.collateralOutpoint.n < colWtx->vout.size() &&
                                   pwalletMain->IsMine(colWtx->vout[dmn.collateralOutpoint.n]) == ISMINE_SPENDABLE);
            const bool hasOwnerKey = pwalletMain->HaveKey(dmn.state.pubKeyOwner.GetID());
            bool hasPayeeShare = false;
            for (const auto& payee : dmn.state.vPayees) {
                if (::IsMine(*pwalletMain, payee.scriptPubKey) == ISMINE_SPENDABLE) {
                    hasPayeeShare = true;
                    break;
                }
            }
            const bool hasPayout = (::IsMine(*pwalletMain, dmn.state.scriptPayout) == ISMINE_SPENDABLE) || hasPayeeShare;
            isWalletOwned = hasColTx || hasOwnerKey || hasPayout;
        }
        if (isWalletOwned) {
            walletOwnedAliases.insert(aliasKey);
        }
        dip3RegisteredAliases.insert(aliasKey);
        dip3Meta.insert(aliasKey, extractDip3Meta(dmn));
        if (mempoolPendingUpServProTx.count(dmn.proTxHash) > 0) {
            pendingReviveAliases.insert(aliasKey);
        }
        nodes.insert(aliasKey, std::make_pair(QString::fromStdString(dmn.state.addr.ToString()), entry));
        const std::string dip3OutKey = dmn.collateralOutpoint.hash.ToString() + ":" + std::to_string(dmn.collateralOutpoint.n);
        collateralTxConfs.insert(dip3OutKey, requiredCollateralConfs);
        collateralTxAccepted.insert(dip3OutKey, true);
    }
    endResetModel();
}

int MNModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return nodes.size();
}

int MNModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return WAS_COLLATERAL_ACCEPTED + 1;
}


QVariant MNModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
            return QVariant();

    int row = index.row();
    const QString rowAlias = nodes.keys().value(row);
    const auto itNode = nodes.constFind(rowAlias);
    const bool isAvailable = (itNode != nodes.constEnd());
    const MNEntry* rec = isAvailable ? &itNode.value().second : nullptr;
    if (role == Qt::UserRole + 1) {
        return isMNWalletOwned(rowAlias);
    }
    if (role == Qt::UserRole + 2) {
        return isMNOnChainDip3(rowAlias);
    }
    if (role == Qt::UserRole + 3) {
        return isMNInWalletMeta(rowAlias);
    }
    if (role == Qt::UserRole + 12) {
        return hasLocalOperatorKey(rowAlias);
    }
    if (role == Qt::UserRole + 13 || role == Qt::UserRole + 14) {
        if (role == Qt::UserRole + 14) {
            return requiredCollateralConfs;
        }
        if (!isAvailable) {
            return -1;
        }
        const std::string outpointKey = rec->collateralOutpoint.hash.GetHex() + ":" + std::to_string(rec->collateralOutpoint.n);
        auto itConf = collateralTxConfs.constFind(outpointKey);
        if (itConf != collateralTxConfs.constEnd()) {
            const int cached = itConf.value();
            if (cached >= 0) {
                return cached;
            }
            if (rec->isEnabled() || rec->activeState == STATE_PRE_ENABLED) {
                return requiredCollateralConfs;
            }
        }
        int reqConfs = requiredCollateralConfs;
        const int confs = getCollateralConfirmations(rec->collateralOutpoint.hash, reqConfs);
        requiredCollateralConfs = reqConfs;
        collateralTxConfs[outpointKey] = confs;
        if (confs >= reqConfs) {
            collateralTxAccepted[outpointKey] = true;
        }
        if (confs < 0 && (rec->isEnabled() || rec->activeState == STATE_PRE_ENABLED)) {
            return reqConfs;
        }
        return confs;
    }
    if (role >= Qt::UserRole + 4 && role <= Qt::UserRole + 11) {
        const auto metaIt = dip3Meta.constFind(rowAlias);
        const bool hasMeta = (metaIt != dip3Meta.constEnd());
        switch (role) {
            case Qt::UserRole + 4:  return hasMeta ? metaIt->proTxHash : QString();
            case Qt::UserRole + 5:  return hasMeta ? metaIt->posePenalty : 0;
            case Qt::UserRole + 6:  return hasMeta ? metaIt->lastPaidHeight : 0;
            case Qt::UserRole + 7:  return hasMeta ? metaIt->payoutAddress : QString();
            case Qt::UserRole + 8:  return hasMeta ? metaIt->operatorBlsPubKey : QString();
            case Qt::UserRole + 9:  return hasMeta ? metaIt->registeredHeight : -1;
            case Qt::UserRole + 10: return hasMeta ? metaIt->poseBanHeight : -1;
            case Qt::UserRole + 11: return hasMeta ? static_cast<uint>(metaIt->operatorRewardBps) : 0U;
            default: break;
        }
    }
    if (role == Qt::UserRole + 15) {
        const auto metaIt = dip3Meta.constFind(rowAlias);
        return (metaIt != dip3Meta.constEnd()) ? metaIt->poseCooldownRemaining : 0;
    }
    if (role == Qt::UserRole + 16) {
        return isMNPendingRevive(rowAlias);
    }
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (index.column()) {
            case ALIAS:
                return rowAlias;
            case ADDRESS:
                return isAvailable ? itNode.value().first : QString();
            case PUB_KEY:
                return isAvailable ? QString::fromStdString(rec->pubKeyOwner.GetHash().GetHex()) : "Not available";
            case COLLATERAL_ID:
                return isAvailable ? QString::fromStdString(rec->collateralOutpoint.hash.GetHex()) : "Not available";
            case COLLATERAL_OUT_INDEX:
                return isAvailable ? QString::number(rec->collateralOutpoint.n) : "Not available";
            case STATUS:
                return isAvailable ? QString::fromStdString(rec->statusString()) : "MISSING";
            case PRIV_KEY: {
                if (!isAvailable) return "Not available";
                return hasLocalOperatorKey(rowAlias) ? QStringLiteral("Encrypted in wallet.dat") : QStringLiteral("Not available");
            }
            case WAS_COLLATERAL_ACCEPTED:{
                if (!isAvailable) return false;
                if (rec->isEnabled() || rec->activeState == STATE_PRE_ENABLED) {
                    return true;
                }
                const std::string outpointKey = rec->collateralOutpoint.hash.GetHex() + ":" + std::to_string(rec->collateralOutpoint.n);
                if (!collateralTxAccepted.value(outpointKey)) {
                    int reqConfs = requiredCollateralConfs;
                    const int confs = getCollateralConfirmations(rec->collateralOutpoint.hash, reqConfs);
                    requiredCollateralConfs = reqConfs;
                    collateralTxConfs[outpointKey] = confs;
                    const bool txAccepted = (confs >= reqConfs);
                    if (txAccepted) {
                        collateralTxAccepted[outpointKey] = true;
                    }
                    return txAccepted;
                }
                return true;
            }
        }
    }
    return QVariant();
}

QModelIndex MNModel::index(int row, int column, const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    if (row < 0 || row >= nodes.size() || column < 0 || column > WAS_COLLATERAL_ACCEPTED) {
        return QModelIndex();
    }
    return createIndex(row, column);
}


bool MNModel::removeMn(const QModelIndex& modelIndex)
{
    if (!modelIndex.isValid())
        return false;
    QString alias = modelIndex.data(Qt::DisplayRole).toString();
    int idx = modelIndex.row();
    beginRemoveRows(QModelIndex(), idx, idx);
    const auto removed = nodes.take(alias);
    walletOwnedAliases.remove(alias);
    dip3RegisteredAliases.remove(alias);
    walletMetaAliases.remove(alias);
    localOperatorKeyAliases.remove(alias);
    pendingReviveAliases.remove(alias);
    dip3Meta.remove(alias);
    if (!removed.second.collateralOutpoint.IsNull()) {
        const std::string outpointKey = removed.second.collateralOutpoint.hash.GetHex() + ":" +
                                        std::to_string(removed.second.collateralOutpoint.n);
        collateralTxAccepted.remove(outpointKey);
        collateralTxConfs.remove(outpointKey);
    }
    endRemoveRows();
    if (!nodes.isEmpty() && idx < nodes.size()) {
        Q_EMIT dataChanged(index(idx, 0, QModelIndex()), index(idx, 5, QModelIndex()));
    }
    return true;
}

bool MNModel::addMn(const CMasternodeWalletRecord& record)
{
    if (record.collateralOutpoint.IsNull())
        return false;
    updateMNList();
    return true;
}

int MNModel::getMNState(QString mnAlias)
{
    auto it = nodes.constFind(mnAlias);
    if (it != nodes.constEnd()) {
        return it.value().second.activeState;
    }
    throw std::runtime_error(std::string("Masternode alias not found"));
}

bool MNModel::isMNInactive(QString mnAlias)
{
    int activeState = getMNState(mnAlias);
    return activeState == STATE_MISSING || activeState == STATE_EXPIRED || activeState == STATE_REMOVE;
}

bool MNModel::isMNActive(QString mnAlias)
{
    int activeState = getMNState(mnAlias);
    return activeState == STATE_PRE_ENABLED || activeState == STATE_ENABLED;
}

bool MNModel::isMNCollateralMature(QString mnAlias)
{
    auto it = nodes.constFind(mnAlias);
    if (it != nodes.constEnd()) {
        const COutPoint& outpoint = it.value().second.collateralOutpoint;
        return collateralTxAccepted.value(outpoint.hash.GetHex() + ":" + std::to_string(outpoint.n));
    }
    throw std::runtime_error(std::string("Masternode alias not found"));
}

bool MNModel::isMNsNetworkSynced()
{
    return true;
}

bool MNModel::validateMNIP(const QString& addrStr)
{
    return validateMasternodeIP(addrStr.toStdString());
}

bool MNModel::validateMNService(const QString& serviceStr)
{
    const std::string trimmed = serviceStr.trimmed().toStdString();
    if (trimmed.empty()) {
        return false;
    }
    CService resolved;
    if (!Lookup(trimmed.c_str(), resolved, Params().GetDefaultPort(), false) ||
        !resolved.IsValid() || resolved.GetPort() == 0) {
        return false;
    }
    return validateMasternodeIP(resolved.ToStringIP());
}
