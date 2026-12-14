// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include "qt/kristatech/settings/settingswalletoptionswidget.h"
#include "qt/kristatech/settings/forms/ui_settingswalletoptionswidget.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QListView>
#include <QPlainTextEdit>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include "optionsmodel.h"
#include "clientmodel.h"
#include "external_signer.h"
#include "script/descriptor.h"
#include "util.h"
#include "wallet/wallet.h"
#include "walletmodel.h"
#include "qt/kristatech/defaultdialog.h"
#include "qt/kristatech/qtutils.h"

namespace {
void applyThemedDialogSurface(QDialog& dlg)
{
    dlg.setObjectName(QStringLiteral("settingsPageRoot"));
    const bool light = isLightTheme();
    const QString bgHex = light ? QStringLiteral("#F8FAFC") : QStringLiteral("#0E1626");
    const QString fgHex = light ? QStringLiteral("#0F172A") : QStringLiteral("#E2E8F0");
    dlg.setStyleSheet(
        QStringLiteral("QDialog#settingsPageRoot { background-color: %1; color: %2; }\n").arg(bgHex, fgHex) +
        buildSettingsPageStyleSheet(light));
}
} // namespace

SettingsWalletOptionsWidget::SettingsWalletOptionsWidget(KRISTATECHGUI* _window, QWidget *parent) :
    PWidget(_window, parent),
    ui(new Ui::SettingsWalletOptionsWidget)
{
    ui->setupUi(this);
    ui->left->setVisible(false);

    QVBoxLayout* scrollLayout = nullptr;
    QHBoxLayout* headerRight = nullptr;
    QVBoxLayout* rootLayout = nullptr;
    modernRoot = createSettingsPageShell(
        this,
        ui->verticalLayout,
        tr("Wallet & Network"),
        tr("Manage staking split thresholds, change spending, and P2P network / proxy settings."),
        scrollLayout,
        headerRight,
        rootLayout);

    // Card 1: Wallet & Staking
    QVBoxLayout* walletBody = nullptr;
    QFrame* cardWallet = createSettingsCard(modernRoot, tr("Wallet & Staking"), walletBody);

    clearLegacySettingsConstraints(ui->spinBoxStakeSplitThreshold);
    ui->spinBoxStakeSplitThreshold->setFixedSize(235, 36);
    ui->spinBoxStakeSplitThreshold->setSuffix(QStringLiteral(" KRISTA"));
    ui->spinBoxStakeSplitThreshold->setAttribute(Qt::WA_MacShowFocusRect, false);
    ui->spinBoxStakeSplitThreshold->setProperty("settingsInput", true);
    addSettingsControlRow(
        cardWallet,
        walletBody,
        tr("Stake Split Threshold"),
        tr("Minimum UTXO size in KRISTA before coinstake splits outputs (set to 0 to disable splitting)."),
        ui->spinBoxStakeSplitThreshold,
        false);

    addSettingsCheckRow(
        cardWallet,
        walletBody,
        ui->radioButtonSpend,
        tr("Spend unconfirmed change"),
        tr("Allow spending unconfirmed change outputs created by your own recent transactions."),
        true);

    scrollLayout->addWidget(cardWallet);

    // Card 2: Network & Proxy
    QVBoxLayout* netBody = nullptr;
    QFrame* cardNet = createSettingsCard(modernRoot, tr("Network & Proxy"), netBody);

    addSettingsCheckRow(
        cardNet,
        netBody,
        ui->checkBoxMap,
        tr("Map port using UPnP"),
#ifdef USE_UPNP
        tr("Automatically open the P2P port on your router using UPnP."),
#else
        tr("UPnP port mapping is disabled in this build."),
#endif
        false);
#ifndef USE_UPNP
    ui->checkBoxMap->setEnabled(false);
#endif

    addSettingsCheckRow(
        cardNet,
        netBody,
        ui->checkBoxAllow,
        tr("Allow incoming connections"),
        tr("Accept inbound peer connections to help strengthen the KristaTech network."),
        true);

    addSettingsCheckRow(
        cardNet,
        netBody,
        ui->checkBoxConnect,
        tr("Connect through SOCKS5 proxy (default proxy)"),
        tr("Route outbound node traffic through a local or remote SOCKS5 proxy (e.g., Tor)."),
        true);

    QWidget* proxyFieldsRow = new QWidget(cardNet);
    QHBoxLayout* proxyLayout = new QHBoxLayout(proxyFieldsRow);
    proxyLayout->setContentsMargins(28, 0, 0, 12);
    proxyLayout->setSpacing(14);

    QVBoxLayout* ipCol = new QVBoxLayout();
    ipCol->setContentsMargins(0, 0, 0, 0);
    ipCol->setSpacing(4);
    QLabel* lblProxyIp = new QLabel(tr("Proxy IP"), proxyFieldsRow);
    lblProxyIp->setProperty("settingsRowDesc", true);
    clearLegacySettingsConstraints(ui->lineEditProxy);
    ui->lineEditProxy->setParent(proxyFieldsRow);
    ui->lineEditProxy->setFixedHeight(36);
    ui->lineEditProxy->setPlaceholderText(QStringLiteral("127.0.0.1"));
    ui->lineEditProxy->setProperty("settingsInput", true);
    ipCol->addWidget(lblProxyIp);
    ipCol->addWidget(ui->lineEditProxy);

    QVBoxLayout* portCol = new QVBoxLayout();
    portCol->setContentsMargins(0, 0, 0, 0);
    portCol->setSpacing(4);
    QLabel* lblProxyPort = new QLabel(tr("Port"), proxyFieldsRow);
    lblProxyPort->setProperty("settingsRowDesc", true);
    clearLegacySettingsConstraints(ui->lineEditPort);
    ui->lineEditPort->setParent(proxyFieldsRow);
    ui->lineEditPort->setFixedSize(140, 36);
    ui->lineEditPort->setPlaceholderText(QStringLiteral("9050"));
    ui->lineEditPort->setValidator(new QIntValidator(1, 65535, this));
    ui->lineEditPort->setProperty("settingsInput", true);
    portCol->addWidget(lblProxyPort);
    portCol->addWidget(ui->lineEditPort);

    proxyLayout->addLayout(ipCol, 1);
    proxyLayout->addLayout(portCol, 0);
    netBody->addWidget(proxyFieldsRow);

    scrollLayout->addWidget(cardNet);

    // Card 3: Descriptors & Hardware Signer (HWI)
    QVBoxLayout* descBody = nullptr;
    QFrame* cardDescriptorSigner = createSettingsCard(modernRoot, tr("Descriptors & Hardware Signer (HWI)"), descBody);
    cardDescriptorSigner->setObjectName(QStringLiteral("cardDescriptorSigner"));

    labelWalletDescriptorStatus = new QLabel(tr("Wallet mode: checking..."), cardDescriptorSigner);
    labelWalletDescriptorStatus->setObjectName(QStringLiteral("labelWalletDescriptorStatus"));
    labelWalletDescriptorStatus->setWordWrap(true);
    addSettingsInfoRow(cardDescriptorSigner, descBody, tr("Active Wallet Mode"), labelWalletDescriptorStatus, false, false);

    QWidget* signerControlWrap = new QWidget(cardDescriptorSigner);
    QHBoxLayout* signerControlLayout = new QHBoxLayout(signerControlWrap);
    signerControlLayout->setContentsMargins(0, 0, 0, 0);
    signerControlLayout->setSpacing(8);

    lineEditExternalSigner = new QLineEdit(signerControlWrap);
    lineEditExternalSigner->setObjectName(QStringLiteral("lineEditExternalSigner"));
    lineEditExternalSigner->setFixedSize(260, 36);
    lineEditExternalSigner->setPlaceholderText(tr("Path to HWI command, e.g. /usr/bin/hwi"));
    lineEditExternalSigner->setAttribute(Qt::WA_MacShowFocusRect, false);
    lineEditExternalSigner->setProperty("settingsInput", true);

    btnBrowseExternalSigner = new QPushButton(tr("Browse..."), signerControlWrap);
    btnBrowseExternalSigner->setObjectName(QStringLiteral("btnBrowseExternalSigner"));
    btnBrowseExternalSigner->setFixedHeight(36);
    btnBrowseExternalSigner->setCursor(Qt::PointingHandCursor);
    btnBrowseExternalSigner->setFocusPolicy(Qt::TabFocus);
    btnBrowseExternalSigner->setProperty("settingsSecondary", true);

    signerControlLayout->addWidget(lineEditExternalSigner);
    signerControlLayout->addWidget(btnBrowseExternalSigner);

    addSettingsControlRow(
        cardDescriptorSigner,
        descBody,
        tr("External Signer Command (-signer)"),
        tr("HWI-compatible executable invoked without a shell (restart required after changes)."),
        signerControlWrap,
        true);

    descBody->addWidget(createSettingsDivider(cardDescriptorSigner));

    QWidget* descActionsRow = new QWidget(cardDescriptorSigner);
    QHBoxLayout* descActionsLayout = new QHBoxLayout(descActionsRow);
    descActionsLayout->setContentsMargins(0, 12, 0, 12);
    descActionsLayout->setSpacing(10);

    btnDetectSigners = new QPushButton(tr("Detect Signers"), descActionsRow);
    btnDetectSigners->setObjectName(QStringLiteral("btnDetectSigners"));
    btnDetectSigners->setFixedHeight(36);
    btnDetectSigners->setCursor(Qt::PointingHandCursor);
    btnDetectSigners->setFocusPolicy(Qt::TabFocus);
    btnDetectSigners->setProperty("settingsSecondary", true);

    btnViewDescriptors = new QPushButton(tr("Public Descriptors..."), descActionsRow);
    btnViewDescriptors->setObjectName(QStringLiteral("btnViewDescriptors"));
    btnViewDescriptors->setFixedHeight(36);
    btnViewDescriptors->setCursor(Qt::PointingHandCursor);
    btnViewDescriptors->setFocusPolicy(Qt::TabFocus);
    btnViewDescriptors->setProperty("settingsSecondary", true);

    btnImportDescriptor = new QPushButton(tr("Import Descriptor..."), descActionsRow);
    btnImportDescriptor->setObjectName(QStringLiteral("btnImportDescriptor"));
    btnImportDescriptor->setFixedHeight(36);
    btnImportDescriptor->setCursor(Qt::PointingHandCursor);
    btnImportDescriptor->setFocusPolicy(Qt::TabFocus);
    btnImportDescriptor->setProperty("settingsSecondary", true);

    btnVerifyHardwareAddress = new QPushButton(tr("Verify Address on Device"), descActionsRow);
    btnVerifyHardwareAddress->setObjectName(QStringLiteral("btnVerifyHardwareAddress"));
    btnVerifyHardwareAddress->setFixedHeight(36);
    btnVerifyHardwareAddress->setCursor(Qt::PointingHandCursor);
    btnVerifyHardwareAddress->setFocusPolicy(Qt::TabFocus);
    btnVerifyHardwareAddress->setProperty("settingsSecondary", true);
    btnVerifyHardwareAddress->setVisible(false);

    descActionsLayout->addWidget(btnDetectSigners);
    descActionsLayout->addWidget(btnViewDescriptors);
    descActionsLayout->addWidget(btnImportDescriptor);
    descActionsLayout->addWidget(btnVerifyHardwareAddress);
    descActionsLayout->addStretch(1);
    descBody->addWidget(descActionsRow);

    scrollLayout->addWidget(cardDescriptorSigner);
    scrollLayout->addStretch(1);

    buildSettingsOptionsFooter(modernRoot, rootLayout, ui->pushButtonReset, ui->pushButtonClean, ui->pushButtonSave);

    connect(ui->checkBoxConnect, &QCheckBox::toggled, this, &SettingsWalletOptionsWidget::updateProxyFieldsEnabled);
    updateProxyFieldsEnabled(ui->checkBoxConnect->isChecked());

    connect(btnBrowseExternalSigner, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onBrowseSignerClicked);
    connect(btnDetectSigners, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onDetectSignersClicked);
    connect(btnViewDescriptors, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onViewDescriptorsClicked);
    connect(btnImportDescriptor, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onImportDescriptorClicked);
    connect(btnVerifyHardwareAddress, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onVerifyHardwareAddressClicked);

    connect(ui->pushButtonSave, &QPushButton::clicked, [this] { Q_EMIT saveSettings(); });
    connect(ui->pushButtonReset, &QPushButton::clicked, this, &SettingsWalletOptionsWidget::onResetClicked);
    connect(ui->pushButtonClean, &QPushButton::clicked, [this] { Q_EMIT discardSettings(); });

    updateDescriptorAndSignerStatus();
    applyTheme(isLightTheme());
}

void SettingsWalletOptionsWidget::updateProxyFieldsEnabled(bool enabled)
{
    if (ui->lineEditProxy) ui->lineEditProxy->setEnabled(enabled);
    if (ui->lineEditPort) ui->lineEditPort->setEnabled(enabled);
}

void SettingsWalletOptionsWidget::showEvent(QShowEvent* event)
{
    PWidget::showEvent(event);
    if (ui->checkBoxConnect) {
        updateProxyFieldsEnabled(ui->checkBoxConnect->isChecked());
    }
    updateDescriptorAndSignerStatus();
}

void SettingsWalletOptionsWidget::loadWalletModel()
{
    updateDescriptorAndSignerStatus();
}

void SettingsWalletOptionsWidget::updateDescriptorAndSignerStatus()
{
    if (!labelWalletDescriptorStatus) return;

    const bool hasWallet = (walletModel != nullptr);
    const bool isDesc = hasWallet && walletModel->isDescriptorWallet();
    const bool isExtSigner = hasWallet && walletModel->isExternalSignerWallet();
    const int descCount = isDesc ? walletModel->getDescriptorCount() : 0;

    if (!hasWallet) {
        labelWalletDescriptorStatus->setText(tr("Wallet model loading..."));
    } else if (isExtSigner) {
        labelWalletDescriptorStatus->setText(
            tr("External Hardware Signer (BIP-380..390) \xE2\x80\xA2 %1 descriptor(s)").arg(descCount));
    } else if (isDesc) {
        labelWalletDescriptorStatus->setText(
            tr("Descriptor Wallet (BIP-380..390) \xE2\x80\xA2 %1 descriptor(s)").arg(descCount));
    } else {
        labelWalletDescriptorStatus->setText(tr("Legacy HD Wallet (keypool)"));
    }

    if (btnViewDescriptors) {
        btnViewDescriptors->setEnabled(isDesc);
    }
    if (btnImportDescriptor) {
        btnImportDescriptor->setEnabled(isDesc);
    }
    if (btnVerifyHardwareAddress) {
        btnVerifyHardwareAddress->setVisible(isExtSigner);
        btnVerifyHardwareAddress->setEnabled(isExtSigner);
    }
}

void SettingsWalletOptionsWidget::onBrowseSignerClicked()
{
    if (!lineEditExternalSigner) return;
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Select External Signer Command (HWI)"),
        QDir::homePath());
    if (!path.isEmpty()) {
        lineEditExternalSigner->setText(QDir::toNativeSeparators(path));
    }
}

void SettingsWalletOptionsWidget::onDetectSignersClicked()
{
    const QString cmdOverride = lineEditExternalSigner ? lineEditExternalSigner->text().trimmed() : QString();
    QList<WalletModel::ExternalSignerInfo> signers;
    QString errOut;
    bool ok = false;

    if (walletModel) {
        ok = walletModel->enumerateExternalSigners(cmdOverride, signers, errOut);
    } else {
        const std::string cmdStd = !cmdOverride.isEmpty() ? cmdOverride.toStdString() : GetArg("-signer", "");
        if (cmdStd.empty()) {
            errOut = tr("External signer command (-signer) is not configured");
        } else {
            std::vector<std::string> argvCheck;
            std::string parseErr;
            if (!ExternalSigner::ParseCommandArgv(cmdStd, argvCheck, parseErr)) {
                errOut = parseErr.empty() ? tr("Invalid external signer command") : QString::fromStdString(parseErr);
            } else {
                std::vector<ExternalSigner> rawSigners;
                std::string enumErr;
                ok = ExternalSigner::Enumerate(cmdStd, rawSigners, ExternalSigner::NetworkChainName(), enumErr);
                if (!ok) {
                    errOut = enumErr.empty() ? tr("Failed to enumerate external signers") : QString::fromStdString(enumErr);
                } else {
                    for (const ExternalSigner& s : rawSigners) {
                        WalletModel::ExternalSignerInfo info;
                        info.fingerprint = QString::fromStdString(s.m_fingerprint);
                        info.name = QString::fromStdString(s.m_name);
                        info.chain = QString::fromStdString(s.m_chain);
                        signers.append(info);
                    }
                }
            }
        }
    }

    if (!ok) {
        warn(tr("External Signer Detection Failed"), errOut);
        return;
    }

    QString html;
    if (signers.isEmpty()) {
        html = tr("<b>No external hardware signers detected.</b><br/><br/>"
                  "Make sure your hardware wallet is plugged in, unlocked, and reachable via the configured <code>-signer</code> command.");
    } else {
        html = tr("<b>Detected %1 External Hardware Signer(s):</b><br/><br/>").arg(signers.size());
        for (const auto& s : signers) {
            html += tr("&bull; <b>%1</b> &mdash; Fingerprint: <code>%2</code> (chain: <code>%3</code>)<br/>")
                        .arg(s.name.toHtmlEscaped(), s.fingerprint.toHtmlEscaped(), s.chain.toHtmlEscaped());
        }
    }

    QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
    showHideOp(true);
    DefaultDialog* dlg = new DefaultDialog(host);
    dlg->setText(tr("Hardware Signers (HWI)"), html, tr("OK"), QString(), true);
    openDialogWithOpaqueBackgroundY(dlg, window, 3, 5);
    dlg->deleteLater();
}

void SettingsWalletOptionsWidget::onViewDescriptorsClicked()
{
    if (!walletModel || !walletModel->isDescriptorWallet()) {
        inform(tr("Public descriptors are only available for descriptor wallets."));
        return;
    }

    QList<WalletModel::DescriptorInfo> descriptors;
    QString errOut;
    if (!walletModel->listPublicDescriptors(descriptors, errOut)) {
        warn(tr("Descriptor Query Failed"), errOut);
        return;
    }

    QString body;
    for (int i = 0; i < descriptors.size(); ++i) {
        const auto& d = descriptors[i];
        if (i > 0) body += QStringLiteral("\n");
        const QString tsStr = d.timestamp > 0
            ? QDateTime::fromSecsSinceEpoch(d.timestamp).toUTC().toString(QStringLiteral("yyyy-MM-dd HH:mm 'UTC'"))
            : tr("n/a");
        body += QStringLiteral("%1\n  active=%2  internal=%3  timestamp=%4")
                    .arg(d.desc)
                    .arg(d.active ? QStringLiteral("true") : QStringLiteral("false"))
                    .arg(d.internal ? QStringLiteral("true") : QStringLiteral("false"))
                    .arg(tsStr);
        if (d.hasRange) {
            body += QStringLiteral("  range=[%1,%2]  next=%3").arg(d.rangeStart).arg(d.rangeEnd).arg(d.nextIndex);
        }
        body += QStringLiteral("\n");
    }
    if (body.isEmpty()) {
        body = tr("No public descriptors found in this wallet.");
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Public Output Descriptors (No Private Keys)"));
    dlg.resize(680, 480);
    dlg.setMaximumHeight(520);
    applyThemedDialogSurface(dlg);

    QVBoxLayout* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    QLabel* titleLbl = new QLabel(tr("Public Output Descriptors"), &dlg);
    titleLbl->setProperty("settingsPageTitle", true);
    QLabel* noteLbl = new QLabel(tr("Read-only canonical public descriptors with BIP-380 checksums. Private keys (xprv/WIF) are never exported here."), &dlg);
    noteLbl->setProperty("settingsRowDesc", true);
    noteLbl->setWordWrap(true);

    QPlainTextEdit* editor = new QPlainTextEdit(&dlg);
    editor->setObjectName(QStringLiteral("plainTextPublicDescriptors"));
    editor->setReadOnly(true);
    editor->setPlainText(body);
    editor->setProperty("settingsInput", true);
    QFont monoFont = editor->font();
    monoFont.setFamily(QStringLiteral("monospace"));
    editor->setFont(monoFont);

    QHBoxLayout* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    QPushButton* btnCopy = new QPushButton(tr("Copy Public Descriptors"), &dlg);
    btnCopy->setFixedHeight(36);
    btnCopy->setCursor(Qt::PointingHandCursor);
    btnCopy->setProperty("settingsSecondary", true);
    connect(btnCopy, &QPushButton::clicked, this, [this, editor]() {
        if (QApplication::clipboard()) {
            QApplication::clipboard()->setText(editor->toPlainText());
            inform(tr("Public descriptors copied to clipboard"));
        }
    });

    QPushButton* btnClose = new QPushButton(tr("Close"), &dlg);
    btnClose->setFixedHeight(36);
    btnClose->setCursor(Qt::PointingHandCursor);
    btnClose->setProperty("settingsPrimary", true);
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);

    btnRow->addWidget(btnCopy);
    btnRow->addStretch(1);
    btnRow->addWidget(btnClose);

    root->addWidget(titleLbl);
    root->addWidget(noteLbl);
    root->addWidget(editor, 1);
    root->addLayout(btnRow);

    dlg.exec();
}

void SettingsWalletOptionsWidget::onImportDescriptorClicked()
{
    if (!walletModel || !walletModel->isDescriptorWallet()) {
        inform(tr("Descriptor import is only available for descriptor wallets."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Import Output Descriptor"));
    dlg.resize(640, 490);
    dlg.setMaximumHeight(540);
    applyThemedDialogSurface(dlg);

    QVBoxLayout* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(10);

    QLabel* titleLbl = new QLabel(tr("Import Output Descriptor"), &dlg);
    titleLbl->setProperty("settingsPageTitle", true);
    QLabel* subLbl = new QLabel(tr("Paste a BIP-380..390 descriptor string (for example wpkh(...), tr(...), or wsh(...))."), &dlg);
    subLbl->setProperty("settingsRowDesc", true);
    subLbl->setWordWrap(true);

    QPlainTextEdit* descEdit = new QPlainTextEdit(&dlg);
    descEdit->setObjectName(QStringLiteral("editImportDescriptor"));
    descEdit->setFixedHeight(110);
    descEdit->setPlaceholderText(QStringLiteral("wpkh([fingerprint/84'/0'/0']xpub.../0/*)#checksum"));
    descEdit->setProperty("settingsInput", true);

    QLabel* validationLbl = new QLabel(tr("Enter a descriptor to validate syntax and checksum."), &dlg);
    validationLbl->setObjectName(QStringLiteral("descriptorValidationLabel"));
    validationLbl->setWordWrap(true);

    QHBoxLayout* flagsRow = new QHBoxLayout();
    flagsRow->setSpacing(18);
    QCheckBox* chkActive = new QCheckBox(tr("Active (derive receiving/change addresses)"), &dlg);
    chkActive->setProperty("settingsCheck", true);
    QCheckBox* chkInternal = new QCheckBox(tr("Internal (change)"), &dlg);
    chkInternal->setProperty("settingsCheck", true);
    flagsRow->addWidget(chkActive);
    flagsRow->addWidget(chkInternal);
    flagsRow->addStretch(1);

    QHBoxLayout* labelRow = new QHBoxLayout();
    labelRow->setSpacing(10);
    QLabel* lblLabel = new QLabel(tr("Label:"), &dlg);
    lblLabel->setProperty("settingsInfoKey", true);
    QLineEdit* editLabel = new QLineEdit(&dlg);
    editLabel->setFixedHeight(34);
    editLabel->setPlaceholderText(tr("Optional label for external addresses"));
    editLabel->setProperty("settingsInput", true);
    labelRow->addWidget(lblLabel);
    labelRow->addWidget(editLabel, 1);

    connect(chkInternal, &QCheckBox::toggled, &dlg, [editLabel](bool checked) {
        if (checked) editLabel->clear();
        editLabel->setEnabled(!checked);
    });

    QHBoxLayout* rangeRow = new QHBoxLayout();
    rangeRow->setSpacing(10);
    QLabel* lblRange = new QLabel(tr("Derivation Range:"), &dlg);
    lblRange->setProperty("settingsInfoKey", true);
    QSpinBox* spinStart = new QSpinBox(&dlg);
    spinStart->setRange(0, 10000);
    spinStart->setValue(0);
    spinStart->setFixedSize(110, 34);
    spinStart->setProperty("settingsInput", true);
    QLabel* lblTo = new QLabel(tr("to"), &dlg);
    lblTo->setProperty("settingsRowDesc", true);
    QSpinBox* spinEnd = new QSpinBox(&dlg);
    spinEnd->setRange(0, 10000);
    spinEnd->setValue(1000);
    spinEnd->setFixedSize(110, 34);
    spinEnd->setProperty("settingsInput", true);
    rangeRow->addWidget(lblRange);
    rangeRow->addWidget(spinStart);
    rangeRow->addWidget(lblTo);
    rangeRow->addWidget(spinEnd);
    rangeRow->addStretch(1);

    QHBoxLayout* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    QPushButton* btnCancel = new QPushButton(tr("Cancel"), &dlg);
    btnCancel->setFixedHeight(36);
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnCancel->setProperty("settingsSecondary", true);
    QPushButton* btnImport = new QPushButton(tr("Import Descriptor"), &dlg);
    btnImport->setFixedHeight(36);
    btnImport->setCursor(Qt::PointingHandCursor);
    btnImport->setProperty("settingsPrimary", true);
    btnImport->setEnabled(false);

    btnRow->addStretch(1);
    btnRow->addWidget(btnCancel);
    btnRow->addWidget(btnImport);

    root->addWidget(titleLbl);
    root->addWidget(subLbl);
    root->addWidget(descEdit);
    root->addWidget(validationLbl);
    root->addLayout(flagsRow);
    root->addLayout(labelRow);
    root->addLayout(rangeRow);
    root->addStretch(1);
    root->addLayout(btnRow);

    const bool light = isLightTheme();
    auto updateValidation = [descEdit, validationLbl, btnImport, light]() {
        const QString txt = descEdit->toPlainText().trimmed();
        if (txt.isEmpty()) {
            validationLbl->setText(tr("Enter a descriptor to validate syntax and checksum."));
            validationLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                             .arg(light ? QStringLiteral("#64748B") : QStringLiteral("#94A3B8")));
            btnImport->setEnabled(false);
            return;
        }
        std::string parseErr;
        auto parsed = ParseDescriptor(txt.toStdString(), parseErr, false);
        if (parsed) {
            const QString typeStr = QString::fromStdString(parsed->GetDescriptorType());
            const bool hasChecksum = txt.contains(QLatin1Char('#'));
            validationLbl->setText(tr("\xE2\x9C\x93 Valid '%1' descriptor (ranged: %2, checksum: %3)")
                                       .arg(typeStr,
                                            parsed->IsRange() ? tr("yes") : tr("no"),
                                            hasChecksum ? tr("present") : tr("auto-computed")));
            validationLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
                                             .arg(light ? QStringLiteral("#059669") : QStringLiteral("#34D399")));
            btnImport->setEnabled(true);
        } else {
            validationLbl->setText(tr("Invalid descriptor: %1").arg(QString::fromStdString(parseErr)));
            validationLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                             .arg(light ? QStringLiteral("#DC2626") : QStringLiteral("#F87171")));
            btnImport->setEnabled(false);
        }
    };
    connect(descEdit, &QPlainTextEdit::textChanged, &dlg, updateValidation);
    updateValidation();

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnImport, &QPushButton::clicked, this, [&]() {
        QStringList warningsOut;
        QString errOut;
        if (!walletModel->importDescriptor(descEdit->toPlainText(),
                                         chkActive->isChecked(),
                                         chkInternal->isChecked(),
                                         spinStart->value(),
                                         spinEnd->value(),
                                         editLabel->text(),
                                         warningsOut,
                                         errOut)) {
            warn(tr("Descriptor Import Failed"), errOut);
            return;
        }
        updateDescriptorAndSignerStatus();
        if (!warningsOut.isEmpty()) {
            inform(tr("Descriptor imported (%1)").arg(warningsOut.join(QStringLiteral("; "))));
        } else {
            inform(tr("Descriptor imported successfully"));
        }
        dlg.accept();
    });

    dlg.exec();
}

void SettingsWalletOptionsWidget::onVerifyHardwareAddressClicked()
{
    if (!walletModel || !walletModel->isExternalSignerWallet()) {
        inform(tr("On-device verification is only available for external signer wallets."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Verify Address on Hardware Signer"));
    dlg.resize(520, 220);
    dlg.setMaximumHeight(540);
    applyThemedDialogSurface(dlg);

    QVBoxLayout* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    QLabel* titleLbl = new QLabel(tr("Verify Address on Device"), &dlg);
    titleLbl->setProperty("settingsPageTitle", true);
    QLabel* subLbl = new QLabel(tr("Enter a receiving address from this wallet to display and verify it on your connected hardware signer."), &dlg);
    subLbl->setProperty("settingsRowDesc", true);
    subLbl->setWordWrap(true);

    QLineEdit* addrEdit = new QLineEdit(&dlg);
    addrEdit->setFixedHeight(36);
    addrEdit->setPlaceholderText(tr("KRISTA address (e.g. kt1q... or kt1p...)"));
    addrEdit->setProperty("settingsInput", true);

    QHBoxLayout* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    QPushButton* btnCancel = new QPushButton(tr("Cancel"), &dlg);
    btnCancel->setFixedHeight(36);
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnCancel->setProperty("settingsSecondary", true);
    QPushButton* btnVerify = new QPushButton(tr("Display on Device"), &dlg);
    btnVerify->setFixedHeight(36);
    btnVerify->setCursor(Qt::PointingHandCursor);
    btnVerify->setProperty("settingsPrimary", true);
    btnRow->addStretch(1);
    btnRow->addWidget(btnCancel);
    btnRow->addWidget(btnVerify);

    root->addWidget(titleLbl);
    root->addWidget(subLbl);
    root->addWidget(addrEdit);
    root->addStretch(1);
    root->addLayout(btnRow);

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnVerify, &QPushButton::clicked, this, [&]() {
        const QString addr = addrEdit->text().trimmed();
        if (addr.isEmpty()) {
            warn(tr("Invalid Input"), tr("Please enter a KRISTA address."));
            return;
        }
        const QString cmdOverride = lineEditExternalSigner ? lineEditExternalSigner->text().trimmed() : QString();
        QString verifiedOut, errOut;
        if (!walletModel->displayAddressOnSigner(addr, cmdOverride, verifiedOut, errOut)) {
            warn(tr("Hardware Signer Verification Failed"), errOut);
            return;
        }
        inform(tr("Verified matching address on device: %1").arg(verifiedOut));
        dlg.accept();
    });

    dlg.exec();
}

void SettingsWalletOptionsWidget::applyTheme(bool isLight)
{
    if (modernRoot) {
        modernRoot->setStyleSheet(buildSettingsPageStyleSheet(isLight));
    }
}

void SettingsWalletOptionsWidget::changeTheme(bool isLightTheme, QString& theme)
{
    Q_UNUSED(theme);
    applyTheme(isLightTheme);
}

void SettingsWalletOptionsWidget::onResetClicked(){
    if (clientModel && clientModel->getOptionsModel()) {
        if (!ask(tr("Reset Wallet & Network Options"), tr("Reset all Wallet & Network preferences back to default values?"))) {
            return;
        }
        OptionsModel *optionsModel = clientModel->getOptionsModel();
        QSettings settings;
        optionsModel->setWalletDefaultOptions(settings, true);
        optionsModel->setNetworkDefaultOptions(settings, true);
        if (pwalletMain) {
            pwalletMain->MarkDirty();
        }
        updateProxyFieldsEnabled(ui->checkBoxConnect && ui->checkBoxConnect->isChecked());
        updateDescriptorAndSignerStatus();
        inform(tr("Options reset succeed"));
    }
}

void SettingsWalletOptionsWidget::setMapper(QDataWidgetMapper *mapper){
    mapper->addMapping(ui->radioButtonSpend, OptionsModel::SpendZeroConfChange);
    mapper->addMapping(ui->spinBoxStakeSplitThreshold, OptionsModel::StakeSplitThreshold);

    // Network
    mapper->addMapping(ui->checkBoxMap, OptionsModel::MapPortUPnP);
    mapper->addMapping(ui->checkBoxAllow, OptionsModel::Listen);
    mapper->addMapping(ui->checkBoxConnect, OptionsModel::ProxyUse);
    mapper->addMapping(ui->lineEditProxy, OptionsModel::ProxyIP);
    mapper->addMapping(ui->lineEditPort, OptionsModel::ProxyPort);

    if (lineEditExternalSigner) {
        mapper->addMapping(lineEditExternalSigner, OptionsModel::ExternalSignerPath);
    }
}

void SettingsWalletOptionsWidget::setSpinBoxStakeSplitThreshold(double val)
{
    ui->spinBoxStakeSplitThreshold->setValue(val);
}

SettingsWalletOptionsWidget::~SettingsWalletOptionsWidget(){
    delete ui;
}
