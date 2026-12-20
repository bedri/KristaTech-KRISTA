// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/masternodeswidget.h"
#include "qt/kristatech/forms/ui_masternodeswidget.h"

#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/mnrow.h"
#include "qt/kristatech/mninfodialog.h"
#include "qt/kristatech/masternodewizarddialog.h"
#include "qt/kristatech/sharedmnofferswidget.h"
#include "qt/kristatech/sharedmnwizarddialog.h"
#include "qt/kristatech/defaultdialog.h"

#include "activemasternode.h"
#include "bitcoinunits.h"
#include "chainparams.h"
#include "clientmodel.h"
#include "evo/deterministicmns.h"
#include "fs.h"
#include "guiutil.h"
#include "init.h"
#include "main.h"
#include "masternode.h"
#include "masternode-sync.h"
#include "netbase.h"
#include "support/cleanse.h"
#include "sync.h"
#include "txmempool.h"
#include "wallet/wallet.h"
#include "askpassphrasedialog.h"
#include "util.h"
#include "qt/kristatech/kristatechgui.h"
#include "qt/kristatech/optionbutton.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QHostAddress>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMetaObject>
#include <QNetworkProxy>
#include <QPointer>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QTcpSocket>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <iostream>
#include <fstream>

#define DECORATION_SIZE 52
#define NUM_ITEMS 3
#define REQUEST_START_ALL 1
#define REQUEST_START_MISSING 2

class MNFilterProxyModel : public QSortFilterProxyModel
{
public:
    explicit MNFilterProxyModel(QObject* parent = nullptr) : QSortFilterProxyModel(parent) {}

    void setSearchText(const QString& text)
    {
        searchText = text.trimmed();
        invalidateFilter();
    }

    void setStatusFilter(int mode)
    {
        statusMode = mode; // 0 = All, 1 = Enabled, 2 = Inactive / Missing
        invalidateFilter();
    }

    void setScopeFilter(int mode)
    {
        scopeMode = mode; // 0 = My Wallet, 1 = All Network
        invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        QAbstractItemModel* src = sourceModel();
        if (!src) return true;

        const QString alias  = src->index(sourceRow, MNModel::ALIAS, sourceParent).data(Qt::DisplayRole).toString();
        const QString addr   = src->index(sourceRow, MNModel::ADDRESS, sourceParent).data(Qt::DisplayRole).toString();
        const QString txId   = src->index(sourceRow, MNModel::COLLATERAL_ID, sourceParent).data(Qt::DisplayRole).toString();
        const QString status = src->index(sourceRow, MNModel::STATUS, sourceParent).data(Qt::DisplayRole).toString();

        if (scopeMode == 0) {
            MNModel* mnSrc = qobject_cast<MNModel*>(src);
            if (mnSrc && !mnSrc->isMNWalletOwned(alias)) {
                return false;
            }
        } else if (scopeMode == 1) {
            MNModel* mnSrc = qobject_cast<MNModel*>(src);
            if (mnSrc && !mnSrc->isMNOnChainDip3(alias)) {
                return false;
            }
        }

        if (statusMode == 1 && status != "ENABLED" && status != "PRE_ENABLED") {
            return false;
        }
        if (statusMode == 2 && (status == "ENABLED" || status == "PRE_ENABLED")) {
            return false;
        }

        if (!searchText.isEmpty()) {
            const bool match = alias.contains(searchText, Qt::CaseInsensitive) ||
                               addr.contains(searchText, Qt::CaseInsensitive) ||
                               txId.contains(searchText, Qt::CaseInsensitive) ||
                               status.contains(searchText, Qt::CaseInsensitive);
            if (!match) return false;
        }
        return true;
    }

private:
    QString searchText;
    int statusMode{0};
    int scopeMode{0};
};

class MNHolder : public FurListRow<QWidget*>
{
public:
    MNHolder();

    explicit MNHolder(bool _isLightTheme) : FurListRow(), isLightTheme(_isLightTheme) {}

    MNRow* createHolder(int pos) override
    {
        if (!cachedRow) cachedRow = new MNRow();
        return cachedRow;
    }

    void init(QWidget* holder,const QModelIndex &index, bool isHovered, bool isSelected) const override
    {
        MNRow* row = static_cast<MNRow*>(holder);
        QString label = index.data(Qt::DisplayRole).toString();
        QString address = index.sibling(index.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString();
        QString status = index.sibling(index.row(), MNModel::STATUS).data(Qt::DisplayRole).toString();
        bool wasCollateralAccepted = index.sibling(index.row(), MNModel::WAS_COLLATERAL_ACCEPTED).data(Qt::DisplayRole).toBool();
        QString txId = index.sibling(index.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString();
        bool isWalletOwned = index.data(Qt::UserRole + 1).toBool();
        bool isOnChainDip3 = index.data(Qt::UserRole + 2).toBool();
        bool isInConf = index.data(Qt::UserRole + 3).toBool();
        int posePenalty = index.data(Qt::UserRole + 5).toInt();
        int lastPaidHeight = index.data(Qt::UserRole + 6).toInt();
        int poseBanHeight = index.data(Qt::UserRole + 10).toInt();
        int collateralConfs = index.data(Qt::UserRole + 13).toInt();
        int requiredConfs = index.data(Qt::UserRole + 14).toInt();
        int poseCooldownRemaining = index.data(Qt::UserRole + 15).toInt();
        bool isPendingRevive = index.data(Qt::UserRole + 16).toBool();
        row->updateView(address, label, status, wasCollateralAccepted, txId, isWalletOwned, isInConf, isOnChainDip3, lastPaidHeight, posePenalty, poseBanHeight, collateralConfs, requiredConfs, poseCooldownRemaining, isPendingRevive);
    }

    QColor rectColor(bool isHovered, bool isSelected) override
    {
        if (isLightTheme) {
            if (isSelected) return QColor("#EEF3FA");
            if (isHovered) return QColor("#F8FAFC");
            return QColor("#FFFFFF");
        }
        if (isSelected) return QColor("#1E2E4D");
        if (isHovered) return QColor("#1A2540");
        return QColor("#131B2E");
    }

    ~MNHolder() override{}

    bool isLightTheme;
    MNRow* cachedRow = nullptr;
};

MasterNodesWidget::MasterNodesWidget(KRISTATECHGUI *parent) :
    PWidget(parent),
    ui(new Ui::MasterNodesWidget),
    isLoading(false)
{
    ui->setupUi(this);

    delegate = new FurAbstractListItemDelegate(
            DECORATION_SIZE,
            new MNHolder(isLightTheme()),
            this
    );
    mnModel = new MNModel(this);
    proxyModel = new MNFilterProxyModel(this);
    proxyModel->setSourceModel(mnModel);
    connect(mnModel, &QAbstractItemModel::modelReset, this, &MasterNodesWidget::updateListState);

    /* Hide legacy container whose right-hand horizontalSpacer squeezed header/filter widgets left */
    ui->left->setVisible(false);

    /* Modern full-width KristaTech canvas root */
    mnPageRoot = new QWidget(this);
    mnPageRoot->setObjectName("mnPageRoot");
    mnPageRoot->setAttribute(Qt::WA_StyledBackground, true);
    ui->horizontalLayout_2->addWidget(mnPageRoot);

    QVBoxLayout* pageLayout = new QVBoxLayout(mnPageRoot);
    pageLayout->setContentsMargins(24, 16, 24, 18);
    pageLayout->setSpacing(14);

    /* 1. Page Header Row: Title/Subtitle (left) + Quick Conf/Refresh Actions (right) */
    QHBoxLayout* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(12);

    QVBoxLayout* titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(3);

    lblPageTitle = new QLabel(tr("Masternodes"), mnPageRoot);
    lblPageTitle->setProperty("mnTitle", true);
    lblPageSubtitle = new QLabel(
        tr("Run 4,200 KRISTA Masternodes to secure the network and earn automatic block rewards."),
        mnPageRoot);
    GUIUtil::setRichToolTip(lblPageSubtitle, tr("<qt><b>Deterministic Masternodes (KTDIP3 v2):</b> 4,200 KRISTA collateral stays in your wallet.<br/><b>Model D Rewards:</b> Up to 35% Signer-Only LLMQ Quorum (ramps up M/25 for M &lt; 25) • 10% Passive MN Queue • PoBLS Coordinator (3% PoS).</qt>"));
    lblPageSubtitle->setProperty("mnSubtitle", true);
    lblPageSubtitle->setWordWrap(false);
    lblPageSubtitle->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    titleCol->addWidget(lblPageTitle);
    titleCol->addWidget(lblPageSubtitle);

    QHBoxLayout* headerActions = new QHBoxLayout();
    headerActions->setContentsMargins(0, 0, 0, 0);
    headerActions->setSpacing(8);

    btnOpenActiveMNConf = new QPushButton(tr("activemasternode.conf (Hot)"), mnPageRoot);
    btnOpenActiveMNConf->setObjectName(QStringLiteral("btnOpenActiveMNConf"));
    btnOpenActiveMNConf->setCursor(Qt::PointingHandCursor);
    btnOpenActiveMNConf->setFocusPolicy(Qt::TabFocus);
    btnOpenActiveMNConf->setFixedHeight(34);
    btnOpenActiveMNConf->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    btnOpenActiveMNConf->setProperty("mnSecondary", true);
    btnOpenActiveMNConf->setToolTip(tr("Open or initialize activemasternode.conf for single-IP multi-Masternode operation"));
    connect(btnOpenActiveMNConf, &QPushButton::clicked, [this]() {
        if (!GUIUtil::openActiveMNConfigfile()) {
            inform(tr("Unable to open activemasternode.conf."));
        }
    });

    btnRefreshMNs = new QPushButton(QString::fromUtf8("\xE2\x86\xBB ") + tr("Refresh"), mnPageRoot);
    btnRefreshMNs->setObjectName(QStringLiteral("btnRefreshMNs"));
    btnRefreshMNs->setCursor(Qt::PointingHandCursor);
    btnRefreshMNs->setFocusPolicy(Qt::TabFocus);
    btnRefreshMNs->setFixedHeight(34);
    btnRefreshMNs->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    btnRefreshMNs->setProperty("mnSecondary", true);
    btnRefreshMNs->setToolTip(tr("Refresh Masternode list and on-chain status now"));
    connect(btnRefreshMNs, &QPushButton::clicked, [this]() {
        if (mnModel) {
            mnModel->updateMNList();
            updateListState();
        }
    });

    headerActions->addWidget(btnOpenActiveMNConf);
    headerActions->addWidget(btnRefreshMNs);

    headerRow->addLayout(titleCol);
    headerRow->addStretch(1);
    headerRow->addLayout(headerActions);
    pageLayout->addLayout(headerRow);

    /* 2. Full-Width 4-Card KPI Summary Strip */
    QHBoxLayout* kpiRow = new QHBoxLayout();
    kpiRow->setContentsMargins(0, 0, 0, 0);
    kpiRow->setSpacing(12);

    auto makeKpiCard = [this](const QString& title, QLabel*& valOut, QLabel*& subOut) -> QFrame* {
        QFrame* card = new QFrame(mnPageRoot);
        card->setProperty("mnKpiCard", true);
        card->setAttribute(Qt::WA_StyledBackground, true);
        card->setMinimumWidth(0);

        QVBoxLayout* cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(16, 12, 16, 12);
        cardLayout->setSpacing(3);

        QLabel* lblKey = new QLabel(title, card);
        lblKey->setProperty("mnKpiKey", true);
        lblKey->setMinimumWidth(0);

        valOut = new QLabel(QStringLiteral("0"), card);
        valOut->setProperty("mnKpiVal", true);
        valOut->setMinimumWidth(0);

        subOut = new QLabel(QStringLiteral("--"), card);
        subOut->setProperty("mnKpiSub", true);
        subOut->setMinimumWidth(0);

        cardLayout->addWidget(lblKey);
        cardLayout->addWidget(valOut);
        cardLayout->addWidget(subOut);
        return card;
    };

    QFrame* kpiTotal = makeKpiCard(tr("Total Masternodes"), lblKpiTotalVal, lblKpiTotalSub);
    QFrame* kpiEnabled = makeKpiCard(tr("Active / Enabled"), lblKpiEnabledVal, lblKpiEnabledSub);
    lblKpiEnabledVal->setProperty("mnKpiAccent", "blue");
    QFrame* kpiInactive = makeKpiCard(tr("Inactive / Attention"), lblKpiInactiveVal, lblKpiInactiveSub);
    lblKpiInactiveVal->setProperty("mnKpiAlert", "false");
    QFrame* kpiLocked = makeKpiCard(tr("Locked Collateral"), lblKpiLockedVal, lblKpiLockedSub);

    kpiRow->addWidget(kpiTotal, 1);
    kpiRow->addWidget(kpiEnabled, 1);
    kpiRow->addWidget(kpiInactive, 1);
    kpiRow->addWidget(kpiLocked, 1);
    pageLayout->addLayout(kpiRow);

    /* 3. Main Rounded Table Card */
    QFrame* tableCard = new QFrame(mnPageRoot);
    tableCard->setObjectName("mnTableCard");
    tableCard->setProperty("mnCard", true);
    tableCard->setAttribute(Qt::WA_StyledBackground, true);

    QVBoxLayout* cardLayout = new QVBoxLayout(tableCard);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);

    /* Card Top Toolbar: Title + Count Pill + Scope Switcher (left) | Search + Status Filter (right) */
    QWidget* toolbarWrap = new QWidget(tableCard);
    toolbarWrap->setObjectName("mnToolbarWrap");
    QHBoxLayout* toolbarLayout = new QHBoxLayout(toolbarWrap);
    toolbarLayout->setContentsMargins(18, 13, 18, 13);
    toolbarLayout->setSpacing(10);

    lblListSectionTitle = new QLabel(tr("Masternode List"), toolbarWrap);
    lblListSectionTitle->setProperty("mnSectionTitle", true);

    lblShownCount = new QLabel(tr("0 shown"), toolbarWrap);
    lblShownCount->setProperty("mnCountPill", true);

    btnScopeMine = new QPushButton(tr("My Masternodes"), toolbarWrap);
    btnScopeMine->setObjectName(QStringLiteral("btnScopeMine"));
    btnScopeMine->setCheckable(true);
    btnScopeMine->setChecked(true);
    btnScopeMine->setCursor(Qt::PointingHandCursor);
    btnScopeMine->setFocusPolicy(Qt::TabFocus);
    btnScopeMine->setFixedHeight(32);
    btnScopeMine->setProperty("mnScopePill", true);

    btnScopeAll = new QPushButton(tr("All Network"), toolbarWrap);
    btnScopeAll->setObjectName(QStringLiteral("btnScopeAll"));
    btnScopeAll->setCheckable(true);
    btnScopeAll->setChecked(false);
    btnScopeAll->setCursor(Qt::PointingHandCursor);
    btnScopeAll->setFocusPolicy(Qt::TabFocus);
    btnScopeAll->setFixedHeight(32);
    btnScopeAll->setProperty("mnScopePill", true);

    btnScopeShared = new QPushButton(tr("Shared"), toolbarWrap);
    btnScopeShared->setObjectName(QStringLiteral("btnScopeShared"));
    btnScopeShared->setCheckable(true);
    btnScopeShared->setChecked(false);
    btnScopeShared->setCursor(Qt::PointingHandCursor);
    btnScopeShared->setFocusPolicy(Qt::TabFocus);
    btnScopeShared->setFixedHeight(32);
    btnScopeShared->setProperty("mnScopePill", true);

    lineEditSearchMN = new QLineEdit(toolbarWrap);
    lineEditSearchMN->setPlaceholderText(tr("Search alias, IP, or TxID..."));
    lineEditSearchMN->setClearButtonEnabled(true);
    lineEditSearchMN->setMinimumWidth(220);
    lineEditSearchMN->setMaximumWidth(320);
    lineEditSearchMN->setFixedHeight(34);
    lineEditSearchMN->setProperty("mnInput", true);
    styleLineEditClearButton(lineEditSearchMN);

    comboStatusFilter = new QComboBox(toolbarWrap);
    comboStatusFilter->addItem(tr("All Status"));
    comboStatusFilter->addItem(tr("Enabled Only"));
    comboStatusFilter->addItem(tr("Inactive / Missing"));
    comboStatusFilter->setView(new QListView(comboStatusFilter));
    comboStatusFilter->setCursor(Qt::PointingHandCursor);
    comboStatusFilter->setFixedHeight(34);
    comboStatusFilter->setMinimumWidth(160);
    comboStatusFilter->setProperty("mnCombo", true);

    connect(btnScopeMine, &QPushButton::clicked, this, [this]() { setScopeMode(0); });
    connect(btnScopeAll, &QPushButton::clicked, this, [this]() { setScopeMode(1); });
    connect(btnScopeShared, &QPushButton::clicked, this, [this]() { setScopeMode(2); });
    connect(lineEditSearchMN, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (proxyModel) proxyModel->setSearchText(text);
        updateListState();
    });
    connect(comboStatusFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (proxyModel) proxyModel->setStatusFilter(idx);
        updateListState();
    });

    toolbarLayout->addWidget(lblListSectionTitle);
    toolbarLayout->addWidget(lblShownCount);
    toolbarLayout->addSpacing(4);
    toolbarLayout->addWidget(btnScopeMine);
    toolbarLayout->addWidget(btnScopeAll);
    toolbarLayout->addWidget(btnScopeShared);
    toolbarLayout->addStretch(1);
    toolbarLayout->addWidget(lineEditSearchMN);
    toolbarLayout->addWidget(comboStatusFilter);
    cardLayout->addWidget(toolbarWrap);

    auto makeDivider = [tableCard]() -> QFrame* {
        QFrame* div = new QFrame(tableCard);
        div->setProperty("mnDivider", true);
        div->setFrameShape(QFrame::NoFrame);
        div->setFixedHeight(1);
        return div;
    };

    cardLayout->addWidget(makeDivider());

    /* Reparent and align Table Header Frame with MNRow columns */
    ui->headerFrame->setParent(tableCard);
    ui->headerFrame->setStyleSheet(QString());
    ui->headerFrame->setFixedHeight(36);
    ui->headerLayout->setContentsMargins(18, 0, 18, 0);
    ui->headerLayout->setSpacing(12);
    ui->headerLayout->setStretch(0, 2);
    ui->headerLayout->setStretch(1, 2);
    ui->headerLayout->setStretch(2, 2);
    ui->headerLayout->setStretch(3, 0);
    ui->headerLayout->setStretch(4, 0);
    ui->headerLayout->setStretch(5, 0);

    ui->labelHeaderAlias->setMinimumWidth(105);
    ui->labelHeaderAlias->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    ui->labelHeaderAddress->setMinimumWidth(145);
    ui->labelHeaderAddress->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    ui->labelHeaderTxId->setMinimumWidth(155);
    ui->labelHeaderTxId->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    ui->labelHeaderPaidPose->setFixedWidth(148);
    ui->labelHeaderPaidPose->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    ui->labelHeaderStatus->setFixedWidth(182);
    ui->labelHeaderStatus->setAlignment(Qt::AlignCenter);
    ui->labelHeaderActions->setFixedWidth(216);
    ui->labelHeaderActions->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    ui->labelHeaderAlias->setProperty("mnColHeader", true);
    ui->labelHeaderAddress->setProperty("mnColHeader", true);
    ui->labelHeaderTxId->setProperty("mnColHeader", true);
    ui->labelHeaderPaidPose->setProperty("mnColHeader", true);
    ui->labelHeaderStatus->setProperty("mnColHeader", true);
    ui->labelHeaderActions->setProperty("mnColHeader", true);
    cardLayout->addWidget(ui->headerFrame);

    /* Reparent Masternode List View + Filtered Empty + No-Data Empty State */
    ui->listMn->setParent(tableCard);
    ui->listMn->setProperty("cssClass", QVariant());
    if (ui->listMn->viewport()) {
        ui->listMn->viewport()->setObjectName("mnListViewport");
    }
    ui->listMn->setFrameShape(QFrame::NoFrame);
    ui->listMn->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    ui->listMn->setItemDelegate(delegate);
    ui->listMn->setIconSize(QSize(DECORATION_SIZE, DECORATION_SIZE));
    ui->listMn->setMinimumHeight(NUM_ITEMS * (DECORATION_SIZE + 2));
    ui->listMn->setAttribute(Qt::WA_MacShowFocusRect, false);
    ui->listMn->setSelectionBehavior(QAbstractItemView::SelectRows);
    cardLayout->addWidget(ui->listMn, 1);

    lblFilteredEmpty = new QLabel(tr("No masternodes match the current filter."), tableCard);
    lblFilteredEmpty->setAlignment(Qt::AlignCenter);
    lblFilteredEmpty->setProperty("mnEmptyHint", true);
    lblFilteredEmpty->setVisible(false);
    cardLayout->addWidget(lblFilteredEmpty, 1);

    ui->emptyContainer->setParent(tableCard);
    ui->emptyContainer->setVisible(false);
    setCssProperty(ui->pushImgEmpty, "img-empty-master");
    setCssProperty(ui->labelEmpty, "text-empty");
    cardLayout->addWidget(ui->emptyContainer, 1);

    sharedOffersWidget = new SharedMNOffersWidget(walletModel, tableCard);
    sharedOffersWidget->setObjectName(QStringLiteral("sharedOffersWidget"));
    sharedOffersWidget->setVisible(false);
    cardLayout->addWidget(sharedOffersWidget, 1);
    connect(sharedOffersWidget, &SharedMNOffersWidget::requestCreateSharedMN, this, &MasterNodesWidget::onCreateSharedMNClicked);
    connect(sharedOffersWidget, &SharedMNOffersWidget::requestResumeSession, this, [this](const QString& sessionId) {
        openSharedMNWizard([sessionId](SharedMNWizardDialog* dlg) {
            dlg->loadSavedSession(sessionId);
        });
    });
    connect(sharedOffersWidget, &SharedMNOffersWidget::requestJoinOffer, this, [this](const UniValue& offerJson, const QString& offerPackage) {
        openSharedMNWizard([offerJson, offerPackage](SharedMNWizardDialog* dlg) {
            dlg->prefillFromOffer(offerJson, offerPackage);
        });
    });
    connect(sharedOffersWidget, &SharedMNOffersWidget::requestManageActiveSharedMN,
            this, [this](const QString& proTxHash, const QString& colTxid, int colVout, int targetStageInt) {
        openSharedMNWizard([proTxHash, colTxid, colVout, targetStageInt](SharedMNWizardDialog* dlg) {
            dlg->openForActiveSharedMn(proTxHash, colTxid, colVout, static_cast<SharedMNStage>(targetStageInt));
        });
    });
    connect(sharedOffersWidget, &SharedMNOffersWidget::countsUpdated, this, [this](int activeCount, int offersCount) {
        if (btnScopeShared) {
            btnScopeShared->setText(tr("Shared (%1)").arg(activeCount + offersCount + sharedOffersWidget->incomingJoinRequestsCount()));
        }
    });
    connect(sharedOffersWidget, &SharedMNOffersWidget::incomingRequestsCountUpdated, this, [this](int incomingCount) {
        if (btnScopeShared && sharedOffersWidget) {
            const int total = sharedOffersWidget->activeSharedRowCount() + sharedOffersWidget->openOffersRowCount() + incomingCount;
            btnScopeShared->setText(tr("Shared (%1)").arg(total));
        }
    });

    cardLayout->addWidget(makeDivider());

    /* Card Footer Action Bar: KTDIP3 Hot Node Note (left) + Primary/Secondary Actions (right) */
    QWidget* footerWrap = new QWidget(tableCard);
    footerWrap->setObjectName("mnFooterWrap");
    QHBoxLayout* footerLayout = new QHBoxLayout(footerWrap);
    footerLayout->setContentsMargins(18, 12, 18, 12);
    footerLayout->setSpacing(12);

    lblRule8Note = new QLabel(
        tr("Remote Server Tip: Multiple Masternodes can share one VPS IP via activemasternode.conf — your 4,200 KRISTA collateral stays safely in this wallet."),
        footerWrap);
    lblRule8Note->setToolTip(tr("Hot Node format in activemasternode.conf: '<alias> <privkey> <bls_privkey_hex>' (never put masternodeprivkey= in kristatech.conf)."));
    lblRule8Note->setProperty("mnRuleNote", true);
    lblRule8Note->setWordWrap(true);

    ui->pushButtonStartMissing->setParent(footerWrap);
    ui->pushButtonStartAll->setParent(footerWrap);
    ui->pushButtonSave->setParent(footerWrap);

    ui->pushButtonStartMissing->setProperty("cssClass", QVariant());
    ui->pushButtonStartAll->setProperty("cssClass", QVariant());
    ui->pushButtonSave->setProperty("cssClass", QVariant());

    ui->pushButtonStartMissing->setText(tr("Start Inactive"));
    ui->pushButtonStartAll->setText(tr("Start All"));
    ui->pushButtonSave->setText(QStringLiteral("+ ") + tr("Create Masternode Controller"));

    ui->pushButtonStartMissing->setProperty("mnSecondary", true);
    ui->pushButtonStartAll->setProperty("mnSecondary", true);
    ui->pushButtonSave->setProperty("mnPrimary", true);

    ui->pushButtonStartMissing->setMinimumSize(0, 36);
    ui->pushButtonStartMissing->setMaximumSize(16777215, 36);
    ui->pushButtonStartMissing->setCursor(Qt::PointingHandCursor);
    ui->pushButtonStartMissing->setFocusPolicy(Qt::TabFocus);

    ui->pushButtonStartAll->setMinimumSize(0, 36);
    ui->pushButtonStartAll->setMaximumSize(16777215, 36);
    ui->pushButtonStartAll->setCursor(Qt::PointingHandCursor);
    ui->pushButtonStartAll->setFocusPolicy(Qt::TabFocus);

    ui->pushButtonSave->setMinimumSize(0, 36);
    ui->pushButtonSave->setMaximumSize(16777215, 36);
    ui->pushButtonSave->setCursor(Qt::PointingHandCursor);
    ui->pushButtonSave->setFocusPolicy(Qt::TabFocus);

    btnCreateSharedMN = new QPushButton(QStringLiteral("+ ") + tr("Create / Join Shared MN"), footerWrap);
    btnCreateSharedMN->setObjectName(QStringLiteral("btnCreateSharedMN"));
    btnCreateSharedMN->setProperty("mnSecondary", true);
    btnCreateSharedMN->setMinimumSize(0, 36);
    btnCreateSharedMN->setMaximumSize(16777215, 36);
    btnCreateSharedMN->setCursor(Qt::PointingHandCursor);
    btnCreateSharedMN->setFocusPolicy(Qt::TabFocus);

    updateStyle(ui->pushButtonStartMissing);
    updateStyle(ui->pushButtonStartAll);
    updateStyle(btnCreateSharedMN);
    updateStyle(ui->pushButtonSave);

    footerLayout->addWidget(lblRule8Note, 1);
    footerLayout->addWidget(ui->pushButtonStartMissing);
    footerLayout->addWidget(ui->pushButtonStartAll);
    footerLayout->addWidget(btnCreateSharedMN);
    footerLayout->addWidget(ui->pushButtonSave);
    cardLayout->addWidget(footerWrap);

    pageLayout->addWidget(tableCard, 1);

    connect(ui->pushButtonSave, &QPushButton::clicked, this, &MasterNodesWidget::onCreateMNClicked);
    connect(btnCreateSharedMN, &QPushButton::clicked, this, &MasterNodesWidget::onCreateSharedMNClicked);
    connect(ui->pushButtonStartAll, &QPushButton::clicked, [this]() {
        onStartAllClicked(REQUEST_START_ALL);
    });
    connect(ui->pushButtonStartMissing, &QPushButton::clicked, [this]() {
        onStartAllClicked(REQUEST_START_MISSING);
    });
    connect(ui->listMn, &QListView::clicked, this, &MasterNodesWidget::onMNClicked);

    applyModernTheme(isLightTheme());
}

void MasterNodesWidget::showEvent(QShowEvent *event)
{
    if (mnModel) {
        mnModel->updateMNList();
        updateListState();
    }
    if (currentScopeMode == 2 && sharedOffersWidget) {
        sharedOffersWidget->refreshAll();
    }
    if (!timer) {
        timer = new QTimer(this);
        connect(timer, &QTimer::timeout, [this]() {
            if (!isLoading.load() && mnModel) {
                mnModel->updateMNList();
                updateListState();
            }
            if (!isLoading.load() && currentScopeMode == 2 && sharedOffersWidget) {
                sharedOffersWidget->refreshAll();
            }
        });
    }
    timer->start(30000);
}

void MasterNodesWidget::hideEvent(QHideEvent *event)
{
    if (timer) timer->stop();
}

void MasterNodesWidget::loadWalletModel()
{
    if (walletModel) {
        if (mnModel) mnModel->updateMNList();
        ui->listMn->setModel(proxyModel ? static_cast<QAbstractItemModel*>(proxyModel) : static_cast<QAbstractItemModel*>(mnModel));
        ui->listMn->setModelColumn(AddressTableModel::Label);
        if (sharedOffersWidget) {
            sharedOffersWidget->setWalletModel(walletModel);
            sharedOffersWidget->refreshAll();
        }
        updateListState();
    }
}

void MasterNodesWidget::setScopeMode(int mode)
{
    currentScopeMode = (mode == 2) ? 2 : ((mode == 1) ? 1 : 0);
    if (btnScopeMine) btnScopeMine->setChecked(currentScopeMode == 0);
    if (btnScopeAll) btnScopeAll->setChecked(currentScopeMode == 1);
    if (btnScopeShared) btnScopeShared->setChecked(currentScopeMode == 2);
    if (proxyModel && currentScopeMode != 2) proxyModel->setScopeFilter(currentScopeMode);
    if (currentScopeMode == 2 && sharedOffersWidget) {
        sharedOffersWidget->refreshAll();
    }
    updateListState();
}

void MasterNodesWidget::updateSummaryChips()
{
    if (!mnModel || !lblKpiTotalVal || !lblKpiEnabledVal || !lblKpiInactiveVal || !lblKpiLockedVal)
        return;

    const bool onlyMine = (currentScopeMode == 0);
    int mineTotal = 0;
    int netTotal = 0;
    int scopeTotal = 0;
    int scopeEnabled = 0;
    int scopeCollateralCount = 0;
    const int totalRows = mnModel->rowCount();

    for (int r = 0; r < totalRows; ++r) {
        const QModelIndex aliasIdx = mnModel->index(r, MNModel::ALIAS, QModelIndex());
        const QString alias = aliasIdx.data(Qt::DisplayRole).toString();
        const bool isMine = mnModel->isMNWalletOwned(alias);
        const bool isOnChain = mnModel->isMNOnChainDip3(alias);
        if (isMine) mineTotal++;
        if (isOnChain) netTotal++;
        if (onlyMine ? !isMine : !isOnChain) continue;

        scopeTotal++;
        const QString status = mnModel->index(r, MNModel::STATUS, QModelIndex()).data(Qt::DisplayRole).toString();
        if (status == "ENABLED" || status == "PRE_ENABLED") {
            scopeEnabled++;
        }
        if (isOnChain || aliasIdx.data(Qt::UserRole + 13).toInt() >= 0) {
            scopeCollateralCount++;
        }
    }

    const int scopeInactive = scopeTotal - scopeEnabled;
    const int visibleRows = proxyModel ? proxyModel->rowCount() : scopeTotal;

    const int curHeight = []() {
        LOCK(cs_main);
        return chainActive.Height();
    }();
    const CAmount perMnCollateral = CMasternode::GetMasternodeNodeCollateral(curHeight);
    const CAmount totalLocked = static_cast<CAmount>(scopeCollateralCount) * perMnCollateral;
    const QLocale loc;

    if (btnScopeMine) btnScopeMine->setText(tr("My Masternodes (%1)").arg(mineTotal));
    if (btnScopeAll) btnScopeAll->setText(tr("All Network (%1)").arg(netTotal));
    if (lblShownCount) lblShownCount->setText(tr("%1 shown").arg(visibleRows));

    lblKpiTotalVal->setText(loc.toString(scopeTotal));
    if (lblKpiTotalSub) {
        lblKpiTotalSub->setText(onlyMine
            ? tr("All network: %1").arg(loc.toString(netTotal))
            : tr("Wallet owned: %1").arg(loc.toString(mineTotal)));
    }

    lblKpiEnabledVal->setText(loc.toString(scopeEnabled));
    if (lblKpiEnabledSub) {
        lblKpiEnabledSub->setText(tr("ENABLED / PRE_ENABLED"));
    }

    lblKpiInactiveVal->setText(loc.toString(scopeInactive));
    const QString alertVal = (scopeInactive > 0) ? QStringLiteral("true") : QStringLiteral("false");
    if (lblKpiInactiveVal->property("mnKpiAlert").toString() != alertVal) {
        lblKpiInactiveVal->setProperty("mnKpiAlert", alertVal);
        updateStyle(lblKpiInactiveVal);
    }
    if (lblKpiInactiveSub) {
        lblKpiInactiveSub->setText(scopeInactive > 0
            ? tr("Needs attention / start")
            : tr("All nodes healthy"));
    }

    lblKpiLockedVal->setText(QString("%1 %2")
        .arg(loc.toString(static_cast<qlonglong>(totalLocked / COIN)))
        .arg(QString::fromStdString(CURRENCY_UNIT)));
    if (lblKpiLockedSub) {
        lblKpiLockedSub->setText(tr("%1 %2 / node")
            .arg(loc.toString(static_cast<qlonglong>(perMnCollateral / COIN)))
            .arg(QString::fromStdString(CURRENCY_UNIT)));
    }
}

void MasterNodesWidget::updateListState()
{
    updateSummaryChips();
    const int totalSourceRows = mnModel ? mnModel->rowCount() : 0;
    const int visibleRows = proxyModel ? proxyModel->rowCount() : totalSourceRows;
    const bool onlyMine = (currentScopeMode == 0);
    int mineTotal = 0;
    int netTotal = 0;
    if (mnModel) {
        for (int r = 0; r < totalSourceRows; ++r) {
            const QString alias = mnModel->index(r, MNModel::ALIAS, QModelIndex()).data(Qt::DisplayRole).toString();
            if (mnModel->isMNWalletOwned(alias)) {
                mineTotal++;
            }
            if (mnModel->isMNOnChainDip3(alias)) {
                netTotal++;
            }
        }
    }
    const int scopeTotalRows = onlyMine ? mineTotal : netTotal;
    const bool hasScopeRows = scopeTotalRows > 0;
    const bool hasVisible = visibleRows > 0;
    const bool isSharedTab = (currentScopeMode == 2);

    if (sharedOffersWidget) sharedOffersWidget->setVisible(isSharedTab);
    if (lineEditSearchMN) lineEditSearchMN->setVisible(!isSharedTab);
    if (comboStatusFilter) comboStatusFilter->setVisible(!isSharedTab);
    if (lblShownCount) lblShownCount->setVisible(!isSharedTab);
    if (lblListSectionTitle) {
        lblListSectionTitle->setText(isSharedTab ? tr("Shared Masternodes & Open Offers") : tr("Masternode List"));
    }

    ui->headerFrame->setVisible(!isSharedTab && hasScopeRows);
    ui->listMn->setVisible(!isSharedTab && hasScopeRows && hasVisible);
    if (lblFilteredEmpty) {
        lblFilteredEmpty->setVisible(!isSharedTab && hasScopeRows && !hasVisible);
    }
    ui->emptyContainer->setVisible(!isSharedTab && !hasScopeRows);
    ui->pushButtonStartAll->setVisible(mineTotal > 0);
    ui->pushButtonStartMissing->setVisible(mineTotal > 0);

    int metaCount = 0;
    int unregisteredMetaCount = 0;
    int inactiveLocalCount = 0;
    if (mnModel && walletModel) {
        for (const CMasternodeWalletRecord& rec : walletModel->getAllMasternodeMeta()) {
            const QString alias = QString::fromStdString(rec.strAlias);
            metaCount++;
            if (!mnModel->isMNOnChainDip3(alias)) {
                unregisteredMetaCount++;
            }
            try {
                if (mnModel->isMNInactive(alias)) {
                    inactiveLocalCount++;
                }
            } catch (...) {
            }
        }
    }
    if (ui->pushButtonStartMissing) {
        const bool canStartInactive = (inactiveLocalCount > 0);
        ui->pushButtonStartMissing->setEnabled(canStartInactive);
        ui->pushButtonStartMissing->setToolTip(canStartInactive
            ? tr("Register/start %1 inactive wallet-managed Masternode(s)").arg(inactiveLocalCount)
            : (metaCount == 0
                ? tr("No wallet-managed Masternodes to start")
                : tr("All wallet-managed Masternodes are already active")));
    }
    if (ui->pushButtonStartAll) {
        const bool canStartAll = (metaCount > 0) && (unregisteredMetaCount > 0 || inactiveLocalCount > 0);
        ui->pushButtonStartAll->setEnabled(canStartAll);
        ui->pushButtonStartAll->setToolTip(canStartAll
            ? tr("Register/start all wallet-managed Masternodes stored in wallet.dat")
            : (metaCount == 0
                ? tr("No wallet-managed Masternodes to start")
                : tr("All wallet-managed KTDIP3 Masternodes are already active on-chain")));
    }
}

void MasterNodesWidget::onMNClicked(const QModelIndex &index)
{
    if (!index.isValid()) return;
    const QRect rect = ui->listMn->visualRect(index);
    const QPoint localClickPos = ui->listMn->mapFromGlobal(QCursor::pos()) - rect.topLeft();
    handleMNRowClick(index, localClickPos);
}

void MasterNodesWidget::handleMNRowClick(const QModelIndex& index, const QPoint& localClickPos)
{
    if (!index.isValid()) return;

    QPointer<MasterNodesWidget> self(this);
    // Keep a persistent handle and alias because triggered actions can reset MNModel
    QPersistentModelIndex persistentIndex(index);
    const QString clickedAlias = index.data(Qt::DisplayRole).toString();

    ui->listMn->setCurrentIndex(index);
    if (!self || !persistentIndex.isValid()) return;

    const QRect rect = ui->listMn->visualRect(persistentIndex);
    this->index = persistentIndex;

    // Calculate geometries by updating a mock row widget layout
    QWidget* rowWidget = delegate->getRowFactory()->createHolder(persistentIndex.row());
    delegate->getRowFactory()->init(rowWidget, persistentIndex, false, false);
    rowWidget->setGeometry(rect);
    rowWidget->resize(rect.width(), rect.height());
    if (rowWidget->layout()) {
        rowWidget->layout()->activate();
    }
    if (QWidget* frame2 = rowWidget->findChild<QWidget*>("frame_2")) {
        if (frame2->layout()) frame2->layout()->activate();
    }
    if (QWidget* actionsWrap = rowWidget->findChild<QWidget*>("actionsContainer")) {
        if (actionsWrap->layout()) actionsWrap->layout()->activate();
    }

    auto isBtnHit = [rowWidget, localClickPos](QPushButton* btn) {
        if (!btn || btn->isHidden()) return false;
        return QRect(btn->mapTo(rowWidget, QPoint(0, 0)), btn->size()).contains(localClickPos);
    };

    QPushButton* btnInfo = rowWidget->findChild<QPushButton*>("pushButtonInfo");
    QPushButton* btnStart = rowWidget->findChild<QPushButton*>("pushButtonStart");
    QPushButton* btnDelete = rowWidget->findChild<QPushButton*>("pushButtonDelete");

    if (isBtnHit(btnInfo)) {
        onInfoMNClicked();
    } else if (isBtnHit(btnStart)) {
        onEditMNClicked();
    } else if (isBtnHit(btnDelete)) {
        onDeleteMNClicked();
    }

    if (!self) return;

    // Re-resolve a fresh valid index if MNModel::updateMNList() reset the proxy mappings
    QModelIndex targetIndex;
    QAbstractItemModel* viewModel = ui->listMn->model();
    if (persistentIndex.isValid() && persistentIndex.model() == viewModel) {
        targetIndex = persistentIndex;
    } else if (!clickedAlias.isEmpty() && viewModel) {
        const int rowCount = viewModel->rowCount();
        for (int r = 0; r < rowCount; ++r) {
            const QModelIndex candidate = viewModel->index(r, MNModel::ALIAS);
            if (candidate.data(Qt::DisplayRole).toString() == clickedAlias) {
                targetIndex = candidate;
                break;
            }
        }
    }

    if (targetIndex.isValid()) {
        ui->listMn->scrollTo(targetIndex);
    }
    ui->listMn->clearSelection();
    if (ui->listMn->isVisible()) {
        ui->listMn->setFocus();
    }
}

bool MasterNodesWidget::checkMNsNetwork()
{
    bool isTierTwoSync = mnModel->isMNsNetworkSynced();
    if (!isTierTwoSync) inform(tr("Please wait until the node is fully synced"));
    return isTierTwoSync;
}

namespace {

struct ScopedQtBlsReset {
    CBLSSecretKey& key;
    explicit ScopedQtBlsReset(CBLSSecretKey& k) : key(k) {}
    ~ScopedQtBlsReset() { key.Reset(); }
};

class ReviveMNDialog : public QDialog
{
public:
    ReviveMNDialog(const QString& alias,
                   const QString& proTxHash,
                   const QString& currentService,
                   int banHeight,
                   int posePenalty,
                   const CBLSPubKey& expectedOpPubKey,
                   bool hasLocalOpKeyHint,
                   bool light,
                   QWidget* parent = nullptr)
        : QDialog(parent),
          m_expectedOpPubKey(expectedOpPubKey),
          m_hasLocalOpKeyHint(hasLocalOpKeyHint),
          m_light(light)
    {
        setWindowTitle(QObject::tr("Revive Masternode"));
        setModal(true);
        setFixedWidth(600);

        QVBoxLayout* outerLayout = new QVBoxLayout(this);
        outerLayout->setContentsMargins(0, 0, 0, 0);

        QFrame* card = new QFrame(this);
        card->setObjectName(QStringLiteral("reviveMnCard"));
        const QString cardBg     = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#131B2E");
        const QString cardBorder = light ? QStringLiteral("#CBD5E1") : QStringLiteral("#2A3C61");
        const QString subBg      = light ? QStringLiteral("#F8FAFC") : QStringLiteral("#0F172A");
        const QString subBorder  = light ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E2D4A");
        const QString textMain   = light ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
        const QString textMuted  = light ? QStringLiteral("#475569") : QStringLiteral("#94A3B8");
        const QString inputBg    = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0B1120");
        const QString inputBdr   = light ? QStringLiteral("#CBD5E1") : QStringLiteral("#334155");
        const QString accentCta  = light ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0");

        card->setStyleSheet(QString(
            "QFrame#reviveMnCard { background-color: %1; border: 1px solid %2; border-radius: 14px; }"
            "QLabel { background: transparent; border: none; color: %3; }"
            "QCheckBox { background: transparent; border: none; color: %3; font-size: 12px; spacing: 8px; }"
            "QCheckBox::indicator { width: 16px; height: 16px; border-radius: 4px; border: 1px solid %4; background: %5; }"
            "QCheckBox::indicator:checked { background: %6; border-color: %6; }"
            "QLineEdit { background-color: %5; color: %3; border: 1px solid %4; border-radius: 8px; padding: 8px 10px; font-size: 12px; }"
            "QLineEdit:focus { border-color: #7695CD; }"
        ).arg(cardBg, cardBorder, textMain, inputBdr, inputBg, accentCta));
        outerLayout->addWidget(card);

        QVBoxLayout* body = new QVBoxLayout(card);
        body->setContentsMargins(24, 20, 24, 20);
        body->setSpacing(12);

        // Header
        QHBoxLayout* headerRow = new QHBoxLayout();
        headerRow->setSpacing(8);
        QLabel* lblTitle = new QLabel(QObject::tr("Revive PoSe-Banned Masternode \u2014 %1").arg(alias), card);
        lblTitle->setStyleSheet(QString("background: transparent; border: none; font-size: 16px; font-weight: 700; color: %1;").arg(textMain));
        QPushButton* btnClose = new QPushButton(QStringLiteral("\u00D7"), card);
        btnClose->setFixedSize(28, 28);
        btnClose->setCursor(Qt::PointingHandCursor);
        btnClose->setFocusPolicy(Qt::TabFocus);
        btnClose->setStyleSheet(QString(
            "QPushButton { background: transparent; border: none; border-radius: 6px; font-size: 18px; font-weight: 600; color: %1; }"
            "QPushButton:hover { background-color: %2; color: %3; }"
        ).arg(textMuted, light ? QStringLiteral("#F1F5F9") : QStringLiteral("#1E293B"), textMain));
        connect(btnClose, &QPushButton::clicked, this, &QDialog::reject);
        headerRow->addWidget(lblTitle, 1);
        headerRow->addWidget(btnClose, 0);
        body->addLayout(headerRow);

        // Summary card
        QFrame* summaryFrame = new QFrame(card);
        summaryFrame->setObjectName(QStringLiteral("reviveSummaryFrame"));
        summaryFrame->setStyleSheet(QString("QFrame#reviveSummaryFrame { background-color: %1; border: 1px solid %2; border-radius: 10px; }").arg(subBg, subBorder));
        QHBoxLayout* summaryLay = new QHBoxLayout(summaryFrame);
        summaryLay->setContentsMargins(12, 10, 12, 10);
        summaryLay->setSpacing(10);

        const QLocale loc;
        const QString elidedProTx = proTxHash.length() > 16
            ? (proTxHash.left(8) + QStringLiteral("...") + proTxHash.right(8))
            : proTxHash;
        QLabel* lblMeta = new QLabel(
            QObject::tr("ProTx: %1 \u2022 Banned at #%2 (PoSe %3)")
                .arg(elidedProTx, (banHeight >= 0 ? loc.toString(banHeight) : QStringLiteral("—")), loc.toString(posePenalty)),
            summaryFrame);
        lblMeta->setToolTip(proTxHash);
        lblMeta->setWordWrap(true);
        lblMeta->setStyleSheet(QString("background: transparent; border: none; font-size: 12px; color: %1;").arg(textMuted));

        QLabel* lblReadyPill = new QLabel(QObject::tr("Cooldown Cleared"), summaryFrame);
        lblReadyPill->setObjectName(QStringLiteral("reviveReadyPill"));
        lblReadyPill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        lblReadyPill->setStyleSheet(QString(
            "color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 10px; padding: 3px 10px; font-size: 11px; font-weight: 600;"
        ).arg(light ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE"),
              light ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A"),
              light ? QStringLiteral("#B8CBE8") : QStringLiteral("#4A679E")));
        summaryLay->addWidget(lblMeta, 1);
        summaryLay->addWidget(lblReadyPill, 0);
        body->addWidget(summaryFrame);

        // VPS Pre-Flight Checklist Box
        QFrame* warnFrame = new QFrame(card);
        warnFrame->setObjectName(QStringLiteral("reviveWarnFrame"));
        warnFrame->setStyleSheet(QString(
            "QFrame#reviveWarnFrame { background-color: %1; border: 1px solid %2; border-left: 3px solid %3; border-radius: 8px; }"
        ).arg(light ? QStringLiteral("#EEF3FA") : QStringLiteral("#182642"),
              light ? QStringLiteral("#B8CBE8") : QStringLiteral("#2E4775"),
              light ? QStringLiteral("#5576B2") : QStringLiteral("#7695CD")));
        QVBoxLayout* warnLay = new QVBoxLayout(warnFrame);
        warnLay->setContentsMargins(14, 11, 14, 11);
        warnLay->setSpacing(5);
        QLabel* lblWarnTitle = new QLabel(QObject::tr("Remote VPS Pre-Flight Checklist"), warnFrame);
        lblWarnTitle->setStyleSheet(QString("background: transparent; border: none; font-size: 12px; font-weight: 700; color: %1;")
            .arg(light ? QStringLiteral("#253B66") : QStringLiteral("#DCE7F7")));
        QLabel* lblWarnBody = new QLabel(
            QObject::tr("1. Verify remote VPS kristatechd is running and synced to chain tip.\n"
                        "2. Verify ~/.kristatech/activemasternode.conf has this MN's key and kristatech.conf has masternode=1 + externalip (never masternodeprivkey).\n"
                        "3. Restart remote kristatechd if config changed (verify 'getmasternodestatus').\n"
                        "Note: Revive only broadcasts ProUpServTx from this local wallet; it does NOT execute remote commands on your VPS. Reviving an unfixed VPS causes another PoSe ban."),
            warnFrame);
        lblWarnBody->setWordWrap(true);
        lblWarnBody->setStyleSheet(QString("background: transparent; border: none; font-size: 11.5px; line-height: 1.35; color: %1;")
            .arg(light ? QStringLiteral("#334155") : QStringLiteral("#CBD5E1")));
        warnLay->addWidget(lblWarnTitle);
        warnLay->addWidget(lblWarnBody);
        body->addWidget(warnFrame);

        // Service IP:Port input + optional live TCP port reachability test
        QLabel* lblSvcTitle = new QLabel(QObject::tr("Service Address (IP:Port)"), card);
        lblSvcTitle->setStyleSheet(QString("font-size: 12px; font-weight: 600; color: %1;").arg(textMain));
        body->addWidget(lblSvcTitle);

        QHBoxLayout* svcRow = new QHBoxLayout();
        svcRow->setSpacing(8);
        m_editService = new QLineEdit(currentService, card);
        m_editService->setPlaceholderText(QStringLiteral("1.2.3.4:27999"));
        QPushButton* btnCheckPort = new QPushButton(QObject::tr("Check Port"), card);
        btnCheckPort->setFixedHeight(34);
        btnCheckPort->setCursor(Qt::PointingHandCursor);
        btnCheckPort->setFocusPolicy(Qt::TabFocus);
        btnCheckPort->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 0 12px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background-color: #5576B2; color: #FFFFFF; border-color: #4A679E; }"
            "QPushButton:disabled { opacity: 0.6; }"
        ).arg(light ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A"),
              light ? QStringLiteral("#3E5B94") : QStringLiteral("#DCE7F7"),
              light ? QStringLiteral("#7695CD") : QStringLiteral("#4A679E")));
        svcRow->addWidget(m_editService, 1);
        svcRow->addWidget(btnCheckPort, 0);
        body->addLayout(svcRow);

        m_lblPortStatus = new QLabel(card);
        m_lblPortStatus->setVisible(false);
        m_lblPortStatus->setWordWrap(true);
        body->addWidget(m_lblPortStatus);

        connect(btnCheckPort, &QPushButton::clicked, this, [this, btnCheckPort]() {
            const QString addrText = m_editService->text().trimmed();
            CService testAddr;
            if (!MNModel::validateMNService(addrText) ||
                !Lookup(addrText.toStdString().c_str(), testAddr, Params().GetDefaultPort(), false) ||
                !testAddr.IsValid() || testAddr.GetPort() == 0) {
                m_lblPortStatus->setStyleSheet(QString("background: transparent; border: none; font-size: 11px; color: %1;")
                    .arg(m_light ? QStringLiteral("#C94A3E") : QStringLiteral("#F5897C")));
                m_lblPortStatus->setText(QObject::tr("Enter a valid public IPv4/IPv6:port before checking."));
                m_lblPortStatus->setVisible(true);
                adjustSize();
                return;
            }
            btnCheckPort->setEnabled(false);
            btnCheckPort->setText(QObject::tr("Checking..."));
            m_lblPortStatus->setStyleSheet(QString("background: transparent; border: none; font-size: 11px; color: %1;")
                .arg(m_light ? QStringLiteral("#475569") : QStringLiteral("#94A3B8")));
            m_lblPortStatus->setText(QObject::tr("Testing TCP connection to %1...").arg(addrText));
            m_lblPortStatus->setVisible(true);
            adjustSize();

            QPointer<ReviveMNDialog> dlgSafe(this);
            QPointer<QPushButton> btnSafe(btnCheckPort);
            QPointer<QLabel> lblSafe(m_lblPortStatus);
            const bool lightTheme = m_light;

            cancelPortCheck();

            QTcpSocket* sock = new QTcpSocket(this);
            QTimer* timer = new QTimer(this);
            timer->setSingleShot(true);
            m_probeSocket = sock;
            m_probeTimer = timer;

            proxyType netProxy;
            const Network probeNet = testAddr.IsIPv6() ? NET_IPV6 : NET_IPV4;
            if (GetProxy(probeNet, netProxy) && netProxy.IsValid()) {
                sock->setProxy(QNetworkProxy(
                    QNetworkProxy::Socks5Proxy,
                    QString::fromStdString(netProxy.proxy.ToStringIP()),
                    netProxy.proxy.GetPort()));
            } else {
                sock->setProxy(QNetworkProxy::NoProxy);
            }

            auto finishCheck = [dlgSafe, btnSafe, lblSafe, sock, timer, lightTheme](bool ok) {
                if (timer && timer->isActive()) timer->stop();
                if (timer) timer->deleteLater();
                if (sock) {
                    sock->disconnect();
                    sock->abort();
                    sock->deleteLater();
                }
                if (!dlgSafe || !btnSafe || !lblSafe) return;
                btnSafe->setEnabled(true);
                btnSafe->setText(QObject::tr("Check Port"));
                if (ok) {
                    lblSafe->setStyleSheet(QString("background: transparent; border: none; font-size: 11px; font-weight: 600; color: %1;")
                        .arg(lightTheme ? QStringLiteral("#059669") : QStringLiteral("#6EE7B7")));
                    lblSafe->setText(QObject::tr("Port reachable (TCP handshake succeeded)."));
                } else {
                    lblSafe->setStyleSheet(QString("background: transparent; border: none; font-size: 11px; font-weight: 600; color: %1;")
                        .arg(lightTheme ? QStringLiteral("#C94A3E") : QStringLiteral("#F5897C")));
                    lblSafe->setText(QObject::tr("Port unreachable \u2014 verify VPS firewall/daemon before reviving."));
                }
                lblSafe->setVisible(true);
                dlgSafe->adjustSize();
            };

            connect(sock, &QTcpSocket::connected, this, [finishCheck]() {
                finishCheck(true);
            });
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
            connect(sock, &QAbstractSocket::errorOccurred, this, [finishCheck](QAbstractSocket::SocketError) {
                finishCheck(false);
            });
#else
            connect(sock, static_cast<void(QAbstractSocket::*)(QAbstractSocket::SocketError)>(&QAbstractSocket::error),
                    this, [finishCheck](QAbstractSocket::SocketError) {
                finishCheck(false);
            });
#endif
            connect(timer, &QTimer::timeout, this, [finishCheck]() {
                finishCheck(false);
            });

            timer->start(2000);
            sock->connectToHost(QString::fromStdString(testAddr.ToStringIP()), testAddr.GetPort());
        });

        // Operator BLS Key section
        QLabel* lblKeyTitle = new QLabel(QObject::tr("Operator BLS Signing Key"), card);
        lblKeyTitle->setStyleSheet(QString("background: transparent; border: none; font-size: 12px; font-weight: 600; color: %1;").arg(textMain));
        body->addWidget(lblKeyTitle);

        QCheckBox* chkUseManualKey = nullptr;
        if (hasLocalOpKeyHint) {
            QLabel* lblLocalOk = new QLabel(
                QObject::tr("\u2713 Operator BLS key found in wallet.dat \u2014 ProUpServTx will be signed locally after wallet unlock."),
                card);
            lblLocalOk->setWordWrap(true);
            lblLocalOk->setStyleSheet(QString("background: transparent; border: none; font-size: 12px; font-weight: 600; color: %1;")
                .arg(light ? QStringLiteral("#059669") : QStringLiteral("#6EE7B7")));
            body->addWidget(lblLocalOk);

            chkUseManualKey = new QCheckBox(QObject::tr("Enter a different external operator BLS secret key instead"), card);
            body->addWidget(chkUseManualKey);
        } else {
            QLabel* lblExternalNote = new QLabel(
                QObject::tr("External operator mode: paste the 64-hex operator BLS secret key for signing ProUpServTx (used once in memory and wiped immediately)."),
                card);
            lblExternalNote->setWordWrap(true);
            lblExternalNote->setStyleSheet(QString("background: transparent; border: none; font-size: 11px; color: %1;").arg(textMuted));
            body->addWidget(lblExternalNote);
        }

        m_manualKeyWrap = new QWidget(card);
        QHBoxLayout* keyRow = new QHBoxLayout(m_manualKeyWrap);
        keyRow->setContentsMargins(0, 0, 0, 0);
        keyRow->setSpacing(8);
        m_editBlsSecret = new QLineEdit(m_manualKeyWrap);
        m_editBlsSecret->setEchoMode(QLineEdit::Password);
        m_editBlsSecret->setPlaceholderText(QObject::tr("64-character hex operator BLS secret key"));
        QFont monoFont(QStringLiteral("Monospace"));
        monoFont.setStyleHint(QFont::TypeWriter);
        monoFont.setPointSize(9);
        m_editBlsSecret->setFont(monoFont);
        QPushButton* btnToggleVis = new QPushButton(QObject::tr("Show"), m_manualKeyWrap);
        btnToggleVis->setFixedSize(64, 34);
        btnToggleVis->setCheckable(true);
        btnToggleVis->setCursor(Qt::PointingHandCursor);
        btnToggleVis->setStyleSheet(btnCheckPort->styleSheet());
        connect(btnToggleVis, &QPushButton::toggled, this, [this, btnToggleVis](bool checked) {
            m_editBlsSecret->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
            btnToggleVis->setText(checked ? QObject::tr("Hide") : QObject::tr("Show"));
        });
        keyRow->addWidget(m_editBlsSecret, 1);
        keyRow->addWidget(btnToggleVis, 0);
        body->addWidget(m_manualKeyWrap);
        m_manualKeyWrap->setVisible(!hasLocalOpKeyHint);

        if (chkUseManualKey) {
            m_chkUseManualKey = chkUseManualKey;
            connect(chkUseManualKey, &QCheckBox::toggled, this, [this](bool checked) {
                m_manualKeyWrap->setVisible(checked);
                if (!checked && m_editBlsSecret) {
                    const int len = m_editBlsSecret->text().size();
                    if (len > 0) {
                        m_editBlsSecret->setText(QString(len, QChar('0')));
                    }
                    m_editBlsSecret->clear();
                }
                if (m_lblError) m_lblError->setVisible(false);
                adjustSize();
            });
        }

        // Confirmation checkbox + inline error label
        m_chkVpsReady = new QCheckBox(QObject::tr("I have verified the remote VPS is synced, configured, and restarted"), card);
        body->addWidget(m_chkVpsReady);

        m_lblError = new QLabel(card);
        m_lblError->setWordWrap(true);
        m_lblError->setVisible(false);
        m_lblError->setStyleSheet(QString("background: transparent; border: none; font-size: 12px; font-weight: 600; color: %1;")
            .arg(light ? QStringLiteral("#C94A3E") : QStringLiteral("#F5897C")));
        body->addWidget(m_lblError);

        // Action buttons
        QHBoxLayout* btnRow = new QHBoxLayout();
        btnRow->setSpacing(10);
        btnRow->addStretch(1);

        QPushButton* btnCancel = new QPushButton(QObject::tr("Cancel"), card);
        btnCancel->setFixedHeight(36);
        btnCancel->setMinimumWidth(96);
        btnCancel->setCursor(Qt::PointingHandCursor);
        btnCancel->setStyleSheet(btnCheckPort->styleSheet());
        connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);

        m_btnRevive = new QPushButton(QObject::tr("Revive Masternode"), card);
        m_btnRevive->setFixedHeight(36);
        m_btnRevive->setMinimumWidth(148);
        m_btnRevive->setEnabled(false);
        m_btnRevive->setCursor(Qt::PointingHandCursor);
        m_btnRevive->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: #FFFFFF; border: 1px solid %2; border-radius: 8px; padding: 0 16px; font-size: 12px; font-weight: 700; }"
            "QPushButton:hover { background-color: %3; border-color: %4; }"
            "QPushButton:pressed { background-color: %5; border-color: %5; }"
            "QPushButton:disabled { background-color: %6; color: %7; border-color: %8; }"
        ).arg(light ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
              light ? QStringLiteral("#354F82") : QStringLiteral("#5B7CC4"),
              light ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2"),
              light ? QStringLiteral("#2A4270") : QStringLiteral("#6B8CD4"),
              light ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"),
              light ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E293B"),
              light ? QStringLiteral("#94A3B8") : QStringLiteral("#64748B"),
              light ? QStringLiteral("#CBD5E1") : QStringLiteral("#263449")));
        connect(m_chkVpsReady, &QCheckBox::toggled, m_btnRevive, &QPushButton::setEnabled);
        connect(m_btnRevive, &QPushButton::clicked, this, [this]() { onConfirmClicked(); });

        btnRow->addWidget(btnCancel);
        btnRow->addWidget(m_btnRevive);
        body->addLayout(btnRow);
    }

    ~ReviveMNDialog() override
    {
        cancelPortCheck();
        m_manualOpSk.Reset();
        if (m_editBlsSecret) {
            const int len = m_editBlsSecret->text().size();
            if (len > 0) {
                m_editBlsSecret->setText(QString(len, QChar('0')));
            }
            m_editBlsSecret->clear();
        }
    }

    QString serviceAddress() const { return m_serviceAddress; }
    bool usedManualOperatorKey() const { return m_useManualKey; }

    void takeManualOperatorKey(CBLSSecretKey& out)
    {
        out = m_manualOpSk;
        m_manualOpSk.Reset();
        m_useManualKey = false;
    }

private:
    void showError(const QString& msg)
    {
        m_lblError->setText(msg);
        m_lblError->setVisible(true);
        adjustSize();
    }

    void onConfirmClicked()
    {
        if (!m_chkVpsReady->isChecked()) {
            showError(QObject::tr("Please confirm that you have verified the remote VPS."));
            return;
        }

        const QString svc = m_editService->text().trimmed();
        CService parsedAddr;
        if (!MNModel::validateMNService(svc) ||
            !Lookup(svc.toStdString().c_str(), parsedAddr, Params().GetDefaultPort(), false) ||
            !parsedAddr.IsValid() || parsedAddr.GetPort() == 0) {
            showError(QObject::tr("Invalid Service Address. Enter a valid IP:Port (for example 157.90.130.224:27999)."));
            return;
        }

        const bool wantManual = !m_hasLocalOpKeyHint || (m_chkUseManualKey && m_chkUseManualKey->isChecked());
        m_manualOpSk.Reset();
        m_useManualKey = false;

        if (wantManual) {
            QString hexText = m_editBlsSecret ? m_editBlsSecret->text().trimmed() : QString();
            std::string hexStd = hexText.toStdString();
            hexText.fill(QChar('0'));

            if (hexStd.size() != 64 || !IsHex(hexStd)) {
                if (!hexStd.empty()) memory_cleanse(&hexStd[0], hexStd.size());
                showError(QObject::tr("Operator BLS secret key must be exactly 64 hexadecimal characters."));
                return;
            }
            std::vector<unsigned char> rawSk = ParseHex(hexStd);
            memory_cleanse(&hexStd[0], hexStd.size());

            CBLSSecretKey parsedSk;
            ScopedQtBlsReset parsedGuard(parsedSk);
            const bool skOk = (rawSk.size() == 32 && parsedSk.SetBuf(rawSk.data(), rawSk.size()) && parsedSk.IsValid());
            if (!rawSk.empty()) {
                memory_cleanse(rawSk.data(), rawSk.size());
            }
            if (!skOk) {
                showError(QObject::tr("Invalid BLS secret key bytes."));
                return;
            }
            if (m_expectedOpPubKey.IsValid() && CBLSPubKey(parsedSk) != m_expectedOpPubKey) {
                showError(QObject::tr("This BLS secret key does not match the Masternode's on-chain operator public key."));
                return;
            }
            m_manualOpSk = parsedSk;
            m_useManualKey = true;
            if (m_editBlsSecret) {
                const int len = m_editBlsSecret->text().size();
                if (len > 0) {
                    m_editBlsSecret->setText(QString(len, QChar('0')));
                }
                m_editBlsSecret->clear();
            }
        }

        m_serviceAddress = svc;
        accept();
    }

    void cancelPortCheck()
    {
        if (m_probeTimer) {
            m_probeTimer->stop();
            m_probeTimer->deleteLater();
            m_probeTimer.clear();
        }
        if (m_probeSocket) {
            m_probeSocket->disconnect();
            m_probeSocket->abort();
            m_probeSocket->deleteLater();
            m_probeSocket.clear();
        }
    }

    CBLSPubKey m_expectedOpPubKey;
    bool m_hasLocalOpKeyHint{false};
    bool m_light{false};
    QPointer<QTcpSocket> m_probeSocket;
    QPointer<QTimer> m_probeTimer;
    QLineEdit* m_editService{nullptr};
    QLabel* m_lblPortStatus{nullptr};
    QWidget* m_manualKeyWrap{nullptr};
    QLineEdit* m_editBlsSecret{nullptr};
    QCheckBox* m_chkUseManualKey{nullptr};
    QCheckBox* m_chkVpsReady{nullptr};
    QLabel* m_lblError{nullptr};
    QPushButton* m_btnRevive{nullptr};
    QString m_serviceAddress;
    CBLSSecretKey m_manualOpSk;
    bool m_useManualKey{false};
};

} // namespace

void MasterNodesWidget::onEditMNClicked()
{
    if (walletModel) {
        if (!walletModel->isRegTestNetwork() && !checkMNsNetwork()) return;
        const QModelIndex curIdx = this->index;
        if (!curIdx.isValid()) return;
        const QString strAlias = curIdx.data(Qt::DisplayRole).toString();
        const QString status = curIdx.sibling(curIdx.row(), MNModel::STATUS).data(Qt::DisplayRole).toString();
        const bool isOnChainDip3 = curIdx.data(Qt::UserRole + 2).toBool();
        const int poseBanHeight = curIdx.data(Qt::UserRole + 10).toInt();
        const bool isInWalletMeta = curIdx.data(Qt::UserRole + 3).toBool();
        const bool wasCollateralAccepted = curIdx.sibling(curIdx.row(), MNModel::WAS_COLLATERAL_ACCEPTED).data(Qt::DisplayRole).toBool();

        if (isOnChainDip3 && (poseBanHeight >= 0 || status == QStringLiteral("POSE_BAN"))) {
            onReviveMNClicked();
            return;
        }

        if (!isInWalletMeta) {
            inform(tr("On-chain KTDIP3 Masternodes without local wallet.dat metadata cannot be started here. Use 'protx update_service' in Debug Console if PoSe-banned."));
            return;
        }
        if (isOnChainDip3 && status == QStringLiteral("ENABLED")) {
            inform(tr("Masternode '%1' is already active (ENABLED) on-chain.").arg(strAlias));
            return;
        }

        if (wasCollateralAccepted) {
            // Start MN
            QPointer<MasterNodesWidget> self(this);
            if (ask(tr("Start Masternode"), tr("Are you sure you want to register/start masternode %1?\n").arg(strAlias))) {
                if (!self) return;
                WalletModel::UnlockContext ctx(walletModel->requestUnlock());
                if (!self) return;
                if (!ctx.isValid()) {
                    // Unlock wallet was cancelled
                    inform(tr("Cannot register masternode, wallet locked"));
                    return;
                }
                startAlias(strAlias);
            }
        } else {
            inform(tr("Cannot start masternode, the collateral transaction has not been confirmed by the network yet.\n"
                    "Please wait few more minutes (masternode collaterals require %1 confirmations).").arg(MASTERNODE_MIN_CONFIRMATIONS));
        }
    }
}

void MasterNodesWidget::onReviveMNClicked()
{
    if (!walletModel || !mnModel) return;
    const QModelIndex curIdx = this->index;
    if (!curIdx.isValid()) return;

    const QString strAlias = curIdx.data(Qt::DisplayRole).toString();
    const QString address = curIdx.sibling(curIdx.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString();
    const QString txId = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString();
    const QString outIndex = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_OUT_INDEX).data(Qt::DisplayRole).toString();

    MNModel::Dip3Meta dip3Meta;
    if (!mnModel->getDip3Meta(strAlias, dip3Meta) || dip3Meta.proTxHash.isEmpty()) {
        inform(tr("On-chain KTDIP3 metadata not found for '%1'.").arg(strAlias));
        return;
    }

    if (curIdx.data(Qt::UserRole + 16).toBool() || mnModel->isMNPendingRevive(strAlias)) {
        inform(tr("A revive transaction (ProUpServTx) for '%1' is already pending in the mempool. Please wait for the next block.").arg(strAlias));
        return;
    }

    const uint256 proTxHash = uint256S(dip3Meta.proTxHash.toStdString());
    int banHeight = dip3Meta.poseBanHeight;
    int posePenalty = dip3Meta.posePenalty;
    CBLSPubKey expectedOpPubKey;
    if (!dip3Meta.operatorBlsPubKey.isEmpty()) {
        std::vector<unsigned char> vchOpPub = ParseHex(dip3Meta.operatorBlsPubKey.toStdString());
        if (vchOpPub.size() == 48) {
            expectedOpPubKey.SetBuf(vchOpPub.data(), vchOpPub.size());
        }
    }

    if (deterministicMNManager) {
        const dip3::CDeterministicMNList mnList = deterministicMNManager->GetListAtChainTip();
        if (const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash)) {
            if (!pmn->state.blsPubKeyOperator.IsValid()) {
                inform(tr("Masternode '%1' has been revoked on-chain and cannot be revived.").arg(strAlias));
                return;
            }
            expectedOpPubKey = pmn->state.blsPubKeyOperator;
            banHeight = pmn->state.nPoSeBanHeight;
            posePenalty = pmn->state.nPoSePenalty;
            if (!pmn->state.IsBanned()) {
                mnModel->updateMNList();
                inform(tr("Masternode '%1' is no longer PoSe-banned on-chain.").arg(strAlias));
                return;
            }
        }
    }

    int nTipHeight = 0;
    {
        LOCK(cs_main);
        nTipHeight = chainActive.Height();
    }
    const int nCooldown = Params().GetConsensus().nPoseReviveCooldownBlocks;
    const int nNextHeight = nTipHeight + 1;
    const int nRemaining = (banHeight >= 0) ? std::max(0, (banHeight + nCooldown) - nNextHeight) : 0;
    if (nRemaining > 0) {
        const int estMins = std::max(1, static_cast<int>((static_cast<int64_t>(nRemaining) * Params().GetConsensus().nTargetSpacing + 59) / 60));
        inform(tr("PoSe revive cooldown active for '%1': wait %2 more block(s) (~%3 min; revivable at block #%4).")
                   .arg(strAlias)
                   .arg(nRemaining)
                   .arg(estMins)
                   .arg(banHeight + nCooldown));
        return;
    }

    if (!expectedOpPubKey.IsValid()) {
        inform(tr("Invalid on-chain operator BLS public key for '%1'.").arg(strAlias));
        return;
    }

    bool outOk = false;
    const unsigned int nOutIdx = outIndex.toUInt(&outOk);
    const COutPoint colOut = outOk ? COutPoint(uint256S(txId.toStdString()), nOutIdx) : COutPoint();

    bool hasLocalOpKeyHint = false;
    if (outOk && walletModel->hasMasternodeOperatorKey(colOut)) {
        CMasternodeWalletRecord rec;
        if (walletModel->getMasternodeMeta(colOut, rec) && !rec.strOperatorBlsPubKey.empty()) {
            hasLocalOpKeyHint = (QString::fromStdString(rec.strOperatorBlsPubKey).compare(dip3Meta.operatorBlsPubKey, Qt::CaseInsensitive) == 0);
        } else {
            hasLocalOpKeyHint = true;
        }
    }
    if (!hasLocalOpKeyHint && !dip3Meta.operatorBlsPubKey.isEmpty()) {
        for (const auto& rec : walletModel->getAllMasternodeMeta()) {
            if (!rec.operatorKeyID.IsNull() && !rec.strOperatorBlsPubKey.empty() &&
                QString::fromStdString(rec.strOperatorBlsPubKey).compare(dip3Meta.operatorBlsPubKey, Qt::CaseInsensitive) == 0 &&
                walletModel->hasMasternodeOperatorKey(rec.collateralOutpoint)) {
                hasLocalOpKeyHint = true;
                break;
            }
        }
    }
    if (walletModel->isWalletUnlocked()) {
        CKey tmpKey;
        CBLSSecretKey tmpSk;
        ScopedQtBlsReset tmpGuard(tmpSk);
        bool unlockedMatch = false;
        if (outOk && walletModel->getMasternodeOperatorKeys(colOut, tmpKey, tmpSk) &&
            tmpSk.IsValid() && CBLSPubKey(tmpSk) == expectedOpPubKey) {
            unlockedMatch = true;
        }
        tmpKey = CKey();
        if (!unlockedMatch) {
            for (const auto& rec : walletModel->getAllMasternodeMeta()) {
                tmpSk.Reset();
                if (walletModel->getMasternodeOperatorKeys(rec.collateralOutpoint, tmpKey, tmpSk) &&
                    tmpSk.IsValid() && CBLSPubKey(tmpSk) == expectedOpPubKey) {
                    unlockedMatch = true;
                    break;
                }
                tmpKey = CKey();
            }
        }
        tmpKey = CKey();
        hasLocalOpKeyHint = unlockedMatch;
    }

    KRISTATECHGUI* gui = window ? window : qobject_cast<KRISTATECHGUI*>(QWidget::window());
    ReviveMNDialog* dialog = new ReviveMNDialog(
        strAlias,
        dip3Meta.proTxHash,
        address,
        banHeight,
        posePenalty,
        expectedOpPubKey,
        hasLocalOpKeyHint,
        isLightTheme(),
        gui ? static_cast<QWidget*>(gui) : static_cast<QWidget*>(this));
    QPointer<ReviveMNDialog> dlgPtr(dialog);
    QPointer<MasterNodesWidget> self(this);
    dialog->adjustSize();

    bool accepted = false;
    if (gui && gui->isVisible()) {
        accepted = openDialogWithOpaqueBackgroundY(dialog, gui, 3, 5);
    } else {
        dialog->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        dialog->setAttribute(Qt::WA_TranslucentBackground, true);
        accepted = (dialog->exec() == QDialog::Accepted);
    }

    if (!self || !dlgPtr) {
        if (dlgPtr) dlgPtr->deleteLater();
        return;
    }
    if (!accepted) {
        dlgPtr->deleteLater();
        return;
    }

    const QString targetService = dlgPtr->serviceAddress();
    const bool useManualKey = dlgPtr->usedManualOperatorKey();
    CBLSSecretKey opSk;
    ScopedQtBlsReset opSkGuard(opSk);
    if (useManualKey) {
        dlgPtr->takeManualOperatorKey(opSk);
    }
    dlgPtr->deleteLater();

    WalletModel::UnlockContext ctx(walletModel->requestUnlock());
    if (!self) return;
    if (!ctx.isValid()) {
        inform(tr("Cannot revive Masternode, wallet locked."));
        return;
    }

    if (!opSk.IsValid()) {
        CKey mnKey;
        if (outOk && walletModel->getMasternodeOperatorKeys(colOut, mnKey, opSk)) {
            mnKey = CKey();
            if (!opSk.IsValid() || CBLSPubKey(opSk) != expectedOpPubKey) {
                opSk.Reset();
            }
        }
        mnKey = CKey();
        if (!opSk.IsValid()) {
            for (const auto& rec : walletModel->getAllMasternodeMeta()) {
                CKey candKey;
                CBLSSecretKey candSk;
                ScopedQtBlsReset candGuard(candSk);
                if (walletModel->getMasternodeOperatorKeys(rec.collateralOutpoint, candKey, candSk) &&
                    candSk.IsValid() && CBLSPubKey(candSk) == expectedOpPubKey) {
                    opSk = candSk;
                    candKey = CKey();
                    break;
                }
                candKey = CKey();
            }
        }
    }

    if (!opSk.IsValid() || CBLSPubKey(opSk) != expectedOpPubKey) {
        inform(tr("Matching operator BLS secret key was not found in wallet.dat. Re-open Revive and enter the external operator BLS secret key."));
        return;
    }

    CService parsedAddr;
    if (!Lookup(targetService.toStdString().c_str(), parsedAddr, Params().GetDefaultPort(), false) ||
        !parsedAddr.IsValid() || parsedAddr.GetPort() == 0) {
        inform(tr("Invalid Service IP:port: %1").arg(targetService));
        return;
    }

    std::string strTxHashOut;
    std::string strErrOut;
    const bool ok = UpdateDip3ServiceFromWallet(proTxHash, parsedAddr, opSk, strTxHashOut, strErrOut);
    opSk.Reset();

    const QString statusMsg = ok
        ? tr("Masternode '%1' revive transaction (ProUpServTx) broadcast \u2014 status will return to ENABLED once confirmed.\nTxID: %2")
              .arg(strAlias, QString::fromStdString(strTxHashOut))
        : tr("Failed to revive Masternode '%1'.\nError: %2")
              .arg(strAlias, QString::fromStdString(strErrOut));
    updateModelAndInform(statusMsg);
}

void MasterNodesWidget::startAlias(QString strAlias)
{
    QString strStatusHtml;
    CMasternodeWalletRecord rec;
    if (walletModel && walletModel->getMasternodeMetaByAlias(strAlias, rec)) {
        std::string strError;
        strStatusHtml = (!startMN(rec, strError))
            ? tr("Alias %1 failed to register/start.\nError: %2").arg(strAlias, QString::fromStdString(strError))
            : tr("Alias %1 successfully registered on-chain (ProRegTx).").arg(strAlias);
    } else {
        strStatusHtml = tr("Alias '%1' was not found in wallet.dat metadata.").arg(strAlias);
    }
    // update UI and notify
    updateModelAndInform(strStatusHtml);
}

void MasterNodesWidget::updateModelAndInform(QString informText)
{
    if (mnModel) mnModel->updateMNList();
    inform(informText);
}

bool MasterNodesWidget::startMN(const CMasternodeWalletRecord& rec, std::string& strError)
{
    if (!deterministicMNManager) {
        strError = "Deterministic MN manager is not initialized.";
        return false;
    }
    const COutPoint& colOut = rec.collateralOutpoint;
    if (colOut.IsNull()) {
        strError = "Invalid collateral outpoint in wallet.dat metadata.";
        return false;
    }

    const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
    const dip3::CDeterministicMN* existing = dip3List.GetMNByCollateral(colOut);
    if (existing) {
        if (existing->state.IsValid()) {
            return true;
        }
        strError = existing->state.IsBanned()
            ? "Masternode is PoSe-banned on-chain. Use the Revive button or 'protx update_service' to revive."
            : "Masternode is already registered on-chain but expired/revoked.";
        return false;
    }

    CService addr;
    if (!Lookup(rec.strService.c_str(), addr, Params().GetDefaultPort(), false) || !addr.IsValid() || addr.GetPort() == 0) {
        strError = "Invalid Masternode IP:port in wallet.dat metadata.";
        return false;
    }

    CBLSPubKey opPk;
    bool fGotOpPk = false;
    if (!rec.strOperatorBlsPubKey.empty()) {
        std::vector<unsigned char> vchOpPub = ParseHex(rec.strOperatorBlsPubKey);
        if (vchOpPub.size() == 48 && opPk.SetBuf(vchOpPub.data(), vchOpPub.size()) && opPk.IsValid()) {
            fGotOpPk = true;
        }
    }
    CBLSSignature opPoP;
    if (!rec.strOperatorBlsPoP.empty()) {
        std::vector<unsigned char> vchPoP = ParseHex(rec.strOperatorBlsPoP);
        if (vchPoP.size() == 96) {
            opPoP.SetBuf(vchPoP.data(), vchPoP.size());
        }
    }
    if ((!fGotOpPk || !opPoP.IsValid()) && walletModel) {
        CKey mnKey;
        CBLSSecretKey opSk;
        if (walletModel->getMasternodeOperatorKeys(colOut, mnKey, opSk)) {
            if (!fGotOpPk) {
                opPk = CBLSPubKey(opSk);
                fGotOpPk = opPk.IsValid();
            }
            if (!opPoP.IsValid()) {
                opPoP.SignPoP(opSk);
            }
            opSk.Reset();
            mnKey = CKey();
        }
    }
    if (!fGotOpPk) {
        strError = "No valid BLS operator public key available in wallet.dat metadata.";
        return false;
    }

    std::string proTxHashOut;
    return RegisterDip3MasternodeFromWallet(
        colOut, addr, opPk, proTxHashOut, strError, rec.nOperatorRewardBps, rec.strPayoutAddress,
        opPoP.IsValid() ? &opPoP : nullptr);
}

void MasterNodesWidget::onStartAllClicked(int type)
{
    if (!Params().IsRegTestNet() && !checkMNsNetwork()) return;     // skip on RegNet: so we can test even if tier two not synced
    if (!mnModel || !walletModel) return;

    if (isLoading.load()) {
        inform(tr("Background task is being executed, please wait"));
        return;
    }

    // Snapshot candidate records safely on the GUI thread so the background worker never touches mnModel
    const bool onlyMissing = (type == REQUEST_START_MISSING);
    std::vector<CMasternodeWalletRecord> candidateRecords;
    int preFailedCount = 0;

    for (const CMasternodeWalletRecord& rec : walletModel->getAllMasternodeMeta()) {
        const QString mnAlias = QString::fromStdString(rec.strAlias);
        try {
            if (onlyMissing && !mnModel->isMNInactive(mnAlias)) {
                if (!mnModel->isMNActive(mnAlias)) {
                    preFailedCount++;
                }
                continue;
            }
            if (!mnModel->isMNCollateralMature(mnAlias)) {
                preFailedCount++;
                continue;
            }
            candidateRecords.push_back(rec);
        } catch (const std::exception&) {
            preFailedCount++;
        }
    }

    if (candidateRecords.empty()) {
        if (preFailedCount == 0) {
            inform(tr("All wallet-managed Masternodes are already active."));
        } else {
            inform(tr("%1 Masternode(s) cannot be started yet (collateral immature or not ready).").arg(preFailedCount));
        }
        return;
    }

    std::unique_ptr<WalletModel::UnlockContext> pctx = MakeUnique<WalletModel::UnlockContext>(walletModel->requestUnlock());
    if (!pctx->isValid()) {
        warn(tr("Start ALL masternodes failed"), tr("Wallet unlock cancelled"));
        return;
    }

    m_pendingStartRecords = std::move(candidateRecords);
    m_pendingPreFailed = preFailedCount;
    isLoading = true;
    if (!execute(type, std::move(pctx))) {
        isLoading = false;
        m_pendingStartRecords.clear();
        m_pendingPreFailed = 0;
        inform(tr("Cannot perform Masternodes start"));
    }
}

bool MasterNodesWidget::startAll(QString& failText, bool /*onlyMissing*/)
{
    int amountOfMnFailed = m_pendingPreFailed;
    int amountOfMnStarted = 0;
    for (const CMasternodeWalletRecord& rec : m_pendingStartRecords) {
        std::string strError;
        if (!startMN(rec, strError)) {
            amountOfMnFailed++;
        } else {
            amountOfMnStarted++;
        }
    }
    if (amountOfMnFailed > 0) {
        failText = tr("%1 Masternodes failed to start, %2 started").arg(amountOfMnFailed).arg(amountOfMnStarted);
        return false;
    }
    return true;
}

void MasterNodesWidget::run(int type)
{
    bool isStartMissing = type == REQUEST_START_MISSING;
    if (type == REQUEST_START_ALL || isStartMissing) {
        QString failText;
        const bool ok = startAll(failText, isStartMissing);
        const int startedCount = static_cast<int>(m_pendingStartRecords.size());
        m_pendingStartRecords.clear();
        m_pendingPreFailed = 0;
        QString informMsg = ok ? tr("%1 Masternode(s) started!").arg(startedCount) : failText;
        QMetaObject::invokeMethod(this, "updateModelAndInform", Qt::QueuedConnection,
                                  Q_ARG(QString, informMsg));
    } else {
        m_pendingStartRecords.clear();
        m_pendingPreFailed = 0;
    }

    isLoading = false;
}

void MasterNodesWidget::onError(QString error, int type)
{
    if (type == REQUEST_START_ALL) {
        QMetaObject::invokeMethod(this, "inform", Qt::QueuedConnection,
                                  Q_ARG(QString, "Error starting all Masternodes"));
    }
}

void MasterNodesWidget::onInfoMNClicked()
{
    if (!walletModel || !mnModel) return;
    const QModelIndex curIdx = this->index;
    if (!curIdx.isValid()) return;

    QString label = curIdx.data(Qt::DisplayRole).toString();
    QString address = curIdx.sibling(curIdx.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString();
    QString status = curIdx.sibling(curIdx.row(), MNModel::STATUS).data(Qt::DisplayRole).toString();
    QString txId = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString();
    QString outIndex = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_OUT_INDEX).data(Qt::DisplayRole).toString();
    QString pubKey = curIdx.sibling(curIdx.row(), MNModel::PUB_KEY).data(Qt::DisplayRole).toString();
    const bool hasLocalOpKey = curIdx.data(Qt::UserRole + 12).toBool();

    showHideOp(true);
    MnInfoDialog* dialog = new MnInfoDialog(window);
    QPointer<MnInfoDialog> dialogPtr(dialog);
    dialog->setData(pubKey, label, address, txId, outIndex, status, hasLocalOpKey);
    MNModel::Dip3Meta dip3Meta;
    if (mnModel->getDip3Meta(label, dip3Meta)) {
        dialog->setDip3Meta(dip3Meta);
    }
    dialog->adjustSize();

    QPointer<MasterNodesWidget> self(this);
    showDialog(dialog, 3, 17);
    if (!self || !dialogPtr) {
        if (dialogPtr) dialogPtr->deleteLater();
        return;
    }

    if (dialogPtr->exportMN) {
        WalletModel::UnlockContext ctx(walletModel->requestUnlock());
        if (!self) {
            if (dialogPtr) dialogPtr->deleteLater();
            return;
        }
        if (!ctx.isValid()) {
            inform(tr("Cannot export Masternode operator key, wallet locked"));
            if (dialogPtr) dialogPtr->deleteLater();
            return;
        }
        bool outOk = false;
        const unsigned int nOutIdx = outIndex.toUInt(&outOk);
        CKey mnKey;
        CBLSSecretKey opSk;
        if (!outOk || !walletModel->getMasternodeOperatorKeys(COutPoint(uint256S(txId.toStdString()), nOutIdx), mnKey, opSk)) {
            inform(tr("Operator private key is not stored in this wallet (external operator key)."));
            if (dialogPtr) dialogPtr->deleteLater();
            return;
        }
        QString cleanAlias = label.simplified().replace(' ', '_');
        if (cleanAlias.isEmpty()) cleanAlias = "mn1";
        QString hostIp = address.contains(":") ? address.left(address.lastIndexOf(":")) : address;
        if (ask(tr("Export Remote Masternode (activemasternode.conf)"),
                tr("Copy this Masternode's operator entry for activemasternode.conf to your clipboard?\n\n"
                   "1. Paste the copied line (<alias> <privkey> [bls_privkey_hex]) into ~/.kristatech/activemasternode.conf on your remote server.\n"
                   "2. Ensure masternode=1 and externalip=%1 are set in ~/.kristatech/kristatech.conf "
                   "(do NOT add masternodeprivkey=... to kristatech.conf).\n"
                   "3. Restart the remote daemon, then register/update on-chain via KTDIP3 (protx register) or start from this controller wallet.").arg(hostIp))) {
            if (!self) {
                opSk.Reset();
                mnKey = CKey();
                if (dialogPtr) dialogPtr->deleteLater();
                return;
            }
            std::string wifStr = EncodeSecret(mnKey);
            std::string blsStr = opSk.IsValid() ? HexStr(opSk.begin(), opSk.end()) : std::string();
            QString exportedMN = blsStr.empty()
                ? QString("%1 %2\n").arg(cleanAlias, QString::fromStdString(wifStr))
                : QString("%1 %2 %3\n").arg(cleanAlias, QString::fromStdString(wifStr), QString::fromStdString(blsStr));
            GUIUtil::setSensitiveClipboard(exportedMN);
            if (!wifStr.empty()) memory_cleanse(&wifStr[0], wifStr.size());
            if (!blsStr.empty()) memory_cleanse(&blsStr[0], blsStr.size());
            exportedMN.fill(QChar('0'));
            inform(tr("activemasternode.conf entry copied to clipboard (auto-clears in 60s)."));
        }
        opSk.Reset();
        mnKey = CKey();
    }

    if (dialogPtr) dialogPtr->deleteLater();
}

void MasterNodesWidget::onDeleteMNClicked()
{
    const QModelIndex curIdx = this->index;
    if (!curIdx.isValid()) return;

    QString txId = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_ID).data(Qt::DisplayRole).toString();
    QString outIndex = curIdx.sibling(curIdx.row(), MNModel::COLLATERAL_OUT_INDEX).data(Qt::DisplayRole).toString();
    QString address = curIdx.sibling(curIdx.row(), MNModel::ADDRESS).data(Qt::DisplayRole).toString();
    QString qAliasString = curIdx.data(Qt::DisplayRole).toString();

    const bool isInWalletMeta = curIdx.data(Qt::UserRole + 3).toBool();
    bool isDip3OnChain = curIdx.data(Qt::UserRole + 2).toBool();

    bool convertOutOk = false;
    const unsigned int parsedOutIdx = outIndex.toUInt(&convertOutOk);
    if (!convertOutOk) {
        inform(tr("Invalid collateral output index."));
        return;
    }
    const COutPoint colOut(uint256S(txId.toStdString()), parsedOutIdx);
    auto isCollateralProtected = [&]() -> bool {
        if (!masternodeSync.IsBlockchainSynced()) {
            return true;
        }
        if (isDip3OnChain) {
            return true;
        }
        if (deterministicMNManager && deterministicMNManager->GetListAtChainTip().GetMNByCollateral(colOut) != nullptr) {
            return true;
        }
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            std::vector<unsigned char> vchPayload;
            bool fMalformed = false;
            if (dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed) == dip3::PROTX_REG && !fMalformed) {
                try {
                    CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                    dip3::CProRegTx pendingPtx;
                    ds >> pendingPtx;
                    if (pendingPtx.collateralOutpoint == colOut) {
                        return true;
                    }
                } catch (...) {
                }
            }
        }
        return false;
    };
    const bool isDip3ProtectedBefore = isCollateralProtected();

    if (!isInWalletMeta) {
        showThemedNotice(
            this,
            tr("On-Chain KTDIP3 Masternode"),
            tr("This KTDIP3 Masternode is registered on-chain without local wallet.dat metadata and cannot be deleted locally.\n\n"
               "To revoke it on-chain, run 'protx revoke' in the RPC Debug Console."),
            false);
        return;
    }

    const QString shortTx = txId.length() > 16 ? (txId.left(8) + "..." + txId.right(8)) : txId;
    const QString confirmMsg = isDip3ProtectedBefore
        ? tr("WARNING: You are about to remove a KTDIP3 Deterministic Masternode metadata entry from wallet.dat:\n\n"
             "• Alias: %1\n"
             "• Service: %2\n"
             "• Collateral: %3:%4\n\n"
             "This Masternode is currently ACTIVE, PENDING ON-CHAIN, or waiting on blockchain sync. Removing it here only deletes the local controller alias; "
             "the 4,200 KRISTA collateral UTXO will REMAIN LOCKED to prevent accidental spend, and the node will still appear on-chain as 'dip3-<protx>' until revoked via 'protx revoke'.\n\n"
             "Do you want to continue?")
            .arg(qAliasString, address, shortTx, outIndex)
        : tr("WARNING: Deleting this Masternode draft cannot be undone!\n\n"
             "• Alias: %1\n"
             "• Service: %2\n"
             "• Collateral: %3:%4\n\n"
             "This will permanently remove the local metadata entry from wallet.dat and UNLOCK the 4,200 KRISTA collateral UTXO "
             "(spending it would prevent starting this Masternode).\n\n"
             "Are you sure you want to delete this Masternode?")
            .arg(qAliasString, address, shortTx, outIndex);

    QPointer<MasterNodesWidget> self(this);
    if (!showThemedConfirm(this, tr("Delete Masternode"), confirmMsg, tr("DELETE"), tr("CANCEL"), true))
        return;
    if (!self) return;

    // Re-check chain/mempool protection AFTER modal confirmation to eliminate TOCTOU race
    const bool isDip3ProtectedAfter = isCollateralProtected();

    if (!walletModel || !walletModel->removeMasternodeMeta(colOut)) {
        inform(tr("Failed to remove Masternode metadata from wallet.dat."));
        return;
    }

    // Unlock collateral ONLY when synced and neither active on-chain nor pending PROTX_REG in mempool
    if (!isDip3ProtectedAfter) {
        COutPoint colOutUnlock(colOut);
        walletModel->unlockCoin(colOutUnlock);
    }

    // Refresh list state cleanly after modal confirmation (never reuse pre-dialog proxy index)
    if (mnModel) {
        mnModel->updateMNList();
    }
    updateListState();
}

void MasterNodesWidget::onCreateMNClicked()
{
    QPointer<MasterNodesWidget> self(this);
    QPointer<KRISTATECHGUI> safeWindow(window);
    WalletModel::UnlockContext ctx(walletModel->requestUnlock());
    if (!self) return;
    if (!ctx.isValid()) {
        // Unlock wallet was cancelled
        inform(tr("Cannot create Masternode controller, wallet locked"));
        return;
    }

    int nTipHeight = 0;
    {
        LOCK(cs_main);
        nTipHeight = chainActive.Height();
    }
    const CAmount requiredCollateral = CMasternode::GetMasternodeNodeCollateral(nTipHeight);
    COutPoint existingCandidate;
    if (!walletModel->getMNCollateralCandidate(existingCandidate) &&
        walletModel->getUnlockedBalance() <= requiredCollateral) {
        inform(tr("Not enough unlocked %1 balance to fund a %2 Masternode collateral (+ network fee).")
                   .arg(CURRENCY_UNIT.c_str())
                   .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, requiredCollateral)));
        return;
    }
    showHideOp(true);
    QPointer<MasterNodeWizardDialog> dialog = new MasterNodeWizardDialog(walletModel, safeWindow);
    const bool wizardOk = openDialogWithOpaqueBackgroundY(dialog, safeWindow, 5, 7);
    if (!self || !dialog) {
        if (dialog) {
            dialog->createdActiveMnLine.fill(QChar('0'));
            dialog->deleteLater();
        }
        return;
    }
    if (wizardOk) {
        if (dialog->isOk) {
            // Update list
            if (dialog->hasRecord) {
                mnModel->addMn(dialog->mnRecord);
            } else {
                mnModel->updateMNList();
            }
            updateListState();
            if (!dialog->createdActiveMnLine.isEmpty()) {
                QPointer<DefaultDialog> copyDlg = new DefaultDialog(safeWindow);
                QString detailsText = dialog->createdProTxHash.isEmpty()
                    ? tr("%1\n\nactivemasternode.conf:\n%2")
                        .arg(dialog->returnStr, dialog->createdActiveMnLine)
                    : tr("%1\n\nNode config:\n%2\n\nRegistration reference:\n%3")
                        .arg(dialog->returnStr, dialog->createdActiveMnLine, dialog->createdProTxHash);
                copyDlg->setText(
                    tr("Masternode Created"),
                    detailsText,
                    tr("COPY LINE"),
                    tr("CLOSE")
                );
                const bool copyOk = openDialogWithOpaqueBackgroundY(copyDlg, safeWindow, 5, 7);
                if (copyDlg) {
                    copyDlg->setText(QString(), QString());
                    copyDlg->deleteLater();
                }
                detailsText.fill(QChar('0'));
                if (!self) {
                    if (dialog) {
                        dialog->createdActiveMnLine.fill(QChar('0'));
                        dialog->deleteLater();
                    }
                    return;
                }
                if (copyOk && dialog) {
                    GUIUtil::setSensitiveClipboard(dialog->createdActiveMnLine);
                    inform(tr("Copied activemasternode.conf line to clipboard (auto-clears in 60s)."));
                } else if (dialog) {
                    inform(dialog->returnStr);
                }
            } else {
                inform(dialog->returnStr);
            }
        } else if (dialog->consolidationPending) {
            QPointer<DefaultDialog> infoDlg = new DefaultDialog(safeWindow);
            infoDlg->setText(
                tr("UTXO Consolidation Broadcast"),
                dialog->returnStr,
                tr("OK"),
                QString()
            );
            openDialogWithOpaqueBackgroundY(infoDlg, safeWindow, 5, 7);
            if (infoDlg) infoDlg->deleteLater();
        } else {
            warn(tr("Error creating masternode"), dialog->returnStr);
        }
    }
    if (dialog) {
        dialog->createdActiveMnLine.fill(QChar('0'));
        dialog->deleteLater();
    }
}

void MasterNodesWidget::applyModernTheme(bool isLight)
{
    if (!mnPageRoot) return;

    const QString canvasBg    = isLight ? QStringLiteral("#F8FAFC") : QStringLiteral("#0B1120");
    const QString cardBg      = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#131B2E");
    const QString cardBrd     = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#253554");
    const QString subtleBg    = isLight ? QStringLiteral("#F8FAFC") : QStringLiteral("#0F172A");
    const QString divider     = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E2D4A");
    const QString titleCol    = isLight ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
    const QString subCol      = isLight ? QStringLiteral("#64748B") : QStringLiteral("#94A3B8");
    const QString kpiBlue     = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE");
    const QString kpiAlert    = isLight ? QStringLiteral("#C94A3E") : QStringLiteral("#FCA5A5");

    const QString inputBg     = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#0F172A");
    const QString inputBrd    = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#2D3F63");
    const QString pillBg      = isLight ? QStringLiteral("#F1F5F9") : QStringLiteral("#1E293B");
    const QString pillFg      = isLight ? QStringLiteral("#475569") : QStringLiteral("#CBD5E1");
    const QString pillBrd     = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#334155");
    const QString pillActBg   = isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A");
    const QString pillActFg   = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE");
    const QString pillActHov  = isLight ? QStringLiteral("#DCE7F7") : QStringLiteral("#243860");
    const QString dropArrow   = isLight ? QStringLiteral("://ic-arrow-drop-down") : QStringLiteral("://ic-arrow-drop-down-white");

    const QString priBg       = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0");
    const QString priHov      = isLight ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2");
    const QString priPres     = isLight ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94");
    const QString secBg       = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#1A2540");
    const QString secFg       = isLight ? QStringLiteral("#334155") : QStringLiteral("#E2E8F0");
    const QString secBrd      = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#2D3F63");
    const QString secHov      = isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#223254");
    const QString secPres     = isLight ? QStringLiteral("#DCE7F7") : QStringLiteral("#162038");

    QString css = QString(
        "QWidget#mnPageRoot { background-color: %1; border: none; }"
        "QWidget#mnPageRoot QWidget#mnToolbarWrap, "
        "QWidget#mnPageRoot QWidget#mnFooterWrap, "
        "QWidget#mnPageRoot QWidget#emptyContainer, "
        "QWidget#mnPageRoot QWidget#emptyScreen { background-color: transparent; border: none; }"
        "QWidget#mnPageRoot QFrame[mnKpiCard=\"true\"], "
        "QWidget#mnPageRoot QFrame[mnCard=\"true\"] { background-color: %2; border: 1px solid %3; border-radius: 10px; }"
        "QWidget#mnPageRoot QFrame[mnDivider=\"true\"] { background-color: %4; border: none; }"
        "QWidget#mnPageRoot QFrame#headerFrame { background-color: %5; border: none; border-bottom: 1px solid %4; }"
    ).arg(canvasBg, cardBg, cardBrd, divider, subtleBg);

    css += QString(
        "QWidget#mnPageRoot QLabel[mnTitle=\"true\"] { color: %1; font-size: 22px; font-weight: 500; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnSubtitle=\"true\"] { color: %2; font-size: 13px; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnKpiKey=\"true\"] { color: %2; font-size: 11px; font-weight: 600; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnKpiVal=\"true\"] { color: %1; font-size: 20px; font-weight: 600; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnKpiAccent=\"blue\"] { color: %3; }"
        "QWidget#mnPageRoot QLabel[mnKpiAlert=\"true\"] { color: %4; }"
        "QWidget#mnPageRoot QLabel[mnKpiSub=\"true\"] { color: %2; font-size: 11px; background: transparent; }"
    ).arg(titleCol, subCol, kpiBlue, kpiAlert);

    css += QString(
        "QWidget#mnPageRoot QLabel[mnSectionTitle=\"true\"] { color: %1; font-size: 15px; font-weight: 600; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnColHeader=\"true\"] { color: %2; font-size: 11px; font-weight: 600; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnRuleNote=\"true\"] { color: %2; font-size: 11px; background: transparent; }"
        "QWidget#mnPageRoot QLabel[mnEmptyHint=\"true\"] { color: %2; font-size: 13px; background: transparent; padding: 36px 16px; }"
        "QWidget#mnPageRoot QLabel[mnCountPill=\"true\"] { background-color: %3; color: %4; border: 1px solid %5; border-radius: 10px; padding: 2px 9px; font-size: 11px; font-weight: 600; }"
    ).arg(titleCol, subCol, pillBg, pillFg, pillBrd);

    const QString focCol  = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#93B4F0");
    const QString priFoc  = isLight ? QStringLiteral("#1E3A8A") : QStringLiteral("#93B4F0");
    const QString disBg   = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E293B");
    const QString disFg   = isLight ? QStringLiteral("#94A3B8") : QStringLiteral("#475569");
    const QString disBrd  = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#263449");

    css += QString(
        "QWidget#mnPageRoot QPushButton[mnScopePill=\"true\"] { background-color: %1; color: %2; border: 1px solid %3; border-radius: 15px; padding: 0 13px; font-size: 12px; font-weight: 600; }"
        "QWidget#mnPageRoot QPushButton[mnScopePill=\"true\"]:hover { border-color: #7695CD; background-color: %4; }"
        "QWidget#mnPageRoot QPushButton[mnScopePill=\"true\"]:checked { background-color: %4; color: %5; border: 1px solid #7695CD; }"
        "QWidget#mnPageRoot QPushButton[mnScopePill=\"true\"]:checked:hover { background-color: %6; border-color: %5; }"
        "QWidget#mnPageRoot QPushButton[mnScopePill=\"true\"]:focus { outline: none; border: 1.5px solid %7; }"
    ).arg(secBg, secFg, secBrd, pillActBg, pillActFg, pillActHov, focCol);

    css += QString(
        "QWidget#mnPageRoot QLineEdit[mnInput=\"true\"] { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 7px; padding: 0 10px; font-size: 12px; }"
        "QWidget#mnPageRoot QLineEdit[mnInput=\"true\"]:focus { border-color: #7695CD; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"] { combobox-popup: 0; background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 7px; padding: 4px 26px 4px 10px; font-size: 12px; font-weight: 600; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"]:hover { border-color: #7695CD; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"]:focus { outline: none; border: 1.5px solid %6; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"]::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 24px; border: none; background: transparent; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"]::down-arrow { image: url(\"%4\"); width: 12px; height: 12px; }"
        "QWidget#mnPageRoot QComboBox[mnCombo=\"true\"] QAbstractItemView { background-color: %5; color: %2; border: 1px solid %3; selection-background-color: #5576B2; selection-color: #FFFFFF; outline: none; }"
    ).arg(inputBg, titleCol, inputBrd, dropArrow, cardBg, focCol);

    css += QString(
        "QWidget#mnPageRoot QPushButton[mnSecondary=\"true\"] { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 13px; font-size: 12px; font-weight: 600; }"
        "QWidget#mnPageRoot QPushButton[mnSecondary=\"true\"]:hover:enabled { background-color: %4; border-color: #7695CD; }"
        "QWidget#mnPageRoot QPushButton[mnSecondary=\"true\"]:pressed:enabled { background-color: %5; }"
        "QWidget#mnPageRoot QPushButton[mnSecondary=\"true\"]:disabled { background-color: %9; color: %10; border-color: %11; }"
        "QWidget#mnPageRoot QPushButton[mnSecondary=\"true\"]:focus { outline: none; border: 1.5px solid %12; }"
        "QWidget#mnPageRoot QPushButton[mnPrimary=\"true\"] { background-color: %6; color: #FFFFFF; border: 1px solid %6; border-radius: 7px; padding: 0 16px; font-size: 12px; font-weight: 600; }"
        "QWidget#mnPageRoot QPushButton[mnPrimary=\"true\"]:hover:enabled { background-color: %7; border-color: %7; }"
        "QWidget#mnPageRoot QPushButton[mnPrimary=\"true\"]:pressed:enabled { background-color: %8; border-color: %8; }"
        "QWidget#mnPageRoot QPushButton[mnPrimary=\"true\"]:disabled { background-color: %9; color: %10; border-color: %11; }"
        "QWidget#mnPageRoot QPushButton[mnPrimary=\"true\"]:focus { outline: none; border: 2px solid %13; }"
    ).arg(secBg, secFg, secBrd, secHov, secPres, priBg, priHov, priPres, disBg, disFg, disBrd, focCol, priFoc);

    css += QString(
        "QWidget#mnPageRoot QListView#listMn { background-color: %1; border: none; outline: none; }"
        "QWidget#mnPageRoot QWidget#mnListViewport { background-color: %1; border: none; }"
    ).arg(cardBg);

    mnPageRoot->setStyleSheet(css);
    if (sharedOffersWidget) {
        sharedOffersWidget->applyModernTheme(isLight);
    }
}

void MasterNodesWidget::changeTheme(bool isLightTheme, QString& theme)
{
    static_cast<MNHolder*>(this->delegate->getRowFactory())->isLightTheme = isLightTheme;
    applyModernTheme(isLightTheme);
    if (lineEditSearchMN) {
        styleLineEditClearButton(lineEditSearchMN);
    }
    if (ui->listMn && ui->listMn->viewport()) {
        ui->listMn->viewport()->update();
    }
}

void MasterNodesWidget::onCreateSharedMNClicked()
{
    openSharedMNWizard({});
}

void MasterNodesWidget::openSharedMNWizard(const std::function<void(SharedMNWizardDialog*)>& configureFn)
{
    QPointer<MasterNodesWidget> self(this);
    QPointer<KRISTATECHGUI> safeWindow(window);
    QPointer<SharedMNWizardDialog> dialog = new SharedMNWizardDialog(walletModel, safeWindow ? static_cast<QWidget*>(safeWindow) : static_cast<QWidget*>(this));
    if (configureFn) {
        configureFn(dialog);
    }
    if (safeWindow) {
        showHideOp(true);
        openDialogWithOpaqueBackgroundY(dialog, safeWindow, 5, 7);
    } else {
        dialog->exec();
    }
    if (dialog) {
        dialog->deleteLater();
    }
    if (!self) return;
    if (mnModel) {
        mnModel->updateMNList();
        updateListState();
    }
    if (sharedOffersWidget) {
        sharedOffersWidget->refreshAll();
    }
}

MasterNodesWidget::~MasterNodesWidget()
{
    delete ui;
}
