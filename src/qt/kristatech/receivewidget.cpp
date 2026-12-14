// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/receivewidget.h"

#include "base58.h"
#include "bitcoinunits.h"
#include "guiutil.h"
#include "init.h"
#include "optionsmodel.h"
#include "pairresult.h"
#include "qt/kristatech/addnewcontactdialog.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/requestdialog.h"
#include "script/standard.h"
#include "wallet/wallet.h"
#include "walletmodel.h"

#include <QColor>
#include <QDateTime>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QSignalBlocker>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <algorithm>
#include <climits>
#include <memory>

ReceiveWidget::ReceiveWidget(KRISTATECHGUI* parent) :
    PWidget(parent)
{
    QHBoxLayout* rootLayout = new QHBoxLayout(this);
    rootLayout->setContentsMargins(22, 18, 22, 18);
    rootLayout->setSpacing(18);

    // =========================================================================
    // LEFT COLUMN: Header, Active Address + QR Card, Live Request Builder Card
    // =========================================================================
    QWidget* leftCol = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftCol);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(14);

    lblTitle = new QLabel(tr("Receive KRISTA"), leftCol);
    lblSubtitle = new QLabel(tr("Share your address or QR code to receive KRISTA. Optional amount and label update the QR code live."), leftCol);
    lblSubtitle->setWordWrap(true);
    leftLayout->addWidget(lblTitle);
    leftLayout->addWidget(lblSubtitle);

    // Card 1: QR & Active Address
    qrCard = new QFrame(leftCol);
    qrCard->setObjectName("receiveQrCard");
    qrCard->setAttribute(Qt::WA_StyledBackground, true);
    QVBoxLayout* qrCardLayout = new QVBoxLayout(qrCard);
    qrCardLayout->setContentsMargins(22, 18, 22, 18);
    qrCardLayout->setSpacing(12);

    QHBoxLayout* modeBar = new QHBoxLayout();
    modeBar->setContentsMargins(0, 0, 0, 2);
    modeBar->setSpacing(8);
    btnModeStandard = new QPushButton(tr("Standard Address"), qrCard);
    btnModeStandard->setObjectName(QStringLiteral("btnReceiveModeStandard"));
    btnModeStandard->setCheckable(true);
    btnModeStandard->setChecked(true);
    btnModeStandard->setCursor(Qt::PointingHandCursor);
    btnModeStandard->setFocusPolicy(Qt::TabFocus);
    btnModeStandard->setFixedHeight(30);

    btnModeSilent = new QPushButton(tr("Silent Payment (BIP-352)"), qrCard);
    btnModeSilent->setObjectName(QStringLiteral("btnReceiveModeSilent"));
    btnModeSilent->setCheckable(true);
    btnModeSilent->setChecked(false);
    btnModeSilent->setCursor(Qt::PointingHandCursor);
    btnModeSilent->setFocusPolicy(Qt::TabFocus);
    btnModeSilent->setFixedHeight(30);

    modeBar->addWidget(btnModeStandard);
    modeBar->addWidget(btnModeSilent);
    modeBar->addStretch();
    qrCardLayout->addLayout(modeBar);

    QHBoxLayout* metaRow = new QHBoxLayout();
    metaRow->setContentsMargins(0, 0, 0, 0);
    metaRow->setSpacing(8);
    lblActiveLabel = new QLabel(tr("Receive Address"), qrCard);
    lblUsageBadge = new QLabel(tr("Unused Address"), qrCard);
    lblUsageBadge->setVisible(false);
    lblDate = new QLabel(QString(), qrCard);
    lblDate->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    metaRow->addWidget(lblActiveLabel);
    metaRow->addWidget(lblUsageBadge);
    metaRow->addStretch();
    metaRow->addWidget(lblDate);
    qrCardLayout->addLayout(metaRow);

    lblQrImg = new QLabel(qrCard);
    lblQrImg->setFixedSize(224, 224);
    lblQrImg->setAlignment(Qt::AlignCenter);
    qrCardLayout->addWidget(lblQrImg, 0, Qt::AlignHCenter);

    lblAddress = new QLabel(tr("Loading..."), qrCard);
    lblAddress->setAlignment(Qt::AlignCenter);
    lblAddress->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lblAddress->setWordWrap(true);
    qrCardLayout->addWidget(lblAddress);

    lblLiveUriHint = new QLabel(qrCard);
    lblLiveUriHint->setAlignment(Qt::AlignCenter);
    lblLiveUriHint->setWordWrap(true);
    lblLiveUriHint->setVisible(false);
    qrCardLayout->addWidget(lblLiveUriHint);

    QHBoxLayout* qrActions = new QHBoxLayout();
    qrActions->setContentsMargins(0, 2, 0, 0);
    qrActions->setSpacing(8);

    btnCopyAddress = new QPushButton(tr("Copy Address"), qrCard);
    btnCopyUri = new QPushButton(tr("Copy URI"), qrCard);
    btnCopyUri->setToolTip(tr("Copy kristatech: payment URI including label, amount, and message"));
    btnSaveQr = new QPushButton(tr("Save QR"), qrCard);
    btnSaveQr->setToolTip(tr("Export QR code as a high-contrast PNG image"));
    btnNewAddress = new QPushButton(QStringLiteral("+ ") + tr("New Address"), qrCard);
    btnNewAddress->setToolTip(tr("Generate a fresh receive address"));

    for (QPushButton* qrBtn : {btnCopyAddress, btnCopyUri, btnSaveQr, btnNewAddress}) {
        qrBtn->setCursor(Qt::PointingHandCursor);
        qrBtn->setFocusPolicy(Qt::TabFocus);
        qrBtn->setMinimumHeight(36);
        qrBtn->setMinimumWidth(96);
        qrBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        qrActions->addWidget(qrBtn, 1);
    }
    qrCardLayout->addLayout(qrActions);

    leftLayout->addWidget(qrCard);

    // Card 2: Live Payment Request Builder
    requestCard = new QFrame(leftCol);
    requestCard->setObjectName("receiveRequestCard");
    requestCard->setAttribute(Qt::WA_StyledBackground, true);
    QVBoxLayout* reqLayout = new QVBoxLayout(requestCard);
    reqLayout->setContentsMargins(22, 16, 22, 18);
    reqLayout->setSpacing(10);

    QHBoxLayout* reqHeader = new QHBoxLayout();
    reqHeader->setContentsMargins(0, 0, 0, 0);
    reqHeader->setSpacing(8);
    lblReqTitle = new QLabel(tr("Payment Request Details (Live QR)"), requestCard);
    btnClearRequest = new QPushButton(tr("Clear"), requestCard);
    btnClearRequest->setCursor(Qt::PointingHandCursor);
    btnClearRequest->setFocusPolicy(Qt::TabFocus);
    btnClearRequest->setFixedHeight(26);
    reqHeader->addWidget(lblReqTitle);
    reqHeader->addStretch();
    reqHeader->addWidget(btnClearRequest);
    reqLayout->addLayout(reqHeader);

    QGridLayout* reqGrid = new QGridLayout();
    reqGrid->setContentsMargins(0, 0, 0, 0);
    reqGrid->setHorizontalSpacing(14);
    reqGrid->setVerticalSpacing(6);
    reqGrid->setColumnStretch(0, 2);
    reqGrid->setColumnStretch(1, 3);

    lblReqLabelKey = new QLabel(tr("Address Label"), requestCard);
    lblReqAmountKey = new QLabel(tr("Requested Amount (optional)"), requestCard);
    lblReqMessageKey = new QLabel(tr("Memo / Message (optional)"), requestCard);

    editLabel = new QLineEdit(requestCard);
    editLabel->setMinimumHeight(36);
    editLabel->setMaximumHeight(36);
    editLabel->setClearButtonEnabled(true);
    editLabel->setPlaceholderText(tr("Label for this receive address..."));

    btnSaveLabel = new QPushButton(tr("Save Label"), requestCard);
    btnSaveLabel->setCursor(Qt::PointingHandCursor);
    btnSaveLabel->setFocusPolicy(Qt::TabFocus);
    btnSaveLabel->setFixedHeight(36);
    btnSaveLabel->setMinimumWidth(96);

    QHBoxLayout* labelRow = new QHBoxLayout();
    labelRow->setContentsMargins(0, 0, 0, 0);
    labelRow->setSpacing(8);
    labelRow->addWidget(editLabel, 1);
    labelRow->addWidget(btnSaveLabel);

    editAmount = new QLineEdit(requestCard);
    editAmount->setMinimumHeight(36);
    editAmount->setMaximumHeight(36);
    editAmount->setMaxLength(17);
    editAmount->setPlaceholderText(QStringLiteral("0.00 KRISTA"));
    GUIUtil::setupAmountWidget(editAmount, this);

    editMessage = new QLineEdit(requestCard);
    editMessage->setMinimumHeight(36);
    editMessage->setMaximumHeight(36);
    editMessage->setClearButtonEnabled(true);
    editMessage->setPlaceholderText(tr("Invoice or note encoded in URI..."));

    reqGrid->addWidget(lblReqLabelKey, 0, 0, 1, 2);
    reqGrid->addLayout(labelRow, 1, 0, 1, 2);
    reqGrid->addWidget(lblReqAmountKey, 2, 0);
    reqGrid->addWidget(lblReqMessageKey, 2, 1);
    reqGrid->addWidget(editAmount, 3, 0);
    reqGrid->addWidget(editMessage, 3, 1);
    reqLayout->addLayout(reqGrid);

    leftLayout->addWidget(requestCard);

    // Card 2B: BIP-352 Silent Payment Controls (toggled in Silent Payment mode)
    spCard = new QFrame(leftCol);
    spCard->setObjectName(QStringLiteral("receiveSilentCard"));
    spCard->setAttribute(Qt::WA_StyledBackground, true);
    spCard->setVisible(false);
    QVBoxLayout* spLayout = new QVBoxLayout(spCard);
    spLayout->setContentsMargins(22, 16, 22, 18);
    spLayout->setSpacing(10);

    lblSpTitle = new QLabel(tr("BIP-352 Silent Payment Controls"), spCard);
    lblSpDesc = new QLabel(tr("Share your static reusable ktsp1q... address. Senders derive private one-time Taproot (kt1p...) outputs automatically without address reuse."), spCard);
    lblSpDesc->setWordWrap(true);
    spLayout->addWidget(lblSpTitle);
    spLayout->addWidget(lblSpDesc);

    QGridLayout* spGrid = new QGridLayout();
    spGrid->setContentsMargins(0, 2, 0, 0);
    spGrid->setHorizontalSpacing(10);
    spGrid->setVerticalSpacing(6);
    spGrid->setColumnStretch(0, 0);
    spGrid->setColumnStretch(1, 1);

    lblSpLabelIdxKey = new QLabel(tr("Label Index"), spCard);
    lblSpLabelNameKey = new QLabel(tr("Label Name (optional, index >= 1)"), spCard);

    spinSpLabelIndex = new QSpinBox(spCard);
    spinSpLabelIndex->setObjectName(QStringLiteral("spinSpLabelIndex"));
    spinSpLabelIndex->setRange(0, 9999);
    spinSpLabelIndex->setValue(0);
    spinSpLabelIndex->setSpecialValueText(tr("0 (Default)"));
    spinSpLabelIndex->setMinimumHeight(36);
    spinSpLabelIndex->setMaximumHeight(36);
    spinSpLabelIndex->setMinimumWidth(130);

    editSpLabelName = new QLineEdit(spCard);
    editSpLabelName->setObjectName(QStringLiteral("editSpLabelName"));
    editSpLabelName->setMinimumHeight(36);
    editSpLabelName->setMaximumHeight(36);
    editSpLabelName->setClearButtonEnabled(true);
    editSpLabelName->setPlaceholderText(tr("Optional label name (for index >= 1)"));

    btnSpDerive = new QPushButton(tr("Show Address"), spCard);
    btnSpDerive->setObjectName(QStringLiteral("btnSpDerive"));
    btnSpDerive->setCursor(Qt::PointingHandCursor);
    btnSpDerive->setFocusPolicy(Qt::TabFocus);
    btnSpDerive->setFixedHeight(36);
    btnSpDerive->setMinimumWidth(118);

    QHBoxLayout* spLabelRow = new QHBoxLayout();
    spLabelRow->setContentsMargins(0, 0, 0, 0);
    spLabelRow->setSpacing(8);
    spLabelRow->addWidget(editSpLabelName, 1);
    spLabelRow->addWidget(btnSpDerive);

    spGrid->addWidget(lblSpLabelIdxKey, 0, 0);
    spGrid->addWidget(lblSpLabelNameKey, 0, 1);
    spGrid->addWidget(spinSpLabelIndex, 1, 0);
    spGrid->addLayout(spLabelRow, 1, 1);
    spLayout->addLayout(spGrid);

    lblSpScanStartKey = new QLabel(tr("Scan Historical Blocks (0 = Wallet Birthday)"), spCard);
    spinSpScanStart = new QSpinBox(spCard);
    spinSpScanStart->setObjectName(QStringLiteral("spinSpScanStart"));
    spinSpScanStart->setRange(0, 99999999);
    spinSpScanStart->setValue(0);
    spinSpScanStart->setSpecialValueText(tr("Birthday"));
    spinSpScanStart->setMinimumHeight(36);
    spinSpScanStart->setMaximumHeight(36);
    spinSpScanStart->setMinimumWidth(130);

    btnSpScan = new QPushButton(tr("Scan Silent Payments"), spCard);
    btnSpScan->setObjectName(QStringLiteral("btnScanSilentPayments"));
    btnSpScan->setCursor(Qt::PointingHandCursor);
    btnSpScan->setFocusPolicy(Qt::TabFocus);
    btnSpScan->setFixedHeight(36);
    btnSpScan->setMinimumWidth(170);

    QHBoxLayout* spScanRow = new QHBoxLayout();
    spScanRow->setContentsMargins(0, 0, 0, 0);
    spScanRow->setSpacing(8);
    spScanRow->addWidget(spinSpScanStart);
    spScanRow->addStretch();
    spScanRow->addWidget(btnSpScan);
    spLayout->addWidget(lblSpScanStartKey);
    spLayout->addLayout(spScanRow);

    leftLayout->addWidget(spCard);
    leftLayout->addStretch(1);

    // =========================================================================
    // RIGHT COLUMN: Searchable My Receive Addresses Card
    // =========================================================================
    listCard = new QFrame(this);
    listCard->setObjectName("receiveListCard");
    listCard->setAttribute(Qt::WA_StyledBackground, true);
    listCard->setMinimumWidth(430);
    listCard->setMaximumWidth(510);
    QVBoxLayout* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(14, 14, 14, 14);
    listLayout->setSpacing(10);

    QHBoxLayout* listHeader = new QHBoxLayout();
    listHeader->setContentsMargins(0, 0, 0, 0);
    listHeader->setSpacing(8);
    lblListTitle = new QLabel(tr("My Receive Addresses"), listCard);
    lblAddrCount = new QLabel(tr("0 addresses"), listCard);
    btnQuickNew = new QPushButton(QStringLiteral("+ ") + tr("New"), listCard);
    btnQuickNew->setCursor(Qt::PointingHandCursor);
    btnQuickNew->setFocusPolicy(Qt::TabFocus);
    btnQuickNew->setFixedHeight(30);
    listHeader->addWidget(lblListTitle);
    listHeader->addWidget(lblAddrCount);
    listHeader->addStretch();
    listHeader->addWidget(btnQuickNew);
    listLayout->addLayout(listHeader);

    // Usage filter pills row (All | Used | Unused)
    QHBoxLayout* usageFilterRow = new QHBoxLayout();
    usageFilterRow->setContentsMargins(0, 0, 0, 0);
    usageFilterRow->setSpacing(6);

    auto makeFilterPill = [this](const QString& text) -> QPushButton* {
        QPushButton* b = new QPushButton(text, listCard);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::TabFocus);
        b->setFixedHeight(28);
        return b;
    };

    btnFilterAll = makeFilterPill(tr("All"));
    btnFilterUsed = makeFilterPill(tr("Used"));
    btnFilterUnused = makeFilterPill(tr("Unused"));
    btnFilterAll->setChecked(true);

    usageFilterRow->addWidget(btnFilterAll);
    usageFilterRow->addWidget(btnFilterUsed);
    usageFilterRow->addWidget(btnFilterUnused);
    usageFilterRow->addStretch();
    listLayout->addLayout(usageFilterRow);

    QHBoxLayout* listFilterRow = new QHBoxLayout();
    listFilterRow->setContentsMargins(0, 0, 0, 0);
    listFilterRow->setSpacing(8);

    lineEditSearch = new QLineEdit(listCard);
    lineEditSearch->setMinimumHeight(34);
    lineEditSearch->setMaximumHeight(34);
    lineEditSearch->setClearButtonEnabled(true);
    lineEditSearch->setPlaceholderText(tr("Search by label or address..."));

    comboBoxSort = new QComboBox(listCard);
    comboBoxSort->setMinimumHeight(34);
    comboBoxSort->setMinimumWidth(96);
    comboBoxSortOrder = new QComboBox(listCard);
    comboBoxSortOrder->setMinimumHeight(34);
    comboBoxSortOrder->setMinimumWidth(72);
    {
        const QSignalBlocker blockType(comboBoxSort);
        const QSignalBlocker blockOrder(comboBoxSortOrder);
        fillAddressSortControls(comboBoxSort, comboBoxSortOrder);
        const int dateIdx = comboBoxSort->findData(AddressTableModel::Date);
        if (dateIdx >= 0) comboBoxSort->setCurrentIndex(dateIdx);
        const int descIdx = comboBoxSortOrder->findData(Qt::DescendingOrder);
        if (descIdx >= 0) comboBoxSortOrder->setCurrentIndex(descIdx);
    }

    listFilterRow->addWidget(lineEditSearch, 1);
    listFilterRow->addWidget(comboBoxSort);
    listFilterRow->addWidget(comboBoxSortOrder);
    listLayout->addLayout(listFilterRow);

    tableAddresses = new QTableWidget(0, 3, listCard);
    tableAddresses->setObjectName("tableReceiveAddresses");
    tableAddresses->setHorizontalHeaderLabels({tr("Label"), tr("Address"), tr("Actions")});
    tableAddresses->verticalHeader()->setVisible(false);
    tableAddresses->setSelectionMode(QAbstractItemView::SingleSelection);
    tableAddresses->setSelectionBehavior(QAbstractItemView::SelectRows);
    tableAddresses->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tableAddresses->setShowGrid(false);
    tableAddresses->setFocusPolicy(Qt::StrongFocus);
    tableAddresses->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    tableAddresses->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    tableAddresses->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    tableAddresses->setColumnWidth(1, 168);
    tableAddresses->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    tableAddresses->setColumnWidth(2, 122);

    btnShowAllRows = new QPushButton(tr("Show all addresses"), listCard);
    btnShowAllRows->setCursor(Qt::PointingHandCursor);
    btnShowAllRows->setFocusPolicy(Qt::TabFocus);
    btnShowAllRows->setFixedHeight(30);
    btnShowAllRows->setVisible(false);

    lblEmptyList = new QLabel(tr("No matching receive addresses found."), listCard);
    lblEmptyList->setAlignment(Qt::AlignCenter);
    lblEmptyList->setVisible(false);

    listLayout->addWidget(tableAddresses, 1);
    listLayout->addWidget(btnShowAllRows);
    listLayout->addWidget(lblEmptyList);

    rootLayout->addWidget(leftCol, 15);
    rootLayout->addWidget(listCard, 9);

    rebuildTimer = new QTimer(this);
    rebuildTimer->setSingleShot(true);
    rebuildTimer->setInterval(80);
    connect(rebuildTimer, &QTimer::timeout, this, &ReceiveWidget::flushPendingRefresh);

    connect(btnCopyAddress, &QPushButton::clicked, this, &ReceiveWidget::onCopyClicked);
    connect(btnCopyUri, &QPushButton::clicked, this, &ReceiveWidget::onCopyUriClicked);
    connect(btnSaveQr, &QPushButton::clicked, this, &ReceiveWidget::onSaveQrClicked);
    connect(btnNewAddress, &QPushButton::clicked, this, &ReceiveWidget::onNewAddressClicked);
    connect(btnQuickNew, &QPushButton::clicked, this, &ReceiveWidget::onNewAddressClicked);
    connect(btnSaveLabel, &QPushButton::clicked, this, &ReceiveWidget::onSaveInlineLabelClicked);
    connect(btnClearRequest, &QPushButton::clicked, this, &ReceiveWidget::onClearRequestClicked);
    connect(btnModeStandard, &QPushButton::clicked, this, [this]() { setReceiveMode(false); });
    connect(btnModeSilent, &QPushButton::clicked, this, [this]() { setReceiveMode(true); });
    connect(btnSpDerive, &QPushButton::clicked, this, &ReceiveWidget::onDeriveSilentPaymentClicked);
    connect(btnSpScan, &QPushButton::clicked, this, &ReceiveWidget::onScanSilentPaymentsClicked);

    connect(btnFilterAll,    &QPushButton::clicked, this, [this]() { setUsageFilter(0); });
    connect(btnFilterUsed,   &QPushButton::clicked, this, [this]() { setUsageFilter(1); });
    connect(btnFilterUnused, &QPushButton::clicked, this, [this]() { setUsageFilter(2); });
    connect(btnShowAllRows,  &QPushButton::clicked, this, [this]() {
        maxDisplayedRows = INT_MAX;
        tableDirty = true;
        flushPendingRefresh();
    });

    connect(editLabel, &QLineEdit::textChanged, this, [this](const QString&) {
        if (!updatingRequestFields) updateQrFromFields();
    });
    connect(editAmount, &QLineEdit::textChanged, this, [this](const QString&) {
        if (!updatingRequestFields) updateQrFromFields();
    });
    connect(editMessage, &QLineEdit::textChanged, this, [this](const QString&) {
        if (!updatingRequestFields) updateQrFromFields();
    });

    connect(lineEditSearch, &QLineEdit::textChanged, this, [this](const QString& text) {
        maxDisplayedRows = 250;
        if (filter) {
            filter->setFilterFixedString(text.trimmed());
            scheduleTableRebuild(false);
        }
    });
    connect(comboBoxSort, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &ReceiveWidget::onSortChanged);
    connect(comboBoxSortOrder, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &ReceiveWidget::onSortOrderChanged);

    connect(tableAddresses, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (!tableAddresses || row < 0 || row >= tableAddresses->rowCount()) return;
        QTableWidgetItem* item = tableAddresses->item(row, 1);
        if (!item) return;
        const QString fullAddr = item->data(Qt::UserRole).toString();
        if (!fullAddr.isEmpty()) {
            if (silentPaymentMode) setReceiveMode(false);
            refreshView(fullAddr);
        }
    });
    connect(tableAddresses, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (!tableAddresses || row < 0 || row >= tableAddresses->rowCount()) return;
        QTableWidgetItem* item = tableAddresses->item(row, 1);
        if (!item) return;
        const QString fullAddr = item->data(Qt::UserRole).toString();
        if (!fullAddr.isEmpty()) {
            GUIUtil::setClipboard(fullAddr);
            inform(tr("Address copied"));
        }
    });

    applyTheme(isLightTheme());
}

void ReceiveWidget::scheduleTableRebuild(bool markUsedDirty)
{
    tableDirty = true;
    if (markUsedDirty) usedSetDirty = true;
    if (!isVisible()) return;
    if (rebuildTimer && !rebuildTimer->isActive()) {
        rebuildTimer->start();
    }
}

void ReceiveWidget::flushPendingRefresh()
{
    if (!tableDirty && !usedSetDirty) return;
    if (usedSetDirty) {
        if (refreshUsedAddressSet()) {
            usedSetDirty = false;
            updateActiveAddressMeta();
        } else {
            if (isVisible() && rebuildTimer) {
                rebuildTimer->start(250);
            }
            return;
        }
    }
    if (tableDirty) {
        tableDirty = false;
        rebuildAddressTable();
    }
}

void ReceiveWidget::showEvent(QShowEvent* event)
{
    PWidget::showEvent(event);
    flushPendingRefresh();
}

void ReceiveWidget::setUsageFilter(int mode)
{
    usageFilterMode = mode;
    maxDisplayedRows = 250;
    if (btnFilterAll)    btnFilterAll->setChecked(mode == 0);
    if (btnFilterUsed)   btnFilterUsed->setChecked(mode == 1);
    if (btnFilterUnused) btnFilterUnused->setChecked(mode == 2);
    tableDirty = true;
    flushPendingRefresh();
}

bool ReceiveWidget::refreshUsedAddressSet()
{
#ifdef ENABLE_WALLET
    if (!pwalletMain) return false;
    TRY_LOCK(pwalletMain->cs_wallet, lockWallet);
    if (!lockWallet) return false;
    QSet<QString> nextUsed;
    for (const auto& entry : pwalletMain->mapWallet) {
        const CWalletTx& wtx = entry.second;
        for (const CTxOut& txout : wtx.vout) {
            if (!(pwalletMain->IsMine(txout) & ISMINE_ALL)) continue;
            CTxDestination dest;
            if (ExtractDestination(txout.scriptPubKey, dest)) {
                nextUsed.insert(QString::fromStdString(EncodeDestination(dest)));
            }
        }
    }
    usedAddresses.swap(nextUsed);
    return true;
#else
    usedAddresses.clear();
    return true;
#endif
}

void ReceiveWidget::applyTheme(bool isLight)
{
    const QString cardBg     = isLight ? "#FFFFFF" : "#131B2E";
    const QString cardBrd    = isLight ? "#CBD5E1" : "#253554";
    const QString titleCol   = isLight ? "#1E293B" : "#F1F5F9";
    const QString subCol     = isLight ? "#475569" : "#CBD5E1";
    const QString inputBg    = isLight ? "#F8FAFC" : "#0D1424";
    const QString inputBrd   = isLight ? "#CBD5E1" : "#2D4066";
    const QString addrBg     = isLight ? "#F1F5F9" : "#0D1527";
    const QString addrBrd    = isLight ? "#CBD5E1" : "#2A3E63";
    const QString secBg      = isLight ? "#F1F5F9" : "#1C2942";
    const QString secFg      = isLight ? "#1E293B" : "#E2E8F0";
    const QString secBrd     = isLight ? "#CBD5E1" : "#33486E";
    const QString secHov     = isLight ? "#E2E8F0" : "#26385A";
    const QString rowHover   = isLight ? "#F8FAFC" : "#1A2540";
    const QString rowSel     = isLight ? "#EFF6FF" : "#1E3154";
    const QString altRowBg   = isLight ? "#F8FAFC" : "#172238";
    const QString divBrd     = isLight ? "#E2E8F0" : "#243452";

    if (lblTitle)    lblTitle->setStyleSheet(QString("QLabel { color: %1; font-size: 22px; font-weight: 500; background: transparent; }").arg(titleCol));
    if (lblSubtitle) lblSubtitle->setStyleSheet(QString("QLabel { color: %1; font-size: 13px; background: transparent; }").arg(subCol));

    const QString cardStyle = QString("QFrame#%1 { background-color: %2; border: 1px solid %3; border-radius: 10px; }");
    if (qrCard)      qrCard->setStyleSheet(cardStyle.arg("receiveQrCard", cardBg, cardBrd));
    if (requestCard) requestCard->setStyleSheet(cardStyle.arg("receiveRequestCard", cardBg, cardBrd));
    if (spCard)      spCard->setStyleSheet(cardStyle.arg("receiveSilentCard", cardBg, cardBrd));
    if (listCard)    listCard->setStyleSheet(cardStyle.arg("receiveListCard", cardBg, cardBrd));

    if (lblActiveLabel) lblActiveLabel->setStyleSheet(QString("QLabel { color: %1; font-size: 14px; font-weight: 600; background: transparent; }").arg(titleCol));
    if (lblDate)        lblDate->setStyleSheet(QString("QLabel { color: %1; font-size: 11px; font-weight: 500; background: transparent; }").arg(subCol));
    if (lblLiveUriHint) lblLiveUriHint->setStyleSheet(QString("QLabel { color: %1; font-size: 11px; background: transparent; }").arg(subCol));

    if (lblQrImg) {
        lblQrImg->setStyleSheet(QString("QLabel { background-color: #FFFFFF; color: #334155; border: 1px solid %1; border-radius: 10px; padding: 8px; }")
                                    .arg(isLight ? "#E2E8F0" : "#334155"));
    }
    if (lblAddress) {
        lblAddress->setStyleSheet(QString(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 8px 12px; font-family: monospace; font-size: 13px; font-weight: 600; }"
        ).arg(addrBg, titleCol, addrBrd));
    }

    const QString secTitleStyle = QString("QLabel { color: %1; font-size: 14px; font-weight: 600; background: transparent; }").arg(titleCol);
    if (lblReqTitle)  lblReqTitle->setStyleSheet(secTitleStyle);
    if (lblSpTitle)   lblSpTitle->setStyleSheet(secTitleStyle);
    if (lblListTitle) lblListTitle->setStyleSheet(secTitleStyle);
    if (lblSpDesc)    lblSpDesc->setStyleSheet(QString("QLabel { color: %1; font-size: 12px; background: transparent; }").arg(subCol));

    const QString keyStyle = QString("QLabel { color: %1; font-size: 12px; font-weight: 600; background: transparent; }").arg(subCol);
    if (lblReqLabelKey)   lblReqLabelKey->setStyleSheet(keyStyle);
    if (lblReqAmountKey)  lblReqAmountKey->setStyleSheet(keyStyle);
    if (lblReqMessageKey) lblReqMessageKey->setStyleSheet(keyStyle);
    if (lblSpLabelIdxKey) lblSpLabelIdxKey->setStyleSheet(keyStyle);
    if (lblSpLabelNameKey) lblSpLabelNameKey->setStyleSheet(keyStyle);
    if (lblSpScanStartKey) lblSpScanStartKey->setStyleSheet(keyStyle);
    if (lblEmptyList)     lblEmptyList->setStyleSheet(QString("QLabel { color: %1; font-size: 13px; padding: 24px; background: transparent; }").arg(subCol));

    if (lblAddrCount) {
        lblAddrCount->setStyleSheet(QString(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 2px 9px; font-size: 11px; font-weight: 600; }"
        ).arg(secBg, subCol, secBrd));
    }

    const QString focCol = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#93B4F0");
    const QString secPres = isLight ? QStringLiteral("#DCE7F7") : QStringLiteral("#162038");
    const QString secBtnStyle = QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 12px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background-color: %4; border-color: #7695CD; }"
        "QPushButton:pressed { background-color: %5; border-color: #5576B2; }"
        "QPushButton:focus { outline: none; border: 1.5px solid %6; }"
    ).arg(secBg, secFg, secBrd, secHov, secPres, focCol);
    const QString priBtnStyle = QString(
        "QPushButton { background-color: %1; color: #FFFFFF; border: 1px solid %2; border-radius: 7px; padding: 0 14px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background-color: %3; border-color: %4; }"
        "QPushButton:pressed { background-color: %5; border-color: %6; }"
        "QPushButton:disabled { background-color: %7; color: %8; border-color: %7; }"
        "QPushButton:focus { outline: none; border: 2px solid %9; }"
    ).arg(isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
          isLight ? QStringLiteral("#354F82") : QStringLiteral("#5B7CC4"),
          isLight ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2"),
          isLight ? QStringLiteral("#2A4270") : QStringLiteral("#6B8CD4"),
          isLight ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"),
          isLight ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"),
          isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#1E293B"),
          isLight ? QStringLiteral("#64748B") : QStringLiteral("#475569"),
          isLight ? QStringLiteral("#1E3A8A") : QStringLiteral("#93B4F0"));

    if (btnCopyAddress)  btnCopyAddress->setStyleSheet(secBtnStyle);
    if (btnCopyUri)      btnCopyUri->setStyleSheet(secBtnStyle);
    if (btnSaveQr)       btnSaveQr->setStyleSheet(secBtnStyle);
    if (btnNewAddress)   btnNewAddress->setStyleSheet(secBtnStyle);
    if (btnSpDerive)     btnSpDerive->setStyleSheet(secBtnStyle);
    if (btnSaveLabel)    btnSaveLabel->setStyleSheet(priBtnStyle);
    if (btnSpScan)       btnSpScan->setStyleSheet(priBtnStyle);
    if (btnClearRequest) btnClearRequest->setStyleSheet(secBtnStyle);
    if (btnQuickNew)     btnQuickNew->setStyleSheet(secBtnStyle);
    if (btnShowAllRows)  btnShowAllRows->setStyleSheet(secBtnStyle);

    const QString pillCss = QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 14px; padding: 0 11px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { border-color: #7695CD; background-color: %4; }"
        "QPushButton:checked { background-color: %5; color: %6; border: 1px solid #7695CD; }"
        "QPushButton:checked:hover { background-color: %7; border-color: %8; }"
        "QPushButton:focus { outline: none; border: 1.5px solid %9; }"
    ).arg(secBg, secFg, secBrd, secHov,
          isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A"),
          isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE"),
          isLight ? QStringLiteral("#DCE7F7") : QStringLiteral("#243860"),
          isLight ? QStringLiteral("#5576B2") : QStringLiteral("#93B4F0"),
          focCol);
    if (btnModeStandard) btnModeStandard->setStyleSheet(pillCss);
    if (btnModeSilent)   btnModeSilent->setStyleSheet(pillCss);
    if (btnFilterAll)    btnFilterAll->setStyleSheet(pillCss);
    if (btnFilterUsed)   btnFilterUsed->setStyleSheet(pillCss);
    if (btnFilterUnused) btnFilterUnused->setStyleSheet(pillCss);

    const QString editStyle = QString(
        "QLineEdit { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 7px; padding: 0 10px; font-size: 13px; }"
        "QLineEdit:focus { border-color: #7695CD; }"
    ).arg(inputBg, titleCol, inputBrd);
    if (editLabel)      editLabel->setStyleSheet(editStyle);
    if (editAmount)     editAmount->setStyleSheet(editStyle);
    if (editMessage)    editMessage->setStyleSheet(editStyle);
    if (editSpLabelName) editSpLabelName->setStyleSheet(editStyle);
    if (lineEditSearch) lineEditSearch->setStyleSheet(editStyle);

    const QString spinStyle = QString(
        "QSpinBox { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 7px; padding: 0 8px; font-size: 13px; }"
        "QSpinBox:focus { border-color: #7695CD; }"
        "QSpinBox::up-button, QSpinBox::down-button { width: 18px; border: none; background: transparent; }"
    ).arg(inputBg, titleCol, inputBrd);
    if (spinSpLabelIndex) spinSpLabelIndex->setStyleSheet(spinStyle);
    if (spinSpScanStart)  spinSpScanStart->setStyleSheet(spinStyle);

    styleLineEditClearButton(editLabel);
    styleLineEditClearButton(editMessage);
    styleLineEditClearButton(editSpLabelName);
    styleLineEditClearButton(lineEditSearch);

    const QString comboStyle = QString(
        "QComboBox { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 7px; padding: 4px 10px; font-size: 12px; font-weight: 600; }"
        "QComboBox:hover { border-color: #7695CD; }"
        "QComboBox::drop-down { border: none; width: 20px; }"
        "QComboBox QAbstractItemView { background-color: %4; color: %2; border: 1px solid %3; selection-background-color: #5576B2; selection-color: #FFFFFF; }"
    ).arg(inputBg, titleCol, inputBrd, cardBg);
    if (comboBoxSort)      comboBoxSort->setStyleSheet(comboStyle);
    if (comboBoxSortOrder) comboBoxSortOrder->setStyleSheet(comboStyle);

    if (tableAddresses) {
        tableAddresses->setStyleSheet(
            QString(
                "QTableWidget#tableReceiveAddresses { background-color: %1; border: none; color: %2; font-size: 12px; selection-background-color: %3; selection-color: %2; }"
                "QTableWidget#tableReceiveAddresses::item { padding: 6px 8px; border-bottom: 1px solid %4; }"
                "QTableWidget#tableReceiveAddresses::item:hover { background-color: %5; }"
                "QTableWidget#tableReceiveAddresses::item:selected { background-color: %3; color: %2; }"
                "QHeaderView::section { background-color: %6; color: %7; border: none; border-bottom: 1px solid %4; padding: 7px 8px; font-size: 11px; font-weight: 600; text-align: left; }"
                "QPushButton#btnRecvRowCopy, QPushButton#btnRecvRowEdit { background-color: %8; color: %9; border: 1px solid %10; border-radius: 5px; padding: 3px 8px; font-size: 11px; font-weight: 600; }"
                "QPushButton#btnRecvRowCopy:hover, QPushButton#btnRecvRowEdit:hover { border-color: #7695CD; background-color: %11; }"
                "QPushButton#btnRecvRowCopy:focus, QPushButton#btnRecvRowEdit:focus { outline: none; border: 1.5px solid %12; }"
                "QTableWidget#tableReceiveAddresses:focus { outline: none; border: 1px solid %12; }"
            ).arg(cardBg, titleCol, rowSel, divBrd, rowHover, altRowBg, subCol, secBg, secFg, secBrd, secHov, focCol)
        );
    }

    updateActiveAddressMeta();
    if (isVisible()) {
        if (!tableDirty && tableAddresses && tableAddresses->rowCount() > 0) {
            const QColor mutedFg = isLight ? QColor("#64748B") : QColor("#94A3B8");
            const QColor monoFg  = isLight ? QColor("#334155") : QColor("#CBD5E1");
            const int rows = tableAddresses->rowCount();
            for (int r = 0; r < rows; ++r) {
                QTableWidgetItem* nameItem = tableAddresses->item(r, 0);
                if (nameItem) {
                    nameItem->setForeground(nameItem->font().italic() ? QBrush(mutedFg) : QBrush());
                }
                QTableWidgetItem* addrItem = tableAddresses->item(r, 1);
                if (addrItem) {
                    addrItem->setForeground(monoFg);
                }
            }
        } else {
            tableDirty = false;
            rebuildAddressTable();
        }
    } else {
        tableDirty = true;
    }
}

void ReceiveWidget::loadWalletModel()
{
    if (!walletModel) return;

    this->addressTableModel = walletModel->getAddressTableModel();
    this->filter = new AddressFilterProxyModel(AddressTableModel::Receive, this);
    this->filter->setSourceModel(addressTableModel);
    this->filter->sort(sortType, sortOrder);

    if (!info) info = new SendCoinsRecipient();

    usedSetDirty = true;
    tableDirty = true;
    updateAmountPlaceholder();
    if (walletModel->getOptionsModel()) {
        connect(walletModel->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &ReceiveWidget::onDisplayUnitChanged, Qt::UniqueConnection);
    }

    connect(this->addressTableModel, &AddressTableModel::dataChanged, this,
            [this](const QModelIndex& tl, const QModelIndex& br) {
                refreshView(tl, br);
            });
    connect(this->filter, &QAbstractItemModel::rowsInserted, this, [this]() { scheduleTableRebuild(false); });
    connect(this->filter, &QAbstractItemModel::rowsRemoved,  this, [this]() { scheduleTableRebuild(false); });
    connect(this->filter, &QAbstractItemModel::modelReset,   this, [this]() { scheduleTableRebuild(false); });
    connect(this->filter, &QAbstractItemModel::layoutChanged,this, [this]() { scheduleTableRebuild(false); });
    connect(walletModel, &WalletModel::balanceChanged, this, &ReceiveWidget::onWalletBalanceChanged, Qt::UniqueConnection);

    refreshView();
    if (isVisible()) {
        flushPendingRefresh();
    }
}

void ReceiveWidget::onDisplayUnitChanged()
{
    updateAmountPlaceholder();
    updateQrFromFields();
}

void ReceiveWidget::onWalletBalanceChanged()
{
    scheduleTableRebuild(true);
}

void ReceiveWidget::updateAmountPlaceholder()
{
    if (!editAmount) return;
    int unit = BitcoinUnits::PIV;
    if (walletModel && walletModel->getOptionsModel()) {
        unit = walletModel->getOptionsModel()->getDisplayUnit();
    }
    editAmount->setPlaceholderText(QStringLiteral("0.00 ") + BitcoinUnits::name(unit));
}

void ReceiveWidget::refreshView(const QModelIndex& tl, const QModelIndex&)
{
    if (!tl.isValid() || !addressTableModel) return;
    const QString rowType = tl.sibling(tl.row(), AddressTableModel::Label).data(AddressTableModel::TypeRole).toString();
    if (rowType != AddressTableModel::Receive) return;

    const QString changedAddr = tl.sibling(tl.row(), AddressTableModel::Address).data(Qt::DisplayRole).toString();
    if (!silentPaymentMode && (currentAddress.isEmpty() || changedAddr == currentAddress)) {
        refreshView(changedAddr);
    } else {
        scheduleTableRebuild(false);
    }
}

void ReceiveWidget::refreshView(QString refreshAddress)
{
    if (!walletModel || !addressTableModel) return;
    if (silentPaymentMode && refreshAddress.isEmpty()) {
        refreshSilentPaymentView(false);
        scheduleTableRebuild(false);
        return;
    }
    try {
        QString latestAddress = refreshAddress.isEmpty() ? this->addressTableModel->getAddressToShow() : refreshAddress;
        if (latestAddress.isEmpty()) {
            Destination newAddress;
            PairResult r = walletModel->getNewAddress(newAddress, "Default");
            if (!r.result) {
                lblQrImg->setText(tr("No available address, try unlocking the wallet"));
                inform(tr("Error generating address"));
                return;
            }
            latestAddress = QString::fromStdString(newAddress.ToString());
        }

        currentAddress = latestAddress;
        lblAddress->setText(latestAddress);
        int64_t time = walletModel->getKeyCreationTime(DecodeDestination(latestAddress.toStdString()));
        lblDate->setText(GUIUtil::dateTimeStr(QDateTime::fromSecsSinceEpoch(time)));

        updatingRequestFields = true;
        const QString storedLabel = addressTableModel->labelForAddress(latestAddress);
        if (editLabel) editLabel->setText(storedLabel);
        updatingRequestFields = false;

        updateLabel();
        updateActiveAddressMeta();
        updateQrFromFields();
        scheduleTableRebuild(false);
    } catch (const std::runtime_error&) {
        lblQrImg->setText(tr("No available address, try unlocking the wallet"));
        inform(tr("Error generating address"));
    }
}

void ReceiveWidget::updateLabel()
{
    if (!info || info->address.isEmpty() || !addressTableModel) return;
    QString label = addressTableModel->labelForAddress(info->address);
    if (lblActiveLabel) {
        lblActiveLabel->setText(label.isEmpty() ? tr("Unlabeled Receive Address") : label);
    }
}

void ReceiveWidget::updateActiveAddressMeta()
{
    if (silentPaymentMode) {
        if (!lblUsageBadge) return;
        const bool light = isLightTheme();
        lblUsageBadge->setText(tr("Reusable \xE2\x80\xA2 Private"));
        lblUsageBadge->setToolTip(tr("Static BIP-352 Silent Payment address — safe to share repeatedly without on-chain linkability"));
        lblUsageBadge->setStyleSheet(QString(
            "QLabel { color: %1; background-color: %2; border: 1px solid %3; border-radius: 10px; padding: 2px 9px; font-size: 11px; font-weight: 600; }"
        ).arg(light ? QStringLiteral("#4338CA") : QStringLiteral("#A5B4FC"),
              QStringLiteral("rgba(99, 102, 241, 0.15)"),
              QStringLiteral("rgba(99, 102, 241, 0.45)")));
        lblUsageBadge->setVisible(true);
        return;
    }
    if (!lblUsageBadge || !walletModel || currentAddress.isEmpty()) {
        if (lblUsageBadge) lblUsageBadge->setVisible(false);
        return;
    }

    const bool light = isLightTheme();
    const bool used = usedAddresses.contains(currentAddress) ||
                      (usedAddresses.isEmpty() && walletModel->isUsed(DecodeDestination(currentAddress.toStdString())));
    const QString text = used ? tr("Used Address") : tr("Unused Address");
    const QString fg  = used ? (light ? "#475569" : "#CBD5E1") : (light ? "#3E5B94" : "#A8C1EE");
    const QString bg  = used ? (light ? "#F1F5F9" : "#1C2942") : (light ? "#EEF3FA" : "rgba(118, 149, 205, 0.16)");
    const QString brd = used ? (light ? "#CBD5E1" : "#33486E") : (light ? "#B8CBE8" : "rgba(118, 149, 205, 0.42)");

    lblUsageBadge->setText(text);
    lblUsageBadge->setToolTip(used ? tr("This address has already received funds on-chain")
                                   : tr("Fresh address — better privacy for new incoming payments"));
    lblUsageBadge->setStyleSheet(QString(
        "QLabel { color: %1; background-color: %2; border: 1px solid %3; border-radius: 10px; padding: 2px 9px; font-size: 11px; font-weight: 600; }"
    ).arg(fg, bg, brd));
    lblUsageBadge->setVisible(true);
}

void ReceiveWidget::updateQrFromFields()
{
    if (!info) info = new SendCoinsRecipient();
    info->address = currentAddress;

    if (editLabel) {
        info->label = editLabel->text().trimmed();
    }
    if (editMessage) {
        info->message = editMessage->text().trimmed();
    }
    info->amount = 0;
    if (editAmount && !editAmount->text().trimmed().isEmpty() && walletModel && walletModel->getOptionsModel()) {
        bool validAmt = false;
        const int unit = walletModel->getOptionsModel()->getDisplayUnit();
        CAmount parsed = GUIUtil::parseValue(editAmount->text().trimmed(), unit, &validAmt);
        if (validAmt && parsed > 0) {
            info->amount = parsed;
        }
    }

    updateQr(currentAddress);

    if (lblLiveUriHint) {
        const bool hasReqParams = (info->amount > 0 || !info->label.isEmpty() || !info->message.isEmpty());
        if (hasReqParams && !currentAddress.isEmpty()) {
            const QString uri = GUIUtil::formatBitcoinURI(*info);
            const QString shortUri = uri.length() > 74 ? (uri.left(42) + "..." + uri.right(28)) : uri;
            lblLiveUriHint->setText(tr("Payment URI: %1").arg(shortUri));
            lblLiveUriHint->setToolTip(uri);
            lblLiveUriHint->setVisible(true);
        } else {
            lblLiveUriHint->setVisible(false);
        }
    }
}

void ReceiveWidget::updateQr(QString address)
{
    if (address.isEmpty()) {
        qrImage = QPixmap();
        lblQrImg->clear();
        return;
    }
    if (!info) info = new SendCoinsRecipient();
    info->address = address;
    if (!silentPaymentMode) {
        updateLabel();
    }

    const QString uri = silentPaymentMode ? address : GUIUtil::formatBitcoinURI(*info);
    lblQrImg->setText(QString());

    QString error;
    QColor qrColor("#0F172A");
    QPixmap pixmap = encodeToQr(uri, error, qrColor);
    if (!pixmap.isNull()) {
        qrImage = pixmap;
        const int qrSize = qMin(lblQrImg->width(), lblQrImg->height()) - 14;
        lblQrImg->setPixmap(qrImage.scaled(qrSize, qrSize, Qt::KeepAspectRatio, Qt::FastTransformation));
    } else {
        qrImage = QPixmap();
        lblQrImg->setText(!error.isEmpty() ? error : tr("Error encoding address"));
    }
}

void ReceiveWidget::rebuildAddressTable()
{
    if (!tableAddresses || !filter || !addressTableModel) return;

    const int nProxyRows = filter->rowCount();
    int usedCount = 0;
    int unusedCount = 0;
    QList<int> matchingRows;
    matchingRows.reserve(nProxyRows);

    for (int r = 0; r < nProxyRows; ++r) {
        const QString addr = filter->index(r, AddressTableModel::Address).data(Qt::DisplayRole).toString();
        const bool isUsedAddr = usedAddresses.contains(addr);
        if (isUsedAddr) ++usedCount;
        else ++unusedCount;

        if (usageFilterMode == 1 && !isUsedAddr) continue;
        if (usageFilterMode == 2 && isUsedAddr)  continue;
        matchingRows.append(r);
    }

    const int displayCount = std::min(static_cast<int>(matchingRows.size()), maxDisplayedRows);
    if (btnFilterAll)    btnFilterAll->setText(tr("All (%1)").arg(nProxyRows));
    if (btnFilterUsed)   btnFilterUsed->setText(tr("Used (%1)").arg(usedCount));
    if (btnFilterUnused) btnFilterUnused->setText(tr("Unused (%1)").arg(unusedCount));
    if (lblAddrCount) {
        if (matchingRows.size() > displayCount) {
            lblAddrCount->setText(tr("%1 of %2 shown").arg(displayCount).arg(matchingRows.size()));
        } else {
            lblAddrCount->setText(tr("%1 shown").arg(displayCount));
        }
    }

    const bool empty = matchingRows.isEmpty();
    tableAddresses->setVisible(!empty);
    if (lblEmptyList) lblEmptyList->setVisible(empty);
    if (empty) {
        tableAddresses->setRowCount(0);
        if (btnShowAllRows) btnShowAllRows->setVisible(false);
        return;
    }

    const bool light = isLightTheme();
    const QColor mutedFg = light ? QColor("#64748B") : QColor("#94A3B8");
    const QColor monoFg  = light ? QColor("#334155") : QColor("#CBD5E1");
    const QColor activeBg = light ? QColor("#EFF6FF") : QColor("#1E293B");
    int selectedRow = -1;

    tableAddresses->setUpdatesEnabled(false);
    tableAddresses->setRowCount(displayCount);
    for (int i = 0; i < displayCount; ++i) {
        const int r = matchingRows.at(i);
        const QModelIndex addrProxyIdx  = filter->index(r, AddressTableModel::Address);
        const QModelIndex labelProxyIdx = filter->index(r, AddressTableModel::Label);
        const QModelIndex dateProxyIdx  = filter->index(r, AddressTableModel::Date);

        const QString addr  = addrProxyIdx.data(Qt::DisplayRole).toString();
        const QString label = labelProxyIdx.data(Qt::DisplayRole).toString();
        const bool isActiveRow = (!currentAddress.isEmpty() && addr == currentAddress);

        QString formattedDate;
        bool okDate = false;
        const qint64 epoch = dateProxyIdx.data(Qt::DisplayRole).toLongLong(&okDate);
        if (okDate && epoch > 0) {
            formattedDate = GUIUtil::dateTimeStr(QDateTime::fromSecsSinceEpoch(epoch));
        } else {
            formattedDate = dateProxyIdx.data(Qt::DisplayRole).toString();
        }

        QTableWidgetItem* nameItem = new QTableWidgetItem(label.isEmpty() ? tr("(no label)") : label);
        QFont nameFont = nameItem->font();
        nameFont.setWeight(isActiveRow ? QFont::Bold : (label.isEmpty() ? QFont::Normal : QFont::DemiBold));
        nameFont.setItalic(label.isEmpty());
        nameItem->setFont(nameFont);
        if (label.isEmpty()) nameItem->setForeground(mutedFg);
        if (isActiveRow) nameItem->setBackground(activeBg);
        QString nameTip = label.isEmpty() ? tr("(no label)") : label;
        if (!formattedDate.isEmpty()) nameTip += QStringLiteral("\n") + tr("Created: %1").arg(formattedDate);
        nameItem->setToolTip(nameTip);
        tableAddresses->setItem(i, 0, nameItem);

        const QString compactAddr = addr.length() > 19 ? (addr.left(8) + "..." + addr.right(6)) : addr;
        QTableWidgetItem* addrItem = new QTableWidgetItem(compactAddr);
        QFont monoFont("Monospace");
        monoFont.setStyleHint(QFont::TypeWriter);
        monoFont.setPointSize(9);
        addrItem->setFont(monoFont);
        addrItem->setForeground(monoFg);
        if (isActiveRow) addrItem->setBackground(activeBg);
        addrItem->setData(Qt::UserRole, addr);
        addrItem->setToolTip(addr);
        tableAddresses->setItem(i, 1, addrItem);

        QWidget* actionsCell = new QWidget(tableAddresses);
        actionsCell->setObjectName("receiveRowActions");
        actionsCell->setStyleSheet("QWidget#receiveRowActions { background: transparent; }");
        QHBoxLayout* actionsLayout = new QHBoxLayout(actionsCell);
        actionsLayout->setContentsMargins(2, 3, 2, 3);
        actionsLayout->setSpacing(5);

        QPushButton* btnRowCopy = new QPushButton(tr("Copy"), actionsCell);
        btnRowCopy->setObjectName("btnRecvRowCopy");
        btnRowCopy->setCursor(Qt::PointingHandCursor);
        btnRowCopy->setFocusPolicy(Qt::TabFocus);
        connect(btnRowCopy, &QPushButton::clicked, this, [this, addr]() {
            GUIUtil::setClipboard(addr);
            inform(tr("Address copied"));
        });

        QPushButton* btnRowEdit = new QPushButton(tr("Edit"), actionsCell);
        btnRowEdit->setObjectName("btnRecvRowEdit");
        btnRowEdit->setCursor(Qt::PointingHandCursor);
        btnRowEdit->setFocusPolicy(Qt::TabFocus);
        connect(btnRowEdit, &QPushButton::clicked, this, [this, addr]() {
            editLabelForAddress(addr);
        });

        actionsLayout->addWidget(btnRowCopy);
        actionsLayout->addWidget(btnRowEdit);
        tableAddresses->setCellWidget(i, 2, actionsCell);
        tableAddresses->setRowHeight(i, 42);

        if (addr == currentAddress) {
            selectedRow = i;
        }
    }

    if (selectedRow >= 0) {
        tableAddresses->selectRow(selectedRow);
    }
    tableAddresses->setUpdatesEnabled(true);

    if (btnShowAllRows) {
        const bool truncated = matchingRows.size() > displayCount;
        btnShowAllRows->setVisible(truncated);
        if (truncated) {
            btnShowAllRows->setText(tr("Showing %1 of %2 addresses — Click to show all").arg(displayCount).arg(matchingRows.size()));
        }
    }
}

void ReceiveWidget::editLabelForAddress(const QString& address)
{
    if (!walletModel || !addressTableModel || address.isEmpty() || isShowingDialog) return;
    isShowingDialog = true;
    showHideOp(true);
    const QString oldLabel = addressTableModel->labelForAddress(address);
    AddNewContactDialog *dialog = new AddNewContactDialog(window);
    dialog->setTexts(tr("Edit Address Label"));
    dialog->setData(address, oldLabel);
    if (openDialogWithOpaqueBackgroundY(dialog, window, 3.5, 6)) {
        const QString newLabel = dialog->getLabel().trimmed();
        if (newLabel != oldLabel) {
            const CTxDestination dest = DecodeDestination(address.toUtf8().constData());
            if (walletModel->updateAddressBookLabels(dest, newLabel.toUtf8().constData(),
                                                     AddressBook::AddressBookPurpose::RECEIVE)) {
                if (address == currentAddress) {
                    updatingRequestFields = true;
                    if (editLabel) editLabel->setText(newLabel);
                    updatingRequestFields = false;
                    updateQrFromFields();
                }
                scheduleTableRebuild(false);
                inform(tr("Address label saved"));
            } else {
                inform(tr("Error storing address label"));
            }
        }
    }
    dialog->deleteLater();
    isShowingDialog = false;
}

void ReceiveWidget::handleAddressClicked(const QModelIndex &index)
{
    if (!filter || !index.isValid()) return;
    QModelIndex rIndex = filter->mapToSource(index);
    refreshView(rIndex.sibling(rIndex.row(), AddressTableModel::Address).data(Qt::DisplayRole).toString());
}

void ReceiveWidget::onLabelClicked()
{
    editLabelForAddress(currentAddress);
}

void ReceiveWidget::onSaveInlineLabelClicked()
{
    if (!walletModel || !addressTableModel || currentAddress.isEmpty() || !editLabel) return;
    const QString newLabel = editLabel->text().trimmed();
    const QString oldLabel = addressTableModel->labelForAddress(currentAddress);
    if (newLabel == oldLabel) {
        inform(tr("Address label unchanged"));
        return;
    }

    const CTxDestination dest = DecodeDestination(currentAddress.toUtf8().constData());
    if (walletModel->updateAddressBookLabels(dest, newLabel.toUtf8().constData(),
                                             AddressBook::AddressBookPurpose::RECEIVE)) {
        updateLabel();
        updateQrFromFields();
        scheduleTableRebuild(false);
        inform(tr("Address label saved"));
    } else {
        inform(tr("Error storing address label"));
    }
}

void ReceiveWidget::onClearRequestClicked()
{
    updatingRequestFields = true;
    if (editLabel) editLabel->clear();
    if (editAmount) editAmount->clear();
    if (editMessage) editMessage->clear();
    updatingRequestFields = false;
    updateQrFromFields();
}

void ReceiveWidget::onNewAddressClicked()
{
    if (!walletModel) return;
    try {
        WalletModel::UnlockContext ctx(walletModel->requestUnlock());
        if (!ctx.isValid()) {
            inform(tr("Cannot create new address, wallet locked"));
            return;
        }
        Destination address;
        PairResult r = walletModel->getNewAddress(address, "");
        if (!r.result) {
            inform(r.status ? r.status->c_str() : "Error generating address");
            return;
        }

        const QString newAddrStr = QString::fromStdString(address.ToString());
        updatingRequestFields = true;
        if (editLabel) editLabel->clear();
        if (editAmount) editAmount->clear();
        if (editMessage) editMessage->clear();
        updatingRequestFields = false;

        usedAddresses.remove(newAddrStr);
        refreshView(newAddrStr);
        if (isVisible()) {
            tableDirty = true;
            flushPendingRefresh();
        }
        inform(tr("New address created"));
    } catch (const std::runtime_error&) {
        inform(tr("Error generating address"));
    }
}

void ReceiveWidget::onCopyClicked()
{
    const QString addrToCopy = silentPaymentMode ? currentSpAddress : currentAddress;
    if (addrToCopy.isEmpty()) return;
    GUIUtil::setClipboard(addrToCopy);
    inform(silentPaymentMode ? tr("Silent Payment address copied") : tr("Address copied"));
}

void ReceiveWidget::onCopyUriClicked()
{
    if (silentPaymentMode) {
        onCopyClicked();
        return;
    }
    if (!info || info->address.isEmpty()) return;
    GUIUtil::setClipboard(GUIUtil::formatBitcoinURI(*info));
    inform(tr("Payment URI copied"));
}

void ReceiveWidget::onSaveQrClicked()
{
    if (isShowingDialog) return;
    if (qrImage.isNull()) {
        inform(tr("No QR code available to save"));
        return;
    }

    isShowingDialog = true;
    const QString activeAddr = silentPaymentMode ? currentSpAddress : currentAddress;
    const QString defaultName = activeAddr.isEmpty()
        ? QStringLiteral("krista-qr.png")
        : QStringLiteral("krista-%1.png").arg(activeAddr.left(10));
    const QString fileName = QFileDialog::getSaveFileName(
        this,
        tr("Save QR Code Image"),
        defaultName,
        tr("PNG Image (*.png)")
    );
    isShowingDialog = false;
    if (fileName.isEmpty()) return;

    const int outSize = 480;
    const int pad = 28;
    QPixmap exportPix(outSize, outSize);
    exportPix.fill(Qt::white);
    {
        QPainter p(&exportPix);
        QPixmap scaled = qrImage.scaled(outSize - pad * 2, outSize - pad * 2, Qt::KeepAspectRatio, Qt::FastTransformation);
        const int x = (outSize - scaled.width()) / 2;
        const int y = (outSize - scaled.height()) / 2;
        p.drawPixmap(x, y, scaled);
    }

    if (exportPix.save(fileName, "PNG")) {
        inform(tr("QR image saved"));
    } else {
        inform(tr("Failed to save QR image"));
    }
}

void ReceiveWidget::onRequestClicked()
{
    showAddressGenerationDialog();
}

void ReceiveWidget::showAddressGenerationDialog()
{
    if (walletModel && !isShowingDialog) {
        WalletModel::UnlockContext ctx(walletModel->requestUnlock());
        if (!ctx.isValid()) {
            inform(tr("Cannot perform operation, wallet locked"));
            return;
        }
        isShowingDialog = true;
        showHideOp(true);
        RequestDialog *dialog = new RequestDialog(window);
        dialog->setWalletModel(walletModel);
        openDialogWithOpaqueBackgroundY(dialog, window, 3.5, 12);
        if (dialog->res == 1) {
            inform(tr("URI copied to clipboard"));
        } else if (dialog->res == 2) {
            inform(tr("Address copied to clipboard"));
        }
        dialog->deleteLater();
        isShowingDialog = false;
    }
}

void ReceiveWidget::onMyAddressesClicked()
{
    if (lineEditSearch) lineEditSearch->setFocus();
}

void ReceiveWidget::onSortChanged(int idx)
{
    if (!comboBoxSort) return;
    sortType = static_cast<AddressTableModel::ColumnIndex>(comboBoxSort->itemData(idx).toInt());
    sortAddresses();
}

void ReceiveWidget::onSortOrderChanged(int idx)
{
    if (!comboBoxSortOrder) return;
    sortOrder = static_cast<Qt::SortOrder>(comboBoxSortOrder->itemData(idx).toInt());
    sortAddresses();
}

void ReceiveWidget::sortAddresses()
{
    if (this->filter) {
        this->filter->sort(sortType, sortOrder);
        tableDirty = true;
        flushPendingRefresh();
    }
}

void ReceiveWidget::setReceiveMode(bool silent)
{
    silentPaymentMode = silent;
    if (btnModeStandard) btnModeStandard->setChecked(!silent);
    if (btnModeSilent)   btnModeSilent->setChecked(silent);

    if (requestCard) requestCard->setVisible(!silent);
    if (spCard)      spCard->setVisible(silent);
    if (btnCopyUri)  btnCopyUri->setVisible(!silent);
    if (btnNewAddress) btnNewAddress->setVisible(!silent);
    if (lblLiveUriHint && silent) lblLiveUriHint->setVisible(false);

    if (silent) {
        refreshSilentPaymentView(isVisible());
    } else if (walletModel) {
        refreshView(currentAddress);
    }
}

void ReceiveWidget::refreshSilentPaymentView(bool promptUnlockIfNeeded)
{
    if (!silentPaymentMode) return;
    if (!walletModel) {
        if (lblActiveLabel) lblActiveLabel->setText(tr("Silent Payment Address (BIP-352)"));
        if (lblDate)        lblDate->setText(tr("Static • Reusable"));
        if (lblAddress)     lblAddress->setText(tr("Loading..."));
        updateActiveAddressMeta();
        updateQr(QString());
        return;
    }

    const int rawIdx = spinSpLabelIndex ? spinSpLabelIndex->value() : 0;
    const bool useLabel = rawIdx > 0;
    const uint32_t labelIndex = useLabel ? static_cast<uint32_t>(rawIdx) : 0;
    const QString labelName = editSpLabelName ? editSpLabelName->text().trimmed() : QString();

    if (lblDate) {
        const int bday = walletModel->getSilentPaymentBirthdayHeight();
        lblDate->setText(bday > 0 ? tr("Birthday #%1").arg(bday) : tr("BIP-352"));
    }

    const bool needsUnlock = (!walletModel->isSilentPaymentsEnabled() || useLabel) && walletModel->isWalletLocked(true);
    std::unique_ptr<WalletModel::UnlockContext> unlockCtx;
    if (needsUnlock) {
        if (!promptUnlockIfNeeded) {
            currentSpAddress.clear();
            if (lblActiveLabel) lblActiveLabel->setText(tr("Silent Payment Address (BIP-352)"));
            if (lblAddress)     lblAddress->setText(tr("Unlock wallet and click 'Show Address' to initialize your Silent Payment address."));
            updateActiveAddressMeta();
            updateQr(QString());
            if (lblQrImg) lblQrImg->setText(tr("Wallet locked"));
            return;
        }
        unlockCtx.reset(new WalletModel::UnlockContext(walletModel->requestUnlock()));
        if (!unlockCtx->isValid()) {
            currentSpAddress.clear();
            if (lblAddress) lblAddress->setText(tr("Wallet locked — unlock and click 'Show Address'"));
            updateActiveAddressMeta();
            updateQr(QString());
            if (lblQrImg) lblQrImg->setText(tr("Wallet locked"));
            return;
        }
    }

    QString addrOut, errOut;
    if (!walletModel->getSilentPaymentAddress(useLabel, labelIndex, labelName, addrOut, errOut)) {
        currentSpAddress.clear();
        if (lblActiveLabel) lblActiveLabel->setText(tr("Silent Payment Address (BIP-352)"));
        if (lblAddress)     lblAddress->setText(errOut);
        updateActiveAddressMeta();
        updateQr(QString());
        if (lblQrImg) lblQrImg->setText(tr("Unavailable"));
        return;
    }

    currentSpAddress = addrOut;
    if (lblActiveLabel) {
        if (useLabel) {
            lblActiveLabel->setText(labelName.isEmpty()
                                        ? tr("Silent Payment Label #%1").arg(labelIndex)
                                        : tr("Silent Payment • %1 (#%2)").arg(labelName).arg(labelIndex));
        } else {
            lblActiveLabel->setText(tr("Silent Payment Address (BIP-352)"));
        }
    }
    if (lblAddress) lblAddress->setText(currentSpAddress);
    updateActiveAddressMeta();
    updateQr(currentSpAddress);
}

void ReceiveWidget::onDeriveSilentPaymentClicked()
{
    if (!silentPaymentMode) setReceiveMode(true);
    else refreshSilentPaymentView(true);
}

void ReceiveWidget::onScanSilentPaymentsClicked()
{
    if (!walletModel) {
        inform(tr("Wallet is not loaded yet."));
        return;
    }

    WalletModel::UnlockContext ctx(walletModel->requestUnlock());
    if (!ctx.isValid()) {
        inform(tr("Full wallet unlock is required to scan Silent Payments"));
        return;
    }

    const int startHeight = (spinSpScanStart && spinSpScanStart->value() > 0) ? spinSpScanStart->value() : -1;
    int blocksScanned = 0;
    int outputsFound = 0;
    CAmount amountFound = 0;
    QString errOut;
    if (!walletModel->scanSilentPayments(startHeight, -1, blocksScanned, outputsFound, amountFound, errOut)) {
        warn(tr("Silent Payment Scan Failed"), errOut);
        return;
    }

    const int unit = walletModel->getOptionsModel() ? walletModel->getOptionsModel()->getDisplayUnit() : BitcoinUnits::PIV;
    if (outputsFound > 0) {
        inform(tr("Scanned %1 blocks — found %2 Silent Payment(s) totaling %3")
                   .arg(blocksScanned)
                   .arg(outputsFound)
                   .arg(BitcoinUnits::formatWithUnit(unit, amountFound, false, BitcoinUnits::separatorAlways)));
    } else {
        inform(tr("Scanned %1 blocks — no new Silent Payments found").arg(blocksScanned));
    }
}

void ReceiveWidget::changeTheme(bool isLightTheme, QString& theme)
{
    applyTheme(isLightTheme);
}

ReceiveWidget::~ReceiveWidget()
{
    delete info;
}
