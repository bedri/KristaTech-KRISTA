// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef SMARTCONTRACTWIDGET_H
#define SMARTCONTRACTWIDGET_H

#include "qt/kristatech/pwidget.h"
#include "uint256.h"
#include "script/script.h"
#include <QWidget>
#include <map>
#include <univalue.h>

namespace Ui {
class SmartContractWidget;
}

// Forward declarations
class CWalletTx;
class QComboBox;
class QDateTimeEdit;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QShowEvent;
class QStyledItemDelegate;
class QTreeWidgetItem;
class YamlSyntaxHighlighter;

// Holds info about a scannable contract UTXO
struct ContractUtxo {
    uint256 txid;
    int vout{0};
    CAmount amount{0};
    int depth{0};          // confirmations
    int64_t txTime{0};
    QString savedName;
    QString templateName;
    QString userNote;
    CScript scriptPubKey;
    UniValue decompiled; // result of CMescal::Decompile
};

struct ContractDisplayInfo {
    QString title;            // e.g. "MySavingsVault" or "Hash Time-Locked Swap (HTLC)"
    QString typeLabel;        // e.g. "Time-Locked Deposit", "Conditional Contract", "Multi-Signature (2 of 3)"
    QString subtitle;         // e.g. "Secret claim or timed refund · Apr 20, 14:32"
    QString amountText;       // e.g. "73 KRISTA" or "73.25 KRISTA"
    QString statusText;       // e.g. "Ready", "Locked · ~4.2h", "Needs Secret", "1/2 Keys", "Pending", "Record Only"
    QString statusTone;       // "ready" | "locked" | "action" | "pending" | "neutral"
    QString categoryKey;      // "miner" | "conditional" | "multisig" | "hashlock" | "timelock" | "sig" | "custom"
    QString conditionSummary; // Plain-English unlock rule for the Contract Details summary card
    QString createdText;      // Formatted local date/time or "—"
    QString confsSummary;     // e.g. "Confirmed (1 confirmation)" / "Unconfirmed (pending)"
    QString tooltip;          // Rich hover tooltip including full TxID:vout for power users
};

class SmartContractWidget : public PWidget
{
    Q_OBJECT

public:
    explicit SmartContractWidget(KRISTATECHGUI* parent);
    ~SmartContractWidget();

    void loadWalletModel() override;

    static ContractDisplayInfo describeContractForDisplay(const ContractUtxo& utxo,
                                                          int currentHeight,
                                                          int64_t currentTime,
                                                          bool hasOwnedKey,
                                                          int ownedMultiSigKeys,
                                                          int displayUnit = 0);

protected:
    void showEvent(QShowEvent* event) override;

protected Q_SLOTS:
    void changeTheme(bool isLightTheme, QString& theme) override;

private Q_SLOTS:
    // Build tab
    void generateContract();
    void onSaveClicked();
    void onPublishClicked();
    void onTemplateSelected(int index);

    // Run tab
    void onRefreshContractsClicked();
    void onContractSelected(int index);
    void onRunContractClicked();
    void onEditContractMetadataClicked();

    // Custom Builder / Developer Mode slots
    void onAddActionClicked();
    void onEditAction(QTreeWidgetItem* item, int column);
    void onRemoveActionClicked();
    void onMoveActionUp();
    void onMoveActionDown();
    void onOpenVisualDesignerClicked();
    void onDeveloperModeToggled(bool checked);
    void onYAMLTextChanged();

private:
    enum class StatusTone { Neutral, Success, Error, Info, Warning };

    Ui::SmartContractWidget *ui;
    QWidget* scRoot{nullptr};
    QPushButton* btnModeBuild{nullptr};
    QPushButton* btnModeRun{nullptr};
    QPushButton* btnCopyMyPubKey{nullptr};
    QLabel* lblTlPubkeyHint{nullptr};
    QLabel* lblHlPubkeyHint{nullptr};
    QPushButton* btnCopyTlPubkey{nullptr};
    QPushButton* btnCopyHlPubkey{nullptr};
    CPubKey m_walletPubKey;
    QComboBox* comboLockMode{nullptr};
    QDateTimeEdit* dateTimeEditLockTime{nullptr};
    QLabel* lblLockUntilPreview{nullptr};
    YamlSyntaxHighlighter* m_yamlHighlighter{nullptr};
    QFrame* summaryCard{nullptr};
    QLabel* lblSumContractVal{nullptr};
    QLabel* lblSumAmountVal{nullptr};
    QLabel* lblSumRuleVal{nullptr};
    QLabel* lblSumKeysVal{nullptr};
    QLabel* lblSumScriptVal{nullptr};
    QPushButton* btnToggleTechSpec{nullptr};
    QWidget* devPreviewContainer{nullptr};
    QLineEdit* lineEditContractNote{nullptr};
    QString m_selectedTemplateName;
    bool m_showTechSpec{false};
    bool m_syncingTemplateOrTab{false};
    bool m_yamlDirty{false};
    QString m_yamlBaseline;
    int m_lastCompiledBytes{0};
    QString m_lastCompileErr;
    bool m_yamlHasError{false};
    QString m_yamlErrorText;

    void applyTheme(bool isLight);
    QString buildSmartContractStyleSheet(bool isLight) const;
    void syncLockModeUi();
    void updateLockUntilPreview();
    void updateOwnerPubKeyHints();
    void updateRightPaneVisibility();
    void updateContractSummary();

    // Build tab state
    UniValue activeDoc;
    std::string activeName;
    StatusTone m_buildStatusTone{StatusTone::Neutral};
    StatusTone m_autoSignTone{StatusTone::Neutral};
    void applyStatusLabelTone(QLabel* label, StatusTone tone, bool isLight);
    void updatePreviews();
    void updatePreviewsForTheme(bool isLight, bool preserveYaml = false);

    // Custom Builder state
    UniValue customActions;
    void updateCustomTree();
    void buildContractFromCustom();

    // Run tab state
    struct CachedDecompile {
        bool isValidContract{false};
        UniValue decompiled;
    };
    QListWidget* listContracts{nullptr};
    QStyledItemDelegate* contractListDelegate{nullptr};
    QLabel* lblContractCount{nullptr};
    QFrame* runSummaryCard{nullptr};
    QLabel* lblRunSumContractVal{nullptr};
    QLabel* lblRunSumNoteVal{nullptr};
    QPushButton* btnEditRunNote{nullptr};
    QLabel* lblRunSumAmountVal{nullptr};
    QLabel* lblRunSumStatusVal{nullptr};
    QLabel* lblRunSumRuleVal{nullptr};
    QLabel* lblRunSumCreatedVal{nullptr};
    QPushButton* btnToggleRunTech{nullptr};
    QWidget* runTechContainer{nullptr};
    bool m_showRunTech{false};

    std::map<CScript, CachedDecompile> m_scriptCache;
    QList<ContractUtxo> m_utxos;
    bool m_contractsDirty{true};
    int selectedContractIndex() const;
    void selectContractAtIndex(int idx);
    void updateRunRightPaneVisibility();
    void updateRunSummaryCard(const ContractUtxo& utxo);
    void evaluateWalletKeysForContract(const ContractUtxo& utxo, bool& hasOwnedKey, int& ownedMultiSigKeys) const;
    void populateRunDetails(const ContractUtxo& utxo);
    void clearRunDetails();
    void detectAutoSignCapabilities(const ContractUtxo& utxo);
};

#endif // SMARTCONTRACTWIDGET_H
