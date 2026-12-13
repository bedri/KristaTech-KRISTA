// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmnofferswidget.h"

#include "base58.h"
#include "main.h"
#include "qt/bitcoinunits.h"
#include "qt/guiutil.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/sharedmnsession.h"
#include "wallet/wallet.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {

constexpr double STALL_RISK_THRESHOLD_DAYS = 7.0;

QFont MonoFontOffers()
{
    QFont f(QStringLiteral("Monospace"));
    f.setStyleHint(QFont::TypeWriter);
    return f;
}

QFrame* MakeOfferCard(QWidget* parent, QVBoxLayout*& bodyOut)
{
    QFrame* card = new QFrame(parent);
    card->setProperty("shmnCard", true);
    QVBoxLayout* lay = new QVBoxLayout(card);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(12);
    bodyOut = lay;
    return card;
}

void StyleOffersTable(QTableWidget* tbl, int rowHeight = 44)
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
    if (sourceRaw == QStringLiteral("imported")) return QObject::tr("İçe aktarıldı");
    if (sourceRaw == QStringLiteral("local")) return QObject::tr("Yerel");
    return sourceRaw.toUpper();
}

} // namespace

SharedMNOffersWidget::SharedMNOffersWidget(WalletModel* walletModel, QWidget* parent)
    : QWidget(parent),
      m_walletModel(walletModel),
      m_controller(new SharedMNController(walletModel, this))
{
    buildUi();
    applyModernTheme(isLightTheme());
}

void SharedMNOffersWidget::setWalletModel(WalletModel* model)
{
    m_walletModel = model;
    if (m_controller) {
        m_controller->setWalletModel(model);
    }
}

void SharedMNOffersWidget::buildUi()
{
    QVBoxLayout* topLay = new QVBoxLayout(this);
    topLay->setContentsMargins(0, 0, 0, 0);
    topLay->setSpacing(0);

    QScrollArea* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    topLay->addWidget(scroll, 1);

    m_rootContainer = new QFrame(scroll);
    m_rootContainer->setObjectName(QStringLiteral("shmnRootContainer"));
    scroll->setWidget(m_rootContainer);

    QVBoxLayout* mainLay = new QVBoxLayout(m_rootContainer);
    mainLay->setContentsMargins(18, 14, 18, 16);
    mainLay->setSpacing(14);

    m_lblStatusBanner = new QLabel(m_rootContainer);
    m_lblStatusBanner->setObjectName(QStringLiteral("lblShmnStatusBanner"));
    m_lblStatusBanner->setTextFormat(Qt::PlainText);
    m_lblStatusBanner->setWordWrap(true);
    m_lblStatusBanner->setVisible(false);
    mainLay->addWidget(m_lblStatusBanner);

    // --- Section 1: Live On-Chain Shared Masternodes ---
    QVBoxLayout* activeLay = nullptr;
    QFrame* activeCard = MakeOfferCard(m_rootContainer, activeLay);

    QHBoxLayout* activeHdr = new QHBoxLayout();
    activeHdr->setSpacing(8);
    QLabel* lblActiveTitle = new QLabel(tr("Ağdaki Paylaşımlı Masternode'lar"), activeCard);
    lblActiveTitle->setProperty("shmnTitle", true);
    m_lblActiveCountPill = new QLabel(QStringLiteral("0"), activeCard);
    m_lblActiveCountPill->setProperty("shmnPill", true);
    activeHdr->addWidget(lblActiveTitle);
    activeHdr->addWidget(m_lblActiveCountPill);
    activeHdr->addStretch(1);
    activeLay->addLayout(activeHdr);

    m_tblActiveShared = new QTableWidget(0, 6, activeCard);
    m_tblActiveShared->setHorizontalHeaderLabels({
        tr("ProTxHash / Servis"), tr("Durum"), tr("Pay Dağılımı"),
        tr("Benim Payım"), tr("CTV Kilit"), tr("Hızlı İşlemler")
    });
    StyleOffersTable(m_tblActiveShared, 44);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(1, 105);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(3, 130);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(4, 125);
    m_tblActiveShared->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_tblActiveShared->setColumnWidth(5, 265);
    m_tblActiveShared->setMinimumHeight(170);
    activeLay->addWidget(m_tblActiveShared);
    mainLay->addWidget(activeCard);

    // --- Local saved drafts strip (shown only when saved sessions exist) ---
    QVBoxLayout* draftsLay = nullptr;
    m_draftsCard = MakeOfferCard(m_rootContainer, draftsLay);
    QLabel* lblDraftsTitle = new QLabel(tr("Devam Eden Yerel Shared MN Oturumları"), m_draftsCard);
    lblDraftsTitle->setProperty("shmnTitle", true);
    draftsLay->addWidget(lblDraftsTitle);

    m_tblLocalDrafts = new QTableWidget(0, 4, m_draftsCard);
    m_tblLocalDrafts->setHorizontalHeaderLabels({tr("Oturum"), tr("Rol"), tr("Aşama"), tr("İşlem")});
    StyleOffersTable(m_tblLocalDrafts, 42);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(1, 130);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(2, 145);
    m_tblLocalDrafts->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblLocalDrafts->setColumnWidth(3, 165);
    m_tblLocalDrafts->setMinimumHeight(120);
    m_tblLocalDrafts->setMaximumHeight(180);
    draftsLay->addWidget(m_tblLocalDrafts);
    m_draftsCard->setVisible(false);
    mainLay->addWidget(m_draftsCard);

    // --- Section 2: Open Offers (KTSMOFFER1 / P2P) ---
    QVBoxLayout* offersLay = nullptr;
    QFrame* offersCard = MakeOfferCard(m_rootContainer, offersLay);

    QHBoxLayout* offersHdr = new QHBoxLayout();
    offersHdr->setSpacing(8);
    QLabel* lblOffersTitle = new QLabel(tr("Açık Paylaşımlı MN Teklifleri (Katılınabilir)"), offersCard);
    lblOffersTitle->setProperty("shmnTitle", true);
    m_lblOffersCountPill = new QLabel(QStringLiteral("0"), offersCard);
    m_lblOffersCountPill->setProperty("shmnPill", true);

    m_btnPasteOffer = new QPushButton(tr("Teklif Yapıştır (KTSMOFFER1)"), offersCard);
    m_btnPasteOffer->setProperty("shmnSecondary", true);
    m_btnImportOfferFile = new QPushButton(tr(".ktsm İçe Aktar"), offersCard);
    m_btnImportOfferFile->setProperty("shmnSecondary", true);
    m_btnNewSharedMN = new QPushButton(tr("+ Yeni Paylaşımlı MN Başlat"), offersCard);
    m_btnNewSharedMN->setProperty("shmnPrimary", true);
    m_btnRefresh = new QPushButton(tr("Yenile"), offersCard);
    m_btnRefresh->setProperty("shmnSecondary", true);

    connect(m_btnPasteOffer, &QPushButton::clicked, this, &SharedMNOffersWidget::onPasteOfferClicked);
    connect(m_btnImportOfferFile, &QPushButton::clicked, this, &SharedMNOffersWidget::onImportOfferFileClicked);
    connect(m_btnNewSharedMN, &QPushButton::clicked, this, &SharedMNOffersWidget::requestCreateSharedMN);
    connect(m_btnRefresh, &QPushButton::clicked, this, &SharedMNOffersWidget::refreshAll);

    offersHdr->addWidget(lblOffersTitle);
    offersHdr->addWidget(m_lblOffersCountPill);
    offersHdr->addStretch(1);
    offersHdr->addWidget(m_btnNewSharedMN);
    offersLay->addLayout(offersHdr);

    QHBoxLayout* offersActRow = new QHBoxLayout();
    offersActRow->setSpacing(8);
    offersActRow->addWidget(m_btnPasteOffer);
    offersActRow->addWidget(m_btnImportOfferFile);
    offersActRow->addWidget(m_btnRefresh);
    offersActRow->addStretch(1);
    offersLay->addLayout(offersActRow);

    // Filter row
    QHBoxLayout* filterRow = new QHBoxLayout();
    filterRow->setSpacing(8);
    m_editSearch = new QLineEdit(offersCard);
    m_editSearch->setPlaceholderText(tr("Teklif ID, koordinatör veya iletişim notu ara..."));
    m_editSearch->setClearButtonEnabled(true);

    m_spinMinOpenSlots = new QSpinBox(offersCard);
    m_spinMinOpenSlots->setRange(0, 4);
    m_spinMinOpenSlots->setSpecialValueText(tr("Tümü"));
    m_spinMinOpenSlots->setPrefix(tr("Min Açık Slot: "));

    m_spinMaxCsvDays = new QSpinBox(offersCard);
    m_spinMaxCsvDays->setRange(0, 90);
    m_spinMaxCsvDays->setSpecialValueText(tr("Tümü"));
    m_spinMaxCsvDays->setPrefix(tr("Maks CSV: "));
    m_spinMaxCsvDays->setSuffix(tr(" gün"));

    m_spinMaxSharePct = new QSpinBox(offersCard);
    m_spinMaxSharePct->setRange(0, 100);
    m_spinMaxSharePct->setSingleStep(5);
    m_spinMaxSharePct->setSpecialValueText(tr("Tümü"));
    m_spinMaxSharePct->setPrefix(tr("Maks Pay: "));
    m_spinMaxSharePct->setSuffix(QStringLiteral("%"));

    connect(m_editSearch, &QLineEdit::textChanged, this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMinOpenSlots, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMaxCsvDays, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);
    connect(m_spinMaxSharePct, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNOffersWidget::onApplyFilters);

    filterRow->addWidget(m_editSearch, 1);
    filterRow->addWidget(m_spinMinOpenSlots);
    filterRow->addWidget(m_spinMaxCsvDays);
    filterRow->addWidget(m_spinMaxSharePct);
    offersLay->addLayout(filterRow);

    m_tblOpenOffers = new QTableWidget(0, 8, offersCard);
    m_tblOpenOffers->setObjectName(QStringLiteral("tblOpenSharedOffers"));
    m_tblOpenOffers->setHorizontalHeaderLabels({
        tr("Kaynak"), tr("Koordinatör"), tr("Açık Slot"), tr("Slot Payları"),
        tr("CSV Kilidi"), tr("Kalan Süre"), tr("İletişim Notu"), tr("İşlemler")
    });
    StyleOffersTable(m_tblOpenOffers, 44);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(0, 105);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(1, 150);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(2, 85);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(4, 215);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(5, 95);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    m_tblOpenOffers->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Fixed);
    m_tblOpenOffers->setColumnWidth(7, 220);
    m_tblOpenOffers->setMinimumHeight(230);
    offersLay->addWidget(m_tblOpenOffers);
    mainLay->addWidget(offersCard, 1);

    for (QPushButton* btn : m_rootContainer->findChildren<QPushButton*>()) {
        btn->setCursor(Qt::PointingHandCursor);
    }
}

void SharedMNOffersWidget::refreshAll()
{
    reloadLocalDrafts();

    QPointer<SharedMNOffersWidget> self(this);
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
}

void SharedMNOffersWidget::reloadLocalDrafts()
{
    if (!m_tblLocalDrafts || !m_draftsCard) return;
    const QVector<SharedMNSession> drafts = SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId());
    m_tblLocalDrafts->setRowCount(0);
    for (const SharedMNSession& s : drafts) {
        if (!s.protx.proTxHash.isEmpty() && s.stage == SharedMNStage::Active) {
            continue; // Already listed with full controls under on-chain shared MNs
        }
        const int r = m_tblLocalDrafts->rowCount();
        m_tblLocalDrafts->insertRow(r);
        m_tblLocalDrafts->setItem(r, 0, new QTableWidgetItem(QStringLiteral("%1 (%2/%3 ortak)").arg(s.sessionId.left(10)).arg(s.participants.size()).arg(s.totalSlots)));
        m_tblLocalDrafts->setItem(r, 1, new QTableWidgetItem(SharedMNSession::roleToString(s.role)));
        m_tblLocalDrafts->setItem(r, 2, new QTableWidgetItem(SharedMNSession::stageToString(s.stage)));
        QWidget* resumeWrap = new QWidget(m_tblLocalDrafts);
        QHBoxLayout* resumeLay = new QHBoxLayout(resumeWrap);
        resumeLay->setContentsMargins(4, 4, 4, 4);
        resumeLay->setSpacing(0);
        QPushButton* btnResume = new QPushButton(tr("Oturuma Devam Et"), resumeWrap);
        btnResume->setProperty("shmnSecondary", true);
        btnResume->setCursor(Qt::PointingHandCursor);
        const QString sid = s.sessionId;
        connect(btnResume, &QPushButton::clicked, this, [this, sid]() {
            Q_EMIT requestResumeSession(sid);
        });
        resumeLay->addWidget(btnResume);
        m_tblLocalDrafts->setCellWidget(r, 3, resumeWrap);
    }
    m_draftsCard->setVisible(m_tblLocalDrafts->rowCount() > 0);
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

        // Match local session for CTV countdown & access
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
    if (m_lblActiveCountPill) m_lblActiveCountPill->setText(QString::number(count));
    Q_EMIT countsUpdated(m_lastActiveSharedCount, m_lastOpenOffersCount);
}

void SharedMNOffersWidget::populateOffersFromJson(const UniValue& offersJson)
{
    m_cachedOffersJson = offersJson.isArray() ? offersJson : UniValue(UniValue::VARR);
    renderFilteredOffers();
}

void SharedMNOffersWidget::onApplyFilters()
{
    renderFilteredOffers();
}

void SharedMNOffersWidget::renderFilteredOffers()
{
    if (!m_tblOpenOffers) return;
    m_tblOpenOffers->setRowCount(0);

    const QString search = m_editSearch ? m_editSearch->text().trimmed().toLower() : QString();
    const int minOpen = m_spinMinOpenSlots ? m_spinMinOpenSlots->value() : 0;
    const int maxCsvDays = m_spinMaxCsvDays ? m_spinMaxCsvDays->value() : 0;
    const int maxSharePct = m_spinMaxSharePct ? m_spinMaxSharePct->value() : 0;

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
        const qint64 csvLock = find_value(offer, "csvLock").get_int64();
        const double csvDays = find_value(offer, "csvLockDays").get_real();
        const qint64 expSecs = find_value(offer, "expiresInSecs").get_int64();
        const QString contact = QString::fromStdString(find_value(offer, "contact").get_str());

        if (minOpen > 0 && openSlots < minOpen) continue;
        if (maxCsvDays > 0 && csvDays > static_cast<double>(maxCsvDays)) continue;

        QStringList slotPcts;
        int minCoOwnerBps = 10000;
        const UniValue& slots = find_value(offer, "slots");
        if (slots.isArray()) {
            for (size_t s = 0; s < slots.size(); ++s) {
                const int bps = find_value(slots[s], "shareBps").get_int();
                slotPcts.append(QStringLiteral("%1%").arg(QString::number(bps / 100.0, 'f', 0)));
                if (s > 0 && bps < minCoOwnerBps) minCoOwnerBps = bps;
            }
        }
        if (maxSharePct > 0 && (static_cast<double>(minCoOwnerBps) / 100.0) > static_cast<double>(maxSharePct)) {
            continue;
        }
        if (!search.isEmpty()) {
            const bool match = offerId.toLower().contains(search) ||
                               coordPk.toLower().contains(search) ||
                               contact.toLower().contains(search);
            if (!match) continue;
        }

        const int r = m_tblOpenOffers->rowCount();
        m_tblOpenOffers->insertRow(r);
        ++totalVisible;

        QLabel* srcBadge = new QLabel(SourceBadgeLabel(source), m_tblOpenOffers);
        srcBadge->setTextFormat(Qt::PlainText);
        srcBadge->setAlignment(Qt::AlignCenter);
        srcBadge->setProperty("shmnPill", true);
        m_tblOpenOffers->setCellWidget(r, 0, srcBadge);

        QTableWidgetItem* coordItem = new QTableWidgetItem(isMine ? tr("%1... (Benim)").arg(coordPk.left(12)) : QStringLiteral("%1...").arg(coordPk.left(12)));
        coordItem->setFont(MonoFontOffers());
        m_tblOpenOffers->setItem(r, 1, coordItem);
        m_tblOpenOffers->setItem(r, 2, new QTableWidgetItem(QStringLiteral("%1 / %2").arg(openSlots).arg(totalSlots)));
        m_tblOpenOffers->setItem(r, 3, new QTableWidgetItem(slotPcts.join(QStringLiteral(" / "))));

        // Strict > 7.0 day stall-risk orange warning badge in CSV column
        const bool stallWarn = (csvDays > STALL_RISK_THRESHOLD_DAYS);
        QWidget* csvWrap = new QWidget(m_tblOpenOffers);
        csvWrap->setProperty("shmnStallWarning", stallWarn);
        QHBoxLayout* csvLay = new QHBoxLayout(csvWrap);
        csvLay->setContentsMargins(4, 2, 4, 2);
        csvLay->setSpacing(6);
        QLabel* lblCsv = new QLabel(QStringLiteral("%1 (%2 g)").arg(csvLock).arg(QString::number(csvDays, 'f', 1)), csvWrap);
        lblCsv->setTextFormat(Qt::PlainText);
        csvLay->addWidget(lblCsv);
        if (stallWarn) {
            QLabel* lblWarn = new QLabel(tr("⚠ Uzun Kilit Riski"), csvWrap);
            lblWarn->setProperty("shmnWarnBadge", true);
            lblWarn->setToolTip(tr("Eş-sahiplerden biri yanıt vermezse fonlar %1 gün boyunca CTV kilidinde kalabilir.").arg(QString::number(csvDays, 'f', 1)));
            csvLay->addWidget(lblWarn);
        }
        csvLay->addStretch(1);
        m_tblOpenOffers->setCellWidget(r, 4, csvWrap);

        const qint64 minsLeft = std::max<qint64>(1, expSecs / 60);
        const QString expText = (minsLeft >= 60)
            ? tr("%1 sa %2 dk").arg(minsLeft / 60).arg(minsLeft % 60)
            : tr("%1 dk").arg(minsLeft);
        m_tblOpenOffers->setItem(r, 5, new QTableWidgetItem(expText));

        // STRICT XSS / phishing defense: contact field ALWAYS rendered via Qt::PlainText
        QLabel* lblContact = new QLabel(m_tblOpenOffers);
        lblContact->setTextFormat(Qt::PlainText);
        lblContact->setText(contact.isEmpty() ? QStringLiteral("--") : contact);
        lblContact->setWordWrap(false);
        lblContact->setContentsMargins(6, 0, 6, 0);
        m_tblOpenOffers->setCellWidget(r, 6, lblContact);

        QWidget* actWrap = new QWidget(m_tblOpenOffers);
        QHBoxLayout* actLay = new QHBoxLayout(actWrap);
        actLay->setContentsMargins(4, 4, 4, 4);
        actLay->setSpacing(6);
        QPushButton* btnJoin = new QPushButton(tr("Katıl"), actWrap);
        btnJoin->setProperty("shmnPrimary", true);
        btnJoin->setCursor(Qt::PointingHandCursor);
        QPushButton* btnCopy = new QPushButton(tr("KTSMOFFER1 Kopyala"), actWrap);
        btnCopy->setProperty("shmnSecondary", true);
        btnCopy->setCursor(Qt::PointingHandCursor);

        const UniValue offerCopy = offer;
        connect(btnJoin, &QPushButton::clicked, this, [this, offerCopy, offerId]() {
            QPointer<SharedMNOffersWidget> self(this);
            m_controller->getOffer(offerId, [self, offerCopy](bool ok, const UniValue& res, const QString&) {
                if (!self) return;
                const QString pkg = (ok && res.isObject() && find_value(res, "package").isStr())
                    ? QString::fromStdString(find_value(res, "package").get_str())
                    : QString();
                Q_EMIT self->requestJoinOffer(offerCopy, pkg);
            });
        });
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
                    self->setStatusMessage(tr("KTSMOFFER1 teklif paketi panoya kopyalandı (60 sn içinde temizlenir)."), false);
                }
            });
        });

        actLay->addWidget(btnJoin);
        actLay->addWidget(btnCopy);
        m_tblOpenOffers->setCellWidget(r, 7, actWrap);
    }

    m_lastOpenOffersCount = totalVisible;
    if (m_lblOffersCountPill) m_lblOffersCountPill->setText(QString::number(totalVisible));
    Q_EMIT countsUpdated(m_lastActiveSharedCount, m_lastOpenOffersCount);
}

void SharedMNOffersWidget::onPasteOfferClicked()
{
    QString initial;
    if (QClipboard* cb = QApplication::clipboard()) {
        const QString clip = cb->text().trimmed();
        if (clip.startsWith(QStringLiteral("KTSMOFFER1:"))) {
            initial = clip;
        }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("KTSMOFFER1 Açık Teklifi Yapıştır"));
    dlg.setMinimumSize(520, 240);
    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(tr("Koordinatörden alınan KTSMOFFER1:... paketini yapıştırın:"), &dlg));
    QPlainTextEdit* edit = new QPlainTextEdit(&dlg);
    edit->setFont(MonoFontOffers());
    edit->setPlainText(initial);
    lay->addWidget(edit, 1);

    QDialogButtonBox* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    btns->button(QDialogButtonBox::Ok)->setText(tr("İçe Aktar"));
    btns->button(QDialogButtonBox::Cancel)->setText(tr("İptal"));
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() != QDialog::Accepted) return;
    importOfferPackageText(edit->toPlainText());
}

void SharedMNOffersWidget::onImportOfferFileClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("KTSMOFFER1 Teklif Dosyası Aç"), QString(), tr("KristaTech Shared MN (*.ktsm *.txt);;Tümü (*.*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatusMessage(tr("Dosya açılamadı: %1").arg(path), true);
        return;
    }
    if (f.size() > 64 * 1024) {
        setStatusMessage(tr("Teklif dosyası beklenenden büyük."), true);
        return;
    }
    importOfferPackageText(QString::fromUtf8(f.readAll()));
}

void SharedMNOffersWidget::importOfferPackageText(const QString& packageText)
{
    const QString cleaned = packageText.trimmed();
    if (cleaned.isEmpty()) return;

    QPointer<SharedMNOffersWidget> self(this);
    m_controller->importOffer(cleaned, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isObject()) {
            self->setStatusMessage(SharedMNController::formatRpcErrorForUser(err), true);
            return;
        }
        const QString offerId = QString::fromStdString(find_value(res, "offerId").get_str());
        self->setStatusMessage(tr("✓ Teklif (%1) doğrulandı ve eklendi.").arg(offerId.left(12)), false);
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
    return m_tblOpenOffers ? m_tblOpenOffers->rowCount() : 0;
}

bool SharedMNOffersWidget::offerRowHasStallWarning(int row) const
{
    if (!m_tblOpenOffers || row < 0 || row >= m_tblOpenOffers->rowCount()) return false;
    QWidget* w = m_tblOpenOffers->cellWidget(row, 4);
    return w && w->property("shmnStallWarning").toBool();
}

QString SharedMNOffersWidget::offerRowContactDisplayText(int row) const
{
    if (!m_tblOpenOffers || row < 0 || row >= m_tblOpenOffers->rowCount()) return QString();
    QLabel* lbl = qobject_cast<QLabel*>(m_tblOpenOffers->cellWidget(row, 6));
    return lbl ? lbl->text() : QString();
}

bool SharedMNOffersWidget::offerRowContactIsPlainText(int row) const
{
    if (!m_tblOpenOffers || row < 0 || row >= m_tblOpenOffers->rowCount()) return false;
    QLabel* lbl = qobject_cast<QLabel*>(m_tblOpenOffers->cellWidget(row, 6));
    return lbl && lbl->textFormat() == Qt::PlainText;
}

void SharedMNOffersWidget::applyModernTheme(bool isLight)
{
    if (!m_rootContainer) return;

    const QString canvasBg = isLight ? QStringLiteral("#F8FAFC") : QStringLiteral("#0B1120");
    const QString cardBg   = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#131B2E");
    const QString cardBrd  = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#253554");
    const QString titleCol = isLight ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
    const QString subCol   = isLight ? QStringLiteral("#475569") : QStringLiteral("#94A3B8");
    const QString inputBg  = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#0F172A");
    const QString inputBrd = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#2D3F63");
    const QString priBg    = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0");
    const QString priHov   = isLight ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2");
    const QString secBg    = isLight ? QStringLiteral("#F1F5F9") : QStringLiteral("#1D2A47");
    const QString secHov   = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#27385E");
    const QString secBrd   = isLight ? QStringLiteral("#94A3B8") : QStringLiteral("#364C7A");
    const QString pillBg   = isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A");
    const QString pillFg   = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE");
    const QString warnBg   = isLight ? QStringLiteral("#FFF7ED") : QStringLiteral("#7C2D12");
    const QString warnFg   = isLight ? QStringLiteral("#C2410C") : QStringLiteral("#FED7AA");
    const QString warnBrd  = isLight ? QStringLiteral("#F97316") : QStringLiteral("#EA580C");

    const QString css =
        QStringLiteral(
            "QFrame#shmnRootContainer { background-color: %1; color: %4; }"
            "QFrame[shmnCard=\"true\"] { background-color: %2; border: 1px solid %3; border-radius: 10px; }"
            "QLabel { color: %4; background: transparent; font-size: 13px; }"
            "QLabel[shmnTitle=\"true\"] { font-size: 15px; font-weight: 700; color: %4; }"
            "QLabel[shmnPill=\"true\"] { background-color: %5; color: %6; border: 1px solid %3; border-radius: 9px; padding: 3px 9px; font-size: 12px; font-weight: 600; }"
            "QLabel[shmnWarnBadge=\"true\"] { background-color: %7; color: %8; border: 1px solid %9; border-radius: 6px; padding: 2px 7px; font-size: 11px; font-weight: 700; }"
        ).arg(canvasBg, cardBg, cardBrd, titleCol, pillBg, pillFg, warnBg, warnFg, warnBrd) +
        QStringLiteral(
            "QLineEdit { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 6px; padding: 5px 10px; min-height: 28px; font-size: 13px; }"
            "QSpinBox { background-color: %1; color: %2; border: 1.5px solid %3; border-radius: 6px; padding: 4px 24px 4px 10px; min-height: 28px; font-size: 13px; }"
            "QSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border: none; background: transparent; image: url(\"://ic-arrow-drop-up-purple\"); }"
            "QSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border: none; background: transparent; image: url(\"://ic-arrow-drop-down-purple\"); }"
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
            "QPushButton[shmnPrimary=\"true\"] { background-color: %1; color: #FFFFFF; border: 1px solid %1; border-radius: 6px; padding: 6px 14px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[shmnPrimary=\"true\"]:hover:enabled { background-color: %2; border-color: %2; }"
            "QPushButton[shmnSecondary=\"true\"] { background-color: %3; color: %6; border: 1px solid %5; border-radius: 6px; padding: 6px 12px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[shmnSecondary=\"true\"]:hover:enabled { background-color: %4; border-color: %1; }"
        ).arg(priBg, priHov, secBg, secHov, secBrd, titleCol);

    m_rootContainer->setStyleSheet(css);
}
