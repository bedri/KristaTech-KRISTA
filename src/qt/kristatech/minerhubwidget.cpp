// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/minerhubwidget.h"
#include "askpassphrasedialog.h"
#include "qt/kristatech/kristatechgui.h"
#include "qt/kristatech/defaultdialog.h"
#include "qt/kristatech/sendconfirmdialog.h"
#include "qt/kristatech/qtutils.h"
#include "guiutil.h"
#include "bitcoinunits.h"
#include "walletmodel.h"
#include "clientmodel.h"
#include "optionsmodel.h"
#include "utiltime.h"
#include "util.h"
#include "init.h"
#include "main.h"
#include "miner.h"
#include "adam.h"
#include "key_io.h"
#include "masternode.h"
#include "activemasternodeman.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "llmq.h"
#include "wallet/wallet.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <thread>
#include <vector>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QPointer>
#include <QShowEvent>

namespace {
struct ScopedBoolFlag {
    QPointer<QObject> owner;
    bool& flag;
    bool active = true;
    ScopedBoolFlag(QObject* o, bool& f) : owner(o), flag(f) { flag = true; }
    void release()
    {
        if (active) {
            if (owner) {
                flag = false;
            }
            active = false;
        }
    }
    ~ScopedBoolFlag() { release(); }
};

class MinerTableItem : public QTableWidgetItem
{
public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem& other) const override
    {
        const QVariant a = data(Qt::UserRole + 10);
        const QVariant b = other.data(Qt::UserRole + 10);
        if (a.isValid() && b.isValid()) {
            return a.toLongLong() < b.toLongLong();
        }
        return QTableWidgetItem::operator<(other);
    }
};
} // namespace
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSettings>
#include <QToolTip>
#include <QVBoxLayout>

namespace {
enum class MinerHubGlyph {
    Refresh,
    Unlock,
    Clock,
    ServerNode,
    LockClosed,
    CpuBolt,
    ZeroSpark
};

QPixmap MakeMinerHubVectorPixmap(MinerHubGlyph glyph, const QColor& color, int logicalSize = 14)
{
    const qreal dpr = 2.0;
    const int pxSize = static_cast<int>(logicalSize * dpr);
    QPixmap px(pxSize, pxSize);
    px.fill(Qt::transparent);
    px.setDevicePixelRatio(dpr);

    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    if (glyph == MinerHubGlyph::Refresh) {
        const QRectF r(2.4, 2.4, logicalSize - 4.8, logicalSize - 4.8);
        p.drawArc(r, 35 * 16, 130 * 16);
        p.drawArc(r, 215 * 16, 130 * 16);

        QPolygonF topArrow;
        topArrow << QPointF(logicalSize - 5.2, 4.9)
                 << QPointF(logicalSize - 2.6, 5.1)
                 << QPointF(logicalSize - 2.8, 2.5);
        p.drawPolyline(topArrow);

        QPolygonF botArrow;
        botArrow << QPointF(5.2, logicalSize - 4.9)
                 << QPointF(2.6, logicalSize - 5.1)
                 << QPointF(2.8, logicalSize - 2.5);
        p.drawPolyline(botArrow);
    } else if (glyph == MinerHubGlyph::Unlock) {
        p.drawRoundedRect(QRectF(3.0, 6.8, logicalSize - 6.0, 5.4), 1.4, 1.4);
        QPainterPath shackle;
        shackle.moveTo(4.8, 6.8);
        shackle.lineTo(4.8, 4.7);
        shackle.arcTo(QRectF(4.8, 2.2, logicalSize - 9.6, 4.4), 180.0, -145.0);
        p.drawPath(shackle);
    } else if (glyph == MinerHubGlyph::LockClosed) {
        p.drawRoundedRect(QRectF(3.0, 6.5, logicalSize - 6.0, 5.6), 1.5, 1.5);
        QPainterPath shackle;
        shackle.moveTo(4.8, 6.5);
        shackle.lineTo(4.8, 4.6);
        shackle.arcTo(QRectF(4.8, 2.1, logicalSize - 9.6, 4.6), 180.0, -180.0);
        shackle.lineTo(logicalSize - 4.8, 6.5);
        p.drawPath(shackle);
    } else if (glyph == MinerHubGlyph::ServerNode) {
        p.drawRoundedRect(QRectF(2.2, 2.4, logicalSize - 4.4, 4.0), 1.1, 1.1);
        p.drawRoundedRect(QRectF(2.2, logicalSize - 6.4, logicalSize - 4.4, 4.0), 1.1, 1.1);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(4.4, 4.4), 0.9, 0.9);
        p.drawEllipse(QPointF(4.4, logicalSize - 4.4), 0.9, 0.9);
    } else if (glyph == MinerHubGlyph::CpuBolt) {
        QPainterPath bolt;
        bolt.moveTo(logicalSize * 0.56, 1.8);
        bolt.lineTo(logicalSize * 0.24, logicalSize * 0.54);
        bolt.lineTo(logicalSize * 0.50, logicalSize * 0.54);
        bolt.lineTo(logicalSize * 0.42, logicalSize - 1.8);
        bolt.lineTo(logicalSize * 0.78, logicalSize * 0.46);
        bolt.lineTo(logicalSize * 0.52, logicalSize * 0.46);
        bolt.closeSubpath();
        p.drawPath(bolt);
    } else if (glyph == MinerHubGlyph::ZeroSpark) {
        const qreal c = logicalSize / 2.0;
        p.drawEllipse(QRectF(2.6, 2.6, logicalSize - 5.2, logicalSize - 5.2));
        p.drawLine(QPointF(c, 4.2), QPointF(c, logicalSize - 4.2));
        p.drawLine(QPointF(4.2, c), QPointF(logicalSize - 4.2, c));
    } else {
        const QRectF c(2.0, 2.0, logicalSize - 4.0, logicalSize - 4.0);
        p.drawEllipse(c);
        const qreal mid = logicalSize / 2.0;
        p.drawLine(QPointF(mid, mid - 2.9), QPointF(mid, mid));
        p.drawLine(QPointF(mid, mid), QPointF(mid + 2.2, mid + 1.4));
    }
    return px;
}

QIcon MakeMinerHubButtonIcon(MinerHubGlyph glyph, const QColor& activeColor, const QColor& disabledColor)
{
    QIcon icon;
    icon.addPixmap(MakeMinerHubVectorPixmap(glyph, activeColor, 14), QIcon::Normal, QIcon::Off);
    icon.addPixmap(MakeMinerHubVectorPixmap(glyph, activeColor, 14), QIcon::Active, QIcon::Off);
    icon.addPixmap(MakeMinerHubVectorPixmap(glyph, disabledColor, 14), QIcon::Disabled, QIcon::Off);
    return icon;
}
} // namespace

#define DECORATION_SIZE 65
#define NUM_ITEMS 3
#define REQUEST_LOAD_TASK 1


MinerHubWidget::MinerHubWidget(KRISTATECHGUI* _window, QWidget* parent) :
    PWidget(_window, parent)
{
    setObjectName("minerHubPage");
    setCssProperty(this, "container");
    initMinerHub();
}

MinerHubWidget::~MinerHubWidget()
{
    shutdownMinerWorkers();
}

void MinerHubWidget::loadWalletModel()
{
    refreshMinerHubStatus();
}

void MinerHubWidget::changeTheme(bool isLightTheme, QString& theme)
{
    Q_UNUSED(isLightTheme);
    Q_UNUSED(theme);
    updateMinerHubTheme();
    if (!isFlushingOnShow()) {
        refreshMinerHubStatus();
    }
}

void MinerHubWidget::initMinerHub()
{
    QVBoxLayout* pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(22, 16, 22, 18);
    pageLayout->setSpacing(0);

    minerHubCard = new QFrame(this);
    minerHubCard->setObjectName("minerHubCard");
    minerHubCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    QVBoxLayout* cardLayout = new QVBoxLayout(minerHubCard);
    cardLayout->setContentsMargins(20, 16, 20, 16);
    cardLayout->setSpacing(10);
    pageLayout->addWidget(minerHubCard, 1);

    // Header Row: Title + Subtitle + Live Status Badge + CPU Controls + Full Screen
    QHBoxLayout* headerRow = new QHBoxLayout();
    headerRow->setSpacing(12);
    QVBoxLayout* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    lblMinerHubTitle = new QLabel(tr("Miner & Validator Hub"), minerHubCard);
    QFont titleFont = lblMinerHubTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSize(14);
    lblMinerHubTitle->setFont(titleFont);

    lblMinerHubSubtitle = new QLabel(tr("Cooperative CPU & GPU Mining — validators sleep idle until VRF-elected (no 24/7 CPU burn): 0 → 250 KRISTA."), minerHubCard);
    GUIUtil::setRichToolTip(lblMinerHubSubtitle, tr("<qt><b>3-Tier Role-Separated ADAM Consensus (Model D — 10 miner seats):</b> 5 Coin-Lock (250 KRISTA) + 5 Free Entry (0 KRISTA), each earning <b>3.50%+</b> net per solved puzzle (35% base + early-MN ramp surplus when active MNs &lt; 25).<br/><b>Masternodes (4,200 KRISTA):</b> Dedicated to LLMQ Finality (up to 35%), Passive MN Queue (10%), and PoBLS Coordinator (3% PoS) — MNs do not compete for miner seats.<br/><b>Idle-Until-Elected CPU Model:</b> Registered miners burn zero CPU while waiting and solve only 1 short puzzle per elected block.<br/><b>Progression Ladder:</b> 0 KRISTA (Free Entry) &rarr; PoS Staking / 250 KRISTA (Coin-Lock) &rarr; 4,200 KRISTA (Masternode).</qt>"));
    lblMinerHubSubtitle->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    titleCol->addWidget(lblMinerHubTitle);
    titleCol->addWidget(lblMinerHubSubtitle);

    lblMinerStatusBadge = new QLabel(minerHubCard);
    lblMinerStatusBadge->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    lblMinerThreads = new QLabel(tr("CPU Cores:"), minerHubCard);

    minerThreadsStepperFrame = new QFrame(minerHubCard);
    minerThreadsStepperFrame->setObjectName("minerThreadsStepperFrame");
    minerThreadsStepperFrame->setFixedHeight(36);
    QHBoxLayout* stepperLayout = new QHBoxLayout(minerThreadsStepperFrame);
    stepperLayout->setContentsMargins(0, 0, 0, 0);
    stepperLayout->setSpacing(0);

    btnMinerThreadsDec = new QPushButton(QString::fromUtf8("\xE2\x88\x92"), minerThreadsStepperFrame);
    btnMinerThreadsDec->setFixedSize(32, 34);
    btnMinerThreadsDec->setCursor(Qt::PointingHandCursor);
    btnMinerThreadsDec->setFocusPolicy(Qt::TabFocus);
    btnMinerThreadsDec->setAutoRepeat(true);
    btnMinerThreadsDec->setAutoRepeatDelay(350);
    btnMinerThreadsDec->setAutoRepeatInterval(80);
    btnMinerThreadsDec->setToolTip(tr("Decrease CPU mining threads"));

    spinMinerThreads = new QSpinBox(minerThreadsStepperFrame);
    int maxCores = std::max(1, (int)std::thread::hardware_concurrency());
    int defaultCores = (int)GetArg("-genproclimit", std::max(1, maxCores / 2));
    if (defaultCores <= 0) defaultCores = maxCores;
    spinMinerThreads->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spinMinerThreads->setAlignment(Qt::AlignCenter);
    spinMinerThreads->setRange(1, maxCores);
    spinMinerThreads->setValue(std::min(defaultCores, maxCores));
    spinMinerThreads->setSuffix(spinMinerThreads->value() == 1 ? tr(" thread") : tr(" threads"));
    spinMinerThreads->setFixedHeight(34);
    spinMinerThreads->setMinimumWidth(96);
    GUIUtil::setRichToolTip(spinMinerThreads, tr("<qt>Number of CPU threads to use for cooperative ADAM puzzle solving and block coordination.<br/>Use − / + buttons, mouse wheel, or keyboard arrows.</qt>"));

    btnMinerThreadsInc = new QPushButton(QStringLiteral("+"), minerThreadsStepperFrame);
    btnMinerThreadsInc->setFixedSize(32, 34);
    btnMinerThreadsInc->setCursor(Qt::PointingHandCursor);
    btnMinerThreadsInc->setFocusPolicy(Qt::TabFocus);
    btnMinerThreadsInc->setAutoRepeat(true);
    btnMinerThreadsInc->setAutoRepeatDelay(350);
    btnMinerThreadsInc->setAutoRepeatInterval(80);
    btnMinerThreadsInc->setToolTip(tr("Increase CPU mining threads"));

    stepperLayout->addWidget(btnMinerThreadsDec);
    stepperLayout->addWidget(spinMinerThreads);
    stepperLayout->addWidget(btnMinerThreadsInc);

    btnToggleMining = new QPushButton(minerHubCard);
    btnToggleMining->setMinimumSize(190, 36);
    btnToggleMining->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    btnToggleMining->setCursor(Qt::PointingHandCursor);
    btnToggleMining->setFocusPolicy(Qt::TabFocus);

    btnFullScreenMinerHub = new QPushButton(tr("Full Screen"), minerHubCard);
    btnFullScreenMinerHub->setObjectName("btnFullScreenMinerHub");
    btnFullScreenMinerHub->setFixedHeight(36);
    btnFullScreenMinerHub->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    btnFullScreenMinerHub->setCursor(Qt::PointingHandCursor);
    btnFullScreenMinerHub->setFocusPolicy(Qt::TabFocus);
    btnFullScreenMinerHub->setToolTip(tr("Expand Miner & Validator Hub to Full Screen (F11)"));

    lblAdamSolutionsLive = new QLabel(tr("Block Puzzles: —"), minerHubCard);
    lblAdamSolutionsLive->setObjectName("lblAdamSolutionsLive");
    lblAdamSolutionsLive->setAlignment(Qt::AlignCenter);

    headerRow->addLayout(titleCol);
    headerRow->addStretch(1);
    headerRow->addWidget(lblAdamSolutionsLive);
    headerRow->addSpacing(6);
    headerRow->addWidget(lblMinerStatusBadge);
    headerRow->addSpacing(8);
    headerRow->addWidget(lblMinerThreads);
    headerRow->addWidget(minerThreadsStepperFrame);
    headerRow->addWidget(btnToggleMining);
    headerRow->addWidget(btnFullScreenMinerHub);
    cardLayout->addLayout(headerRow);

    // 3-Tier Role Separation & Mature UTXO Readiness Strip
    coordVrfStripFrame = new QFrame(minerHubCard);
    coordVrfStripFrame->setObjectName("coordVrfStripFrame");
    QHBoxLayout* vrfLayout = new QHBoxLayout(coordVrfStripFrame);
    vrfLayout->setContentsMargins(14, 8, 14, 8);
    vrfLayout->setSpacing(14);
    lblCoordVrfSummary = new QLabel(tr("Idle-until-elected CPU model (0 → 250 → 4,200 KRISTA ladder) • Role Separation: Miners (5 Coin-Lock + 5 Free = 35%+) | Masternodes (LLMQ up to 35% + Passive 10% + Coord)"), coordVrfStripFrame);
    lblCoordVrfSummary->setWordWrap(true);
    lblMatureUtxoSummary = new QLabel(tr("Mature Balance (100+ conf): —"), coordVrfStripFrame);
    lblMatureUtxoSummary->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    vrfLayout->addWidget(lblCoordVrfSummary, 1);
    vrfLayout->addWidget(lblMatureUtxoSummary, 0);
    coordVrfStripFrame->setVisible(false);
    cardLayout->addWidget(coordVrfStripFrame);

    // Expiring / Expired Validator Lock Warning Banner + 1-Click Unlock & Renew
    lockExpiryBanner = new QFrame(minerHubCard);
    lockExpiryBanner->setObjectName("lockExpiryBanner");
    lockExpiryBanner->setVisible(false);
    QHBoxLayout* expiryLayout = new QHBoxLayout(lockExpiryBanner);
    expiryLayout->setContentsMargins(12, 8, 12, 8);
    expiryLayout->setSpacing(10);
    lblLockExpiryIcon = new QLabel(lockExpiryBanner);
    lblLockExpiryIcon->setFixedSize(16, 16);
    lblLockExpiryIcon->setAlignment(Qt::AlignCenter);
    lblLockExpiryWarning = new QLabel(lockExpiryBanner);
    lblLockExpiryWarning->setWordWrap(true);
    btnRenewLock = new QPushButton(tr("Renew Now"), lockExpiryBanner);
    btnRenewLock->setMinimumHeight(30);
    btnRenewLock->setIconSize(QSize(14, 14));
    btnRenewLock->setCursor(Qt::PointingHandCursor);
    btnRenewLock->setFocusPolicy(Qt::TabFocus);
    expiryLayout->addWidget(lblLockExpiryIcon, 0, Qt::AlignVCenter);
    expiryLayout->addWidget(lblLockExpiryWarning, 1);
    expiryLayout->addWidget(btnRenewLock);
    cardLayout->addWidget(lockExpiryBanner);

    // Row 2: 3 Side-by-Side Validator Track Registration Cards
    lblTrackSection = new QLabel(tr("VALIDATOR TRACK REGISTRATION (REFUNDABLE 2,880-BLOCK / ~24H CLTV SELF-LOCK — COINS NEVER LEAVE YOUR WALLET)"), minerHubCard);
    lblTrackSection->setVisible(false);
    cardLayout->addWidget(lblTrackSection);

    minerRegRowWidget = new QWidget(minerHubCard);
    minerRegRowWidget->setObjectName("minerRegRowWidget");
    minerRegRowWidget->setStyleSheet("QWidget#minerRegRowWidget { background-color: transparent; border: none; }");
    QHBoxLayout* regRow = new QHBoxLayout(minerRegRowWidget);
    regRow->setContentsMargins(0, 0, 0, 0);
    regRow->setSpacing(12);

    auto buildTrackCard = [&](QFrame*& cardOut,
                              const QString& objName,
                              const QString& titleStr,
                              const QString& specsStr,
                              QLabel*& metaOut,
                              QPushButton*& btnOut,
                              const QString& btnText,
                              const QString& btnTip) {
        cardOut = new QFrame(minerRegRowWidget);
        cardOut->setObjectName(objName);
        QVBoxLayout* cl = new QVBoxLayout(cardOut);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(5);

        QLabel* lTitle = new QLabel(titleStr, cardOut);
        lTitle->setObjectName("trackCardTitle");
        lTitle->setWordWrap(true);

        QLabel* lSpecs = new QLabel(specsStr, cardOut);
        lSpecs->setObjectName("trackCardSpecs");
        lSpecs->setWordWrap(true);

        metaOut = new QLabel(tr("Checking UTXO maturity..."), cardOut);
        metaOut->setObjectName("trackCardMeta");
        metaOut->setWordWrap(true);

        btnOut = new QPushButton(btnText, cardOut);
        btnOut->setMinimumHeight(36);
        btnOut->setCursor(Qt::PointingHandCursor);
        btnOut->setFocusPolicy(Qt::TabFocus);
        GUIUtil::setRichToolTip(btnOut, btnTip);

        cl->addWidget(lTitle);
        cl->addWidget(lSpecs);
        cl->addStretch(1);
        cl->addWidget(metaOut);
        cl->addWidget(btnOut);
        regRow->addWidget(cardOut, 1);
    };

    buildTrackCard(cardTrackCoinLock,
                   "cardTrackCoinLock",
                   tr("Dedicated Seat — Coin-Lock (250 KRISTA)"),
                   tr("3.50%+ net reward per solved puzzle (Model D) • 5 dedicated slots (17.5%+ net)"),
                   lblTrackCoinLockMeta,
                   btnRegCoinLock,
                   tr("Register Coin-Lock (250 KRISTA)"),
                   tr("<qt><b>Dedicated Coin-Lock Miner Seat</b> (5 dedicated slots under Model D • Equal 1/10 miner share: 3.50%+ net per solved puzzle)<br/>"
                      "Locks 250 KRISTA (100+ conf UTXO) inside your own wallet via refundable CLTV for 2,880 blocks (2,900 wallet buffer); renewable in the final 240 blocks.</qt>"));

    buildTrackCard(cardTrackZeroPoW,
                   "cardTrackZeroPoW",
                   tr("Free Entry — Zero-Coin PoW (0 KRISTA)"),
                   tr("Start with 0 KRISTA • 3.50%+ net reward per solved puzzle (5 permanent open slots, 17.5%+ net)"),
                   lblTrackZeroPoWMeta,
                   btnRegZeroPoW,
                   tr("Register Free Entry (0 KRISTA)"),
                   tr("<qt><b>Free Entry Zero-Coin Seat</b> (5 permanent slots under Model D for 0-KRISTA newcomers, cap 150 • Equal 1/10 miner share: 3.50%+ net per solved puzzle)<br/>"
                      "Requires 0 KRISTA collateral (only a 240-block adaptive HashX11KVS registration PoW puzzle).</qt>"));

    cardLayout->addWidget(minerRegRowWidget);

    // Row 3: 4-Metric Summary Stats Strip
    statsStripFrame = new QFrame(minerHubCard);
    statsStripFrame->setObjectName("statsStripFrame");
    QHBoxLayout* statsLayout = new QHBoxLayout(statsStripFrame);
    statsLayout->setContentsMargins(14, 8, 14, 8);
    statsLayout->setSpacing(16);

    auto createStatBox = [&](QLabel*& lblTitleOut, QLabel*& lblValOut, const QString& titleText) {
        QVBoxLayout* box = new QVBoxLayout();
        box->setSpacing(2);
        box->setContentsMargins(0, 0, 0, 0);
        lblTitleOut = new QLabel(titleText, statsStripFrame);
        lblValOut = new QLabel("—", statsStripFrame);
        box->addWidget(lblTitleOut);
        box->addWidget(lblValOut);
        statsLayout->addLayout(box, 1);
    };

    createStatBox(lblStatMyMinersTitle, lblStatMyMinersVal, tr("My Registered Seats"));
    createStatBox(lblStatHitsTitle, lblStatHitsVal, tr("Rewards Won"));
    createStatBox(lblStatEarnedTitle, lblStatEarnedVal, tr("Total Earned"));
    createStatBox(lblStatImmatureTitle, lblStatImmatureVal, tr("Immature (%1 Conf)").arg(Params().GetConsensus().nCoinbaseMaturity + 1));
    createStatBox(lblStatAccruedTitle, lblStatAccruedVal, tr("Accruing (Auto-Flush)"));
    cardLayout->addWidget(statsStripFrame);

    // Row 4: Registered Miners Roster Header (2 clean rows to avoid squeezing search/pills)
    QVBoxLayout* rosterHeaderWrap = new QVBoxLayout();
    rosterHeaderWrap->setContentsMargins(0, 0, 0, 0);
    rosterHeaderWrap->setSpacing(8);

    QHBoxLayout* rosterTitleRow = new QHBoxLayout();
    rosterTitleRow->setSpacing(8);
    lblRosterSection = new QLabel(tr("Registered Miners & Live Committee:"), minerHubCard);
    lblRosterCount = new QLabel(tr("0 / 0"), minerHubCard);

    btnToggleTrackReg = new QPushButton(tr("Hide Track Cards"), minerHubCard);
    btnToggleTrackReg->setCursor(Qt::PointingHandCursor);
    btnToggleTrackReg->setFocusPolicy(Qt::TabFocus);
    btnToggleTrackReg->setFixedHeight(26);
    btnToggleTrackReg->setToolTip(tr("Show or hide the Validator Track Registration cards"));

    rosterTitleRow->addWidget(lblRosterSection);
    rosterTitleRow->addWidget(lblRosterCount);
    rosterTitleRow->addStretch(1);
    rosterTitleRow->addWidget(btnToggleTrackReg);

    QHBoxLayout* rosterFilterRow = new QHBoxLayout();
    rosterFilterRow->setSpacing(8);

    auto makeRosterPill = [&](const QString& text, const QString& tip) -> QPushButton* {
        QPushButton* b = new QPushButton(text, minerHubCard);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::TabFocus);
        b->setFixedHeight(26);
        b->setToolTip(tip);
        return b;
    };
    btnFilterActive = makeRosterPill(tr("Active"), tr("Show only active Masternodes and valid locks"));
    btnFilterActive->setObjectName(QStringLiteral("btnFilterActive"));
    btnFilterElected = makeRosterPill(tr("Elected"), tr("Show only addresses elected to the current block committee"));
    btnFilterElected->setObjectName(QStringLiteral("btnFilterElected"));
    btnFilterExt = makeRosterPill(tr("Ext RPC"), tr("Show only active external cpuminer/ccminer RPC miners"));
    btnFilterExt->setObjectName(QStringLiteral("btnFilterExt"));
    btnFilterVps = makeRosterPill(tr("VPS MN"), tr("Show only remote VPS Masternodes"));
    btnFilterVps->setObjectName(QStringLiteral("btnFilterVps"));
    btnFilterExpired = makeRosterPill(tr("Expired"), tr("Show only expired or unlocked locks"));
    btnFilterExpired->setObjectName(QStringLiteral("btnFilterExpired"));
    btnFilterAll = makeRosterPill(tr("All"), tr("Show all registered addresses including expired locks"));
    btnFilterAll->setObjectName(QStringLiteral("btnFilterAll"));
    btnFilterActive->setChecked(true);
    rosterFilterRow->addWidget(btnFilterActive);
    rosterFilterRow->addWidget(btnFilterElected);
    rosterFilterRow->addWidget(btnFilterExt);
    rosterFilterRow->addWidget(btnFilterVps);
    rosterFilterRow->addWidget(btnFilterExpired);
    rosterFilterRow->addWidget(btnFilterAll);

    comboTrackFilter = new QComboBox(minerHubCard);
    comboTrackFilter->setObjectName("comboTrackFilter");
    comboTrackFilter->setView(new QListView(comboTrackFilter));
    comboTrackFilter->setFixedHeight(26);
    comboTrackFilter->setCursor(Qt::PointingHandCursor);
    comboTrackFilter->setFocusPolicy(Qt::StrongFocus);
    comboTrackFilter->setToolTip(tr("Filter miners by Validator Track"));
    comboTrackFilter->addItem(tr("All Tracks"), -1);
    comboTrackFilter->addItem(tr("Masternode"), 4);
    comboTrackFilter->addItem(tr("Coin-Lock (250)"), 3);
    comboTrackFilter->addItem(tr("Zero-Coin (0)"), 1);
    comboTrackFilter->addItem(tr("Unregistered"), 99);
    rosterFilterRow->addWidget(comboTrackFilter);
    rosterFilterRow->addStretch(1);

    editMinerSearch = new QLineEdit(minerHubCard);
    editMinerSearch->setObjectName("editMinerSearch");
    editMinerSearch->setPlaceholderText(tr("Search address, alias..."));
    editMinerSearch->setClearButtonEnabled(true);
    editMinerSearch->setFixedHeight(26);
    editMinerSearch->setMinimumWidth(220);
    editMinerSearch->setMaximumWidth(320);
    rosterFilterRow->addWidget(editMinerSearch);

    rosterHeaderWrap->addLayout(rosterTitleRow);
    rosterHeaderWrap->addLayout(rosterFilterRow);
    cardLayout->addLayout(rosterHeaderWrap);

    auto setFilterMode = [this](int mode) {
        minerRosterFilter = mode;
        if (btnFilterAll) btnFilterAll->setChecked(mode == 0);
        if (btnFilterActive) btnFilterActive->setChecked(mode == 1);
        if (btnFilterElected) btnFilterElected->setChecked(mode == 2);
        if (btnFilterExt) btnFilterExt->setChecked(mode == 3);
        if (btnFilterVps) btnFilterVps->setChecked(mode == 4);
        if (btnFilterExpired) btnFilterExpired->setChecked(mode == 5);
        applyRosterFilters();
    };
    connect(btnFilterAll, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(0); });
    connect(btnFilterActive, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(1); });
    connect(btnFilterElected, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(2); });
    connect(btnFilterExt, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(3); });
    connect(btnFilterVps, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(4); });
    connect(btnFilterExpired, &QPushButton::clicked, this, [setFilterMode]() { setFilterMode(5); });
    connect(comboTrackFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { applyRosterFilters(); });
    connect(editMinerSearch, &QLineEdit::textChanged, this, [this](const QString&) { applyRosterFilters(); });
    connect(btnToggleTrackReg, &QPushButton::clicked, this, [this]() {
        fTrackRegVisible = !fTrackRegVisible;
        if (minerRegRowWidget) minerRegRowWidget->setVisible(fTrackRegVisible);
        if (btnToggleTrackReg) btnToggleTrackReg->setText(fTrackRegVisible ? tr("Hide Track Cards") : tr("Register Tracks"));
    });

    tableMyMiners = new QTableWidget(0, 5, minerHubCard);
    tableMyMiners->setObjectName("tableMyMiners");
    tableMyMiners->setHorizontalHeaderLabels({
        tr("Miner Address"),
        tr("Track & Remaining Lock"),
        tr("Live Committee Role"),
        tr("Rewards & Solved Puzzles"),
        tr("Actions")
    });
    tableMyMiners->verticalHeader()->setVisible(false);
    tableMyMiners->setSelectionMode(QAbstractItemView::NoSelection);
    tableMyMiners->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tableMyMiners->setFocusPolicy(Qt::StrongFocus);
    tableMyMiners->setShowGrid(false);
    tableMyMiners->setAlternatingRowColors(true);
    tableMyMiners->setIconSize(QSize(15, 15));
    tableMyMiners->horizontalHeader()->setStretchLastSection(false);
    tableMyMiners->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tableMyMiners->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tableMyMiners->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    tableMyMiners->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    tableMyMiners->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    tableMyMiners->setColumnWidth(4, 212);
    tableMyMiners->setSortingEnabled(true);
    tableMyMiners->horizontalHeader()->setSortIndicatorShown(true);
    tableMyMiners->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    connect(tableMyMiners->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this, [this](int, Qt::SortOrder) {
        applyRosterFilters();
    });
    tableMyMiners->setMinimumHeight(180);
    tableMyMiners->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    cardLayout->addWidget(tableMyMiners, 1);

    shortcutMinerFullScreenEsc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    shortcutMinerFullScreenEsc->setContext(Qt::WindowShortcut);
    shortcutMinerFullScreenEsc->setEnabled(false);
    connect(shortcutMinerFullScreenEsc, &QShortcut::activated, this, [this]() {
        if (fMinerHubFullScreen) {
            setMinerHubFullScreenMode(false);
        }
    });

    shortcutMinerFullScreenF11 = new QShortcut(QKeySequence(Qt::Key_F11), this);
    shortcutMinerFullScreenF11->setContext(Qt::WindowShortcut);
    connect(shortcutMinerFullScreenF11, &QShortcut::activated, this, &MinerHubWidget::onToggleMinerHubFullScreenClicked);

    connect(btnToggleMining, &QPushButton::clicked, this, &MinerHubWidget::onToggleMiningClicked);
    connect(btnFullScreenMinerHub, &QPushButton::clicked, this, &MinerHubWidget::onToggleMinerHubFullScreenClicked);
    connect(btnRenewLock, &QPushButton::clicked, this, &MinerHubWidget::onRenewLockClicked);
    connect(btnMinerThreadsDec, &QPushButton::clicked, spinMinerThreads, &QSpinBox::stepDown);
    connect(btnMinerThreadsInc, &QPushButton::clicked, spinMinerThreads, &QSpinBox::stepUp);
    connect(spinMinerThreads, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &MinerHubWidget::onMinerThreadsChanged);
    connect(btnRegZeroPoW, &QPushButton::clicked, this, &MinerHubWidget::onRegisterPoWClicked);
    connect(btnRegCoinLock, &QPushButton::clicked, this, &MinerHubWidget::onRegisterCoinLockClicked);

    updateMinerStepperButtons();
    updateMinerHubTheme();
    refreshMinerHubStatus();

    minerStatusTimer = new QTimer(this);
    connect(minerStatusTimer, &QTimer::timeout, this, &MinerHubWidget::refreshMinerHubStatus);
    minerStatusTimer->start(3000);
}

void MinerHubWidget::updateMinerHubTheme()
{
    if (!minerHubCard) return;
    const bool light = isLightTheme();
    // 100% KristaTech Logo (#F5897C Salmon + #7695CD Slate-Blue) & Native Wallet Palette
    const QString pageBg = light ? "#F1F5F9" : "#080B15";
    const QString cardBg = light ? "#FFFFFF" : "#0D1321";
    const QString innerBg = light ? "#F8FAFC" : "#131B2E";
    const QString cardBorder = light ? "#CBD5E1" : "#2D4266";
    const QString textPrimary = light ? "#1C2B45" : "#F8FAFC";
    const QString textSecondary = light ? "#475569" : "#CBD5E1";
    const QString stepBtnBg = light ? "#EEF3FA" : "#213458";
    const QString stepBtnHover = light ? "#DCE7F7" : "#2F4A7D";
    const QString stepBtnPressed = light ? "#C4D6F0" : "#3E5B94";
    const QString stepBtnDisabled = light ? "#64748B" : "#A3B8D4";
    const QString disabledBtnBg = light ? "#F1F5F9" : "#18243B";
    const QString disabledBtnBorder = light ? "#CBD5E1" : "#354D73";
    const QString stepBtnText = light ? "#3E5B94" : "#F8FAFC";
    const QString tableAltBg = light ? "#F8FAFC" : "#101829";
    const QString headerBg = light ? "#EEF3FA" : "#1E3052";
    const QString headerText = light ? "#3E5B94" : "#F8FAFC";
    const QString salmonBtnBg = light ? "#FDF0EE" : "#221924";
    const QString salmonBtnText = light ? "#9E3B30" : "#F5897C";
    const QString slateBtnBg = light ? "#EEF3FA" : "#1B2B4A";
    const QString slateBtnText = light ? "#3E5B94" : "#A8C1EE";
    const QString slateBtnBorder = "#7695CD";
    const QString slateBtnHoverBg = light ? "#DCE7F7" : "#243860";
    const QString slateBtnHoverText = light ? "#2F497A" : "#D5E3FA";
    const QString slateBtnHoverBorder = light ? "#5576B2" : "#93B4F0";
    const QString slateBtnPressedBg = light ? "#CEDEF4" : "#16233D";
    const QString tooltipBg = light ? "#F8FAFC" : "#182642";
    const QString tooltipText = light ? "#1E293B" : "#F8FAFC";
    const QString tooltipRule = QString(
        "QToolTip { background-color: %1; color: %2; border: 1.5px solid #7695CD; padding: 6px 10px; font-size: 12px; font-weight: normal; }"
    ).arg(tooltipBg, tooltipText);

    {
        this->setStyleSheet(QString("QWidget#minerHubPage { background-color: %1; } %2").arg(pageBg, tooltipRule));
    }

    minerHubCard->setStyleSheet(QString(
        "QFrame#minerHubCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }"
        "QFrame#coordVrfStripFrame { background-color: %3; border: 1px solid #7695CD; border-radius: 8px; }"
        "QFrame#cardTrackCoinLock { background-color: %3; border: 1px solid %2; border-radius: 9px; }"
        "QFrame#cardTrackZeroPoW  { background-color: %3; border: 1px solid %2; border-radius: 9px; }"
        "QLabel#trackCardTitle { color: %4; font-size: 13px; font-weight: bold; background: transparent; border: none; }"
        "QLabel#trackCardSpecs { color: %5; font-size: 12px; background: transparent; border: none; }"
        "QLabel#trackCardMeta  { color: %4; font-size: 12px; font-weight: bold; background: transparent; border: none; }"
        "%6"
    ).arg(cardBg, cardBorder, innerBg, textPrimary, textSecondary, tooltipRule));

    lblMinerHubTitle->setStyleSheet(QString(".QLabel { color: %1; background: transparent; border: none; }").arg(textPrimary));
    if (lblMinerHubSubtitle) {
        lblMinerHubSubtitle->setStyleSheet(QString(".QLabel { color: %1; font-size: 12px; background: transparent; border: none; }").arg(textSecondary));
    }
    if (lblCoordVrfSummary) {
        lblCoordVrfSummary->setStyleSheet(QString(".QLabel { color: %1; font-size: 12px; font-weight: bold; background: transparent; border: none; }").arg(textPrimary));
    }
    if (lblMatureUtxoSummary) {
        lblMatureUtxoSummary->setStyleSheet(QString(".QLabel { color: %1; font-size: 12px; font-weight: bold; background: transparent; border: none; }").arg(light ? "#3E5B94" : "#93B4F0"));
    }
    lblMinerThreads->setStyleSheet(QString(".QLabel { color: %1; background: transparent; border: none; font-size: 12px; font-weight: bold; }").arg(textSecondary));
    lblTrackSection->setStyleSheet(QString(".QLabel { color: %1; background: transparent; border: none; font-size: 12px; font-weight: bold; letter-spacing: 0.4px; }").arg(light ? "#3E5B94" : "#93B4F0"));
    lblRosterSection->setStyleSheet(QString(".QLabel { color: %1; background: transparent; border: none; font-size: 12px; font-weight: bold; }").arg(textPrimary));
    if (lblRosterCount) {
        lblRosterCount->setStyleSheet(QString(".QLabel { color: %1; background: %2; border: 1px solid %3; border-radius: 5px; padding: 2px 7px; font-size: 12px; font-weight: bold; }")
            .arg(textSecondary, innerBg, cardBorder));
    }

    if (minerThreadsStepperFrame) {
        minerThreadsStepperFrame->setStyleSheet(QString(
            "QFrame#minerThreadsStepperFrame { background-color: %1; border: 1px solid %2; border-radius: 7px; }"
        ).arg(innerBg, cardBorder));
    }

    spinMinerThreads->setStyleSheet(QString(
        "QSpinBox { background-color: transparent; color: %1; border: none; padding: 2px 6px; font-size: 12px; font-weight: bold; }"
    ).arg(textPrimary));

    const QString focCol = light ? QStringLiteral("#3E5B94") : QStringLiteral("#93B4F0");

    if (btnMinerThreadsDec) {
        btnMinerThreadsDec->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: %2; border: none; border-right: 1px solid %3; "
            "border-top-left-radius: 6px; border-bottom-left-radius: 6px; font-size: 16px; font-weight: bold; padding: 0px; }"
            "QPushButton:hover:enabled { background-color: %4; }"
            "QPushButton:pressed:enabled { background-color: %5; }"
            "QPushButton:disabled { background-color: transparent; color: %6; }"
            "QPushButton:focus { outline: none; border: 1.5px solid %7; }"
        ).arg(stepBtnBg, stepBtnText, cardBorder, stepBtnHover, stepBtnPressed, stepBtnDisabled, focCol));
    }

    if (btnMinerThreadsInc) {
        btnMinerThreadsInc->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: %2; border: none; border-left: 1px solid %3; "
            "border-top-right-radius: 6px; border-bottom-right-radius: 6px; font-size: 16px; font-weight: bold; padding: 0px; }"
            "QPushButton:hover:enabled { background-color: %4; }"
            "QPushButton:pressed:enabled { background-color: %5; }"
            "QPushButton:disabled { background-color: transparent; color: %6; }"
            "QPushButton:focus { outline: none; border: 1.5px solid %7; }"
        ).arg(stepBtnBg, stepBtnText, cardBorder, stepBtnHover, stepBtnPressed, stepBtnDisabled, focCol));
    }

    if (btnRegCoinLock) {
        btnRegCoinLock->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: %2; border: 1.5px solid #F5897C; border-radius: 6px; padding: 6px 10px; font-size: 12px; font-weight: bold; }"
            "QPushButton:hover:enabled { background-color: #F5897C; color: #231817; border-color: #D96B5E; }"
            "QPushButton:pressed:enabled { background-color: #D96B5E; color: #FFFFFF; border-color: #A6362B; }"
            "QPushButton:disabled { background-color: %3; color: %4; border: 1px solid %5; }"
            "QPushButton:focus { outline: none; border: 1.5px solid %6; }"
        ).arg(salmonBtnBg, salmonBtnText, disabledBtnBg, stepBtnDisabled, disabledBtnBorder, focCol));
    }
    if (btnRegZeroPoW) {
        btnRegZeroPoW->setStyleSheet(
            QString(
                "QPushButton { background-color: %1; color: %2; border: 1px solid #7695CD; border-radius: 6px; padding: 6px 10px; font-size: 12px; font-weight: 600; }"
                "QPushButton:hover:enabled { background-color: %3; color: %4; border-color: %5; }"
                "QPushButton:pressed:enabled { background-color: %6; color: %7; border-color: #7695CD; }"
                "QPushButton:focus { outline: none; border: 1.5px solid %8; }"
            ).arg(slateBtnBg, slateBtnText, slateBtnHoverBg, slateBtnHoverText, slateBtnHoverBorder, slateBtnPressedBg, slateBtnText, focCol) +
            QString("QPushButton:disabled { background-color: %1; color: %2; border: 1px solid %3; }")
                .arg(disabledBtnBg, stepBtnDisabled, disabledBtnBorder));
    }

    if (btnFullScreenMinerHub) {
        if (fMinerHubFullScreen) {
            btnFullScreenMinerHub->setText(tr("Exit Full Screen (Esc)"));
            btnFullScreenMinerHub->setToolTip(tr("Exit Full Screen mode (Esc / F11)"));
            btnFullScreenMinerHub->setStyleSheet(QString(
                "QPushButton { background-color: %1; color: %2; border: 1px solid #7695CD; border-radius: 6px; padding: 0px 12px; font-size: 12px; font-weight: 600; }"
                "QPushButton:hover { background-color: %3; color: %4; border-color: %5; }"
                "QPushButton:pressed { background-color: %6; color: %2; }"
                "QPushButton:focus { outline: none; border: 1.5px solid %7; }"
            ).arg(slateBtnBg, slateBtnText, slateBtnHoverBg, slateBtnHoverText, slateBtnHoverBorder, slateBtnPressedBg, focCol));
        } else {
            btnFullScreenMinerHub->setText(tr("Full Screen"));
            btnFullScreenMinerHub->setToolTip(tr("Expand Miner & Validator Hub to Full Screen (F11)"));
            btnFullScreenMinerHub->setStyleSheet(QString(
                "QPushButton { background-color: %1; color: %2; border: 1px solid #7695CD; border-radius: 6px; padding: 0px 12px; font-size: 12px; font-weight: 600; }"
                "QPushButton:hover { background-color: %3; color: %4; border-color: %5; }"
                "QPushButton:pressed { background-color: %6; color: %7; }"
                "QPushButton:focus { outline: none; border: 1.5px solid %8; }"
            ).arg(stepBtnBg, stepBtnText, slateBtnHoverBg, slateBtnHoverText, slateBtnHoverBorder, slateBtnPressedBg, slateBtnText, focCol));
        }
    }

    const QString rosterPillCss = QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 0px 10px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { border-color: #7695CD; color: %4; }"
        "QPushButton:checked { background-color: %5; color: %6; border: 1px solid #7695CD; }"
        "QPushButton:checked:hover { background-color: %7; color: %8; border-color: %9; }"
        "QPushButton:focus { outline: none; border: 1.5px solid %10; }"
    ).arg(innerBg, textSecondary, cardBorder, textPrimary, slateBtnBg, slateBtnText, slateBtnHoverBg, slateBtnHoverText, slateBtnHoverBorder, focCol);
    for (QPushButton* b : {btnFilterActive, btnFilterElected, btnFilterExt, btnFilterVps, btnFilterExpired, btnFilterAll, btnToggleTrackReg}) {
        if (b) b->setStyleSheet(rosterPillCss);
    }
    if (comboTrackFilter) {
        comboTrackFilter->setStyleSheet(QString(
            "QComboBox#comboTrackFilter { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 0px 22px 0px 8px; font-size: 12px; font-weight: bold; }"
            "QComboBox#comboTrackFilter:hover { border-color: #7695CD; }"
            "QComboBox#comboTrackFilter:focus { outline: none; border: 1.5px solid %4; }"
            "QComboBox#comboTrackFilter::drop-down { border: none; width: 18px; }"
            "QComboBox#comboTrackFilter QAbstractItemView { background-color: %1; color: %2; "
            "border: 1px solid %3; selection-background-color: #7695CD; selection-color: #FFFFFF; outline: 0; }"
        ).arg(innerBg, textPrimary, cardBorder, focCol));
    }
    if (editMinerSearch) {
        editMinerSearch->setStyleSheet(QString(
            "QLineEdit#editMinerSearch { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 0px 8px; font-size: 12px; }"
            "QLineEdit#editMinerSearch:focus { border-color: #7695CD; }"
        ).arg(innerBg, textPrimary, cardBorder));
        QPalette pal = editMinerSearch->palette();
        pal.setColor(QPalette::PlaceholderText, light ? QColor("#64748B") : QColor("#94A3B8"));
        editMinerSearch->setPalette(pal);
    }

    if (lockExpiryBanner && lblLockExpiryWarning && btnRenewLock) {
        lockExpiryBanner->setStyleSheet(QString(
            "QFrame#lockExpiryBanner { background-color: %1; border-top: 1px solid %2; border-right: 1px solid %2; "
            "border-bottom: 1px solid %2; border-left: 4px solid #F5897C; border-radius: 8px; }"
        ).arg(innerBg, cardBorder));
        if (lblLockExpiryIcon) {
            lblLockExpiryIcon->setStyleSheet(".QLabel { background: transparent; border: none; }");
            lblLockExpiryIcon->setPixmap(MakeMinerHubVectorPixmap(MinerHubGlyph::Clock, QColor("#C94A3E"), 14));
        }
        lblLockExpiryWarning->setStyleSheet(QString(
            ".QLabel { color: %1; background: transparent; border: none; font-size: 12px; font-weight: bold; }"
        ).arg(textPrimary));
        btnRenewLock->setStyleSheet(
            QString(
                "QPushButton { background-color: %1; color: %2; border: 1px solid #7695CD; border-radius: 6px; padding: 5px 12px; font-size: 12px; font-weight: 600; }"
                "QPushButton:hover:enabled { background-color: %3; color: %4; border-color: %5; }"
                "QPushButton:pressed:enabled { background-color: %6; color: %2; }"
            ).arg(slateBtnBg, slateBtnText, slateBtnHoverBg, slateBtnHoverText, slateBtnHoverBorder, slateBtnPressedBg) +
            QString("QPushButton:disabled { background-color: %1; color: %2; border-color: %3; }")
                .arg(disabledBtnBg, stepBtnDisabled, disabledBtnBorder));
    }

    statsStripFrame->setStyleSheet(QString(
        "QFrame#statsStripFrame { background-color: %1; border: 1px solid %2; border-radius: 8px; }"
    ).arg(innerBg, cardBorder));

    QString statTitleCss = QString(".QLabel { color: %1; font-size: 12px; font-weight: 600; background: transparent; border: none; }").arg(textSecondary);
    QString statValCss = QString(".QLabel { color: %1; font-size: 14px; font-weight: bold; background: transparent; border: none; }").arg(textPrimary);
    for (QLabel* lbl : {lblStatMyMinersTitle, lblStatHitsTitle, lblStatEarnedTitle, lblStatImmatureTitle, lblStatAccruedTitle}) {
        if (lbl) lbl->setStyleSheet(statTitleCss);
    }
    for (QLabel* lbl : {lblStatMyMinersVal, lblStatHitsVal, lblStatEarnedVal, lblStatImmatureVal, lblStatAccruedVal}) {
        if (lbl) lbl->setStyleSheet(statValCss);
    }

    tableMyMiners->setStyleSheet(QString(
        "QTableWidget#tableMyMiners { background-color: %1; alternate-background-color: %2; color: %3; border: 1px solid %4; border-radius: 8px; font-size: 13px; }"
        "QTableWidget#tableMyMiners:focus { outline: none; border: 1.5px solid %7; }"
        "QTableWidget#tableMyMiners::item { padding: 5px 8px; border: none; }"
        "QHeaderView::section { background-color: %5; color: %6; font-size: 12px; font-weight: bold; padding: 6px 8px; border: none; border-bottom: 2px solid #7695CD; }"
    ).arg(cardBg, tableAltBg, textPrimary, cardBorder, headerBg, headerText, focCol));

    fForceMinerTableRefresh = true;
    refreshMinerHubStatus();
}

void MinerHubWidget::showEvent(QShowEvent* event)
{
    PWidget::showEvent(event);
    fForceMinerTableRefresh = true;
    refreshMinerHubStatus();
}

void MinerHubWidget::refreshMinerHubStatus()
{
    if (!minerHubCard || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
    bool fGenerating = fGenerateBitcoins.load();
    const bool fAnyExtActive = HasAnyActiveExternalAdamMiner(65);
    const uint64_t nExtDigest = GetExternalAdamMinerActivityDigest(65);
    int nConfiguredThreads = GetConfiguredMinerThreads();
    int nThreads = (fGenerating && nConfiguredThreads > 0)
        ? nConfiguredThreads
        : GetGenProcLimit();
    if (nThreads <= 0) nThreads = spinMinerThreads->value();
    if (nThreads <= 0) nThreads = std::max(1, (int)std::thread::hardware_concurrency());

    size_t nPoolSize = cachedMinerStatsHeight >= 0 ? (size_t)lblMinerStatusBadge->property("lastPoolSize").toInt() : 0;
    int nTipHeight = -1;
    {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain && chainActive.Tip()) {
            nTipHeight = chainActive.Height();
            const int nLastBadgeHeight = lblMinerStatusBadge->property("lastPoolHeight").isValid()
                ? lblMinerStatusBadge->property("lastPoolHeight").toInt()
                : -1;
            if (nTipHeight != nLastBadgeHeight || nPoolSize == 0) {
                nPoolSize = GetAdamMinerPoolSnapshot(nTipHeight)->vPool.size();
                lblMinerStatusBadge->setProperty("lastPoolSize", (int)nPoolSize);
                lblMinerStatusBadge->setProperty("lastPoolHeight", nTipHeight);
            }
        }
    }

    bool fWalletLockedNoHotMN = false;
#ifdef ENABLE_WALLET
    fWalletLockedNoHotMN = pwalletMain && pwalletMain->IsLocked() &&
        !fMasterNode && amnodeman.GetActiveMasternodesCopy().empty();
#endif

    if (fGenerating) {
        if (spinMinerThreads->value() != nThreads && !spinMinerThreads->hasFocus()) {
            spinMinerThreads->blockSignals(true);
            spinMinerThreads->setValue(std::min(nThreads, spinMinerThreads->maximum()));
            spinMinerThreads->blockSignals(false);
        }
        if (fWalletLockedNoHotMN) {
            lblMinerStatusBadge->setText(tr("⚠ WALLET LOCKED — UNLOCK TO MINE (%1T) • Pool: %2").arg(nThreads).arg(nPoolSize));
            lblMinerStatusBadge->setStyleSheet(
                ".QLabel { color: #f59e0b; background-color: rgba(245, 158, 11, 0.16); border: 1px solid rgba(245, 158, 11, 0.45); border-radius: 6px; padding: 3px 8px; font-weight: bold; font-size: 12px; }");
            btnToggleMining->setText(tr("Unlock Wallet to Mine"));
            btnToggleMining->setStyleSheet(
                "QPushButton { background-color: #d97706; color: #FFFFFF; border: 1px solid #b45309; border-radius: 6px; padding: 6px 14px; font-weight: bold; font-size: 12px; }"
                "QPushButton:hover { background-color: #b45309; }"
                "QPushButton:focus { outline: none; border: 2px solid #fbbf24; }"
            );
        } else {
            lblMinerStatusBadge->setText(tr("● ACTIVE (%1T) • Pool: %2").arg(nThreads).arg(nPoolSize));
            lblMinerStatusBadge->setStyleSheet(QString(".QLabel { color: %1; font-weight: bold; font-size: 13px; background: transparent; border: none; }")
                                                   .arg(isLightTheme() ? "#047857" : "#4ADE80"));
            btnToggleMining->setText(tr("Stop CPU Mining"));
            btnToggleMining->setStyleSheet(
                "QPushButton { background-color: #C94A3E; color: #FFFFFF; border: 1px solid #A8382E; border-radius: 6px; padding: 6px 14px; font-weight: bold; font-size: 12px; }"
                "QPushButton:hover { background-color: #A8382E; }"
                "QPushButton:focus { outline: none; border: 2px solid #93B4F0; }"
            );
        }
    } else {
        if (fAnyExtActive) {
            lblMinerStatusBadge->setText(tr("● EXT MINER • Pool: %1").arg(nPoolSize));
            lblMinerStatusBadge->setStyleSheet(QString(".QLabel { color: %1; font-weight: bold; font-size: 13px; background: transparent; border: none; }")
                                                   .arg(isLightTheme() ? "#3E5B94" : "#93B4F0"));
        } else {
            lblMinerStatusBadge->setText(tr("○ STOPPED • Pool: %1").arg(nPoolSize));
            lblMinerStatusBadge->setStyleSheet(QString(".QLabel { color: %1; font-weight: bold; font-size: 13px; background: transparent; border: none; }")
                                                   .arg(isLightTheme() ? "#475569" : "#CBD5E1"));
        }
        btnToggleMining->setText(tr("Start 1-Click Mining"));
        const bool lightBtn = isLightTheme();
        btnToggleMining->setStyleSheet(QString(
            "QPushButton { background-color: %1; color: #FFFFFF; border: 1px solid %2; border-radius: 6px; padding: 6px 14px; font-weight: 600; font-size: 12px; }"
            "QPushButton:hover { background-color: %3; border-color: %4; }"
            "QPushButton:pressed { background-color: %5; border-color: %6; }"
            "QPushButton:focus { outline: none; border: 2px solid %7; }"
        ).arg(lightBtn ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
              lightBtn ? QStringLiteral("#354F82") : QStringLiteral("#5B7CC4"),
              lightBtn ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2"),
              lightBtn ? QStringLiteral("#2A4270") : QStringLiteral("#6B8CD4"),
              lightBtn ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"),
              lightBtn ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"),
              lightBtn ? QStringLiteral("#1E3A8A") : QStringLiteral("#93B4F0")));
    }
    updateMinerStepperButtons();

    if (!isVisible() || fModalOpen) return;

    const bool lightThemeNow = isLightTheme();
    const QColor renewIconActiveColor(lightThemeNow ? "#3E5B94" : "#A8C1EE");
    const QColor renewIconDisabledColor(lightThemeNow ? "#94A3B8" : "#64748B");
    auto updateRenewButtonAppearance = [&](bool fLockedWallet) {
        if (!btnRenewLock) return;
        const bool fBusy = isSolvingPoWReg.load();
        btnRenewLock->setEnabled(!fBusy);
        if (fBusy) {
            btnRenewLock->setIcon(MakeMinerHubButtonIcon(MinerHubGlyph::Clock, renewIconActiveColor, renewIconDisabledColor));
            btnRenewLock->setText(tr("Renewing..."));
        } else if (fLockedWallet) {
            btnRenewLock->setIcon(MakeMinerHubButtonIcon(MinerHubGlyph::Unlock, renewIconActiveColor, renewIconDisabledColor));
            btnRenewLock->setText(tr("Unlock && Renew"));
        } else {
            btnRenewLock->setIcon(MakeMinerHubButtonIcon(MinerHubGlyph::Refresh, renewIconActiveColor, renewIconDisabledColor));
            btnRenewLock->setText(tr("Renew Now"));
        }
    };

    if (btnRenewLock) {
        const bool fLocked = pwalletMain && pwalletMain->IsLocked();
        updateRenewButtonAppearance(fLocked);
    }

#ifdef ENABLE_WALLET
    if (!pwalletMain || nTipHeight < 0) return;

    TRY_LOCK(cs_main, lockMain);
    if (!lockMain || !chainActive.Tip()) return;
    TRY_LOCK(pwalletMain->cs_wallet, lockWallet);
    if (!lockWallet) return;

    auto updateLiveAdamSolLabel = [this](CBlockIndex* pTip, int tipHeight, size_t nElectedCount, int nMnCount) {
        if (!lblAdamSolutionsLive) return;
        size_t nSolCount = 0;
        if (pTip) {
            LOCK(cs_adam_solutions);
            auto itCache = mapAdamSolutionsCache.find(pTip->GetBlockHash());
            if (itCache != mapAdamSolutionsCache.end()) {
                nSolCount = itCache->second.size();
            }
        }
        const size_t nDisplaySeats = (nElectedCount > 0)
            ? nElectedCount
            : (size_t)Params().GetConsensus().GetAdamMinersCount(tipHeight + 1);
        const int64_t nTipAge = pTip ? std::max<int64_t>(0, GetTime() - pTip->GetBlockTime()) : 0;
        const int nEffThresh = Params().GetConsensus().GetAdamEffectiveThreshold(tipHeight + 1, nTipAge, nMnCount);
        const bool fReady = ((int)nSolCount >= nEffThresh) || (tipHeight + 1 <= Params().GetConsensus().nAdamQuorumEnforcementHeight);
        const bool fLight = isLightTheme();
        const QString solBg = fReady ? (fLight ? "#EEF3FB" : "#1C2942") : (fLight ? "#FEF2F2" : "#3B1D24");
        const QString solBorder = fReady ? (fLight ? "#C6D5EE" : "#4A6A9E") : (fLight ? "#FCA5A5" : "#B91C1C");
        const QString solFg = fReady ? (fLight ? "#3E5B94" : "#CBE0FF") : (fLight ? "#B91C1C" : "#FCA5A5");
        lblAdamSolutionsLive->setText(
            tr("Puzzles: %1 / %2 (Min %3)  •  %4s / %5s")
                .arg(nSolCount)
                .arg(nDisplaySeats)
                .arg(nEffThresh)
                .arg(nTipAge)
                .arg(Params().GetConsensus().nTargetSpacing));
        lblAdamSolutionsLive->setStyleSheet(QString(
            "QLabel#lblAdamSolutionsLive { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: bold; }"
        ).arg(solBg, solFg, solBorder));
        GUIUtil::setRichToolTip(lblAdamSolutionsLive, tr("<qt><b>Live Block #%1 ADAM Solutions:</b> %2 cached solutions out of %3 elected seats (quorum threshold: %4).<br/><b>Time since Block #%5:</b> %6s</qt>")
            .arg(tipHeight + 1).arg(nSolCount).arg(nDisplaySeats).arg(nEffThresh).arg(tipHeight).arg(nTipAge));
    };

    updateLiveAdamSolLabel(chainActive.Tip(), nTipHeight, (size_t)cachedElectedSeatsCount, cachedActiveMnCount);

    size_t nCurrentWalletSize = pwalletMain->mapWallet.size();
    const int64_t nNowSec = GetTime();
    const bool fExtAgeTick = fAnyExtActive && (nNowSec - cachedExtRefreshTime >= 15);
    if (!fForceMinerTableRefresh &&
        !fExtAgeTick &&
        nTipHeight == cachedMinerStatsHeight &&
        nCurrentWalletSize == cachedMinerStatsWalletSize &&
        fGenerating == cachedMinerGenerating &&
        nExtDigest == cachedExtMinerDigest) {
        return;
    }

    cachedExtRefreshTime = nNowSec;
    cachedMinerStatsHeight = nTipHeight;
    cachedMinerStatsWalletSize = nCurrentWalletSize;
    cachedMinerGenerating = fGenerating;
    cachedExtMinerDigest = nExtDigest;
    fForceMinerTableRefresh = false;

    enum MinerTrackType {
        TRACK_BOOTSTRAP = 0,
        TRACK_ZEROCOIN = 1,
        TRACK_COIN_LOCK = 3,
        TRACK_MASTERNODE = 4
    };

    struct MyMinerEntry {
        CKeyID keyId;
        CKeyID payoutKeyId;
        CPubKey pubKey;
        QString mnAlias;
        MinerTrackType track = TRACK_BOOTSTRAP;
        bool inActivePool = false;
        bool hasExplicitReg = false;
        bool fRegPending = false;
        int nRegHeight = -1;
        int nUnlockHeight = 0;
        bool fLockSpent = false;
        bool isUnregisteredExt = false;
        ExternalMinerKind extKind = ExternalMinerKind::UNKNOWN;
        int nPaidHits = 0;
        int nPuzzlesSolved = 0;
        int nCoordSigned = 0;
        CAmount nEarned = 0;
        CAmount nAccrued = 0;
        int nAccruedLastCreditHeight = 0;
        int nLastHitHeight = -1;
        int nLastPuzzleHeight = -1;
        int nLastCoordHeight = -1;
    };

    std::map<CKeyID, MyMinerEntry> mapMyMiners;
    std::map<CKeyID, CKeyID> mapPayoutToMinerKey;

    // Map collateral outpoints from wallet.dat mnmeta to their alias
    std::map<COutPoint, std::string> mapWalletMetaOutpointAlias;
    for (const CMasternodeWalletRecord& rec : pwalletMain->GetAllMasternodeMeta()) {
        if (!rec.collateralOutpoint.IsNull() && !rec.strAlias.empty()) {
            mapWalletMetaOutpointAlias[rec.collateralOutpoint] = rec.strAlias;
        }
    }

    // 1. Inspect active network pool at current tip (including Masternodes owned by this wallet / mnmeta / KTDIP3)
    const CAdamMinerPoolSnapshotCPtr poolSnap = GetAdamMinerPoolSnapshot(nTipHeight);
    const std::set<CPubKey>& setMNKeys = poolSnap->setMasternodeKeys;
    const std::set<CPubKey>& setCoinLockKeys = poolSnap->setCoinLockKeys;
    const dip3::CDeterministicMNListCPtr dip3List = deterministicMNManager
        ? deterministicMNManager->GetListAtChainTipPtr()
        : dip3::CDeterministicMNListCPtr();
    for (const CPubKey& pk : poolSnap->vPool) {
        if (!pk.IsValid()) continue;
        CKeyID kid = pk.GetID();
        bool isMyKey = pwalletMain->HaveKey(kid);
        CKey dummyMnPriv;
        if (!isMyKey && llmq::GetMasternodePrivKey(pk, dummyMnPriv)) {
            isMyKey = true;
        }

        CKeyID collateralKeyId;
        std::string mnAlias;
        COutPoint colOut;
        bool hasColOut = false;
        const dip3::CDeterministicMN* dmn = dip3List ? dip3List->GetMNByOwner(pk) : nullptr;
        if (dmn && !dmn->state.IsRevoked()) {
            if (!dmn->collateralOutpoint.IsNull()) {
                colOut = dmn->collateralOutpoint;
                hasColOut = true;
            }
            if (!dmn->state.scriptPayout.empty()) {
                if (pwalletMain->IsMine(CTxOut(0, dmn->state.scriptPayout)) & ISMINE_ALL) {
                    isMyKey = true;
                }
                CTxDestination payoutDest;
                if (ExtractDestination(dmn->state.scriptPayout, payoutDest)) {
                    if (const CKeyID* pPayoutKey = boost::get<CKeyID>(&payoutDest)) {
                        collateralKeyId = *pPayoutKey;
                    }
                }
            }
            for (const auto& payee : dmn->state.vPayees) {
                if (!payee.scriptPubKey.empty() && (pwalletMain->IsMine(CTxOut(0, payee.scriptPubKey)) & ISMINE_ALL)) {
                    isMyKey = true;
                    break;
                }
            }
        }
        if (hasColOut) {
            auto itAlias = mapWalletMetaOutpointAlias.find(colOut);
            if (itAlias != mapWalletMetaOutpointAlias.end()) {
                isMyKey = true;
                mnAlias = itAlias->second;
            }
            auto itWtx = pwalletMain->mapWallet.find(colOut.hash);
            if (itWtx != pwalletMain->mapWallet.end() && colOut.n < itWtx->second.vout.size()) {
                const CTxOut& colTxOut = itWtx->second.vout[colOut.n];
                if (pwalletMain->IsMine(colTxOut) & ISMINE_ALL) {
                    isMyKey = true;
                }
                if (collateralKeyId.IsNull()) {
                    CTxDestination colDest;
                    if (ExtractDestination(colTxOut.scriptPubKey, colDest)) {
                        if (const CKeyID* pColKey = boost::get<CKeyID>(&colDest)) {
                            collateralKeyId = *pColKey;
                        }
                    }
                }
            }
        }

        if (isMyKey) {
            MyMinerEntry& e = mapMyMiners[kid];
            e.keyId = kid;
            e.pubKey = pk;
            e.inActivePool = true;
            if (!collateralKeyId.IsNull()) {
                e.payoutKeyId = collateralKeyId;
                mapPayoutToMinerKey[collateralKeyId] = kid;
            }
            if (!mnAlias.empty()) {
                e.mnAlias = QString::fromStdString(mnAlias);
            }
            if (setMNKeys.count(pk)) {
                e.track = TRACK_MASTERNODE;
            } else if (setCoinLockKeys.count(pk)) {
                e.track = TRACK_COIN_LOCK;
            } else {
                // Tentatively Bootstrap fallback until upgraded by an explicit Zero-PoW tx in Pass 2a
                e.track = TRACK_BOOTSTRAP;
            }
        }
    }

    const int nAdamStartHeight = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;
    const int nModelDStartHeight = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;

    // 2a+2b+immature+ext-miner single-pass wallet scan over pwalletMain->mapWallet
    const std::vector<ExternalAdamMinerInfo> vActiveExtMiners = GetActiveExternalAdamMiners(65);
    std::set<CKeyID> setActiveExtKeyIds;
    for (const ExternalAdamMinerInfo& extInfo : vActiveExtMiners) {
        setActiveExtKeyIds.insert(extInfo.keyId);
    }

    struct DirectPayoutAgg {
        CAmount nEarned;
        int nPaidHits;
        int nLastHitHeight;
        DirectPayoutAgg() : nEarned(0), nPaidHits(0), nLastHitHeight(-1) {}
    };
    std::map<CKeyID, DirectPayoutAgg> mapDirectPayoutByKey;
    std::map<CKeyID, std::pair<int, CAmount> > mapExtCoinbaseByKey;

    int nMinerValidatorHits = 0;
    CAmount nMinerValidatorEarned = 0;
    int nPosStakeHits = 0;
    CAmount nPosStakeEarned = 0;
    CAmount nImmatureBalance = 0;

    for (const auto& pair : pwalletMain->mapWallet) {
        const uint256& txid = pair.first;
        const CWalletTx& wtx = pair.second;

        int nTxHeight = nTipHeight;
        if (!wtx.hashBlock.IsNull()) {
            auto itBlk = mapBlockIndex.find(wtx.hashBlock);
            if (itBlk != mapBlockIndex.end() && itBlk->second) {
                nTxHeight = itBlk->second->nHeight;
            }
        }

        // Explicit Coin-Lock / Zero-Coin registration discovery
        bool fTxConflicted = false;
        int nTxDepth = wtx.GetDepthAndMempool(fTxConflicted);
        bool fTxValidForReg = !wtx.isAbandoned() && !fTxConflicted && (nTxDepth > 0 || (nTxDepth == 0 && wtx.InMempool()));
        if (fTxValidForReg) {
            for (size_t i = 0; i < wtx.vout.size(); ++i) {
                const CTxOut& vout = wtx.vout[i];
                if (vout.scriptPubKey.size() < 60) continue;

                CPubKey regPubKey;
                int64_t lockTime = 0;
                CKeyID pubkeyHash;
                std::vector<unsigned char> nonce;
                uint256 challenge;

                bool isCoinLock = MatchCoinLockRegistration(vout.scriptPubKey, regPubKey, lockTime, pubkeyHash);
                bool isPoWLock = !isCoinLock && MatchPoWLockRegistration(vout.scriptPubKey, nonce, challenge, regPubKey, lockTime, pubkeyHash);

                if ((isCoinLock || isPoWLock) && regPubKey.IsValid()) {
                    CKeyID kid = regPubKey.GetID();
                    if (pwalletMain->HaveKey(kid) || (pwalletMain->IsMine(vout) & ISMINE_ALL)) {
                        MyMinerEntry& e = mapMyMiners[kid];
                        e.keyId = kid;
                        e.pubKey = regPubKey;
                        e.hasExplicitReg = true;
                        if (nTxHeight >= e.nRegHeight) {
                            e.nRegHeight = nTxHeight;
                            const bool fZeroCoinReg = !isCoinLock && vout.nValue == 0;
                            if (fZeroCoinReg) {
                                const int nBaseH = (nTxDepth == 0) ? (nTipHeight + 1) : nTxHeight;
                                e.nUnlockHeight = (int)std::min<int64_t>(lockTime, (int64_t)nBaseH + GetZeroCoinRegPeriod(nBaseH));
                            } else {
                                e.nUnlockHeight = (int)lockTime;
                            }
                            e.fLockSpent = pwalletMain->IsSpent(txid, i);
                            e.fRegPending = (nTxDepth == 0);
                            if (e.track != TRACK_MASTERNODE) {
                                if (isCoinLock || vout.nValue == MINER_REGISTRATION_LOCK_AMOUNT) {
                                    e.track = TRACK_COIN_LOCK;
                                } else if (vout.nValue == 0) {
                                    e.track = TRACK_ZEROCOIN;
                                }
                            }
                        }
                    }
                }
            }
        }

        // Accumulate immature coinbase/coinstake credits identically to CWallet::GetImmatureBalance()
        if ((wtx.IsCoinBase() || wtx.IsCoinStake()) && wtx.GetBlocksToMaturity() > 0) {
            nImmatureBalance += wtx.GetImmatureCredit(true);
        }

        // Accumulate Miner/Validator rewards, PoS Staking separately, and per-miner / external coinbase payouts
        if (!wtx.IsCoinBase() && !wtx.IsCoinStake()) continue;
        if (wtx.GetDepthInMainChain() <= 0) continue;

        auto recordDirectPayout = [&](const CKeyID& destKeyId, CAmount amount) {
            DirectPayoutAgg& agg = mapDirectPayoutByKey[destKeyId];
            agg.nEarned += amount;
            agg.nPaidHits++;
            if (nTxHeight > agg.nLastHitHeight) {
                agg.nLastHitHeight = nTxHeight;
            }
        };

        if (wtx.IsCoinBase()) {
            for (size_t vIdx = 0; vIdx < wtx.vout.size(); ++vIdx) {
                const CTxOut& vout = wtx.vout[vIdx];
                if (vout.nValue <= 0) continue;
                const bool fSpendableMine = (pwalletMain->IsMine(vout) & ISMINE_SPENDABLE) != 0;
                const bool fHaveExt = !setActiveExtKeyIds.empty();
                if (!fSpendableMine && !fHaveExt) continue;
                CTxDestination dest;
                const CKeyID* pKeyID = ExtractDestination(vout.scriptPubKey, dest) ? boost::get<CKeyID>(&dest) : nullptr;
                if (fSpendableMine) {
                    nMinerValidatorHits++;
                    nMinerValidatorEarned += vout.nValue;
                    if (pKeyID) {
                        recordDirectPayout(*pKeyID, vout.nValue);
                    }
                }
                if (pKeyID && setActiveExtKeyIds.count(*pKeyID) > 0) {
                    auto& extAgg = mapExtCoinbaseByKey[*pKeyID];
                    extAgg.first++;
                    extAgg.second += vout.nValue;
                }
            }
        } else if (wtx.IsCoinStake()) {
            const CAmount nDebit = wtx.GetDebit(ISMINE_SPENDABLE);
            size_t firstRewardOutIdx = 1;
            if (nDebit > 0 && wtx.vout.size() > 1 && (pwalletMain->IsMine(wtx.vout[1]) & ISMINE_SPENDABLE)) {
                // Separate staker's own principal+split outputs (vout[1..nStakeOutEnd]) from validator/MN/LLMQ rewards
                size_t nStakeOutEnd = 1;
                CAmount nStakeOutSum = wtx.vout[1].nValue;
                for (size_t k = 2; k < wtx.vout.size() && nStakeOutSum < nDebit; ++k) {
                    if (!(pwalletMain->IsMine(wtx.vout[k]) & ISMINE_SPENDABLE)) break;
                    if (wtx.vout[k].scriptPubKey != wtx.vout[1].scriptPubKey) break;
                    if (std::llabs(wtx.vout[k].nValue - wtx.vout[1].nValue) > 100) break;
                    nStakeOutEnd = k;
                    nStakeOutSum += wtx.vout[k].nValue;
                }
                firstRewardOutIdx = nStakeOutEnd + 1;
                if (nStakeOutSum > nDebit) {
                    const CAmount nNetStakeReward = nStakeOutSum - nDebit;
                    nPosStakeHits++;
                    nPosStakeEarned += nNetStakeReward;
                    CTxDestination stakeDest;
                    if (ExtractDestination(wtx.vout[1].scriptPubKey, stakeDest)) {
                        if (const CKeyID* pKeyID = boost::get<CKeyID>(&stakeDest)) {
                            recordDirectPayout(*pKeyID, nNetStakeReward);
                        }
                    }
                }
            }

            for (size_t vIdx = firstRewardOutIdx; vIdx < wtx.vout.size(); ++vIdx) {
                const CTxOut& vout = wtx.vout[vIdx];
                if (vout.nValue <= 0) continue;
                if (pwalletMain->IsMine(vout) & ISMINE_SPENDABLE) {
                    nMinerValidatorHits++;
                    nMinerValidatorEarned += vout.nValue;
                    CTxDestination dest;
                    if (ExtractDestination(vout.scriptPubKey, dest)) {
                        if (const CKeyID* pKeyID = boost::get<CKeyID>(&dest)) {
                            recordDirectPayout(*pKeyID, vout.nValue);
                        }
                    }
                }
            }
        }
    }

    for (const auto& kvPay : mapDirectPayoutByKey) {
        CKeyID targetKid = kvPay.first;
        auto itMap = mapPayoutToMinerKey.find(kvPay.first);
        if (itMap != mapPayoutToMinerKey.end()) {
            targetKid = itMap->second;
        }
        auto itMiner = mapMyMiners.find(targetKid);
        if (itMiner != mapMyMiners.end()) {
            itMiner->second.nEarned += kvPay.second.nEarned;
            itMiner->second.nPaidHits += kvPay.second.nPaidHits;
            if (kvPay.second.nLastHitHeight > itMiner->second.nLastHitHeight) {
                itMiner->second.nLastHitHeight = kvPay.second.nLastHitHeight;
            }
        }
    }

    // 2c. Bounded & chunked ADAM block scan across all ADAM heights (nAdamStartHeight .. nTipHeight, max 50 blocks/tick)
    struct AdamMinerBlockStats {
        int nPuzzlesSolved = 0;
        int nLastPuzzleHeight = -1;
        int nCoordSigned = 0;
        int nLastCoordHeight = -1;
    };
    static int s_nLastScannedHeight = -1;
    static uint256 s_hashLastScannedBlock;
    static std::map<CKeyID, AdamMinerBlockStats> s_mapAdamMinerStats;

    if (s_nLastScannedHeight >= nAdamStartHeight) {
        if (s_nLastScannedHeight > nTipHeight ||
            !chainActive[s_nLastScannedHeight] ||
            chainActive[s_nLastScannedHeight]->GetBlockHash() != s_hashLastScannedBlock) {
            s_nLastScannedHeight = -1;
            s_hashLastScannedBlock.SetNull();
            s_mapAdamMinerStats.clear();
        }
    }

    if (nTipHeight >= nAdamStartHeight && s_nLastScannedHeight < nTipHeight) {
        const int MAX_SCAN_BLOCKS_PER_TICK = 50;
        const int nStartScan = (s_nLastScannedHeight < nAdamStartHeight) ? nAdamStartHeight : (s_nLastScannedHeight + 1);
        const int nEndScan = std::min(nTipHeight, nStartScan + MAX_SCAN_BLOCKS_PER_TICK - 1);

        for (int h = nStartScan; h <= nEndScan; ++h) {
            CBlockIndex* pindex = chainActive[h];
            if (!pindex) continue;
            CBlock block;
            if (!ReadBlockFromDisk(block, pindex)) continue;

            if (block.nVersion >= 12) {
                for (size_t i = 0; i < block.vAdamMiners.size(); ++i) {
                    const CPubKey& pk = block.vAdamMiners[i];
                    if (!pk.IsValid()) continue;
                    const CKeyID kid = pk.GetID();
                    const bool isSolvedSeat = (i < block.vAdamSolutions.size() && !block.vAdamSolutions[i].empty());
                    if (isSolvedSeat) {
                        AdamMinerBlockStats& stats = s_mapAdamMinerStats[kid];
                        stats.nPuzzlesSolved++;
                        if (h > stats.nLastPuzzleHeight) stats.nLastPuzzleHeight = h;
                    }
                }
            }

            s_nLastScannedHeight = h;
            s_hashLastScannedBlock = pindex->GetBlockHash();
        }

        if (s_nLastScannedHeight < nTipHeight) {
            fForceMinerTableRefresh = true;
        }
    }

    for (auto& kv : mapMyMiners) {
        MyMinerEntry& e = kv.second;
        auto itStats = s_mapAdamMinerStats.find(e.keyId);
        if (itStats != s_mapAdamMinerStats.end()) {
            e.nPuzzlesSolved = itStats->second.nPuzzlesSolved;
            e.nLastPuzzleHeight = itStats->second.nLastPuzzleHeight;
            e.nCoordSigned = itStats->second.nCoordSigned;
            e.nLastCoordHeight = itStats->second.nLastCoordHeight;
        }
    }

    // 2d. Aggregate KTIP-0015 live accruing reward ledger balances (both wallet-wide and per-miner)
    CAmount nAccruedBalance = 0;
    std::map<CKeyID, CAmount> mapAccruedByKey;
    std::map<CKeyID, int> mapAccruedLastCreditByKey;
    if (rewardLedgerManager) {
        rewardLedgerManager->ForEachEntry([&](const CScript& script, const rewardledger::CAccruedRewardEntry& entry) {
            if (entry.nBalance <= 0) return;
            if (IsMine(*pwalletMain, script) & ISMINE_SPENDABLE) {
                nAccruedBalance += entry.nBalance;
            }
            CTxDestination dest;
            if (ExtractDestination(script, dest)) {
                if (const CKeyID* pKeyID = boost::get<CKeyID>(&dest)) {
                    CKeyID targetKid = *pKeyID;
                    auto itMap = mapPayoutToMinerKey.find(*pKeyID);
                    if (itMap != mapPayoutToMinerKey.end()) {
                        targetKid = itMap->second;
                    }
                    mapAccruedByKey[targetKid] += entry.nBalance;
                    mapAccruedLastCreditByKey[targetKid] = std::max(mapAccruedLastCreditByKey[targetKid], entry.nLastCreditHeight);
                    auto itMiner = mapMyMiners.find(targetKid);
                    if (itMiner != mapMyMiners.end()) {
                        itMiner->second.nAccrued += entry.nBalance;
                        itMiner->second.nAccruedLastCreditHeight = std::max(itMiner->second.nAccruedLastCreditHeight, entry.nLastCreditHeight);
                    }
                }
            }
        });
    }

    // 3. Filter to miners that are either in the active pool OR explicitly registered via Coin-Lock / Zero-Coin
    std::vector<MyMinerEntry> vDisplayMiners;
    std::set<CKeyID> seenDisplayKeys;
    int nMyActivePoolCount = 0;
    for (const auto& kv : mapMyMiners) {
        const MyMinerEntry& e = kv.second;
        if (e.inActivePool || e.hasExplicitReg) {
            vDisplayMiners.push_back(e);
            if (!e.keyId.IsNull()) seenDisplayKeys.insert(e.keyId);
            if (!e.payoutKeyId.IsNull()) seenDisplayKeys.insert(e.payoutKeyId);
            if (e.inActivePool) nMyActivePoolCount++;
        }
    }

    // Also include active external RPC miners (cpuminer/ccminer) polling for addresses not yet registered in ADAM
    for (const ExternalAdamMinerInfo& extInfo : vActiveExtMiners) {
        if (seenDisplayKeys.count(extInfo.keyId)) continue;
        MyMinerEntry extEntry;
        extEntry.keyId = extInfo.keyId;
        extEntry.isUnregisteredExt = true;
        extEntry.extKind = extInfo.kind;
        auto itExtAcc = mapAccruedByKey.find(extInfo.keyId);
        if (itExtAcc != mapAccruedByKey.end()) {
            extEntry.nAccrued = itExtAcc->second;
            extEntry.nAccruedLastCreditHeight = mapAccruedLastCreditByKey[extInfo.keyId];
        }
        auto itExtCb = mapExtCoinbaseByKey.find(extInfo.keyId);
        if (itExtCb != mapExtCoinbaseByKey.end()) {
            extEntry.nPaidHits = itExtCb->second.first;
            extEntry.nEarned = itExtCb->second.second;
        }
        vDisplayMiners.push_back(extEntry);
        seenDisplayKeys.insert(extInfo.keyId);
    }

    // Sort: Unregistered External RPC miners at top so active cpuminer/ccminer workers are immediately visible,
    // then Active in pool (MN > Coin-Lock > Zero-Coin > Bootstrap), then Earned > Puzzles > CoordSigned
    std::sort(vDisplayMiners.begin(), vDisplayMiners.end(), [](const MyMinerEntry& a, const MyMinerEntry& b) {
        if (a.isUnregisteredExt != b.isUnregisteredExt) return a.isUnregisteredExt > b.isUnregisteredExt;
        if (a.inActivePool != b.inActivePool) return a.inActivePool > b.inActivePool;
        if (a.track != b.track) return a.track > b.track;
        if (a.nEarned != b.nEarned) return a.nEarned > b.nEarned;
        if (a.nPuzzlesSolved != b.nPuzzlesSolved) return a.nPuzzlesSolved > b.nPuzzlesSolved;
        if (a.nCoordSigned != b.nCoordSigned) return a.nCoordSigned > b.nCoordSigned;
        return a.nRegHeight > b.nRegHeight;
    });

    // 4. Compute live committee election for next block (nTipHeight + 1)
    int nNextHeight = nTipHeight + 1;
    uint256 nextSeed = GetAdamSeed(chainActive.Tip());
    std::vector<CPubKey> vElectedMiners, vStandbyMiners;
    CPubKey coordinatorKey;
    SelectAdamNodes(nextSeed, Params().GetConsensus(), vElectedMiners, coordinatorKey, nNextHeight, nullptr, &vStandbyMiners);
    const llmq::CQuorum activeQuorum = llmq::GetActiveQuorum(nNextHeight, chainActive.Tip());
    const int nQuorumSize = static_cast<int>(activeQuorum.members.size());
    std::map<CPubKey, int> mapQuorumSeatByKey;
    for (size_t qi = 0; qi < activeQuorum.members.size(); ++qi) {
        if (activeQuorum.members[qi].pubKeyMasternode.IsValid()) {
            mapQuorumSeatByKey[activeQuorum.members[qi].pubKeyMasternode] = static_cast<int>(qi) + 1;
        }
    }
    const std::vector<CPubKey> vFallbackCoords = GetAdamFallbackCoordinatorCandidates(
        nNextHeight, coordinatorKey, vElectedMiners, chainActive.Tip());
    std::map<CPubKey, int> mapFallbackCoordRank;
    for (size_t fi = 0; fi < vFallbackCoords.size(); ++fi) {
        if (vFallbackCoords[fi].IsValid()) {
            mapFallbackCoordRank[vFallbackCoords[fi]] = static_cast<int>(fi) + 1;
        }
    }
    cachedElectedSeatsCount = (int)vElectedMiners.size();
    cachedActiveMnCount = (int)setMNKeys.size();
    updateLiveAdamSolLabel(chainActive.Tip(), nTipHeight, vElectedMiners.size(), (int)setMNKeys.size());

    const auto activeMns = amnodeman.GetActiveMasternodesCopy();
    auto isLocalHotMasternodeKey = [&activeMns, &dip3List](const CPubKey& pk) -> bool {
        if (!pk.IsValid() || activeMns.empty()) {
            return false;
        }
        const dip3::CDeterministicMN* dmn = dip3List ? dip3List->GetMNByOwner(pk) : nullptr;
        const bool hasValidDip3Bls = dmn && !dmn->state.IsRevoked() && dmn->state.blsPubKeyOperator.IsValid();
        for (const auto& activeMn : activeMns) {
            if (activeMn.pubKeyMasternode.IsValid() &&
                (activeMn.pubKeyMasternode == pk ||
                 CXOnlyPubKey(activeMn.pubKeyMasternode) == CXOnlyPubKey(pk))) {
                return true;
            }
            if (hasValidDip3Bls && activeMn.blsKeyMasternode.IsValid() &&
                CBLSPubKey(activeMn.blsKeyMasternode) == dmn->state.blsPubKeyOperator) {
                return true;
            }
        }
        return false;
    };

    int nElectedNowCount = 0;
    int nRemoteActiveCount = 0;
    int nLocalHashingCount = 0;
    int nLocalStoppedCount = 0;
    int nRegExtCount = 0;
    int nUnregExtCount = 0;
    for (const MyMinerEntry& e : vDisplayMiners) {
        if (e.isUnregisteredExt) {
            nUnregExtCount++;
            continue;
        }
        if (!e.pubKey.IsValid()) continue;
        const bool isRemoteMN = (e.track == TRACK_MASTERNODE && !isLocalHotMasternodeKey(e.pubKey));
        const bool isExtActive = !isRemoteMN && (
            IsExternalAdamMinerActive(e.keyId, 65) ||
            (!e.payoutKeyId.IsNull() && IsExternalAdamMinerActive(e.payoutKeyId, 65))
        );
        const bool isRowHashing = isRemoteMN || fGenerating || isExtActive;
        if (e.inActivePool) {
            if (isRemoteMN) {
                nRemoteActiveCount++;
            } else if (isRowHashing) {
                nLocalHashingCount++;
            } else {
                nLocalStoppedCount++;
            }
            if (isExtActive) {
                nRegExtCount++;
            }
        }
        if (e.inActivePool &&
            (e.pubKey == coordinatorKey ||
             mapQuorumSeatByKey.count(e.pubKey) > 0 ||
             std::find(vElectedMiners.begin(), vElectedMiners.end(), e.pubKey) != vElectedMiners.end())) {
            nElectedNowCount++;
        }
    }

    // 5. Update Summary Strip
    QString seatsText;
    if (nLocalStoppedCount == 0) {
        seatsText = tr("%1 Active (%2 Elected)").arg(nMyActivePoolCount).arg(nElectedNowCount);
    } else if (nLocalHashingCount == 0 && nRemoteActiveCount > 0) {
        seatsText = tr("%1 VPS • %2 Stopped").arg(nRemoteActiveCount).arg(nLocalStoppedCount);
    } else if (nLocalHashingCount + nRemoteActiveCount > 0) {
        seatsText = tr("%1 Active • %2 Stopped").arg(nLocalHashingCount + nRemoteActiveCount).arg(nLocalStoppedCount);
    } else {
        seatsText = tr("0 Active (%1 Stopped)").arg(nLocalStoppedCount);
    }
    const int nTotalExtCount = nRegExtCount + nUnregExtCount;
    if (nTotalExtCount > 0) {
        seatsText += tr(" • %1 Ext RPC").arg(nTotalExtCount);
    }
    lblStatMyMinersVal->setText(seatsText);
    const QString seatsTip = tr("<qt><b>Registered Pool Seats:</b> %1<br/>"
                                "• Active Local Miners (CPU / External): %2<br/>"
                                "• Remote VPS Masternodes (24/7): %3<br/>"
                                "• Stopped / Idle Local Seats: %4<br/>"
                                "• External RPC Miners (cpuminer / ccminer): %5 (%6 Reg, %7 Unreg)<br/>"
                                "• Elected in Next Block (#%8): %9</qt>")
        .arg(nMyActivePoolCount)
        .arg(nLocalHashingCount)
        .arg(nRemoteActiveCount)
        .arg(nLocalStoppedCount)
        .arg(nTotalExtCount)
        .arg(nRegExtCount)
        .arg(nUnregExtCount)
        .arg(nNextHeight)
        .arg(nElectedNowCount);
    GUIUtil::setRichToolTip(lblStatMyMinersVal, seatsTip);
    if (lblStatMyMinersTitle) GUIUtil::setRichToolTip(lblStatMyMinersTitle, seatsTip);

    const int displayUnit = (walletModel && walletModel->getOptionsModel())
        ? walletModel->getOptionsModel()->getDisplayUnit()
        : BitcoinUnits::PIV;
    const int nMatConfs = Params().GetConsensus().nCoinbaseMaturity + 1;
    if (lblStatImmatureTitle) {
        lblStatImmatureTitle->setText(tr("Immature (%1 Conf)").arg(nMatConfs));
    }

    const QString hitsStr = (nMinerValidatorHits == 1)
        ? tr("1 hit")
        : tr("%1 hits").arg(QLocale().toString(nMinerValidatorHits));
    const QString hitsTip = tr("<qt><b>Miner &amp; Validator Reward Payouts:</b> %1<br/>"
                               "• PoS Staking Rewards (separate): %2<br/>"
                               "• Combined Wallet Reward Payouts: %3</qt>")
        .arg(QLocale().toString(nMinerValidatorHits))
        .arg(QLocale().toString(nPosStakeHits))
        .arg(QLocale().toString(nMinerValidatorHits + nPosStakeHits));
    lblStatHitsVal->setText(hitsStr);
    GUIUtil::setRichToolTip(lblStatHitsVal, hitsTip);
    if (lblStatHitsTitle) GUIUtil::setRichToolTip(lblStatHitsTitle, hitsTip);

    const QString minerEarnedStr = BitcoinUnits::floorWithUnit(displayUnit, nMinerValidatorEarned, false, BitcoinUnits::separatorAlways, true);
    const QString posEarnedStr = BitcoinUnits::floorWithUnit(displayUnit, nPosStakeEarned, false, BitcoinUnits::separatorAlways, true);
    const QString grandEarnedStr = BitcoinUnits::floorWithUnit(displayUnit, nMinerValidatorEarned + nPosStakeEarned, false, BitcoinUnits::separatorAlways, true);
    const QString earnedTip = tr("<qt><b>Miner &amp; Validator Rewards:</b> %1 (ADAM / PoW / MN / LLMQ • Block #%2+)<br/>"
                                 "• PoS Staking Earned (separate): %3<br/>"
                                 "• Combined Total Wallet Earnings: %4</qt>")
        .arg(minerEarnedStr)
        .arg(nAdamStartHeight)
        .arg(posEarnedStr)
        .arg(grandEarnedStr);
    lblStatEarnedVal->setText(minerEarnedStr);
    GUIUtil::setRichToolTip(lblStatEarnedVal, earnedTip);
    if (lblStatEarnedTitle) GUIUtil::setRichToolTip(lblStatEarnedTitle, earnedTip);

    const QString immatureStr = BitcoinUnits::floorWithUnit(displayUnit, nImmatureBalance, false, BitcoinUnits::separatorAlways, true);
    const QString immatureTip = tr("<qt>Newly minted mining, staking, Masternode, and LLMQ rewards awaiting %1-block maturity before becoming spendable.</qt>").arg(nMatConfs);
    lblStatImmatureVal->setText(immatureStr);
    GUIUtil::setRichToolTip(lblStatImmatureVal, immatureTip);
    if (lblStatImmatureTitle) GUIUtil::setRichToolTip(lblStatImmatureTitle, immatureTip);

    const CAmount nFlushThreshold = rewardledger::GetRewardFlushThreshold(nNextHeight);
    const double dAccruedPct = (nFlushThreshold > 0)
        ? std::min(999.9, 100.0 * static_cast<double>(nAccruedBalance) / static_cast<double>(nFlushThreshold))
        : 0.0;
    const QString threshStr = BitcoinUnits::floorWithUnit(displayUnit, nFlushThreshold, false, BitcoinUnits::separatorAlways, true);
    const QString accruedStr = BitcoinUnits::floorWithUnit(displayUnit, nAccruedBalance, false, BitcoinUnits::separatorAlways, true);
    if (lblStatAccruedTitle) {
        lblStatAccruedTitle->setText(tr("Accruing (Auto @ %1)").arg(threshStr));
    }
    if (lblStatAccruedVal) {
        const int nInactivityBlocks = Params().GetConsensus().nRewardInactivityFlushBlocks;
        QString accruedTip;
        if (nTipHeight < nModelDStartHeight && nAccruedBalance == 0) {
            accruedTip = tr("<qt><b>Live KTIP-0015 Reward Ledger Balance:</b> %1<br/>"
                            "• <b>Bootstrap PoW Era (Blocks #2–#%2):</b> 100% of block rewards are paid directly via coinbase.<br/>"
                            "• <b>Model D Activation (Block #%3+):</b> Miner, MN, LLMQ, and PoS rewards accrue live here and auto-flush with 0 fee at <b>%4</b> (or after %5 blocks of inactivity).</qt>")
                .arg(accruedStr)
                .arg(nModelDStartHeight - 1)
                .arg(nModelDStartHeight)
                .arg(threshStr)
                .arg(nInactivityBlocks);
            lblStatAccruedVal->setText(tr("%1 • Starts @ #%2").arg(accruedStr).arg(nModelDStartHeight));
        } else {
            accruedTip = tr("<qt><b>Live KTIP-0015 Reward Ledger Balance:</b> %1<br/>"
                            "• Auto-Flush Threshold (Block #%2): %3 (%4%)<br/>"
                            "• Automatic 0-fee UTXO payout once threshold is reached or after %5 blocks without new credits.</qt>")
                .arg(accruedStr)
                .arg(nNextHeight)
                .arg(threshStr)
                .arg(dAccruedPct, 0, 'f', 1)
                .arg(nInactivityBlocks);
            lblStatAccruedVal->setText(tr("%1 (%2%)").arg(accruedStr).arg(dAccruedPct, 0, 'f', 1));
        }
        GUIUtil::setRichToolTip(lblStatAccruedVal, accruedTip);
        if (lblStatAccruedTitle) GUIUtil::setRichToolTip(lblStatAccruedTitle, accruedTip);
    }

    lblRosterSection->setText(tr("My Registered Miner Addresses & Live Block #%1 Committee Status:").arg(QLocale().toString(nNextHeight)));

    // 5b. Aggregate track-level lock status so an already-renewed or pending seat in a track suppresses warnings for an overlapping older lock
    const bool fShortTestPeriod = (Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                  IsModelDActive(nNextHeight);
    const int nFundedWarnThreshold = fShortTestPeriod ? 15 : 240;
    const int nZeroWarnThreshold = fShortTestPeriod ? 8 : 24;

    bool fAnyPendingReg = false;
    bool fPendingCoinLock = false;
    bool fPendingPoW = false;
    int nActiveCoinLockRem = 0;
    int nActiveZeroPoWRem = 0;
    bool fHasUnspentExpiredCoinLock = false;
    bool fHasRecentExpiredZeroSeat = false;

    for (const MyMinerEntry& e : vDisplayMiners) {
        if (e.fRegPending) {
            fAnyPendingReg = true;
            if (e.track == TRACK_COIN_LOCK) fPendingCoinLock = true;
            else if (e.track == TRACK_ZEROCOIN) fPendingPoW = true;
        }
        if (e.track != TRACK_COIN_LOCK && e.track != TRACK_ZEROCOIN) {
            continue;
        }
        if (e.inActivePool && e.nUnlockHeight > nTipHeight) {
            const int nRem = e.nUnlockHeight - nTipHeight;
            if (e.track == TRACK_COIN_LOCK && nRem > nActiveCoinLockRem) nActiveCoinLockRem = nRem;
            else if (e.track == TRACK_ZEROCOIN && nRem > nActiveZeroPoWRem) nActiveZeroPoWRem = nRem;
        } else if (e.hasExplicitReg && e.nUnlockHeight > 0 && e.nUnlockHeight <= nTipHeight) {
            if (e.track == TRACK_ZEROCOIN) {
                if ((nTipHeight - e.nUnlockHeight) <= 240) {
                    fHasRecentExpiredZeroSeat = true;
                }
            } else if (e.track == TRACK_COIN_LOCK && !e.fLockSpent && (nTipHeight - e.nUnlockHeight) <= 2880) {
                fHasUnspentExpiredCoinLock = true;
            }
        }
    }

    int nMinExpiringBlocks = INT_MAX;
    MinerTrackType expiringTrack = TRACK_ZEROCOIN;
    if (!fPendingCoinLock && nActiveCoinLockRem > 0 && nActiveCoinLockRem <= nFundedWarnThreshold) {
        nMinExpiringBlocks = nActiveCoinLockRem;
        expiringTrack = TRACK_COIN_LOCK;
    }
    if (!fPendingPoW && nActiveZeroPoWRem > 0 &&
        nActiveZeroPoWRem <= nZeroWarnThreshold && nActiveZeroPoWRem < nMinExpiringBlocks) {
        nMinExpiringBlocks = nActiveZeroPoWRem;
        expiringTrack = TRACK_ZEROCOIN;
    }

    if (lockExpiryBanner && lblLockExpiryWarning && btnRenewLock) {

        const int nSpacingSec = std::max(1, (int)Params().GetConsensus().nTargetSpacing);
        CAmount nMatureCoinLockBal = 0;
        if (pwalletMain) {
            std::vector<COutput> vCoins;
            pwalletMain->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            for (const COutput& out : vCoins) {
                if (out.fSpendable && out.nDepth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH) {
                    nMatureCoinLockBal += out.Value();
                }
            }
        }

        const bool fLocked = pwalletMain && pwalletMain->IsLocked();
        const Consensus::Params& consensus = Params().GetConsensus();
        const CAdamAdaptivePoWStats powStats = GetAdamAdaptivePoWStats(nTipHeight);
        const CAmount availBal = pwalletMain->GetAvailableBalance();

        int nCoinLockSeats = 0, nFreeSeats = 0;
        consensus.GetAdamTrackQuotas(nNextHeight, nCoinLockSeats, nFreeSeats);
        const bool fModelDNow = IsModelDActive(nNextHeight);
        const int nModelDActHeight = consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;
        const int nRefRewardHeight = fModelDNow ? nNextHeight : std::max(nNextHeight, nModelDActHeight);

        const CAdamTrackEstimate estCoinLock = EstimateAdamTrackEconomy(powStats.nCoinLockCount, nCoinLockSeats, nRefRewardHeight, nSpacingSec);
        const CAdamTrackEstimate estZeroPoW  = EstimateAdamTrackEconomy(powStats.nZeroCoinCount, nFreeSeats, nRefRewardHeight, nSpacingSec);

        const QLocale loc;
        auto formatDailyEst = [&](const CAdamTrackEstimate& est) -> QString {
            const double dailyKrista = static_cast<double>(est.nEstDailyReward) / static_cast<double>(COIN);
            const QString valStr = loc.toString(dailyKrista, 'f', dailyKrista >= 100.0 ? 1 : 2);
            return fModelDNow
                ? tr("~%1 KRISTA/d").arg(valStr)
                : tr("~%1 KRISTA/d @#%2").arg(valStr, loc.toString(nModelDActHeight));
        };
        auto formatChancePct = [&](const CAdamTrackEstimate& est) -> QString {
            const double pct = est.dSelectionProb * 100.0;
            return loc.toString(pct, 'f', pct >= 10.0 ? 1 : 2);
        };
        auto formatAdaptiveDiff = [&](int bits, uint64_t mult) -> QString {
            return (mult > 1)
                ? tr("%1-bit (%2x)").arg(bits).arg(loc.toString((qulonglong)mult))
                : tr("%1-bit (1x)").arg(bits);
        };

        if (lblTrackCoinLockMeta) {
            QString walletLine;
            if (nActiveCoinLockRem > 0) {
                double remHrs = (nActiveCoinLockRem * (double)nSpacingSec) / 3600.0;
                walletLine = (nActiveCoinLockRem == 1
                    ? tr("Active in wallet: 1 block (~%1h) remaining").arg(loc.toString(remHrs, 'f', 1))
                    : tr("Active in wallet: %1 blocks (~%2h) remaining").arg(loc.toString(nActiveCoinLockRem), loc.toString(remHrs, 'f', 1)));
            } else if (nMatureCoinLockBal >= MINER_REGISTRATION_LOCK_AMOUNT + (COIN / 100)) {
                walletLine = tr("Ready: 250+ mature KRISTA available");
            } else {
                walletLine = tr("Requires >= 250.01 mature KRISTA (100+ conf)");
            }
            const QString econLine = tr("Pool: %1 active (%2 seats) • %3% • %4")
                .arg(loc.toString((qulonglong)powStats.nCoinLockCount),
                     QString::number(nCoinLockSeats),
                     formatChancePct(estCoinLock),
                     formatDailyEst(estCoinLock));
            lblTrackCoinLockMeta->setText(walletLine + "\n" + econLine);
            if (cardTrackCoinLock) {
                GUIUtil::setRichToolTip(cardTrackCoinLock, tr("<qt><b>Coin-Lock (250 KRISTA):</b> Refundable 2,880-block (~24h) CLTV lock.<br/>• Active Pool: <b>%1</b> miners sharing <b>%2</b> dedicated seats.<br/>• Est. Selection Chance: <b>%3%</b>/block (%4).<br/>• <b>Idle CPU:</b> Sleeps idle unless VRF-elected; earns toward 4,200 KRISTA MN.</qt>")
                    .arg(loc.toString((qulonglong)powStats.nCoinLockCount),
                         QString::number(nCoinLockSeats),
                         formatChancePct(estCoinLock),
                         formatDailyEst(estCoinLock)));
            }
        }

        if (lblTrackZeroPoWMeta) {
            QString walletLine;
            if (nActiveZeroPoWRem > 0) {
                walletLine = (nActiveZeroPoWRem == 1
                    ? tr("Active Zero-PoW lease: 1 block remaining")
                    : tr("Active Zero-PoW lease: %1 blocks remaining").arg(loc.toString(nActiveZeroPoWRem)));
            } else if (powStats.nZeroCoinCount < MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS) {
                walletLine = tr("OPEN — %1 permanent 0-KRISTA seats (always open)")
                    .arg(QString::number(nFreeSeats));
            } else {
                walletLine = tr("POOL FULL — %1 / %2 active")
                    .arg(loc.toString((qulonglong)powStats.nZeroCoinCount),
                         loc.toString((qulonglong)MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS));
            }
            const QString econLine = tr("Pool: %1/%2 • Diff: %3 • %4% (%5)")
                .arg(loc.toString((qulonglong)powStats.nZeroCoinCount),
                     loc.toString((qulonglong)MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS),
                     formatAdaptiveDiff(powStats.nZeroCoinBits, powStats.nZeroCoinMultiplier),
                     formatChancePct(estZeroPoW),
                     formatDailyEst(estZeroPoW));
            lblTrackZeroPoWMeta->setText(walletLine + "\n" + econLine);
            if (cardTrackZeroPoW) {
                GUIUtil::setRichToolTip(cardTrackZeroPoW, tr("<qt><b>Free Entry Zero-Coin (0 KRISTA):</b> 240-block (~2h) zero-collateral seat.<br/>• Active Pool: <b>%1 / %2</b> miners sharing <b>%3</b> permanent seats.<br/>• Current Reg Difficulty: <b>%4</b> (%5, %6-block challenge window).<br/>• Est. Selection Chance: <b>%7%</b>/block (%8).<br/>• <b>Starter Track:</b> Ideal for 0 KRISTA — save 250 KRISTA to upgrade to Coin-Lock (5 dedicated seats + 24h lock).</qt>")
                    .arg(loc.toString((qulonglong)powStats.nZeroCoinCount),
                         loc.toString((qulonglong)MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS),
                         QString::number(nFreeSeats),
                         formatAdaptiveDiff(powStats.nZeroCoinBits, powStats.nZeroCoinMultiplier),
                         powStats.fAdaptiveActive ? tr("Adaptive active") : tr("Adaptive @#%1").arg(loc.toString(powStats.nActivationHeight)),
                         QString::number(powStats.nZeroCoinChallengeWindow),
                         formatChancePct(estZeroPoW),
                         formatDailyEst(estZeroPoW)));
            }
        }

        if (btnRegCoinLock) {
            const bool hasMature250 = (nMatureCoinLockBal >= MINER_REGISTRATION_LOCK_AMOUNT + (COIN / 100));
            if (fPendingCoinLock) {
                btnRegCoinLock->setEnabled(false);
                btnRegCoinLock->setText(tr("Coin-Lock Pending..."));
            } else if (nActiveCoinLockRem > nFundedWarnThreshold) {
                btnRegCoinLock->setEnabled(false);
                btnRegCoinLock->setText(tr("Coin-Lock Active (%1b left)").arg(QLocale().toString(nActiveCoinLockRem)));
            } else if (nActiveCoinLockRem > 0) {
                btnRegCoinLock->setEnabled(hasMature250);
                btnRegCoinLock->setText(tr("Renew Coin-Lock (250 KRISTA)"));
            } else {
                btnRegCoinLock->setEnabled(hasMature250);
                btnRegCoinLock->setText(tr("Register Coin-Lock (250 KRISTA)"));
            }
        }

        if (btnRegZeroPoW && !isSolvingPoWReg.load()) {
            const bool fZeroPoolFull = (powStats.nZeroCoinCount >= MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS);
            GUIUtil::setRichToolTip(btnRegZeroPoW, tr("<qt><b>Free Entry Zero-Coin PoW</b> (%1 permanent seats for 0-KRISTA newcomers, cap %2 • %3-bit reg PoW)</qt>")
                .arg(QString::number(nFreeSeats), loc.toString((qulonglong)MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS), QString::number(powStats.nZeroCoinBits)));
            if (fPendingPoW) {
                btnRegZeroPoW->setEnabled(false);
                btnRegZeroPoW->setText(tr("PoW Seat Pending..."));
            } else if (nActiveZeroPoWRem > nZeroWarnThreshold) {
                btnRegZeroPoW->setEnabled(false);
                btnRegZeroPoW->setText(tr("Zero-PoW Active (%1b left)").arg(QLocale().toString(nActiveZeroPoWRem)));
            } else if (fZeroPoolFull) {
                btnRegZeroPoW->setEnabled(false);
                btnRegZeroPoW->setText(tr("Free Entry Pool Full (%1/%1)").arg(QLocale().toString((qulonglong)MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS)));
            } else if (nActiveZeroPoWRem > 0) {
                btnRegZeroPoW->setEnabled(true);
                btnRegZeroPoW->setText(tr("Renew Free Entry (0 KRISTA)"));
            } else {
                btnRegZeroPoW->setEnabled(true);
                btnRegZeroPoW->setText(tr("Register Free Entry (0 KRISTA)"));
            }
        }

        if (nMinExpiringBlocks < INT_MAX) {
            const int nMins = std::max(1, (nMinExpiringBlocks * nSpacingSec) / 60);
            QString trackName = (expiringTrack == TRACK_COIN_LOCK)
                ? tr("Coin-Lock (250 KRISTA)")
                : tr("Zero-PoW Seat");
            pendingRenewTrack = (expiringTrack == TRACK_COIN_LOCK) ? 2 : 1;
            if (lblLockExpiryIcon) {
                lblLockExpiryIcon->setPixmap(MakeMinerHubVectorPixmap(MinerHubGlyph::Clock, QColor("#C94A3E"), 14));
            }
            lblLockExpiryWarning->setText(
                (nMinExpiringBlocks == 1
                    ? tr("%1 expires in 1 block (~%2 min) — renew to keep your validator seat active.")
                          .arg(trackName, QLocale().toString(nMins))
                    : tr("%1 expires in %2 blocks (~%3 min) — renew to keep your validator seat active.")
                          .arg(trackName, QLocale().toString(nMinExpiringBlocks), QLocale().toString(nMins))));
            updateRenewButtonAppearance(fLocked);
            lockExpiryBanner->setVisible(true);
        } else if (!fAnyPendingReg && nMyActivePoolCount == 0 && fHasUnspentExpiredCoinLock) {
            pendingRenewTrack = (availBal >= MINER_REGISTRATION_LOCK_AMOUNT + 1 * CENT) ? 2 : 1;
            if (lblLockExpiryIcon) {
                lblLockExpiryIcon->setPixmap(MakeMinerHubVectorPixmap(MinerHubGlyph::Unlock, QColor("#C94A3E"), 14));
            }
            lblLockExpiryWarning->setText(tr("Your validator lock has expired (coins unlocked in wallet) — renew to rejoin the ADAM committee."));
            updateRenewButtonAppearance(fLocked);
            lockExpiryBanner->setVisible(true);
        } else if (!fAnyPendingReg && nMyActivePoolCount == 0 && fHasRecentExpiredZeroSeat) {
            pendingRenewTrack = 1;
            if (lblLockExpiryIcon) {
                lblLockExpiryIcon->setPixmap(MakeMinerHubVectorPixmap(MinerHubGlyph::Clock, QColor("#C94A3E"), 14));
            }
            lblLockExpiryWarning->setText(tr("Your Zero-PoW bootstrap seat lease has expired — renew to rejoin the ADAM committee."));
            updateRenewButtonAppearance(fLocked);
            lockExpiryBanner->setVisible(true);
        } else {
            lockExpiryBanner->setVisible(false);
        }
    }

    // Avoid tearing down tableMyMiners cell items while the user is actively inspecting a tooltip
    if (tableMyMiners && tableMyMiners->underMouse() && QToolTip::isVisible()) {
        fForceMinerTableRefresh = true;
        return;
    }

    // 6. Populate tableMyMiners
    const int savedScrollPos = tableMyMiners->verticalScrollBar() ? tableMyMiners->verticalScrollBar()->value() : 0;
    tableMyMiners->setSortingEnabled(false);
    tableMyMiners->setRowCount((int)vDisplayMiners.size());
    const bool light = isLightTheme();
    const QColor mutedRowColor = light ? QColor("#64748B") : QColor("#B0C0D6");
    const QString focActionCol = light ? QStringLiteral("#3E5B94") : QStringLiteral("#93B4F0");
    const QString copyBtnCss = QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 2px 7px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover:enabled { background-color: %4; color: %5; border-color: %6; }"
        "QPushButton:disabled { background-color: %7; color: %8; border-color: %9; }"
        "QPushButton:focus { outline: none; border: 1.5px solid %10; }"
    ).arg(light ? QStringLiteral("#EEF3FA") : QStringLiteral("#213458"),
          light ? QStringLiteral("#3E5B94") : QStringLiteral("#F8FAFC"),
          light ? QStringLiteral("#B8CBE8") : QStringLiteral("#4A6A9E"),
          light ? QStringLiteral("#5576B2") : QStringLiteral("#5576B2"),
          QStringLiteral("#FFFFFF"),
          light ? QStringLiteral("#4A679E") : QStringLiteral("#F5897C"),
          light ? QStringLiteral("#F1F5F9") : QStringLiteral("#18243B"),
          light ? QStringLiteral("#94A3B8") : QStringLiteral("#64748B"),
          light ? QStringLiteral("#CBD5E1") : QStringLiteral("#2A3D61"),
          focActionCol);

    for (size_t row = 0; row < vDisplayMiners.size(); ++row) {
        const MyMinerEntry& e = vDisplayMiners[row];
        const bool isRemoteMN = (e.track == TRACK_MASTERNODE && !isLocalHotMasternodeKey(e.pubKey));
        const bool isExtActive = !isRemoteMN && (
            IsExternalAdamMinerActive(e.keyId, 65) ||
            (!e.payoutKeyId.IsNull() && IsExternalAdamMinerActive(e.payoutKeyId, 65))
        );
        ExternalMinerKind activeExtKind = ExternalMinerKind::UNKNOWN;
        if (isExtActive) {
            activeExtKind = GetExternalAdamMinerKind(e.keyId, 65);
            if (activeExtKind == ExternalMinerKind::UNKNOWN && !e.payoutKeyId.IsNull()) {
                activeExtKind = GetExternalAdamMinerKind(e.payoutKeyId, 65);
            }
        }
        int64_t extAgeSecs = -1;
        if (isExtActive || e.isUnregisteredExt) {
            extAgeSecs = GetExternalAdamMinerAgeSecs(e.keyId, 65);
            if (extAgeSecs < 0 && !e.payoutKeyId.IsNull()) {
                extAgeSecs = GetExternalAdamMinerAgeSecs(e.payoutKeyId, 65);
            }
        }
        const QString extLabel = (activeExtKind == ExternalMinerKind::CPUMINER)
            ? tr("Ext (cpuminer)")
            : ((activeExtKind == ExternalMinerKind::CCMINER) ? tr("Ext (ccminer)") : tr("Ext"));
        const bool isRowHashing = isRemoteMN || fGenerating || isExtActive;
        const bool isLocalPaused = e.inActivePool && !isRowHashing;

        CKeyID displayKeyId = (!e.payoutKeyId.IsNull()) ? e.payoutKeyId : e.keyId;
        QString fullAddr = QString::fromStdString(EncodeDestination(CTxDestination(displayKeyId)));
        QString operatorAddr = QString::fromStdString(EncodeDestination(CTxDestination(e.keyId)));
        QString shortAddr = fullAddr.left(8) + "..." + fullAddr.right(6);
        QString addrLabel;
        if (pwalletMain) {
            LOCK(pwalletMain->cs_wallet);
            auto itLabel = pwalletMain->mapAddressBook.find(CTxDestination(displayKeyId));
            if (itLabel != pwalletMain->mapAddressBook.end() && !itLabel->second.name.empty()) {
                addrLabel = QString::fromStdString(itLabel->second.name);
            }
        }
        const QString displayAddr = addrLabel.isEmpty()
            ? shortAddr
            : QString("%1 • %2").arg(addrLabel.left(14), shortAddr);

        // Col 0: Shortened Miner Address (+ Label if set; full address in tooltip & Copy button)
        QTableWidgetItem* itemAddr = new MinerTableItem(displayAddr);
        if (!e.payoutKeyId.IsNull() && e.payoutKeyId != e.keyId) {
            itemAddr->setToolTip(tr("<qt><b>Label:</b> %1<br/><b>Collateral Payout Address:</b> %2<br/><b>ADAM Operator Key Address:</b> %3</qt>")
                .arg(addrLabel.isEmpty() ? tr("(none)") : addrLabel.toHtmlEscaped(), fullAddr, operatorAddr));
        } else {
            itemAddr->setToolTip(tr("<qt><b>Label:</b> %1<br/><b>Full Miner Address:</b> %2</qt>")
                .arg(addrLabel.isEmpty() ? tr("(none)") : addrLabel.toHtmlEscaped(), fullAddr));
        }
        if (isLocalPaused) {
            itemAddr->setForeground(QBrush(mutedRowColor));
        }
        tableMyMiners->setItem((int)row, 0, itemAddr);

        // Col 1: Track & Remaining Lock
        QString trackStr;
        MinerHubGlyph trackGlyph = MinerHubGlyph::ZeroSpark;
        QColor trackIconColor = light ? QColor("#475569") : QColor("#CBD5E1");
        const bool isExpiredRow = (e.hasExplicitReg && e.nUnlockHeight > 0 && e.nUnlockHeight <= nTipHeight) ||
                                  (!e.inActivePool && e.nUnlockHeight <= nTipHeight);
        if (e.isUnregisteredExt) {
            if (e.extKind == ExternalMinerKind::CPUMINER) {
                trackStr = tr("cpuminer (CPU)");
                trackIconColor = QColor(light ? "#5576B2" : "#93C5FD");
            } else if (e.extKind == ExternalMinerKind::CCMINER) {
                trackStr = tr("ccminer (GPU)");
                trackIconColor = QColor(light ? "#C94A3E" : "#FCA5A5");
            } else {
                trackStr = tr("External RPC");
                trackIconColor = QColor(light ? "#5576B2" : "#93C5FD");
            }
            trackGlyph = MinerHubGlyph::CpuBolt;
        } else if (e.track == TRACK_COIN_LOCK) {
            trackStr = tr("Lock 250");
            trackGlyph = isExpiredRow ? MinerHubGlyph::Unlock : MinerHubGlyph::LockClosed;
            trackIconColor = isExpiredRow ? mutedRowColor : QColor(light ? "#D96558" : "#FFA296");
        } else if (e.track == TRACK_MASTERNODE) {
            trackStr = e.mnAlias.isEmpty() ? tr("MN 4,200") : tr("%1 (4,200)").arg(e.mnAlias);
            trackGlyph = MinerHubGlyph::ServerNode;
            trackIconColor = QColor(light ? "#5B7BB8" : "#93C5FD");
        } else if (e.track == TRACK_ZEROCOIN) {
            trackStr = tr("Zero-PoW");
            trackGlyph = MinerHubGlyph::ZeroSpark;
            trackIconColor = isExpiredRow ? mutedRowColor : QColor(light ? "#475569" : "#CBD5E1");
        } else {
            trackStr = tr("Bootstrap");
            trackGlyph = MinerHubGlyph::ZeroSpark;
            trackIconColor = isExpiredRow ? mutedRowColor : QColor(light ? "#475569" : "#CBD5E1");
        }

        const QLocale loc;
        const double blockSpacingSec = std::max(1.0, (double)Params().GetConsensus().nTargetSpacing);
        QString lockStatusStr;
        qlonglong trackSortKey = 0;
        const int nRemBlocks = (e.nUnlockHeight > nTipHeight) ? (e.nUnlockHeight - nTipHeight) : 0;
        if (e.isUnregisteredExt) {
            lockStatusStr = (extAgeSecs >= 0) ? tr(" • %1s ago").arg(loc.toString(extAgeSecs)) : tr(" • Polling");
            trackSortKey = 1;
        } else if (e.fRegPending && !e.inActivePool) {
            double hours = (nRemBlocks * blockSpacingSec) / 3600.0;
            lockStatusStr = tr(" • %1b (~%2h) (Pending)").arg(loc.toString(nRemBlocks), loc.toString(hours, 'f', 1));
            trackSortKey = nRemBlocks;
        } else if (e.nUnlockHeight > nTipHeight) {
            double hours = (nRemBlocks * blockSpacingSec) / 3600.0;
            int totalPeriod = 2880;
            if (e.track == TRACK_ZEROCOIN) {
                totalPeriod = GetZeroCoinRegPeriod(e.nRegHeight > 0 ? e.nRegHeight : nTipHeight);
            } else if (e.nRegHeight > 0 && e.nUnlockHeight > e.nRegHeight) {
                totalPeriod = e.nUnlockHeight - e.nRegHeight;
            } else {
                totalPeriod = fShortTestPeriod ? 100 : 2880;
            }
            const int pct = std::min(100, std::max(0, (int)std::lround((nRemBlocks * 100.0) / std::max(1, totalPeriod))));
            lockStatusStr = tr(" • %1b (%2%, ~%3h)").arg(loc.toString(nRemBlocks), QString::number(pct), loc.toString(hours, 'f', 1));
            if (!e.inActivePool) {
                lockStatusStr += tr(" (Standby)");
            }
            trackSortKey = nRemBlocks;
        } else if (e.hasExplicitReg && e.nUnlockHeight > 0) {
            lockStatusStr = e.fLockSpent ? tr(" • Spent (Expired)") : tr(" • Unlocked (Expired)");
            trackSortKey = -1;
        } else if (e.inActivePool) {
            lockStatusStr = isRemoteMN ? tr(" • VPS") : (isRowHashing ? tr(" • Active") : tr(" • Stopped"));
            trackSortKey = (e.track == TRACK_MASTERNODE) ? 999999 : 500000;
        } else {
            lockStatusStr = tr(" (Expired)");
            trackSortKey = -1;
        }

        QTableWidgetItem* itemTrack = new MinerTableItem(QIcon(MakeMinerHubVectorPixmap(trackGlyph, trackIconColor, 15)), trackStr + lockStatusStr);
        itemTrack->setData(Qt::UserRole + 10, trackSortKey);
        if (e.isUnregisteredExt) {
            itemTrack->setToolTip(tr("<qt><b>External RPC Miner (Unregistered):</b> Actively polling <code>getblocktemplate</code> / <code>getadammininginfo</code> for this address.<br/>Register this address as <b>Free Entry (0 KRISTA)</b> or <b>Coin-Lock (250 KRISTA)</b> to enter the ADAM committee.</qt>"));
        } else {
            itemTrack->setToolTip(tr("<qt><b>Registration Height:</b> %1<br/><b>Unlock Height:</b> %2<br/><b>In Active Network Roster:</b> %3<br/><b>Execution Mode:</b> %4</qt>")
                .arg(e.nRegHeight >= 0 ? QString("#%1").arg(loc.toString(e.nRegHeight)) : tr("Blocks #1–#%1 Coinbase Fallback").arg(loc.toString(nAdamStartHeight - 1)))
                .arg(e.nUnlockHeight > 0 ? QString("#%1").arg(loc.toString(e.nUnlockHeight))
                                         : tr("Auto-replaced when explicit pool &gt;= %1 or Block #%2")
                                               .arg(loc.toString(Params().GetConsensus().GetAdamMinersCount(nTipHeight + 1) + 2))
                                               .arg(loc.toString(Params().GetConsensus().nAdamBootstrapLimit)))
                .arg(e.inActivePool ? tr("Yes") : tr("No"))
                .arg(isRemoteMN ? tr("Remote VPS Masternode (24/7)") : (isExtActive ? tr("External RPC Miner (%1)").arg(extLabel) : (fGenerating ? tr("Local 1-Click CPU Miner") : tr("Stopped (Idle)")))));
        }
        if (isLocalPaused) {
            itemTrack->setForeground(QBrush(mutedRowColor));
        }
        tableMyMiners->setItem((int)row, 1, itemTrack);

        // Col 2: Live Committee Role for Block #(nTipHeight + 1)
        QString roleStr = "—";
        QString roleTooltip;
        QColor roleColor = light ? QColor("#475569") : QColor("#CBD5E1");
        const QColor colCoord(light ? "#B45309" : "#FBBF24");
        const QColor colSeatLocal(light ? "#047857" : "#4ADE80");
        const QColor colSeatExt(light ? "#1D4ED8" : "#7DD3FC");
        const QColor colMnLlmq(light ? "#3B5998" : "#93C5FD");
        const QColor colUnregCpu(light ? "#3E5B94" : "#93C5FD");
        const QColor colUnregGpu(light ? "#C94A3E" : "#FCA5A5");

        if (e.isUnregisteredExt) {
            const QString kindName = (e.extKind == ExternalMinerKind::CPUMINER)
                ? tr("cpuminer (CPU)")
                : ((e.extKind == ExternalMinerKind::CCMINER) ? tr("ccminer (GPU)") : tr("Ext"));
            const bool fPreAdam = (nNextHeight < nAdamStartHeight);
            roleStr = fPreAdam
                ? tr("● %1 • Unregistered (X11KVS)").arg(kindName)
                : tr("● %1 • Unregistered").arg(kindName);
            roleColor = (e.extKind == ExternalMinerKind::CCMINER) ? colUnregGpu : colUnregCpu;
            roleTooltip = tr("<qt><b>External RPC Miner Connected (%1):</b> Actively polling RPC for this address, not yet registered in an ADAM track.</qt>").arg(kindName);
        } else if (e.pubKey.IsValid() && e.inActivePool) {
            const auto itQuorum = mapQuorumSeatByKey.find(e.pubKey);
            const auto itFb = mapFallbackCoordRank.find(e.pubKey);
            if (e.pubKey == coordinatorKey) {
                if (isRemoteMN) {
                    roleColor = colCoord;
                    if (itQuorum != mapQuorumSeatByKey.end()) {
                        roleStr = tr("● VPS • ★ COORD • LLMQ #%1").arg(itQuorum->second);
                        roleTooltip = tr("<qt><b>Remote Masternode Coordinator:</b> Running 24/7 on its remote VPS server (independent of local wallet CPU mining).<br/><b>LLMQ Quorum:</b> Also active as LLMQ Seat #%1/%2 (up to 35% signer pool).</qt>")
                            .arg(itQuorum->second).arg(nQuorumSize);
                    } else {
                        roleStr = tr("● VPS • ★ COORD (X11KVS)");
                        roleTooltip = tr("<qt><b>Remote Masternode Coordinator:</b> Running 24/7 on its remote VPS server (independent of local wallet CPU mining).</qt>");
                    }
                } else if (isExtActive) {
                    roleStr = tr("● %1 • ★ COORD (X11KVS)").arg(extLabel);
                    roleColor = colCoord;
                    roleTooltip = tr("<qt><b>External Miner Active (%1):</b> Local wallet is coordinating Block #%2 while external RPC miner solves puzzles.</qt>").arg(extLabel).arg(nNextHeight);
                    if (e.track == TRACK_MASTERNODE && itQuorum != mapQuorumSeatByKey.end()) {
                        roleStr = tr("● %1 • ★ COORD • LLMQ #%2").arg(extLabel).arg(itQuorum->second);
                        roleTooltip.chop(5);
                        roleTooltip += tr("<br/><b>LLMQ Quorum:</b> Also active as LLMQ Seat #%1/%2 (up to 35% signer pool).</qt>").arg(itQuorum->second).arg(nQuorumSize);
                    }
                } else if (fGenerating) {
                    roleStr = tr("★ COORD (X11KVS)");
                    roleColor = colCoord;
                    roleTooltip = tr("<qt><b>Active Local Coordinator:</b> Assembling and signing Block #%1 via local CPU mining.</qt>").arg(nNextHeight);
                    if (e.track == TRACK_MASTERNODE && itQuorum != mapQuorumSeatByKey.end()) {
                        roleStr = tr("★ COORD • LLMQ #%1").arg(itQuorum->second);
                        roleTooltip.chop(5);
                        roleTooltip += tr("<br/><b>LLMQ Quorum:</b> Also active as LLMQ Seat #%1/%2 (up to 35% signer pool).</qt>").arg(itQuorum->second).arg(nQuorumSize);
                    }
                } else {
                    roleStr = tr("Stopped (COORD idle)");
                    roleColor = mutedRowColor;
                    roleTooltip = tr("<qt><b>Local Mining Stopped:</b> This seat is elected Coordinator for Block #%1, but local CPU &amp; external mining are currently stopped.</qt>").arg(nNextHeight);
                }
            } else {
                auto itEl = std::find(vElectedMiners.begin(), vElectedMiners.end(), e.pubKey);
                if (itEl != vElectedMiners.end()) {
                    int seatIdx = (int)std::distance(vElectedMiners.begin(), itEl) + 1;
                    QString algoText;
                    if (nNextHeight < nAdamStartHeight) {
                        algoText = QStringLiteral("X11KVS");
                    } else {
                        int a1 = 0, a2 = 0, a3 = 0;
                        GetAdam3PermutationAlgos(chainActive.Tip()->GetBlockHash(), e.pubKey, a1, a2, a3);
                        algoText = QString("%1→%2→%3")
                            .arg(QString::fromStdString(GetAdamPuzzleAlgoName(a1)).left(5))
                            .arg(QString::fromStdString(GetAdamPuzzleAlgoName(a2)).left(5))
                            .arg(QString::fromStdString(GetAdamPuzzleAlgoName(a3)).left(5));
                    }
                    if (isRemoteMN) {
                        roleStr = tr("● VPS • Seat #%1 (%2)").arg(seatIdx).arg(algoText);
                        roleColor = colSeatLocal;
                        roleTooltip = tr("<qt><b>Remote Masternode Validator (Seat #%1):</b> Actively solving <code>%2</code> on its remote VPS server (24/7).</qt>")
                            .arg(seatIdx).arg(algoText);
                    } else if (isExtActive) {
                        roleStr = tr("● %1 • Seat #%2 (%3)").arg(extLabel).arg(seatIdx).arg(algoText);
                        roleColor = colSeatExt;
                        roleTooltip = tr("<qt><b>External RPC Miner Active (%1, Seat #%2):</b> Solving <code>%3</code> via external RPC miner.</qt>")
                            .arg(extLabel).arg(seatIdx).arg(algoText);
                    } else if (fGenerating) {
                        roleStr = tr("● Seat #%1 (%2)").arg(seatIdx).arg(algoText);
                        roleColor = colSeatLocal;
                        roleTooltip = tr("<qt><b>Active Local Validator (Seat #%1):</b> Solving <code>%2</code> with local CPU mining threads.</qt>")
                            .arg(seatIdx).arg(algoText);
                    } else {
                        roleStr = tr("Stopped (Seat #%1 • %2)").arg(seatIdx).arg(algoText);
                        roleColor = mutedRowColor;
                        roleTooltip = tr("<qt><b>Local Mining Stopped:</b> Elected for <b>Seat #%1</b> (<code>%2</code>), but no local CPU or external RPC miner is running.<br/>Click <b>Start 1-Click Mining</b> or launch <code>cpuminer</code> to solve puzzles and earn rewards.</qt>")
                            .arg(seatIdx).arg(algoText);
                    }
                } else {
                    auto itSt = std::find(vStandbyMiners.begin(), vStandbyMiners.end(), e.pubKey);
                    if (itSt != vStandbyMiners.end()) {
                        int standbyRank = (int)std::distance(vStandbyMiners.begin(), itSt) + 1;
                        if (isRemoteMN) {
                            roleStr = tr("● VPS • Standby #%1").arg(standbyRank);
                            roleTooltip = tr("<qt><b>Remote Masternode Standby (#%1):</b> Ready on remote VPS if a primary Masternode seat times out (&gt;=60s).</qt>").arg(standbyRank);
                        } else if (isExtActive) {
                            roleStr = tr("● %1 • Standby #%2").arg(extLabel).arg(standbyRank);
                            roleColor = colSeatExt;
                            roleTooltip = tr("<qt><b>External Miner Standby (%1, #%2):</b> Polling via external RPC miner; ready if a primary seat times out (&gt;=60s).</qt>").arg(extLabel).arg(standbyRank);
                        } else if (fGenerating) {
                            roleStr = tr("Standby #%1").arg(standbyRank);
                            roleTooltip = tr("<qt><b>Active Local Standby (#%1):</b> Ready to step in if a primary seat in your track times out (&gt;=60s).</qt>").arg(standbyRank);
                        } else {
                            roleStr = tr("Stopped (Standby #%1)").arg(standbyRank);
                            roleColor = mutedRowColor;
                            roleTooltip = tr("<qt><b>Local Mining Stopped:</b> Ranked Standby #%1 for Block #%2, currently idle because local mining is stopped.</qt>")
                                .arg(standbyRank).arg(nNextHeight);
                        }
                    } else if (e.track == TRACK_MASTERNODE) {
                        const QString mnPrefix = isRemoteMN ? tr("● VPS • ") : tr("● ");
                        if (itQuorum != mapQuorumSeatByKey.end()) {
                            roleColor = colMnLlmq;
                            if (itFb != mapFallbackCoordRank.end()) {
                                roleStr = mnPrefix + tr("LLMQ #%1 (FB #%2)").arg(itQuorum->second).arg(itFb->second);
                                roleTooltip = tr("<qt><b>Active Masternode (LLMQ Quorum Seat #%1/%2):</b> Co-signing Block #%3 in the up-to-35% LLMQ signer pool + earning the 10% Passive MN share.<br/><b>Fallback Coordinator #%4:</b> Ready to coordinate PoBLS blocks on &gt;=45s timeout. (Under KTIP-0016, Masternodes do not occupy ADAM miner seats.)</qt>")
                                    .arg(itQuorum->second).arg(nQuorumSize).arg(nNextHeight).arg(itFb->second);
                            } else {
                                roleStr = mnPrefix + tr("LLMQ #%1").arg(itQuorum->second);
                                roleTooltip = tr("<qt><b>Active Masternode (LLMQ Quorum Seat #%1/%2):</b> Co-signing Block #%3 in the up-to-35% LLMQ signer pool + earning the 10% Passive MN share. (Under KTIP-0016, Masternodes do not occupy ADAM miner seats.)</qt>")
                                    .arg(itQuorum->second).arg(nQuorumSize).arg(nNextHeight);
                            }
                        } else {
                            if (itFb != mapFallbackCoordRank.end()) {
                                roleStr = mnPrefix + tr("Passive MN (FB #%1)").arg(itFb->second);
                                roleTooltip = tr("<qt><b>Active Masternode (Passive MN Pool):</b> Earning in the 10% Passive MN pool while outside Block #%1's rotated LLMQ quorum.<br/><b>Fallback Coordinator #%2:</b> Ready to coordinate PoBLS blocks on &gt;=45s timeout.</qt>")
                                    .arg(nNextHeight).arg(itFb->second);
                            } else {
                                roleStr = mnPrefix + tr("Passive MN");
                                roleTooltip = tr("<qt><b>Active Masternode (Passive MN Pool):</b> Earning in the 10% Passive MN pool for Block #%1; joins upcoming LLMQ rotations.</qt>")
                                    .arg(nNextHeight);
                            }
                        }
                    }
                }
            }
        }
        if (extAgeSecs >= 0 && (isExtActive || e.isUnregisteredExt)) {
            roleStr += tr(" • %1s ago").arg(extAgeSecs);
        }
        QTableWidgetItem* itemRole = new MinerTableItem(roleStr);
        const qlonglong roleSort = roleStr.startsWith(tr("Stopped")) ? 1
            : (roleStr.contains(tr("COORD")) ? 5
            : (roleStr.contains(tr("Seat")) ? 4
            : (roleStr.contains(tr("LLMQ")) ? 3
            : ((roleStr.contains(tr("Standby")) || roleStr.contains(tr("Passive MN")) || roleStr.contains(tr("Unregistered"))) ? 2 : 0))));
        itemRole->setData(Qt::UserRole + 10, roleSort);
        itemRole->setForeground(QBrush(roleColor));
        QFont roleFont = itemRole->font();
        roleFont.setWeight(QFont::DemiBold);
        itemRole->setFont(roleFont);
        if (!roleTooltip.isEmpty()) {
            itemRole->setToolTip(roleTooltip);
        }
        tableMyMiners->setItem((int)row, 2, itemRole);

        // Col 3: Hits & Earned (ADAM Paid Rewards + Solved Committee Puzzles + V11 Coordinator Co-Sigs)
        const QString rowHitsLabel = (e.nPaidHits == 1)
            ? tr("1 hit")
            : tr("%1 hits").arg(loc.toString(e.nPaidHits));
        const QString rowEarnedShort = BitcoinUnits::floorWithUnit(displayUnit, e.nEarned, false, BitcoinUnits::separatorAlways, true);
        const QString rowPuzzlesLabel = (e.nPuzzlesSolved == 1)
            ? tr("1 puzzle")
            : tr("%1 puzzles").arg(loc.toString(e.nPuzzlesSolved));

        QString hitsStr;
        if (e.isUnregisteredExt) {
            hitsStr = (e.nPaidHits > 0)
                ? tr("%1 • %2 (RPC only)").arg(rowHitsLabel, rowEarnedShort)
                : tr("Unregistered (RPC only)");
        } else if (nTipHeight < nAdamStartHeight) {
            hitsStr = tr("%1 • %2 (Bootstrap PoW)").arg(rowHitsLabel, rowEarnedShort);
        } else {
            hitsStr = (e.nCoordSigned > 0)
                ? tr("%1 • %2 (%3, ★%4)")
                      .arg(rowHitsLabel, rowEarnedShort, rowPuzzlesLabel, loc.toString(e.nCoordSigned))
                : tr("%1 • %2 (%3)")
                      .arg(rowHitsLabel, rowEarnedShort, rowPuzzlesLabel);
        }
        const int nInactBlocks = Params().GetConsensus().nRewardInactivityFlushBlocks;
        const int nRemFlushBlocks = (e.nAccrued > 0 && e.nAccruedLastCreditHeight > 0)
            ? std::max(0, nInactBlocks - std::max(0, nTipHeight - e.nAccruedLastCreditHeight))
            : -1;
        if (e.nAccrued > 0) {
            const QString rowAccruedShort = BitcoinUnits::floorWithUnit(displayUnit, e.nAccrued, false, BitcoinUnits::separatorAlways, true);
            if (isExpiredRow) {
                hitsStr += (nRemFlushBlocks > 0)
                    ? tr(" • +%1 pending flush (~%2b)").arg(rowAccruedShort, loc.toString(nRemFlushBlocks))
                    : tr(" • +%1 pending flush").arg(rowAccruedShort);
            } else {
                hitsStr += tr(" • +%1 accruing").arg(rowAccruedShort);
            }
        }
        QTableWidgetItem* itemHits = new MinerTableItem(hitsStr);
        itemHits->setData(Qt::UserRole + 10, static_cast<qlonglong>(e.nEarned + e.nAccrued));
        QString hitsTooltip;
        if (e.isUnregisteredExt) {
            hitsTooltip = QStringLiteral("<qt>");
            if (e.nAccrued > 0) {
                hitsTooltip += tr("<b>Accruing (Reward Ledger):</b> %1<br/>")
                    .arg(BitcoinUnits::formatWithUnit(displayUnit, e.nAccrued, false, BitcoinUnits::separatorAlways));
            }
            hitsTooltip += tr("Register this address as <b>Free Entry (0 KRISTA)</b> or <b>Coin-Lock (250 KRISTA)</b> to join the ADAM committee and earn puzzle rewards.</qt>");
        } else {
            hitsTooltip = tr("<qt><b>Paid Rewards Won:</b> %1<br/>"
                             "<b>Total Earned by Miner:</b> %2<br/>")
                .arg(loc.toString(e.nPaidHits))
                .arg(BitcoinUnits::formatWithUnit(displayUnit, e.nEarned, false, BitcoinUnits::separatorAlways));
            if (isExpiredRow && e.nAccrued > 0) {
                const QString remFlushStr = (nRemFlushBlocks >= 0)
                    ? tr(", ~%1 blocks (~%2h) remaining").arg(loc.toString(nRemFlushBlocks), loc.toString((nRemFlushBlocks * blockSpacingSec) / 3600.0, 'f', 1))
                    : QString();
                hitsTooltip += tr("<b>Pending Auto-Flush (Reward Ledger):</b> %1 (earned before expiry; auto-pays with 0 fee after %2 inactivity blocks%3)<br/>")
                    .arg(BitcoinUnits::formatWithUnit(displayUnit, e.nAccrued, false, BitcoinUnits::separatorAlways))
                    .arg(loc.toString(nInactBlocks))
                    .arg(remFlushStr);
            } else if (e.nAccrued > 0 || nTipHeight >= nModelDStartHeight) {
                hitsTooltip += tr("<b>Accruing (Reward Ledger):</b> %1<br/>")
                    .arg(BitcoinUnits::formatWithUnit(displayUnit, e.nAccrued, false, BitcoinUnits::separatorAlways));
            }
            hitsTooltip += tr("<b>Committee Puzzles Solved:</b> %1<br/>"
                              "<b>Coordinator Blocks Co-Signed (Pre-Model-D V11/V12):</b> %2<br/>"
                              "<b>Last Paid:</b> %3 • <b>Last Puzzle:</b> %4 • <b>Last Coord:</b> %5")
                .arg(loc.toString(e.nPuzzlesSolved))
                .arg(loc.toString(e.nCoordSigned))
                .arg(e.nLastHitHeight >= 0 ? QString("#%1").arg(loc.toString(e.nLastHitHeight)) : tr("None yet"))
                .arg(e.nLastPuzzleHeight >= 0 ? QString("#%1").arg(loc.toString(e.nLastPuzzleHeight)) : tr("None yet"))
                .arg(e.nLastCoordHeight >= 0 ? QString("#%1").arg(loc.toString(e.nLastCoordHeight)) : tr("None yet"));
            if (nTipHeight < nAdamStartHeight) {
                hitsTooltip += "<br/><br/>" + tr("<b>Note:</b> Currently in Bootstrap PoW era (Blocks #1–#%1). ADAM committee puzzles and seat rewards activate at Block #%2.")
                    .arg(nAdamStartHeight - 1)
                    .arg(nAdamStartHeight);
            }
            hitsTooltip += "</qt>";
        }
        itemHits->setToolTip(hitsTooltip);
        if (isLocalPaused) {
            itemHits->setForeground(QBrush(mutedRowColor));
        }
        tableMyMiners->setItem((int)row, 3, itemHits);

        const bool isElected = roleStr.contains(tr("Seat")) || roleStr.contains(tr("COORD"));
        const int trackFilterCode = e.isUnregisteredExt
            ? 99
            : (e.track == TRACK_BOOTSTRAP ? static_cast<int>(TRACK_ZEROCOIN) : static_cast<int>(e.track));
        const QString searchBlob = QString("%1 %2 %3 %4 %5 %6")
            .arg(addrLabel, fullAddr, operatorAddr, e.mnAlias, trackStr, roleStr);
        itemAddr->setData(Qt::UserRole + 1, isExpiredRow);
        itemAddr->setData(Qt::UserRole + 2, isElected);
        itemAddr->setData(Qt::UserRole + 3, isExtActive || e.isUnregisteredExt);
        itemAddr->setData(Qt::UserRole + 4, isRemoteMN);
        itemAddr->setData(Qt::UserRole + 5, trackFilterCode);
        itemAddr->setData(Qt::UserRole + 6, searchBlob);

        // Col 4: Clear Labeled Row Actions (Copy / CLI / Edit / Renew / Reg)
        QWidget* actionWidget = new QWidget(tableMyMiners);
        actionWidget->setObjectName("minerActionCell");
        actionWidget->setStyleSheet("QWidget#minerActionCell { background-color: transparent; border: none; }");
        QHBoxLayout* actionLayout = new QHBoxLayout(actionWidget);
        actionLayout->setContentsMargins(2, 2, 6, 2);
        actionLayout->setSpacing(4);

        QPushButton* btnCopyAddr = new QPushButton(tr("Copy"), actionWidget);
        btnCopyAddr->setFixedHeight(24);
        btnCopyAddr->setCursor(Qt::PointingHandCursor);
        btnCopyAddr->setFocusPolicy(Qt::TabFocus);
        btnCopyAddr->setStyleSheet(copyBtnCss);
        btnCopyAddr->setToolTip(tr("Copy miner address (%1) to clipboard").arg(fullAddr));
        connect(btnCopyAddr, &QPushButton::clicked, this, [this, fullAddr]() {
            QApplication::clipboard()->setText(fullAddr);
            inform(tr("Copied miner address: %1").arg(fullAddr));
        });

        QPushButton* btnCopyCmd = new QPushButton(tr("CLI"), actionWidget);
        btnCopyCmd->setFixedHeight(24);
        btnCopyCmd->setFocusPolicy(Qt::TabFocus);
        btnCopyCmd->setStyleSheet(copyBtnCss);
        if (isRemoteMN) {
            btnCopyCmd->setEnabled(false);
            btnCopyCmd->setToolTip(tr("Managed on remote VPS via activemasternode.conf — cpuminer command not applicable."));
        } else if (isExpiredRow) {
            btnCopyCmd->setEnabled(false);
            btnCopyCmd->setToolTip(tr("Lock expired — renew before mining with external cpuminer."));
        } else {
            btnCopyCmd->setCursor(Qt::PointingHandCursor);
            btnCopyCmd->setToolTip(tr("Copy ready-to-run external cpuminer command for operator key %1").arg(operatorAddr));
            connect(btnCopyCmd, &QPushButton::clicked, this, [this, operatorAddr]() {
                int rpcPort = (int)GetArg("-rpcport", BaseParams().RPCPort());
                QString rpcUser = QString::fromStdString(GetArg("-rpcuser", "<RPC_USER>"));
                QString cmd = QString("./cpuminer -a adam -o http://127.0.0.1:%1 -u %2 -p <RPC_PASSWORD> --no-stratum --no-longpoll --coinbase-addr=%3 -t 1")
                    .arg(rpcPort).arg(rpcUser, operatorAddr);
                QApplication::clipboard()->setText(cmd);
                inform(tr("Copied cpuminer command for %1 (replace <RPC_PASSWORD>)!").arg(operatorAddr.left(10) + "..."));
            });
        }

        QPushButton* btnEditLabel = new QPushButton(tr("Edit"), actionWidget);
        btnEditLabel->setFixedHeight(24);
        btnEditLabel->setCursor(Qt::PointingHandCursor);
        btnEditLabel->setFocusPolicy(Qt::TabFocus);
        btnEditLabel->setStyleSheet(copyBtnCss);
        btnEditLabel->setToolTip(tr("Set or edit a custom alias/label for %1").arg(fullAddr));
        connect(btnEditLabel, &QPushButton::clicked, this, [this, displayKeyId, fullAddr, addrLabel]() {
            QTimer::singleShot(0, this, [this, displayKeyId, fullAddr, addrLabel]() {
                if (fModalOpen || !pwalletMain || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
                ScopedBoolFlag modalGuard(this, fModalOpen);
                QPointer<MinerHubWidget> self(this);
                bool ok = false;
                const QString newLabel = QInputDialog::getText(
                    this,
                    tr("Miner Label"),
                    tr("Label for %1:").arg(fullAddr),
                    QLineEdit::Normal,
                    addrLabel,
                    &ok);
                if (!self) return;
                if (ok && pwalletMain) {
                    {
                        LOCK(pwalletMain->cs_wallet);
                        const CTxDestination dest(displayKeyId);
                        std::string purpose = "receive";
                        auto itBook = pwalletMain->mapAddressBook.find(dest);
                        if (itBook != pwalletMain->mapAddressBook.end() && !itBook->second.purpose.empty()) {
                            purpose = itBook->second.purpose;
                        }
                        pwalletMain->SetAddressBook(dest, newLabel.trimmed().toStdString(), purpose);
                    }
                    modalGuard.release();
                    refreshMinerHubStatus();
                }
            });
        });

        actionLayout->addWidget(btnCopyAddr);
        actionLayout->addWidget(btnCopyCmd);
        actionLayout->addWidget(btnEditLabel);
        const int nRowWarnThreshold = (e.track == TRACK_ZEROCOIN) ? nZeroWarnThreshold : nFundedWarnThreshold;
        bool trackCanRenew = false;
        if (e.track == TRACK_COIN_LOCK) {
            trackCanRenew = !fPendingCoinLock && nActiveCoinLockRem <= nFundedWarnThreshold;
        } else if (e.track == TRACK_ZEROCOIN || e.track == TRACK_BOOTSTRAP) {
            trackCanRenew = !fPendingPoW && nActiveZeroPoWRem <= nZeroWarnThreshold;
        }
        const bool canInlineRenew = !e.isUnregisteredExt && trackCanRenew &&
            (isExpiredRow || (e.nUnlockHeight > nTipHeight && (e.nUnlockHeight - nTipHeight) <= nRowWarnThreshold));
        if (canInlineRenew) {
            QPushButton* btnRenewRow = new QPushButton(tr("Renew"), actionWidget);
            btnRenewRow->setFixedHeight(24);
            btnRenewRow->setCursor(Qt::PointingHandCursor);
            btnRenewRow->setFocusPolicy(Qt::TabFocus);
            btnRenewRow->setStyleSheet(copyBtnCss);
            btnRenewRow->setToolTip(tr("Renew lock for %1").arg(operatorAddr));
            const bool fCoinLock = (e.track == TRACK_COIN_LOCK);
            connect(btnRenewRow, &QPushButton::clicked, this, [this, operatorAddr, fCoinLock]() {
                QTimer::singleShot(0, this, [this, operatorAddr, fCoinLock]() {
                    if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
                    if (fCoinLock) startCoinLockRegistration(operatorAddr);
                    else startPoWRegistration(operatorAddr);
                });
            });
            actionLayout->addWidget(btnRenewRow);
        }
        if (e.isUnregisteredExt) {
            QPushButton* btnRegRow = new QPushButton(tr("Reg"), actionWidget);
            btnRegRow->setFixedHeight(24);
            btnRegRow->setCursor(Qt::PointingHandCursor);
            btnRegRow->setFocusPolicy(Qt::TabFocus);
            btnRegRow->setToolTip(tr("Register %1 in the ADAM validator pool").arg(operatorAddr));
            btnRegRow->setStyleSheet(QString(
                "QPushButton { background-color: %1; color: #FFFFFF; border: 1px solid %2; border-radius: 4px; padding: 2px 8px; font-size: 11px; font-weight: 600; }"
                "QPushButton:hover { background-color: %3; border-color: %4; }"
                "QPushButton:focus { outline: none; border: 1.5px solid %5; }"
            ).arg(light ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
                  light ? QStringLiteral("#354F82") : QStringLiteral("#5B7CC4"),
                  light ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2"),
                  light ? QStringLiteral("#2A4270") : QStringLiteral("#6B8CD4"),
                  focActionCol));
            connect(btnRegRow, &QPushButton::clicked, this, [this, btnRegRow, operatorAddr, light]() {
                if (fModalOpen || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
                ScopedBoolFlag modalGuard(this, fModalOpen);
                QPointer<MinerHubWidget> self(this);
                QPointer<QMenu> menu(new QMenu(this));
                menu->setStyleSheet(QString(
                    "QMenu { background-color: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 4px; font-size: 12px; }"
                    "QMenu::item { padding: 6px 14px; border-radius: 4px; }"
                    "QMenu::item:selected { background-color: #5576B2; color: #FFFFFF; }"
                ).arg(light ? "#FFFFFF" : "#111A2E", light ? "#0F172A" : "#E2E8F0", light ? "#CBD5E1" : "#263859"));
                const QString powSuffix = (btnRegZeroPoW && !btnRegZeroPoW->isEnabled())
                    ? QString(" (%1)").arg(btnRegZeroPoW->text())
                    : QString();
                const QString lockSuffix = (btnRegCoinLock && !btnRegCoinLock->isEnabled())
                    ? QString(" (%1)").arg(btnRegCoinLock->text())
                    : QString();
                QAction* actPow = menu->addAction(tr("Register Free Entry (0 KRISTA + PoW)%1").arg(powSuffix));
                QAction* actLock = menu->addAction(tr("Register Coin-Lock (250 KRISTA)%1").arg(lockSuffix));
                QAction* chosen = menu->exec(btnRegRow->mapToGlobal(QPoint(0, btnRegRow->height() + 2)));
                const bool pickPow = (chosen && chosen == actPow);
                const bool pickLock = (chosen && chosen == actLock);
                if (menu) delete menu;
                if (!self) return;
                if (pickPow) {
                    QTimer::singleShot(0, this, [this, operatorAddr]() {
                        if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
                        startPoWRegistration(operatorAddr);
                    });
                } else if (pickLock) {
                    QTimer::singleShot(0, this, [this, operatorAddr]() {
                        if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
                        startCoinLockRegistration(operatorAddr);
                    });
                }
            });
            actionLayout->addWidget(btnRegRow);
        }
        actionLayout->addStretch(1);
        tableMyMiners->setCellWidget((int)row, 4, actionWidget);
        tableMyMiners->setRowHeight((int)row, 34);
    }
    tableMyMiners->setSortingEnabled(true);
    applyRosterFilters();
    if (tableMyMiners->verticalScrollBar()) {
        tableMyMiners->verticalScrollBar()->setValue(savedScrollPos);
    }
#endif
}

void MinerHubWidget::applyRosterFilters()
{
    if (!tableMyMiners) return;
    const int selectedTrack = comboTrackFilter ? comboTrackFilter->currentData().toInt() : -1;
    const QString query = editMinerSearch ? editMinerSearch->text().trimmed() : QString();

    int visibleCount = 0;
    int activeCount = 0;
    int expiredCount = 0;
    const int totalCount = tableMyMiners->rowCount();
    for (int r = 0; r < totalCount; ++r) {
        QTableWidgetItem* addrItem = tableMyMiners->item(r, 0);
        if (!addrItem) continue;

        const bool isExpired = addrItem->data(Qt::UserRole + 1).toBool();
        if (isExpired) ++expiredCount;
        else ++activeCount;
        const bool isElected = addrItem->data(Qt::UserRole + 2).toBool();
        const bool isExt = addrItem->data(Qt::UserRole + 3).toBool();
        const bool isVps = addrItem->data(Qt::UserRole + 4).toBool();
        const int trackCode = addrItem->data(Qt::UserRole + 5).toInt();
        const QString searchBlob = addrItem->data(Qt::UserRole + 6).toString();

        bool hide = false;
        if (minerRosterFilter == 1 && isExpired) hide = true;
        else if (minerRosterFilter == 2 && (!isElected || isExpired)) hide = true;
        else if (minerRosterFilter == 3 && (!isExt || isExpired)) hide = true;
        else if (minerRosterFilter == 4 && (!isVps || isExpired)) hide = true;
        else if (minerRosterFilter == 5 && !isExpired) hide = true;

        if (!hide && selectedTrack >= 0 && trackCode != selectedTrack) {
            hide = true;
        }
        if (!hide && !query.isEmpty() && !searchBlob.contains(query, Qt::CaseInsensitive)) {
            hide = true;
        }
        tableMyMiners->setRowHidden(r, hide);
        if (!hide) ++visibleCount;
    }
    if (btnFilterActive) {
        btnFilterActive->setText((totalCount > 0 && activeCount > 0) ? tr("Active (%1)").arg(activeCount) : tr("Active"));
    }
    if (btnFilterExpired) {
        btnFilterExpired->setText((totalCount > 0 && expiredCount > 0) ? tr("Expired (%1)").arg(expiredCount) : tr("Expired"));
    }
    if (btnFilterAll) {
        btnFilterAll->setText(totalCount > 0 ? tr("All (%1)").arg(totalCount) : tr("All"));
    }
    if (lblRosterCount) {
        lblRosterCount->setText(tr("%1 / %2").arg(visibleCount).arg(totalCount));
    }
}

void MinerHubWidget::onToggleMiningClicked()
{
#ifdef ENABLE_WALLET
    if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) {
        if (walletModel) return;
        inform(tr("Wallet is not available."));
        return;
    }
    auto promptPersistentUnlock = [this]() -> bool {
        if (!walletModel) return false;
        if (walletModel->getEncryptionStatus() != WalletModel::Locked) {
            return true;
        }
        ScopedBoolFlag modalGuard(this, fModalOpen);
        QPointer<MinerHubWidget> self(this);
        QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
        showHideOp(true);
        QPointer<AskPassphraseDialog> dlg = new AskPassphraseDialog(
            AskPassphraseDialog::Mode::Unlock, host, walletModel, AskPassphraseDialog::Context::Unlock_Full);
        dlg->adjustSize();
        openDialogWithOpaqueBackgroundY(dlg, window);
        if (dlg) dlg->deleteLater();
        if (!self) return false;
        return walletModel->getEncryptionStatus() != WalletModel::Locked;
    };

    bool fCurrentlyGenerating = fGenerateBitcoins.load();
    const bool fWalletLockedNoHotMN = pwalletMain && pwalletMain->IsLocked() &&
        !fMasterNode && amnodeman.GetActiveMasternodesCopy().empty();
    if (fCurrentlyGenerating && fWalletLockedNoHotMN) {
        QPointer<MinerHubWidget> self(this);
        const bool unlocked = promptPersistentUnlock();
        if (!self) return;
        refreshMinerHubStatus();
        if (!unlocked) {
            inform(tr("Unlock wallet to mine with your local validator keys."));
        }
        return;
    }

    bool fNewState = !fCurrentlyGenerating;
    int nThreads = spinMinerThreads->value();

    if (fNewState && walletModel->getEncryptionStatus() == WalletModel::Locked) {
        QPointer<MinerHubWidget> self(this);
        const bool unlocked = promptPersistentUnlock();
        if (!self) return;
        if (!unlocked) {
            inform(tr("Unlock wallet to start cooperative mining."));
            return;
        }
    }

    walletModel->setCpuMiningEnabled(fNewState, nThreads);
    fForceMinerTableRefresh = true;
    refreshMinerHubStatus();

    if (fNewState) {
        inform(nThreads == 1
            ? tr("Cooperative CPU mining started with 1 thread!")
            : tr("Cooperative CPU mining started with %1 threads!").arg(QLocale().toString(nThreads)));
    } else {
        inform(tr("Cooperative CPU mining stopped."));
    }
#endif
}

void MinerHubWidget::updateMinerStepperButtons()
{
    if (!spinMinerThreads) return;
    spinMinerThreads->setSuffix(spinMinerThreads->value() == 1 ? tr(" thread") : tr(" threads"));
    if (btnMinerThreadsDec) {
        btnMinerThreadsDec->setEnabled(spinMinerThreads->value() > spinMinerThreads->minimum());
    }
    if (btnMinerThreadsInc) {
        btnMinerThreadsInc->setEnabled(spinMinerThreads->value() < spinMinerThreads->maximum());
    }
}

void MinerHubWidget::onMinerThreadsChanged(int nThreads)
{
    updateMinerStepperButtons();
#ifdef ENABLE_WALLET
    if (walletModel && fGenerateBitcoins.load() && nThreads > 0) {
        walletModel->setCpuMiningEnabled(true, nThreads);
        fForceMinerTableRefresh = true;
        refreshMinerHubStatus();
    }
#endif
}

void MinerHubWidget::shutdownMinerWorkers()
{
    fShuttingDownMinerHub.store(true);
    if (minerStatusTimer) {
        minerStatusTimer->stop();
    }
    if (walletModel) {
        walletModel->cancelMinerPoWRegistration();
    }
    if (powRegWorkerThread.joinable()) {
        powRegWorkerThread.join();
    }
    powRegUnlockGuard.reset();
    isSolvingPoWReg.store(false);
}

void MinerHubWidget::onRegisterPoWClicked()
{
    startPoWRegistration(QString());
}

void MinerHubWidget::startPoWRegistration(const QString& targetAddress)
{
    if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
    if (IsInitialBlockDownload()) {
        inform(tr("Please wait until blockchain synchronization completes before registering a validator seat."));
        return;
    }
    if (isSolvingPoWReg.load()) {
        inform(tr("Another PoW miner registration is already in progress; please wait."));
        return;
    }
    if (powRegWorkerThread.joinable()) {
        powRegWorkerThread.join();
    }

    // Pre-broadcast confirmation dialog so user sees exact refundable CLTV / Zero-PoW terms
    {
        ScopedBoolFlag modalGuard(this, fModalOpen);
        QPointer<MinerHubWidget> self(this);
        {
            QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
            showHideOp(true);
            const CAdamAdaptivePoWStats powStats = GetAdamAdaptivePoWStats();
            const int nUiThreads = std::max(1, spinMinerThreads ? spinMinerThreads->value() : 4);
            auto estSolveSecs = [&](int bits) -> int {
                const uint64_t expectedHashes = (bits >= 0 && bits < 60) ? (uint64_t{1} << bits) : (uint64_t{1} << 30);
                const uint64_t hashRate = uint64_t{2200} * static_cast<uint64_t>(nUiThreads);
                return std::max(1, static_cast<int>((expectedHashes + hashRate - 1) / hashRate));
            };
            const int zeroCoinEstSec = estSolveSecs(powStats.nZeroCoinBits);

            QPointer<DefaultDialog> dialog = new DefaultDialog(host);
            QString targetLine = targetAddress.isEmpty()
                ? QString()
                : tr("<br/>• <b>Target Miner Address:</b> <code>%1</code>").arg(targetAddress.toHtmlEscaped());
            QString summary = tr("<b>Register Free Entry Zero-Coin Seat (0 KRISTA)</b>%1<br/><br/>"
                                 "• <b>Block Share &amp; CPU Model:</b> Equal 1/10 miner share (3.50%+ net Model D, up to 6.86% during early-MN ramp-in) per solved puzzle (5 permanent Free Entry seats/block). Validators <b>sleep idle</b> until VRF-elected — no 24/7 CPU burn.<br/>"
                                 "• <b>Zero-Collateral Entry:</b> <b>0 KRISTA</b> collateral (240-block lease, %2-block challenge window) • Current PoW: <b>%3-bit (%4x)</b> (~%5s on %6t).<br/>"
                                 "• <b>Progression Ladder:</b> 0 KRISTA (Free Entry) &rarr; PoS / 250 KRISTA (Coin-Lock, 5 seats) &rarr; 4,200 KRISTA (MN: LLMQ + Passive + Coord).<br/><br/>"
                                 "Solve registration puzzle and broadcast now?")
                .arg(targetLine)
                .arg(powStats.nZeroCoinChallengeWindow)
                .arg(powStats.nZeroCoinBits)
                .arg(QLocale().toString((qulonglong)powStats.nZeroCoinMultiplier))
                .arg(zeroCoinEstSec)
                .arg(nUiThreads);
            dialog->setText(tr("Confirm Free Entry Registration"), summary, tr("REGISTER"), tr("CANCEL"), true);
            bool okConfirm = openDialogWithOpaqueBackgroundY(dialog, window, 3, 5);
            if (dialog) dialog->deleteLater();
            if (!self) return;
            if (!okConfirm) return;
        }

        auto unlockCtx = std::make_shared<WalletModel::UnlockContext>(walletModel->requestUnlock());
        if (!self) return;
        if (!unlockCtx->isValid()) {
            inform(tr("Registration cancelled: wallet unlock is required."));
            return;
        }
        if (fShuttingDownMinerHub.load() || ShutdownRequested()) return;
        powRegUnlockGuard = unlockCtx;
    }

    walletModel->resetMinerPoWRegistrationCancel();
    isSolvingPoWReg.store(true);
    if (btnRegZeroPoW) {
        btnRegZeroPoW->setEnabled(false);
        btnRegZeroPoW->setText(tr("Solving PoW..."));
    }

    powRegWorkerThread = std::thread([this, targetAddress]() {
        QString resultOrError;
        const bool ok = walletModel ? walletModel->registerMinerTrack(QStringLiteral("pow"), targetAddress, resultOrError) : false;
        QMetaObject::invokeMethod(this, "onPoWRegistrationFinished", Qt::QueuedConnection,
                                  Q_ARG(bool, ok), Q_ARG(QString, resultOrError));
    });
}

void MinerHubWidget::onPoWRegistrationFinished(bool success, const QString& resultOrError)
{
    if (fShuttingDownMinerHub.load() || ShutdownRequested() || !walletModel) {
        if (powRegWorkerThread.joinable()) {
            powRegWorkerThread.join();
        }
        powRegUnlockGuard.reset();
        isSolvingPoWReg.store(false);
        return;
    }

    if (powRegWorkerThread.joinable()) {
        powRegWorkerThread.join();
    }
    powRegUnlockGuard.reset();
    isSolvingPoWReg.store(false);

    if (btnRegZeroPoW) {
        btnRegZeroPoW->setEnabled(true);
        btnRegZeroPoW->setText(tr("Register Free Entry (0 KRISTA)"));
    }

    if (success) {
        inform(tr("PoW Seat Registered! TXID: %1").arg(resultOrError.left(24) + "..."));
        fForceMinerTableRefresh = true;
        refreshMinerHubStatus();
    } else {
        refreshMinerHubStatus();
        inform(resultOrError);
        ScopedBoolFlag modalGuard(this, fModalOpen);
        QPointer<MinerHubWidget> self(this);
        QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
        showHideOp(true);
        QPointer<DefaultDialog> errDlg = new DefaultDialog(host);
        errDlg->setText(tr("Registration Not Possible"), resultOrError, tr("OK"), QString());
        openDialogWithOpaqueBackgroundY(errDlg, window, 3, 5);
        if (errDlg) errDlg->deleteLater();
        if (!self) return;
    }
}

void MinerHubWidget::onRegisterCoinLockClicked()
{
    startCoinLockRegistration(QString());
}

void MinerHubWidget::startCoinLockRegistration(const QString& targetAddress)
{
    if (!walletModel || fShuttingDownMinerHub.load() || ShutdownRequested()) return;
    if (IsInitialBlockDownload()) {
        inform(tr("Please wait until blockchain synchronization completes before registering a validator seat."));
        return;
    }

    ScopedBoolFlag modalGuard(this, fModalOpen);
    QPointer<MinerHubWidget> self(this);
    // Pre-broadcast confirmation dialog so user never locks 250 KRISTA accidentally
    {
        QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
        showHideOp(true);
        QPointer<DefaultDialog> dialog = new DefaultDialog(host);
        QString targetLine = targetAddress.isEmpty()
            ? QString()
            : tr("<br/>• <b>Target Miner Address:</b> <code>%1</code>").arg(targetAddress.toHtmlEscaped());
        QString summary = tr("<b>Register Dedicated Coin-Lock Seat (250 KRISTA)</b>%1<br/><br/>"
                             "• <b>Refundable Self-Lock:</b> <b>250 KRISTA</b> (requires a 100+ conf UTXO) stays 100% inside your own wallet under a BIP-65 CLTV time-lock for ~2,900 blocks (~24 hours).<br/>"
                             "• <b>Miner Share:</b> Competes for one of <b>5 dedicated Coin-Lock slots</b> (under Model D) earning equal 1/10 miner share (3.50%+ net Model D / ~6.82% Pre-Model D) per solved puzzle.<br/>"
                             "• <b>Role Separation:</b> Miners solve ADAM puzzles (35%+ total across 5 Coin-Lock + 5 Free Entry seats, boosted when active MNs &lt; 25), while Masternodes handle LLMQ finality (up to 35%), Passive MN (10%), and PoBLS Coordinator duties.<br/>"
                             "• <b>Network Fee:</b> Standard transaction fee (&lt; 0.01 KRISTA).<br/><br/>"
                             "Lock 250 KRISTA in your wallet and register now?").arg(targetLine);
        dialog->setText(tr("Confirm 250 KRISTA Coin-Lock"), summary, tr("LOCK && REGISTER"), tr("CANCEL"), true);
        bool okConfirm = openDialogWithOpaqueBackgroundY(dialog, window, 3, 5);
        if (dialog) dialog->deleteLater();
        if (!self) return;
        if (!okConfirm) return;
    }

    WalletModel::UnlockContext ctx(walletModel->requestUnlock());
    if (!self) return;
    modalGuard.release();
    if (!ctx.isValid()) {
        inform(tr("Registration cancelled: wallet unlock is required."));
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString resultOrError;
    const bool ok = walletModel->registerMinerTrack(QStringLiteral("lock"), targetAddress, resultOrError);
    QApplication::restoreOverrideCursor();
    if (!self) return;
    if (ok) {
        inform(tr("250 KRISTA Coin-Lock Seat Registered! TXID: %1").arg(resultOrError.left(24) + "..."));
        fForceMinerTableRefresh = true;
        refreshMinerHubStatus();
    } else {
        inform(resultOrError);
        ScopedBoolFlag errModalGuard(this, fModalOpen);
        QWidget* host = window ? static_cast<QWidget*>(window) : static_cast<QWidget*>(this);
        showHideOp(true);
        QPointer<DefaultDialog> errDlg = new DefaultDialog(host);
        errDlg->setText(tr("Registration Not Possible"), resultOrError, tr("OK"), QString());
        openDialogWithOpaqueBackgroundY(errDlg, window, 3, 5);
        if (errDlg) errDlg->deleteLater();
        if (!self) return;
    }
}


void MinerHubWidget::onToggleMinerHubFullScreenClicked()
{
    setMinerHubFullScreenMode(!fMinerHubFullScreen);
}

void MinerHubWidget::setMinerHubFullScreenMode(bool enable)
{
    if (fMinerHubFullScreen == enable) return;
    fMinerHubFullScreen = enable;

    if (shortcutMinerFullScreenEsc) {
        shortcutMinerFullScreenEsc->setEnabled(enable);
    }
    if (window) {
        window->setMinerHubFullScreen(enable);
    }
    if (this->layout()) {
        this->layout()->setContentsMargins(enable ? 12 : 22, enable ? 12 : 16, enable ? 12 : 22, enable ? 12 : 18);
    }

    updateMinerHubTheme();
}

void MinerHubWidget::onRenewLockClicked()
{
    if (pendingRenewTrack == 2) {
        onRegisterCoinLockClicked();
    } else {
        onRegisterPoWClicked();
    }
}

