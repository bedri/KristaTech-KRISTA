// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_SHAREDMNWIZARDDIALOG_H
#define KRISTATECH_QT_SHAREDMNWIZARDDIALOG_H

#include "qt/kristatech/focuseddialog.h"
#include "qt/kristatech/pwidget.h"
#include "qt/kristatech/sharedmncontroller.h"
#include "qt/kristatech/sharedmnsession.h"
#include "qt/walletmodel.h"

#include <univalue.h>

#include <QVector>

#include <memory>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QDoubleSpinBox;
class QPushButton;
class QShowEvent;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTabWidget;
class QTimer;

/** Multi-step Trustless KTIP-0013 Rev 3 Shared Masternode Wizard (Steps 0-4):
 *  0: Setup, Participants & optional KTSMOFFER1 publishing
 *  1: Taproot Vault Create & Mandatory Independent Verification
 *  2: PSBT Funding, Client-Side Security Audit & Signing
 *  3: MuSig2 Key-Path Registration & 3-of-5 Tapscript Operator Rotation
 *  4: Instant N-of-N Cooperative Exit & Emergency Unilateral CTV Exit */
class SharedMNWizardDialog : public FocusedDialog, public PWidget::Translator
{
    Q_OBJECT

public:
    explicit SharedMNWizardDialog(WalletModel* walletModel, QWidget* parent = nullptr);
    ~SharedMNWizardDialog() override;

    QString translate(const char* msg) override { return tr(msg); }

    void loadSavedSession(const QString& sessionId);
    void prefillFromOffer(const UniValue& offerJson, const QString& offerPackage = QString());
    void openForActiveSharedMn(const QString& proTxHash,
                               const QString& colTxid,
                               int colVout,
                               SharedMNStage initialStage);
    void navigateToStep(int stepIndex);

    int currentStep() const;
    const SharedMNSession& session() const { return m_session; }
    SharedMNController* controller() const { return m_controller; }

    void applyModernTheme(bool isLight);

    // Deterministic accessors for Qt test verification
    bool isNextButtonEnabled() const;
    bool isVaultVerifiedLocally() const;
    bool isPsbtAuditPassed() const { return m_psbtAuditPassed; }
    bool isSignPsbtEnabled() const;
    bool isStep3Round2Enabled() const;
    bool isStep4CtvExitEnabled() const;
    void setSessionForTesting(const SharedMNSession& session, int colConfs = -1, qint64 colElapsedCsvSeconds = -1);
    static double csvLockToDays(quint32 csvLock);

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

private Q_SLOTS:
    void onStepPillClicked(int stepIndex);
    void onBackClicked();
    void onNextClicked();
    void onPastePackageClicked();
    void onLoadFileClicked();
    void onCopyPackageClicked();
    void onSaveFileClicked();
    void onQuickGuideClicked();

    // Step 0 slots
    void onSavedSessionSelected(int index);
    void onNewSessionClicked();
    void onDeleteSessionClicked();
    void onRoleChanged(bool coordinatorSelected);
    void onGenerateIdentityClicked();
    void onPresetSharesClicked(int slotCount);
    void onVaultParamChanged();
    void onAddParticipantClicked();
    void onRefreshOfferUtxosClicked();
    void onPublishOfferClicked();

    // Step 1 slots
    void onCreateVaultClicked();
    void onVerifyVaultClicked();

    // Step 2 slots
    void onRefreshFundingUtxosClicked();
    void onGenerateChangeAddressClicked();
    void onSaveMyInputClicked();
    void onBuildPsbtClicked();
    void onAuditPsbtClicked();
    void onSignPsbtClicked();
    void onFinalizeBroadcastPsbtClicked();
    void onCheckCollateralConfsClicked();

    // Step 3 slots (MuSig2 Register & 3-of-5 Tapscript Operator Rotation)
    void onGenerateLegacyVoteAddrClicked(bool forRotation);
    void onProtxPrepareClicked();
    void onProtxRound1Clicked();
    void onProtxRound2Clicked();
    void onProtxResetRoundsClicked();
    void onProtxBroadcastClicked();
    void onProtxRefreshInfoClicked();
    void onRotPrepareClicked();
    void onRotSignLeafClicked();
    void onRotBroadcastClicked();

    // Step 4 slots (Cooperative Exit & CTV Emergency Exit)
    void onCoopBuildClicked();
    void onCoopRound1Clicked();
    void onCoopRound2Clicked();
    void onCoopResetRoundsClicked();
    void onCoopBroadcastClicked();
    void onCtvExitClicked();

private:
    enum class BannerTone { Info, Success, Warning, Error };

    void buildUi();
    QWidget* buildHeaderBar(QWidget* parent);
    QWidget* buildStep0Page(QWidget* parent);
    QWidget* buildStep1Page(QWidget* parent);
    QWidget* buildStep2Page(QWidget* parent);
    QWidget* buildStep3Page(QWidget* parent);
    QWidget* buildStep4Page(QWidget* parent);

    void setBanner(const QString& text, BannerTone tone);
    void clearBanner();
    void persistSession();
    void reloadSavedSessionsCombo();
    void syncAllViewsFromSession();
    void syncHeaderAndFooter();
    void updateCoachGuidance();
    void syncStep0FromSession();
    void syncStep1FromSession();
    void syncStep2FromSession();
    void syncStep3FromSession();
    void syncStep4FromSession();

    bool canAdvanceFromStep(int stepIndex, QString* reasonOut = nullptr) const;
    bool handleIncomingPackageText(const QString& rawText, const QString& sourceLabel);
    void applyIncomingSession(const SharedMNSession& incoming, const QString& sourceLabel);
    void updateComputedMyChange();
    void setBusy(bool busy, const QString& message = QString());
    qint64 resolveActiveChainCollateralSat() const;
    bool confirmAbandonActiveNonce();
    void releaseMuSig2Unlock();
    void runMuSig2Round1(bool isCoopExit);
    void runMuSig2Round2(bool isCoopExit);
    void resetMuSig2Rounds(bool isCoopExit);
    QStringList sortedMuSig2PubKeys() const;

    WalletModel* m_walletModel{nullptr};
    SharedMNController* m_controller{nullptr};
    SharedMNSession m_session;
    std::unique_ptr<WalletModel::UnlockContext> m_musig2UnlockCtx;

    bool m_isBusy{false};
    bool m_syncingUi{false};
    bool m_psbtAuditPassed{false};
    QString m_auditedPsbtSnapshot;
    QString m_psbtAuditSummaryText;
    int m_colConfs{-1};
    qint64 m_colElapsedCsvSeconds{-1};

    // Shell widgets
    QFrame* m_rootFrame{nullptr};
    QLabel* m_lblTitle{nullptr};
    QLabel* m_lblSessionPill{nullptr};
    QLabel* m_lblRolePill{nullptr};
    QLabel* m_lblNetPill{nullptr};
    QVector<QPushButton*> m_stepButtons;
    QPushButton* m_btnPastePkg{nullptr};
    QPushButton* m_btnLoadFile{nullptr};
    QPushButton* m_btnCopyPkg{nullptr};
    QPushButton* m_btnSaveFile{nullptr};
    QPushButton* m_btnQuickGuide{nullptr};
    QFrame* m_coachCard{nullptr};
    QLabel* m_lblCoachTitle{nullptr};
    QLabel* m_lblCoachText{nullptr};
    QPushButton* m_btnCoachCopy{nullptr};
    QPushButton* m_btnCoachPaste{nullptr};
    QLabel* m_lblBanner{nullptr};
    QStackedWidget* m_stack{nullptr};
    QPushButton* m_btnBack{nullptr};
    QPushButton* m_btnNext{nullptr};
    QPushButton* m_btnClose{nullptr};

    // Step 0 widgets
    QComboBox* m_comboSavedSessions{nullptr};
    QPushButton* m_btnNewSession{nullptr};
    QPushButton* m_btnDeleteSession{nullptr};
    QPushButton* m_btnRoleCoord{nullptr};
    QPushButton* m_btnRoleCoOwner{nullptr};
    QLineEdit* m_editMyPubKey{nullptr};
    QLineEdit* m_editMyPayoutAddr{nullptr};
    QPushButton* m_btnGenIdentity{nullptr};
    QFrame* m_paramCard{nullptr};
    QLabel* m_lblParamPlanSummary{nullptr};
    QPushButton* m_btnAdvParamsToggle{nullptr};
    QWidget* m_advParamsWrap{nullptr};
    QFrame* m_coOwnerRulesCard{nullptr};
    QLabel* m_lblCoOwnerRulesSummary{nullptr};
    QSpinBox* m_spinSlots{nullptr};
    QSpinBox* m_spinAdminM{nullptr};
    QSpinBox* m_spinCsvLock{nullptr};
    QLabel* m_lblCsvDaysHint{nullptr};
    QSpinBox* m_spinRefundFeeSat{nullptr};
    QLabel* m_lblCollateralAmount{nullptr};
    QVector<QPushButton*> m_presetButtons;
    QTableWidget* m_tblParticipants{nullptr};
    QPushButton* m_btnManualAddToggle{nullptr};
    QWidget* m_addParticipantWrap{nullptr};
    QLineEdit* m_editNewPartPubKey{nullptr};
    QLineEdit* m_editNewPartPayout{nullptr};
    QDoubleSpinBox* m_spinNewPartPct{nullptr};
    QLineEdit* m_editNewPartLabel{nullptr};
    QPushButton* m_btnAddParticipant{nullptr};
    QLabel* m_lblShareSumStatus{nullptr};

    // Step 0 Open Offer publishing
    QGroupBox* m_grpPublishOffer{nullptr};
    QWidget* m_offerBodyWrap{nullptr};
    QComboBox* m_comboOfferUtxos{nullptr};
    QPushButton* m_btnRefreshOfferUtxos{nullptr};
    QLineEdit* m_editOfferContact{nullptr};
    QSpinBox* m_spinOfferLifetimeHours{nullptr};
    QSpinBox* m_spinOfferOpenSlots{nullptr};
    QPushButton* m_btnPublishOffer{nullptr};
    QLineEdit* m_editOfferPackageOut{nullptr};
    QPushButton* m_btnCopyOfferPkg{nullptr};
    QPushButton* m_btnSaveOfferFile{nullptr};
    QCheckBox* m_chkOfferFilled{nullptr};
    struct OfferUtxoItem {
        QString txid;
        int vout{-1};
        qint64 amountSat{0};
        int confs{0};
        QString address;
    };
    QVector<OfferUtxoItem> m_offerUtxos;

    // Step 1 widgets (Vault)
    QLabel* m_lblVaultParamsSummary{nullptr};
    QLineEdit* m_editVaultTaprootAddr{nullptr};
    QPushButton* m_btnVaultTechToggle{nullptr};
    QWidget* m_vaultTechWrap{nullptr};
    QLineEdit* m_editVaultOwnerPubKey{nullptr};
    QLineEdit* m_editVaultMerkleRoot{nullptr};
    QLineEdit* m_editVaultCtvHash{nullptr};
    QLabel* m_lblVaultVerifyStatus{nullptr};
    QPushButton* m_btnCreateVault{nullptr};
    QPushButton* m_btnVerifyVault{nullptr};

    // Step 2 widgets (PSBT)
    QComboBox* m_comboFundingUtxo{nullptr};
    QPushButton* m_btnRefreshFundingUtxos{nullptr};
    QLineEdit* m_editMyChangeAddr{nullptr};
    QPushButton* m_btnGenChangeAddr{nullptr};
    QSpinBox* m_spinMyFeeSat{nullptr};
    QLabel* m_lblComputedChange{nullptr};
    QPushButton* m_btnSaveMyInput{nullptr};
    QTableWidget* m_tblFundingStatus{nullptr};
    QPushButton* m_btnBuildPsbt{nullptr};
    QPlainTextEdit* m_editPsbtAuditResult{nullptr};
    QPushButton* m_btnAuditPsbt{nullptr};
    QPushButton* m_btnSignPsbt{nullptr};
    QPushButton* m_btnFinalizeBroadcastPsbt{nullptr};
    QLineEdit* m_editColOutpoint{nullptr};
    QProgressBar* m_progColConfs{nullptr};
    QLabel* m_lblColConfsStatus{nullptr};
    QPushButton* m_btnCheckColConfs{nullptr};
    QTimer* m_colPollTimer{nullptr};
    QVector<OfferUtxoItem> m_fundingUtxos;

    // Step 3 widgets (MuSig2 ProRegTx & 3-of-5 Operator Rotation)
    QTabWidget* m_step3Tabs{nullptr};
    QLineEdit* m_editProtxService{nullptr};
    QLineEdit* m_editProtxOpBlsPub{nullptr};
    QLineEdit* m_editProtxOpBlsPoP{nullptr};
    QLineEdit* m_editProtxVoteAddr{nullptr};
    QPushButton* m_btnGenProtxVoteAddr{nullptr};
    QDoubleSpinBox* m_spinProtxOpRewardPct{nullptr};
    QPushButton* m_btnProtxPrepare{nullptr};
    QLineEdit* m_editProtxMsgHash{nullptr};
    QLabel* m_lblProtxNonceWarn{nullptr};
    QTableWidget* m_tblProtxMuSig2{nullptr};
    QPushButton* m_btnProtxRound1{nullptr};
    QPushButton* m_btnStep3Round2{nullptr};
    QPushButton* m_btnProtxResetRounds{nullptr};
    QPushButton* m_btnProtxBroadcast{nullptr};
    QLineEdit* m_editProtxHashOut{nullptr};
    QPushButton* m_btnProtxRefreshInfo{nullptr};
    QPlainTextEdit* m_editProtxInfoSummary{nullptr};

    // Step 3 Rotation sub-tab widgets
    QLineEdit* m_editRotProTxHash{nullptr};
    QLineEdit* m_editRotOpBlsPub{nullptr};
    QLineEdit* m_editRotOpBlsPoP{nullptr};
    QLineEdit* m_editRotVoteAddr{nullptr};
    QPushButton* m_btnGenRotVoteAddr{nullptr};
    QPushButton* m_btnRotPrepare{nullptr};
    QLabel* m_lblRotProgress{nullptr};
    QPushButton* m_btnRotSignLeaf{nullptr};
    QPushButton* m_btnRotBroadcast{nullptr};

    // Step 4 widgets (Instant Cooperative Exit & CTV Emergency Exit)
    QPushButton* m_btnCoopBuild{nullptr};
    QLineEdit* m_editCoopMsgHash{nullptr};
    QTableWidget* m_tblCoopOutputs{nullptr};
    QLabel* m_lblCoopNonceWarn{nullptr};
    QTableWidget* m_tblCoopMuSig2{nullptr};
    QPushButton* m_btnCoopRound1{nullptr};
    QPushButton* m_btnCoopRound2{nullptr};
    QPushButton* m_btnCoopResetRounds{nullptr};
    QPushButton* m_btnCoopBroadcast{nullptr};
    QLineEdit* m_editCoopTxidOut{nullptr};
    QGroupBox* m_grpCtvEmergency{nullptr};
    QProgressBar* m_progCtvCsvConfs{nullptr};
    QLabel* m_lblCtvCsvStatus{nullptr};
    QPushButton* m_btnCtvRefreshConfs{nullptr};
    QPushButton* m_btnStep4CtvExit{nullptr};
    QLineEdit* m_editCtvTxidOut{nullptr};
};

#endif // KRISTATECH_QT_SHAREDMNWIZARDDIALOG_H
