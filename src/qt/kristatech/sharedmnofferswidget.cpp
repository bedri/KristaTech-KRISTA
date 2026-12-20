// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmnofferswidget.h"

#include "base58.h"
#include "guiinterface.h"
#include "main.h"
#include "masternode.h"
#include "qt/bitcoinunits.h"
#include "qt/guiutil.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/sharedmnsession.h"
#include "rpc/server.h"
#include "script/standard.h"
#include "wallet/wallet.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr double STALL_RISK_THRESHOLD_DAYS = 7.0;
constexpr int MIN_ELIGIBLE_UTXO_CONFS = 15;

QFont MonoFontOffers()
{
    QFont f(QStringLiteral("Monospace"));
    f.setStyleHint(QFont::TypeWriter);
    return f;
}

bool IsP2PKHOrP2WPKHAddr(const QString& addr)
{
    const CTxDestination dest = DecodeDestination(addr.trimmed().toStdString());
    if (!IsValidDestination(dest)) return false;
    return boost::get<CKeyID>(&dest) != nullptr || boost::get<WitnessV0KeyHash>(&dest) != nullptr;
}

QFrame* MakeSectionCard(QWidget* parent, QVBoxLayout*& bodyOut)
{
    QFrame* card = new QFrame(parent);
    card->setProperty("shmnCard", true);
    QVBoxLayout* lay = new QVBoxLayout(card);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(10);
    bodyOut = lay;
    return card;
}

void StyleMarketTable(QTableWidget* tbl, int rowHeight = 46)
{
    tbl->verticalHeader()->setVisible(false);
    tbl->verticalHeader()->setDefaultSectionSize(rowHeight);
    tbl->horizontalHeader()->setFixedHeight(34);
    tbl->horizontalHeader()->setHighlightSections(false);
    tbl->horizontalHeader()->setStretchLastSection(false);
    tbl->setSelectionMode(QAbstractItemView::NoSelection);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setFocusPolicy(Qt::NoFocus);
    tbl->setAlternatingRowColors(false);
}

QString SourceBadgeLabel(const QString& sourceRaw)
{
    if (sourceRaw == QStringLiteral("p2p")) return QObject::tr("P2P");
    if (sourceRaw == QStringLiteral("imported")) return QObject::tr("İçe Aktarıldı");
    if (sourceRaw == QStringLiteral("local")) return QObject::tr("Yerel");
    return sourceRaw.toUpper();
}

QString FormatRemainingTime(qint64 expSecs)
{
    const qint64 minsLeft = std::max<qint64>(1, expSecs / 60);
    if (minsLeft >= 60) {
        return QObject::tr("%1 sa %2 dk").arg(minsLeft / 60).arg(minsLeft % 60);
    }
    return QObject::tr("%1 dk").arg(minsLeft);
}

QString FormatKristaCompact(qint64 sat)
{
    return BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, sat, false, BitcoinUnits::separatorAlways);
}

qint64 ComputeSlotAmountSat(const UniValue& offer, size_t slotIdx)
{
    const UniValue& slots = find_value(offer, "slots");
    if (slots.isArray() && slotIdx < slots.size()) {
        const UniValue& amtSat = find_value(slots[slotIdx], "amountSat");
        if (amtSat.isNum() && amtSat.get_int64() > 0) {
            return amtSat.get_int64();
        }
        const UniValue& bpsVal = find_value(slots[slotIdx], "shareBps");
        const UniValue& colVal = find_value(offer, "collateralAmountSat");
        if (bpsVal.isNum() && colVal.isNum() && colVal.get_int64() > 0) {
            return static_cast<qint64>((static_cast<unsigned __int128>(colVal.get_int64()) * static_cast<unsigned __int128>(bpsVal.get_int())) / 10000);
        }
    }
    return 0;
}

bool IsPrintableAsciiContact(const QString& s)
{
    for (QChar ch : s) {
        const ushort u = ch.unicode();
        if (u < 0x20 || u > 0x7e) return false;
    }
    return true;
}

void StyleModalDialog(QDialog& dlg, const QWidget* rootContainer)
{
    dlg.setObjectName(QStringLiteral("shmnModalDialog"));
    dlg.setAutoFillBackground(true);
    dlg.setStyleSheet(rootContainer ? rootContainer->styleSheet() : QString());
}

} // namespace

SharedMNOffersWidget::SharedMNOffersWidget(WalletModel* walletModel, QWidget* parent)
    : QWidget(parent),
      m_walletModel(walletModel),
      m_controller(new SharedMNController(walletModel, this)),
      m_refreshDebounceTimer(new QTimer(this))
{
    m_refreshDebounceTimer->setSingleShot(true);
    m_refreshDebounceTimer->setInterval(300);
    connect(m_refreshDebounceTimer, &QTimer::timeout, this, &SharedMNOffersWidget::refreshAll);

    buildUi();
    applyModernTheme(isLightTheme());

    QPointer<SharedMNOffersWidget> self(this);
    m_offerSignalConn = uiInterface.NotifySharedMNOfferChanged.connect([self]() {
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self]() {
            if (self && self->m_refreshDebounceTimer) {
                self->m_refreshDebounceTimer->start();
            }
        }, Qt::QueuedConnection);
    });
}

SharedMNOffersWidget::~SharedMNOffersWidget()
{
    m_offerSignalConn.disconnect();
}

void SharedMNOffersWidget::setWalletModel(WalletModel* model)
{
    m_walletModel = model;
    if (m_controller) {
        m_controller->setWalletModel(model);
    }
}

qint64 SharedMNOffersWidget::resolveActiveCollateralSat() const
{
    int tipHeight = 0;
    {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) {
            tipHeight = std::max(0, chainActive.Height());
        }
    }
    return static_cast<qint64>(CMasternode::GetMasternodeNodeCollateral(tipHeight + 1));
}

void SharedMNOffersWidget::buildUi()
{
    QVBoxLayout* topLay = new QVBoxLayout(this);
    topLay->setContentsMargins(0, 0, 0, 0);
    topLay->setSpacing(0);

    m_rootContainer = new QFrame(this);
    m_rootContainer->setObjectName(QStringLiteral("shmnRootContainer"));
    topLay->addWidget(m_rootContainer, 1);

    QVBoxLayout* mainLay = new QVBoxLayout(m_rootContainer);
    mainLay->setContentsMargins(16, 12, 16, 12);
    mainLay->setSpacing(12);

    // Status Banner (STRICT Qt::PlainText)
    m_lblStatusBanner = new QLabel(m_rootContainer);
    m_lblStatusBanner->setObjectName(QStringLiteral("lblShmnStatusBanner"));
    m_lblStatusBanner->setTextFormat(Qt::PlainText);
    m_lblStatusBanner->setWordWrap(true);
    m_lblStatusBanner->setVisible(false);
    mainLay->addWidget(m_lblStatusBanner);

    // --- Header Bar: 3 Sub-Tabs (left) + Quick Actions (right) ---
    QHBoxLayout* hdrBar = new QHBoxLayout();
    hdrBar->setSpacing(8);

    m_btnTabOffers = new QPushButton(tr("Açık İlanlar (0)"), m_rootContainer);
    m_btnTabOffers->setObjectName(QStringLiteral("btnShmnSubTabOffers"));
    m_btnTabOffers->setProperty("shmnSubTab", true);
    m_btnTabOffers->setCheckable(true);
    m_btnTabOffers->setChecked(true);

    m_btnTabActive = new QPushButton(tr("Aktif Paylaşımlı MN (0)"), m_rootContainer);
    m_btnTabActive->setObjectName(QStringLiteral("btnShmnSubTabActive"));
    m_btnTabActive->setProperty("shmnSubTab", true);
    m_btnTabActive->setCheckable(true);

    m_btnTabSessions = new QPushButton(tr("Oturumlarım & İstekler (0)"), m_rootContainer);
    m_btnTabSessions->setObjectName(QStringLiteral("btnShmnSubTabSessions"));
    m_btnTabSessions->setProperty("shmnSubTab", true);
    m_btnTabSessions->setCheckable(true);

    connect(m_btnTabOffers, &QPushButton::clicked, this, [this]() { setCurrentSubTab(0); });
    connect(m_btnTabActive, &QPushButton::clicked, this, [this]() { setCurrentSubTab(1); });
    connect(m_btnTabSessions, &QPushButton::clicked, this, [this]() { setCurrentSubTab(2); });

    hdrBar->addWidget(m_btnTabOffers);
    hdrBar->addWidget(m_btnTabActive);
    hdrBar->addWidget(m_btnTabSessions);
    hdrBar->addStretch(1);

    m_btnPasteImport = new QPushButton(tr("Kod Yapıştır"), m_rootContainer);
    m_btnPasteImport->setObjectName(QStringLiteral("btnShmnPasteImport"));
    m_btnPasteImport->setProperty("shmnSecondary", true);
    m_btnPasteImport->setToolTip(tr("KTSMOFFER1 veya KTSMJOIN1 paketini yapıştırıp doğrulayarak ekleyin"));

    m_btnImportFile = new QPushButton(tr(".ktsm Aç"), m_rootContainer);
    m_btnImportFile->setObjectName(QStringLiteral("btnShmnImportFile"));
    m_btnImportFile->setProperty("shmnSecondary", true);

    m_btnRefresh = new QPushButton(tr("Yenile"), m_rootContainer);
    m_btnRefresh->setObjectName(QStringLiteral("btnShmnRefresh"));
    m_btnRefresh->setProperty("shmnSecondary", true);

    m_btnOpenWizard = new QPushButton(tr("Sihirbazı Aç"), m_rootContainer);
    m_btnOpenWizard->setObjectName(QStringLiteral("btnShmnOpenWizard"));
    m_btnOpenWizard->setProperty("shmnSecondary", true);

    m_btnQuickPublish = new QPushButton(tr("+ Açık İlan Yayınla"), m_rootContainer);
    m_btnQuickPublish->setObjectName(QStringLiteral("btnShmnQuickPublish"));
    m_btnQuickPublish->setProperty("shmnPrimary", true);

    connect(m_btnPasteImport, &QPushButton::clicked, this, &SharedMNOffersWidget::onPasteImportClicked);
    connect(m_btnImportFile, &QPushButton::clicked, this, &SharedMNOffersWidget::onImportFileClicked);
    connect(m_btnRefresh, &QPushButton::clicked, this, &SharedMNOffersWidget::refreshAll);
    connect(m_btnOpenWizard, &QPushButton::clicked, this, &SharedMNOffersWidget::requestCreateSharedMN);
    connect(m_btnQuickPublish, &QPushButton::clicked, this, &SharedMNOffersWidget::onQuickPublishOfferClicked);

    hdrBar->addWidget(m_btnPasteImport);
    hdrBar->addWidget(m_btnImportFile);
    hdrBar->addWidget(m_btnRefresh);
    hdrBar->addWidget(m_btnOpenWizard);
    hdrBar->addWidget(m_btnQuickPublish);
    mainLay->addLayout(hdrBar);

    m_subStack = new QStackedWidget(m_rootContainer);
    m_subStack->setObjectName(QStringLiteral("shmnSubStack"));
    mainLay->addWidget(m_subStack, 1);

    // =========================================================================
    // Sub-Tab 0: Open Offers Marketplace (Card-based, Default View)
    // =========================================================================
    QWidget* offersPage = new QWidget(m_subStack);
    QVBoxLayout* offersPageLay = new QVBoxLayout(offersPage);
    offersPageLay->setContentsMargins(0, 0, 0, 0);
    offersPageLay->setSpacing(10);

    // Filter Strip Card
    QFrame* filterCard = new QFrame(offersPage);
    filterCard->setProperty("shmnCard", true);
    QVBoxLayout* filterCardLay = new QVBoxLayout(filterCard);
    filterCardLay->setContentsMargins(12, 10, 12, 10);
    filterCardLay->setSpacing(8);

    QHBoxLayout* filterRow = new QHBoxLayout();
    filterRow->setSpacing(8);
    m_editSearch = new QLineEdit(filterCard);
    m_editSearch->setPlaceholderText(tr("İlan ID, koordinatör veya iletişim notu ara..."));
    m_editSearch->setClearButtonEnabled(true);

    m_spinMinOpenSlots = new QSpinBox(filterCard);
    m_spinMinOpenSlots->setRange(0, 4);
    m_spinMinOpenSlots->setSpecialValueText(tr("Tümü"));
    m_spinMinOpenSlots->setPrefix(tr("Min Slot: "));

    m_spinMaxCsvDays = new QSpinBox(filterCard);
    m_spinMaxCsvDays->setRange(0, 90);
    m_spinMaxCsvDays->setSpecialValueText(tr("Tümü"));
    m_spinMaxCsvDays->setPrefix(tr("Maks Kilit: "));
    m_spinMaxCsvDays->setSuffix(tr(" g"));

    m_spinMaxSharePct = new QSpinBox(filterCard);
    m_spinMaxSharePct->setRange(0, 100);
    m_spinMaxSharePct->setSingleStep(5);
    m_spinMaxSharePct->setSpecialValueText(tr("Tümü"));
    m_spinMaxSharePct->setPrefix(tr("Maks Pay: "));
    m_spinMaxSharePct->setSuffix(QStringLiteral("%"));

    m_chkOnlyEligible = new QCheckBox(tr("Sadece Bakiyeme Uygun"), filterCard);
    m_chkOnlyEligible->setObjectName(QStringLiteral("chkShmnOnlyEligible"));

    m_lblWalletEligPill = new QLabel(tr("Cüzdan: kontrol ediliyor..."), filterCard);
    m_lblWalletEligPill->setObjectName(QStringLiteral("lblShmnWalletElig"));
    m_lblWalletEligPill->setProperty("shmnPill", true);
    m_lblWalletEligPill->setTextFormat(Qt::PlainText);

    connect(m_editSearch, &QLineEdit::textChanged, this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMinOpenSlots, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMaxCsvDays, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMaxSharePct, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_chkOnlyEligible, &QCheckBox::toggled, this, &SharedMNOffersWidget::onApplyFilters);

    filterRow->addWidget(m_editSearch, 1);
    filterRow->addWidget(m_spinMinOpenSlots);
    filterRow->addWidget(m_spinMaxCsvDays);
    filterRow->addWidget(m_spinMaxSharePct);
    filterRow->addWidget(m_chkOnlyEligible);
    filterRow->addWidget(m_lblWalletEligPill);
    filterCardLay->addLayout(filterRow);
    offersPageLay->addWidget(filterCard);

    // Scrollable Cards Container
    QScrollArea* offersScroll = new QScrollArea(offersPage);
    offersScroll->setWidgetResizable(true);
    offersScroll->setFrameShape(QFrame::NoFrame);
    offersScroll->setObjectName(QStringLiteral("shmnOffersScroll"));

    m_offersCardsHost = new QWidget(offersScroll);
    m_offersCardsHost->setObjectName(QStringLiteral("shmnOffersCardsHost"));
    m_offersCardsLayout = new QVBoxLayout(m_offersCardsHost);
    m_offersCardsLayout->setContentsMargins(0, 0, 4, 8);
    m_offersCardsLayout->setSpacing(10);

    // Empty state card inside scroll area
    m_offersEmptyState = new QFrame(m_offersCardsHost);
    m_offersEmptyState->setProperty("shmnCard", true);
    QVBoxLayout* emptyLay = new QVBoxLayout(m_offersEmptyState);
    emptyLay->setContentsMargins(28, 34, 28, 34);
    emptyLay->setSpacing(10);
    emptyLay->setAlignment(Qt::AlignCenter);
    QLabel* emptyTitle = new QLabel(tr("Şu anda ağda açık Paylaşımlı MN ilanı bulunmuyor"), m_offersEmptyState);
    emptyTitle->setProperty("shmnTitle", true);
    emptyTitle->setAlignment(Qt::AlignCenter);
    QLabel* emptySub = new QLabel(tr("Kendi ortaklık ilanınızı tek tıkla P2P ağına yayınlayabilir veya bir KTSMOFFER1 kodu yapıştırabilirsiniz."), m_offersEmptyState);
    emptySub->setProperty("shmnSub", true);
    emptySub->setWordWrap(true);
    emptySub->setAlignment(Qt::AlignCenter);
    QHBoxLayout* emptyBtns = new QHBoxLayout();
    emptyBtns->setSpacing(10);
    emptyBtns->setAlignment(Qt::AlignCenter);
    QPushButton* btnEmptyPub = new QPushButton(tr("+ Açık İlan Yayınla"), m_offersEmptyState);
    btnEmptyPub->setProperty("shmnPrimary", true);
    QPushButton* btnEmptyPaste = new QPushButton(tr("İlan Yapıştır (KTSMOFFER1)"), m_offersEmptyState);
    btnEmptyPaste->setProperty("shmnSecondary", true);
    connect(btnEmptyPub, &QPushButton::clicked, this, &SharedMNOffersWidget::onQuickPublishOfferClicked);
    connect(btnEmptyPaste, &QPushButton::clicked, this, &SharedMNOffersWidget::onPasteImportClicked);
    emptyBtns->addWidget(btnEmptyPub);
    emptyBtns->addWidget(btnEmptyPaste);
    emptyLay->addWidget(emptyTitle);
    emptyLay->addWidget(emptySub);
    emptyLay->addLayout(emptyBtns);
    m_offersCardsLayout->addWidget(m_offersEmptyState);
    m_offersCardsLayout->addStretch(1);

    offersScroll->setWidget(m_offersCardsHost);
    offersPageLay->addWidget(offersScroll, 1);
    m_subStack->addWidget(offersPage);

    // =========================================================================
    // Sub-Tab 1: Live On-Chain Shared Masternodes (v3)
    // =========================================================================
    QWidget* activePage = new QWidget(m_subStack);
    QVBoxLayout* activePageLay = new QVBoxLayout(activePage);
    activePageLay->setContentsMargins(0, 0, 0, 0);
    activePageLay->setSpacing(10);

    QVBoxLayout* activeCardLay = nullptr;
    QFrame* activeCard = MakeSectionCard(activePage, activeCardLay);
    QLabel* lblActiveTitle = new QLabel(tr("Ağdaki Aktif Paylaşımlı Masternode'lar (KTDIP3 v3)"), activeCard);
    lblActiveTitle->setProperty("shmnTitle", true);
    activeCardLay->addWidget(lblActiveTitle);

    m_tblActiveShared = new QTableWidget(0, 6, activeCard);
    m_tblActiveShared->setObjectName(QStringLiteral("tblActiveSharedMNs"));
    m_tblActiveShared->setHorizontalHeaderLabels({
        tr("ProTxHash / Servis"), tr("Durum"), tr("Pay Dağılımı"),
        tr("Benim Payım"), tr("CTV Kilit"), tr("Hızlı İşlemler")
    });
    StyleMarketTable(m_tblActiveShared, 44);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(1, 105);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(3, 130);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(4, 125);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(5, 275);
    activeCardLay->addWidget(m_tblActiveShared, 1);

    m_activeEmptyState = new QFrame(activeCard);
    QVBoxLayout* aEmptyLay = new QVBoxLayout(m_activeEmptyState);
    aEmptyLay->setContentsMargins(16, 20, 16, 20);
    QLabel* aEmptyLbl = new QLabel(tr("Zincirde henüz kayıtlı v3 Paylaşımlı Masternode yok."), m_activeEmptyState);
    aEmptyLbl->setProperty("shmnSub", true);
    aEmptyLbl->setAlignment(Qt::AlignCenter);
    aEmptyLay->addWidget(aEmptyLbl);
    activeCardLay->addWidget(m_activeEmptyState);
    activePageLay->addWidget(activeCard, 1);
    m_subStack->addWidget(activePage);

    // =========================================================================
    // Sub-Tab 2: Incoming/Outgoing Join Requests & Saved Local Sessions
    // =========================================================================
    QScrollArea* sessionsScroll = new QScrollArea(m_subStack);
    sessionsScroll->setWidgetResizable(true);
    sessionsScroll->setFrameShape(QFrame::NoFrame);
    QWidget* sessionsHost = new QWidget(sessionsScroll);
    QVBoxLayout* sessLay = new QVBoxLayout(sessionsHost);
    sessLay->setContentsMargins(0, 0, 4, 8);
    sessLay->setSpacing(12);

    // Incoming Join Requests (for Coordinator)
    QVBoxLayout* inLay = nullptr;
    m_incomingCard = MakeSectionCard(sessionsHost, inLay);
    QLabel* lblInTitle = new QLabel(tr("Gelen Katılım İstekleri (İlanlarınıza Başvuranlar)"), m_incomingCard);
    lblInTitle->setProperty("shmnTitle", true);
    inLay->addWidget(lblInTitle);

    m_tblIncomingJoins = new QTableWidget(0, 6, m_incomingCard);
    m_tblIncomingJoins->setObjectName(QStringLiteral("tblIncomingJoinRequests"));
    m_tblIncomingJoins->setHorizontalHeaderLabels({
        tr("İlan"), tr("Slot / Pay"), tr("Fon Kanıtı UTXO"),
        tr("Katılımcı / Ödül Adresi"), tr("İletişim Notu"), tr("İşlem")
    });
    StyleMarketTable(m_tblIncomingJoins, 48);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tblIncomingJoins->setColumnWidth(0, 110);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblIncomingJoins->setColumnWidth(1, 145);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblIncomingJoins->setColumnWidth(2, 165);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_tblIncomingJoins->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_tblIncomingJoins->setColumnWidth(5, 195);
    m_tblIncomingJoins->setMinimumHeight(130);
    inLay->addWidget(m_tblIncomingJoins);
    m_incomingCard->setVisible(false);
    sessLay->addWidget(m_incomingCard);

    // Outgoing Join Requests (for Co-Owner)
    QVBoxLayout* outLay = nullptr;
    m_outgoingCard = MakeSectionCard(sessionsHost, outLay);
    QLabel* lblOutTitle = new QLabel(tr("Gönderdiğim Katılım İstekleri"), m_outgoingCard);
    lblOutTitle->setProperty("shmnTitle", true);
    outLay->addWidget(lblOutTitle);

    m_tblOutgoingJoins = new QTableWidget(0, 5, m_outgoingCard);
    m_tblOutgoingJoins->setObjectName(QStringLiteral("tblOutgoingJoinRequests"));
    m_tblOutgoingJoins->setHorizontalHeaderLabels({
        tr("İlan"), tr("Slot / Pay"), tr("Kalan Süre"), tr("İletişim Notu"), tr("İşlem")
    });
    StyleMarketTable(m_tblOutgoingJoins, 44);
    m_tblOutgoingJoins->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tblOutgoingJoins->setColumnWidth(0, 120);
    m_tblOutgoingJoins->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblOutgoingJoins->setColumnWidth(1, 170);
    m_tblOutgoingJoins->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblOutgoingJoins->setColumnWidth(2, 110);
    m_tblOutgoingJoins->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_tblOutgoingJoins->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_tblOutgoingJoins->setColumnWidth(4, 150);
    m_tblOutgoingJoins->setMinimumHeight(120);
    outLay->addWidget(m_tblOutgoingJoins);
    m_outgoingCard->setVisible(false);
    sessLay->addWidget(m_outgoingCard);

    // Local Saved Sessions
    QVBoxLayout* draftsLay = nullptr;
    m_draftsCard = MakeSectionCard(sessionsHost, draftsLay);
    QLabel* lblDraftsTitle = new QLabel(tr("Yerel Shared MN Oturumlarım"), m_draftsCard);
    lblDraftsTitle->setProperty("shmnTitle", true);
    draftsLay->addWidget(lblDraftsTitle);

    m_tblLocalDrafts = new QTableWidget(0, 4, m_draftsCard);
    m_tblLocalDrafts->setObjectName(QStringLiteral("tblLocalSharedDrafts"));
    m_tblLocalDrafts->setHorizontalHeaderLabels({tr("Oturum"), tr("Rol"), tr("Aşama"), tr("İşlem")});
    StyleMarketTable(m_tblLocalDrafts, 44);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(1, 130);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(2, 140);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(3, 215);
    m_tblLocalDrafts->setMinimumHeight(140);
    draftsLay->addWidget(m_tblLocalDrafts);
    m_draftsCard->setVisible(false);
    sessLay->addWidget(m_draftsCard);

    m_sessionsEmptyState = new QFrame(sessionsHost);
    m_sessionsEmptyState->setProperty("shmnCard", true);
    QVBoxLayout* seLay = new QVBoxLayout(m_sessionsEmptyState);
    seLay->setContentsMargins(24, 28, 24, 28);
    QLabel* seLbl = new QLabel(tr("Henüz bekleyen katılım isteği veya kayıtlı Shared MN oturumu bulunmuyor."), m_sessionsEmptyState);
    seLbl->setProperty("shmnSub", true);
    seLbl->setAlignment(Qt::AlignCenter);
    seLay->addWidget(seLbl);
    sessLay->addWidget(m_sessionsEmptyState);

    sessLay->addStretch(1);
    sessionsScroll->setWidget(sessionsHost);
    m_subStack->addWidget(sessionsScroll);

    for (QPushButton* btn : m_rootContainer->findChildren<QPushButton*>()) {
        btn->setCursor(Qt::PointingHandCursor);
    }

    setCurrentSubTab(0);
}

int SharedMNOffersWidget::currentSubTabIndex() const
{
    return m_subStack ? m_subStack->currentIndex() : 0;
}

void SharedMNOffersWidget::setCurrentSubTab(int index)
{
    const int clamped = std::max(0, std::min(2, index));
    if (m_subStack) m_subStack->setCurrentIndex(clamped);
    if (m_btnTabOffers) m_btnTabOffers->setChecked(clamped == 0);
    if (m_btnTabActive) m_btnTabActive->setChecked(clamped == 1);
    if (m_btnTabSessions) m_btnTabSessions->setChecked(clamped == 2);
}

void SharedMNOffersWidget::updateSubTabBadges()
{
    if (m_btnTabOffers) {
        m_btnTabOffers->setText(tr("Açık İlanlar (%1)").arg(m_lastOpenOffersCount));
    }
    if (m_btnTabActive) {
        m_btnTabActive->setText(tr("Aktif Paylaşımlı MN (%1)").arg(m_lastActiveSharedCount));
    }
    if (m_btnTabSessions) {
        const int totalSessionsAndJoins = m_lastIncomingJoinsCount + m_lastOutgoingJoinsCount + m_lastLocalDraftsCount;
        if (m_lastIncomingJoinsCount > 0) {
            m_btnTabSessions->setText(tr("Oturumlar & İstekler (%1 • %2 yeni)").arg(totalSessionsAndJoins).arg(m_lastIncomingJoinsCount));
        } else {
            m_btnTabSessions->setText(tr("Oturumlar & İstekler (%1)").arg(totalSessionsAndJoins));
        }
    }
    Q_EMIT countsUpdated(m_lastActiveSharedCount, m_lastOpenOffersCount);
    Q_EMIT incomingRequestsCountUpdated(m_lastIncomingJoinsCount);
}

void SharedMNOffersWidget::refreshAll()
{
    reloadLocalDrafts();

    QPointer<SharedMNOffersWidget> self(this);
    m_controller->listSpendableUtxos(MIN_ELIGIBLE_UTXO_CONFS, [self](bool ok, const UniValue& res, const QString&) {
        if (!self) return;
        self->m_eligibleUtxos.clear();
        if (ok && res.isArray()) {
            for (size_t i = 0; i < res.size(); ++i) {
                const UniValue& u = res[i];
                const bool spendable = find_value(u, "spendable").isBool() ? find_value(u, "spendable").get_bool() : true;
                if (!spendable) continue;
                const QString addr = QString::fromStdString(find_value(u, "address").get_str());
                if (!IsP2PKHOrP2WPKHAddr(addr)) continue;
                CAmount sat = 0;
                try {
                    sat = AmountFromValue(find_value(u, "amount"));
                } catch (...) {
                    continue;
                }
                EligibleUtxoItem item;
                item.txid = QString::fromStdString(find_value(u, "txid").get_str());
                item.vout = find_value(u, "vout").get_int();
                item.amountSat = static_cast<qint64>(sat);
                item.confs = find_value(u, "confirmations").get_int();
                item.address = addr;
                self->m_eligibleUtxos.append(item);
            }
            std::sort(self->m_eligibleUtxos.begin(), self->m_eligibleUtxos.end(),
                      [](const EligibleUtxoItem& a, const EligibleUtxoItem& b) {
                          return a.amountSat > b.amountSat;
                      });
        }
        self->updateWalletEligibilityPill();
        self->renderFilteredOffers();
    });

    m_controller->protxListDetailed([self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (ok && res.isArray()) {
            self->populateActiveSharedMNsFromJson(res);
        } else if (!ok) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
        }
    });

    m_controller->listOffers([self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (ok && res.isArray()) {
            self->populateOffersFromJson(res);
        } else if (!ok) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
        }
    });

    m_controller->listJoinRequests(QString(), [self](bool ok, const UniValue& res, const QString&) {
        if (!self) return;
        if (ok && res.isArray()) {
            self->populateJoinRequestsFromJson(res);
        }
    });
}

qint64 SharedMNOffersWidget::largestEligibleUtxoSat() const
{
    qint64 maxSat = 0;
    for (const auto& u : m_eligibleUtxos) {
        if (u.amountSat > maxSat) maxSat = u.amountSat;
    }
    return maxSat;
}

QVector<SharedMNOffersWidget::EligibleUtxoItem> SharedMNOffersWidget::filterUtxosForAmount(qint64 minSat) const
{
    QVector<EligibleUtxoItem> out;
    for (const auto& u : m_eligibleUtxos) {
        if (u.amountSat >= minSat) out.append(u);
    }
    return out;
}

void SharedMNOffersWidget::updateWalletEligibilityPill()
{
    if (!m_lblWalletEligPill) return;
    const qint64 maxSat = largestEligibleUtxoSat();
    if (m_eligibleUtxos.isEmpty()) {
        m_lblWalletEligPill->setText(tr("Uygun UTXO (≥15 onay): Yok"));
    } else {
        m_lblWalletEligPill->setText(tr("En büyük UTXO: %1 (%2 adet)")
                                         .arg(FormatKristaCompact(maxSat))
                                         .arg(m_eligibleUtxos.size()));
    }
}

void SharedMNOffersWidget::reloadLocalDrafts()
{
    if (!m_tblLocalDrafts || !m_draftsCard) return;
    const QVector<SharedMNSession> drafts = SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId());
    m_tblLocalDrafts->setRowCount(0);
    for (const SharedMNSession& s : drafts) {
        if (!s.protx.proTxHash.isEmpty() && s.stage == SharedMNStage::Active) {
            continue;
        }
        const int r = m_tblLocalDrafts->rowCount();
        m_tblLocalDrafts->insertRow(r);
        QString label = QStringLiteral("%1 (%2/%3 ortak)").arg(s.sessionId.left(10)).arg(s.participants.size()).arg(s.totalSlots);
        if (!s.offerId.isEmpty()) {
            label += tr(" • İlan: %1").arg(s.offerId.left(8));
        }
        m_tblLocalDrafts->setItem(r, 0, new QTableWidgetItem(label));
        m_tblLocalDrafts->setItem(r, 1, new QTableWidgetItem(SharedMNSession::roleToString(s.role)));
        m_tblLocalDrafts->setItem(r, 2, new QTableWidgetItem(SharedMNSession::stageToString(s.stage)));

        QWidget* actWrap = new QWidget(m_tblLocalDrafts);
        QHBoxLayout* actLay = new QHBoxLayout(actWrap);
        actLay->setContentsMargins(4, 4, 4, 4);
        actLay->setSpacing(6);
        QPushButton* btnResume = new QPushButton(tr("Devam Et"), actWrap);
        btnResume->setProperty("shmnPrimary", true);
        btnResume->setCursor(Qt::PointingHandCursor);
        QPushButton* btnDel = new QPushButton(tr("Sil"), actWrap);
        btnDel->setProperty("shmnDanger", true);
        btnDel->setCursor(Qt::PointingHandCursor);
        const QString sid = s.sessionId;
        connect(btnResume, &QPushButton::clicked, this, [this, sid]() {
            Q_EMIT requestResumeSession(sid);
        });
        connect(btnDel, &QPushButton::clicked, this, [this, sid]() {
            if (!showThemedConfirm(this, tr("Oturumu Sil?"),
                                   tr("Seçili Shared MN oturum kaydı (%1) yerel diskten kaldırılacak. Devam edilsin mi?").arg(sid.left(8)),
                                   tr("Sil"), tr("İptal"), /*isDanger=*/true)) {
                return;
            }
            SharedMNSessionStore::removeSession(sid);
            reloadLocalDrafts();
        });
        actLay->addWidget(btnResume);
        actLay->addWidget(btnDel);
        m_tblLocalDrafts->setCellWidget(r, 3, actWrap);
    }
    m_lastLocalDraftsCount = m_tblLocalDrafts->rowCount();
    m_draftsCard->setVisible(m_lastLocalDraftsCount > 0);
    if (m_sessionsEmptyState) {
        m_sessionsEmptyState->setVisible(m_lastIncomingJoinsCount == 0 && m_lastOutgoingJoinsCount == 0 && m_lastLocalDraftsCount == 0);
    }
    updateSubTabBadges();
}

void SharedMNOffersWidget::populateActiveSharedMNsFromJson(const UniValue& protxListJson)
{
    if (!m_tblActiveShared || !protxListJson.isArray()) return;
    m_tblActiveShared->setRowCount(0);

    const QVector<SharedMNSession> savedSessions =
        SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId());
    int tipHeight = 0;
    {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) tipHeight = chainActive.Height();
    }

    int count = 0;
    for (size_t i = 0; i < protxListJson.size(); ++i) {
        const UniValue& mn = protxListJson[i];
        const UniValue& payees = find_value(mn, "payees");
        const bool isSharedFlag = find_value(mn, "shared").isBool() && find_value(mn, "shared").get_bool();
        if ((!payees.isArray() || payees.size() <= 1) && !isSharedFlag) {
            continue;
        }
        ++count;
        const QString proTx = QString::fromStdString(find_value(mn, "proTxHash").get_str());
        const QString colHash = QString::fromStdString(find_value(mn, "collateralHash").get_str());
        const int colIdx = find_value(mn, "collateralIndex").isNum() ? find_value(mn, "collateralIndex").get_int() : -1;
        const QString service = QString::fromStdString(find_value(mn, "service").get_str());
        const bool isValid = find_value(mn, "valid").isBool() && find_value(mn, "valid").get_bool();
        const int banHeight = find_value(mn, "PoSeBanHeight").isNum() ? find_value(mn, "PoSeBanHeight").get_int() : -1;

        QStringList shareStrs;
        int myBps = 0;
        if (payees.isArray()) {
            for (size_t j = 0; j < payees.size(); ++j) {
                const QString addr = QString::fromStdString(find_value(payees[j], "address").get_str());
                const int bps = find_value(payees[j], "shareBps").isNum() ? find_value(payees[j], "shareBps").get_int() : 0;
                shareStrs.append(QStringLiteral("%1%").arg(QString::number(bps / 100.0, 'f', 0)));
                if (pwalletMain && !addr.isEmpty()) {
                    const CTxDestination dest = DecodeDestination(addr.toStdString());
                    if (IsValidDestination(dest) && ::IsMine(*pwalletMain, GetScriptForDestination(dest)) == ISMINE_SPENDABLE) {
                        myBps += bps;
                    }
                }
            }
        }

        QString matchedSessionId;
        int csvBlocksRemaining = -1;
        for (const SharedMNSession& s : savedSessions) {
            const bool matchProtx = !s.protx.proTxHash.isEmpty() && s.protx.proTxHash.compare(proTx, Qt::CaseInsensitive) == 0;
            const bool matchCol = !s.colTxid.isEmpty() && s.colVout == colIdx && s.colTxid.compare(colHash, Qt::CaseInsensitive) == 0;
            if (matchProtx || matchCol) {
                matchedSessionId = s.sessionId;
                const int regHeight = find_value(mn, "registeredHeight").isNum() ? find_value(mn, "registeredHeight").get_int() : 0;
                if (regHeight > 0 && tipHeight >= regHeight) {
                    const int confsApprox = tipHeight - regHeight + 1;
                    csvBlocksRemaining = std::max(0, static_cast<int>(s.csvLock) - confsApprox);
                }
                break;
            }
        }

        const int r = m_tblActiveShared->rowCount();
        m_tblActiveShared->insertRow(r);
        QTableWidgetItem* txItem = new QTableWidgetItem(QStringLiteral("%1... (%2)").arg(proTx.left(12), service));
        txItem->setFont(MonoFontOffers());
        m_tblActiveShared->setItem(r, 0, txItem);
        m_tblActiveShared->setItem(r, 1, new QTableWidgetItem(isValid ? tr("ENABLED") : (banHeight >= 0 ? tr("POSE_BAN") : tr("INACTIVE"))));
        m_tblActiveShared->setItem(r, 2, new QTableWidgetItem(QStringLiteral("%1 ortak (%2)").arg(payees.size()).arg(shareStrs.join(QStringLiteral("/")))));
        m_tblActiveShared->setItem(r, 3, new QTableWidgetItem(myBps > 0 ? tr("%1% (%2 bps)").arg(QString::number(myBps / 100.0, 'f', 1)).arg(myBps) : tr("Salt Okunur")));
        m_tblActiveShared->setItem(r, 4, new QTableWidgetItem(csvBlocksRemaining >= 0 ? tr("%1 blok kaldı").arg(csvBlocksRemaining) : QStringLiteral("--")));

        if (myBps > 0 || !matchedSessionId.isEmpty()) {
            QWidget* actWrap = new QWidget(m_tblActiveShared);
            QHBoxLayout* actLay = new QHBoxLayout(actWrap);
            actLay->setContentsMargins(4, 4, 4, 4);
            actLay->setSpacing(6);
            QPushButton* btnRot = new QPushButton(tr("Op Değiştir"), actWrap);
            QPushButton* btnCoop = new QPushButton(tr("Ortak Çıkış"), actWrap);
            QPushButton* btnCtv = new QPushButton(tr("CTV Çıkış"), actWrap);
            btnRot->setProperty("shmnSecondary", true);
            btnCoop->setProperty("shmnSecondary", true);
            btnCtv->setProperty("shmnSecondary", true);
            btnRot->setCursor(Qt::PointingHandCursor);
            btnCoop->setCursor(Qt::PointingHandCursor);
            btnCtv->setCursor(Qt::PointingHandCursor);
            connect(btnRot, &QPushButton::clicked, this, [this, proTx, colHash, colIdx]() {
                Q_EMIT requestManageActiveSharedMN(proTx, colHash, colIdx, static_cast<int>(SharedMNStage::RotateOperator));
            });
            connect(btnCoop, &QPushButton::clicked, this, [this, proTx, colHash, colIdx]() {
                Q_EMIT requestManageActiveSharedMN(proTx, colHash, colIdx, static_cast<int>(SharedMNStage::CoopExit));
            });
            connect(btnCtv, &QPushButton::clicked, this, [this, proTx, colHash, colIdx]() {
                Q_EMIT requestManageActiveSharedMN(proTx, colHash, colIdx, static_cast<int>(SharedMNStage::CtvExit));
            });
            actLay->addWidget(btnRot);
            actLay->addWidget(btnCoop);
            actLay->addWidget(btnCtv);
            m_tblActiveShared->setCellWidget(r, 5, actWrap);
        } else {
            m_tblActiveShared->setItem(r, 5, new QTableWidgetItem(tr("Ortaklık yok (Salt Okunur)")));
        }
    }

    m_lastActiveSharedCount = count;
    m_tblActiveShared->setVisible(count > 0);
    if (m_activeEmptyState) m_activeEmptyState->setVisible(count == 0);
    updateSubTabBadges();
}

void SharedMNOffersWidget::populateOffersFromJson(const UniValue& offersJson)
{
    m_cachedOffersJson = offersJson.isArray() ? offersJson : UniValue(UniValue::VARR);
    renderFilteredOffers();
}

void SharedMNOffersWidget::populateJoinRequestsFromJson(const UniValue& joinsJson)
{
    m_cachedJoinsJson = joinsJson.isArray() ? joinsJson : UniValue(UniValue::VARR);
    renderJoinRequests();
}

void SharedMNOffersWidget::onApplyFilters()
{
    renderFilteredOffers();
}

qint64 SharedMNOffersWidget::minCoOwnerSlotAmountSat(const UniValue& offer) const
{
    qint64 minSat = 0;
    const UniValue& slots = find_value(offer, "slots");
    if (slots.isArray()) {
        for (size_t s = 1; s < slots.size(); ++s) {
            const qint64 amt = ComputeSlotAmountSat(offer, s);
            if (amt > 0 && (minSat == 0 || amt < minSat)) minSat = amt;
        }
    }
    return minSat;
}

void SharedMNOffersWidget::renderFilteredOffers()
{
    if (!m_offersCardsLayout || !m_offersCardsHost) return;

    for (QFrame* card : m_renderedOfferCards) {
        m_offersCardsLayout->removeWidget(card);
        card->deleteLater();
    }
    m_renderedOfferCards.clear();
    m_renderedOfferStallWarnings.clear();
    m_renderedOfferContactLabels.clear();

    const QString search = m_editSearch ? m_editSearch->text().trimmed().toLower() : QString();
    const int minOpen = m_spinMinOpenSlots ? m_spinMinOpenSlots->value() : 0;
    const int maxCsvDays = m_spinMaxCsvDays ? m_spinMaxCsvDays->value() : 0;
    const int maxSharePct = m_spinMaxSharePct ? m_spinMaxSharePct->value() : 0;
    const bool onlyEligible = m_chkOnlyEligible && m_chkOnlyEligible->isChecked();
    const qint64 myMaxUtxoSat = largestEligibleUtxoSat();

    int totalVisible = 0;
    for (size_t i = 0; i < m_cachedOffersJson.size(); ++i) {
        const UniValue& offer = m_cachedOffersJson[i];
        if (!offer.isObject()) continue;

        const QString offerId = QString::fromStdString(find_value(offer, "offerId").get_str());
        const QString source = QString::fromStdString(find_value(offer, "source").get_str());
        const QString coordPk = QString::fromStdString(find_value(offer, "coordinatorPubKey").get_str());
        const bool isMine = find_value(offer, "isMine").isBool() && find_value(offer, "isMine").get_bool();
        const int totalSlots = find_value(offer, "totalSlots").get_int();
        const int openSlots = find_value(offer, "openSlots").get_int();
        const int adminM = find_value(offer, "adminM").isNum() ? find_value(offer, "adminM").get_int() : (totalSlots / 2 + 1);
        const qint64 csvLock = find_value(offer, "csvLock").get_int64();
        const double csvDays = find_value(offer, "csvLockDays").get_real();
        const qint64 expSecs = find_value(offer, "expiresInSecs").get_int64();
        const int joinCount = find_value(offer, "joinRequestCount").isNum() ? find_value(offer, "joinRequestCount").get_int() : 0;
        const QString contact = QString::fromStdString(find_value(offer, "contact").get_str());
        const qint64 minSlotSat = minCoOwnerSlotAmountSat(offer);

        if (minOpen > 0 && openSlots < minOpen) continue;
        if (maxCsvDays > 0 && csvDays > static_cast<double>(maxCsvDays)) continue;

        int minCoOwnerBps = 10000;
        const UniValue& slots = find_value(offer, "slots");
        if (slots.isArray()) {
            for (size_t s = 1; s < slots.size(); ++s) {
                const int bps = find_value(slots[s], "shareBps").get_int();
                if (bps < minCoOwnerBps) minCoOwnerBps = bps;
            }
        }
        if (maxSharePct > 0 && (static_cast<double>(minCoOwnerBps) / 100.0) > static_cast<double>(maxSharePct)) {
            continue;
        }
        if (onlyEligible && !isMine && (minSlotSat <= 0 || myMaxUtxoSat < minSlotSat)) {
            continue;
        }
        if (!search.isEmpty()) {
            const bool match = offerId.toLower().contains(search) ||
                               coordPk.toLower().contains(search) ||
                               contact.toLower().contains(search);
            if (!match) continue;
        }

        // Build visual Offer Card
        QFrame* card = new QFrame(m_offersCardsHost);
        card->setProperty("shmnOfferCard", true);
        QVBoxLayout* cardLay = new QVBoxLayout(card);
        cardLay->setContentsMargins(16, 13, 16, 13);
        cardLay->setSpacing(9);

        // Card Row 1: Badges + Title + Remaining Time
        QHBoxLayout* row1 = new QHBoxLayout();
        row1->setSpacing(8);

        QLabel* srcBadge = new QLabel(SourceBadgeLabel(source), card);
        srcBadge->setTextFormat(Qt::PlainText);
        srcBadge->setProperty("shmnPill", true);
        row1->addWidget(srcBadge);

        if (isMine) {
            QLabel* mineBadge = new QLabel(tr("Benim İlanım"), card);
            mineBadge->setTextFormat(Qt::PlainText);
            mineBadge->setProperty("shmnAccentPill", true);
            row1->addWidget(mineBadge);
        }

        QString titleStr = tr("%1 Ortaklı MN • %2 Açık Slot").arg(totalSlots).arg(openSlots);
        if (minSlotSat > 0) {
            titleStr += tr(" • %1'den").arg(FormatKristaCompact(minSlotSat));
        }
        QLabel* lblTitle = new QLabel(titleStr, card);
        lblTitle->setTextFormat(Qt::PlainText);
        lblTitle->setProperty("shmnCardTitle", true);
        row1->addWidget(lblTitle);

        QLabel* lblProof = new QLabel(tr("✓ Fon Kanıtlı"), card);
        lblProof->setProperty("shmnOkBadge", true);
        row1->addWidget(lblProof);

        if (isMine && joinCount > 0) {
            QLabel* lblReqCount = new QLabel(tr("%1 Katılım İsteği").arg(joinCount), card);
            lblReqCount->setProperty("shmnWarnBadge", true);
            row1->addWidget(lblReqCount);
        }

        row1->addStretch(1);

        QLabel* lblExp = new QLabel(tr("⏱ %1").arg(FormatRemainingTime(expSecs)), card);
        lblExp->setTextFormat(Qt::PlainText);
        lblExp->setProperty("shmnSub", true);
        row1->addWidget(lblExp);
        cardLay->addLayout(row1);

        // Card Row 2: Visual Slot Chips
        QHBoxLayout* slotChipsRow = new QHBoxLayout();
        slotChipsRow->setSpacing(6);
        if (slots.isArray()) {
            for (size_t s = 0; s < slots.size(); ++s) {
                const int bps = find_value(slots[s], "shareBps").get_int();
                const qint64 slotSat = ComputeSlotAmountSat(offer, s);
                const QString pctStr = QString::number(bps / 100.0, 'f', (bps % 100 == 0) ? 0 : 1);
                QString chipText = (s == 0)
                    ? tr("Koord. %%1").arg(pctStr)
                    : tr("Slot %1: %%2").arg(s).arg(pctStr);
                if (slotSat > 0) {
                    chipText += QStringLiteral(" (%1)").arg(FormatKristaCompact(slotSat));
                }
                QLabel* chip = new QLabel(chipText, card);
                chip->setTextFormat(Qt::PlainText);
                chip->setProperty(s == 0 ? "shmnSlotCoord" : "shmnSlotOpen", true);
                slotChipsRow->addWidget(chip);
            }
        }
        slotChipsRow->addStretch(1);
        cardLay->addLayout(slotChipsRow);

        // Card Row 3: Rules, Eligibility & Safe PlainText Contact
        QHBoxLayout* row3 = new QHBoxLayout();
        row3->setSpacing(10);

        QLabel* lblAdmin = new QLabel(tr("Yönetici: %1/%2").arg(adminM).arg(totalSlots), card);
        lblAdmin->setTextFormat(Qt::PlainText);
        lblAdmin->setProperty("shmnSub", true);
        row3->addWidget(lblAdmin);

        const bool stallWarn = (csvDays > STALL_RISK_THRESHOLD_DAYS);
        QLabel* lblCsv = new QLabel(tr("Acil Kilit: %1 blok (%2 g)").arg(csvLock).arg(QString::number(csvDays, 'f', 1)), card);
        lblCsv->setTextFormat(Qt::PlainText);
        lblCsv->setProperty("shmnSub", true);
        row3->addWidget(lblCsv);

        if (stallWarn) {
            QLabel* lblWarn = new QLabel(tr("⚠ Uzun Kilit Riski"), card);
            lblWarn->setProperty("shmnWarnBadge", true);
            lblWarn->setToolTip(tr("Eş-sahiplerden biri yanıt vermezse fonlar %1 gün boyunca CTV kilidinde kalabilir.").arg(QString::number(csvDays, 'f', 1)));
            row3->addWidget(lblWarn);
        }

        if (!isMine && minSlotSat > 0) {
            const bool eligible = (myMaxUtxoSat >= minSlotSat);
            QLabel* lblElig = new QLabel(
                eligible
                    ? tr("✓ Bakiyeniz Uygun")
                    : tr("Min %1 tek UTXO (≥15 onay)").arg(FormatKristaCompact(minSlotSat)),
                card);
            lblElig->setTextFormat(Qt::PlainText);
            lblElig->setProperty(eligible ? "shmnOkBadge" : "shmnSub", true);
            row3->addWidget(lblElig);
        }

        row3->addStretch(1);

        QLabel* lblCoord = new QLabel(QStringLiteral("ID: %1 • %2...").arg(offerId.left(8), coordPk.left(10)), card);
        lblCoord->setFont(MonoFontOffers());
        lblCoord->setTextFormat(Qt::PlainText);
        lblCoord->setProperty("shmnSub", true);
        row3->addWidget(lblCoord);
        cardLay->addLayout(row3);

        // Card Row 4: Contact (STRICT Qt::PlainText) + Actions
        QHBoxLayout* row4 = new QHBoxLayout();
        row4->setSpacing(8);

        QLabel* lblContactPrefix = new QLabel(tr("İletişim:"), card);
        lblContactPrefix->setProperty("shmnSub", true);
        row4->addWidget(lblContactPrefix);

        QLabel* lblContact = new QLabel(card);
        lblContact->setTextFormat(Qt::PlainText);
        lblContact->setText(contact.isEmpty() ? QStringLiteral("--") : contact);
        lblContact->setWordWrap(false);
        row4->addWidget(lblContact, 1);

        const UniValue offerCopy = offer;
        if (isMine) {
            QPushButton* btnViewReqs = new QPushButton(tr("İstekleri Gör (%1)").arg(joinCount), card);
            btnViewReqs->setProperty("shmnPrimary", true);
            btnViewReqs->setCursor(Qt::PointingHandCursor);
            connect(btnViewReqs, &QPushButton::clicked, this, [this]() { setCurrentSubTab(2); });

            QPushButton* btnCancel = new QPushButton(tr("İlanı İptal Et"), card);
            btnCancel->setProperty("shmnDanger", true);
            btnCancel->setCursor(Qt::PointingHandCursor);
            connect(btnCancel, &QPushButton::clicked, this, [this, offerId]() { cancelOwnedOffer(offerId); });

            row4->addWidget(btnViewReqs);
            row4->addWidget(btnCancel);
        } else {
            QPushButton* btnQuickJoin = new QPushButton(tr("Tek Tıkla Katıl"), card);
            btnQuickJoin->setProperty("shmnPrimary", true);
            btnQuickJoin->setCursor(Qt::PointingHandCursor);
            connect(btnQuickJoin, &QPushButton::clicked, this, [this, offerCopy]() { openQuickJoinDialog(offerCopy); });

            QPushButton* btnWizardJoin = new QPushButton(tr("Sihirbazda Aç"), card);
            btnWizardJoin->setProperty("shmnSecondary", true);
            btnWizardJoin->setCursor(Qt::PointingHandCursor);
            connect(btnWizardJoin, &QPushButton::clicked, this, [this, offerCopy, offerId]() {
                QPointer<SharedMNOffersWidget> self(this);
                m_controller->getOffer(offerId, [self, offerCopy](bool ok, const UniValue& res, const QString&) {
                    if (!self) return;
                    const QString pkg = (ok && res.isObject() && find_value(res, "package").isStr())
                        ? QString::fromStdString(find_value(res, "package").get_str())
                        : QString();
                    Q_EMIT self->requestJoinOffer(offerCopy, pkg);
                });
            });

            row4->addWidget(btnQuickJoin);
            row4->addWidget(btnWizardJoin);
        }

        QPushButton* btnCopy = new QPushButton(tr("Kopyala"), card);
        btnCopy->setProperty("shmnSecondary", true);
        btnCopy->setCursor(Qt::PointingHandCursor);
        connect(btnCopy, &QPushButton::clicked, this, [this, offerId]() {
            QPointer<SharedMNOffersWidget> self(this);
            m_controller->getOffer(offerId, [self](bool ok, const UniValue& res, const QString& err) {
                if (!self) return;
                if (!ok || !res.isObject()) {
                    self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
                    return;
                }
                const QString pkg = QString::fromStdString(find_value(res, "package").get_str());
                if (!pkg.isEmpty()) {
                    GUIUtil::setSensitiveClipboard(pkg);
                    self->setStatusMessage(tr("KTSMOFFER1 ilan paketi panoya kopyalandı (60 sn içinde temizlenir)."), false);
                }
            });
        });
        row4->addWidget(btnCopy);
        cardLay->addLayout(row4);

        m_offersCardsLayout->insertWidget(totalVisible, card);
        m_renderedOfferCards.append(card);
        m_renderedOfferStallWarnings.append(stallWarn);
        m_renderedOfferContactLabels.append(lblContact);
        ++totalVisible;
    }

    if (m_offersEmptyState) {
        m_offersEmptyState->setVisible(totalVisible == 0);
    }

    m_lastOpenOffersCount = totalVisible;
    updateSubTabBadges();
}

void SharedMNOffersWidget::renderJoinRequests()
{
    if (!m_tblIncomingJoins || !m_tblOutgoingJoins) return;
    m_tblIncomingJoins->setRowCount(0);
    m_tblOutgoingJoins->setRowCount(0);

    int inCount = 0;
    int outCount = 0;

    for (size_t i = 0; i < m_cachedJoinsJson.size(); ++i) {
        const UniValue& req = m_cachedJoinsJson[i];
        if (!req.isObject()) continue;

        const QString joinId = QString::fromStdString(find_value(req, "joinId").get_str());
        const QString offerId = QString::fromStdString(find_value(req, "offerId").get_str());
        const int slotIdx = find_value(req, "slotIndex").get_int();
        const int shareBps = find_value(req, "shareBps").get_int();
        const qint64 slotAmtSat = find_value(req, "slotAmountSat").get_int64();
        const qint64 fundsAmtSat = find_value(req, "fundsAmountSat").get_int64();
        const QString partPk = QString::fromStdString(find_value(req, "participantPubKey").get_str());
        const QString payout = QString::fromStdString(find_value(req, "payoutAddress").get_str());
        const QString contact = QString::fromStdString(find_value(req, "contact").get_str());
        const qint64 expSecs = find_value(req, "expiresInSecs").get_int64();
        const bool isMine = find_value(req, "isMine").isBool() && find_value(req, "isMine").get_bool();
        const bool isForMyOffer = find_value(req, "isForMyOffer").isBool() && find_value(req, "isForMyOffer").get_bool();

        const QString slotStr = tr("Slot %1 • %%2\n%3")
                                    .arg(slotIdx)
                                    .arg(QString::number(shareBps / 100.0, 'f', 0))
                                    .arg(FormatKristaCompact(slotAmtSat));

        if (isForMyOffer) {
            const int r = m_tblIncomingJoins->rowCount();
            m_tblIncomingJoins->insertRow(r);
            ++inCount;

            QTableWidgetItem* offItem = new QTableWidgetItem(offerId.left(10));
            offItem->setFont(MonoFontOffers());
            m_tblIncomingJoins->setItem(r, 0, offItem);
            m_tblIncomingJoins->setItem(r, 1, new QTableWidgetItem(slotStr));
            m_tblIncomingJoins->setItem(r, 2, new QTableWidgetItem(tr("✓ %1\n(%2)").arg(FormatKristaCompact(fundsAmtSat), FormatRemainingTime(expSecs))));
            QTableWidgetItem* pkItem = new QTableWidgetItem(QStringLiteral("%1...\n%2").arg(partPk.left(12), payout.left(18)));
            pkItem->setFont(MonoFontOffers());
            m_tblIncomingJoins->setItem(r, 3, pkItem);

            QLabel* lblContact = new QLabel(m_tblIncomingJoins);
            lblContact->setTextFormat(Qt::PlainText);
            lblContact->setText(contact.isEmpty() ? QStringLiteral("--") : contact);
            lblContact->setContentsMargins(6, 0, 6, 0);
            m_tblIncomingJoins->setCellWidget(r, 4, lblContact);

            QWidget* actWrap = new QWidget(m_tblIncomingJoins);
            QHBoxLayout* actLay = new QHBoxLayout(actWrap);
            actLay->setContentsMargins(4, 4, 4, 4);
            QPushButton* btnAccept = new QPushButton(tr("Kabul Et && Ekle"), actWrap);
            btnAccept->setProperty("shmnPrimary", true);
            btnAccept->setCursor(Qt::PointingHandCursor);
            const UniValue reqCopy = req;
            connect(btnAccept, &QPushButton::clicked, this, [this, reqCopy]() {
                acceptJoinRequest(reqCopy, /*emitResume=*/true);
            });
            actLay->addWidget(btnAccept);
            m_tblIncomingJoins->setCellWidget(r, 5, actWrap);
        }

        if (isMine) {
            const int r = m_tblOutgoingJoins->rowCount();
            m_tblOutgoingJoins->insertRow(r);
            ++outCount;

            QTableWidgetItem* offItem = new QTableWidgetItem(offerId.left(10));
            offItem->setFont(MonoFontOffers());
            m_tblOutgoingJoins->setItem(r, 0, offItem);
            m_tblOutgoingJoins->setItem(r, 1, new QTableWidgetItem(slotStr));
            m_tblOutgoingJoins->setItem(r, 2, new QTableWidgetItem(FormatRemainingTime(expSecs)));

            QLabel* lblContact = new QLabel(m_tblOutgoingJoins);
            lblContact->setTextFormat(Qt::PlainText);
            lblContact->setText(contact.isEmpty() ? QStringLiteral("--") : contact);
            lblContact->setContentsMargins(6, 0, 6, 0);
            m_tblOutgoingJoins->setCellWidget(r, 3, lblContact);

            QWidget* actWrap = new QWidget(m_tblOutgoingJoins);
            QHBoxLayout* actLay = new QHBoxLayout(actWrap);
            actLay->setContentsMargins(4, 4, 4, 4);
            QPushButton* btnOpen = new QPushButton(tr("Oturumu Aç"), actWrap);
            btnOpen->setProperty("shmnSecondary", true);
            btnOpen->setCursor(Qt::PointingHandCursor);
            connect(btnOpen, &QPushButton::clicked, this, [this, offerId]() {
                for (const SharedMNSession& s : SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId())) {
                    if (s.offerId == offerId && s.role == SharedMNRole::CoOwner) {
                        Q_EMIT requestResumeSession(s.sessionId);
                        return;
                    }
                }
                setStatusMessage(tr("Bu katılım isteğine ait yerel oturum bulunamadı."), true);
            });
            actLay->addWidget(btnOpen);
            m_tblOutgoingJoins->setCellWidget(r, 4, actWrap);
        }
    }

    m_lastIncomingJoinsCount = inCount;
    m_lastOutgoingJoinsCount = outCount;
    if (m_incomingCard) m_incomingCard->setVisible(inCount > 0);
    if (m_outgoingCard) m_outgoingCard->setVisible(outCount > 0);
    if (m_sessionsEmptyState) {
        m_sessionsEmptyState->setVisible(inCount == 0 && outCount == 0 && m_lastLocalDraftsCount == 0);
    }
    updateSubTabBadges();
}

bool SharedMNOffersWidget::acceptJoinRequest(const UniValue& req, bool emitResume, QString* sessionIdOut)
{
    if (!req.isObject()) return false;
    const QString offerId = QString::fromStdString(find_value(req, "offerId").get_str());
    const int shareBps = find_value(req, "shareBps").get_int();
    const QString partPk = QString::fromStdString(find_value(req, "participantPubKey").get_str()).toLower();
    const QString payout = QString::fromStdString(find_value(req, "payoutAddress").get_str());
    const QString contact = QString::fromStdString(find_value(req, "contact").get_str()).left(64);
    const QString fundsTxid = QString::fromStdString(find_value(req, "fundsTxid").get_str());
    const int fundsVout = find_value(req, "fundsVout").isNum() ? find_value(req, "fundsVout").get_int() : -1;
    const qint64 fundsAmtSat = find_value(req, "fundsAmountSat").isNum() ? find_value(req, "fundsAmountSat").get_int64() : 0;

    const QString net = SharedMNSession::activeChainNetworkId();
    SharedMNSession session;
    bool found = false;
    for (const SharedMNSession& s : SharedMNSessionStore::listSessions(net)) {
        if (s.role == SharedMNRole::Coordinator && !offerId.isEmpty() && s.offerId == offerId) {
            session = s;
            found = true;
            break;
        }
    }
    if (!found) {
        session.version = SharedMNSession::SESSION_VERSION;
        session.network = net;
        session.sessionId = SharedMNSession::generateNewSessionId();
        session.role = SharedMNRole::Coordinator;
        session.stage = SharedMNStage::Setup;
        session.offerId = offerId;
        session.collateralSat = resolveActiveCollateralSat();
        session.totalSlots = 5;
        session.adminM = 3;
        session.csvLock = 8640;
        session.refundFeeSat = 100000;
        session.createdTime = QDateTime::currentSecsSinceEpoch();
        for (size_t i = 0; i < m_cachedOffersJson.size(); ++i) {
            const UniValue& o = m_cachedOffersJson[i];
            if (o.isObject() && QString::fromStdString(find_value(o, "offerId").get_str()) == offerId) {
                session.totalSlots = find_value(o, "totalSlots").get_int();
                session.adminM = find_value(o, "adminM").get_int();
                session.csvLock = static_cast<quint32>(find_value(o, "csvLock").get_int64());
                if (find_value(o, "collateralAmountSat").isNum()) {
                    session.collateralSat = find_value(o, "collateralAmountSat").get_int64();
                }
                if (find_value(o, "refundFeeSat").isNum()) {
                    session.refundFeeSat = find_value(o, "refundFeeSat").get_int64();
                }
                const UniValue& slots = find_value(o, "slots");
                if (slots.isArray()) {
                    session.slotSharesBps.clear();
                    for (size_t k = 0; k < slots.size(); ++k) {
                        session.slotSharesBps.append(find_value(slots[k], "shareBps").get_int());
                    }
                }
                break;
            }
        }
    }

    bool alreadyPresent = false;
    for (const SharedMNParticipantEntry& p : session.participants) {
        if (p.pubkey.compare(partPk, Qt::CaseInsensitive) == 0) {
            alreadyPresent = true;
            break;
        }
    }
    if (!alreadyPresent) {
        if (session.participants.size() >= session.totalSlots) {
            setStatusMessage(tr("Bu oturumdaki tüm slotlar (%1/%1) zaten dolu.").arg(session.totalSlots), true);
            return false;
        }
        SharedMNParticipantEntry entry;
        entry.pubkey = partPk;
        entry.payoutAddress = payout;
        entry.shareBps = shareBps > 0 ? shareBps : 2000;
        entry.label = contact.isEmpty() ? tr("Ortak #%1").arg(session.participants.size() + 1) : contact.left(24);
        entry.fundingTxid = fundsTxid;
        entry.fundingVout = fundsVout;
        entry.fundingAmountSat = fundsAmtSat;
        session.participants.append(entry);
    }

    session.updatedTime = QDateTime::currentSecsSinceEpoch();
    QString err;
    if (!SharedMNSessionStore::saveSession(session, err)) {
        setStatusMessage(tr("Oturum kaydedilemedi: %1").arg(err), true);
        return false;
    }
    if (sessionIdOut) *sessionIdOut = session.sessionId;
    reloadLocalDrafts();

    if (session.participants.size() >= session.totalSlots) {
        setStatusMessage(tr("✓ Katılımcı oturuma (%1) eklendi — tüm slotlar doldu (%2/%2)! İlanı artık iptal edebilir ve Taproot kasa adımına geçebilirsiniz.")
                             .arg(session.sessionId.left(8))
                             .arg(session.totalSlots),
                         false);
    } else {
        setStatusMessage(tr("✓ Katılımcı oturuma (%1) eklendi (%2/%3 ortak).")
                             .arg(session.sessionId.left(8))
                             .arg(session.participants.size())
                             .arg(session.totalSlots),
                         false);
    }
    if (emitResume) {
        Q_EMIT requestResumeSession(session.sessionId);
    }
    return true;
}

bool SharedMNOffersWidget::acceptJoinRequestForTesting(const QString& joinId, QString* sessionIdOut)
{
    for (size_t i = 0; i < m_cachedJoinsJson.size(); ++i) {
        const UniValue& req = m_cachedJoinsJson[i];
        if (req.isObject() && QString::fromStdString(find_value(req, "joinId").get_str()) == joinId) {
            return acceptJoinRequest(req, /*emitResume=*/false, sessionIdOut);
        }
    }
    return false;
}

void SharedMNOffersWidget::cancelOwnedOffer(const QString& offerId)
{
    if (!showThemedConfirm(this, tr("İlanı İptal Et?"),
                           tr("Açık Shared MN ilanınız (%1) P2P ağından kaldırılacak ve tüm ağa iptal sinyali yayınlanacak. Devam edilsin mi?")
                               .arg(offerId.left(10)),
                           tr("İlanı İptal Et"), tr("Vazgeç"), /*isDanger=*/true)) {
        return;
    }
    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setStatusMessage(tr("İlanı iptal etmek için cüzdan kilidi açılmadı."), true);
            return;
        }
    }
    QPointer<SharedMNOffersWidget> self(this);
    m_controller->cancelOffer(offerId, unlockCtx, [self, offerId](bool ok, const UniValue&, const QString& err) {
        if (!self) return;
        if (!ok) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
            return;
        }
        self->setStatusMessage(tr("✓ İlan (%1) iptal edildi ve ağa bildirildi.").arg(offerId.left(10)), false);
        self->refreshAll();
    });
}

void SharedMNOffersWidget::onQuickPublishOfferClicked()
{
    if (!m_walletModel) {
        setStatusMessage(tr("İlan yayınlamak için aktif bir cüzdan gereklidir."), true);
        return;
    }

    const qint64 colSat = resolveActiveCollateralSat();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Hızlı Açık Shared MN İlanı Yayınla"));
    dlg.setMinimumWidth(560);

    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 18, 20, 18);
    lay->setSpacing(12);

    QLabel* hdr = new QLabel(tr("Ağa açık ortaklık ilanı yayınlayın (0 TX ücreti, P2P + disk kalıcılığı)"), &dlg);
    hdr->setProperty("shmnSub", true);
    hdr->setWordWrap(true);
    lay->addWidget(hdr);

    QGridLayout* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(10);
    grid->setColumnStretch(1, 1);

    QComboBox* comboPreset = new QComboBox(&dlg);
    comboPreset->addItem(tr("5 Ortak × %20 (%1 / ortak)").arg(FormatKristaCompact(colSat / 5)), 5);
    comboPreset->addItem(tr("4 Ortak × %25 (%1 / ortak)").arg(FormatKristaCompact(colSat / 4)), 4);
    comboPreset->addItem(tr("3 Ortak (%34 / %33 / %33)"), 3);
    comboPreset->addItem(tr("2 Ortak × %50 (%1 / ortak)").arg(FormatKristaCompact(colSat / 2)), 2);

    QSpinBox* spinOpen = new QSpinBox(&dlg);
    spinOpen->setRange(1, 4);
    spinOpen->setValue(4);

    QComboBox* comboCsv = new QComboBox(&dlg);
    comboCsv->addItem(tr("3 gün (8,640 blok — Önerilen)"), 8640);
    comboCsv->addItem(tr("7 gün (20,160 blok)"), 20160);
    comboCsv->addItem(tr("15 gün (43,200 blok — Uzun kilit)"), 43200);

    QSpinBox* spinLife = new QSpinBox(&dlg);
    spinLife->setRange(1, 24);
    spinLife->setValue(24);
    spinLife->setSuffix(tr(" saat"));

    QComboBox* comboUtxo = new QComboBox(&dlg);
    QLineEdit* editContact = new QLineEdit(&dlg);
    editContact->setMaxLength(64);
    editContact->setPlaceholderText(tr("İsteğe bağlı düz metin iletişim (ör. Telegram @..., Matrix @...)"));

    QLabel* lblUtxoHint = new QLabel(&dlg);
    lblUtxoHint->setWordWrap(true);
    lblUtxoHint->setProperty("shmnSub", true);

    auto sharesForPreset = [](int n) -> QVector<int> {
        if (n == 2) return {5000, 5000};
        if (n == 3) return {3400, 3300, 3300};
        if (n == 4) return {2500, 2500, 2500, 2500};
        return {2000, 2000, 2000, 2000, 2000};
    };

    QVector<EligibleUtxoItem> dialogUtxos;
    QPushButton* btnSubmit = nullptr;
    auto refillUtxos = [&]() {
        const int n = comboPreset->currentData().toInt();
        spinOpen->setMaximum(std::max(1, n - 1));
        if (spinOpen->value() >= n) spinOpen->setValue(n - 1);
        const QVector<int> sh = sharesForPreset(n);
        const qint64 minCoordSat = static_cast<qint64>((static_cast<unsigned __int128>(colSat) * static_cast<unsigned __int128>(sh[0])) / 10000);
        dialogUtxos = filterUtxosForAmount(minCoordSat);
        comboUtxo->clear();
        for (const auto& u : dialogUtxos) {
            comboUtxo->addItem(tr("%1:%2 — %3 (%4 onay)")
                                   .arg(u.txid.left(12))
                                   .arg(u.vout)
                                   .arg(FormatKristaCompact(u.amountSat))
                                   .arg(u.confs));
        }
        if (dialogUtxos.isEmpty()) {
            lblUtxoHint->setText(tr("⚠ Bu şablon için en az 15 onaylı ve ≥ %1 tek bir P2PKH/P2WPKH UTXO gerekiyor.").arg(FormatKristaCompact(minCoordSat)));
        } else {
            lblUtxoHint->setText(tr("✓ %1 uygun fon kanıtı UTXO bulundu (fon harcanmaz, sadece sahiplik imzası atılır).").arg(dialogUtxos.size()));
        }
        if (btnSubmit) {
            btnSubmit->setEnabled(!dialogUtxos.isEmpty());
        }
    };
    connect(comboPreset, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [&](int) { refillUtxos(); });
    refillUtxos();

    grid->addWidget(new QLabel(tr("Ortaklık Şablonu:"), &dlg), 0, 0);
    grid->addWidget(comboPreset, 0, 1);
    grid->addWidget(new QLabel(tr("Açık Slot Sayısı:"), &dlg), 1, 0);
    grid->addWidget(spinOpen, 1, 1);
    grid->addWidget(new QLabel(tr("Acil Çıkış Kilidi:"), &dlg), 2, 0);
    grid->addWidget(comboCsv, 2, 1);
    grid->addWidget(new QLabel(tr("İlan Süresi:"), &dlg), 3, 0);
    grid->addWidget(spinLife, 3, 1);
    grid->addWidget(new QLabel(tr("Fon Kanıtı UTXO:"), &dlg), 4, 0);
    grid->addWidget(comboUtxo, 4, 1);
    grid->addWidget(lblUtxoHint, 5, 1);
    grid->addWidget(new QLabel(tr("İletişim Notu:"), &dlg), 6, 0);
    grid->addWidget(editContact, 6, 1);
    lay->addLayout(grid);

    QHBoxLayout* btnLay = new QHBoxLayout();
    btnLay->setSpacing(8);
    btnLay->addStretch(1);
    QPushButton* btnCancel = new QPushButton(tr("İptal"), &dlg);
    btnCancel->setProperty("shmnSecondary", true);
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnSubmit = new QPushButton(tr("İmzala && Ağa Yayınla"), &dlg);
    btnSubmit->setProperty("shmnPrimary", true);
    btnSubmit->setCursor(Qt::PointingHandCursor);
    btnSubmit->setDefault(true);
    btnSubmit->setEnabled(!dialogUtxos.isEmpty());
    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnSubmit, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnLay->addWidget(btnCancel);
    btnLay->addWidget(btnSubmit);
    lay->addLayout(btnLay);

    StyleModalDialog(dlg, m_rootContainer);

    if (dlg.exec() != QDialog::Accepted) return;

    const int utxoIdx = comboUtxo->currentIndex();
    if (utxoIdx < 0 || utxoIdx >= dialogUtxos.size()) {
        setStatusMessage(tr("Uygun fon kanıtı UTXO seçilmedi."), true);
        return;
    }
    const QString contact = editContact->text().trimmed().left(64);
    if (!IsPrintableAsciiContact(contact)) {
        setStatusMessage(tr("İletişim notu yalnızca yazdırılabilir ASCII karakterler içermelidir."), true);
        return;
    }

    const int totalSlots = comboPreset->currentData().toInt();
    const QVector<int> shares = sharesForPreset(totalSlots);
    const int adminM = totalSlots / 2 + 1;
    const quint32 csvLock = static_cast<quint32>(comboCsv->currentData().toInt());
    const int openSlots = std::min(spinOpen->value(), totalSlots - 1);
    const qint64 lifetimeSecs = static_cast<qint64>(spinLife->value()) * 3600LL;
    const EligibleUtxoItem chosenUtxo = dialogUtxos[utxoIdx];

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx =
        std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
    if (!unlockCtx->isValid()) {
        setStatusMessage(tr("İlanı imzalamak için cüzdan kilidi açılmadı."), true);
        return;
    }

    QPointer<SharedMNOffersWidget> self(this);
    m_controller->generateParticipantIdentity([self, chosenUtxo, shares, totalSlots, adminM, csvLock, openSlots, lifetimeSecs, contact, colSat, unlockCtx](bool idOk, const UniValue& idRes, const QString& idErr) {
        if (!self) return;
        if (!idOk || !idRes.isObject()) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(idErr), true);
            return;
        }
        const QString myAddr = QString::fromStdString(find_value(idRes, "address").get_str());
        const QString myPk = QString::fromStdString(find_value(idRes, "pubkey").get_str()).toLower();

        self->m_controller->publishOffer(chosenUtxo.txid, chosenUtxo.vout, shares, csvLock, adminM, openSlots,
                                         lifetimeSecs, contact, 100000, unlockCtx,
                                         [self, myAddr, myPk, chosenUtxo, shares, totalSlots, adminM, csvLock, contact, colSat](bool ok, const UniValue& res, const QString& err) {
            if (!self) return;
            if (!ok || !res.isObject()) {
                self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
                return;
            }
            const QString offerId = QString::fromStdString(find_value(res, "offerId").get_str());
            const QString pkg = QString::fromStdString(find_value(res, "package").get_str());

            SharedMNSession s;
            s.version = SharedMNSession::SESSION_VERSION;
            s.network = SharedMNSession::activeChainNetworkId();
            s.sessionId = SharedMNSession::generateNewSessionId();
            s.role = SharedMNRole::Coordinator;
            s.stage = SharedMNStage::Setup;
            s.collateralSat = colSat;
            s.totalSlots = totalSlots;
            s.adminM = adminM;
            s.csvLock = csvLock;
            s.refundFeeSat = 100000;
            s.slotSharesBps = shares;
            s.myPubKey = myPk;
            s.myPayoutAddress = myAddr;
            s.offerId = offerId;
            s.offerPackage = pkg;
            s.offerContact = contact;
            s.createdTime = QDateTime::currentSecsSinceEpoch();
            s.updatedTime = s.createdTime;

            SharedMNParticipantEntry coordEntry;
            coordEntry.pubkey = myPk;
            coordEntry.payoutAddress = myAddr;
            coordEntry.shareBps = shares[0];
            coordEntry.label = tr("Koordinatör");
            coordEntry.fundingTxid = chosenUtxo.txid;
            coordEntry.fundingVout = chosenUtxo.vout;
            coordEntry.fundingAmountSat = chosenUtxo.amountSat;
            s.participants.append(coordEntry);

            QString saveErr;
            SharedMNSessionStore::saveSession(s, saveErr);

            self->setStatusMessage(tr("✓ Açık ilan (%1) P2P ağına yayınlandı ve koordinatör oturumu hazırlandı.").arg(offerId.left(10)), false);
            self->setCurrentSubTab(0);
            self->refreshAll();
        });
    });
}

void SharedMNOffersWidget::openQuickJoinDialog(const UniValue& offer)
{
    if (!m_walletModel) {
        setStatusMessage(tr("Katılım isteği göndermek için aktif bir cüzdan gereklidir."), true);
        return;
    }

    const QString offerId = QString::fromStdString(find_value(offer, "offerId").get_str());
    const double csvDays = find_value(offer, "csvLockDays").get_real();
    const QString coordContact = QString::fromStdString(find_value(offer, "contact").get_str());
    const UniValue& slots = find_value(offer, "slots");

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Paylaşımlı MN İlanına Tek Tıkla Katıl"));
    dlg.setMinimumWidth(520);

    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 18, 20, 18);
    lay->setSpacing(12);

    QLabel* lblSummary = new QLabel(
        tr("İlan ID: %1 • Fon kanıtlı imzalı katılım isteğiniz (shmnjoin) koordinatöre P2P üzerinden ücretsiz iletilir.")
            .arg(offerId.left(12)),
        &dlg);
    lblSummary->setTextFormat(Qt::PlainText);
    lblSummary->setWordWrap(true);
    lblSummary->setProperty("shmnSub", true);
    lay->addWidget(lblSummary);

    if (!coordContact.isEmpty()) {
        QLabel* lblCC = new QLabel(tr("Koordinatör İletişim: %1").arg(coordContact), &dlg);
        lblCC->setTextFormat(Qt::PlainText);
        lblCC->setWordWrap(true);
        lblCC->setProperty("shmnPill", true);
        lay->addWidget(lblCC);
    }

    if (csvDays > STALL_RISK_THRESHOLD_DAYS) {
        QLabel* lblWarn = new QLabel(tr("⚠ Uzun Kilit Riski: Eş-sahiplerden biri yanıt vermezse fonlar %1 gün boyunca CTV kilidinde kalabilir.").arg(QString::number(csvDays, 'f', 1)), &dlg);
        lblWarn->setTextFormat(Qt::PlainText);
        lblWarn->setWordWrap(true);
        lblWarn->setProperty("shmnWarnBadge", true);
        lay->addWidget(lblWarn);
    }

    QGridLayout* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(10);
    grid->setColumnStretch(1, 1);

    QComboBox* comboSlot = new QComboBox(&dlg);
    if (slots.isArray()) {
        for (size_t s = 1; s < slots.size(); ++s) {
            const int bps = find_value(slots[s], "shareBps").get_int();
            const qint64 amtSat = ComputeSlotAmountSat(offer, s);
            comboSlot->addItem(tr("Slot %1 — %%2 (%3)")
                                   .arg(s)
                                   .arg(QString::number(bps / 100.0, 'f', 1))
                                   .arg(FormatKristaCompact(amtSat)),
                               static_cast<int>(s));
        }
    }

    QComboBox* comboUtxo = new QComboBox(&dlg);
    QLabel* lblHint = new QLabel(&dlg);
    lblHint->setWordWrap(true);
    lblHint->setProperty("shmnSub", true);

    QVector<EligibleUtxoItem> dialogUtxos;
    QPushButton* btnSubmit = nullptr;
    auto refillJoinUtxos = [&]() {
        const int slotIdx = comboSlot->currentData().toInt();
        const qint64 reqSat = (slotIdx > 0) ? ComputeSlotAmountSat(offer, static_cast<size_t>(slotIdx)) : 0;
        dialogUtxos = filterUtxosForAmount(reqSat);
        comboUtxo->clear();
        for (const auto& u : dialogUtxos) {
            comboUtxo->addItem(tr("%1:%2 — %3 (%4 onay)")
                                   .arg(u.txid.left(12))
                                   .arg(u.vout)
                                   .arg(FormatKristaCompact(u.amountSat))
                                   .arg(u.confs));
        }
        if (dialogUtxos.isEmpty()) {
            lblHint->setText(tr("⚠ Bu slot için en az 15 onaylı ve ≥ %1 tek bir P2PKH/P2WPKH UTXO gerekiyor.").arg(FormatKristaCompact(reqSat)));
        } else {
            lblHint->setText(tr("✓ %1 uygun UTXO bulundu. Fonunuz harcanmaz; sadece sahiplik kanıtı imzalanır.").arg(dialogUtxos.size()));
        }
        if (btnSubmit) {
            btnSubmit->setEnabled(!dialogUtxos.isEmpty());
        }
    };
    connect(comboSlot, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [&](int) { refillJoinUtxos(); });
    refillJoinUtxos();

    QLineEdit* editContact = new QLineEdit(&dlg);
    editContact->setMaxLength(64);
    editContact->setPlaceholderText(tr("Koordinatörün size ulaşabileceği not (opsiyonel, düz metin)"));

    grid->addWidget(new QLabel(tr("Seçilen Slot:"), &dlg), 0, 0);
    grid->addWidget(comboSlot, 0, 1);
    grid->addWidget(new QLabel(tr("Fon Kanıtı UTXO:"), &dlg), 1, 0);
    grid->addWidget(comboUtxo, 1, 1);
    grid->addWidget(lblHint, 2, 1);
    grid->addWidget(new QLabel(tr("İletişim Notum:"), &dlg), 3, 0);
    grid->addWidget(editContact, 3, 1);
    lay->addLayout(grid);

    QHBoxLayout* btnLay = new QHBoxLayout();
    btnLay->setSpacing(8);
    btnLay->addStretch(1);
    QPushButton* btnCancel = new QPushButton(tr("İptal"), &dlg);
    btnCancel->setProperty("shmnSecondary", true);
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnSubmit = new QPushButton(tr("Kimlik Üret && İstek Gönder"), &dlg);
    btnSubmit->setProperty("shmnPrimary", true);
    btnSubmit->setCursor(Qt::PointingHandCursor);
    btnSubmit->setDefault(true);
    btnSubmit->setEnabled(!dialogUtxos.isEmpty());
    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnSubmit, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnLay->addWidget(btnCancel);
    btnLay->addWidget(btnSubmit);
    lay->addLayout(btnLay);

    StyleModalDialog(dlg, m_rootContainer);

    if (dlg.exec() != QDialog::Accepted) return;

    const int utxoIdx = comboUtxo->currentIndex();
    if (utxoIdx < 0 || utxoIdx >= dialogUtxos.size()) {
        setStatusMessage(tr("Bu slot için uygun UTXO seçilmedi."), true);
        return;
    }
    const QString myContact = editContact->text().trimmed().left(64);
    if (!IsPrintableAsciiContact(myContact)) {
        setStatusMessage(tr("İletişim notu yalnızca yazdırılabilir ASCII karakterler içermelidir."), true);
        return;
    }

    const int chosenSlot = comboSlot->currentData().toInt();
    const EligibleUtxoItem chosenUtxo = dialogUtxos[utxoIdx];
    const UniValue offerCopy = offer;

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx =
        std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
    if (!unlockCtx->isValid()) {
        setStatusMessage(tr("Katılım isteğini imzalamak için cüzdan kilidi açılmadı."), true);
        return;
    }

    QPointer<SharedMNOffersWidget> self(this);
    m_controller->generateParticipantIdentity([self, offerCopy, offerId, chosenSlot, chosenUtxo, myContact, unlockCtx](bool idOk, const UniValue& idRes, const QString& idErr) {
        if (!self) return;
        if (!idOk || !idRes.isObject()) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(idErr), true);
            return;
        }
        const QString myAddr = QString::fromStdString(find_value(idRes, "address").get_str());
        const QString myPk = QString::fromStdString(find_value(idRes, "pubkey").get_str()).toLower();

        self->m_controller->sendJoinRequest(offerId, chosenSlot, chosenUtxo.txid, chosenUtxo.vout,
                                            myPk, myAddr, myContact, unlockCtx,
                                            [self, offerCopy, offerId, chosenSlot, chosenUtxo, myPk, myAddr, myContact](bool ok, const UniValue& res, const QString& err) {
            if (!self) return;
            if (!ok || !res.isObject()) {
                self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
                return;
            }
            const QString joinId = QString::fromStdString(find_value(res, "joinId").get_str());

            // Create/update linked Co-Owner local session
            SharedMNSession s;
            s.version = SharedMNSession::SESSION_VERSION;
            s.network = SharedMNSession::activeChainNetworkId();
            s.sessionId = SharedMNSession::generateNewSessionId();
            s.role = SharedMNRole::CoOwner;
            s.stage = SharedMNStage::Setup;
            s.offerId = offerId;
            if (find_value(offerCopy, "contact").isStr()) {
                s.offerContact = QString::fromStdString(find_value(offerCopy, "contact").get_str()).left(64);
            }
            s.csvLock = static_cast<quint32>(find_value(offerCopy, "csvLock").get_int64());
            s.adminM = find_value(offerCopy, "adminM").get_int();
            s.totalSlots = find_value(offerCopy, "totalSlots").get_int();
            s.collateralSat = find_value(offerCopy, "collateralAmountSat").isNum()
                ? find_value(offerCopy, "collateralAmountSat").get_int64()
                : self->resolveActiveCollateralSat();
            s.refundFeeSat = find_value(offerCopy, "refundFeeSat").isNum()
                ? find_value(offerCopy, "refundFeeSat").get_int64()
                : 100000;
            const UniValue& slotsArr = find_value(offerCopy, "slots");
            int myShareBps = 2000;
            if (slotsArr.isArray()) {
                for (size_t k = 0; k < slotsArr.size(); ++k) {
                    const int bps = find_value(slotsArr[k], "shareBps").get_int();
                    s.slotSharesBps.append(bps);
                    if (static_cast<int>(k) == chosenSlot) myShareBps = bps;
                }
            }
            s.myPubKey = myPk;
            s.myPayoutAddress = myAddr;
            s.createdTime = QDateTime::currentSecsSinceEpoch();
            s.updatedTime = s.createdTime;

            SharedMNParticipantEntry me;
            me.pubkey = myPk;
            me.payoutAddress = myAddr;
            me.shareBps = myShareBps;
            me.label = myContact.isEmpty() ? tr("Ben") : myContact.left(24);
            me.fundingTxid = chosenUtxo.txid;
            me.fundingVout = chosenUtxo.vout;
            me.fundingAmountSat = chosenUtxo.amountSat;
            s.participants.append(me);

            QString saveErr;
            SharedMNSessionStore::saveSession(s, saveErr);

            self->setStatusMessage(tr("✓ Katılım isteğiniz (%1) P2P ağına gönderildi! Koordinatör kabul ettiğinde oturumunuz üzerinden devam edebilirsiniz.").arg(joinId.left(10)), false);
            self->refreshAll();
        });
    });
}

void SharedMNOffersWidget::onPasteImportClicked()
{
    QString initial;
    if (QClipboard* cb = QApplication::clipboard()) {
        const QString clip = cb->text().trimmed();
        if (clip.startsWith(QStringLiteral("KTSMOFFER1:")) || clip.startsWith(QStringLiteral("KTSMJOIN1:"))) {
            initial = clip;
        }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("KTSMOFFER1 / KTSMJOIN1 Paketi Yapıştır"));
    dlg.setMinimumSize(520, 240);
    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(tr("KTSMOFFER1:... (ilan) veya KTSMJOIN1:... (katılım isteği) kodunu yapıştırın:"), &dlg));
    QPlainTextEdit* edit = new QPlainTextEdit(&dlg);
    edit->setFont(MonoFontOffers());
    edit->setPlainText(initial);
    lay->addWidget(edit, 1);

    QHBoxLayout* btnLay = new QHBoxLayout();
    btnLay->setSpacing(8);
    btnLay->addStretch(1);
    QPushButton* btnCancel = new QPushButton(tr("İptal"), &dlg);
    btnCancel->setProperty("shmnSecondary", true);
    btnCancel->setCursor(Qt::PointingHandCursor);
    QPushButton* btnSubmit = new QPushButton(tr("Doğrula && İçe Aktar"), &dlg);
    btnSubmit->setProperty("shmnPrimary", true);
    btnSubmit->setCursor(Qt::PointingHandCursor);
    btnSubmit->setDefault(true);
    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnSubmit, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnLay->addWidget(btnCancel);
    btnLay->addWidget(btnSubmit);
    lay->addLayout(btnLay);

    StyleModalDialog(dlg, m_rootContainer);

    if (dlg.exec() != QDialog::Accepted) return;
    importPackageText(edit->toPlainText());
}

void SharedMNOffersWidget::onImportFileClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Shared MN Paketi Aç"), QString(), tr("KristaTech Shared MN (*.ktsm *.txt);;Tümü (*.*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatusMessage(tr("Dosya açılamadı: %1").arg(path), true);
        return;
    }
    if (f.size() > 64 * 1024) {
        setStatusMessage(tr("Paket dosyası beklenenden büyük."), true);
        return;
    }
    importPackageText(QString::fromUtf8(f.readAll()));
}

void SharedMNOffersWidget::importPackageText(const QString& packageText)
{
    const QString cleaned = packageText.trimmed();
    if (cleaned.isEmpty()) return;

    QPointer<SharedMNOffersWidget> self(this);
    if (cleaned.startsWith(QStringLiteral("KTSMJOIN1:"))) {
        m_controller->importJoinRequest(cleaned, [self](bool ok, const UniValue& res, const QString& err) {
            if (!self) return;
            if (!ok || !res.isObject()) {
                self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
                return;
            }
            const QString joinId = QString::fromStdString(find_value(res, "joinId").get_str());
            self->setStatusMessage(tr("✓ Katılım isteği (%1) doğrulandı ve eklendi.").arg(joinId.left(12)), false);
            self->setCurrentSubTab(2);
            self->refreshAll();
        });
        return;
    }

    m_controller->importOffer(cleaned, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isObject()) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
            return;
        }
        const QString offerId = QString::fromStdString(find_value(res, "offerId").get_str());
        self->setStatusMessage(tr("✓ İlan (%1) doğrulandı ve eklendi.").arg(offerId.left(12)), false);
        self->setCurrentSubTab(0);
        self->refreshAll();
    });
}

void SharedMNOffersWidget::setStatusMessage(const QString& msg, bool isError)
{
    if (!m_lblStatusBanner) return;
    const bool light = isLightTheme();
    const QString bg = isError
        ? (light ? QStringLiteral("#FEF2F2") : QStringLiteral("#7F1D1D"))
        : (light ? QStringLiteral("#ECFDF5") : QStringLiteral("#064E3B"));
    const QString fg = isError
        ? (light ? QStringLiteral("#991B1B") : QStringLiteral("#FECACA"))
        : (light ? QStringLiteral("#065F46") : QStringLiteral("#A7F3D0"));
    const QString brd = isError
        ? (light ? QStringLiteral("#EF4444") : QStringLiteral("#DC2626"))
        : (light ? QStringLiteral("#10B981") : QStringLiteral("#059669"));
    m_lblStatusBanner->setStyleSheet(QStringLiteral("background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 7px 12px; font-weight: 600;")
                                         .arg(bg, fg, brd));
    m_lblStatusBanner->setText(msg);
    m_lblStatusBanner->setVisible(true);
}

int SharedMNOffersWidget::activeSharedRowCount() const
{
    return m_tblActiveShared ? m_tblActiveShared->rowCount() : 0;
}

int SharedMNOffersWidget::openOffersRowCount() const
{
    return m_renderedOfferCards.size();
}

int SharedMNOffersWidget::incomingJoinRequestsCount() const
{
    return m_lastIncomingJoinsCount;
}

int SharedMNOffersWidget::outgoingJoinRequestsCount() const
{
    return m_lastOutgoingJoinsCount;
}

bool SharedMNOffersWidget::offerRowHasStallWarning(int row) const
{
    if (row < 0 || row >= m_renderedOfferStallWarnings.size()) return false;
    return m_renderedOfferStallWarnings[row];
}

QString SharedMNOffersWidget::offerRowContactDisplayText(int row) const
{
    if (row < 0 || row >= m_renderedOfferContactLabels.size()) return QString();
    QLabel* lbl = m_renderedOfferContactLabels[row];
    return lbl ? lbl->text() : QString();
}

bool SharedMNOffersWidget::offerRowContactIsPlainText(int row) const
{
    if (row < 0 || row >= m_renderedOfferContactLabels.size()) return false;
    QLabel* lbl = m_renderedOfferContactLabels[row];
    return lbl && lbl->textFormat() == Qt::PlainText;
}

bool SharedMNOffersWidget::joinRequestContactIsPlainText(int row, bool incoming) const
{
    QTableWidget* tbl = incoming ? m_tblIncomingJoins : m_tblOutgoingJoins;
    const int col = incoming ? 4 : 3;
    if (!tbl || row < 0 || row >= tbl->rowCount()) return false;
    QLabel* lbl = qobject_cast<QLabel*>(tbl->cellWidget(row, col));
    return lbl && lbl->textFormat() == Qt::PlainText;
}

void SharedMNOffersWidget::applyModernTheme(bool isLight)
{
    if (!m_rootContainer) return;

    const QString canvasBg  = isLight ? QStringLiteral("#F8FAFC") : QStringLiteral("#0B1120");
    const QString cardBg    = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#131B2E");
    const QString cardBrd   = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#253554");
    const QString offerBrd  = isLight ? QStringLiteral("#BFD0EA") : QStringLiteral("#2C426B");
    const QString titleCol  = isLight ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
    const QString subCol    = isLight ? QStringLiteral("#475569") : QStringLiteral("#94A3B8");
    const QString inputBg   = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#0F172A");
    const QString inputBrd  = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#2D3F63");
    const QString priBg     = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0");
    const QString priHov    = isLight ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2");
    const QString secBg     = isLight ? QStringLiteral("#F1F5F9") : QStringLiteral("#1D2A47");
    const QString secHov    = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#27385E");
    const QString secBrd    = isLight ? QStringLiteral("#94A3B8") : QStringLiteral("#364C7A");
    const QString pillBg    = isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A");
    const QString pillFg    = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE");
    const QString okBg      = isLight ? QStringLiteral("#ECFDF5") : QStringLiteral("#064E3B");
    const QString okFg      = isLight ? QStringLiteral("#065F46") : QStringLiteral("#A7F3D0");
    const QString okBrd     = isLight ? QStringLiteral("#6EE7B7") : QStringLiteral("#059669");
    const QString warnBg    = isLight ? QStringLiteral("#FFF7ED") : QStringLiteral("#7C2D12");
    const QString warnFg    = isLight ? QStringLiteral("#C2410C") : QStringLiteral("#FED7AA");
    const QString warnBrd   = isLight ? QStringLiteral("#F97316") : QStringLiteral("#EA580C");
    const QString dangerBg  = isLight ? QStringLiteral("#FEF2F2") : QStringLiteral("#451A1A");
    const QString dangerFg  = isLight ? QStringLiteral("#B91C1C") : QStringLiteral("#FCA5A5");
    const QString dangerBrd = isLight ? QStringLiteral("#FCA5A5") : QStringLiteral("#991B1B");

    const QString css =
        QStringLiteral(
            "QFrame#shmnRootContainer, QWidget#shmnOffersCardsHost, QDialog#shmnModalDialog { background-color: %1; color: %4; }"
            "QScrollArea { background-color: %1; border: none; }"
            "QFrame[shmnCard=\"true\"] { background-color: %2; border: 1px solid %3; border-radius: 10px; }"
            "QFrame[shmnOfferCard=\"true\"] { background-color: %2; border: 1px solid %10; border-radius: 10px; }"
            "QFrame[shmnOfferCard=\"true\"]:hover { border-color: %9; }"
            "QLabel { color: %4; background: transparent; font-size: 13px; }"
            "QLabel[shmnTitle=\"true\"] { font-size: 15px; font-weight: 700; color: %4; }"
            "QLabel[shmnCardTitle=\"true\"] { font-size: 14px; font-weight: 700; color: %4; }"
            "QLabel[shmnSub=\"true\"] { font-size: 12px; color: %5; }"
            "QLabel[shmnPill=\"true\"] { background-color: %6; color: %7; border: 1px solid %3; border-radius: 9px; padding: 3px 9px; font-size: 11px; font-weight: 600; }"
            "QLabel[shmnAccentPill=\"true\"] { background-color: %9; color: #FFFFFF; border-radius: 9px; padding: 3px 9px; font-size: 11px; font-weight: 700; }"
            "QLabel[shmnSlotCoord=\"true\"] { background-color: %6; color: %7; border: 1px solid %3; border-radius: 6px; padding: 3px 8px; font-size: 11px; font-weight: 600; }"
            "QLabel[shmnSlotOpen=\"true\"] { background-color: %8; color: %4; border: 1px solid %3; border-radius: 6px; padding: 3px 8px; font-size: 11px; font-weight: 600; }"
        ).arg(canvasBg, cardBg, cardBrd, titleCol, subCol, pillBg, pillFg, secBg, priBg, offerBrd) +
        QStringLiteral(
            "QLabel[shmnOkBadge=\"true\"] { background-color: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 2px 7px; font-size: 11px; font-weight: 700; }"
            "QLabel[shmnWarnBadge=\"true\"] { background-color: %4; color: %5; border: 1px solid %6; border-radius: 6px; padding: 2px 7px; font-size: 11px; font-weight: 700; }"
            "QCheckBox { color: %7; font-size: 12px; spacing: 6px; }"
            "QLineEdit, QComboBox, QPlainTextEdit { background-color: %8; color: %7; border: 1.5px solid %9; border-radius: 6px; padding: 5px 10px; min-height: 28px; font-size: 13px; }"
            "QComboBox:hover, QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QPlainTextEdit:focus { border-color: %10; }"
            "QComboBox QAbstractItemView { background-color: %11; color: %7; border: 1px solid %12; selection-background-color: %10; selection-color: #FFFFFF; outline: 0; }"
            "QSpinBox { background-color: %8; color: %7; border: 1.5px solid %9; border-radius: 6px; padding: 4px 22px 4px 8px; min-height: 28px; font-size: 12px; }"
            "QSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 18px; border: none; background: transparent; image: url(\"://ic-arrow-drop-up-purple\"); }"
            "QSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 18px; border: none; background: transparent; image: url(\"://ic-arrow-drop-down-purple\"); }"
        ).arg(okBg, okFg, okBrd, warnBg, warnFg, warnBrd, titleCol, inputBg, inputBrd, priBg, cardBg, cardBrd) +
        QStringLiteral(
            "QTableWidget { background-color: %1; color: %2; border: 1px solid %3; border-radius: 6px; gridline-color: %4; font-size: 12px; }"
            "QTableWidget::item { padding: 4px 8px; }"
            "QTableWidget QPushButton { min-height: 24px; padding: 3px 10px; font-size: 12px; }"
            "QHeaderView::section { background-color: %5; color: %6; border: none; border-bottom: 1px solid %4; padding: 6px 8px; font-size: 12px; font-weight: 600; }"
            "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px 0; }"
            "QScrollBar::handle:vertical { background: %4; border-radius: 4px; min-height: 30px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        ).arg(inputBg, titleCol, inputBrd, cardBrd, cardBg, subCol) +
        QStringLiteral(
            "QPushButton[shmnSubTab=\"true\"] { background-color: %3; color: %6; border: 1px solid %5; border-radius: 8px; padding: 6px 13px; min-height: 30px; font-size: 12px; font-weight: 700; }"
            "QPushButton[shmnSubTab=\"true\"]:hover { background-color: %4; border-color: %1; }"
            "QPushButton[shmnSubTab=\"true\"]:checked { background-color: %1; color: #FFFFFF; border-color: %1; }"
            "QPushButton[shmnPrimary=\"true\"] { background-color: %1; color: #FFFFFF; border: 1px solid %1; border-radius: 6px; padding: 6px 14px; min-height: 28px; font-size: 12px; font-weight: 600; }"
            "QPushButton[shmnPrimary=\"true\"]:hover:enabled { background-color: %2; border-color: %2; }"
            "QPushButton[shmnPrimary=\"true\"]:disabled { background-color: %3; color: %10; border-color: %5; }"
            "QPushButton[shmnSecondary=\"true\"] { background-color: %3; color: %6; border: 1px solid %5; border-radius: 6px; padding: 6px 12px; min-height: 28px; font-size: 12px; font-weight: 600; }"
            "QPushButton[shmnSecondary=\"true\"]:hover:enabled { background-color: %4; border-color: %1; }"
            "QPushButton[shmnSecondary=\"true\"]:disabled { background-color: %3; color: %10; border-color: %5; }"
            "QPushButton[shmnDanger=\"true\"] { background-color: %7; color: %8; border: 1px solid %9; border-radius: 6px; padding: 6px 12px; min-height: 28px; font-size: 12px; font-weight: 600; }"
            "QPushButton[shmnDanger=\"true\"]:hover:enabled { border-color: %8; }"
        ).arg(priBg, priHov, secBg, secHov, secBrd, titleCol, dangerBg, dangerFg, dangerBrd, subCol);

    m_rootContainer->setStyleSheet(css);
}
