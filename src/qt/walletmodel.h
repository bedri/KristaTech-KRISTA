// Copyright (c) 2011-2014 The Bitcoin developers
// Copyright (c) 2014-2016 The Dash developers
// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_WALLETMODEL_H
#define KRISTATECH_QT_WALLETMODEL_H

#include "amount.h"
#include "askpassphrasedialog.h"
#include "walletmodeltransaction.h"

#include "interface/wallet.h"

#include "allocators.h" /* for SecureString */
#include "wallet/wallet.h"
#include "pairresult.h"

#include <map>
#include <vector>

#include <QList>
#include <QObject>
#include <QStringList>

class AddressTableModel;
class OptionsModel;
class RecentRequestsTableModel;
class TransactionTableModel;
class WalletModelTransaction;

class CCoinControl;
class CKeyID;
class COutPoint;
class COutput;
class CPubKey;
class CWallet;
class uint256;

QT_BEGIN_NAMESPACE
class QTimer;
QT_END_NAMESPACE

class SendCoinsRecipient
{
public:
    explicit SendCoinsRecipient() : inputType(ALL_COINS), amount(0), fSubtractFeeFromAmount(false), nVersion(SendCoinsRecipient::CURRENT_VERSION) {}
    explicit SendCoinsRecipient(const QString& addr, const QString& label, const CAmount& amount, const QString& message) : address(addr), label(label), inputType(ALL_COINS), amount(amount), message(message), fSubtractFeeFromAmount(false), nVersion(SendCoinsRecipient::CURRENT_VERSION) {}

    // If from an insecure payment request, this is used for storing
    // the addresses, e.g. address-A<br />address-B<br />address-C.
    // Info: As we don't need to process addresses in here when using
    // payment requests, we can abuse it for displaying an address list.
    // Todo: This is a hack, should be replaced with a cleaner solution!
    QString address;
    QString label;
    AvailableCoinsType inputType;
    
    QString ownerAddress;

    // Amount
    CAmount amount;
    // If from a payment request, this is used for storing the memo
    QString message;
    // Subtract transaction fee from this recipient's amount
    bool fSubtractFeeFromAmount;

    // Empty if no authentication (legacy wallet.dat compatibility field)
    QString authenticatedMerchant;

    static const int CURRENT_VERSION = 1;
    int nVersion;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        std::string sAddress = address.toStdString();
        std::string sLabel = label.toStdString();
        std::string sMessage = message.toStdString();
        std::string sPaymentRequest; // Deprecated BIP70 field kept empty for wallet.dat compatibility
        std::string sAuthenticatedMerchant = authenticatedMerchant.toStdString();

        READWRITE(this->nVersion);
        READWRITE(sAddress);
        READWRITE(sLabel);
        READWRITE(amount);
        READWRITE(sMessage);
        READWRITE(sPaymentRequest);
        READWRITE(sAuthenticatedMerchant);

        if (ser_action.ForRead()) {
            address = QString::fromStdString(sAddress);
            label = QString::fromStdString(sLabel);
            message = QString::fromStdString(sMessage);
            authenticatedMerchant = QString::fromStdString(sAuthenticatedMerchant);
        }
    }
};

/** Interface to KRISTA wallet from Qt view code. */
class WalletModel : public QObject
{
    Q_OBJECT

public:
    explicit WalletModel(CWallet* wallet, OptionsModel* optionsModel, QObject* parent = 0);
    ~WalletModel();

    enum StatusCode // Returned by sendCoins
    {
        OK,
        InvalidAmount,
        InvalidAddress,
        AmountExceedsBalance,
        AmountWithFeeExceedsBalance,
        DuplicateAddress,
        TransactionCreationFailed,
        TransactionTooLarge,
        TransactionCheckFailed,
        TransactionCommitFailed,
        StakingOnlyUnlocked,
        InsaneFee,
        CannotCreateInternalAddress
    };

    enum EncryptionStatus {
        Unencrypted,                 // !wallet->IsCrypted()
        Locked,                      // wallet->IsCrypted() && wallet->IsLocked()
        Unlocked,                    // wallet->IsCrypted() && !wallet->IsLocked()
        UnlockedForStaking          // wallet->IsCrypted() && !wallet->IsLocked() && wallet->fWalletUnlockStaking
    };

    OptionsModel* getOptionsModel();
    AddressTableModel* getAddressTableModel();
    TransactionTableModel* getTransactionTableModel();
    RecentRequestsTableModel* getRecentRequestsTableModel();

    bool isTestNetwork() const;
    bool isRegTestNetwork() const;
    /* current staking status from the miner thread **/
    bool isStakingStatusActive() const;

    bool isHDEnabled() const;
    bool upgradeWallet(std::string& upgradeError);

    interfaces::WalletBalances GetWalletBalances() { return m_cached_balances; };

    CAmount getBalance(const CCoinControl* coinControl = nullptr, bool fUnlockedOnly = false) const;
    CAmount getUnlockedBalance(const CCoinControl* coinControl = nullptr) const;
    CAmount getLockedBalance() const;
    bool haveWatchOnly() const;
    
    EncryptionStatus getEncryptionStatus() const;
    bool isWalletUnlocked() const;
    bool isWalletLocked(bool fFullUnlocked = true) const;
    void emitBalanceChanged(); // Force update of UI-elements even when no values have changed

    // Check address for validity
    bool validateAddress(const QString& address);

    // Return status record for SendCoins, contains error id + information
    struct SendCoinsReturn {
        SendCoinsReturn(StatusCode status = OK) : status(status) {}
        SendCoinsReturn(CWallet::CommitResult _commitRes) : commitRes(_commitRes)
        {
            status = (_commitRes.status == CWallet::CommitStatus::OK ? OK : TransactionCommitFailed);
        }
        StatusCode status;
        CWallet::CommitResult commitRes;
    };

    void setWalletDefaultFee(CAmount fee = DEFAULT_TRANSACTION_FEE);
    bool hasWalletCustomFee();
    bool getWalletCustomFee(CAmount& nFeeRet);
    void setWalletCustomFee(bool fUseCustomFee, const CAmount& nFee = DEFAULT_TRANSACTION_FEE);

    const CWalletTx* getTx(uint256 id);

    // prepare transaction for getting txfee before sending coins
    SendCoinsReturn prepareTransaction(WalletModelTransaction& transaction, const CCoinControl* coinControl = NULL);

    // Send coins to a list of recipients
    SendCoinsReturn sendCoins(WalletModelTransaction& transaction);

    // Wallet encryption
    bool setWalletEncrypted(bool encrypted, const SecureString& passphrase);
    // Passphrase only needed when unlocking
    bool setWalletLocked(bool locked, const SecureString& passPhrase = SecureString(), bool stakingOnly = false);

    // Method used to "lock" the wallet only for staking purposes. Just a flag that should prevent possible movements in the wallet.
    // Passphrase only needed when unlocking.
    bool lockForStakingOnly(const SecureString& passPhrase = SecureString());

    bool changePassphrase(const SecureString& oldPass, const SecureString& newPass);
    // Is wallet unlocked for staking only?
    bool isStakingOnlyUnlocked();
    // Wallet backup
    bool backupWallet(const QString& filename);

    // RAI object for unlocking wallet, returned by requestUnlock()
    class UnlockContext
    {
    public:
        UnlockContext(WalletModel *wallet, bool valid, const WalletModel::EncryptionStatus& status_before);
        ~UnlockContext();

        bool isValid() const { return valid; }

        // Copy constructor is disabled
        UnlockContext(const UnlockContext&) = delete;
        // Copy operator and constructor transfer the context
        UnlockContext(UnlockContext&& obj) { CopyFrom(std::move(obj)); }
        UnlockContext& operator=(UnlockContext&& rhs) { CopyFrom(std::move(rhs)); return *this; }

    private:
        WalletModel *wallet;
        bool valid;
        WalletModel::EncryptionStatus was_status;   // original status
        mutable bool relock; // mutable, as it can be set to false by copying

        UnlockContext& operator=(const UnlockContext&) = default;
        void CopyFrom(UnlockContext&& rhs);
    };

    UnlockContext requestUnlock();

    bool getPubKey(const CKeyID& address, CPubKey& vchPubKeyOut) const;
    int64_t getCreationTime() const;
    int64_t getKeyCreationTime(const CPubKey& key);
    int64_t getKeyCreationTime(const CTxDestination& address);
    PairResult getNewAddress(Destination& ret, std::string label = "") const;
    
    bool updateAddressBookPurpose(const QString &addressStr, const std::string& purpose);
    std::string getLabelForAddress(const CTxDestination& address);
    bool getKeyId(const CTxDestination& address, CKeyID& keyID);

    bool isMine(const CTxDestination& address);
    bool isMine(const QString& addressStr);
    bool isUsed(CTxDestination address);
    void getOutputs(const std::vector<COutPoint>& vOutpoints, std::vector<COutput>& vOutputs);
    bool getMNCollateralCandidate(COutPoint& outPoint);

    bool addOrUpdateMasternodeMeta(const CMasternodeWalletRecord& record);
    bool removeMasternodeMeta(const COutPoint& outpoint);
    bool setMasternodeAlias(const COutPoint& outpoint, const QString& alias, QString& errorOut, const uint256& proTxHashHint = uint256());
    bool getMasternodeMeta(const COutPoint& outpoint, CMasternodeWalletRecord& recordOut) const;
    bool getMasternodeMetaByAlias(const QString& alias, CMasternodeWalletRecord& recordOut) const;
    bool hasMasternodeAlias(const QString& alias) const;
    bool hasMasternodeOperatorKey(const COutPoint& outpoint) const;
    bool getMasternodeOperatorKeys(const COutPoint& outpoint, CKey& ecdsaKeyOut, CBLSSecretKey& blsKeyOut) const;
    bool storeMasternodeOperatorKeyPair(const CKey& ecdsaKey, CKeyID& keyIDOut, std::string& strBlsPubKeyOut);
    std::vector<CMasternodeWalletRecord> getAllMasternodeMeta() const;

    struct ConsolidationPlan {
        int batchCount = 0;
        int inputCount = 0;
        CAmount totalInputAmount = 0;
        CAmount estimatedFee = 0;
        int totalBytes = 0;
    };
    bool previewConsolidation(CAmount targetAmount, ConsolidationPlan& planOut, QString& errorOut);
    bool executeConsolidation(CAmount targetAmount, ConsolidationPlan& resultOut, QString& errorOut);

    struct WalletActivityEntry {
        int64_t time;
        int type;       // TransactionRecord::Type
        CAmount amount; // positive satoshis
    };

    struct WalletActivitySummary {
        uint256 tipHash;
        size_t walletTxCount = 0;
        int countTotalTx = 0;
        int countExcludedOrphan = 0;
        CAmount totalSent = 0;
        CAmount totalReceived = 0;
        CAmount totalFees = 0;
        std::vector<WalletActivityEntry> rewards;
    };
    bool getWalletActivitySummary(WalletActivitySummary& out, bool nonBlocking = false) const;

    bool setCpuMiningEnabled(bool enable, int threads);
    bool registerMinerTrack(const QString& track, const QString& targetAddress, QString& resultOrError);
    void cancelMinerPoWRegistration();
    void resetMinerPoWRegistrationCancel();
    bool getMinerBalanceSnapshot(CAmount& availableOut, CAmount& immatureOut, size_t& walletTxCountOut, bool& fLockedOut) const;
    bool hasMinerKeyOrScript(const CKeyID& kid, const CTxOut& txout) const;
    bool isOutpointOwnedAndSpent(const COutPoint& outpoint, bool& fMineOut, bool& fSpentOut) const;

    bool isSpent(const COutPoint& outpoint) const;
    void listCoins(std::map<QString, std::vector<COutput> >& mapCoins) const;

    bool isLockedCoin(uint256 hash, unsigned int n) const;
    void lockCoin(COutPoint& output);
    void unlockCoin(COutPoint& output);
    void listLockedCoins(std::vector<COutPoint>& vOutpts);

    std::string GetUniqueWalletBackupName();
    void loadReceiveRequests(std::vector<std::string>& vReceiveRequests);
    bool saveReceiveRequest(const std::string& sAddress, const int64_t nId, const std::string& sRequest);

    // BIP-352 Silent Payments
    bool validateSilentPaymentAddress(const QString& address, QString* errorOut = nullptr) const;
    bool isSilentPaymentsEnabled() const;
    int getSilentPaymentBirthdayHeight() const;
    bool getSilentPaymentAddress(bool useLabel, uint32_t labelIndex, const QString& labelName, QString& addrOut, QString& errOut);
    bool scanSilentPayments(int startHeight, int stopHeight, int& blocksScannedOut, int& outputsFoundOut, CAmount& amountFoundOut, QString& errOut);
    bool sendSilentPayment(const QString& spAddress, CAmount amount, bool subtractFee, const QString& comment, const QString& commentTo, QString& txidOut, QString& derivedAddrOut, CAmount& feeOut, QString& errOut);

    // Wallet Storage Backend & SQLite3 Migration
    QString getWalletDatabaseFormat() const;
    bool isWalletSQLite() const;
    bool migrateWalletToSQLite(QString& summaryOut, QString& errOut);

    // Output Descriptors (BIP-380..390) & External Hardware Signer (HWI)
    struct DescriptorInfo {
        QString desc;       // Canonical public descriptor with #checksum ONLY (never private keys)
        bool active = false;
        bool internal = false;
        bool hasRange = false;
        int rangeStart = 0;
        int rangeEnd = 0;
        int nextIndex = 0;
        int64_t timestamp = 0;
    };
    struct ExternalSignerInfo {
        QString fingerprint;
        QString name;
        QString chain;
    };
    bool isDescriptorWallet() const;
    bool isExternalSignerWallet() const;
    bool isPrivateKeysDisabled() const;
    int getDescriptorCount() const;
    bool listPublicDescriptors(QList<DescriptorInfo>& out, QString& errOut) const;
    bool importDescriptor(const QString& descStr,
                          bool active,
                          bool internal,
                          int rangeStart,
                          int rangeEnd,
                          const QString& label,
                          QStringList& warningsOut,
                          QString& errOut);
    bool enumerateExternalSigners(const QString& signerCmdOverride,
                                  QList<ExternalSignerInfo>& out,
                                  QString& errOut) const;
    bool displayAddressOnSigner(const QString& address,
                                const QString& signerCmdOverride,
                                QString& verifiedAddressOut,
                                QString& errOut) const;

private:
    CWallet* wallet;
    // Simple Wallet interface.
    // todo: Goal would be to move every CWallet* call to the wallet wrapper and
    //  in the model only perform the data organization (and QT wrappers) to be presented on the UI.
    interfaces::Wallet walletWrapper;

    bool fHaveWatchOnly;
    bool fForceCheckBalanceChanged;
    bool runConsolidation(CAmount targetAmount, bool dryRun, ConsolidationPlan& planOut, QString& errorOut);

    // Wallet has an options model for wallet-specific options
    // (transaction fee, for example)
    OptionsModel* optionsModel;

    AddressTableModel* addressTableModel;
    TransactionTableModel* transactionTableModel;
    RecentRequestsTableModel* recentRequestsTableModel;

    // Cache balance to be able to detect changes
    interfaces::WalletBalances m_cached_balances;
    mutable WalletActivitySummary m_activityCache;
    mutable bool m_activityCacheValid = false;

    EncryptionStatus cachedEncryptionStatus;
    int cachedNumBlocks;

    QTimer* pollTimer;

    void subscribeToCoreSignals();
    void unsubscribeFromCoreSignals();
    Q_INVOKABLE void checkBalanceChanged(const interfaces::WalletBalances& new_balances);

Q_SIGNALS:
    // Signal that balance in wallet changed
    void balanceChanged(const interfaces::WalletBalances& walletBalances);

    // Encryption status of wallet changed
    void encryptionStatusChanged(int status);

    // Signal emitted when wallet needs to be unlocked
    // It is valid behaviour for listeners to keep the wallet locked after this signal;
    // this means that the unlocking failed or was cancelled.
    void requireUnlock();

    // Fired when a message should be reported to the user
    void message(const QString& title, const QString& body, unsigned int style, bool* ret = nullptr);

    // Coins sent: from wallet, to recipient, in (serialized) transaction:
    void coinsSent(CWallet* wallet, SendCoinsRecipient recipient, QByteArray transaction);

    // Show progress dialog e.g. for rescan
    void showProgress(const QString& title, int nProgress);

    // Watch-only address added
    void notifyWatchonlyChanged(bool fHaveWatchonly);

    // Receive tab address may have changed
    void notifyReceiveAddressChanged();

public Q_SLOTS:
    /* Wallet status might have changed */
    void updateStatus();
    /* New transaction, or transaction changed status */
    void updateTransaction();
    /* New, updated or removed address book entry */
    void updateAddressBook(const QString& address, const QString& label, bool isMine, const QString& purpose, int status);
    /* Watch-only added */
    void updateWatchOnlyFlag(bool fHaveWatchonly);
    /* Current, immature or unconfirmed balance might have changed - emit 'balanceChanged' if so */
    void pollBalanceChanged();
    /* Update address book labels in the database */
    bool updateAddressBookLabels(const CTxDestination& address, const std::string& strName, const std::string& strPurpose);
};

#endif // KRISTATECH_QT_WALLETMODEL_H
