// Copyright (c) 2011-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "walletmodel.h"

#include "addresstablemodel.h"
#include "guiconstants.h"
#include "optionsmodel.h"
#include "recentrequeststablemodel.h"
#include "transactionrecord.h"
#include "transactiontablemodel.h"

#include "base58.h"
#include "chainparams.h"
#include "coincontrol.h"
#include "db.h"
#include "evo/deterministicmns.h"
#include "external_signer.h"
#include "keystore.h"
#include "main.h"
#include "miner.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "sync.h"
#include "guiinterface.h"
#include "key_io.h"
#include "script/standard.h"
#include "silentpayments.h"
#include "wallet/sqlite.h"
#include "wallet/wallet.h"
#include "wallet/walletdb.h" // for BackupWallet
#include "wallet/walletmanager.h"
#include <stdint.h>
#include <iostream>
#include <memory>

#include <boost/bind/bind.hpp>

#include <QDebug>
#include <QSet>
#include <QTimer>

using namespace boost::placeholders;


WalletModel::WalletModel(CWallet* wallet, OptionsModel* optionsModel, QObject* parent) : QObject(parent), wallet(wallet), walletWrapper(*wallet),
                                                                                         optionsModel(optionsModel),
                                                                                         cachedEncryptionStatus(Unencrypted),
                                                                                         cachedNumBlocks(0)
{
    fHaveWatchOnly = wallet->HaveWatchOnly();
    fForceCheckBalanceChanged = false;

    addressTableModel = new AddressTableModel(wallet, this);
    transactionTableModel = new TransactionTableModel(wallet, this);
    recentRequestsTableModel = new RecentRequestsTableModel(wallet, this);

    // This timer will be fired repeatedly to update the balance
    pollTimer = new QTimer(this);
    connect(pollTimer, &QTimer::timeout, this, &WalletModel::pollBalanceChanged);
    pollTimer->start(MODEL_UPDATE_DELAY);

    subscribeToCoreSignals();
}

WalletModel::~WalletModel()
{
    unsubscribeFromCoreSignals();
}

bool WalletModel::isTestNetwork() const
{
    return Params().NetworkID() == CBaseChainParams::TESTNET;
}

bool WalletModel::isRegTestNetwork() const
{
    return Params().IsRegTestNet();
}

bool WalletModel::isStakingStatusActive() const
{
    return wallet && wallet->pStakerStatus && wallet->pStakerStatus->IsActive();
}

bool WalletModel::isHDEnabled() const
{
    return wallet->IsHDEnabled();
}

bool WalletModel::upgradeWallet(std::string& upgradeError)
{
    WalletFeature features = FEATURE_PRE_SPLIT_KEYPOOL;

    // This action must be performed in a separate thread and not the main one.
    LOCK2(cs_main, wallet->cs_wallet);

    // Get version
    int prev_version = wallet->GetVersion();
    // Upgrade wallet's version
    wallet->SetMinVersion(features);
    wallet->SetMaxVersion(features);

    // Upgrade to HD
    return wallet->Upgrade(upgradeError, prev_version);
}

CAmount WalletModel::getBalance(const CCoinControl* coinControl, bool fUnlockedOnly) const
{
    if (coinControl) {
        CAmount nBalance = 0;
        std::vector<COutput> vCoins;
        wallet->AvailableCoins(&vCoins, coinControl);
        for (const COutput& out : vCoins) {
            bool fSkip = fUnlockedOnly && isLockedCoin(out.tx->GetHash(), out.i);
            if (out.fSpendable && !fSkip)
                nBalance += out.tx->vout[out.i].nValue;
        }

        return nBalance;
    }

    return wallet->GetAvailableBalance() - (fUnlockedOnly ? wallet->GetLockedCoins() : CAmount(0));
}

CAmount WalletModel::getUnlockedBalance(const CCoinControl* coinControl) const
{
    return getBalance(coinControl, true);
}

CAmount WalletModel::getLockedBalance() const
{
    return wallet->GetLockedCoins();
}

bool WalletModel::haveWatchOnly() const
{
    return fHaveWatchOnly;
}

void WalletModel::updateStatus()
{
    EncryptionStatus newEncryptionStatus = getEncryptionStatus();

    if (cachedEncryptionStatus != newEncryptionStatus)
        Q_EMIT encryptionStatusChanged(newEncryptionStatus);
}

bool WalletModel::isWalletUnlocked() const
{
    EncryptionStatus status = getEncryptionStatus();
    return (status == Unencrypted || status == Unlocked);
}

bool WalletModel::isWalletLocked(bool fFullUnlocked) const
{
    EncryptionStatus status = getEncryptionStatus();
    return (status == Locked || (!fFullUnlocked && status == UnlockedForStaking));
}

bool IsImportingOrReindexing()
{
    return fImporting || fReindex;
}

void WalletModel::pollBalanceChanged()
{
    // Wait a little bit more when the wallet is reindexing and/or importing, no need to lock cs_main so often.
    if (IsImportingOrReindexing()) {
        static uint8_t waitLonger = 0;
        waitLonger++;
        if (waitLonger < 10) // 10 seconds
            return;
        waitLonger = 0;
    }

    bool shouldUpdate = false;
    {
        // Get required locks upfront. This avoids the GUI from getting stuck on
        // periodical polls if the core is holding the locks for a longer time -
        // for example, during a wallet rescan.
        TRY_LOCK(cs_main, lockMain);
        if (!lockMain)
            return;
        TRY_LOCK(wallet->cs_wallet, lockWallet);
        if (!lockWallet)
            return;

        // Don't continue processing if the chain tip time is less than the first
        // key creation time and the wallet has no transactions yet.
        auto tip = chainActive.Tip();
        if (!tip)
            return;
        if (!fForceCheckBalanceChanged && wallet->mapWallet.empty() && tip->GetBlockTime() < getCreationTime())
            return;

        int chainHeight = tip->nHeight;
        if (fForceCheckBalanceChanged || chainHeight != cachedNumBlocks) {
            fForceCheckBalanceChanged = false;

            // Balance and number of transactions might have changed
            cachedNumBlocks = chainHeight;

            checkBalanceChanged(walletWrapper.getBalances());
            shouldUpdate = true;
        }
    }

    if (shouldUpdate) {
        if (transactionTableModel) {
            transactionTableModel->updateConfirmations();
        }

        // Address in receive tab may have been used
        Q_EMIT notifyReceiveAddressChanged();
    } else if (transactionTableModel && transactionTableModel->hasPendingSyncRefresh()) {
        transactionTableModel->updateConfirmations();
    }
}

void WalletModel::emitBalanceChanged()
{
    // Force update of UI elements even when no values have changed
   Q_EMIT balanceChanged(walletWrapper.getBalances());
}

void WalletModel::checkBalanceChanged(const interfaces::WalletBalances& newBalance)
{
    if (newBalance.balanceChanged(m_cached_balances)) {
        m_cached_balances = newBalance;
        Q_EMIT balanceChanged(m_cached_balances);
    }
}

void WalletModel::setWalletDefaultFee(CAmount fee)
{
    payTxFee = CFeeRate(fee);
}

bool WalletModel::hasWalletCustomFee()
{
    if (!optionsModel) return false;
    return optionsModel->data(optionsModel->index(OptionsModel::fUseCustomFee), Qt::EditRole).toBool();
}

bool WalletModel::getWalletCustomFee(CAmount& nFeeRet)
{
    nFeeRet = static_cast<CAmount>(optionsModel->data(optionsModel->index(OptionsModel::nCustomFee), Qt::EditRole).toLongLong());
    return hasWalletCustomFee();
}

void WalletModel::setWalletCustomFee(bool fUseCustomFee, const CAmount& nFee)
{
    if (!optionsModel) return;
    optionsModel->setData(optionsModel->index(OptionsModel::fUseCustomFee), fUseCustomFee);
    // do not update custom fee value when fUseCustomFee is set to false
    if (fUseCustomFee) {
        optionsModel->setData(optionsModel->index(OptionsModel::nCustomFee), static_cast<qlonglong>(nFee));
    }
}

void WalletModel::updateTransaction()
{
    // Balance and number of transactions might have changed
    fForceCheckBalanceChanged = true;
}

void WalletModel::updateAddressBook(const QString& address, const QString& label, bool isMine, const QString& purpose, int status)
{
    try {
        if (addressTableModel)
            addressTableModel->updateEntry(address, label, isMine, purpose, status);
    } catch (...) {
        std::cout << "Exception updateAddressBook" << std::endl;
    }
}

void WalletModel::updateWatchOnlyFlag(bool fHaveWatchonly)
{
    fHaveWatchOnly = fHaveWatchonly;
    Q_EMIT notifyWatchonlyChanged(fHaveWatchonly);
}

bool WalletModel::validateAddress(const QString& address)
{
    return IsValidDestinationString(address.toStdString());
}

bool WalletModel::updateAddressBookLabels(const CTxDestination& dest, const std::string& strName, const std::string& strPurpose)
{
    LOCK(wallet->cs_wallet);

    std::map<CTxDestination, AddressBook::CAddressBookData>::iterator mi = wallet->mapAddressBook.find(dest);

    // Check if we have a new address or an updated label
    if (mi == wallet->mapAddressBook.end()) {
        return wallet->SetAddressBook(dest, strName, strPurpose);
    } else if (mi->second.name != strName) {
        return wallet->SetAddressBook(dest, strName, ""); // "" means don't change purpose
    }
    return false;
}

WalletModel::SendCoinsReturn WalletModel::prepareTransaction(WalletModelTransaction& transaction, const CCoinControl* coinControl)
{
    CAmount total = 0;
    QList<SendCoinsRecipient> recipients = transaction.getRecipients();
    std::vector<CRecipient> vecSend;

    if (recipients.empty()) {
        return OK;
    }

    if (isStakingOnlyUnlocked()) {
        return StakingOnlyUnlocked;
    }

    QSet<QString> setAddress; // Used to detect duplicates
    int nAddresses = 0;

    // Pre-check input data for validity
    unsigned int nSubtractFeeCount = 0;
    const Consensus::Params& consensus = Params().GetConsensus();
    Q_FOREACH (const SendCoinsRecipient& rcp, recipients) {
        if (!validateAddress(rcp.address)) {
            return InvalidAddress;
        }
        if (rcp.amount <= 0 || !consensus.MoneyRange(rcp.amount) || rcp.amount > consensus.nMaxMoneyOut - total) {
            return InvalidAmount;
        }
        setAddress.insert(rcp.address);
        ++nAddresses;

        CScript scriptPubKey;
        CTxDestination out = DecodeDestination(rcp.address.toStdString());

        // Regular P2PK or P2PKH
        scriptPubKey = GetScriptForDestination(out);

        vecSend.push_back(CRecipient{scriptPubKey, rcp.amount, rcp.fSubtractFeeFromAmount});
        if (rcp.fSubtractFeeFromAmount) {
            ++nSubtractFeeCount;
        }

        total += rcp.amount;
    }
    if (setAddress.size() != nAddresses) {
        return DuplicateAddress;
    }

    CAmount nSpendableBalance = getUnlockedBalance(coinControl);

    if (total > nSpendableBalance) {
        return AmountExceedsBalance;
    }

    bool fEmitFailMessage = false;
    std::string strEmitFailReason;

    {
        LOCK2(cs_main, wallet->cs_wallet);

        CAmount nFeeRequired = 0;
        int nChangePosInOut = -1;
        std::string strFailReason;
        bool fCreated = false;

        CWalletTx* newTx = transaction.getTransaction();

        if (nSubtractFeeCount > 0) {
            // CWallet::CreateTransaction adds nFeeRet on top of vecSend amounts.
            // Probe fee with dummy signatures first, then deduct nFeeRequired evenly
            // across fSubtractFeeFromAmount recipients and converge in up to 3 passes.
            CWalletTx probeTx;
            CReserveKey probeChange(wallet);
            int nProbeChangePos = -1;
            CAmount nFeeToSubtract = 0;
            wallet->CreateTransaction(vecSend,
                                      probeTx,
                                      probeChange,
                                      nFeeToSubtract,
                                      nProbeChangePos,
                                      strFailReason,
                                      coinControl,
                                      recipients[0].inputType,
                                      false,
                                      0);
            probeChange.ReturnKey();
            if (nFeeToSubtract <= 0) {
                nFeeToSubtract = ::minRelayTxFee.GetFee(250);
            }

            QList<SendCoinsRecipient> adjustedRecipients = recipients;
            for (int pass = 0; pass < 3; ++pass) {
                std::vector<CRecipient> vecSendAdjusted = vecSend;
                adjustedRecipients = recipients;
                bool fFirstSubtracted = true;
                bool fTooSmall = false;
                int rcpIdx = 0;
                for (size_t i = 0; i < vecSendAdjusted.size(); ++i) {
                    if (vecSendAdjusted[i].fSubtractFeeFromAmount) {
                        CAmount share = nFeeToSubtract / static_cast<CAmount>(nSubtractFeeCount);
                        if (fFirstSubtracted) {
                            share += nFeeToSubtract % static_cast<CAmount>(nSubtractFeeCount);
                            fFirstSubtracted = false;
                        }
                        vecSendAdjusted[i].nAmount -= share;
                        if (vecSendAdjusted[i].nAmount <= 0 ||
                            CTxOut(vecSendAdjusted[i].nAmount, vecSendAdjusted[i].scriptPubKey).IsDust(::minRelayTxFee)) {
                            fTooSmall = true;
                            break;
                        }
                    }
                }
                for (int i = 0; i < adjustedRecipients.size() && !fTooSmall; ++i) {
                    if (adjustedRecipients[i].fSubtractFeeFromAmount) {
                        // Match adjusted amount back onto corresponding recipient entry
                        while (rcpIdx < static_cast<int>(vecSendAdjusted.size()) && !vecSendAdjusted[rcpIdx].fSubtractFeeFromAmount) {
                            ++rcpIdx;
                        }
                        if (rcpIdx < static_cast<int>(vecSendAdjusted.size())) {
                            adjustedRecipients[i].amount = vecSendAdjusted[rcpIdx].nAmount;
                            ++rcpIdx;
                        }
                    }
                }
                if (fTooSmall) {
                    strFailReason = tr("Transaction amount too small after deducting fee.").toStdString();
                    fCreated = false;
                    break;
                }

                if (transaction.getPossibleKeyChange()) {
                    transaction.getPossibleKeyChange()->ReturnKey();
                }
                transaction.newPossibleKeyChange(wallet);
                CReserveKey* keyChange = transaction.getPossibleKeyChange();
                nChangePosInOut = -1;
                nFeeRequired = 0;
                fCreated = wallet->CreateTransaction(vecSendAdjusted,
                                                     *newTx,
                                                     *keyChange,
                                                     nFeeRequired,
                                                     nChangePosInOut,
                                                     strFailReason,
                                                     coinControl,
                                                     recipients[0].inputType,
                                                     true,
                                                     nFeeToSubtract);
                if (fCreated && nFeeRequired == nFeeToSubtract) {
                    transaction.setRecipients(adjustedRecipients);
                    break;
                }
                if (nFeeRequired > nFeeToSubtract) {
                    nFeeToSubtract = nFeeRequired;
                    fCreated = false;
                } else if (fCreated) {
                    transaction.setRecipients(adjustedRecipients);
                    break;
                } else {
                    break;
                }
            }
        } else {
            transaction.newPossibleKeyChange(wallet);
            CReserveKey* keyChange = transaction.getPossibleKeyChange();
            fCreated = wallet->CreateTransaction(vecSend,
                                                 *newTx,
                                                 *keyChange,
                                                 nFeeRequired,
                                                 nChangePosInOut,
                                                 strFailReason,
                                                 coinControl,
                                                 recipients[0].inputType,
                                                 true,
                                                 0);
        }
        transaction.setTransactionFee(nFeeRequired);

        if (!fCreated) {
            if (nSubtractFeeCount == 0 && (total + nFeeRequired) > nSpendableBalance) {
                return SendCoinsReturn(AmountWithFeeExceedsBalance);
            }

            const bool fTooLarge =
                strFailReason == "Transaction too large" ||
                strFailReason == _("Transaction too large") ||
                strFailReason == "Transaction too large for fee policy" ||
                strFailReason == _("Transaction too large for fee policy");
            if (fTooLarge) {
                return SendCoinsReturn(TransactionTooLarge);
            }

            fEmitFailMessage = true;
            strEmitFailReason = strFailReason;
        } else {
            // reject insane fee
            if (nFeeRequired > ::minRelayTxFee.GetFee(transaction.getTransactionSize()) * 10000)
                return InsaneFee;
        }
    }

    if (fEmitFailMessage) {
        Q_EMIT message(tr("Send Coins"), tr("Transaction creation failed!\n%1").arg(
                QString::fromStdString(strEmitFailReason)),
                CClientUIInterface::MSG_ERROR);
        return TransactionCreationFailed;
    }

    return SendCoinsReturn(OK);
}

WalletModel::SendCoinsReturn WalletModel::sendCoins(WalletModelTransaction& transaction)
{
    QByteArray transaction_array; /* store serialized transaction */

    if (isStakingOnlyUnlocked()) {
        return StakingOnlyUnlocked;
    }

    // Double check tx before do anything
    CValidationState state;
    if (!CheckTransaction(*transaction.getTransaction(), state)) {
        return TransactionCheckFailed;
    }

    {
        LOCK2(cs_main, wallet->cs_wallet);
        CWalletTx* newTx = transaction.getTransaction();
        QList<SendCoinsRecipient> recipients = transaction.getRecipients();

        Q_FOREACH (const SendCoinsRecipient& rcp, recipients) {
            if (!rcp.message.isEmpty()) // Message from normal kristatech:URI (kristatech:XyZ...?message=example)
            {
                newTx->vOrderForm.push_back(std::make_pair("Message", rcp.message.toStdString()));
            }
        }

        CReserveKey* keyChange = transaction.getPossibleKeyChange();
        const CWallet::CommitResult& res = wallet->CommitTransaction(*newTx, *keyChange, g_connman.get());
        if (res.status != CWallet::CommitStatus::OK) {
            return SendCoinsReturn(res);
        }

        CTransaction* t = (CTransaction*)newTx;
        CDataStream ssTx(SER_NETWORK, PROTOCOL_VERSION);
        ssTx << *t;
        transaction_array.append(&(ssTx[0]), ssTx.size());
    }

    // Add addresses / update labels that we've sent to to the address book,
    // and emit coinsSent signal for each recipient
    Q_FOREACH (const SendCoinsRecipient& rcp, transaction.getRecipients()) {
        CTxDestination address = DecodeDestination(rcp.address.toStdString());
        std::string purpose = AddressBook::AddressBookPurpose::SEND;
        std::string strLabel = rcp.label.trimmed().toStdString();
        if (!strLabel.empty()) {
            updateAddressBookLabels(address, strLabel, purpose);
        }
        Q_EMIT coinsSent(wallet, rcp, transaction_array);
    }
    emitBalanceChanged(); // update balance immediately, otherwise there could be a short noticeable delay until pollBalanceChanged hits

    return SendCoinsReturn(OK);
}

const CWalletTx* WalletModel::getTx(uint256 id)
{
    return wallet->GetWalletTx(id);
}

OptionsModel* WalletModel::getOptionsModel()
{
    return optionsModel;
}

AddressTableModel* WalletModel::getAddressTableModel()
{
    return addressTableModel;
}

TransactionTableModel* WalletModel::getTransactionTableModel()
{
    return transactionTableModel;
}

RecentRequestsTableModel* WalletModel::getRecentRequestsTableModel()
{
    return recentRequestsTableModel;
}

WalletModel::EncryptionStatus WalletModel::getEncryptionStatus() const
{
    if (!wallet->IsCrypted()) {
        return Unencrypted;
    } else if (wallet->IsLocked()) {
        return Locked;
    } else if (wallet->fWalletUnlockStaking) {
        return UnlockedForStaking;
    } else {
        return Unlocked;
    }

}

bool WalletModel::setWalletEncrypted(bool encrypted, const SecureString& passphrase)
{
    if (encrypted) {
        // Encrypt
        return wallet->EncryptWallet(passphrase);
    } else {
        // Decrypt -- TODO; not supported yet
        return false;
    }
}

bool WalletModel::setWalletLocked(bool locked, const SecureString& passPhrase, bool stakingOnly)
{
    if (locked) {
        // Lock
        wallet->fWalletUnlockStaking = false;
        return wallet->Lock();
    } else {
        // Unlock
        return wallet->Unlock(passPhrase, stakingOnly);
    }
}

bool WalletModel::lockForStakingOnly(const SecureString& passPhrase)
{
    if (!wallet->IsLocked()) {
        wallet->fWalletUnlockStaking = true;
        return true;
    } else {
        return setWalletLocked(false, passPhrase, true);
    }
}

bool WalletModel::isStakingOnlyUnlocked()
{
    return wallet->fWalletUnlockStaking;
}

bool WalletModel::changePassphrase(const SecureString& oldPass, const SecureString& newPass)
{
    bool retval;
    {
        LOCK(wallet->cs_wallet);
        wallet->Lock(); // Make sure wallet is locked before attempting pass change
        retval = wallet->ChangeWalletPassphrase(oldPass, newPass);
    }
    return retval;
}

bool WalletModel::backupWallet(const QString& filename)
{
    //attempt regular backup
    if (!BackupWallet(*wallet, filename.toLocal8Bit().data())) {
        return error("ERROR: Failed to backup wallet!");
    }

    return true;
}


// Handlers for core signals
static void NotifyKeyStoreStatusChanged(WalletModel* walletmodel, CCryptoKeyStore* wallet)
{
    qDebug() << "NotifyKeyStoreStatusChanged";
    QMetaObject::invokeMethod(walletmodel, "updateStatus", Qt::QueuedConnection);
}

static void NotifyAddressBookChanged(WalletModel* walletmodel, CWallet* wallet, const CTxDestination& address, const std::string& label, bool isMine, const std::string& purpose, ChangeType status)
{
    QString strAddress = QString::fromStdString(pwalletMain->ParseIntoAddress(address, purpose));
    QString strLabel = QString::fromStdString(label);
    QString strPurpose = QString::fromStdString(purpose);

    qDebug() << "NotifyAddressBookChanged : " + strAddress + " " + strLabel + " isMine=" + QString::number(isMine) + " purpose=" + strPurpose + " status=" + QString::number(status);
    QMetaObject::invokeMethod(walletmodel, "updateAddressBook", Qt::QueuedConnection,
        Q_ARG(QString, strAddress),
        Q_ARG(QString, strLabel),
        Q_ARG(bool, isMine),
        Q_ARG(QString, strPurpose),
        Q_ARG(int, status));
}

// queue notifications to show a non freezing progress dialog e.g. for rescan
static bool fQueueNotifications = false;
static std::vector<std::pair<uint256, ChangeType> > vQueueNotifications;
static void NotifyTransactionChanged(WalletModel* walletmodel, CWallet* wallet, const uint256& hash, ChangeType status)
{
    if (fQueueNotifications) {
        vQueueNotifications.push_back(std::make_pair(hash, status));
        return;
    }

    QString strHash = QString::fromStdString(hash.GetHex());

    qDebug() << "NotifyTransactionChanged : " + strHash + " status= " + QString::number(status);
    QMetaObject::invokeMethod(walletmodel, "updateTransaction", Qt::QueuedConnection /*,
                              Q_ARG(QString, strHash),
                              Q_ARG(int, status)*/);
}

static void ShowProgress(WalletModel* walletmodel, const std::string& title, int nProgress)
{
    // emits signal "showProgress"
    QMetaObject::invokeMethod(walletmodel, "showProgress", Qt::QueuedConnection,
        Q_ARG(QString, QString::fromStdString(title)),
        Q_ARG(int, nProgress));
}

static void NotifyWatchonlyChanged(WalletModel* walletmodel, bool fHaveWatchonly)
{
    QMetaObject::invokeMethod(walletmodel, "updateWatchOnlyFlag", Qt::QueuedConnection,
        Q_ARG(bool, fHaveWatchonly));
}

static void NotifyWalletBacked(WalletModel* model, const bool& fSuccess, const std::string& filename)
{
    std::string message;
    std::string title = "Backup ";
    CClientUIInterface::MessageBoxFlags method;

    if (fSuccess) {
        message = "The wallet data was successfully saved to ";
        title += "Successful: ";
        method = CClientUIInterface::MessageBoxFlags::MSG_INFORMATION;
    } else {
        message = "There was an error trying to save the wallet data to ";
        title += "Failed: ";
        method = CClientUIInterface::MessageBoxFlags::MSG_ERROR;
    }

    message += _(filename.data());

    QMetaObject::invokeMethod(model, "message", Qt::QueuedConnection,
                              Q_ARG(QString, QString::fromStdString(title)),
                              Q_ARG(QString, QString::fromStdString(message)),
                              Q_ARG(unsigned int, (unsigned int)method));
}

void WalletModel::subscribeToCoreSignals()
{
    // Connect signals to wallet
    wallet->NotifyStatusChanged.connect(boost::bind(&NotifyKeyStoreStatusChanged, this, _1));
    wallet->NotifyAddressBookChanged.connect(boost::bind(NotifyAddressBookChanged, this, _1, _2, _3, _4, _5, _6));
    wallet->NotifyTransactionChanged.connect(boost::bind(NotifyTransactionChanged, this, _1, _2, _3));
    wallet->ShowProgress.connect(boost::bind(ShowProgress, this, _1, _2));
    wallet->NotifyWatchonlyChanged.connect(boost::bind(NotifyWatchonlyChanged, this, _1));
    wallet->NotifyWalletBacked.connect(boost::bind(NotifyWalletBacked, this, _1, _2));
}

void WalletModel::unsubscribeFromCoreSignals()
{
    // Disconnect signals from wallet
    wallet->NotifyStatusChanged.disconnect(boost::bind(&NotifyKeyStoreStatusChanged, this, _1));
    wallet->NotifyAddressBookChanged.disconnect(boost::bind(NotifyAddressBookChanged, this, _1, _2, _3, _4, _5, _6));
    wallet->NotifyTransactionChanged.disconnect(boost::bind(NotifyTransactionChanged, this, _1, _2, _3));
    wallet->ShowProgress.disconnect(boost::bind(ShowProgress, this, _1, _2));
    wallet->NotifyWatchonlyChanged.disconnect(boost::bind(NotifyWatchonlyChanged, this, _1));
    wallet->NotifyWalletBacked.disconnect(boost::bind(NotifyWalletBacked, this, _1, _2));
}

// WalletModel::UnlockContext implementation
WalletModel::UnlockContext WalletModel::requestUnlock()
{
    const WalletModel::EncryptionStatus status_before = getEncryptionStatus();
    if (status_before == Locked || status_before == UnlockedForStaking)
    {
        // Request UI to unlock wallet
        Q_EMIT requireUnlock();
    }
    // If wallet is still locked, unlock was failed or cancelled, mark context as invalid
    bool valid = isWalletUnlocked();

    return UnlockContext(this, valid, status_before);
}

WalletModel::UnlockContext::UnlockContext(WalletModel *_wallet, bool _valid, const WalletModel::EncryptionStatus& status_before):
        wallet(_wallet),
        valid(_valid),
        was_status(status_before),
        relock(status_before == Locked || status_before == UnlockedForStaking)
{
}

WalletModel::UnlockContext::~UnlockContext()
{
    if (valid && relock && wallet) {
        if (was_status == Locked) wallet->setWalletLocked(true);
        else if (was_status == UnlockedForStaking) wallet->lockForStakingOnly();
        wallet->updateStatus();
    }
}

void WalletModel::UnlockContext::CopyFrom(UnlockContext&& rhs)
{
    // Transfer context; old object no longer relocks wallet
    *this = rhs;
    rhs.relock = false;
}

bool WalletModel::getPubKey(const CKeyID& address, CPubKey& vchPubKeyOut) const
{
    return wallet->GetPubKey(address, vchPubKeyOut);
}

int64_t WalletModel::getCreationTime() const {
    return wallet->nTimeFirstKey;
}

int64_t WalletModel::getKeyCreationTime(const CPubKey& key)
{
    return pwalletMain->GetKeyCreationTime(key);
}

int64_t WalletModel::getKeyCreationTime(const CTxDestination& address)
{
    if (this->isMine(address)) {
        return pwalletMain->GetKeyCreationTime(address);
    }
    return 0;
}

PairResult WalletModel::getNewAddress(Destination& ret, std::string label) const
{
    CTxDestination dest;
    PairResult res = wallet->getNewAddress(dest, label);
    if (res.result) ret = Destination(dest);
    return res;
}

bool WalletModel::updateAddressBookPurpose(const QString &addressStr, const std::string& purpose)
{
    CTxDestination address = DecodeDestination(addressStr.toStdString());
    if (!IsValidDestination(address))
        return error("Invalid KRISTA address");
    return pwalletMain->SetAddressBook(address, getLabelForAddress(address), purpose);
}

bool WalletModel::getKeyId(const CTxDestination& address, CKeyID& keyID)
{
    if (!IsValidDestination(address))
        return error("Invalid KRISTA address");

    if (const CKeyID* inKeyID = boost::get<CKeyID>(&address)) {
        keyID = *inKeyID;
        return true;
    }
    if (const WitnessV0KeyHash* witKeyID = boost::get<WitnessV0KeyHash>(&address)) {
        keyID = CKeyID(*witKeyID);
        return true;
    }
    return error("Unable to get KeyID from KRISTA address");
}

std::string WalletModel::getLabelForAddress(const CTxDestination& address)
{
    std::string label = "";
    {
        LOCK(wallet->cs_wallet);
        std::map<CTxDestination, AddressBook::CAddressBookData>::iterator mi = wallet->mapAddressBook.find(address);
        if (mi != wallet->mapAddressBook.end()) {
            label = mi->second.name;
        }
    }
    return label;
}

// returns a list of COutputs from COutPoints
void WalletModel::getOutputs(const std::vector<COutPoint>& vOutpoints, std::vector<COutput>& vOutputs)
{
    LOCK2(cs_main, wallet->cs_wallet);
    for (const COutPoint& outpoint : vOutpoints) {
        if (!wallet->mapWallet.count(outpoint.hash)) continue;
        bool fConflicted;
        const int nDepth = wallet->mapWallet[outpoint.hash].GetDepthAndMempool(fConflicted);
        if (nDepth < 0 || fConflicted) continue;
        COutput out(&wallet->mapWallet[outpoint.hash], outpoint.n, nDepth, true, true);
        vOutputs.push_back(out);
    }
}

// returns a COutPoint of collateral amount if found
bool WalletModel::getMNCollateralCandidate(COutPoint& outPoint)
{
    const dip3::CDeterministicMNList dip3List = deterministicMNManager
        ? deterministicMNManager->GetListAtChainTip()
        : dip3::CDeterministicMNList();
    std::vector<COutput> vCoins;
    wallet->AvailableCoins(&vCoins, nullptr, ONLY_10000);
    for (const COutput& out : vCoins) {
        if (!out.fSpendable) {
            continue;
        }
        const COutPoint cand(out.tx->GetHash(), out.i);
        // Skip locked collaterals, existing DIP3 registrations, and wallet mnmeta drafts
        if (isLockedCoin(cand.hash, cand.n) || dip3List.GetMNByCollateral(cand) != nullptr) {
            continue;
        }
        CMasternodeWalletRecord metaRec;
        if (wallet && wallet->GetMasternodeMeta(cand, metaRec)) {
            continue;
        }
        outPoint = cand;
        return true;
    }
    return false;
}

bool WalletModel::addOrUpdateMasternodeMeta(const CMasternodeWalletRecord& record)
{
    return wallet ? wallet->AddOrUpdateMasternodeMeta(record) : false;
}

bool WalletModel::removeMasternodeMeta(const COutPoint& outpoint)
{
    return wallet ? wallet->RemoveMasternodeMeta(outpoint) : false;
}

bool WalletModel::setMasternodeAlias(const COutPoint& outpoint, const QString& alias, QString& errorOut, const uint256& proTxHashHint)
{
    if (!wallet) {
        errorOut = tr("Wallet is not available.");
        return false;
    }
    std::string strErr;
    const bool ok = wallet->SetMasternodeAlias(outpoint, alias.toStdString(), strErr, proTxHashHint);
    errorOut = QString::fromStdString(strErr);
    return ok;
}

bool WalletModel::getMasternodeMeta(const COutPoint& outpoint, CMasternodeWalletRecord& recordOut) const
{
    return wallet ? wallet->GetMasternodeMeta(outpoint, recordOut) : false;
}

bool WalletModel::getMasternodeMetaByAlias(const QString& alias, CMasternodeWalletRecord& recordOut) const
{
    return wallet ? wallet->GetMasternodeMetaByAlias(alias.toStdString(), recordOut) : false;
}

bool WalletModel::hasMasternodeAlias(const QString& alias) const
{
    return wallet ? wallet->HasMasternodeAlias(alias.toStdString()) : false;
}

bool WalletModel::hasMasternodeOperatorKey(const COutPoint& outpoint) const
{
    return wallet ? wallet->HasMasternodeOperatorKey(outpoint) : false;
}

bool WalletModel::getMasternodeOperatorKeys(const COutPoint& outpoint, CKey& ecdsaKeyOut, CBLSSecretKey& blsKeyOut) const
{
    return wallet ? wallet->GetMasternodeOperatorKeys(outpoint, ecdsaKeyOut, blsKeyOut) : false;
}

bool WalletModel::storeMasternodeOperatorKeyPair(const CKey& ecdsaKey, CKeyID& keyIDOut, std::string& strBlsPubKeyOut)
{
    return wallet ? wallet->StoreMasternodeOperatorKeyPair(ecdsaKey, keyIDOut, strBlsPubKeyOut) : false;
}

std::vector<CMasternodeWalletRecord> WalletModel::getAllMasternodeMeta() const
{
    return wallet ? wallet->GetAllMasternodeMeta() : std::vector<CMasternodeWalletRecord>();
}

bool WalletModel::runConsolidation(CAmount targetAmount, bool dryRun, ConsolidationPlan& planOut, QString& errorOut)
{
    planOut = ConsolidationPlan{};
    if (!wallet) {
        errorOut = tr("Wallet is not initialized.");
        return false;
    }
    if (isStakingOnlyUnlocked()) {
        errorOut = tr("Wallet is unlocked for staking only.");
        return false;
    }

    std::vector<COutput> vCoins;
    wallet->AvailableCoins(&vCoins, nullptr, ALL_COINS);

    std::vector<COutput> spendable;
    spendable.reserve(vCoins.size());
    for (const COutput& out : vCoins) {
        if (!out.fSpendable || isLockedCoin(out.tx->GetHash(), out.i)) {
            continue;
        }
        if (targetAmount > 0 && out.tx->vout[out.i].nValue >= targetAmount) {
            continue;
        }
        spendable.push_back(out);
    }

    if (targetAmount > 0) {
        std::sort(spendable.begin(), spendable.end(), [](const COutput& a, const COutput& b) {
            return a.tx->vout[a.i].nValue > b.tx->vout[b.i].nValue;
        });
    } else {
        std::sort(spendable.begin(), spendable.end(), [](const COutput& a, const COutput& b) {
            return a.tx->vout[a.i].nValue < b.tx->vout[b.i].nValue;
        });
    }

    static const size_t MAX_BATCH_INPUTS = 300;
    static const size_t MAX_BATCHES = 20;

    std::vector<std::vector<COutput>> batches;
    CAmount accumulated = 0;
    size_t idx = 0;
    while (idx < spendable.size() && batches.size() < MAX_BATCHES) {
        std::vector<COutput> batch;
        CAmount batchSum = 0;
        while (idx < spendable.size() && batch.size() < MAX_BATCH_INPUTS) {
            batch.push_back(spendable[idx]);
            batchSum += spendable[idx].tx->vout[spendable[idx].i].nValue;
            idx++;
            if (targetAmount > 0 && batch.size() >= 2 && (accumulated + batchSum) >= targetAmount + COIN) {
                break;
            }
        }
        if (batch.size() < 2) {
            break;
        }
        batches.push_back(std::move(batch));
        accumulated += batchSum;
        if (targetAmount > 0 && accumulated >= targetAmount + COIN) {
            break;
        }
    }

    if (batches.empty()) {
        errorOut = tr("No fragmented UTXOs available to consolidate.");
        return false;
    }

    QString previewDestAddr;
    if (dryRun) {
        CTxDestination previewDest;
        if (!ExtractDestination(spendable[0].tx->vout[spendable[0].i].scriptPubKey, previewDest) || !IsValidDestination(previewDest)) {
            errorOut = tr("Failed to derive preview destination for consolidation.");
            return false;
        }
        previewDestAddr = QString::fromStdString(EncodeDestination(previewDest));
    }

    for (const auto& batch : batches) {
        QString batchDestAddr = previewDestAddr;
        std::unique_ptr<CReserveKey> batchReserveKey;
        if (!dryRun) {
            batchReserveKey.reset(new CReserveKey(wallet));
            CPubKey internalPubKey;
            if (!batchReserveKey->GetReservedKey(internalPubKey, true)) {
                errorOut = tr("Failed to reserve internal change key for consolidation.");
                return false;
            }
            batchDestAddr = QString::fromStdString(EncodeDestination(internalPubKey.GetID()));
        }

        CCoinControl cc;
        cc.fAllowOtherInputs = false;
        CAmount batchSum = 0;
        for (const COutput& out : batch) {
            cc.Select(COutPoint(out.tx->GetHash(), out.i));
            batchSum += out.tx->vout[out.i].nValue;
        }

        SendCoinsRecipient rec(batchDestAddr, QString(), batchSum, QString());
        rec.fSubtractFeeFromAmount = true;
        QList<SendCoinsRecipient> recipients;
        recipients.append(rec);
        WalletModelTransaction tx(recipients);

        SendCoinsReturn prepStatus = prepareTransaction(tx, &cc);
        if (prepStatus.status != OK) {
            errorOut = tr("Failed to prepare UTXO consolidation batch (status %1).").arg(static_cast<int>(prepStatus.status));
            return false;
        }

        if (!dryRun) {
            SendCoinsReturn sendStatus = sendCoins(tx);
            if (sendStatus.status != OK) {
                errorOut = tr("Failed to broadcast UTXO consolidation batch (status %1).").arg(static_cast<int>(sendStatus.status));
                return false;
            }
            if (batchReserveKey) {
                batchReserveKey->KeepKey();
            }
        }

        planOut.batchCount++;
        planOut.inputCount += static_cast<int>(batch.size());
        planOut.totalInputAmount += batchSum;
        planOut.estimatedFee += tx.getTransactionFee();
        planOut.totalBytes += static_cast<int>(tx.getTransactionSize());
    }

    return true;
}

bool WalletModel::previewConsolidation(CAmount targetAmount, ConsolidationPlan& planOut, QString& errorOut)
{
    return runConsolidation(targetAmount, true, planOut, errorOut);
}

bool WalletModel::executeConsolidation(CAmount targetAmount, ConsolidationPlan& resultOut, QString& errorOut)
{
    return runConsolidation(targetAmount, false, resultOut, errorOut);
}

bool WalletModel::setCpuMiningEnabled(bool enable, int threads)
{
    if (!wallet) return false;
    if (threads > 0) {
        SetGenProcLimit(threads);
    }
    GenerateBitcoins(enable, wallet, enable ? threads : 0);
    return true;
}

bool WalletModel::registerMinerTrack(const QString& track, const QString& targetAddress, QString& resultOrError)
{
    const std::string targetAddrStr = targetAddress.trimmed().toStdString();
    try {
        JSONRPCRequest req;
        req.strMethod = "registerminer";
        req.params = UniValue(UniValue::VARR);
        req.params.push_back(track.toStdString());
        if (!targetAddrStr.empty()) {
            req.params.push_back(NullUniValue);
            req.params.push_back(targetAddrStr);
        }
        UniValue res = tableRPC.execute(req);
        resultOrError = QString::fromStdString(res.get_str());
        return true;
    } catch (const UniValue& objError) {
        resultOrError = QString::fromStdString(find_value(objError, "message").get_str());
        return false;
    } catch (const std::exception& e) {
        resultOrError = QString::fromStdString(e.what());
        return false;
    }
}

void WalletModel::cancelMinerPoWRegistration()
{
    CancelMinerPoWRegistration();
}

void WalletModel::resetMinerPoWRegistrationCancel()
{
    ResetMinerPoWRegistrationCancel();
}

bool WalletModel::getMinerBalanceSnapshot(CAmount& availableOut, CAmount& immatureOut, size_t& walletTxCountOut, bool& fLockedOut) const
{
    if (!wallet) return false;
    TRY_LOCK(wallet->cs_wallet, lockWallet);
    if (!lockWallet) return false;
    availableOut = wallet->GetAvailableBalance();
    immatureOut = wallet->GetImmatureBalance();
    walletTxCountOut = wallet->mapWallet.size();
    fLockedOut = wallet->IsLocked();
    return true;
}

bool WalletModel::hasMinerKeyOrScript(const CKeyID& kid, const CTxOut& txout) const
{
    if (!wallet) return false;
    LOCK(wallet->cs_wallet);
    return wallet->HaveKey(kid) || (wallet->IsMine(txout) & ISMINE_ALL);
}

bool WalletModel::isOutpointOwnedAndSpent(const COutPoint& outpoint, bool& fMineOut, bool& fSpentOut) const
{
    fMineOut = false;
    fSpentOut = false;
    if (!wallet) return false;
    LOCK2(cs_main, wallet->cs_wallet);
    auto it = wallet->mapWallet.find(outpoint.hash);
    if (it != wallet->mapWallet.end() && outpoint.n < it->second.vout.size()) {
        fMineOut = (wallet->IsMine(it->second.vout[outpoint.n]) & ISMINE_ALL) != 0;
        fSpentOut = wallet->IsSpent(outpoint.hash, outpoint.n);
        return true;
    }
    return false;
}

bool WalletModel::isSpent(const COutPoint& outpoint) const
{
    LOCK2(cs_main, wallet->cs_wallet);
    return wallet->IsSpent(outpoint.hash, outpoint.n);
}

// AvailableCoins + LockedCoins grouped by wallet address (put change in one group with wallet address)
void WalletModel::listCoins(std::map<QString, std::vector<COutput> >& mapCoins) const
{
    std::vector<COutput> vCoins;
    wallet->AvailableCoins(&vCoins);

    LOCK2(cs_main, wallet->cs_wallet); // ListLockedCoins, mapWallet
    std::vector<COutPoint> vLockedCoins;
    wallet->ListLockedCoins(vLockedCoins);

    // add locked coins
    for (const COutPoint& outpoint : vLockedCoins) {
        auto it = wallet->mapWallet.find(outpoint.hash);
        if (it == wallet->mapWallet.end()) continue;
        bool fConflicted;
        int nDepth = it->second.GetDepthAndMempool(fConflicted);
        if (nDepth < 0 || fConflicted) continue;
        COutput out(&it->second, outpoint.n, nDepth, true, true);
        if (outpoint.n < out.tx->vout.size() &&
                (wallet->IsMine(out.tx->vout[outpoint.n]) & ISMINE_SPENDABLE_ALL) != ISMINE_NO)
            vCoins.push_back(out);
    }

    struct ScriptCoinInfo {
        bool hasDest{false};
        bool isChange{false};
        QString sAddress;
        std::vector<COutput>* pGroupVec{nullptr};
    };
    std::map<CScript, ScriptCoinInfo> mapScriptInfo;
    std::map<const CWalletTx*, std::vector<COutput>*> mapChangeTxGroup;

    auto getScriptInfo = [&](const CTxOut& txout) -> ScriptCoinInfo& {
        auto it = mapScriptInfo.find(txout.scriptPubKey);
        if (it != mapScriptInfo.end()) {
            return it->second;
        }
        ScriptCoinInfo info;
        CTxDestination address;
        info.hasDest = ExtractDestination(txout.scriptPubKey, address);
        if (info.hasDest) {
            info.sAddress = QString::fromStdString(EncodeDestination(address));
            info.isChange = (::IsMine(*wallet, txout.scriptPubKey) != ISMINE_NO) && !wallet->mapAddressBook.count(address);
            if (!info.isChange) {
                info.pGroupVec = &mapCoins[info.sAddress];
            }
        } else {
            info.isChange = (::IsMine(*wallet, txout.scriptPubKey) != ISMINE_NO);
        }
        return mapScriptInfo.emplace(txout.scriptPubKey, std::move(info)).first->second;
    };

    for (const COutput& out : vCoins) {
        if (!out.fSpendable)
            continue;

        ScriptCoinInfo& outInfo = getScriptInfo(out.tx->vout[out.i]);
        if (!outInfo.isChange) {
            if (outInfo.pGroupVec) {
                outInfo.pGroupVec->push_back(out);
            }
            continue;
        }

        auto txCacheIt = mapChangeTxGroup.find(out.tx);
        if (txCacheIt != mapChangeTxGroup.end()) {
            if (txCacheIt->second) {
                txCacheIt->second->push_back(out);
            }
            continue;
        }

        COutput cout = out;
        ScriptCoinInfo* curInfo = &outInfo;
        while (curInfo->isChange && cout.tx->vin.size() > 0) {
            auto prevIt = wallet->mapWallet.find(cout.tx->vin[0].prevout.hash);
            if (prevIt == wallet->mapWallet.end()) break;
            const CWalletTx& prevTx = prevIt->second;
            unsigned int prevN = cout.tx->vin[0].prevout.n;
            if (prevN >= prevTx.vout.size() || !wallet->IsMine(prevTx.vout[prevN])) break;

            auto prevCacheIt = mapChangeTxGroup.find(&prevTx);
            if (prevCacheIt != mapChangeTxGroup.end()) {
                mapChangeTxGroup[out.tx] = prevCacheIt->second;
                if (prevCacheIt->second) {
                    prevCacheIt->second->push_back(out);
                }
                curInfo = nullptr;
                break;
            }

            cout = COutput(&prevTx, prevN, 0, true, true);
            curInfo = &getScriptInfo(cout.tx->vout[cout.i]);
        }

        if (!curInfo) {
            continue;
        }

        std::vector<COutput>* pTargetVec = nullptr;
        if (curInfo->hasDest) {
            if (!curInfo->pGroupVec) {
                curInfo->pGroupVec = &mapCoins[curInfo->sAddress];
            }
            pTargetVec = curInfo->pGroupVec;
        }
        mapChangeTxGroup[out.tx] = pTargetVec;
        if (pTargetVec) {
            pTargetVec->push_back(out);
        }
    }
}

bool WalletModel::isLockedCoin(uint256 hash, unsigned int n) const
{
    LOCK2(cs_main, wallet->cs_wallet);
    return wallet->IsLockedCoin(hash, n);
}

void WalletModel::lockCoin(COutPoint& output)
{
    LOCK2(cs_main, wallet->cs_wallet);
    wallet->LockCoin(output);
}

void WalletModel::unlockCoin(COutPoint& output)
{
    LOCK2(cs_main, wallet->cs_wallet);
    wallet->UnlockCoin(output);
}

void WalletModel::listLockedCoins(std::vector<COutPoint>& vOutpts)
{
    LOCK2(cs_main, wallet->cs_wallet);
    wallet->ListLockedCoins(vOutpts);
}

void WalletModel::loadReceiveRequests(std::vector<std::string>& vReceiveRequests)
{
    LOCK(wallet->cs_wallet);
    for (const PAIRTYPE(CTxDestination, AddressBook::CAddressBookData) & item : wallet->mapAddressBook)
        for (const PAIRTYPE(std::string, std::string) & item2 : item.second.destdata)
            if (item2.first.size() > 2 && item2.first.substr(0, 2) == "rr") // receive request
                vReceiveRequests.push_back(item2.second);
}

bool WalletModel::saveReceiveRequest(const std::string& sAddress, const int64_t nId, const std::string& sRequest)
{
    CTxDestination dest = DecodeDestination(sAddress);

    std::stringstream ss;
    ss << nId;
    std::string key = "rr" + ss.str(); // "rr" prefix = "receive request" in destdata

    LOCK(wallet->cs_wallet);
    if (sRequest.empty())
        return wallet->EraseDestData(dest, key);
    else
        return wallet->AddDestData(dest, key, sRequest);
}

bool WalletModel::isMine(const CTxDestination& address)
{
    return IsMine(*wallet, address);
}

bool WalletModel::isMine(const QString& addressStr)
{
    return IsMine(*wallet, DecodeDestination(addressStr.toStdString()));
}

bool WalletModel::isUsed(CTxDestination address)
{
    return wallet->IsUsed(address);
}

bool WalletModel::getWalletActivitySummary(WalletActivitySummary& out, bool nonBlocking) const
{
    if (!wallet) return false;

    auto computeSummary = [&]() -> bool {
        const uint256 curTip = chainActive.Tip() ? chainActive.Tip()->GetBlockHash() : uint256();
        const size_t curTxCount = wallet->mapWallet.size();
        if (m_activityCacheValid && m_activityCache.tipHash == curTip && m_activityCache.walletTxCount == curTxCount) {
            out = m_activityCache;
            return true;
        }

        WalletActivitySummary summary;
        summary.tipHash = curTip;
        summary.walletTxCount = curTxCount;
        summary.rewards.reserve(curTxCount * 2);

        for (const auto& kv : wallet->mapWallet) {
            const CWalletTx& wtx = kv.second;
            int64_t txTime = wtx.GetTxTime();

            if (!wtx.hashUnset()) {
                auto bi = mapBlockIndex.find(wtx.hashBlock);
                if (bi == mapBlockIndex.end() || bi->second == nullptr || !chainActive.Contains(bi->second)) {
                    ++summary.countExcludedOrphan;
                    continue;
                }
                txTime = bi->second->GetBlockTime();
            } else if (wtx.isAbandoned() || wtx.GetDepthInMainChain() < 0 || !wtx.InMempool()) {
                ++summary.countExcludedOrphan;
                continue;
            }

            const QList<TransactionRecord> parts = TransactionRecord::decomposeTransaction(wallet, wtx);
            if (!parts.empty()) {
                ++summary.countTotalTx;
            }
            bool allInputsFromMe = false;
            if (!wtx.IsCoinBase() && !wtx.IsCoinStake() && !wtx.vin.empty()) {
                allInputsFromMe = true;
                for (const CTxIn& txin : wtx.vin) {
                    if (wallet->IsMine(txin) == ISMINE_NO) {
                        allInputsFromMe = false;
                        break;
                    }
                }
                if (allInputsFromMe) {
                    const CAmount nDebit = wtx.GetDebit(ISMINE_ALL);
                    const CAmount nValOut = wtx.GetValueOut();
                    if (nDebit > nValOut) {
                        summary.totalFees += (nDebit - nValOut);
                    }
                    for (const CTxOut& txout : wtx.vout) {
                        if (wallet->IsMine(txout) == ISMINE_NO && txout.nValue > 0) {
                            summary.totalSent += txout.nValue;
                        }
                    }
                }
            }
            for (const TransactionRecord& rec : parts) {
                const CAmount netAmt = rec.credit + rec.debit;
                const CAmount absAmt = std::llabs(netAmt);

                if (rec.type == TransactionRecord::StakeMint ||
                    rec.type == TransactionRecord::MNReward ||
                    rec.type == TransactionRecord::LlmqReward ||
                    rec.type == TransactionRecord::AdamReward ||
                    rec.type == TransactionRecord::Generated) {
                    WalletActivityEntry entry;
                    entry.time = txTime;
                    entry.type = rec.type;
                    entry.amount = absAmt;
                    summary.rewards.push_back(entry);
                } else if (!allInputsFromMe && netAmt < 0 &&
                           (rec.type == TransactionRecord::SendToAddress || rec.type == TransactionRecord::SendToOther)) {
                    summary.totalSent += absAmt;
                } else if (rec.type == TransactionRecord::RecvWithAddress ||
                           rec.type == TransactionRecord::RecvFromOther) {
                    summary.totalReceived += absAmt;
                }
            }
        }

        m_activityCache = summary;
        m_activityCacheValid = true;
        out = summary;
        return true;
    };

    if (nonBlocking) {
        TRY_LOCK(cs_main, lockMain);
        if (!lockMain) return false;
        TRY_LOCK(wallet->cs_wallet, lockWallet);
        if (!lockWallet) return false;
        return computeSummary();
    }

    LOCK2(cs_main, wallet->cs_wallet);
    return computeSummary();
}

bool WalletModel::validateSilentPaymentAddress(const QString& address, QString* errorOut) const
{
    const std::string addrStr = address.trimmed().toStdString();
    if (addrStr.empty()) {
        if (errorOut) *errorOut = tr("Address is empty");
        return false;
    }
    silentpayments::SilentPaymentAddress parsed;
    std::string err;
    const bool ok = silentpayments::DecodeSilentPaymentAddress(addrStr, Params().SilentPaymentHRP(), parsed, err);
    if (!ok && errorOut) {
        *errorOut = QString::fromStdString(err);
    }
    return ok;
}

bool WalletModel::isSilentPaymentsEnabled() const
{
    if (!wallet) return false;
    LOCK(wallet->cs_wallet);
    return wallet->IsSilentPaymentsEnabled();
}

int WalletModel::getSilentPaymentBirthdayHeight() const
{
    if (!wallet) return 0;
    LOCK(wallet->cs_wallet);
    return wallet->IsSilentPaymentsEnabled() ? wallet->m_sp_meta.birthdayHeight : 0;
}

bool WalletModel::getSilentPaymentAddress(bool useLabel,
                                          uint32_t labelIndex,
                                          const QString& labelName,
                                          QString& addrOut,
                                          QString& errOut)
{
    addrOut.clear();
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }
    if (wallet->IsPrivateKeysDisabled()) {
        errOut = tr("Silent Payments are not available for watch-only wallets");
        return false;
    }

    LOCK2(cs_main, wallet->cs_wallet);
    if ((!wallet->IsSilentPaymentsEnabled() || useLabel) && wallet->IsLocked()) {
        errOut = tr("Wallet is locked; unlock to derive Silent Payment keys");
        return false;
    }

    std::string addrStd;
    std::string errStd;
    silentpayments::SilentPaymentAddress parsed;
    if (!wallet->GetSilentPaymentAddress(useLabel, labelIndex, labelName.toStdString(), addrStd, parsed, errStd)) {
        errOut = errStd.empty() ? tr("Failed to derive Silent Payment address") : QString::fromStdString(errStd);
        return false;
    }

    addrOut = QString::fromStdString(addrStd);
    return true;
}

bool WalletModel::scanSilentPayments(int startHeight,
                                       int stopHeight,
                                       int& blocksScannedOut,
                                       int& outputsFoundOut,
                                       CAmount& amountFoundOut,
                                       QString& errOut)
{
    blocksScannedOut = 0;
    outputsFoundOut = 0;
    amountFoundOut = 0;
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }
    if (wallet->IsPrivateKeysDisabled()) {
        errOut = tr("Silent Payment scanning requires private keys");
        return false;
    }

    CWallet::SilentPaymentScanResult scanRes;
    {
        LOCK2(cs_main, wallet->cs_wallet);
        if (wallet->IsLocked()) {
            errOut = tr("Wallet is locked; full unlock is required to scan Silent Payments");
            return false;
        }
        const int tipHeight = std::max(0, chainActive.Height());
        const int resolvedStart = (startHeight < 0)
            ? (wallet->IsSilentPaymentsEnabled() ? wallet->m_sp_meta.birthdayHeight : 0)
            : startHeight;
        const int resolvedStop = (stopHeight < 0) ? tipHeight : stopHeight;

        std::string errStd;
        if (!wallet->ScanBlockRangeForSilentPayments(resolvedStart, resolvedStop, scanRes, errStd)) {
            errOut = errStd.empty() ? tr("Silent Payment scan failed") : QString::fromStdString(errStd);
            return false;
        }
    }

    blocksScannedOut = scanRes.blocksScanned;
    outputsFoundOut = scanRes.outputsFound;
    amountFoundOut = scanRes.totalAmount;
    if (outputsFoundOut > 0) {
        pollBalanceChanged();
        emitBalanceChanged();
    }
    return true;
}

bool WalletModel::sendSilentPayment(const QString& spAddress,
                                      CAmount amount,
                                      bool subtractFee,
                                      const QString& comment,
                                      const QString& commentTo,
                                      QString& txidOut,
                                      QString& derivedAddrOut,
                                      CAmount& feeOut,
                                      QString& errOut)
{
    txidOut.clear();
    derivedAddrOut.clear();
    feeOut = 0;
    errOut.clear();

    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }
    if (wallet->IsPrivateKeysDisabled()) {
        errOut = tr("Cannot send from a watch-only wallet");
        return false;
    }
    if (amount <= 0) {
        errOut = tr("Amount must be greater than zero");
        return false;
    }

    silentpayments::SilentPaymentAddress recipientAddr;
    std::string decodeErr;
    if (!silentpayments::DecodeSilentPaymentAddress(spAddress.trimmed().toStdString(), Params().SilentPaymentHRP(), recipientAddr, decodeErr)) {
        errOut = QString::fromStdString(decodeErr);
        return false;
    }

    {
        LOCK2(cs_main, wallet->cs_wallet);
        if (wallet->IsLocked()) {
            errOut = tr("Wallet is locked; unlock before sending");
            return false;
        }

        CWalletTx wtxNew;
        CScript derivedScript;
        std::string sendErr;
        if (!wallet->SendSilentPayment(recipientAddr,
                                       amount,
                                       subtractFee,
                                       comment.toStdString(),
                                       commentTo.toStdString(),
                                       g_connman.get(),
                                       wtxNew,
                                       derivedScript,
                                       feeOut,
                                       sendErr)) {
            errOut = sendErr.empty() ? tr("Failed to send Silent Payment") : QString::fromStdString(sendErr);
            return false;
        }

        txidOut = QString::fromStdString(wtxNew.GetHash().GetHex());
        CTxDestination outDest;
        if (ExtractDestination(derivedScript, outDest)) {
            derivedAddrOut = QString::fromStdString(EncodeDestination(outDest));
        }
    }

    emitBalanceChanged();
    return true;
}

QString WalletModel::getWalletDatabaseFormat() const
{
    if (!wallet) return QStringLiteral("unknown");
    const fs::path absPath = ResolveWalletDBPath(wallet->strWalletFile);
    const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
    return QString::fromLatin1(WalletDBFormatToString(fmt));
}

bool WalletModel::isWalletSQLite() const
{
    return getWalletDatabaseFormat() == QStringLiteral("sqlite");
}

bool WalletModel::migrateWalletToSQLite(QString& summaryOut, QString& errOut)
{
    summaryOut.clear();
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }
    if (isWalletSQLite()) {
        errOut = tr("Wallet is already using the SQLite3 backend");
        return false;
    }

    bool needUnlock = false;
    {
        LOCK(wallet->cs_wallet);
        needUnlock = wallet->IsCrypted() && (wallet->IsLocked() || wallet->fWalletUnlockStaking);
    }

    std::unique_ptr<UnlockContext> unlockCtx;
    if (needUnlock) {
        unlockCtx.reset(new UnlockContext(requestUnlock()));
        LOCK(wallet->cs_wallet);
        if (!unlockCtx->isValid() || wallet->IsLocked() || wallet->fWalletUnlockStaking) {
            errOut = tr("Full wallet unlock was cancelled or failed; migration aborted safely");
            return false;
        }
    }

    UniValue result(UniValue::VOBJ);
    std::string migrateErr;
    int rpcErr = 0;
    if (!g_wallet_manager.MigrateWallet(wallet->GetName(), SecureString(), result, migrateErr, rpcErr)) {
        errOut = migrateErr.empty() ? tr("SQLite3 migration failed") : QString::fromStdString(migrateErr);
        return false;
    }

    const QString backupPath = result.exists("backup_path") ? QString::fromStdString(result["backup_path"].get_str()) : QString();
    const uint64_t recordsMigrated = result.exists("records_migrated") ? static_cast<uint64_t>(result["records_migrated"].get_int64()) : 0;
    const uint64_t keysVerified = result.exists("keys_verified") ? static_cast<uint64_t>(result["keys_verified"].get_int64()) : 0;
    const uint64_t blsVerified = result.exists("bls_keys_verified") ? static_cast<uint64_t>(result["bls_keys_verified"].get_int64()) : 0;
    const uint64_t mnVerified = result.exists("mnmeta_verified") ? static_cast<uint64_t>(result["mnmeta_verified"].get_int64()) : 0;
    const QString integrity = result.exists("integrity_check") ? QString::fromStdString(result["integrity_check"].get_str()) : QStringLiteral("ok");

    summaryOut = tr("Wallet migrated cleanly to SQLite3.\n\n"
                    "Records migrated: %1 (SHA-256 verified, integrity: %2)\n"
                    "Keys verified: %3 ECDSA, %4 BLS, %5 Masternode records\n"
                    "Legacy BDB backup saved at:\n%6")
                     .arg(recordsMigrated)
                     .arg(integrity)
                     .arg(keysVerified)
                     .arg(blsVerified)
                     .arg(mnVerified)
                     .arg(backupPath);

    emitBalanceChanged();
    return true;
}

bool WalletModel::isDescriptorWallet() const
{
    if (!wallet) return false;
    LOCK(wallet->cs_wallet);
    return wallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS);
}

bool WalletModel::isExternalSignerWallet() const
{
    if (!wallet) return false;
    LOCK(wallet->cs_wallet);
    return wallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER);
}

bool WalletModel::isPrivateKeysDisabled() const
{
    if (!wallet) return false;
    LOCK(wallet->cs_wallet);
    return wallet->IsPrivateKeysDisabled();
}

int WalletModel::getDescriptorCount() const
{
    if (!wallet) return 0;
    LOCK(wallet->cs_wallet);
    return static_cast<int>(wallet->mapDescriptors.size());
}

bool WalletModel::listPublicDescriptors(QList<DescriptorInfo>& out, QString& errOut) const
{
    out.clear();
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }

    LOCK(wallet->cs_wallet);
    if (!wallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        errOut = tr("This wallet is not a descriptor wallet");
        return false;
    }

    for (const auto& kv : wallet->mapDescriptors) {
        const WalletDescriptorRecord& rec = kv.second;
        DescriptorInfo info;
        std::string parseErr;
        auto parsed = ParseDescriptor(rec.descriptor, parseErr, false);
        if (parsed) {
            // Strictly public descriptor output ONLY — never call ToPrivateString in GUI.
            info.desc = QString::fromStdString(parsed->ToString());
            info.hasRange = parsed->IsRange();
        } else {
            info.desc = QString::fromStdString(rec.descriptor);
        }
        info.active = rec.active;
        info.internal = rec.internal;
        info.rangeStart = rec.range_start;
        info.rangeEnd = rec.range_end;
        info.nextIndex = rec.next_index;
        info.timestamp = static_cast<int64_t>(rec.creation_time);
        out.append(info);
    }
    return true;
}

bool WalletModel::importDescriptor(const QString& descStr,
                                 bool active,
                                 bool internal,
                                 int rangeStart,
                                 int rangeEnd,
                                 const QString& label,
                                 QStringList& warningsOut,
                                 QString& errOut)
{
    warningsOut.clear();
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }
    if (!isDescriptorWallet()) {
        errOut = tr("Descriptor import is only available for descriptor wallets");
        return false;
    }

    const QString trimmedDesc = descStr.trimmed();
    if (trimmedDesc.isEmpty()) {
        errOut = tr("Descriptor cannot be empty");
        return false;
    }
    if (rangeStart < 0 || rangeEnd < rangeStart || (rangeEnd - rangeStart) > 10000) {
        errOut = tr("Range must satisfy 0 <= start <= end and span <= 10000");
        return false;
    }
    const QString trimmedLabel = label.trimmed();
    if (internal && !trimmedLabel.isEmpty()) {
        errOut = tr("Internal (change) descriptors cannot have an address label");
        return false;
    }

    const std::string descStd = trimmedDesc.toStdString();
    std::string parseErr;
    auto parsed = ParseDescriptor(descStd, parseErr, false);
    if (!parsed) {
        errOut = parseErr.empty() ? tr("Invalid output descriptor") : QString::fromStdString(parseErr);
        return false;
    }

    std::unique_ptr<UnlockContext> unlockCtx;
    if (parsed->HasPrivateKeys() || active) {
        bool needUnlock = false;
        {
            LOCK(wallet->cs_wallet);
            needUnlock = wallet->IsCrypted() && (wallet->IsLocked() || wallet->fWalletUnlockStaking);
        }
        if (needUnlock) {
            unlockCtx.reset(new UnlockContext(requestUnlock()));
            LOCK(wallet->cs_wallet);
            if (!unlockCtx->isValid() || wallet->IsLocked() || wallet->fWalletUnlockStaking) {
                errOut = tr("Wallet unlock was cancelled or failed; descriptor import aborted");
                return false;
            }
        }
    }

    std::vector<std::string> warnings;
    std::string errMsg;
    {
        LOCK2(cs_main, wallet->cs_wallet);
        if (!wallet->ImportDescriptorRecord(descStd,
                                            active,
                                            static_cast<int32_t>(rangeStart),
                                            static_cast<int32_t>(rangeEnd),
                                            static_cast<int32_t>(rangeStart),
                                            static_cast<uint64_t>(GetTime()),
                                            internal,
                                            trimmedLabel.toStdString(),
                                            warnings,
                                            errMsg)) {
            errOut = errMsg.empty() ? tr("Descriptor import failed") : QString::fromStdString(errMsg);
            return false;
        }
    }

    for (const std::string& w : warnings) {
        warningsOut.append(QString::fromStdString(w));
    }
    emitBalanceChanged();
    return true;
}

bool WalletModel::enumerateExternalSigners(const QString& signerCmdOverride,
                                         QList<ExternalSignerInfo>& out,
                                         QString& errOut) const
{
    out.clear();
    errOut.clear();

    const std::string cmd = !signerCmdOverride.trimmed().isEmpty()
        ? signerCmdOverride.trimmed().toStdString()
        : GetArg("-signer", "");
    if (cmd.empty()) {
        errOut = tr("External signer command (-signer) is not configured");
        return false;
    }

    std::vector<std::string> argvCheck;
    std::string parseErr;
    if (!ExternalSigner::ParseCommandArgv(cmd, argvCheck, parseErr)) {
        errOut = parseErr.empty() ? tr("Invalid external signer command") : QString::fromStdString(parseErr);
        return false;
    }

    std::vector<ExternalSigner> signers;
    std::string enumErr;
    if (!ExternalSigner::Enumerate(cmd, signers, ExternalSigner::NetworkChainName(), enumErr)) {
        errOut = enumErr.empty() ? tr("Failed to enumerate external signers") : QString::fromStdString(enumErr);
        return false;
    }

    for (const ExternalSigner& s : signers) {
        ExternalSignerInfo info;
        info.fingerprint = QString::fromStdString(s.m_fingerprint);
        info.name = QString::fromStdString(s.m_name);
        info.chain = QString::fromStdString(s.m_chain);
        out.append(info);
    }
    return true;
}

bool WalletModel::displayAddressOnSigner(const QString& address,
                                         const QString& signerCmdOverride,
                                         QString& verifiedAddressOut,
                                         QString& errOut) const
{
    verifiedAddressOut.clear();
    errOut.clear();
    if (!wallet) {
        errOut = tr("Wallet is not loaded");
        return false;
    }

    {
        LOCK(wallet->cs_wallet);
        if (!wallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER)) {
            errOut = tr("On-device address verification is only available for external signer wallets");
            return false;
        }
    }

    const std::string cmd = !signerCmdOverride.trimmed().isEmpty()
        ? signerCmdOverride.trimmed().toStdString()
        : GetArg("-signer", "");
    if (cmd.empty()) {
        errOut = tr("External signer command (-signer) is not configured");
        return false;
    }

    std::vector<std::string> argvCheck;
    std::string parseErr;
    if (!ExternalSigner::ParseCommandArgv(cmd, argvCheck, parseErr)) {
        errOut = parseErr.empty() ? tr("Invalid external signer command") : QString::fromStdString(parseErr);
        return false;
    }

    const std::string addrStd = address.trimmed().toStdString();
    const CTxDestination dest = DecodeDestination(addrStd);
    if (!IsValidDestination(dest)) {
        errOut = tr("Invalid KRISTA address");
        return false;
    }
    const CScript targetScript = GetScriptForDestination(dest);

    std::string concreteDesc;
    std::string expectedFp;
    {
        LOCK(wallet->cs_wallet);
        if (!wallet->FindDescriptorForScript(targetScript, concreteDesc, expectedFp)) {
            errOut = tr("Address does not belong to any descriptor in this wallet");
            return false;
        }
    }

    std::vector<ExternalSigner> signers;
    std::string err;
    if (!ExternalSigner::Enumerate(cmd, signers, ExternalSigner::NetworkChainName(), err) || signers.empty()) {
        errOut = err.empty() ? tr("No connected external signer found") : QString::fromStdString(err);
        return false;
    }

    const ExternalSigner* chosen = nullptr;
    for (const ExternalSigner& s : signers) {
        if (expectedFp.empty() || s.m_fingerprint == expectedFp) {
            chosen = &s;
            break;
        }
    }
    if (!chosen) {
        errOut = tr("Connected external signer fingerprint does not match descriptor origin");
        return false;
    }

    UniValue displayRes;
    if (!chosen->DisplayAddress(concreteDesc, displayRes, err)) {
        errOut = err.empty() ? tr("External signer failed displaying address") : QString::fromStdString(err);
        return false;
    }
    if (!displayRes.isObject() || !displayRes.exists("address") || !displayRes["address"].isStr()) {
        errOut = tr("External signer returned malformed displayaddress response");
        return false;
    }

    const std::string returnedAddr = displayRes["address"].get_str();
    if (returnedAddr != addrStd) {
        errOut = tr("Address returned by signer (%1) does not match requested address (%2)")
                     .arg(QString::fromStdString(returnedAddr), QString::fromStdString(addrStd));
        return false;
    }

    verifiedAddressOut = QString::fromStdString(returnedAddr);
    return true;
}
