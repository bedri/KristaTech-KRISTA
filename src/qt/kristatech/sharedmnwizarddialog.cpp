// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/sharedmnwizarddialog.h"

#include "base58.h"
#include "chainparams.h"
#include "main.h"
#include "masternode.h"
#include "primitives/transaction.h"
#include "qt/bitcoinunits.h"
#include "qt/guiutil.h"
#include "qt/kristatech/qtutils.h"
#include "rpc/server.h"
#include "utilmoneystr.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr int REQUIRED_COLLATERAL_CONFS = 15;
constexpr qint64 DEFAULT_PARTICIPANT_FEE_SAT = 10000;

QFont MonoFont()
{
    QFont f(QStringLiteral("Monospace"));
    f.setStyleHint(QFont::TypeWriter);
    return f;
}

QLineEdit* MakeMonoEdit(QWidget* parent, const QString& placeholder = QString(), bool readOnly = false)
{
    QLineEdit* edit = new QLineEdit(parent);
    edit->setFont(MonoFont());
    edit->setReadOnly(readOnly);
    if (!placeholder.isEmpty()) {
        edit->setPlaceholderText(placeholder);
    }
    edit->setProperty("smwInput", true);
    return edit;
}

QFrame* MakeCardFrame(QWidget* parent, QVBoxLayout*& bodyOut, const QString& titleText = QString())
{
    QFrame* card = new QFrame(parent);
    card->setProperty("smwCard", true);
    QVBoxLayout* lay = new QVBoxLayout(card);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(12);
    if (!titleText.isEmpty()) {
        QLabel* lbl = new QLabel(titleText, card);
        lbl->setProperty("smwCardTitle", true);
        lbl->setWordWrap(true);
        lay->addWidget(lbl);
    }
    bodyOut = lay;
    return card;
}

void StyleWizardTable(QTableWidget* tbl, int rowHeight = 44)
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

bool IsCompressedPubKeyHex(const QString& hexStr)
{
    const QString s = hexStr.trimmed().toLower();
    if (s.size() != 66 || (!s.startsWith(QStringLiteral("02")) && !s.startsWith(QStringLiteral("03")))) {
        return false;
    }
    for (QChar ch : s) {
        const bool ok = (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
                        (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'));
        if (!ok) return false;
    }
    return true;
}

bool IsHexFixedLen(const QString& hexStr, int exactChars)
{
    const QString s = hexStr.trimmed();
    if (s.size() != exactChars) return false;
    for (QChar ch : s) {
        const bool ok = (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
                        (ch >= QLatin1Char('a') && ch <= QLatin1Char('f')) ||
                        (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'));
        if (!ok) return false;
    }
    return true;
}

bool IsP2PKHDestination(const QString& addr)
{
    const CTxDestination dest = DecodeDestination(addr.trimmed().toStdString());
    return boost::get<CKeyID>(&dest) != nullptr;
}

bool IsP2PKHOrP2WPKHDestination(const QString& addr)
{
    const CTxDestination dest = DecodeDestination(addr.trimmed().toStdString());
    return boost::get<CKeyID>(&dest) != nullptr || boost::get<WitnessV0KeyHash>(&dest) != nullptr;
}

bool CsvLockIsTimeBased(quint32 csvLock)
{
    return (csvLock & CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG) != 0;
}

quint32 CsvLockRawUnits(quint32 csvLock)
{
    return csvLock & CTxIn::SEQUENCE_LOCKTIME_MASK;
}

double CsvBlocksToDays(quint32 csvLock)
{
    const quint32 units = CsvLockRawUnits(csvLock);
    if (CsvLockIsTimeBased(csvLock)) {
        return static_cast<double>(units) * 512.0 / 86400.0;
    }
    const qint64 spacing = std::max<qint64>(1, Params().GetConsensus().nTargetSpacing);
    return static_cast<double>(units) * static_cast<double>(spacing) / 86400.0;
}

QString FormatCsvLockSpec(quint32 csvLock)
{
    const quint32 units = CsvLockRawUnits(csvLock);
    return CsvLockIsTimeBased(csvLock)
        ? QObject::tr("%1 × 512s").arg(units)
        : QObject::tr("%1 blok").arg(units);
}

int FindVaultVoutInDecodedPsbt(const UniValue& decodedPsbt, const QString& taprootAddress)
{
    const UniValue& txObj = find_value(decodedPsbt, "tx");
    const UniValue& voutArr = txObj.isObject() ? find_value(txObj, "vout") : NullUniValue;
    if (!voutArr.isArray()) return -1;
    for (size_t i = 0; i < voutArr.size(); ++i) {
        const UniValue& spk = find_value(voutArr[i], "scriptPubKey");
        const UniValue& addrs = spk.isObject() ? find_value(spk, "addresses") : NullUniValue;
        if (addrs.isArray()) {
            for (size_t j = 0; j < addrs.size(); ++j) {
                if (addrs[j].isStr() && QString::fromStdString(addrs[j].get_str()) == taprootAddress) {
                    return static_cast<int>(i);
                }
            }
        }
        const UniValue& addrSingle = spk.isObject() ? find_value(spk, "address") : NullUniValue;
        if (addrSingle.isStr() && QString::fromStdString(addrSingle.get_str()) == taprootAddress) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool PromptPastePackageText(QWidget* parent, const QString& initialText, QString& outText)
{
    QPointer<QDialog> dlg(new QDialog(parent));
    dlg->setWindowTitle(QObject::tr("KTSM1 / KTSMOFFER1 Paketi Yapıştır"));
    dlg->setMinimumSize(560, 280);
    QVBoxLayout* lay = new QVBoxLayout(dlg);
    QLabel* lbl = new QLabel(
        QObject::tr("Koordinatör veya eş-sahiplerden gelen KTSM1: ya da açık teklif KTSMOFFER1: metnini aşağıya yapıştırın:"),
        dlg);
    lbl->setWordWrap(true);
    lay->addWidget(lbl);

    QPointer<QPlainTextEdit> edit(new QPlainTextEdit(dlg));
    edit->setFont(MonoFont());
    edit->setPlainText(initialText);
    lay->addWidget(edit, 1);

    QDialogButtonBox* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    btns->button(QDialogButtonBox::Ok)->setText(QObject::tr("Yükle ve Doğrula"));
    btns->button(QDialogButtonBox::Cancel)->setText(QObject::tr("İptal"));
    QObject::connect(btns, &QDialogButtonBox::accepted, dlg.data(), &QDialog::accept);
    QObject::connect(btns, &QDialogButtonBox::rejected, dlg.data(), &QDialog::reject);
    lay->addWidget(btns);

    const int res = dlg->exec();
    if (!dlg || res != QDialog::Accepted || !edit) {
        if (dlg) delete dlg;
        return false;
    }
    outText = edit->toPlainText().trimmed();
    delete dlg;
    return !outText.isEmpty();
}

} // namespace

SharedMNWizardDialog::SharedMNWizardDialog(WalletModel* walletModel, QWidget* parent)
    : FocusedDialog(parent),
      m_walletModel(walletModel),
      m_controller(new SharedMNController(walletModel, this)),
      m_colPollTimer(new QTimer(this))
{
    m_session.version = SharedMNSession::SESSION_VERSION;
    m_session.network = SharedMNSession::activeChainNetworkId();
    m_session.sessionId = SharedMNSession::generateNewSessionId();
    m_session.role = SharedMNRole::Coordinator;
    m_session.stage = SharedMNStage::Setup;
    m_session.collateralSat = resolveActiveChainCollateralSat();
    m_session.totalSlots = 5;
    m_session.adminM = 3;
    m_session.csvLock = 43200;
    m_session.refundFeeSat = 100000;
    m_session.slotSharesBps = {2000, 2000, 2000, 2000, 2000};
    m_session.createdTime = QDateTime::currentSecsSinceEpoch();
    m_session.updatedTime = m_session.createdTime;

    buildUi();
    applyModernTheme(isLightTheme());
    reloadSavedSessionsCombo();
    syncAllViewsFromSession();
    navigateToStep(0);

    connect(m_colPollTimer, &QTimer::timeout, this, &SharedMNWizardDialog::onCheckCollateralConfsClicked);
}

SharedMNWizardDialog::~SharedMNWizardDialog()
{
    releaseMuSig2Unlock();
}

qint64 SharedMNWizardDialog::resolveActiveChainCollateralSat() const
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

void SharedMNWizardDialog::releaseMuSig2Unlock()
{
    m_musig2UnlockCtx.reset();
}

bool SharedMNWizardDialog::confirmAbandonActiveNonce()
{
    if (m_session.activeNonceHandle.trimmed().isEmpty()) {
        return true;
    }
    return showThemedConfirm(
        this,
        tr("Aktif MuSig2 Oturumunu Kapat?"),
        tr("Bellekte (RAM) bekleyen bir MuSig2 tek kullanımlık nonce oturumu var.\n\n"
           "Pencereyi kapatırsanız bu nonce silinecek ve diğer eş-sahiplerin de Tur 1'i yeniden başlatması gerekecektir. Yine de kapatılsın mı?"),
        tr("Kapat ve Nonce'u Sil"),
        tr("İptal"),
        /*isDanger=*/true);
}

void SharedMNWizardDialog::showEvent(QShowEvent* event)
{
    FocusedDialog::showEvent(event);
    applyModernTheme(isLightTheme());
}

void SharedMNWizardDialog::closeEvent(QCloseEvent* event)
{
    if (!confirmAbandonActiveNonce()) {
        event->ignore();
        return;
    }
    if (m_colPollTimer) m_colPollTimer->stop();
    m_session.activeNonceHandle.clear();
    m_session.activeNonceContext.clear();
    releaseMuSig2Unlock();
    FocusedDialog::closeEvent(event);
}

void SharedMNWizardDialog::reject()
{
    if (!confirmAbandonActiveNonce()) {
        return;
    }
    if (m_colPollTimer) m_colPollTimer->stop();
    m_session.activeNonceHandle.clear();
    m_session.activeNonceContext.clear();
    releaseMuSig2Unlock();
    FocusedDialog::reject();
}

void SharedMNWizardDialog::buildUi()
{
    setWindowTitle(tr("Paylaşımlı Masternode Sihirbazı (KTIP-0013)"));
    setMinimumSize(920, 680);
    resize(1140, 840);

    QVBoxLayout* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    m_rootFrame = new QFrame(this);
    m_rootFrame->setObjectName(QStringLiteral("smwRootFrame"));
    outer->addWidget(m_rootFrame);

    QVBoxLayout* rootLay = new QVBoxLayout(m_rootFrame);
    rootLay->setContentsMargins(20, 16, 20, 16);
    rootLay->setSpacing(12);

    rootLay->addWidget(buildHeaderBar(m_rootFrame));

    // Dynamic guided coach bar ("Şu An Yapmanız Gereken")
    m_coachCard = new QFrame(m_rootFrame);
    m_coachCard->setObjectName(QStringLiteral("smwCoachCard"));
    m_coachCard->setProperty("smwCoach", true);
    QHBoxLayout* coachLay = new QHBoxLayout(m_coachCard);
    coachLay->setContentsMargins(14, 10, 14, 10);
    coachLay->setSpacing(12);

    QVBoxLayout* coachTextLay = new QVBoxLayout();
    coachTextLay->setSpacing(2);
    m_lblCoachTitle = new QLabel(tr("Şu An Yapmanız Gereken"), m_coachCard);
    m_lblCoachTitle->setProperty("smwCoachTitle", true);
    m_lblCoachText = new QLabel(m_coachCard);
    m_lblCoachText->setObjectName(QStringLiteral("lblSmwCoachText"));
    m_lblCoachText->setTextFormat(Qt::PlainText);
    m_lblCoachText->setWordWrap(true);
    coachTextLay->addWidget(m_lblCoachTitle);
    coachTextLay->addWidget(m_lblCoachText);
    coachLay->addLayout(coachTextLay, 1);

    m_btnCoachPaste = new QPushButton(tr("Kod Yapıştır"), m_coachCard);
    m_btnCoachPaste->setObjectName(QStringLiteral("btnSmwCoachPaste"));
    m_btnCoachPaste->setProperty("smwSecondary", true);
    m_btnCoachPaste->setMinimumHeight(32);
    m_btnCoachPaste->setToolTip(tr("Ortaklardan gelen KTSM1 veya KTSMOFFER1 davet kodunu yapıştırın"));
    connect(m_btnCoachPaste, &QPushButton::clicked, this, &SharedMNWizardDialog::onPastePackageClicked);

    m_btnCoachCopy = new QPushButton(tr("Kodu Kopyala"), m_coachCard);
    m_btnCoachCopy->setObjectName(QStringLiteral("btnSmwCoachCopy"));
    m_btnCoachCopy->setProperty("smwPrimary", true);
    m_btnCoachCopy->setMinimumHeight(32);
    m_btnCoachCopy->setToolTip(tr("Güncel oturum durum kodunu (KTSM1) kopyalayıp ortaklarınıza gönderin"));
    connect(m_btnCoachCopy, &QPushButton::clicked, this, &SharedMNWizardDialog::onCopyPackageClicked);

    coachLay->addWidget(m_btnCoachPaste);
    coachLay->addWidget(m_btnCoachCopy);
    rootLay->addWidget(m_coachCard);

    // Inline feedback banner
    m_lblBanner = new QLabel(m_rootFrame);
    m_lblBanner->setObjectName(QStringLiteral("lblSmwBanner"));
    m_lblBanner->setTextFormat(Qt::PlainText);
    m_lblBanner->setWordWrap(true);
    m_lblBanner->setVisible(false);
    rootLay->addWidget(m_lblBanner);

    // Step pages inside scroll areas so smaller screens remain usable
    m_stack = new QStackedWidget(m_rootFrame);
    auto wrapScroll = [this](QWidget* page) -> QScrollArea* {
        QScrollArea* sa = new QScrollArea(m_stack);
        sa->setWidgetResizable(true);
        sa->setFrameShape(QFrame::NoFrame);
        sa->setWidget(page);
        return sa;
    };
    m_stack->addWidget(wrapScroll(buildStep0Page(m_stack)));
    m_stack->addWidget(wrapScroll(buildStep1Page(m_stack)));
    m_stack->addWidget(wrapScroll(buildStep2Page(m_stack)));
    m_stack->addWidget(wrapScroll(buildStep3Page(m_stack)));
    m_stack->addWidget(wrapScroll(buildStep4Page(m_stack)));
    rootLay->addWidget(m_stack, 1);

    // Bottom navigation bar
    QHBoxLayout* footerLay = new QHBoxLayout();
    footerLay->setSpacing(10);

    m_btnClose = new QPushButton(tr("Kapat"), m_rootFrame);
    m_btnClose->setObjectName(QStringLiteral("btnSmwClose"));
    m_btnClose->setProperty("smwSecondary", true);
    m_btnClose->setMinimumHeight(38);
    m_btnClose->setMinimumWidth(100);
    connect(m_btnClose, &QPushButton::clicked, this, &SharedMNWizardDialog::reject);

    m_btnBack = new QPushButton(tr("← Geri"), m_rootFrame);
    m_btnBack->setObjectName(QStringLiteral("btnSmwBack"));
    m_btnBack->setProperty("smwSecondary", true);
    m_btnBack->setMinimumHeight(38);
    m_btnBack->setMinimumWidth(100);
    connect(m_btnBack, &QPushButton::clicked, this, &SharedMNWizardDialog::onBackClicked);

    m_btnNext = new QPushButton(tr("İleri →"), m_rootFrame);
    m_btnNext->setObjectName(QStringLiteral("btnSmwNext"));
    m_btnNext->setProperty("smwPrimary", true);
    m_btnNext->setMinimumHeight(38);
    m_btnNext->setMinimumWidth(100);
    connect(m_btnNext, &QPushButton::clicked, this, &SharedMNWizardDialog::onNextClicked);

    footerLay->addWidget(m_btnClose);
    footerLay->addStretch(1);
    footerLay->addWidget(m_btnBack);
    footerLay->addWidget(m_btnNext);
    rootLay->addLayout(footerLay);

    for (QPushButton* btn : findChildren<QPushButton*>()) {
        btn->setCursor(Qt::PointingHandCursor);
    }
}

QWidget* SharedMNWizardDialog::buildHeaderBar(QWidget* parent)
{
    QFrame* hdr = new QFrame(parent);
    hdr->setProperty("smwCard", true);
    QVBoxLayout* lay = new QVBoxLayout(hdr);
    lay->setContentsMargins(18, 14, 18, 14);
    lay->setSpacing(10);

    // Row 1: Title + Meta pills
    QHBoxLayout* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);

    m_lblTitle = new QLabel(tr("Paylaşımlı Masternode Sihirbazı"), hdr);
    m_lblTitle->setProperty("smwTitle", true);
    titleRow->addWidget(m_lblTitle);
    titleRow->addStretch(1);

    m_lblSessionPill = new QLabel(hdr);
    m_lblSessionPill->setTextFormat(Qt::PlainText);
    m_lblSessionPill->setProperty("smwPill", true);
    m_lblRolePill = new QLabel(hdr);
    m_lblRolePill->setTextFormat(Qt::PlainText);
    m_lblRolePill->setProperty("smwPill", true);
    m_lblNetPill = new QLabel(hdr);
    m_lblNetPill->setTextFormat(Qt::PlainText);
    m_lblNetPill->setProperty("smwPill", true);
    titleRow->addWidget(m_lblSessionPill);
    titleRow->addWidget(m_lblRolePill);
    titleRow->addWidget(m_lblNetPill);
    lay->addLayout(titleRow);

    // Row 2: Package share/import + quick guide action bar
    QHBoxLayout* pkgRow = new QHBoxLayout();
    pkgRow->setSpacing(8);

    m_btnPastePkg = new QPushButton(tr("Davet / Güncelleme Yapıştır"), hdr);
    m_btnPastePkg->setProperty("smwSecondary", true);
    m_btnPastePkg->setMinimumHeight(32);
    m_btnPastePkg->setToolTip(tr("Ortaklardan gelen KTSM1 oturum paketini veya KTSMOFFER1 açık teklif kodunu yapıştırın"));
    m_btnLoadFile = new QPushButton(tr("Dosyadan Aç"), hdr);
    m_btnLoadFile->setProperty("smwSecondary", true);
    m_btnLoadFile->setMinimumHeight(32);
    m_btnLoadFile->setToolTip(tr(".ktsm uzantılı paylaşımlı oturum veya teklif dosyası açın"));
    m_btnCopyPkg = new QPushButton(tr("Durum Kodu Kopyala"), hdr);
    m_btnCopyPkg->setProperty("smwSecondary", true);
    m_btnCopyPkg->setMinimumHeight(32);
    m_btnCopyPkg->setToolTip(tr("Güncel KTSM1 paketini panoya kopyalayın (güvenlik gereği 60 sn içinde otomatik temizlenir)"));
    m_btnSaveFile = new QPushButton(tr("Dosyaya Kaydet"), hdr);
    m_btnSaveFile->setProperty("smwSecondary", true);
    m_btnSaveFile->setMinimumHeight(32);
    m_btnSaveFile->setToolTip(tr("Güncel oturum paketini .ktsm dosyası olarak diske kaydedin"));
    m_btnQuickGuide = new QPushButton(tr("? Hızlı Rehber"), hdr);
    m_btnQuickGuide->setObjectName(QStringLiteral("btnSmwQuickGuide"));
    m_btnQuickGuide->setProperty("smwSecondary", true);
    m_btnQuickGuide->setMinimumHeight(32);
    m_btnQuickGuide->setToolTip(tr("Paylaşımlı Masternode nasıl kurulur? Adım adım özet rehberi aç"));

    connect(m_btnPastePkg, &QPushButton::clicked, this, &SharedMNWizardDialog::onPastePackageClicked);
    connect(m_btnLoadFile, &QPushButton::clicked, this, &SharedMNWizardDialog::onLoadFileClicked);
    connect(m_btnCopyPkg, &QPushButton::clicked, this, &SharedMNWizardDialog::onCopyPackageClicked);
    connect(m_btnSaveFile, &QPushButton::clicked, this, &SharedMNWizardDialog::onSaveFileClicked);
    connect(m_btnQuickGuide, &QPushButton::clicked, this, &SharedMNWizardDialog::onQuickGuideClicked);

    pkgRow->addWidget(m_btnPastePkg);
    pkgRow->addWidget(m_btnLoadFile);
    pkgRow->addWidget(m_btnCopyPkg);
    pkgRow->addWidget(m_btnSaveFile);
    pkgRow->addStretch(1);
    pkgRow->addWidget(m_btnQuickGuide);
    lay->addLayout(pkgRow);

    // Row 3: 5-step stepper pills
    QHBoxLayout* stepRow = new QHBoxLayout();
    stepRow->setSpacing(8);
    const QStringList stepTitles = {
        tr("1. Kurulum && Katılımcılar"),
        tr("2. Taproot Kasa"),
        tr("3. PSBT Fonlama"),
        tr("4. Kayıt && Operatör"),
        tr("5. Ortak / CTV Çıkış"),
    };
    for (int i = 0; i < stepTitles.size(); ++i) {
        QPushButton* btn = new QPushButton(stepTitles[i], hdr);
        btn->setProperty("smwStepBtn", true);
        btn->setCheckable(true);
        btn->setMinimumHeight(36);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { onStepPillClicked(i); });
        m_stepButtons.append(btn);
        stepRow->addWidget(btn, 1);
    }
    lay->addLayout(stepRow);
    return hdr;
}

QWidget* SharedMNWizardDialog::buildStep0Page(QWidget* parent)
{
    QWidget* page = new QWidget(parent);
    QVBoxLayout* lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 12, 14);
    lay->setSpacing(14);

    // Card 1: Session & Role
    QVBoxLayout* sessLay = nullptr;
    QFrame* sessCard = MakeCardFrame(page, sessLay, tr("Oturum ve Rol Seçimi"));

    QHBoxLayout* roleRow = new QHBoxLayout();
    roleRow->setSpacing(10);
    roleRow->addWidget(new QLabel(tr("Ne Yapmak İstiyorsunuz?"), sessCard));
    m_btnRoleCoord = new QPushButton(tr("Yeni Ortak MN Başlat (Koordinatör)"), sessCard);
    m_btnRoleCoord->setCheckable(true);
    m_btnRoleCoord->setMinimumHeight(38);
    m_btnRoleCoord->setProperty("smwStepBtn", true);
    m_btnRoleCoord->setToolTip(tr("Ortaklık kurallarını siz belirlersiniz, katılımcı kodlarını toplar ve adımları birleştirirsiniz"));
    m_btnRoleCoOwner = new QPushButton(tr("Davete Katıl (Eş-Sahip)"), sessCard);
    m_btnRoleCoOwner->setCheckable(true);
    m_btnRoleCoOwner->setMinimumHeight(38);
    m_btnRoleCoOwner->setProperty("smwStepBtn", true);
    m_btnRoleCoOwner->setToolTip(tr("Koordinatörden gelen KTSM1 davet kodunu veya açık teklifi bağımsız doğrulayarak katılırsınız"));
    connect(m_btnRoleCoord, &QPushButton::clicked, this, [this]() { onRoleChanged(true); });
    connect(m_btnRoleCoOwner, &QPushButton::clicked, this, [this]() { onRoleChanged(false); });
    roleRow->addWidget(m_btnRoleCoord, 1);
    roleRow->addWidget(m_btnRoleCoOwner, 1);
    sessLay->addLayout(roleRow);

    QHBoxLayout* savedRow = new QHBoxLayout();
    savedRow->setSpacing(10);
    savedRow->addWidget(new QLabel(tr("Kayıtlı Oturumlar:"), sessCard));
    m_comboSavedSessions = new QComboBox(sessCard);
    m_comboSavedSessions->setObjectName(QStringLiteral("savedSessionsCombo"));
    m_comboSavedSessions->setMinimumWidth(260);
    connect(m_comboSavedSessions, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &SharedMNWizardDialog::onSavedSessionSelected);
    connect(m_comboSavedSessions, qOverload<int>(&QComboBox::activated),
            this, &SharedMNWizardDialog::onSavedSessionSelected);
    m_btnNewSession = new QPushButton(tr("Yeni Oturum"), sessCard);
    m_btnNewSession->setProperty("smwSecondary", true);
    connect(m_btnNewSession, &QPushButton::clicked, this, &SharedMNWizardDialog::onNewSessionClicked);
    m_btnDeleteSession = new QPushButton(tr("Sil"), sessCard);
    m_btnDeleteSession->setObjectName(QStringLiteral("deleteSessionButton"));
    m_btnDeleteSession->setProperty("smwSecondary", true);
    connect(m_btnDeleteSession, &QPushButton::clicked, this, &SharedMNWizardDialog::onDeleteSessionClicked);
    savedRow->addWidget(m_comboSavedSessions, 1);
    savedRow->addWidget(m_btnNewSession);
    savedRow->addWidget(m_btnDeleteSession);
    sessLay->addLayout(savedRow);
    lay->addWidget(sessCard);

    // Card 2: Local Identity
    QVBoxLayout* idLay = nullptr;
    QFrame* idCard = MakeCardFrame(page, idLay, tr("1. Kimliğim (Tek Tıkla Üret)"));
    QGridLayout* idGrid = new QGridLayout();
    idGrid->setHorizontalSpacing(14);
    idGrid->setVerticalSpacing(10);
    idGrid->setColumnStretch(1, 1);
    idGrid->addWidget(new QLabel(tr("Genel Anahtarım:"), idCard), 0, 0);
    m_editMyPubKey = MakeMonoEdit(idCard, tr("02... / 03... (Kimliğim Oluştur ile otomatik üretilir)"), true);
    idGrid->addWidget(m_editMyPubKey, 0, 1);
    idGrid->addWidget(new QLabel(tr("Ödül Adresim:"), idCard), 1, 0);
    m_editMyPayoutAddr = MakeMonoEdit(idCard, tr("Ödül ve acil iade adresiniz (bech32)"), true);
    idGrid->addWidget(m_editMyPayoutAddr, 1, 1);
    m_btnGenIdentity = new QPushButton(tr("Kimliğim Oluştur"), idCard);
    m_btnGenIdentity->setProperty("smwPrimary", true);
    m_btnGenIdentity->setMinimumHeight(40);
    m_btnGenIdentity->setToolTip(tr("Bu cüzdan içinde yeni bech32 ödül adresi ve 33-byte sıkıştırılmış genel anahtar (pubkey) üretir"));
    connect(m_btnGenIdentity, &QPushButton::clicked, this, &SharedMNWizardDialog::onGenerateIdentityClicked);
    idGrid->addWidget(m_btnGenIdentity, 0, 2, 2, 1);
    idLay->addLayout(idGrid);
    lay->addWidget(idCard);

    // Card 3a: Coordinator Vault Parameters + Presets + Collapsible Advanced Settings
    QVBoxLayout* paramLay = nullptr;
    m_paramCard = MakeCardFrame(page, paramLay, tr("2. Ortaklık Planı ve Güvenlik Kuralları"));
    m_paramCard->setObjectName(QStringLiteral("smwParamCard"));
    QHBoxLayout* presetRow = new QHBoxLayout();
    presetRow->setSpacing(8);
    presetRow->addWidget(new QLabel(tr("Hızlı Şablonlar:"), m_paramCard));
    auto addPresetBtn = [this, presetRow](const QString& label, int n) {
        QPushButton* pb = new QPushButton(label, m_paramCard);
        pb->setProperty("smwPreset", true);
        pb->setProperty("smwPresetSlots", n);
        pb->setCheckable(true);
        pb->setCursor(Qt::PointingHandCursor);
        pb->setToolTip(tr("Bu pay şablonunu uygula"));
        connect(pb, &QPushButton::clicked, this, [this, n]() { onPresetSharesClicked(n); });
        m_presetButtons.append(pb);
        presetRow->addWidget(pb);
    };
    addPresetBtn(tr("5 Ortak × %20"), 5);
    addPresetBtn(tr("4 Ortak × %25"), 4);
    addPresetBtn(tr("3 Ortak (%34/%33/%33)"), 3);
    addPresetBtn(tr("2 Ortak × %50"), 2);
    presetRow->addStretch(1);
    paramLay->addLayout(presetRow);

    m_lblParamPlanSummary = new QLabel(m_paramCard);
    m_lblParamPlanSummary->setTextFormat(Qt::PlainText);
    m_lblParamPlanSummary->setWordWrap(true);
    m_lblParamPlanSummary->setProperty("smwBold", true);
    paramLay->addWidget(m_lblParamPlanSummary);

    m_btnAdvParamsToggle = new QPushButton(tr("▸ Gelişmiş Ayarlar (Süre / Yönetici Eşiği / Ücret)"), m_paramCard);
    m_btnAdvParamsToggle->setObjectName(QStringLiteral("btnSmwAdvParamsToggle"));
    m_btnAdvParamsToggle->setProperty("smwToggle", true);
    m_btnAdvParamsToggle->setCheckable(true);
    m_btnAdvParamsToggle->setChecked(false);
    paramLay->addWidget(m_btnAdvParamsToggle, 0, Qt::AlignLeft);

    m_advParamsWrap = new QWidget(m_paramCard);
    m_advParamsWrap->setObjectName(QStringLiteral("smwAdvParamsWrap"));
    m_advParamsWrap->setVisible(false);
    QGridLayout* pGrid = new QGridLayout(m_advParamsWrap);
    pGrid->setContentsMargins(0, 4, 0, 0);
    pGrid->setHorizontalSpacing(14);
    pGrid->setVerticalSpacing(10);
    pGrid->setColumnStretch(1, 1);
    pGrid->setColumnStretch(3, 1);
    m_spinSlots = new QSpinBox(m_advParamsWrap);
    m_spinSlots->setRange(2, 5);
    m_spinSlots->setMinimumWidth(140);
    m_spinAdminM = new QSpinBox(m_advParamsWrap);
    m_spinAdminM->setRange(1, 5);
    m_spinAdminM->setMinimumWidth(140);
    m_spinAdminM->setToolTip(tr("Operatör/VPS değişimi için gereken yönetici imza sayısı (M-of-N)"));
    m_spinCsvLock = new QSpinBox(m_advParamsWrap);
    m_spinCsvLock->setRange(1, 65535);
    m_spinCsvLock->setMinimumWidth(140);
    m_spinCsvLock->setToolTip(tr("Ortaklardan biri kaybolduğunda tek taraflı CTV iadesi için beklenen blok süresi"));
    m_lblCsvDaysHint = new QLabel(m_advParamsWrap);
    m_spinRefundFeeSat = new QSpinBox(m_advParamsWrap);
    m_spinRefundFeeSat->setRange(1000, 10000000);
    m_spinRefundFeeSat->setSingleStep(10000);
    m_spinRefundFeeSat->setMinimumWidth(140);
    m_spinRefundFeeSat->setToolTip(tr("Acil CTV çıkış işleminde ayrılacak sabit madenci ücreti (satoshi)"));
    m_lblCollateralAmount = new QLabel(m_advParamsWrap);
    m_lblCollateralAmount->setProperty("smwBold", true);

    pGrid->addWidget(new QLabel(tr("Ortak Sayısı (2..5):"), m_advParamsWrap), 0, 0);
    pGrid->addWidget(m_spinSlots, 0, 1);
    pGrid->addWidget(new QLabel(tr("Yönetici Eşiği (M-of-N):"), m_advParamsWrap), 0, 2);
    pGrid->addWidget(m_spinAdminM, 0, 3);
    pGrid->addWidget(new QLabel(tr("Acil Çıkış Süresi (CSV blok):"), m_advParamsWrap), 1, 0);
    pGrid->addWidget(m_spinCsvLock, 1, 1);
    pGrid->addWidget(m_lblCsvDaysHint, 1, 2, 1, 2);
    pGrid->addWidget(new QLabel(tr("Teminat:"), m_advParamsWrap), 2, 0);
    pGrid->addWidget(m_lblCollateralAmount, 2, 1);
    pGrid->addWidget(new QLabel(tr("Çıkış İşlem Ücreti (sat):"), m_advParamsWrap), 2, 2);
    pGrid->addWidget(m_spinRefundFeeSat, 2, 3);
    paramLay->addWidget(m_advParamsWrap);

    connect(m_btnAdvParamsToggle, &QPushButton::toggled, this, [this](bool checked) {
        if (m_advParamsWrap) m_advParamsWrap->setVisible(checked);
        if (m_btnAdvParamsToggle) {
            m_btnAdvParamsToggle->setText(checked
                ? tr("▾ Gelişmiş Ayarlar (Süre / Yönetici Eşiği / Ücret)")
                : tr("▸ Gelişmiş Ayarlar (Süre / Yönetici Eşiği / Ücret)"));
        }
    });
    connect(m_spinSlots, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNWizardDialog::onVaultParamChanged);
    connect(m_spinAdminM, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNWizardDialog::onVaultParamChanged);
    connect(m_spinCsvLock, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNWizardDialog::onVaultParamChanged);
    connect(m_spinRefundFeeSat, qOverload<int>(&QSpinBox::valueChanged), this, &SharedMNWizardDialog::onVaultParamChanged);
    lay->addWidget(m_paramCard);

    // Card 3b: Co-Owner Read-Only Rules Summary (visible when CoOwner)
    QVBoxLayout* coRulesLay = nullptr;
    m_coOwnerRulesCard = MakeCardFrame(page, coRulesLay, tr("2. Koordinatörün Belirlediği Ortaklık Kuralları (Salt Okunur)"));
    m_coOwnerRulesCard->setObjectName(QStringLiteral("smwCoOwnerRulesCard"));
    m_lblCoOwnerRulesSummary = new QLabel(m_coOwnerRulesCard);
    m_lblCoOwnerRulesSummary->setObjectName(QStringLiteral("lblSmwCoOwnerRulesSummary"));
    m_lblCoOwnerRulesSummary->setTextFormat(Qt::PlainText);
    m_lblCoOwnerRulesSummary->setWordWrap(true);
    coRulesLay->addWidget(m_lblCoOwnerRulesSummary);
    m_coOwnerRulesCard->setVisible(false);
    lay->addWidget(m_coOwnerRulesCard);

    // Card 4: Participants table + collapsible manual add
    QVBoxLayout* partLay = nullptr;
    QFrame* partCard = MakeCardFrame(page, partLay, tr("3. Katılımcılar ve Pay Dağılımı (Toplam %100, En Az %20)"));
    m_tblParticipants = new QTableWidget(0, 6, partCard);
    m_tblParticipants->setHorizontalHeaderLabels({tr("#"), tr("PubKey"), tr("Ödül Adresi"), tr("Pay (%)"), tr("Etiket"), tr("İşlem")});
    StyleWizardTable(m_tblParticipants, 40);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tblParticipants->setColumnWidth(0, 38);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblParticipants->setColumnWidth(3, 114);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Interactive);
    m_tblParticipants->setColumnWidth(4, 115);
    m_tblParticipants->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_tblParticipants->setColumnWidth(5, 114);
    m_tblParticipants->setMinimumHeight(185);
    partLay->addWidget(m_tblParticipants);

    m_btnManualAddToggle = new QPushButton(tr("▸ Manuel Ortak Ekle (İsteğe Bağlı)"), partCard);
    m_btnManualAddToggle->setObjectName(QStringLiteral("btnSmwManualAddToggle"));
    m_btnManualAddToggle->setProperty("smwToggle", true);
    m_btnManualAddToggle->setCheckable(true);
    m_btnManualAddToggle->setChecked(false);
    m_btnManualAddToggle->setToolTip(tr("Normalde ortakların KTSM1 kodunu yapıştırmanız yeterlidir; el ile pubkey girmek için açın"));
    partLay->addWidget(m_btnManualAddToggle, 0, Qt::AlignLeft);

    m_addParticipantWrap = new QWidget(partCard);
    m_addParticipantWrap->setObjectName(QStringLiteral("smwManualAddWrap"));
    m_addParticipantWrap->setVisible(false);
    QHBoxLayout* addRow = new QHBoxLayout(m_addParticipantWrap);
    addRow->setContentsMargins(0, 0, 0, 0);
    addRow->setSpacing(8);
    m_editNewPartPubKey = MakeMonoEdit(m_addParticipantWrap, tr("Katılımcı 33B hex pubkey (02/03...)"));
    m_editNewPartPayout = MakeMonoEdit(m_addParticipantWrap, tr("Ödül adresi (bech32)"));
    m_spinNewPartPct = new QDoubleSpinBox(m_addParticipantWrap);
    m_spinNewPartPct->setRange(20.0, 100.0);
    m_spinNewPartPct->setDecimals(2);
    m_spinNewPartPct->setSingleStep(5.0);
    m_spinNewPartPct->setValue(20.0);
    m_spinNewPartPct->setSuffix(QStringLiteral(" %"));
    m_spinNewPartPct->setMinimumWidth(115);
    m_editNewPartLabel = new QLineEdit(m_addParticipantWrap);
    m_editNewPartLabel->setPlaceholderText(tr("Etiket (opsiyonel)"));
    m_editNewPartLabel->setMaximumWidth(140);
    m_btnAddParticipant = new QPushButton(tr("Ekle"), m_addParticipantWrap);
    m_btnAddParticipant->setProperty("smwSecondary", true);
    connect(m_btnAddParticipant, &QPushButton::clicked, this, &SharedMNWizardDialog::onAddParticipantClicked);
    addRow->addWidget(m_editNewPartPubKey, 2);
    addRow->addWidget(m_editNewPartPayout, 2);
    addRow->addWidget(m_spinNewPartPct);
    addRow->addWidget(m_editNewPartLabel);
    addRow->addWidget(m_btnAddParticipant);
    partLay->addWidget(m_addParticipantWrap);

    connect(m_btnManualAddToggle, &QPushButton::toggled, this, [this](bool checked) {
        const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
        if (m_addParticipantWrap) m_addParticipantWrap->setVisible(isCoord && checked);
        if (m_btnManualAddToggle) {
            m_btnManualAddToggle->setText(checked
                ? tr("▾ Manuel Ortak Ekle (İsteğe Bağlı)")
                : tr("▸ Manuel Ortak Ekle (İsteğe Bağlı)"));
        }
    });

    m_lblShareSumStatus = new QLabel(partCard);
    m_lblShareSumStatus->setTextFormat(Qt::PlainText);
    partLay->addWidget(m_lblShareSumStatus);
    lay->addWidget(partCard);

    // Card 5: Optional Coordinator Open Offer Publishing (collapsed until checked)
    m_grpPublishOffer = new QGroupBox(tr("4. İsteğe Bağlı: Açık Teklif Olarak Ağa Yayınla (Ortak Bul)"), page);
    m_grpPublishOffer->setCheckable(true);
    m_grpPublishOffer->setChecked(false);
    m_grpPublishOffer->setToolTip(tr("Katılımcıları tanıdığınız arkadaşlardan toplamak yerine P2P ağa açık teklif (KTSMOFFER1) yayınlayın"));
    QVBoxLayout* grpOuterLay = new QVBoxLayout(m_grpPublishOffer);
    grpOuterLay->setContentsMargins(16, 18, 16, 16);
    grpOuterLay->setSpacing(0);

    m_offerBodyWrap = new QWidget(m_grpPublishOffer);
    m_offerBodyWrap->setObjectName(QStringLiteral("smwOfferBodyWrap"));
    m_offerBodyWrap->setVisible(false);
    QGridLayout* offerGrid = new QGridLayout(m_offerBodyWrap);
    offerGrid->setContentsMargins(0, 0, 0, 0);
    offerGrid->setHorizontalSpacing(14);
    offerGrid->setVerticalSpacing(10);
    offerGrid->setColumnStretch(1, 1);

    m_comboOfferUtxos = new QComboBox(m_offerBodyWrap);
    m_btnRefreshOfferUtxos = new QPushButton(tr("Uygun UTXO'ları Yenile (≥15 onay)"), m_offerBodyWrap);
    m_btnRefreshOfferUtxos->setProperty("smwSecondary", true);
    connect(m_btnRefreshOfferUtxos, &QPushButton::clicked, this, &SharedMNWizardDialog::onRefreshOfferUtxosClicked);

    m_editOfferContact = new QLineEdit(m_offerBodyWrap);
    m_editOfferContact->setMaxLength(64);
    m_editOfferContact->setPlaceholderText(tr("Düz metin iletişim notu (ör. Matrix @alice:..., Telegram @...) — maks 64 karakter"));

    m_spinOfferLifetimeHours = new QSpinBox(m_offerBodyWrap);
    m_spinOfferLifetimeHours->setRange(1, 24);
    m_spinOfferLifetimeHours->setValue(24);
    m_spinOfferLifetimeHours->setSuffix(tr(" saat"));
    m_spinOfferLifetimeHours->setMinimumWidth(135);

    m_spinOfferOpenSlots = new QSpinBox(m_offerBodyWrap);
    m_spinOfferOpenSlots->setRange(1, 4);
    m_spinOfferOpenSlots->setValue(4);
    m_spinOfferOpenSlots->setMinimumWidth(90);

    m_btnPublishOffer = new QPushButton(tr("Teklifi İmzala && Ağa Yayınla"), m_offerBodyWrap);
    m_btnPublishOffer->setProperty("smwPrimary", true);
    m_btnPublishOffer->setToolTip(tr("Açık teklifi fon kanıtıyla imzalayıp P2P ağına (shmnoffer) yayınlar"));
    connect(m_btnPublishOffer, &QPushButton::clicked, this, &SharedMNWizardDialog::onPublishOfferClicked);

    m_editOfferPackageOut = MakeMonoEdit(m_offerBodyWrap, tr("Yayınlandığında KTSMOFFER1:... paketi burada görünür"), true);
    m_btnCopyOfferPkg = new QPushButton(tr("Kopyala"), m_offerBodyWrap);
    m_btnCopyOfferPkg->setProperty("smwSecondary", true);
    connect(m_btnCopyOfferPkg, &QPushButton::clicked, this, [this]() {
        if (!m_session.offerPackage.isEmpty()) {
            GUIUtil::setSensitiveClipboard(m_session.offerPackage);
            setBanner(tr("KTSMOFFER1 teklif paketi panoya kopyalandı (60 sn içinde otomatik temizlenir)."), BannerTone::Success);
        }
    });
    m_btnSaveOfferFile = new QPushButton(tr(".ktsm Kaydet"), m_offerBodyWrap);
    m_btnSaveOfferFile->setProperty("smwSecondary", true);
    connect(m_btnSaveOfferFile, &QPushButton::clicked, this, [this]() {
        if (m_session.offerPackage.isEmpty()) return;
        const QString path = QFileDialog::getSaveFileName(this, tr("Teklif Dosyasını Kaydet"),
            QStringLiteral("offer_%1.ktsm").arg(m_session.offerId.left(8)), tr("KristaTech Shared MN (*.ktsm)"));
        if (path.isEmpty()) return;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(m_session.offerPackage.toUtf8());
            setBanner(tr("Açık teklif dosyası kaydedildi."), BannerTone::Success);
        }
    });

    m_chkOfferFilled = new QCheckBox(tr("Katılımcılar tamamlandı (teklifi dolu işaretle)"), m_offerBodyWrap);
    connect(m_chkOfferFilled, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_syncingUi) return;
        m_session.offerFilled = checked;
        persistSession();
    });

    offerGrid->addWidget(new QLabel(tr("Fon Kanıtı UTXO (P2PKH/P2WPKH):"), m_offerBodyWrap), 0, 0);
    offerGrid->addWidget(m_comboOfferUtxos, 0, 1);
    offerGrid->addWidget(m_btnRefreshOfferUtxos, 0, 2);
    offerGrid->addWidget(new QLabel(tr("İletişim Notu:"), m_offerBodyWrap), 1, 0);
    offerGrid->addWidget(m_editOfferContact, 1, 1, 1, 2);
    offerGrid->addWidget(new QLabel(tr("Açık Slot Sayısı / Süre:"), m_offerBodyWrap), 2, 0);
    QHBoxLayout* offerOptsRow = new QHBoxLayout();
    offerOptsRow->setSpacing(10);
    offerOptsRow->addWidget(m_spinOfferOpenSlots);
    offerOptsRow->addWidget(m_spinOfferLifetimeHours);
    offerOptsRow->addWidget(m_btnPublishOffer, 1);
    offerGrid->addLayout(offerOptsRow, 2, 1, 1, 2);
    offerGrid->addWidget(new QLabel(tr("Teklif Paketi (KTSMOFFER1):"), m_offerBodyWrap), 3, 0);
    offerGrid->addWidget(m_editOfferPackageOut, 3, 1);
    QHBoxLayout* offerCopyRow = new QHBoxLayout();
    offerCopyRow->setSpacing(8);
    offerCopyRow->addWidget(m_btnCopyOfferPkg);
    offerCopyRow->addWidget(m_btnSaveOfferFile);
    offerGrid->addLayout(offerCopyRow, 3, 2);
    offerGrid->addWidget(m_chkOfferFilled, 4, 0, 1, 3);
    grpOuterLay->addWidget(m_offerBodyWrap);
    connect(m_grpPublishOffer, &QGroupBox::toggled, this, [this](bool checked) {
        if (m_offerBodyWrap) m_offerBodyWrap->setVisible(checked);
    });
    lay->addWidget(m_grpPublishOffer);

    lay->addStretch(1);
    return page;
}

QWidget* SharedMNWizardDialog::buildStep1Page(QWidget* parent)
{
    QWidget* page = new QWidget(parent);
    QVBoxLayout* lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 12, 14);
    lay->setSpacing(14);

    QVBoxLayout* sumLay = nullptr;
    QFrame* sumCard = MakeCardFrame(page, sumLay, tr("1. Ortak Kasa Adresi (Herkes Aynı Adresi Doğrular)"));
    m_lblVaultParamsSummary = new QLabel(sumCard);
    m_lblVaultParamsSummary->setTextFormat(Qt::PlainText);
    m_lblVaultParamsSummary->setWordWrap(true);
    sumLay->addWidget(m_lblVaultParamsSummary);

    QFormLayout* addrForm = new QFormLayout();
    addrForm->setHorizontalSpacing(14);
    addrForm->setVerticalSpacing(10);
    m_editVaultTaprootAddr = MakeMonoEdit(sumCard, tr("Henüz oluşturulmadı"), true);
    addrForm->addRow(tr("Ortak Taproot Kasa Adresi:"), m_editVaultTaprootAddr);
    sumLay->addLayout(addrForm);

    m_btnVaultTechToggle = new QPushButton(tr("▸ Teknik Kriptografik Detaylar (Taproot / CTV)"), sumCard);
    m_btnVaultTechToggle->setObjectName(QStringLiteral("btnSmwVaultTechToggle"));
    m_btnVaultTechToggle->setProperty("smwToggle", true);
    m_btnVaultTechToggle->setCheckable(true);
    m_btnVaultTechToggle->setChecked(false);
    sumLay->addWidget(m_btnVaultTechToggle, 0, Qt::AlignLeft);

    m_vaultTechWrap = new QWidget(sumCard);
    m_vaultTechWrap->setObjectName(QStringLiteral("smwVaultTechWrap"));
    m_vaultTechWrap->setVisible(false);
    QFormLayout* techForm = new QFormLayout(m_vaultTechWrap);
    techForm->setContentsMargins(0, 4, 0, 0);
    techForm->setHorizontalSpacing(14);
    techForm->setVerticalSpacing(10);
    m_editVaultOwnerPubKey = MakeMonoEdit(m_vaultTechWrap, QString(), true);
    m_editVaultMerkleRoot = MakeMonoEdit(m_vaultTechWrap, QString(), true);
    m_editVaultCtvHash = MakeMonoEdit(m_vaultTechWrap, QString(), true);
    techForm->addRow(tr("Tweaked Owner PubKey:"), m_editVaultOwnerPubKey);
    techForm->addRow(tr("Tapscript Merkle Kökü:"), m_editVaultMerkleRoot);
    techForm->addRow(tr("CTV İade Şablonu Özeti:"), m_editVaultCtvHash);
    sumLay->addWidget(m_vaultTechWrap);
    connect(m_btnVaultTechToggle, &QPushButton::toggled, this, [this](bool checked) {
        if (m_vaultTechWrap) m_vaultTechWrap->setVisible(checked);
        if (m_btnVaultTechToggle) {
            m_btnVaultTechToggle->setText(checked
                ? tr("▾ Teknik Kriptografik Detaylar (Taproot / CTV)")
                : tr("▸ Teknik Kriptografik Detaylar (Taproot / CTV)"));
        }
    });

    QHBoxLayout* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    m_btnCreateVault = new QPushButton(tr("Kasayı Oluştur && Doğrula"), sumCard);
    m_btnCreateVault->setObjectName(QStringLiteral("btnSmwCreateVault"));
    m_btnCreateVault->setProperty("smwSecondary", true);
    m_btnCreateVault->setToolTip(tr("Katılımcılar ve kurallardan deterministik Taproot kasa adresini üretir ve yerel düğümde doğrular (create_vault + verify_vault)"));
    m_btnVerifyVault = new QPushButton(tr("Kasayı Bağımsız Doğrula"), sumCard);
    m_btnVerifyVault->setObjectName(QStringLiteral("btnSmwVerifyVault"));
    m_btnVerifyVault->setProperty("smwPrimary", true);
    m_btnVerifyVault->setToolTip(tr("KTSM1 paketindeki kasa adresinin kendi düğümünüzdeki kriptografik hesapla birebir eşleştiğini doğrular (verify_vault)"));
    connect(m_btnCreateVault, &QPushButton::clicked, this, &SharedMNWizardDialog::onCreateVaultClicked);
    connect(m_btnVerifyVault, &QPushButton::clicked, this, &SharedMNWizardDialog::onVerifyVaultClicked);
    btnRow->addWidget(m_btnCreateVault);
    btnRow->addWidget(m_btnVerifyVault);
    btnRow->addStretch(1);
    sumLay->addLayout(btnRow);

    m_lblVaultVerifyStatus = new QLabel(sumCard);
    m_lblVaultVerifyStatus->setObjectName(QStringLiteral("lblSmwVaultVerifyStatus"));
    m_lblVaultVerifyStatus->setTextFormat(Qt::PlainText);
    m_lblVaultVerifyStatus->setWordWrap(true);
    sumLay->addWidget(m_lblVaultVerifyStatus);
    lay->addWidget(sumCard);

    QVBoxLayout* noteLay = nullptr;
    QFrame* noteCard = MakeCardFrame(page, noteLay, tr("Güvenlik Kuralı"));
    QLabel* lblSec = new QLabel(
        tr("Eş-sahipler koordinatörün gönderdiği kasa adresine körü körüne güvenmez.\n"
           "Her katılımcı kendi cüzdanında 'Kasayı Bağımsız Doğrula' ile adresi teyit etmeden ödeme adımına geçemez."),
        noteCard);
    lblSec->setWordWrap(true);
    noteLay->addWidget(lblSec);
    lay->addWidget(noteCard);

    lay->addStretch(1);
    return page;
}

QWidget* SharedMNWizardDialog::buildStep2Page(QWidget* parent)
{
    QWidget* page = new QWidget(parent);
    QVBoxLayout* lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 12, 14);
    lay->setSpacing(14);

    // Card 1: My UTXO & change
    QVBoxLayout* myLay = nullptr;
    QFrame* myCard = MakeCardFrame(page, myLay, tr("1. Benim Ödeme Girdim ve Para Üstü Adresim"));
    QGridLayout* myGrid = new QGridLayout();
    myGrid->setHorizontalSpacing(14);
    myGrid->setVerticalSpacing(10);
    myGrid->setColumnStretch(1, 1);
    m_comboFundingUtxo = new QComboBox(myCard);
    m_btnRefreshFundingUtxos = new QPushButton(tr("Bakiyemi Yenile"), myCard);
    m_btnRefreshFundingUtxos->setProperty("smwSecondary", true);
    m_btnRefreshFundingUtxos->setToolTip(tr("Cüzdanınızdaki harcanabilir UTXO'ları yeniden listeler"));
    connect(m_btnRefreshFundingUtxos, &QPushButton::clicked, this, &SharedMNWizardDialog::onRefreshFundingUtxosClicked);

    m_editMyChangeAddr = MakeMonoEdit(myCard, tr("Para üstü bech32 adresiniz (para üstü > 0 ise gerekli)"));
    m_btnGenChangeAddr = new QPushButton(tr("Yeni Para Üstü Adresi"), myCard);
    m_btnGenChangeAddr->setProperty("smwSecondary", true);
    connect(m_btnGenChangeAddr, &QPushButton::clicked, this, &SharedMNWizardDialog::onGenerateChangeAddressClicked);

    m_spinMyFeeSat = new QSpinBox(myCard);
    m_spinMyFeeSat->setRange(1000, 1000000);
    m_spinMyFeeSat->setSingleStep(1000);
    m_spinMyFeeSat->setValue(DEFAULT_PARTICIPANT_FEE_SAT);
    m_spinMyFeeSat->setMinimumWidth(130);
    m_lblComputedChange = new QLabel(myCard);
    m_lblComputedChange->setTextFormat(Qt::PlainText);

    m_btnSaveMyInput = new QPushButton(tr("Ödememi Oturuma Ekle"), myCard);
    m_btnSaveMyInput->setProperty("smwSecondary", true);
    m_btnSaveMyInput->setToolTip(tr("Seçtiğiniz UTXO'yu ve para üstü adresinizi ortak ödeme planına ekler"));
    connect(m_btnSaveMyInput, &QPushButton::clicked, this, &SharedMNWizardDialog::onSaveMyInputClicked);
    connect(m_comboFundingUtxo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updateComputedMyChange(); });
    connect(m_spinMyFeeSat, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updateComputedMyChange(); });

    myGrid->addWidget(new QLabel(tr("Girdi UTXO:"), myCard), 0, 0);
    myGrid->addWidget(m_comboFundingUtxo, 0, 1);
    myGrid->addWidget(m_btnRefreshFundingUtxos, 0, 2);
    myGrid->addWidget(new QLabel(tr("Para Üstü Adresi:"), myCard), 1, 0);
    myGrid->addWidget(m_editMyChangeAddr, 1, 1);
    myGrid->addWidget(m_btnGenChangeAddr, 1, 2);
    myGrid->addWidget(new QLabel(tr("Ağ Ücreti Katkısı (sat):"), myCard), 2, 0);
    QHBoxLayout* feeRow = new QHBoxLayout();
    feeRow->setSpacing(10);
    feeRow->addWidget(m_spinMyFeeSat);
    feeRow->addWidget(m_lblComputedChange, 1);
    myGrid->addLayout(feeRow, 2, 1);
    myGrid->addWidget(m_btnSaveMyInput, 2, 2);
    myLay->addLayout(myGrid);
    lay->addWidget(myCard);

    // Card 2: Group Funding Status & PSBT Assembly
    QVBoxLayout* grpLay = nullptr;
    QFrame* grpCard = MakeCardFrame(page, grpLay, tr("2. Ortak Ödeme Durumu (Girdiler ve İmzalar)"));
    m_tblFundingStatus = new QTableWidget(0, 5, grpCard);
    m_tblFundingStatus->setHorizontalHeaderLabels({tr("Ortak"), tr("Pay"), tr("Girdi UTXO"), tr("Para Üstü"), tr("Kısmi İmza")});
    StyleWizardTable(m_tblFundingStatus, 40);
    m_tblFundingStatus->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblFundingStatus->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblFundingStatus->setColumnWidth(1, 125);
    m_tblFundingStatus->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tblFundingStatus->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tblFundingStatus->setColumnWidth(3, 125);
    m_tblFundingStatus->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_tblFundingStatus->setColumnWidth(4, 115);
    m_tblFundingStatus->setMinimumHeight(165);
    grpLay->addWidget(m_tblFundingStatus);

    m_btnBuildPsbt = new QPushButton(tr("Ortak Ödemeyi Hazırla"), grpCard);
    m_btnBuildPsbt->setProperty("smwPrimary", true);
    m_btnBuildPsbt->setToolTip(tr("Tüm ortakların girdilerini birleştirip imzalanacak ham PSBT işlemini oluşturur (createpsbt + utxoupdatepsbt)"));
    connect(m_btnBuildPsbt, &QPushButton::clicked, this, &SharedMNWizardDialog::onBuildPsbtClicked);
    grpLay->addWidget(m_btnBuildPsbt);
    lay->addWidget(grpCard);

    // Card 3: Mandatory PSBT Audit & Signing
    QVBoxLayout* audLay = nullptr;
    QFrame* audCard = MakeCardFrame(page, audLay, tr("3. Zorunlu Güvenlik Denetimi ve Kendi Payını İmzalama"));
    m_editPsbtAuditResult = new QPlainTextEdit(audCard);
    m_editPsbtAuditResult->setReadOnly(true);
    m_editPsbtAuditResult->setMinimumHeight(100);
    m_editPsbtAuditResult->setMaximumHeight(130);
    m_editPsbtAuditResult->setPlaceholderText(
        tr("Güvenlik: Önce 'Ödemeyi Denetle' düğmesine basın. Kasaya giden teminat tutarı, sizin girdi/para üstünüz ve bilinmeyen çıktı olmadığı doğrulanana dek imza kilidi açılmaz."));
    audLay->addWidget(m_editPsbtAuditResult);

    QGridLayout* signGrid = new QGridLayout();
    signGrid->setHorizontalSpacing(10);
    signGrid->setVerticalSpacing(8);
    m_btnAuditPsbt = new QPushButton(tr("Ödemeyi Denetle"), audCard);
    m_btnAuditPsbt->setObjectName(QStringLiteral("btnSmwAuditPsbt"));
    m_btnAuditPsbt->setProperty("smwSecondary", true);
    m_btnAuditPsbt->setToolTip(tr("PSBT taslağındaki çıktıları, kasa adresini ve para üstünüzü bağımsız doğrular (decodepsbt)"));
    m_btnSignPsbt = new QPushButton(tr("Kendi Payımı İmzala"), audCard);
    m_btnSignPsbt->setObjectName(QStringLiteral("btnSmwSignPsbt"));
    m_btnSignPsbt->setProperty("smwPrimary", true);
    m_btnSignPsbt->setEnabled(false);
    m_btnSignPsbt->setToolTip(tr("Yalnızca sizin kendi girdi UTXO'nuzu cüzdanınızla kısmi imzalar (walletprocesspsbt)"));
    m_btnFinalizeBroadcastPsbt = new QPushButton(tr("Tüm İmzaları Birleştir && Yayınla"), audCard);
    m_btnFinalizeBroadcastPsbt->setObjectName(QStringLiteral("btnSmwBroadcastPsbt"));
    m_btnFinalizeBroadcastPsbt->setProperty("smwPrimary", true);
    m_btnFinalizeBroadcastPsbt->setToolTip(tr("Koordinatör: Tüm ortakların imzalarını birleştirip teminat işlemini ağa gönderir (combinepsbt + finalizepsbt + sendrawtransaction)"));
    connect(m_btnAuditPsbt, &QPushButton::clicked, this, &SharedMNWizardDialog::onAuditPsbtClicked);
    connect(m_btnSignPsbt, &QPushButton::clicked, this, &SharedMNWizardDialog::onSignPsbtClicked);
    connect(m_btnFinalizeBroadcastPsbt, &QPushButton::clicked, this, &SharedMNWizardDialog::onFinalizeBroadcastPsbtClicked);
    signGrid->addWidget(m_btnAuditPsbt, 0, 0);
    signGrid->addWidget(m_btnSignPsbt, 0, 1);
    signGrid->addWidget(m_btnFinalizeBroadcastPsbt, 1, 0, 1, 2);
    audLay->addLayout(signGrid);
    lay->addWidget(audCard);

    // Card 4: Collateral Confirmations (15 conf gate)
    QVBoxLayout* confLay = nullptr;
    QFrame* confCard = MakeCardFrame(page, confLay, tr("4. Teminat UTXO Onay Durumu (Kayıt İçin 15 Onay Gerekli)"));
    QHBoxLayout* colRow = new QHBoxLayout();
    colRow->setSpacing(10);
    m_editColOutpoint = MakeMonoEdit(confCard, tr("Teminat TX yayınlandığında otomatik dolar (txid:vout)"), true);
    m_btnCheckColConfs = new QPushButton(tr("Onayları Kontrol Et"), confCard);
    m_btnCheckColConfs->setProperty("smwSecondary", true);
    connect(m_btnCheckColConfs, &QPushButton::clicked, this, &SharedMNWizardDialog::onCheckCollateralConfsClicked);
    colRow->addWidget(m_editColOutpoint, 1);
    colRow->addWidget(m_btnCheckColConfs);
    confLay->addLayout(colRow);

    m_progColConfs = new QProgressBar(confCard);
    m_progColConfs->setRange(0, REQUIRED_COLLATERAL_CONFS);
    m_progColConfs->setValue(0);
    m_lblColConfsStatus = new QLabel(tr("Henüz yayınlanmadı."), confCard);
    m_lblColConfsStatus->setTextFormat(Qt::PlainText);
    confLay->addWidget(m_progColConfs);
    confLay->addWidget(m_lblColConfsStatus);
    lay->addWidget(confCard);

    lay->addStretch(1);
    return page;
}

QWidget* SharedMNWizardDialog::buildStep3Page(QWidget* parent)
{
    QWidget* page = new QWidget(parent);
    QVBoxLayout* outer = new QVBoxLayout(page);
    outer->setContentsMargins(4, 4, 12, 14);
    outer->setSpacing(14);

    m_step3Tabs = new QTabWidget(page);
    outer->addWidget(m_step3Tabs);

    // --- Tab A: MuSig2 Key-Path ProRegTx Registration ---
    QWidget* regTab = new QWidget(m_step3Tabs);
    QVBoxLayout* regLay = new QVBoxLayout(regTab);
    regLay->setContentsMargins(4, 10, 4, 8);
    regLay->setSpacing(14);

    QVBoxLayout* cfgLay = nullptr;
    QFrame* cfgCard = MakeCardFrame(regTab, cfgLay, tr("1. Operatör Sunucu ve Kayıt Bilgileri"));
    cfgCard->setToolTip(tr("Masternode'u ağa kaydetmek için gereken operatör VPS ve BLS bilgileri (protx register_shared)"));
    QGridLayout* pGrid = new QGridLayout();
    pGrid->setHorizontalSpacing(14);
    pGrid->setVerticalSpacing(10);
    pGrid->setColumnStretch(1, 1);

    m_editProtxService = MakeMonoEdit(cfgCard, tr("VPS IP:Port (ör. 185.x.x.x:27999)"));
    m_editProtxOpBlsPub = MakeMonoEdit(cfgCard, tr("48-byte (96 hex) operatör BLS genel anahtarı"));
    m_editProtxOpBlsPoP = MakeMonoEdit(cfgCard, tr("96-byte (192 hex) BLS Proof-of-Possession (gizli anahtar istenmez)"));
    m_editProtxVoteAddr = MakeMonoEdit(cfgCard, tr("P2PKH (legacy) oylama adresi"));
    m_btnGenProtxVoteAddr = new QPushButton(tr("Yeni Oylama Adresi"), cfgCard);
    m_btnGenProtxVoteAddr->setProperty("smwSecondary", true);
    connect(m_btnGenProtxVoteAddr, &QPushButton::clicked, this, [this]() { onGenerateLegacyVoteAddrClicked(false); });

    m_spinProtxOpRewardPct = new QDoubleSpinBox(cfgCard);
    m_spinProtxOpRewardPct->setRange(0.0, 100.0);
    m_spinProtxOpRewardPct->setDecimals(2);
    m_spinProtxOpRewardPct->setSingleStep(1.0);
    m_spinProtxOpRewardPct->setValue(0.0);
    m_spinProtxOpRewardPct->setSuffix(QStringLiteral(" %"));
    m_spinProtxOpRewardPct->setMinimumWidth(140);

    m_btnProtxPrepare = new QPushButton(tr("Masternode Kaydını Hazırla"), cfgCard);
    m_btnProtxPrepare->setProperty("smwPrimary", true);
    m_btnProtxPrepare->setToolTip(tr("Masternode kayıt taslağını hazırlar ve ortakların MuSig2 imzası için özeti üretir (protx register_shared prepare)"));
    connect(m_btnProtxPrepare, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxPrepareClicked);

    pGrid->addWidget(new QLabel(tr("VPS IP:Port:"), cfgCard), 0, 0);
    pGrid->addWidget(m_editProtxService, 0, 1, 1, 2);
    pGrid->addWidget(new QLabel(tr("Operatör BLS PubKey:"), cfgCard), 1, 0);
    pGrid->addWidget(m_editProtxOpBlsPub, 1, 1, 1, 2);
    pGrid->addWidget(new QLabel(tr("Operatör BLS PoP:"), cfgCard), 2, 0);
    pGrid->addWidget(m_editProtxOpBlsPoP, 2, 1, 1, 2);
    pGrid->addWidget(new QLabel(tr("Oylama Adresi (P2PKH):"), cfgCard), 3, 0);
    pGrid->addWidget(m_editProtxVoteAddr, 3, 1);
    pGrid->addWidget(m_btnGenProtxVoteAddr, 3, 2);
    pGrid->addWidget(new QLabel(tr("Operatör Ödül Payı (%):"), cfgCard), 4, 0);
    QHBoxLayout* opRow = new QHBoxLayout();
    opRow->setSpacing(10);
    opRow->addWidget(m_spinProtxOpRewardPct);
    opRow->addWidget(m_btnProtxPrepare, 1);
    pGrid->addLayout(opRow, 4, 1, 1, 2);
    cfgLay->addLayout(pGrid);

    m_editProtxMsgHash = MakeMonoEdit(cfgCard, tr("İmza özeti (Kayıt hazırlanınca otomatik dolar)"), true);
    QHBoxLayout* hashRow = new QHBoxLayout();
    hashRow->setSpacing(10);
    hashRow->addWidget(new QLabel(tr("Ortak İmza Özeti:"), cfgCard));
    hashRow->addWidget(m_editProtxMsgHash, 1);
    cfgLay->addLayout(hashRow);
    regLay->addWidget(cfgCard);

    QVBoxLayout* msLay = nullptr;
    QFrame* msCard = MakeCardFrame(regTab, msLay, tr("2. Ortak İmza Süreci (2 Turlu Güvenli Onay)"));
    m_lblProtxNonceWarn = new QLabel(
        tr("⚠ ÖNEMLİ: 1. Tur → 2. Tur tamamlanmadan cüzdanı kilitlemeyin veya pencereyi kapatmayın (güvenlik kodu yalnızca RAM'de tutulur)."),
        msCard);
    m_lblProtxNonceWarn->setWordWrap(true);
    m_lblProtxNonceWarn->setProperty("smwWarnBox", true);
    msLay->addWidget(m_lblProtxNonceWarn);

    m_tblProtxMuSig2 = new QTableWidget(0, 3, msCard);
    m_tblProtxMuSig2->setHorizontalHeaderLabels({tr("Ortak PubKey"), tr("1. Tur (Güvenlik Kodu)"), tr("2. Tur (Kısmi İmza)")});
    StyleWizardTable(m_tblProtxMuSig2, 40);
    m_tblProtxMuSig2->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblProtxMuSig2->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblProtxMuSig2->setColumnWidth(1, 165);
    m_tblProtxMuSig2->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblProtxMuSig2->setColumnWidth(2, 165);
    m_tblProtxMuSig2->setMinimumHeight(160);
    msLay->addWidget(m_tblProtxMuSig2);

    QGridLayout* msBtnGrid = new QGridLayout();
    msBtnGrid->setHorizontalSpacing(10);
    msBtnGrid->setVerticalSpacing(8);
    m_btnProtxRound1 = new QPushButton(tr("1. Tur: Güvenlik Kodu Üret"), msCard);
    m_btnProtxRound1->setProperty("smwSecondary", true);
    m_btnProtxRound1->setToolTip(tr("Kayıt oturumu için tek kullanımlık MuSig2 pubNonce güvenlik kodu üretir (nonce_gen)"));
    m_btnStep3Round2 = new QPushButton(tr("2. Tur: Kaydı Onayla (İmzala)"), msCard);
    m_btnStep3Round2->setObjectName(QStringLiteral("btnSmwStep3Round2"));
    m_btnStep3Round2->setProperty("smwPrimary", true);
    m_btnStep3Round2->setEnabled(false);
    m_btnStep3Round2->setToolTip(tr("Tüm ortakların 1. tur kodları geldikten sonra kısmi imzanızı üretir (partial_sign)"));
    m_btnProtxResetRounds = new QPushButton(tr("İmza Turlarını Sıfırla"), msCard);
    m_btnProtxResetRounds->setProperty("smwSecondary", true);
    m_btnProtxBroadcast = new QPushButton(tr("İmzaları Birleştir && MN'yi Kaydet"), msCard);
    m_btnProtxBroadcast->setProperty("smwPrimary", true);
    m_btnProtxBroadcast->setToolTip(tr("Koordinatör: Tüm ortak imzaları birleştirip ProRegTx kaydını blokzincire gönderir"));

    connect(m_btnProtxRound1, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxRound1Clicked);
    connect(m_btnStep3Round2, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxRound2Clicked);
    connect(m_btnProtxResetRounds, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxResetRoundsClicked);
    connect(m_btnProtxBroadcast, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxBroadcastClicked);

    msBtnGrid->addWidget(m_btnProtxRound1, 0, 0);
    msBtnGrid->addWidget(m_btnStep3Round2, 0, 1);
    msBtnGrid->addWidget(m_btnProtxResetRounds, 1, 0);
    msBtnGrid->addWidget(m_btnProtxBroadcast, 1, 1);
    msLay->addLayout(msBtnGrid);

    QHBoxLayout* resRow = new QHBoxLayout();
    resRow->setSpacing(10);
    m_editProtxHashOut = MakeMonoEdit(msCard, tr("Yayınlanan proTxHash"), true);
    m_btnProtxRefreshInfo = new QPushButton(tr("Zincir Durumunu Sorgula"), msCard);
    m_btnProtxRefreshInfo->setProperty("smwSecondary", true);
    m_btnProtxRefreshInfo->setToolTip(tr("Kayıtlı Masternode'un ağ üzerindeki canlı durumunu sorgular (protx info)"));
    connect(m_btnProtxRefreshInfo, &QPushButton::clicked, this, &SharedMNWizardDialog::onProtxRefreshInfoClicked);
    resRow->addWidget(new QLabel(tr("ProTxHash:"), msCard));
    resRow->addWidget(m_editProtxHashOut, 1);
    resRow->addWidget(m_btnProtxRefreshInfo);
    msLay->addLayout(resRow);

    m_editProtxInfoSummary = new QPlainTextEdit(msCard);
    m_editProtxInfoSummary->setReadOnly(true);
    m_editProtxInfoSummary->setMinimumHeight(90);
    m_editProtxInfoSummary->setMaximumHeight(120);
    msLay->addWidget(m_editProtxInfoSummary);
    regLay->addWidget(msCard);
    regLay->addStretch(1);

    m_step3Tabs->addTab(regTab, tr("MuSig2 Key-Path Kayıt"));

    // --- Tab B: 3-of-5 Tapscript Operator Rotation ---
    QWidget* rotTab = new QWidget(m_step3Tabs);
    QVBoxLayout* rotLay = new QVBoxLayout(rotTab);
    rotLay->setContentsMargins(4, 10, 4, 8);
    rotLay->setSpacing(14);

    QVBoxLayout* rotCardLay = nullptr;
    QFrame* rotCard = MakeCardFrame(rotTab, rotCardLay, tr("3-of-5 Yönetici Tapscript Yaprağı ile Operatör Değişikliği"));
    QGridLayout* rGrid = new QGridLayout();
    rGrid->setHorizontalSpacing(14);
    rGrid->setVerticalSpacing(10);
    rGrid->setColumnStretch(1, 1);

    m_editRotProTxHash = MakeMonoEdit(rotCard, tr("Aktif Shared MN proTxHash (64 hex)"));
    m_editRotOpBlsPub = MakeMonoEdit(rotCard, tr("Yeni 48-byte (96 hex) operatör BLS genel anahtarı"));
    m_editRotOpBlsPoP = MakeMonoEdit(rotCard, tr("Yeni 96-byte (192 hex) BLS Proof-of-Possession"));
    m_editRotVoteAddr = MakeMonoEdit(rotCard, tr("Yeni P2PKH (legacy) oylama adresi"));
    m_btnGenRotVoteAddr = new QPushButton(tr("Yeni Oylama Adresi"), rotCard);
    m_btnGenRotVoteAddr->setProperty("smwSecondary", true);
    connect(m_btnGenRotVoteAddr, &QPushButton::clicked, this, [this]() { onGenerateLegacyVoteAddrClicked(true); });

    rGrid->addWidget(new QLabel(tr("ProTxHash:"), rotCard), 0, 0);
    rGrid->addWidget(m_editRotProTxHash, 0, 1, 1, 2);
    rGrid->addWidget(new QLabel(tr("Yeni Operatör BLS PubKey:"), rotCard), 1, 0);
    rGrid->addWidget(m_editRotOpBlsPub, 1, 1, 1, 2);
    rGrid->addWidget(new QLabel(tr("Yeni Operatör BLS PoP:"), rotCard), 2, 0);
    rGrid->addWidget(m_editRotOpBlsPoP, 2, 1, 1, 2);
    rGrid->addWidget(new QLabel(tr("Yeni Oylama Adresi:"), rotCard), 3, 0);
    rGrid->addWidget(m_editRotVoteAddr, 3, 1);
    rGrid->addWidget(m_btnGenRotVoteAddr, 3, 2);
    rotCardLay->addLayout(rGrid);

    m_lblRotProgress = new QLabel(rotCard);
    m_lblRotProgress->setTextFormat(Qt::PlainText);
    rotCardLay->addWidget(m_lblRotProgress);

    QGridLayout* rBtnGrid = new QGridLayout();
    rBtnGrid->setHorizontalSpacing(10);
    rBtnGrid->setVerticalSpacing(8);
    m_btnRotPrepare = new QPushButton(tr("Operatör Değişikliğini Hazırla"), rotCard);
    m_btnRotPrepare->setProperty("smwSecondary", true);
    m_btnRotPrepare->setToolTip(tr("Operatör değişikliği taslağını hazırlar (update_registrar_shared prepare)"));
    m_btnRotSignLeaf = new QPushButton(tr("Yönetici Onayı Ekle"), rotCard);
    m_btnRotSignLeaf->setProperty("smwPrimary", true);
    m_btnRotSignLeaf->setToolTip(tr("M-of-N Tapscript yönetici imzanızı ekler (sign_protx_leaf)"));
    m_btnRotBroadcast = new QPushButton(tr("Yeterli Onay Tamam — Yayınla"), rotCard);
    m_btnRotBroadcast->setProperty("smwPrimary", true);
    m_btnRotBroadcast->setToolTip(tr("Eşik sayıda yönetici imzası tamamlandığında işlemi ağa yayınlar (update_registrar_shared tapscript)"));
    connect(m_btnRotPrepare, &QPushButton::clicked, this, &SharedMNWizardDialog::onRotPrepareClicked);
    connect(m_btnRotSignLeaf, &QPushButton::clicked, this, &SharedMNWizardDialog::onRotSignLeafClicked);
    connect(m_btnRotBroadcast, &QPushButton::clicked, this, &SharedMNWizardDialog::onRotBroadcastClicked);
    rBtnGrid->addWidget(m_btnRotPrepare, 0, 0);
    rBtnGrid->addWidget(m_btnRotSignLeaf, 0, 1);
    rBtnGrid->addWidget(m_btnRotBroadcast, 1, 0, 1, 2);
    rotCardLay->addLayout(rBtnGrid);

    rotLay->addWidget(rotCard);
    rotLay->addStretch(1);
    m_step3Tabs->addTab(rotTab, tr("Operatör Değiştir (3-of-5 Tapscript)"));

    return page;
}

QWidget* SharedMNWizardDialog::buildStep4Page(QWidget* parent)
{
    QWidget* page = new QWidget(parent);
    QVBoxLayout* outer = new QVBoxLayout(page);
    outer->setContentsMargins(4, 4, 12, 14);
    outer->setSpacing(14);

    // --- Section A: Instant N-of-N Cooperative Exit ---
    QVBoxLayout* coopLay = nullptr;
    QFrame* coopCard = MakeCardFrame(page, coopLay, tr("1. Anında Ortak Çıkış (N-of-N MuSig2 Key-Path — CSV Beklemesiz)"));
    QLabel* lblCoopInfo = new QLabel(
        tr("Tüm eş-sahipler çevrimiçiyse CTV zaman kilidini beklemeden teminat paylarını oransal olarak anında iade eder."),
        coopCard);
    lblCoopInfo->setWordWrap(true);
    coopLay->addWidget(lblCoopInfo);

    m_lblCoopNonceWarn = new QLabel(
        tr("⚠ GÜVENLİK: Ortak çıkış MuSig2 nonce oturumu yalnızca RAM'de tutulur ve Kayıt oturumundan tamamen izoledir."),
        coopCard);
    m_lblCoopNonceWarn->setWordWrap(true);
    m_lblCoopNonceWarn->setProperty("smwWarnBox", true);
    coopLay->addWidget(m_lblCoopNonceWarn);

    QHBoxLayout* coopPrepRow = new QHBoxLayout();
    coopPrepRow->setSpacing(10);
    m_btnCoopBuild = new QPushButton(tr("Anında Çıkışı Hazırla"), coopCard);
    m_btnCoopBuild->setProperty("smwPrimary", true);
    m_btnCoopBuild->setToolTip(tr("Tüm ortakların paylarını anında iade edecek ortak çıkış taslağını hazırlar (build_coop_exit)"));
    m_editCoopMsgHash = MakeMonoEdit(coopCard, tr("İmza özeti (çıkış hazırlanınca otomatik dolar)"), true);
    connect(m_btnCoopBuild, &QPushButton::clicked, this, &SharedMNWizardDialog::onCoopBuildClicked);
    coopPrepRow->addWidget(m_btnCoopBuild);
    coopPrepRow->addWidget(m_editCoopMsgHash, 1);
    coopLay->addLayout(coopPrepRow);

    m_tblCoopOutputs = new QTableWidget(0, 2, coopCard);
    m_tblCoopOutputs->setHorizontalHeaderLabels({tr("Çıkış Adresi"), tr("İade Tutarı")});
    StyleWizardTable(m_tblCoopOutputs, 38);
    m_tblCoopOutputs->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblCoopOutputs->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblCoopOutputs->setColumnWidth(1, 175);
    m_tblCoopOutputs->setMinimumHeight(140);
    m_tblCoopOutputs->setMaximumHeight(200);
    coopLay->addWidget(m_tblCoopOutputs);

    m_tblCoopMuSig2 = new QTableWidget(0, 3, coopCard);
    m_tblCoopMuSig2->setHorizontalHeaderLabels({tr("Ortak PubKey"), tr("1. Tur (Güvenlik Kodu)"), tr("2. Tur (Kısmi İmza)")});
    StyleWizardTable(m_tblCoopMuSig2, 40);
    m_tblCoopMuSig2->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblCoopMuSig2->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tblCoopMuSig2->setColumnWidth(1, 165);
    m_tblCoopMuSig2->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tblCoopMuSig2->setColumnWidth(2, 165);
    m_tblCoopMuSig2->setMinimumHeight(155);
    coopLay->addWidget(m_tblCoopMuSig2);

    QGridLayout* coopBtnGrid = new QGridLayout();
    coopBtnGrid->setHorizontalSpacing(10);
    coopBtnGrid->setVerticalSpacing(8);
    m_btnCoopRound1 = new QPushButton(tr("1. Tur: Güvenlik Kodu Üret"), coopCard);
    m_btnCoopRound1->setProperty("smwSecondary", true);
    m_btnCoopRound1->setToolTip(tr("Ortak çıkış oturumu için tek kullanımlık MuSig2 pubNonce kodu üretir (nonce_gen)"));
    m_btnCoopRound2 = new QPushButton(tr("2. Tur: Çıkışı Onayla (İmzala)"), coopCard);
    m_btnCoopRound2->setObjectName(QStringLiteral("btnSmwCoopRound2"));
    m_btnCoopRound2->setProperty("smwPrimary", true);
    m_btnCoopRound2->setEnabled(false);
    m_btnCoopRound2->setToolTip(tr("Tüm ortakların 1. tur kodları geldikten sonra kısmi çıkış imzanızı üretir (partial_sign)"));
    m_btnCoopResetRounds = new QPushButton(tr("Çıkış Turlarını Sıfırla"), coopCard);
    m_btnCoopResetRounds->setProperty("smwSecondary", true);
    m_btnCoopBroadcast = new QPushButton(tr("Birleştir && Ortak Çıkışı Yayınla"), coopCard);
    m_btnCoopBroadcast->setProperty("smwPrimary", true);
    connect(m_btnCoopRound1, &QPushButton::clicked, this, &SharedMNWizardDialog::onCoopRound1Clicked);
    connect(m_btnCoopRound2, &QPushButton::clicked, this, &SharedMNWizardDialog::onCoopRound2Clicked);
    connect(m_btnCoopResetRounds, &QPushButton::clicked, this, &SharedMNWizardDialog::onCoopResetRoundsClicked);
    connect(m_btnCoopBroadcast, &QPushButton::clicked, this, &SharedMNWizardDialog::onCoopBroadcastClicked);
    coopBtnGrid->addWidget(m_btnCoopRound1, 0, 0);
    coopBtnGrid->addWidget(m_btnCoopRound2, 0, 1);
    coopBtnGrid->addWidget(m_btnCoopResetRounds, 1, 0);
    coopBtnGrid->addWidget(m_btnCoopBroadcast, 1, 1);
    coopLay->addLayout(coopBtnGrid);

    QHBoxLayout* coopOutRow = new QHBoxLayout();
    coopOutRow->setSpacing(10);
    m_editCoopTxidOut = MakeMonoEdit(coopCard, tr("Yayınlanan Ortak Çıkış TXID"), true);
    QPushButton* btnJumpCtv = new QPushButton(tr("Bir ortak çevrimdışı mı? Acil CTV Çıkışına geç ↓"), coopCard);
    btnJumpCtv->setProperty("smwSecondary", true);
    connect(btnJumpCtv, &QPushButton::clicked, this, [this]() {
        if (m_grpCtvEmergency) m_grpCtvEmergency->setFocus();
    });
    coopOutRow->addWidget(new QLabel(tr("Ortak Çıkış TXID:"), coopCard));
    coopOutRow->addWidget(m_editCoopTxidOut, 1);
    coopOutRow->addWidget(btnJumpCtv);
    coopLay->addLayout(coopOutRow);
    outer->addWidget(coopCard);

    // --- Section B: Unilateral Emergency CTV Exit (CSV-Locked) ---
    m_grpCtvEmergency = new QGroupBox(tr("2. Acil Tek Taraflı CTV Çıkışı (Sadece CSV Süresi Dolduğunda Açılır)"), page);
    QVBoxLayout* ctvLay = new QVBoxLayout(m_grpCtvEmergency);
    ctvLay->setContentsMargins(16, 18, 16, 16);
    ctvLay->setSpacing(12);
    QLabel* lblCtvDesc = new QLabel(
        tr("Ortaklardan biri kaybolur veya imza vermeyi reddederse tek bir katılımcı dahi CSV blok kilidi dolduğunda her ortağın payını adresine tek taraflı iade edebilir."),
        m_grpCtvEmergency);
    lblCtvDesc->setWordWrap(true);
    ctvLay->addWidget(lblCtvDesc);

    m_progCtvCsvConfs = new QProgressBar(m_grpCtvEmergency);
    m_progCtvCsvConfs->setRange(0, std::max(1, static_cast<int>(m_session.csvLock)));
    m_progCtvCsvConfs->setValue(0);
    ctvLay->addWidget(m_progCtvCsvConfs);

    QHBoxLayout* ctvCtrlRow = new QHBoxLayout();
    ctvCtrlRow->setSpacing(10);
    m_lblCtvCsvStatus = new QLabel(m_grpCtvEmergency);
    m_lblCtvCsvStatus->setTextFormat(Qt::PlainText);
    m_btnCtvRefreshConfs = new QPushButton(tr("Onay Sayısını Yenile"), m_grpCtvEmergency);
    m_btnCtvRefreshConfs->setProperty("smwSecondary", true);
    m_btnStep4CtvExit = new QPushButton(tr("Acil CTV Çıkışını Oluştur && Yayınla"), m_grpCtvEmergency);
    m_btnStep4CtvExit->setObjectName(QStringLiteral("btnSmwStep4CtvExit"));
    m_btnStep4CtvExit->setProperty("smwDanger", true);
    m_btnStep4CtvExit->setEnabled(false);
    connect(m_btnCtvRefreshConfs, &QPushButton::clicked, this, &SharedMNWizardDialog::onCheckCollateralConfsClicked);
    connect(m_btnStep4CtvExit, &QPushButton::clicked, this, &SharedMNWizardDialog::onCtvExitClicked);
    ctvCtrlRow->addWidget(m_lblCtvCsvStatus, 1);
    ctvCtrlRow->addWidget(m_btnCtvRefreshConfs);
    ctvCtrlRow->addWidget(m_btnStep4CtvExit);
    ctvLay->addLayout(ctvCtrlRow);

    QHBoxLayout* ctvOutRow = new QHBoxLayout();
    ctvOutRow->setSpacing(10);
    m_editCtvTxidOut = MakeMonoEdit(m_grpCtvEmergency, tr("Yayınlanan Acil CTV Çıkış TXID"), true);
    ctvOutRow->addWidget(new QLabel(tr("Acil CTV TXID:"), m_grpCtvEmergency));
    ctvOutRow->addWidget(m_editCtvTxidOut, 1);
    ctvLay->addLayout(ctvOutRow);

    outer->addWidget(m_grpCtvEmergency);
    outer->addStretch(1);
    return page;
}

void SharedMNWizardDialog::setBanner(const QString& text, BannerTone tone)
{
    if (!m_lblBanner) return;
    const bool light = isLightTheme();
    QString bg, fg, brd;
    switch (tone) {
    case BannerTone::Success:
        bg = light ? QStringLiteral("#ECFDF5") : QStringLiteral("#064E3B");
        fg = light ? QStringLiteral("#065F46") : QStringLiteral("#A7F3D0");
        brd = light ? QStringLiteral("#10B981") : QStringLiteral("#059669");
        break;
    case BannerTone::Warning:
        bg = light ? QStringLiteral("#FFFBEB") : QStringLiteral("#78350F");
        fg = light ? QStringLiteral("#92400E") : QStringLiteral("#FDE68A");
        brd = light ? QStringLiteral("#F59E0B") : QStringLiteral("#D97706");
        break;
    case BannerTone::Error:
        bg = light ? QStringLiteral("#FEF2F2") : QStringLiteral("#7F1D1D");
        fg = light ? QStringLiteral("#991B1B") : QStringLiteral("#FECACA");
        brd = light ? QStringLiteral("#EF4444") : QStringLiteral("#DC2626");
        break;
    case BannerTone::Info:
    default:
        bg = light ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A");
        fg = light ? QStringLiteral("#1E3A8A") : QStringLiteral("#BFDBFE");
        brd = light ? QStringLiteral("#93B4F0") : QStringLiteral("#3E5B94");
        break;
    }
    m_lblBanner->setStyleSheet(QStringLiteral("QLabel#lblSmwBanner { background-color: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 8px 12px; font-size: 12px; font-weight: 600; }")
                                   .arg(bg, fg, brd));
    m_lblBanner->setText(text);
    m_lblBanner->setVisible(true);
}

void SharedMNWizardDialog::clearBanner()
{
    if (m_lblBanner) {
        m_lblBanner->clear();
        m_lblBanner->setVisible(false);
    }
}

void SharedMNWizardDialog::setBusy(bool busy, const QString& message)
{
    m_isBusy = busy;
    if (busy && !message.isEmpty()) {
        setBanner(message, BannerTone::Info);
    }
    syncHeaderAndFooter();
}

void SharedMNWizardDialog::persistSession()
{
    m_session.updatedTime = QDateTime::currentSecsSinceEpoch();
    if (m_session.createdTime == 0) {
        m_session.createdTime = m_session.updatedTime;
    }
    QString err;
    if (!SharedMNSessionStore::saveSession(m_session, err)) {
        setBanner(tr("Oturum diske kaydedilemedi: %1").arg(err), BannerTone::Warning);
        return;
    }
    reloadSavedSessionsCombo();
}

void SharedMNWizardDialog::reloadSavedSessionsCombo()
{
    if (!m_comboSavedSessions) return;
    const QSignalBlocker blocker(m_comboSavedSessions);
    m_comboSavedSessions->clear();
    const QVector<SharedMNSession> all = SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId());
    int selectIdx = -1;
    for (int i = 0; i < all.size(); ++i) {
        const SharedMNSession& s = all[i];
        const QString title = QStringLiteral("%1 (%2 | %3 | %4/%5 ortak)")
                                  .arg(s.sessionId.left(8),
                                       SharedMNSession::roleToString(s.role),
                                       SharedMNSession::stageToString(s.stage))
                                  .arg(s.participants.size())
                                  .arg(s.totalSlots);
        m_comboSavedSessions->addItem(title, s.sessionId);
        if (s.sessionId == m_session.sessionId) {
            selectIdx = i;
        }
    }
    if (selectIdx >= 0) {
        m_comboSavedSessions->setCurrentIndex(selectIdx);
    }
    if (m_btnDeleteSession) {
        const bool hasSelected = m_comboSavedSessions->currentIndex() >= 0 &&
                                 !m_comboSavedSessions->currentData().toString().trimmed().isEmpty();
        m_btnDeleteSession->setEnabled(hasSelected);
    }
}

void SharedMNWizardDialog::loadSavedSession(const QString& sessionId)
{
    SharedMNSession loaded;
    QString err;
    if (!SharedMNSessionStore::loadSession(sessionId, SharedMNSession::activeChainNetworkId(), loaded, err)) {
        setBanner(tr("Oturum yüklenemedi: %1").arg(err), BannerTone::Error);
        return;
    }
    m_session = loaded;
    m_psbtAuditPassed = false;
    m_auditedPsbtSnapshot.clear();
    m_colConfs = -1;
    m_colElapsedCsvSeconds = -1;
    reloadSavedSessionsCombo();
    syncAllViewsFromSession();
    navigateToStep(std::min(4, std::max(0, static_cast<int>(m_session.stage))));
    if (!m_session.colTxid.isEmpty()) {
        onCheckCollateralConfsClicked();
    }
}

void SharedMNWizardDialog::prefillFromOffer(const UniValue& offerJson, const QString& offerPackage)
{
    if (!offerJson.isObject()) return;
    const QString incomingOfferId = QString::fromStdString(find_value(offerJson, "offerId").get_str());
    if (!incomingOfferId.isEmpty()) {
        for (const SharedMNSession& existing : SharedMNSessionStore::listSessions(SharedMNSession::activeChainNetworkId())) {
            if (existing.role == SharedMNRole::CoOwner && existing.offerId == incomingOfferId) {
                loadSavedSession(existing.sessionId);
                setBanner(tr("Bu ilan (%1) için mevcut yerel oturumunuz yüklendi.").arg(incomingOfferId.left(10)), BannerTone::Info);
                return;
            }
        }
    }
    SharedMNSession s;
    s.version = SharedMNSession::SESSION_VERSION;
    s.network = SharedMNSession::activeChainNetworkId();
    s.sessionId = SharedMNSession::generateNewSessionId();
    s.role = SharedMNRole::CoOwner;
    s.stage = SharedMNStage::Setup;
    s.offerId = QString::fromStdString(find_value(offerJson, "offerId").get_str());
    s.offerPackage = offerPackage;
    if (find_value(offerJson, "contact").isStr()) {
        s.offerContact = QString::fromStdString(find_value(offerJson, "contact").get_str()).left(64);
    }
    const UniValue& csvVal = find_value(offerJson, "csvLock");
    const UniValue& adminVal = find_value(offerJson, "adminM");
    const UniValue& colSatVal = find_value(offerJson, "collateralAmountSat");
    const UniValue& feeVal = find_value(offerJson, "refundFeeSat");
    const UniValue& totalSlotsVal = find_value(offerJson, "totalSlots");
    if (csvVal.isNum()) s.csvLock = static_cast<quint32>(csvVal.get_int64());
    if (adminVal.isNum()) s.adminM = adminVal.get_int();
    s.collateralSat = colSatVal.isNum() ? colSatVal.get_int64() : resolveActiveChainCollateralSat();
    s.refundFeeSat = feeVal.isNum() ? feeVal.get_int64() : 100000;
    s.totalSlots = totalSlotsVal.isNum() ? totalSlotsVal.get_int() : 5;

    const UniValue& slotsArr = find_value(offerJson, "slots");
    if (slotsArr.isArray()) {
        for (size_t i = 0; i < slotsArr.size(); ++i) {
            const UniValue& bpsVal = find_value(slotsArr[i], "shareBps");
            if (bpsVal.isNum()) {
                s.slotSharesBps.append(bpsVal.get_int());
            }
        }
    }
    s.createdTime = QDateTime::currentSecsSinceEpoch();
    s.updatedTime = s.createdTime;

    m_session = s;
    m_psbtAuditPassed = false;
    m_auditedPsbtSnapshot.clear();
    m_colConfs = -1;
    m_colElapsedCsvSeconds = -1;
    persistSession();
    syncAllViewsFromSession();
    navigateToStep(0);

    const QString contactLine = m_session.offerContact.isEmpty()
        ? tr("Koordinatör iletişim notu girilmemiş.")
        : tr("Koordinatör iletişim notu: %1").arg(m_session.offerContact);
    setBanner(tr("Açık teklif (%1) yüklendi. Şimdi 'Kimliğim Oluştur' düğmesine basıp oluşan KTSM1 paketini koordinatöre gönderin. %2")
                  .arg(m_session.offerId.left(10), contactLine),
              BannerTone::Info);
}

void SharedMNWizardDialog::openForActiveSharedMn(const QString& proTxHash,
                                                 const QString& colTxid,
                                                 int colVout,
                                                 SharedMNStage initialStage)
{
    SharedMNSession matched;
    const QString net = SharedMNSession::activeChainNetworkId();
    if ((!proTxHash.isEmpty() && SharedMNSessionStore::findByProTxHash(proTxHash, net, matched)) ||
        (!colTxid.isEmpty() && colVout >= 0 && SharedMNSessionStore::findByCollateral(colTxid, colVout, net, matched))) {
        m_session = matched;
    } else {
        m_session = SharedMNSession();
        m_session.version = SharedMNSession::SESSION_VERSION;
        m_session.network = net;
        m_session.sessionId = SharedMNSession::generateNewSessionId();
        m_session.collateralSat = resolveActiveChainCollateralSat();
        m_session.protx.proTxHash = proTxHash;
        m_session.colTxid = colTxid;
        m_session.colVout = colVout;
        m_session.stage = initialStage;
        setBanner(tr("Bu paylaşımlı MN için yerel oturum dosyası bulunamadı. KTSM1 paketini yapıştırın veya parametreleri yükleyin."), BannerTone::Warning);
    }

    int targetStep = 3;
    if (initialStage == SharedMNStage::CoopExit || initialStage == SharedMNStage::CtvExit) {
        targetStep = 4;
    }
    if (m_step3Tabs && targetStep == 3) {
        m_step3Tabs->setCurrentIndex(initialStage == SharedMNStage::RotateOperator ? 1 : 0);
    }
    m_psbtAuditPassed = false;
    reloadSavedSessionsCombo();
    syncAllViewsFromSession();
    navigateToStep(targetStep);
    if (!m_session.colTxid.isEmpty()) {
        onCheckCollateralConfsClicked();
    }
}

void SharedMNWizardDialog::setSessionForTesting(const SharedMNSession& session, int colConfs, qint64 colElapsedCsvSeconds)
{
    m_session = session;
    m_colConfs = colConfs;
    m_colElapsedCsvSeconds = colElapsedCsvSeconds;
    syncAllViewsFromSession();
}

double SharedMNWizardDialog::csvLockToDays(quint32 csvLock)
{
    return CsvBlocksToDays(csvLock);
}

int SharedMNWizardDialog::currentStep() const
{
    return m_stack ? m_stack->currentIndex() : 0;
}

bool SharedMNWizardDialog::isNextButtonEnabled() const
{
    return m_btnNext && m_btnNext->isEnabled();
}

bool SharedMNWizardDialog::isVaultVerifiedLocally() const
{
    return m_session.vault.isPopulated() && m_session.vault.verifiedLocally;
}

bool SharedMNWizardDialog::isSignPsbtEnabled() const
{
    return m_btnSignPsbt && m_btnSignPsbt->isEnabled();
}

bool SharedMNWizardDialog::isStep3Round2Enabled() const
{
    return m_btnStep3Round2 && m_btnStep3Round2->isEnabled();
}

bool SharedMNWizardDialog::isStep4CtvExitEnabled() const
{
    return m_btnStep4CtvExit && m_btnStep4CtvExit->isEnabled();
}

void SharedMNWizardDialog::navigateToStep(int stepIndex)
{
    const int clamped = std::max(0, std::min(4, stepIndex));
    if (m_stack) {
        m_stack->setCurrentIndex(clamped);
    }
    if (m_colPollTimer) {
        if (clamped == 2 && !m_session.colTxid.isEmpty() && m_colConfs < REQUIRED_COLLATERAL_CONFS) {
            m_colPollTimer->start(15000);
        } else {
            m_colPollTimer->stop();
        }
    }
    syncHeaderAndFooter();
}

void SharedMNWizardDialog::onStepPillClicked(int stepIndex)
{
    const int cur = currentStep();
    if (stepIndex <= cur) {
        navigateToStep(stepIndex);
        return;
    }
    for (int s = cur; s < stepIndex; ++s) {
        QString reason;
        if (!canAdvanceFromStep(s, &reason)) {
            setBanner(reason, BannerTone::Warning);
            syncHeaderAndFooter();
            return;
        }
    }
    navigateToStep(stepIndex);
}

void SharedMNWizardDialog::onBackClicked()
{
    const int cur = currentStep();
    if (cur > 0) {
        navigateToStep(cur - 1);
    }
}

void SharedMNWizardDialog::onNextClicked()
{
    const int cur = currentStep();
    QString reason;
    if (!canAdvanceFromStep(cur, &reason)) {
        setBanner(reason, BannerTone::Warning);
        syncHeaderAndFooter();
        return;
    }
    if (cur < 4) {
        navigateToStep(cur + 1);
    }
}

bool SharedMNWizardDialog::canAdvanceFromStep(int stepIndex, QString* reasonOut) const
{
    auto fail = [reasonOut](const QString& msg) {
        if (reasonOut) *reasonOut = msg;
        return false;
    };
    if (stepIndex == 0) {
        if (!IsCompressedPubKeyHex(m_session.myPubKey) || m_session.myPayoutAddress.trimmed().isEmpty()) {
            return fail(tr("Önce 'Kimliğim Oluştur' ile yerel kimliğinizi üretin."));
        }
        if (m_session.participants.size() < 2 || m_session.participants.size() > 5) {
            return fail(tr("Paylaşımlı Masternode için 2 ile 5 arasında katılımcı gereklidir (şu an: %1).").arg(m_session.participants.size()));
        }
        int sumBps = 0;
        for (const SharedMNParticipantEntry& p : m_session.participants) {
            if (!IsCompressedPubKeyHex(p.pubkey) || p.payoutAddress.trimmed().isEmpty() || p.shareBps < 2000) {
                return fail(tr("Her katılımcının geçerli pubkey, ödül adresi ve en az %20 payı olmalıdır."));
            }
            sumBps += p.shareBps;
        }
        if (sumBps != 10000) {
            const QString pctStr = QString::number(sumBps / 100.0, 'f', (sumBps % 100 == 0) ? 0 : 2);
            return fail(tr("Katılımcı paylarının toplamı %1 olmalıdır (şu an: %%2).")
                            .arg(tr("%100"), pctStr));
        }
        if (!m_session.isParticipant(m_session.myPubKey)) {
            return fail(tr("Kendi yerel pubkey değeriniz katılımcı listesinde yer almalıdır."));
        }
        return true;
    }
    if (stepIndex == 1) {
        if (!isVaultVerifiedLocally()) {
            return fail(tr("Devam etmeden önce yerel düğümde 'Kasayı Bağımsız Doğrula' işlemini tamamlamalısınız."));
        }
        return true;
    }
    if (stepIndex == 2) {
        if (static_cast<int>(m_session.stage) >= static_cast<int>(SharedMNStage::Register)) {
            return true;
        }
        if (m_session.colTxid.trimmed().isEmpty() || m_session.colVout < 0) {
            return fail(tr("Önce ortak teminat PSBT'si imzalanıp ağa yayınlanmalıdır."));
        }
        if (m_colConfs < REQUIRED_COLLATERAL_CONFS) {
            return fail(tr("Teminat UTXO'su için en az %1 blok onayı bekleniyor (şu an: %2).")
                            .arg(REQUIRED_COLLATERAL_CONFS)
                            .arg(std::max(0, m_colConfs)));
        }
        return true;
    }
    return true;
}

void SharedMNWizardDialog::syncHeaderAndFooter()
{
    const int cur = currentStep();
    if (m_lblSessionPill) {
        m_lblSessionPill->setText(tr("Oturum: %1").arg(m_session.sessionId.left(8)));
    }
    if (m_lblRolePill) {
        m_lblRolePill->setText(m_session.role == SharedMNRole::Coordinator ? tr("Rol: Koordinatör") : tr("Rol: Eş-Sahip"));
    }
    if (m_lblNetPill) {
        m_lblNetPill->setText(tr("Ağ: %1").arg(m_session.network));
    }
    for (int i = 0; i < m_stepButtons.size(); ++i) {
        QPushButton* btn = m_stepButtons[i];
        btn->setChecked(i == cur);
        bool reachable = (i <= cur);
        if (!reachable) {
            reachable = true;
            for (int s = cur; s < i; ++s) {
                if (!canAdvanceFromStep(s, nullptr)) {
                    reachable = false;
                    break;
                }
            }
        }
        btn->setEnabled(!m_isBusy && (i == cur || i < cur || reachable));
    }
    if (m_btnBack) m_btnBack->setEnabled(!m_isBusy && cur > 0);
    if (m_btnNext) {
        m_btnNext->setVisible(cur < 4);
        m_btnNext->setEnabled(!m_isBusy && cur < 4 && canAdvanceFromStep(cur, nullptr));
    }
    updateCoachGuidance();
}

void SharedMNWizardDialog::updateCoachGuidance()
{
    if (!m_lblCoachText || !m_btnCoachCopy || !m_btnCoachPaste) return;
    const int cur = currentStep();
    const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
    const bool hasIdentity = IsCompressedPubKeyHex(m_session.myPubKey) &&
                             !m_session.myPayoutAddress.trimmed().isEmpty();

    QString msg;
    if (cur == 0) {
        int sumBps = 0;
        for (const SharedMNParticipantEntry& p : m_session.participants) sumBps += p.shareBps;
        const int count = m_session.participants.size();
        const int total = m_session.totalSlots;
        if (!hasIdentity) {
            msg = isCoord
                ? tr("Başlamak için aşağıdaki 'Kimliğim Oluştur' düğmesine basın; ardından ortaklık şablonunu seçip 'Kodu Kopyala' ile daveti paylaşın.")
                : tr("Koordinatörden KTSM1 veya Açık Teklif kodu aldıysanız sağdan 'Kod Yapıştır' yapın, ardından 'Kimliğim Oluştur' düğmesine basın.");
        } else if (count < total || sumBps != 10000) {
            msg = isCoord
                ? tr("%1/%2 ortak eklendi. 'Kodu Kopyala' ile KTSM1 kodunu ortaklarınıza gönderin; ortakların kodları geldikçe 'Kod Yapıştır' ile ekleyin.").arg(count).arg(total)
                : tr("Kimliğiniz hazır (%1/%2 ortak). 'Kodu Kopyala' ile kodunuzu koordinatöre gönderin; tüm ortaklar tamamlanınca koordinatörün güncel KTSM1'ini 'Kod Yapıştır' yapın.").arg(count).arg(total);
        } else {
            msg = tr("✓ %1/%1 ortak ve %2 pay dağılımı hazır! Sağ alttan 'İleri →' diyerek ortak kasa adımına geçin.")
                      .arg(total)
                      .arg(tr("%100"));
        }
    } else if (cur == 1) {
        if (!m_session.vault.isPopulated()) {
            msg = isCoord
                ? tr("'Kasayı Oluştur & Doğrula' düğmesine basın. Ortak kasa adresi oluşunca 'Kodu Kopyala' ile eş-sahiplere gönderin.")
                : tr("Koordinatörün kasayı oluşturup gönderdiği güncel KTSM1 paketini 'Kod Yapıştır' ile yükleyin.");
        } else if (!isVaultVerifiedLocally()) {
            msg = tr("Güvenlik adımı: 'Kasayı Bağımsız Doğrula' düğmesine basarak ortak kasa adresinin doğru kurulduğunu kendi cüzdanınızda doğrulayın.");
        } else {
            msg = isCoord
                ? tr("✓ Ortak kasa doğrulandı! Eş-sahipler henüz almadıysa 'Kodu Kopyala' ile gönderin, ardından 'İleri →' ile ödeme adımına geçin.")
                : tr("✓ Ortak kasa yerel düğümde doğrulandı! Sağ alttan 'İleri →' diyerek kendi payınızı ekleme adımına geçin.");
        }
    } else if (cur == 2) {
        const int myIdx = m_session.findParticipantIndex(m_session.myPubKey);
        const bool hasMyInput = (myIdx >= 0 && m_session.participants[myIdx].hasFundingInput());
        int fundedCount = 0;
        int signedCount = 0;
        for (const SharedMNParticipantEntry& p : m_session.participants) {
            if (p.hasFundingInput()) ++fundedCount;
            if (!m_session.partialPsbts.value(p.pubkey).isEmpty()) ++signedCount;
        }
        const bool allFunded = (!m_session.participants.isEmpty() && fundedCount == m_session.participants.size());
        const bool hasPsbt = !m_session.psbtBase64.trimmed().isEmpty();
        const bool hasMySig = !m_session.partialPsbts.value(m_session.myPubKey).isEmpty();
        const bool allSigned = (!m_session.participants.isEmpty() && signedCount == m_session.participants.size());

        if (!m_session.colTxid.trimmed().isEmpty()) {
            if (m_colConfs >= REQUIRED_COLLATERAL_CONFS) {
                msg = tr("✓ Teminat işlemi %1 onay aldı (gerekli: %2)! Sağ alttan 'İleri →' diyerek Masternode kaydına geçin.")
                          .arg(m_colConfs).arg(REQUIRED_COLLATERAL_CONFS);
            } else {
                msg = tr("⏳ Teminat ağa yayınlandı (%1/%2 onay bekleniyor). 'Kodu Kopyala' ile TX bilgisini paylaşabilir, 15 onay dolunca 'İleri →' ile devam edebilirsiniz.")
                          .arg(std::max(0, m_colConfs)).arg(REQUIRED_COLLATERAL_CONFS);
            }
        } else if (!hasMyInput) {
            msg = tr("Cüzdanınızdan bir UTXO seçip para üstü adresi üretin ve 'Ödememi Oturuma Ekle'ye basın; ardından 'Kodu Kopyala' ile koordinatöre gönderin.");
        } else if (!allFunded) {
            msg = isCoord
                ? tr("Ödemeniz eklendi (%1/%2 ortak). Diğer ortakların KTSM1 kodlarını 'Kod Yapıştır' ile toplayın, herkes ekleyince 'Ortak Ödemeyi Hazırla'ya basın.").arg(fundedCount).arg(m_session.participants.size())
                : tr("Ödemeniz eklendi. 'Kodu Kopyala' ile koordinatöre gönderin; koordinatör ortak ödemeyi hazırlayınca güncel KTSM1'i 'Kod Yapıştır' ile alın.");
        } else if (!hasPsbt) {
            msg = isCoord
                ? tr("Tüm ortakların girdileri toplandı! 'Ortak Ödemeyi Hazırla'ya basın, ardından güncel KTSM1 kodunu 'Kodu Kopyala' ile ortaklara gönderin.")
                : tr("Tüm ortak girdileri hazır. Koordinatörün ortak ödemeyi hazırlayıp gönderdiği KTSM1'i 'Kod Yapıştır' ile yükleyin.");
        } else if (!hasMySig) {
            msg = !m_psbtAuditPassed
                ? tr("Güvenlik kontrolü: İmza atmadan önce 'Ödemeyi Denetle' düğmesine basıp kendi tutarınızı ve kasa adresini doğrulayın.")
                : tr("Denetim onaylandı! Şimdi 'Kendi Payımı İmzala' düğmesine basın, ardından 'Kodu Kopyala' ile imzalı KTSM1'i koordinatöre gönderin.");
        } else if (!allSigned) {
            msg = isCoord
                ? tr("İmzanız eklendi (%1/%2 imza). Diğer ortakların imzalı KTSM1 kodlarını 'Kod Yapıştır' ile toplayın.").arg(signedCount).arg(m_session.participants.size())
                : tr("✓ Payınız imzalandı (%1/%2)! 'Kodu Kopyala' ile koordinatöre gönderin; yayın sonrası güncel KTSM1'i yapıştırın.").arg(signedCount).arg(m_session.participants.size());
        } else {
            msg = isCoord
                ? tr("Tüm imzalar tamam! 'Tüm İmzaları Birleştir & Yayınla' düğmesiyle ortak teminat işlemini ağa gönderin.")
                : tr("Tüm ortak imzaları tamamlandı. Koordinatörün teminatı ağa yayınlamasını bekleyin.");
        }
    } else if (cur == 3) {
        const QStringList sortedPks = sortedMuSig2PubKeys();
        const bool hasDraft = !m_session.protx.keyPathMsgHash.isEmpty() && !m_session.protx.txHex.isEmpty();
        const bool allNonces = (!sortedPks.isEmpty() && m_session.protxPubNonces.size() == sortedPks.size());
        const bool allSigs = (!sortedPks.isEmpty() && m_session.protxPartialSigs.size() == sortedPks.size());
        if (!m_session.protx.proTxHash.trimmed().isEmpty()) {
            msg = tr("✓ Paylaşımlı Masternode kaydedildi (%1). Zincir durumunu sorgulayabilir veya ikinci sekmeden operatör değişikliği başlatabilirsiniz.")
                      .arg(m_session.protx.proTxHash.left(12));
        } else if (!hasDraft) {
            msg = isCoord
                ? tr("VPS IP:Port ve operatör BLS bilgilerini girip 'Masternode Kaydını Hazırla'ya basın, ardından 'Kodu Kopyala' ile ortaklara gönderin.")
                : tr("Koordinatör kaydı hazırlayıp KTSM1 gönderdiğinde 'Kod Yapıştır' ile yükleyin.");
        } else if (m_session.protxPubNonces.value(m_session.myPubKey).isEmpty()) {
            msg = tr("Ortak imza 1. tur: '1. Tur: Güvenlik Kodu Üret'e basın, sonra 'Kodu Kopyala' ile koordinatöre gönderin (pencereyi kapatmayın).");
        } else if (!allNonces) {
            msg = tr("1. tur kodları toplanıyor (%1/%2). Tüm kodlar geldiğinde güncel KTSM1'i yapıştırın ve 2. tura geçin.")
                      .arg(m_session.protxPubNonces.size()).arg(sortedPks.size());
        } else if (m_session.protxPartialSigs.value(m_session.myPubKey).isEmpty()) {
            msg = tr("Tüm 1. tur kodları hazır! '2. Tur: Kaydı Onayla (İmzala)' düğmesine basın ve KTSM1 kodunu paylaşın.");
        } else if (!allSigs) {
            msg = tr("Kısmi imzalar toplanıyor (%1/%2). Herkes imzaladığında koordinatör Masternode'u ağa kaydedecektir.")
                      .arg(m_session.protxPartialSigs.size()).arg(sortedPks.size());
        } else {
            msg = isCoord
                ? tr("Tüm ortak imzaları tamam! 'İmzaları Birleştir & MN'yi Kaydet' ile Masternode kaydını tamamlayın.")
                : tr("Tüm imzalar tamamlandı. Koordinatörün Masternode kaydını ağa göndermesini bekleyin.");
        }
    } else {
        msg = tr("Tüm ortaklar çevrimiçiyse 'Anında Çıkışı Hazırla' ve 2 turlu onayla beklemeden çıkabilirsiniz. Bir ortak kaybolursa aşağıdaki süre dolduğunda tek başınıza Acil CTV Çıkışı yapabilirsiniz.");
    }

    m_lblCoachText->setText(msg);
}

void SharedMNWizardDialog::syncAllViewsFromSession()
{
    m_syncingUi = true;
    syncStep0FromSession();
    syncStep1FromSession();
    syncStep2FromSession();
    syncStep3FromSession();
    syncStep4FromSession();
    m_syncingUi = false;
    syncHeaderAndFooter();
}

void SharedMNWizardDialog::syncStep0FromSession()
{
    const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
    if (m_btnRoleCoord) m_btnRoleCoord->setChecked(isCoord);
    if (m_btnRoleCoOwner) m_btnRoleCoOwner->setChecked(!isCoord);

    if (m_editMyPubKey) m_editMyPubKey->setText(m_session.myPubKey);
    if (m_editMyPayoutAddr) m_editMyPayoutAddr->setText(m_session.myPayoutAddress);

    if (m_paramCard) m_paramCard->setVisible(isCoord);
    if (m_coOwnerRulesCard) m_coOwnerRulesCard->setVisible(!isCoord);

    if (m_spinSlots) {
        const QSignalBlocker b(m_spinSlots);
        m_spinSlots->setValue(m_session.totalSlots);
        m_spinSlots->setEnabled(isCoord);
    }
    if (m_spinAdminM) {
        const QSignalBlocker b(m_spinAdminM);
        m_spinAdminM->setMaximum(m_session.totalSlots);
        m_spinAdminM->setValue(std::min(m_session.adminM, m_session.totalSlots));
        m_spinAdminM->setEnabled(isCoord);
    }
    const bool csvTimeBased = CsvLockIsTimeBased(m_session.csvLock);
    const quint32 csvUnits = CsvLockRawUnits(m_session.csvLock);
    if (m_spinCsvLock) {
        const QSignalBlocker b(m_spinCsvLock);
        m_spinCsvLock->setValue(static_cast<int>(std::min<quint32>(
            csvUnits, static_cast<quint32>(m_spinCsvLock->maximum()))));
        m_spinCsvLock->setEnabled(isCoord && !csvTimeBased);
    }
    const double csvDays = CsvBlocksToDays(m_session.csvLock);
    if (m_lblCsvDaysHint) {
        m_lblCsvDaysHint->setText(csvTimeBased
            ? tr("≈ %1 gün (zaman bazlı BIP-68)").arg(QString::number(csvDays, 'f', 1))
            : tr("≈ %1 gün").arg(QString::number(csvDays, 'f', 1)));
    }
    if (m_spinRefundFeeSat) {
        const QSignalBlocker b(m_spinRefundFeeSat);
        m_spinRefundFeeSat->setValue(static_cast<int>(m_session.refundFeeSat));
        m_spinRefundFeeSat->setEnabled(isCoord);
    }
    if (m_lblCollateralAmount) {
        m_lblCollateralAmount->setText(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.collateralSat));
    }
    const QString colStr = BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.collateralSat);
    const QString exitFeeStr = BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.refundFeeSat);
    const QString csvSpecStr = FormatCsvLockSpec(m_session.csvLock);
    if (m_lblParamPlanSummary) {
        m_lblParamPlanSummary->setText(
            tr("%1 ortak  •  Toplam teminat: %2  •  Acil kendi çekim süresi: %3 gün (%4)  •  Yönetici eşiği: %5/%6  •  Çıkış ücreti: %7")
                .arg(m_session.totalSlots)
                .arg(colStr)
                .arg(QString::number(csvDays, 'f', 1))
                .arg(csvSpecStr)
                .arg(std::min(m_session.adminM, m_session.totalSlots))
                .arg(m_session.totalSlots)
                .arg(exitFeeStr));
    }
    if (m_lblCoOwnerRulesSummary) {
        if (m_session.participants.isEmpty() && m_session.offerId.isEmpty()) {
            m_lblCoOwnerRulesSummary->setText(
                tr("Henüz bir davet paketi yüklenmedi. Koordinatörün gönderdiği KTSM1 veya Açık Teklif kodunu yapıştırdığınızda ortaklık planı ve kurallar burada salt okunur özetlenir."));
        } else {
            QString summary = tr("• Ortak sayısı: %1  •  Toplam teminat: %2\n"
                                 "• Acil kendi çekim kilidi: %3 gün (%4)  •  Yönetici eşiği: %5/%6\n"
                                 "• Çıkış işlem ücreti: %7")
                                  .arg(m_session.totalSlots)
                                  .arg(colStr)
                                  .arg(QString::number(csvDays, 'f', 1))
                                  .arg(csvSpecStr)
                                  .arg(std::min(m_session.adminM, m_session.totalSlots))
                                  .arg(m_session.totalSlots)
                                  .arg(exitFeeStr);
            if (!m_session.offerContact.trimmed().isEmpty()) {
                summary += QStringLiteral("\n") + tr("• Koordinatör iletişim notu: %1").arg(m_session.offerContact);
            }
            m_lblCoOwnerRulesSummary->setText(summary);
        }
    }
    auto expectedPresetShares = [](int n) -> QVector<int> {
        if (n == 5) return {2000, 2000, 2000, 2000, 2000};
        if (n == 4) return {2500, 2500, 2500, 2500};
        if (n == 3) return {3400, 3300, 3300};
        return {5000, 5000};
    };
    for (QPushButton* pb : m_presetButtons) {
        const QSignalBlocker b(pb);
        const int n = pb->property("smwPresetSlots").toInt();
        pb->setEnabled(isCoord);
        pb->setChecked(m_session.totalSlots == n && m_session.slotSharesBps == expectedPresetShares(n));
    }
    if (m_btnManualAddToggle) {
        m_btnManualAddToggle->setVisible(isCoord);
    }
    if (m_addParticipantWrap) {
        m_addParticipantWrap->setVisible(isCoord && m_btnManualAddToggle && m_btnManualAddToggle->isChecked());
    }

    if (m_tblParticipants) {
        m_tblParticipants->setRowCount(0);
        int sumBps = 0;
        for (int i = 0; i < m_session.participants.size(); ++i) {
            const SharedMNParticipantEntry& p = m_session.participants[i];
            sumBps += p.shareBps;
            const int row = m_tblParticipants->rowCount();
            m_tblParticipants->insertRow(row);
            QTableWidgetItem* idxItem = new QTableWidgetItem(QString::number(i + 1));
            idxItem->setTextAlignment(Qt::AlignCenter);
            m_tblParticipants->setItem(row, 0, idxItem);

            QTableWidgetItem* pkItem = new QTableWidgetItem(p.pubkey);
            pkItem->setFont(MonoFont());
            m_tblParticipants->setItem(row, 1, pkItem);

            QTableWidgetItem* payItem = new QTableWidgetItem(p.payoutAddress);
            payItem->setFont(MonoFont());
            m_tblParticipants->setItem(row, 2, payItem);

            QWidget* pctWrap = new QWidget(m_tblParticipants);
            QHBoxLayout* pctLay = new QHBoxLayout(pctWrap);
            pctLay->setContentsMargins(0, 0, 0, 0);
            pctLay->setSpacing(0);
            pctLay->setAlignment(Qt::AlignCenter);
            QDoubleSpinBox* pctSpin = new QDoubleSpinBox(pctWrap);
            pctSpin->setRange(20.0, 100.0);
            pctSpin->setDecimals(2);
            pctSpin->setSingleStep(1.0);
            pctSpin->setValue(p.shareBps / 100.0);
            pctSpin->setEnabled(isCoord);
            pctSpin->setSuffix(QStringLiteral(" %"));
            pctSpin->setProperty("smwTableSpin", true);
            pctSpin->setFixedSize(92, 26);
            connect(pctSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, i](double val) {
                if (m_syncingUi || i < 0 || i >= m_session.participants.size()) return;
                const int newBps = static_cast<int>(std::llround(val * 100.0));
                m_session.participants[i].shareBps = newBps;
                if (i < m_session.slotSharesBps.size()) {
                    m_session.slotSharesBps[i] = newBps;
                }
                m_session.vault.verifiedLocally = false;
                persistSession();
                syncAllViewsFromSession();
            });
            pctLay->addWidget(pctSpin);
            m_tblParticipants->setCellWidget(row, 3, pctWrap);
            m_tblParticipants->setItem(row, 4, new QTableWidgetItem(p.label));

            if (isCoord) {
                QWidget* delWrap = new QWidget(m_tblParticipants);
                QHBoxLayout* delLay = new QHBoxLayout(delWrap);
                delLay->setContentsMargins(0, 0, 0, 0);
                delLay->setSpacing(0);
                delLay->setAlignment(Qt::AlignCenter);
                QPushButton* btnDel = new QPushButton(tr("Kaldır"), delWrap);
                btnDel->setProperty("smwTableBtn", true);
                btnDel->setFixedSize(90, 26);
                btnDel->setCursor(Qt::PointingHandCursor);
                connect(btnDel, &QPushButton::clicked, this, [this, i]() {
                    if (i < 0 || i >= m_session.participants.size()) return;
                    m_session.participants.removeAt(i);
                    m_session.vault.verifiedLocally = false;
                    persistSession();
                    syncAllViewsFromSession();
                });
                delLay->addWidget(btnDel);
                m_tblParticipants->setCellWidget(row, 5, delWrap);
            } else {
                m_tblParticipants->setItem(row, 5, new QTableWidgetItem(p.pubkey == m_session.myPubKey ? tr("Ben") : tr("Ortak")));
            }
        }
        if (m_lblShareSumStatus) {
            const bool sumOk = (sumBps == 10000 && m_session.participants.size() >= 2);
            const QString pctStr = QString::number(sumBps / 100.0, 'f', (sumBps % 100 == 0) ? 0 : 2);
            m_lblShareSumStatus->setText(sumOk
                ? tr("✓ Toplam pay: %1 — %2/%3 katılımcı hazır.").arg(tr("%100")).arg(m_session.participants.size()).arg(m_session.totalSlots)
                : tr("Katılımcı: %1/%2 | Toplam pay: %%3 / %4").arg(m_session.participants.size()).arg(m_session.totalSlots).arg(pctStr, tr("%100")));
        }
    }

    if (m_grpPublishOffer) {
        m_grpPublishOffer->setVisible(isCoord);
        if (!m_session.offerId.isEmpty() || !m_session.offerPackage.isEmpty()) {
            const QSignalBlocker b(m_grpPublishOffer);
            m_grpPublishOffer->setChecked(true);
        }
        if (m_offerBodyWrap) {
            m_offerBodyWrap->setVisible(m_grpPublishOffer->isChecked());
        }
        if (m_editOfferContact) {
            const QSignalBlocker b(m_editOfferContact);
            m_editOfferContact->setText(m_session.offerContact);
        }
        if (m_editOfferPackageOut) m_editOfferPackageOut->setText(m_session.offerPackage);
        if (m_btnCopyOfferPkg) m_btnCopyOfferPkg->setEnabled(!m_session.offerPackage.isEmpty());
        if (m_btnSaveOfferFile) m_btnSaveOfferFile->setEnabled(!m_session.offerPackage.isEmpty());
        if (m_spinOfferOpenSlots) {
            m_spinOfferOpenSlots->setMaximum(std::max(1, m_session.totalSlots - 1));
        }
        if (m_chkOfferFilled) {
            const QSignalBlocker b(m_chkOfferFilled);
            m_chkOfferFilled->setChecked(m_session.offerFilled);
        }
    }
}

void SharedMNWizardDialog::syncStep1FromSession()
{
    if (m_lblVaultParamsSummary) {
        const QString sum = tr("%1 ortak  •  Acil çıkış kilidi: %2 gün (%3)  •  Yönetici eşiği: %4/%5  •  Teminat: %6  •  Çıkış ücreti: %7 sat")
                                .arg(m_session.participants.size())
                                .arg(QString::number(CsvBlocksToDays(m_session.csvLock), 'f', 1))
                                .arg(FormatCsvLockSpec(m_session.csvLock))
                                .arg(m_session.adminM)
                                .arg(m_session.participants.size())
                                .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.collateralSat))
                                .arg(m_session.refundFeeSat);
        m_lblVaultParamsSummary->setText(sum);
    }
    if (m_editVaultTaprootAddr) m_editVaultTaprootAddr->setText(m_session.vault.taprootAddress);
    if (m_editVaultOwnerPubKey) m_editVaultOwnerPubKey->setText(m_session.vault.ownerPubKey);
    if (m_editVaultMerkleRoot) m_editVaultMerkleRoot->setText(m_session.vault.merkleRoot);
    if (m_editVaultCtvHash) m_editVaultCtvHash->setText(m_session.vault.ctvRefundHash);
    if (m_btnCreateVault) {
        m_btnCreateVault->setEnabled(m_session.role == SharedMNRole::Coordinator);
    }
    if (m_btnVerifyVault) {
        m_btnVerifyVault->setEnabled(m_session.vault.isPopulated() && !m_session.vault.taprootAddress.isEmpty());
    }
    if (m_lblVaultVerifyStatus) {
        const bool light = isLightTheme();
        if (isVaultVerifiedLocally()) {
            m_lblVaultVerifyStatus->setStyleSheet(QStringLiteral("font-weight: 600; color: %1;").arg(light ? QStringLiteral("#059669") : QStringLiteral("#6EE7B7")));
            m_lblVaultVerifyStatus->setText(tr("✓ Yerel düğümde doğrulandı: Ortak kasa adresi, CTV iade planı ve %1/%2 yönetici yaprağı eşleşti.")
                                                .arg(m_session.adminM)
                                                .arg(m_session.participants.size()));
        } else if (m_session.vault.isPopulated()) {
            m_lblVaultVerifyStatus->setStyleSheet(QStringLiteral("font-weight: 600; color: %1;").arg(light ? QStringLiteral("#D97706") : QStringLiteral("#FBBF24")));
            m_lblVaultVerifyStatus->setText(tr("⏳ Kasa adresi yüklendi ancak henüz kendi cüzdanınızda doğrulanmadı. 'Kasayı Bağımsız Doğrula' düğmesine basın."));
        } else {
            m_lblVaultVerifyStatus->setStyleSheet(QStringLiteral("color: %1;").arg(light ? QStringLiteral("#64748B") : QStringLiteral("#94A3B8")));
            m_lblVaultVerifyStatus->setText(tr("Henüz kasa adresi oluşturulmadı."));
        }
    }
}

void SharedMNWizardDialog::syncStep2FromSession()
{
    const int myIdx = m_session.findParticipantIndex(m_session.myPubKey);
    if (myIdx >= 0) {
        const SharedMNParticipantEntry& me = m_session.participants[myIdx];
        if (m_editMyChangeAddr && m_editMyChangeAddr->text().isEmpty() && !me.changeAddress.isEmpty()) {
            m_editMyChangeAddr->setText(me.changeAddress);
        }
    }
    updateComputedMyChange();

    if (m_tblFundingStatus) {
        m_tblFundingStatus->setRowCount(0);
        int fundedCount = 0;
        int signedCount = 0;
        for (const SharedMNParticipantEntry& p : m_session.participants) {
            if (p.hasFundingInput()) ++fundedCount;
            if (m_session.partialPsbts.contains(p.pubkey) && !m_session.partialPsbts.value(p.pubkey).isEmpty()) {
                ++signedCount;
            }
            const int r = m_tblFundingStatus->rowCount();
            m_tblFundingStatus->insertRow(r);
            m_tblFundingStatus->setItem(r, 0, new QTableWidgetItem(p.pubkey.left(12) + QStringLiteral("...")));
            m_tblFundingStatus->setItem(r, 1, new QTableWidgetItem(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.shareAmountForBps(p.shareBps))));
            m_tblFundingStatus->setItem(r, 2, new QTableWidgetItem(p.hasFundingInput()
                ? QStringLiteral("%1:%2 (%3)").arg(p.fundingTxid.left(10)).arg(p.fundingVout).arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, p.fundingAmountSat))
                : tr("Bekleniyor")));
            m_tblFundingStatus->setItem(r, 3, new QTableWidgetItem(p.changeAmountSat > 0
                ? QStringLiteral("%1 (%2)").arg(p.changeAddress.left(12)).arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, p.changeAmountSat))
                : tr("Yok")));
            const bool hasSig = !m_session.partialPsbts.value(p.pubkey).isEmpty();
            m_tblFundingStatus->setItem(r, 4, new QTableWidgetItem(hasSig ? tr("✓ İmzalı") : tr("Bekliyor")));
        }

        const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
        const bool allFunded = (!m_session.participants.isEmpty() && fundedCount == m_session.participants.size());
        const bool allSigned = (!m_session.participants.isEmpty() && signedCount == m_session.participants.size());
        if (m_btnBuildPsbt) {
            m_btnBuildPsbt->setVisible(isCoord);
            m_btnBuildPsbt->setEnabled(isCoord && isVaultVerifiedLocally() && allFunded);
        }
        if (m_btnAuditPsbt) {
            m_btnAuditPsbt->setEnabled(!m_session.psbtBase64.trimmed().isEmpty() && isVaultVerifiedLocally());
        }
        if (m_session.psbtBase64 != m_auditedPsbtSnapshot) {
            m_psbtAuditPassed = false;
        }
        if (m_btnSignPsbt) {
            m_btnSignPsbt->setEnabled(m_psbtAuditPassed && !m_session.psbtBase64.trimmed().isEmpty() && isVaultVerifiedLocally());
        }
        if (m_btnFinalizeBroadcastPsbt) {
            m_btnFinalizeBroadcastPsbt->setVisible(isCoord);
            m_btnFinalizeBroadcastPsbt->setEnabled(isCoord && allSigned && m_session.colTxid.isEmpty());
        }
    }

    if (m_editColOutpoint) {
        m_editColOutpoint->setText(!m_session.colTxid.isEmpty() && m_session.colVout >= 0
            ? QStringLiteral("%1:%2").arg(m_session.colTxid).arg(m_session.colVout)
            : QString());
    }
    if (m_btnCheckColConfs) {
        m_btnCheckColConfs->setEnabled(!m_session.colTxid.isEmpty() && m_session.colVout >= 0);
    }
    if (m_progColConfs && m_lblColConfsStatus) {
        if (m_session.colTxid.isEmpty()) {
            m_progColConfs->setValue(0);
            m_lblColConfsStatus->setText(tr("Teminat TX henüz yayınlanmadı."));
        } else if (m_colConfs < 0) {
            m_progColConfs->setValue(0);
            m_lblColConfsStatus->setText(tr("Teminat TX yayınlandı (%1:%2) — onay durumu bekleniyor.").arg(m_session.colTxid.left(12)).arg(m_session.colVout));
        } else {
            m_progColConfs->setValue(std::min(REQUIRED_COLLATERAL_CONFS, m_colConfs));
            m_lblColConfsStatus->setText(m_colConfs >= REQUIRED_COLLATERAL_CONFS
                ? tr("✓ Onaylar: %1 / %2 — MuSig2 ProRegTx kaydına geçilebilir!").arg(m_colConfs).arg(REQUIRED_COLLATERAL_CONFS)
                : tr("⏳ Onaylar: %1 / %2 blok bekleniyor...").arg(m_colConfs).arg(REQUIRED_COLLATERAL_CONFS));
        }
    }
}

namespace {
void SyncMuSig2StatusTable(QTableWidget* tbl,
                           const QStringList& sortedKeys,
                           const QMap<QString, QString>& nonces,
                           const QMap<QString, QString>& partialSigs,
                           const QString& myPubKey)
{
    if (!tbl) return;
    tbl->setRowCount(0);
    for (const QString& pk : sortedKeys) {
        const int r = tbl->rowCount();
        tbl->insertRow(r);
        const QString label = (pk == myPubKey) ? QStringLiteral("%1... (Ben)").arg(pk.left(12)) : QStringLiteral("%1...").arg(pk.left(12));
        tbl->setItem(r, 0, new QTableWidgetItem(label));
        tbl->setItem(r, 1, new QTableWidgetItem(nonces.value(pk).isEmpty() ? QObject::tr("Bekleniyor") : QObject::tr("✓ Alındı")));
        tbl->setItem(r, 2, new QTableWidgetItem(partialSigs.value(pk).isEmpty() ? QObject::tr("Bekleniyor") : QObject::tr("✓ İmzalı")));
    }
}
} // namespace

QStringList SharedMNWizardDialog::sortedMuSig2PubKeys() const
{
    if (!m_session.vault.musig2PubKeys.isEmpty()) {
        return m_session.vault.musig2PubKeys;
    }
    QStringList keys;
    for (const auto& p : m_session.participants) {
        keys.append(p.pubkey.trimmed().toLower());
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

void SharedMNWizardDialog::syncStep3FromSession()
{
    const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
    const QStringList sortedPks = sortedMuSig2PubKeys();
    const bool hasDraft = !m_session.protx.keyPathMsgHash.isEmpty() && !m_session.protx.txHex.isEmpty();
    const bool allNonces = (!sortedPks.isEmpty() && m_session.protxPubNonces.size() == sortedPks.size());
    const bool allSigs = (!sortedPks.isEmpty() && m_session.protxPartialSigs.size() == sortedPks.size());
    const bool hasActiveProtxNonce = (!m_session.activeNonceHandle.isEmpty() &&
                                      !m_session.protx.keyPathMsgHash.isEmpty() &&
                                      m_session.activeNonceContext == (QStringLiteral("protx:") + m_session.protx.keyPathMsgHash));

    if (m_editProtxService && m_editProtxService->text().isEmpty() && !m_session.protx.service.isEmpty()) {
        m_editProtxService->setText(m_session.protx.service);
    }
    if (m_editProtxOpBlsPub && m_editProtxOpBlsPub->text().isEmpty() && !m_session.protx.opBlsPub.isEmpty()) {
        m_editProtxOpBlsPub->setText(m_session.protx.opBlsPub);
    }
    if (m_editProtxOpBlsPoP && m_editProtxOpBlsPoP->text().isEmpty() && !m_session.protx.opBlsPoP.isEmpty()) {
        m_editProtxOpBlsPoP->setText(m_session.protx.opBlsPoP);
    }
    if (m_editProtxVoteAddr && m_editProtxVoteAddr->text().isEmpty() && !m_session.protx.voteAddr.isEmpty()) {
        m_editProtxVoteAddr->setText(m_session.protx.voteAddr);
    }
    if (m_spinProtxOpRewardPct && m_session.protx.opRewardBps > 0 &&
        std::llround(m_spinProtxOpRewardPct->value() * 100.0) == 0) {
        m_spinProtxOpRewardPct->setValue(m_session.protx.opRewardBps / 100.0);
    }
    if (m_editProtxMsgHash) m_editProtxMsgHash->setText(m_session.protx.keyPathMsgHash);
    if (m_editProtxHashOut) m_editProtxHashOut->setText(m_session.protx.proTxHash);

    SyncMuSig2StatusTable(m_tblProtxMuSig2, sortedPks, m_session.protxPubNonces, m_session.protxPartialSigs, m_session.myPubKey);

    if (m_btnProtxPrepare) {
        m_btnProtxPrepare->setVisible(isCoord);
        m_btnProtxPrepare->setEnabled(isCoord && !m_session.colTxid.isEmpty() && m_session.colVout >= 0 && m_session.protx.proTxHash.isEmpty());
    }
    if (m_btnProtxRound1) {
        m_btnProtxRound1->setEnabled(hasDraft && !m_session.myPubKey.isEmpty() &&
                                     m_session.protxPubNonces.value(m_session.myPubKey).isEmpty());
    }
    if (m_btnStep3Round2) {
        m_btnStep3Round2->setEnabled(hasDraft && allNonces && hasActiveProtxNonce);
    }
    if (m_btnProtxResetRounds) {
        m_btnProtxResetRounds->setEnabled(hasDraft && (!m_session.protxPubNonces.isEmpty() || !m_session.activeNonceHandle.isEmpty()));
    }
    if (m_btnProtxBroadcast) {
        m_btnProtxBroadcast->setVisible(isCoord);
        m_btnProtxBroadcast->setEnabled(isCoord && hasDraft && allSigs && m_session.protx.proTxHash.isEmpty());
    }
    if (m_btnProtxRefreshInfo) {
        m_btnProtxRefreshInfo->setEnabled(!m_session.protx.proTxHash.trimmed().isEmpty());
    }

    // Operator Rotation sub-tab sync
    if (m_editRotProTxHash && m_editRotProTxHash->text().isEmpty()) {
        m_editRotProTxHash->setText(!m_session.rotation.proTxHash.isEmpty() ? m_session.rotation.proTxHash : m_session.protx.proTxHash);
    }
    if (m_editRotOpBlsPub && m_editRotOpBlsPub->text().isEmpty() && !m_session.rotation.newOpBlsPub.isEmpty()) {
        m_editRotOpBlsPub->setText(m_session.rotation.newOpBlsPub);
    }
    if (m_editRotOpBlsPoP && m_editRotOpBlsPoP->text().isEmpty() && !m_session.rotation.newOpBlsPoP.isEmpty()) {
        m_editRotOpBlsPoP->setText(m_session.rotation.newOpBlsPoP);
    }
    if (m_editRotVoteAddr && m_editRotVoteAddr->text().isEmpty() && !m_session.rotation.newVoteAddr.isEmpty()) {
        m_editRotVoteAddr->setText(m_session.rotation.newVoteAddr);
    }
    int rotSigCount = 0;
    for (const QString& s : m_session.rotation.leafSignatures) {
        if (!s.trimmed().isEmpty()) ++rotSigCount;
    }
    const bool hasRotDraft = !m_session.rotation.signHash.isEmpty() && !m_session.rotation.txHex.isEmpty();
    if (m_lblRotProgress) {
        m_lblRotProgress->setText(hasRotDraft
            ? tr("Yönetici Tapscript imzaları: %1 / %2 (leafHash: %3)")
                  .arg(rotSigCount)
                  .arg(m_session.adminM)
                  .arg(m_session.rotation.leafHash.left(12))
            : tr("Aktif Shared MN üzerinde %1-of-%2 yönetici yaprağı ile yeni operatör anahtarı atamak için önce hazırlayın.")
                  .arg(m_session.adminM)
                  .arg(m_session.participants.size()));
    }
    if (m_btnRotPrepare) {
        m_btnRotPrepare->setVisible(isCoord);
        m_btnRotPrepare->setEnabled(isCoord && !m_session.vault.leaf1ScriptHex.isEmpty());
    }
    if (m_btnRotSignLeaf) {
        m_btnRotSignLeaf->setEnabled(hasRotDraft && !m_session.vault.leaf1ScriptHex.isEmpty() &&
                                     !m_session.vault.leaf1ControlBlockHex.isEmpty() && !m_session.myPubKey.isEmpty());
    }
    if (m_btnRotBroadcast) {
        m_btnRotBroadcast->setVisible(isCoord);
        m_btnRotBroadcast->setEnabled(isCoord && hasRotDraft && rotSigCount >= m_session.adminM);
    }
}

void SharedMNWizardDialog::syncStep4FromSession()
{
    const bool isCoord = (m_session.role == SharedMNRole::Coordinator);
    const QStringList sortedPks = sortedMuSig2PubKeys();
    const bool hasCoopDraft = !m_session.coopExit.keyPathMsgHash.isEmpty() && !m_session.coopExit.txHex.isEmpty();
    const bool allNonces = (!sortedPks.isEmpty() && m_session.coopPubNonces.size() == sortedPks.size());
    const bool allSigs = (!sortedPks.isEmpty() && m_session.coopPartialSigs.size() == sortedPks.size());
    const bool hasActiveCoopNonce = (!m_session.activeNonceHandle.isEmpty() &&
                                     !m_session.coopExit.keyPathMsgHash.isEmpty() &&
                                     m_session.activeNonceContext == (QStringLiteral("coop:") + m_session.coopExit.keyPathMsgHash));

    if (m_btnCoopBuild) {
        m_btnCoopBuild->setVisible(isCoord);
        m_btnCoopBuild->setEnabled(isCoord && !m_session.colTxid.isEmpty() && m_session.colVout >= 0 && m_session.vault.isPopulated());
    }
    if (m_editCoopMsgHash) m_editCoopMsgHash->setText(m_session.coopExit.keyPathMsgHash);
    if (m_editCoopTxidOut && !m_session.coopExit.txid.isEmpty() && hasCoopDraft) {
        m_editCoopTxidOut->setPlaceholderText(tr("Hazırlandı: %1 (yayın bekleniyor)").arg(m_session.coopExit.txid.left(12)));
    }
    if (m_tblCoopOutputs && m_tblCoopOutputs->rowCount() == 0 && !m_session.participants.isEmpty()) {
        for (const auto& p : m_session.participants) {
            const int r = m_tblCoopOutputs->rowCount();
            m_tblCoopOutputs->insertRow(r);
            m_tblCoopOutputs->setItem(r, 0, new QTableWidgetItem(p.payoutAddress));
            m_tblCoopOutputs->setItem(r, 1, new QTableWidgetItem(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.exitPayoutForBps(p.shareBps))));
        }
    }

    SyncMuSig2StatusTable(m_tblCoopMuSig2, sortedPks, m_session.coopPubNonces, m_session.coopPartialSigs, m_session.myPubKey);

    if (m_btnCoopRound1) {
        m_btnCoopRound1->setEnabled(hasCoopDraft && !m_session.myPubKey.isEmpty() &&
                                    m_session.coopPubNonces.value(m_session.myPubKey).isEmpty());
    }
    if (m_btnCoopRound2) {
        m_btnCoopRound2->setEnabled(hasCoopDraft && allNonces && hasActiveCoopNonce);
    }
    if (m_btnCoopResetRounds) {
        m_btnCoopResetRounds->setEnabled(hasCoopDraft && (!m_session.coopPubNonces.isEmpty() || hasActiveCoopNonce));
    }
    if (m_btnCoopBroadcast) {
        m_btnCoopBroadcast->setVisible(isCoord);
        m_btnCoopBroadcast->setEnabled(isCoord && hasCoopDraft && allSigs);
    }

    const bool csvTimeBased = CsvLockIsTimeBased(m_session.csvLock);
    const int csvUnits = std::max(1, static_cast<int>(CsvLockRawUnits(m_session.csvLock)));
    const qint64 csvTargetSecs = static_cast<qint64>(csvUnits) * 512LL;
    const int confsShown = std::max(0, m_colConfs);
    const qint64 elapsedSecs = std::max<qint64>(0, m_colElapsedCsvSeconds);
    const int elapsedUnits = static_cast<int>(elapsedSecs / 512LL);
    if (m_progCtvCsvConfs) {
        m_progCtvCsvConfs->setRange(0, csvUnits);
        m_progCtvCsvConfs->setValue(csvTimeBased ? std::min(csvUnits, elapsedUnits) : std::min(csvUnits, confsShown));
    }
    const bool ctvMature = (!m_session.colTxid.isEmpty() && m_session.colVout >= 0 &&
                            (csvTimeBased
                                ? (m_colConfs > 0 && m_colElapsedCsvSeconds >= csvTargetSecs)
                                : (m_colConfs >= csvUnits)));
    if (m_lblCtvCsvStatus) {
        if (m_session.colTxid.isEmpty() || m_session.colVout < 0) {
            m_lblCtvCsvStatus->setText(tr("Teminat outpoint henüz tanımlı değil."));
        } else if (m_colConfs < 0) {
            m_lblCtvCsvStatus->setText(tr("Onay durumu kontrol edilmedi ('Onay Sayısını Yenile' düğmesine basın)."));
        } else if (ctvMature) {
            m_lblCtvCsvStatus->setText(csvTimeBased
                ? tr("✓ Zaman bazlı CSV kilidi doldu (%1 gün, %2 onay) — Acil CTV Çıkışı aktif!")
                      .arg(QString::number(CsvBlocksToDays(m_session.csvLock), 'f', 1))
                      .arg(m_colConfs)
                : tr("✓ CSV kilidi doldu: %1 / %2 onay — Acil CTV Çıkışı aktif!")
                      .arg(m_colConfs)
                      .arg(csvUnits));
        } else if (csvTimeBased) {
            const qint64 remSecs = std::max<qint64>(0, csvTargetSecs - elapsedSecs);
            const double remDays = static_cast<double>(remSecs) / 86400.0;
            m_lblCtvCsvStatus->setText(tr("⏳ Zaman bazlı CSV Kilit Sayacı: %1 / %2 gün (%3 onay, kalan ≈ %4 gün)")
                                           .arg(QString::number(static_cast<double>(elapsedSecs) / 86400.0, 'f', 1))
                                           .arg(QString::number(CsvBlocksToDays(m_session.csvLock), 'f', 1))
                                           .arg(m_colConfs)
                                           .arg(QString::number(remDays, 'f', 1)));
        } else {
            const int rem = csvUnits - m_colConfs;
            const double remDays = CsvBlocksToDays(static_cast<quint32>(rem));
            m_lblCtvCsvStatus->setText(tr("⏳ CSV Kilit Sayacı: %1 / %2 onay (kalan: %3 blok ≈ %4 gün)")
                                           .arg(m_colConfs)
                                           .arg(csvUnits)
                                           .arg(rem)
                                           .arg(QString::number(remDays, 'f', 1)));
        }
    }
    if (m_btnCtvRefreshConfs) {
        m_btnCtvRefreshConfs->setEnabled(!m_session.colTxid.isEmpty() && m_session.colVout >= 0);
    }
    if (m_btnStep4CtvExit) {
        m_btnStep4CtvExit->setEnabled(ctvMature);
    }
}

void SharedMNWizardDialog::onPastePackageClicked()
{
    QString initial;
    if (QClipboard* cb = QApplication::clipboard()) {
        const QString clip = cb->text().trimmed();
        if (clip.startsWith(QStringLiteral("KTSM1:")) || clip.startsWith(QStringLiteral("KTSMOFFER1:"))) {
            initial = clip;
        }
    }
    QString rawText;
    if (!PromptPastePackageText(this, initial, rawText)) return;
    handleIncomingPackageText(rawText, tr("Pano"));
}

void SharedMNWizardDialog::onLoadFileClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Shared MN Paket / Teklif Dosyası Aç"), QString(), tr("KristaTech Shared MN (*.ktsm *.txt);;Tümü (*.*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setBanner(tr("Dosya açılamadı: %1").arg(path), BannerTone::Error);
        return;
    }
    if (f.size() > SharedMNSession::MAX_PACKAGE_BYTES) {
        setBanner(tr("Dosya boyut sınırını (512 KiB) aşıyor."), BannerTone::Error);
        return;
    }
    const QString rawText = QString::fromUtf8(f.readAll()).trimmed();
    handleIncomingPackageText(rawText, QFileInfo(path).fileName());
}

void SharedMNWizardDialog::onCopyPackageClicked()
{
    QString err;
    const QString pkg = m_session.encodePackage(&err);
    if (pkg.isEmpty()) {
        setBanner(tr("KTSM1 paketi oluşturulamadı: %1").arg(err), BannerTone::Error);
        return;
    }
    GUIUtil::setSensitiveClipboard(pkg);
    setBanner(tr("KTSM1 oturum paketi panoya kopyalandı (60 sn içinde otomatik temizlenir)."), BannerTone::Success);
}

void SharedMNWizardDialog::onSaveFileClicked()
{
    QString err;
    const QString pkg = m_session.encodePackage(&err);
    if (pkg.isEmpty()) {
        setBanner(tr("KTSM1 paketi oluşturulamadı: %1").arg(err), BannerTone::Error);
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("KTSM1 Oturum Paketini Kaydet"),
        QStringLiteral("sharedmn_%1.ktsm").arg(m_session.sessionId.left(8)),
        tr("KristaTech Shared MN (*.ktsm)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setBanner(tr("Dosyaya yazılamadı: %1").arg(path), BannerTone::Error);
        return;
    }
    f.write(pkg.toUtf8());
    setBanner(tr("KTSM1 paketi kaydedildi: %1").arg(QFileInfo(path).fileName()), BannerTone::Success);
}

void SharedMNWizardDialog::onQuickGuideClicked()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Paylaşımlı Masternode — Hızlı Rehber"));
    dlg.setMinimumSize(640, 500);
    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(12);

    const bool light = isLightTheme();
    dlg.setStyleSheet(QStringLiteral(
        "QDialog { background-color: %1; color: %2; }"
        "QLabel { color: %2; font-size: 13px; }"
        "QPushButton { background-color: %3; color: #FFFFFF; border: none; border-radius: 7px; padding: 7px 16px; min-height: 28px; font-size: 13px; font-weight: 600; }"
        "QPushButton:hover { background-color: %4; }"
    ).arg(light ? QStringLiteral("#F8FAFC") : QStringLiteral("#0B1120"),
          light ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9"),
          light ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
          light ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2")));

    QLabel* title = new QLabel(tr("Paylaşımlı Masternode Nasıl Çalışır? (5 Adım)"), &dlg);
    title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
    lay->addWidget(title);

    QLabel* body = new QLabel(
        tr("<b>1. Rolünüzü Seçin ve Kimlik Oluşturun:</b><br>"
           "• <b>Koordinatör:</b> Ortak sayısını ve payları (%) seçer, KTSM1 davet kodunu ortaklara gönderir ve herkesin kodlarını birleştirir.<br>"
           "• <b>Eş-Sahip:</b> Koordinatörden gelen KTSM1 (veya Açık Teklif) kodunu yapıştırır, kimliğini oluşturur ve kendi kodunu koordinatöre yollar.<br><br>"
           "<b>2. Ortak Kasa Adresi (Taproot + CTV):</b><br>"
           "Herkesin anahtarlarından tek bir ortak Taproot adresi türetilir. Her ortak kendi cüzdanında <i>Kasayı Bağımsız Doğrula</i> diyerek aynı adresi teyit eder.<br><br>"
           "<b>3. Ortak Ödeme (PSBT Fonlama):</b><br>"
           "Her ortak kendi payı kadar UTXO seçer. Koordinatör ortak ödemeyi hazırlar; her katılımcı tutarı bağımsız denetleyip yalnızca kendi payını imzalar.<br><br>"
           "<b>4. Masternode Kaydı (2 Turlu Güvenli İmza):</b><br>"
           "15 blok onayı dolunca 1. tur güvenlik kodları ve 2. tur imzalar toplanır. <i>Uyarı: 1. Tur → 2. Tur tamamlanana kadar pencereyi kapatmayın!</i><br><br>"
           "<b>5. Çıkış ve Güvenlik Güvencesi:</b><br>"
           "Ortaklar isterse beklemeksizin ortaklaşa çıkabilir; bir ortak kaybolursa bekleme süresi dolduğunda her katılımcı tek başına Acil CTV Çıkışı ile parasını geri alabilir.<br><br>"
           "<i>Güvenlik Notu: KTSM1 ve KTSMOFFER1 kodları gizli anahtar (private key) veya seed içermez — sohbet uygulamaları üzerinden güvenle paylaşılabilir.</i>"),
        &dlg);
    body->setWordWrap(true);
    body->setTextFormat(Qt::RichText);
    lay->addWidget(body, 1);

    QHBoxLayout* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    QPushButton* btnClose = new QPushButton(tr("Anladım, Kapat"), &dlg);
    btnClose->setCursor(Qt::PointingHandCursor);
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(btnClose);
    lay->addLayout(btnRow);

    dlg.exec();
}

bool SharedMNWizardDialog::handleIncomingPackageText(const QString& rawText, const QString& sourceLabel)
{
    const QString trimmed = rawText.trimmed();
    if (trimmed.startsWith(QStringLiteral("KTSMOFFER1:"))) {
        setBusy(true, tr("Açık teklif doğrulanıyor ve içe aktarılıyor..."));
        QPointer<SharedMNWizardDialog> self(this);
        m_controller->importOffer(trimmed, [self, trimmed](bool ok, const UniValue& res, const QString& err) {
            if (!self) return;
            self->setBusy(false);
            if (!ok || !res.isObject()) {
                self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
                return;
            }
            const UniValue& offerObj = find_value(res, "offer");
            self->prefillFromOffer(offerObj, trimmed);
        });
        return true;
    }

    SharedMNSession incoming;
    QString err;
    if (!SharedMNSession::decodePackage(trimmed, SharedMNSession::activeChainNetworkId(), incoming, err)) {
        setBanner(tr("Geçersiz paket (%1): %2").arg(sourceLabel, err), BannerTone::Error);
        return false;
    }
    applyIncomingSession(incoming, sourceLabel);
    return true;
}

void SharedMNWizardDialog::applyIncomingSession(const SharedMNSession& incoming, const QString& sourceLabel)
{
    const bool sameSession = (incoming.sessionId == m_session.sessionId);
    const bool openOfferCoordMerge =
        (!sameSession &&
         m_session.role == SharedMNRole::Coordinator &&
         !m_session.offerId.isEmpty() &&
         incoming.offerId == m_session.offerId);
    const bool openOfferCoOwnerAdopt =
        (!sameSession &&
         m_session.role == SharedMNRole::CoOwner &&
         !m_session.offerId.isEmpty() &&
         incoming.offerId == m_session.offerId &&
         !m_session.myPubKey.isEmpty() &&
         incoming.isParticipant(m_session.myPubKey) &&
         incoming.participants.size() >= m_session.participants.size());

    if (sameSession) {
        QString err;
        if (!m_session.mergeIncomingPackage(incoming, err)) {
            setBanner(tr("Paket birleştirilemedi: %1").arg(err), BannerTone::Error);
            return;
        }
    } else if (openOfferCoordMerge) {
        if (incoming.csvLock != m_session.csvLock || incoming.adminM != m_session.adminM ||
            incoming.totalSlots != m_session.totalSlots || incoming.collateralSat != m_session.collateralSat ||
            incoming.refundFeeSat != m_session.refundFeeSat) {
            setBanner(tr("Katılımcı paketindeki kasa parametreleri teklifle uyuşmuyor."), BannerTone::Error);
            return;
        }
        int added = 0;
        for (const SharedMNParticipantEntry& p : incoming.participants) {
            if (m_session.findParticipantIndex(p.pubkey) >= 0) continue;
            if (m_session.participants.size() >= m_session.totalSlots) {
                setBanner(tr("Oturum slotları zaten doldu (%1/%2).").arg(m_session.participants.size()).arg(m_session.totalSlots), BannerTone::Warning);
                return;
            }
            SharedMNParticipantEntry assigned = p;
            const int slotIdx = m_session.participants.size();
            if (slotIdx < m_session.slotSharesBps.size()) {
                assigned.shareBps = m_session.slotSharesBps[slotIdx];
            }
            m_session.participants.append(assigned);
            ++added;
        }
        if (m_session.participants.size() >= m_session.totalSlots) {
            m_session.offerFilled = true;
        }
        m_session.vault.verifiedLocally = false;
        setBanner(tr("Teklifinize %1 yeni eş-sahip eklendi (%2/%3). Tüm slotlar dolduğunda güncel KTSM1 paketini kopyalayıp eş-sahiplere gönderin.")
                      .arg(added)
                      .arg(m_session.participants.size())
                      .arg(m_session.totalSlots),
                  BannerTone::Success);
    } else if (openOfferCoOwnerAdopt) {
        const QString savedPub = m_session.myPubKey;
        const QString savedPayout = m_session.myPayoutAddress;
        const QString savedOfferPkg = m_session.offerPackage;
        SharedMNParticipantEntry localFunding;
        const int oldIdx = m_session.findParticipantIndex(savedPub);
        if (oldIdx >= 0) localFunding = m_session.participants[oldIdx];

        m_session = incoming;
        m_session.role = SharedMNRole::CoOwner;
        m_session.myPubKey = savedPub;
        m_session.myPayoutAddress = savedPayout;
        m_session.offerPackage = savedOfferPkg;
        m_session.vault.verifiedLocally = false;
        const int newIdx = m_session.findParticipantIndex(savedPub);
        if (newIdx >= 0 && localFunding.hasFundingInput() && !m_session.participants[newIdx].hasFundingInput()) {
            m_session.participants[newIdx].fundingTxid = localFunding.fundingTxid;
            m_session.participants[newIdx].fundingVout = localFunding.fundingVout;
            m_session.participants[newIdx].fundingAmountSat = localFunding.fundingAmountSat;
            m_session.participants[newIdx].changeAddress = localFunding.changeAddress;
            m_session.participants[newIdx].changeAmountSat = localFunding.changeAmountSat;
        }
        setBanner(tr("Koordinatörün resmi oturumu (%1) benimsendi. Kasa doğrulaması güvenlik gereği yeniden yapılmalıdır.")
                      .arg(m_session.sessionId.left(8)),
                  BannerTone::Info);
    } else {
        // Joining / opening a distinct saved or newly pasted session
        SharedMNSession existing;
        QString loadErr;
        if (SharedMNSessionStore::loadSession(incoming.sessionId, SharedMNSession::activeChainNetworkId(), existing, loadErr)) {
            QString mergeErr;
            if (!existing.mergeIncomingPackage(incoming, mergeErr)) {
                setBanner(tr("Kayıtlı oturumla birleştirilemedi: %1").arg(mergeErr), BannerTone::Error);
                return;
            }
            m_session = existing;
        } else {
            m_session = incoming;
            m_session.role = SharedMNRole::CoOwner;
            m_session.vault.verifiedLocally = false;
        }
        setBanner(tr("Yeni KTSM1 paketi (%1) yüklendi — yerel kimliğinizi oluşturun ve kasayı doğrulayın.")
                      .arg(incoming.sessionId.left(8)),
                  BannerTone::Info);
    }

    m_psbtAuditPassed = false;
    persistSession();
    syncAllViewsFromSession();
    navigateToStep(std::min(4, std::max(0, static_cast<int>(m_session.stage))));
    if (!m_session.colTxid.isEmpty()) {
        onCheckCollateralConfsClicked();
    }
}

void SharedMNWizardDialog::onSavedSessionSelected(int index)
{
    if (m_syncingUi || !m_comboSavedSessions || index < 0) return;
    const QString sid = m_comboSavedSessions->itemData(index).toString();
    if (!sid.isEmpty() && sid != m_session.sessionId) {
        loadSavedSession(sid);
    }
}

void SharedMNWizardDialog::onNewSessionClicked()
{
    if (!confirmAbandonActiveNonce()) return;
    releaseMuSig2Unlock();
    m_session = SharedMNSession();
    m_session.version = SharedMNSession::SESSION_VERSION;
    m_session.network = SharedMNSession::activeChainNetworkId();
    m_session.sessionId = SharedMNSession::generateNewSessionId();
    m_session.role = SharedMNRole::Coordinator;
    m_session.stage = SharedMNStage::Setup;
    m_session.collateralSat = resolveActiveChainCollateralSat();
    m_session.slotSharesBps = {2000, 2000, 2000, 2000, 2000};
    m_session.createdTime = QDateTime::currentSecsSinceEpoch();
    m_session.updatedTime = m_session.createdTime;
    m_psbtAuditPassed = false;
    m_auditedPsbtSnapshot.clear();
    m_colConfs = -1;
    m_colElapsedCsvSeconds = -1;
    clearBanner();
    reloadSavedSessionsCombo();
    syncAllViewsFromSession();
    navigateToStep(0);
}

void SharedMNWizardDialog::onDeleteSessionClicked()
{
    QString targetSessionId;
    if (m_comboSavedSessions && m_comboSavedSessions->currentIndex() >= 0) {
        targetSessionId = m_comboSavedSessions->currentData().toString().trimmed();
    }
    if (targetSessionId.isEmpty()) {
        return;
    }

    const bool deletingActiveSession = (targetSessionId == m_session.sessionId);
    if (deletingActiveSession && !confirmAbandonActiveNonce()) {
        return;
    }

    if (!showThemedConfirm(this, tr("Oturumu Sil?"),
                           tr("Seçili Shared MN oturum kaydı (%1) yerel diskten kaldırılacak. Devam edilsin mi?")
                               .arg(targetSessionId.left(8)),
                           tr("Sil"), tr("İptal"), /*isDanger=*/true)) {
        return;
    }

    SharedMNSessionStore::removeSession(targetSessionId);
    if (deletingActiveSession) {
        m_session.activeNonceHandle.clear();
        m_session.activeNonceContext.clear();
        onNewSessionClicked();
    }
    reloadSavedSessionsCombo();
}

void SharedMNWizardDialog::onRoleChanged(bool coordinatorSelected)
{
    m_session.role = coordinatorSelected ? SharedMNRole::Coordinator : SharedMNRole::CoOwner;
    persistSession();
    syncAllViewsFromSession();
}

void SharedMNWizardDialog::onGenerateIdentityClicked()
{
    setBusy(true, tr("Yerel bech32 adresi ve 33-byte pubkey oluşturuluyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->generateParticipantIdentity([self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString addr = QString::fromStdString(find_value(res, "address").get_str());
        const QString pk = QString::fromStdString(find_value(res, "pubkey").get_str()).toLower();
        self->m_session.myPubKey = pk;
        self->m_session.myPayoutAddress = addr;

        const int existingIdx = self->m_session.findParticipantIndex(pk);
        if (existingIdx < 0) {
            if (self->m_session.participants.size() < self->m_session.totalSlots) {
                SharedMNParticipantEntry entry;
                entry.pubkey = pk;
                entry.payoutAddress = addr;
                const int slotIdx = self->m_session.participants.size();
                if (slotIdx < self->m_session.slotSharesBps.size()) {
                    entry.shareBps = self->m_session.slotSharesBps[slotIdx];
                } else {
                    entry.shareBps = std::max(2000, 10000 / std::max(2, self->m_session.totalSlots));
                }
                entry.label = (self->m_session.role == SharedMNRole::Coordinator && slotIdx == 0)
                    ? tr("Koordinatör")
                    : tr("Ben");
                if (self->m_session.role == SharedMNRole::Coordinator) {
                    self->m_session.participants.prepend(entry);
                } else {
                    self->m_session.participants.append(entry);
                }
            }
        }
        self->m_session.vault.verifiedLocally = false;
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("Yerel kimlik üretildi ve oturuma eklendi. Şimdi KTSM1 paketini kopyalayıp paylaşabilirsiniz."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onPresetSharesClicked(int slotCount)
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    QVector<int> shares;
    if (slotCount == 5) shares = {2000, 2000, 2000, 2000, 2000};
    else if (slotCount == 4) shares = {2500, 2500, 2500, 2500};
    else if (slotCount == 3) shares = {3400, 3300, 3300};
    else shares = {5000, 5000};

    m_session.totalSlots = shares.size();
    m_session.slotSharesBps = shares;
    m_session.adminM = std::min(m_session.totalSlots, std::max(1, m_session.totalSlots / 2 + 1));
    for (int i = 0; i < m_session.participants.size() && i < shares.size(); ++i) {
        m_session.participants[i].shareBps = shares[i];
    }
    m_session.vault.verifiedLocally = false;
    persistSession();
    syncAllViewsFromSession();
}

void SharedMNWizardDialog::onVaultParamChanged()
{
    if (m_syncingUi || m_session.role != SharedMNRole::Coordinator) return;
    m_session.totalSlots = m_spinSlots->value();
    m_session.adminM = std::min(m_session.totalSlots, m_spinAdminM->value());
    if (!CsvLockIsTimeBased(m_session.csvLock)) {
        m_session.csvLock = static_cast<quint32>(m_spinCsvLock->value());
    }
    m_session.refundFeeSat = m_spinRefundFeeSat->value();
    m_session.vault.verifiedLocally = false;
    persistSession();
    syncAllViewsFromSession();
}

void SharedMNWizardDialog::onAddParticipantClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const QString pk = m_editNewPartPubKey->text().trimmed().toLower();
    const QString addr = m_editNewPartPayout->text().trimmed();
    const int bps = static_cast<int>(std::llround(m_spinNewPartPct->value() * 100.0));
    const QString lbl = m_editNewPartLabel->text().trimmed();

    if (!IsCompressedPubKeyHex(pk)) {
        setBanner(tr("Katılımcı pubkey 66 hex karakterli sıkıştırılmış anahtar (02.../03...) olmalıdır."), BannerTone::Error);
        return;
    }
    if (!IsValidDestination(DecodeDestination(addr.toStdString()))) {
        setBanner(tr("Geçersiz ödeme adresi."), BannerTone::Error);
        return;
    }
    if (m_session.isParticipant(pk)) {
        setBanner(tr("Bu pubkey zaten listede yer alıyor."), BannerTone::Warning);
        return;
    }
    if (m_session.participants.size() >= m_session.totalSlots) {
        setBanner(tr("Maksimum slot sayısına (%1) ulaşıldı.").arg(m_session.totalSlots), BannerTone::Warning);
        return;
    }

    SharedMNParticipantEntry entry;
    entry.pubkey = pk;
    entry.payoutAddress = addr;
    entry.shareBps = bps;
    entry.label = lbl;
    m_session.participants.append(entry);
    m_session.vault.verifiedLocally = false;

    m_editNewPartPubKey->clear();
    m_editNewPartPayout->clear();
    m_editNewPartLabel->clear();
    persistSession();
    syncAllViewsFromSession();
}

void SharedMNWizardDialog::onRefreshOfferUtxosClicked()
{
    setBusy(true, tr("Teklif fon kanıtı için P2PKH/P2WPKH UTXO'lar taranıyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->listSpendableUtxos(15, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isArray()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_offerUtxos.clear();
        self->m_comboOfferUtxos->clear();
        const int coordShareBps = !self->m_session.slotSharesBps.isEmpty() ? self->m_session.slotSharesBps[0] : 2000;
        const qint64 minCoordSat = self->m_session.shareAmountForBps(coordShareBps);

        for (size_t i = 0; i < res.size(); ++i) {
            const UniValue& u = res[i];
            const bool spendable = find_value(u, "spendable").isBool() ? find_value(u, "spendable").get_bool() : true;
            if (!spendable) continue;
            const QString addr = QString::fromStdString(find_value(u, "address").get_str());
            if (!IsP2PKHOrP2WPKHDestination(addr)) continue;

            CAmount sat = 0;
            try {
                sat = AmountFromValue(find_value(u, "amount"));
            } catch (...) {
                continue;
            }
            if (sat < minCoordSat) continue;

            OfferUtxoItem item;
            item.txid = QString::fromStdString(find_value(u, "txid").get_str());
            item.vout = find_value(u, "vout").get_int();
            item.amountSat = static_cast<qint64>(sat);
            item.confs = find_value(u, "confirmations").get_int();
            item.address = addr;
            self->m_offerUtxos.append(item);
            self->m_comboOfferUtxos->addItem(
                QStringLiteral("%1:%2 — %3 (%4 onay)")
                    .arg(item.txid.left(12))
                    .arg(item.vout)
                    .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, item.amountSat))
                    .arg(item.confs));
        }
        if (self->m_offerUtxos.isEmpty()) {
            self->setBanner(tr("En az 15 onaylı ve ≥ %1 tutarında P2PKH/P2WPKH UTXO bulunamadı.")
                                .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, minCoordSat)),
                            BannerTone::Warning);
        } else {
            self->setBanner(tr("%1 uygun fon kanıtı UTXO bulundu.").arg(self->m_offerUtxos.size()), BannerTone::Success);
        }
    });
}

void SharedMNWizardDialog::onPublishOfferClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const int idx = m_comboOfferUtxos ? m_comboOfferUtxos->currentIndex() : -1;
    if (idx < 0 || idx >= m_offerUtxos.size()) {
        setBanner(tr("Önce 'Uygun UTXO'ları Yenile' ile bir fon kanıtı UTXO seçin."), BannerTone::Warning);
        return;
    }

    QVector<int> shares = m_session.slotSharesBps;
    if (shares.size() != m_session.totalSlots) {
        shares.clear();
        for (const auto& p : m_session.participants) shares.append(p.shareBps);
    }
    int sum = 0;
    for (int bps : shares) sum += bps;
    if (shares.size() < 2 || shares.size() > 5 || sum != 10000) {
        const QString sumPctStr = QString::number(sum / 100.0, 'f', (sum % 100 == 0) ? 0 : 2);
        setBanner(tr("Açık teklif yayınlamak için 2..5 slotun pay toplamı %1 olmalıdır (şu an: %%2).")
                      .arg(tr("%100"), sumPctStr),
                  BannerTone::Error);
        return;
    }

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("Teklifi imzalamak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    const OfferUtxoItem utxo = m_offerUtxos[idx];
    const QString contact = m_editOfferContact->text().trimmed().left(64);
    const qint64 lifetimeSecs = static_cast<qint64>(m_spinOfferLifetimeHours->value()) * 3600LL;
    const int openSlots = std::min(m_spinOfferOpenSlots->value(), static_cast<int>(shares.size()) - 1);

    setBusy(true, tr("Teklif imzalanıyor ve P2P ağına yayınlanıyor (shmnoffer)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->publishOffer(utxo.txid, utxo.vout, shares, m_session.csvLock, m_session.adminM,
                               openSlots, lifetimeSecs, contact, m_session.refundFeeSat, unlockCtx,
                               [self, contact, shares](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_session.offerId = QString::fromStdString(find_value(res, "offerId").get_str());
        self->m_session.offerPackage = QString::fromStdString(find_value(res, "package").get_str());
        self->m_session.offerContact = contact;
        self->m_session.slotSharesBps = shares;
        self->m_session.totalSlots = shares.size();
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("Açık teklif (%1) yayınlandı! Hem P2P ağıyla iletildi hem KTSMOFFER1 paketi hazır.").arg(self->m_session.offerId.left(10)),
                        BannerTone::Success);
    });
}

void SharedMNWizardDialog::onCreateVaultClicked()
{
    QString reason;
    if (!canAdvanceFromStep(0, &reason)) {
        setBanner(reason, BannerTone::Warning);
        return;
    }
    setBusy(true, tr("Trustless Taproot kasa türetiliyor (create_vault)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->createOrVerifyVault(false, m_session.csvLock, m_session.adminM, m_session.participants,
                                      QString(), m_session.collateralSat, m_session.refundFeeSat,
                                      [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        SharedMNVaultInfo v;
        v.taprootAddress = QString::fromStdString(find_value(res, "taprootAddress").get_str());
        v.taprootScriptPubKey = QString::fromStdString(find_value(res, "taprootScriptPubKey").get_str());
        v.ownerPubKey = QString::fromStdString(find_value(res, "ownerPubKey").get_str());
        v.internalPubKey = QString::fromStdString(find_value(res, "internalPubKey").get_str());
        v.outputPubKey = QString::fromStdString(find_value(res, "outputPubKey").get_str());
        v.merkleRoot = QString::fromStdString(find_value(res, "merkleRoot").get_str());
        v.ctvRefundHash = QString::fromStdString(find_value(res, "ctvRefundHash").get_str());

        const UniValue& leaf0 = find_value(res, "leaf0Ctv");
        if (leaf0.isObject()) {
            v.leaf0ScriptHex = QString::fromStdString(find_value(leaf0, "scriptHex").get_str());
            v.leaf0ControlBlockHex = QString::fromStdString(find_value(leaf0, "controlBlockHex").get_str());
        }
        const UniValue& leaf1 = find_value(res, "leaf1Admin");
        if (leaf1.isObject()) {
            v.leaf1ScriptHex = QString::fromStdString(find_value(leaf1, "scriptHex").get_str());
            v.leaf1ControlBlockHex = QString::fromStdString(find_value(leaf1, "controlBlockHex").get_str());
        }
        const UniValue& musigArr = find_value(res, "musig2PubKeys");
        if (musigArr.isArray()) {
            for (size_t i = 0; i < musigArr.size(); ++i) {
                if (musigArr[i].isStr()) {
                    v.musig2PubKeys.append(QString::fromStdString(musigArr[i].get_str()).toLower());
                }
            }
        }
        v.verifiedLocally = false; // Require explicit verify_vault confirmation below
        self->m_session.vault = v;
        self->persistSession();
        self->syncAllViewsFromSession();
        self->onVerifyVaultClicked();
    });
}

void SharedMNWizardDialog::onVerifyVaultClicked()
{
    if (!m_session.vault.isPopulated() || m_session.vault.taprootAddress.isEmpty()) {
        setBanner(tr("Doğrulanacak bir kasa adresi bulunamadı."), BannerTone::Warning);
        return;
    }
    setBusy(true, tr("Kasa parametreleri yerel düğümde bağımsız doğrulanıyor (verify_vault)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->createOrVerifyVault(true, m_session.csvLock, m_session.adminM, m_session.participants,
                                      m_session.vault.taprootAddress, m_session.collateralSat, m_session.refundFeeSat,
                                      [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->m_session.vault.verifiedLocally = false;
            self->syncAllViewsFromSession();
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const bool valid = find_value(res, "valid").isBool() && find_value(res, "valid").get_bool();
        const bool matched = find_value(res, "addressMatched").isBool() && find_value(res, "addressMatched").get_bool();
        if (!valid || !matched) {
            self->m_session.vault.verifiedLocally = false;
            self->syncAllViewsFromSession();
            self->setBanner(tr("KRİTİK UYARI: Yerel düğümün türettiği Taproot adresi pakettekiyle EŞLEŞMİYOR! İmzalamayın."), BannerTone::Error);
            return;
        }

        // Populate script/control block leaves cleanly from local verify_vault result too
        const UniValue& leaf0 = find_value(res, "leaf0Ctv");
        if (leaf0.isObject()) {
            self->m_session.vault.leaf0ScriptHex = QString::fromStdString(find_value(leaf0, "scriptHex").get_str());
            self->m_session.vault.leaf0ControlBlockHex = QString::fromStdString(find_value(leaf0, "controlBlockHex").get_str());
        }
        const UniValue& leaf1 = find_value(res, "leaf1Admin");
        if (leaf1.isObject()) {
            self->m_session.vault.leaf1ScriptHex = QString::fromStdString(find_value(leaf1, "scriptHex").get_str());
            self->m_session.vault.leaf1ControlBlockHex = QString::fromStdString(find_value(leaf1, "controlBlockHex").get_str());
        }
        const UniValue& musigArr = find_value(res, "musig2PubKeys");
        if (musigArr.isArray()) {
            self->m_session.vault.musig2PubKeys.clear();
            for (size_t i = 0; i < musigArr.size(); ++i) {
                if (musigArr[i].isStr()) {
                    self->m_session.vault.musig2PubKeys.append(QString::fromStdString(musigArr[i].get_str()).toLower());
                }
            }
        }
        self->m_session.vault.verifiedLocally = true;
        if (static_cast<int>(self->m_session.stage) < static_cast<int>(SharedMNStage::Vault)) {
            self->m_session.stage = SharedMNStage::Vault;
        }
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ Taproot kasa yerel olarak doğrulandı! Artık PSBT fonlama adımına geçebilirsiniz."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onRefreshFundingUtxosClicked()
{
    setBusy(true, tr("Cüzdandaki harcanabilir UTXO'lar listeleniyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->listSpendableUtxos(1, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isArray()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_fundingUtxos.clear();
        self->m_comboFundingUtxo->clear();

        const int myIdx = self->m_session.findParticipantIndex(self->m_session.myPubKey);
        const qint64 minShareSat = (myIdx >= 0) ? self->m_session.shareAmountForBps(self->m_session.participants[myIdx].shareBps) : 0;

        for (size_t i = 0; i < res.size(); ++i) {
            const UniValue& u = res[i];
            const bool spendable = find_value(u, "spendable").isBool() ? find_value(u, "spendable").get_bool() : true;
            if (!spendable) continue;
            CAmount sat = 0;
            try {
                sat = AmountFromValue(find_value(u, "amount"));
            } catch (...) {
                continue;
            }
            if (sat < minShareSat) continue;
            OfferUtxoItem item;
            item.txid = QString::fromStdString(find_value(u, "txid").get_str());
            item.vout = find_value(u, "vout").get_int();
            item.amountSat = static_cast<qint64>(sat);
            item.confs = find_value(u, "confirmations").get_int();
            if (find_value(u, "address").isStr()) {
                item.address = QString::fromStdString(find_value(u, "address").get_str());
            }
            self->m_fundingUtxos.append(item);
            self->m_comboFundingUtxo->addItem(
                QStringLiteral("%1:%2 — %3 (%4 onay)")
                    .arg(item.txid.left(12))
                    .arg(item.vout)
                    .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, item.amountSat))
                    .arg(item.confs));
        }
        self->updateComputedMyChange();
        self->setBanner(self->m_fundingUtxos.isEmpty()
                            ? tr("Payınızı (%1) karşılayan uygun UTXO bulunamadı.").arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, minShareSat))
                            : tr("%1 fonlama UTXO'su listelendi.").arg(self->m_fundingUtxos.size()),
                        self->m_fundingUtxos.isEmpty() ? BannerTone::Warning : BannerTone::Success);
    });
}

void SharedMNWizardDialog::onGenerateChangeAddressClicked()
{
    UniValue params(UniValue::VARR);
    params.push_back("");
    params.push_back("bech32");
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->callRpc(QStringLiteral("getnewaddress"), params, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isStr()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_editMyChangeAddr->setText(QString::fromStdString(res.get_str()));
    });
}

void SharedMNWizardDialog::updateComputedMyChange()
{
    if (!m_lblComputedChange) return;
    const int myIdx = m_session.findParticipantIndex(m_session.myPubKey);
    const qint64 myShareSat = (myIdx >= 0) ? m_session.shareAmountForBps(m_session.participants[myIdx].shareBps) : 0;
    const int uIdx = m_comboFundingUtxo ? m_comboFundingUtxo->currentIndex() : -1;
    if (uIdx < 0 || uIdx >= m_fundingUtxos.size()) {
        if (myIdx >= 0 && m_session.participants[myIdx].hasFundingInput()) {
            m_lblComputedChange->setText(tr("Kayıtlı para üstü: %1")
                                             .arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.participants[myIdx].changeAmountSat)));
        } else {
            m_lblComputedChange->setText(tr("Payınız: %1").arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, myShareSat)));
        }
        return;
    }
    const qint64 inSat = m_fundingUtxos[uIdx].amountSat;
    const qint64 feeSat = m_spinMyFeeSat->value();
    const qint64 chgSat = inSat - myShareSat - feeSat;
    m_lblComputedChange->setText(chgSat >= 0
        ? tr("Pay: %1 | Para Üstü: %2").arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, myShareSat),
                                          BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, chgSat))
        : tr("Yetersiz UTXO (%1 eksik)").arg(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, -chgSat)));
}

void SharedMNWizardDialog::onSaveMyInputClicked()
{
    const int myIdx = m_session.findParticipantIndex(m_session.myPubKey);
    if (myIdx < 0) {
        setBanner(tr("Yerel pubkey katılımcı listesinde değil."), BannerTone::Error);
        return;
    }
    const int uIdx = m_comboFundingUtxo ? m_comboFundingUtxo->currentIndex() : -1;
    if (uIdx < 0 || uIdx >= m_fundingUtxos.size()) {
        setBanner(tr("Önce bir fonlama UTXO'su seçin."), BannerTone::Warning);
        return;
    }
    const OfferUtxoItem& utxo = m_fundingUtxos[uIdx];
    const qint64 myShareSat = m_session.shareAmountForBps(m_session.participants[myIdx].shareBps);
    const qint64 feeSat = m_spinMyFeeSat->value();
    const qint64 changeSat = utxo.amountSat - myShareSat - feeSat;
    if (changeSat < 0) {
        setBanner(tr("Seçilen UTXO payınızı ve ağ ücretini karşılamıyor."), BannerTone::Error);
        return;
    }
    if (changeSat > 0 && changeSat < 1000) {
        setBanner(tr("Para üstü 1000 sat (dust) altında kalıyor; ücret katkısını biraz artırın."), BannerTone::Warning);
        return;
    }
    const QString chgAddr = m_editMyChangeAddr->text().trimmed();
    if (changeSat > 0 && !IsValidDestination(DecodeDestination(chgAddr.toStdString()))) {
        setBanner(tr("Para üstü için geçerli bir adres girin veya üretin."), BannerTone::Error);
        return;
    }

    SharedMNParticipantEntry& me = m_session.participants[myIdx];
    me.fundingTxid = utxo.txid.toLower();
    me.fundingVout = utxo.vout;
    me.fundingAmountSat = utxo.amountSat;
    me.changeAddress = (changeSat > 0) ? chgAddr : QString();
    me.changeAmountSat = (changeSat > 0) ? changeSat : 0;

    m_psbtAuditPassed = false;
    persistSession();
    syncAllViewsFromSession();
    setBanner(tr("Girdiniz kaydedildi. KTSM1 paketini kopyalayıp koordinatöre iletebilirsiniz."), BannerTone::Success);
}

void SharedMNWizardDialog::onBuildPsbtClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    if (!isVaultVerifiedLocally()) {
        setBanner(tr("Önce Adım 2'de kasayı yerel olarak doğrulamalısınız."), BannerTone::Error);
        return;
    }

    UniValue inputsArr(UniValue::VARR);
    UniValue outputsObj(UniValue::VOBJ);
    outputsObj.push_back(Pair(m_session.vault.taprootAddress.toStdString(),
                              SharedMNController::amountValueFromSat(m_session.collateralSat)));

    qint64 totalIn = 0;
    qint64 totalOut = m_session.collateralSat;
    QSet<QString> seenOutpoints;
    for (const SharedMNParticipantEntry& p : m_session.participants) {
        if (!p.hasFundingInput()) {
            setBanner(tr("Tüm ortakların girdi UTXO bilgisi tamamlanmadan PSBT oluşturulamaz."), BannerTone::Warning);
            return;
        }
        const QString key = QStringLiteral("%1:%2").arg(p.fundingTxid.toLower()).arg(p.fundingVout);
        if (seenOutpoints.contains(key)) {
            setBanner(tr("Çakışan UTXO saptandı: %1").arg(key), BannerTone::Error);
            return;
        }
        seenOutpoints.insert(key);

        UniValue inObj(UniValue::VOBJ);
        inObj.push_back(Pair("txid", p.fundingTxid.toStdString()));
        inObj.push_back(Pair("vout", p.fundingVout));
        inputsArr.push_back(inObj);
        totalIn += p.fundingAmountSat;

        if (p.changeAmountSat > 0 && !p.changeAddress.trimmed().isEmpty()) {
            outputsObj.push_back(Pair(p.changeAddress.trimmed().toStdString(),
                                      SharedMNController::amountValueFromSat(p.changeAmountSat)));
            totalOut += p.changeAmountSat;
        }
    }
    if (totalIn <= totalOut) {
        setBanner(tr("Toplam girdi toplam çıktıdan büyük olmalıdır (ağ ücreti için fark yok)."), BannerTone::Error);
        return;
    }

    setBusy(true, tr("Ortak PSBT oluşturuluyor (createpsbt + utxoupdatepsbt)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->createPsbt(inputsArr, outputsObj, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isStr()) {
            self->setBusy(false);
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString rawPsbt = QString::fromStdString(res.get_str());
        self->m_controller->utxoUpdatePsbt(rawPsbt, [self, rawPsbt](bool uOk, const UniValue& uRes, const QString& uErr) {
            if (!self) return;
            self->setBusy(false);
            if (!uOk || !uRes.isStr()) {
                self->setBanner(SharedMNController::formatRpcErrorForUser(uErr), BannerTone::Error);
                return;
            }
            self->m_session.psbtBase64 = QString::fromStdString(uRes.get_str());
            self->m_session.partialPsbts.clear();
            self->m_psbtAuditPassed = false;
            self->m_auditedPsbtSnapshot.clear();
            if (static_cast<int>(self->m_session.stage) < static_cast<int>(SharedMNStage::Psbt)) {
                self->m_session.stage = SharedMNStage::Psbt;
            }
            self->persistSession();
            self->syncAllViewsFromSession();
            self->setBanner(tr("Ham PSBT oluşturuldu! Önce kendi denetim+imzanızı yapın, ardından KTSM1 paketini eş-sahiplere gönderin."),
                            BannerTone::Success);
        });
    });
}

void SharedMNWizardDialog::onAuditPsbtClicked()
{
    if (m_session.psbtBase64.trimmed().isEmpty()) {
        setBanner(tr("Denetlenecek PSBT bulunamadı."), BannerTone::Warning);
        return;
    }
    setBusy(true, tr("PSBT bağımsız olarak çözümleniyor ve güvenlik denetimi yapılıyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    const QString psbtSnap = m_session.psbtBase64;
    m_controller->decodePsbt(psbtSnap, [self, psbtSnap](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->m_psbtAuditPassed = false;
            self->syncAllViewsFromSession();
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        QString summary, auditErr;
        if (!SharedMNController::auditFundingPsbt(res, self->m_session, self->m_session.myPubKey, summary, auditErr)) {
            self->m_psbtAuditPassed = false;
            self->m_auditedPsbtSnapshot.clear();
            if (self->m_editPsbtAuditResult) {
                self->m_editPsbtAuditResult->setPlainText(tr("✗ GÜVENLİK DENETİMİ BAŞARISIZ:\n%1").arg(auditErr));
            }
            self->syncAllViewsFromSession();
            self->setBanner(tr("PSBT güvenlik denetimi başarısız: %1").arg(auditErr), BannerTone::Error);
            return;
        }
        self->m_psbtAuditPassed = true;
        self->m_auditedPsbtSnapshot = psbtSnap;
        self->m_psbtAuditSummaryText = summary;
        if (self->m_editPsbtAuditResult) {
            self->m_editPsbtAuditResult->setPlainText(summary);
        }
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ PSBT güvenlik denetimi geçti! Şimdi kendi girdinizi imzalayabilirsiniz."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onSignPsbtClicked()
{
    if (!m_psbtAuditPassed || m_session.psbtBase64 != m_auditedPsbtSnapshot) {
        setBanner(tr("Güvenlik: Önce güncel PSBT'yi bağımsız denetlemelisiniz."), BannerTone::Error);
        return;
    }
    if (!isVaultVerifiedLocally()) {
        setBanner(tr("Güvenlik: Yerel kasa doğrulaması eksik."), BannerTone::Error);
        return;
    }
    const int myIdx = m_session.findParticipantIndex(m_session.myPubKey);
    if (myIdx < 0 || !m_session.participants[myIdx].hasFundingInput()) {
        setBanner(tr("Güvenlik: Yerel fonlama UTXO'nuz tanımlı değil."), BannerTone::Error);
        return;
    }
    const QString myOutpoint = QStringLiteral("%1:%2")
                                   .arg(m_session.participants[myIdx].fundingTxid.trimmed().toLower())
                                   .arg(m_session.participants[myIdx].fundingVout);

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("PSBT imzalamak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("Kendi girdiniz PSBT ile imzalanıyor (walletprocesspsbt)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->walletProcessPsbt(m_session.psbtBase64, true, unlockCtx, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString signedPsbt = QString::fromStdString(find_value(res, "psbt").get_str());
        if (signedPsbt.isEmpty()) {
            self->setBanner(tr("walletprocesspsbt boş yanıt döndürdü."), BannerTone::Error);
            return;
        }
        self->m_session.partialPsbts.insert(self->m_session.myPubKey, signedPsbt);
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ Kendi girdiniz imzalandı (%1/%2). KTSM1 paketini kopyalayıp koordinatöre iletin.")
                            .arg(self->m_session.partialPsbts.size())
                            .arg(self->m_session.participants.size()),
                        BannerTone::Success);
    }, QStringList{myOutpoint});
}

void SharedMNWizardDialog::onFinalizeBroadcastPsbtClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    QStringList partials;
    for (const SharedMNParticipantEntry& p : m_session.participants) {
        const QString psbt = m_session.partialPsbts.value(p.pubkey);
        if (psbt.isEmpty()) {
            setBanner(tr("Ortak %1 için kısmi imzalı PSBT eksik.").arg(p.pubkey.left(12)), BannerTone::Warning);
            return;
        }
        partials.append(psbt);
    }

    setBusy(true, tr("Kısmi imzalı PSBT'ler birleştiriliyor (combinepsbt -> finalizepsbt)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->combinePsbt(partials, [self](bool ok, const UniValue& combRes, const QString& err) {
        if (!self) return;
        if (!ok || !combRes.isStr()) {
            self->setBusy(false);
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString combined = QString::fromStdString(combRes.get_str());
        self->m_controller->decodePsbt(combined, [self, combined](bool dOk, const UniValue& dRes, const QString& dErr) {
            if (!self) return;
            const int vaultVout = (dOk && dRes.isObject())
                ? FindVaultVoutInDecodedPsbt(dRes, self->m_session.vault.taprootAddress)
                : -1;
            if (vaultVout < 0) {
                self->setBusy(false);
                self->setBanner(dOk ? tr("Birleştirilmiş PSBT içinde doğrulanmış kasa çıktısı bulunamadı.") : dErr, BannerTone::Error);
                return;
            }
            self->m_controller->finalizePsbt(combined, [self, vaultVout](bool fOk, const UniValue& fRes, const QString& fErr) {
                if (!self) return;
                self->setBusy(false);
                if (!fOk || !fRes.isObject()) {
                    self->setBanner(SharedMNController::formatRpcErrorForUser(fErr), BannerTone::Error);
                    return;
                }
                const bool complete = find_value(fRes, "complete").isBool() && find_value(fRes, "complete").get_bool();
                const QString txHex = find_value(fRes, "hex").isStr()
                    ? QString::fromStdString(find_value(fRes, "hex").get_str())
                    : QString();
                if (!complete || txHex.isEmpty()) {
                    self->setBanner(tr("PSBT henüz tüm imzaları içermiyor (complete=false)."), BannerTone::Warning);
                    return;
                }
                if (!showThemedConfirm(self, tr("Ortak Teminat İşlemini Yayınla?"),
                                       tr("Tüm %1 ortak imzası doğrulandı.\n\nTaproot Kasa: %2\nTutar: %3\n\nAğa yayınlansın mı?")
                                           .arg(self->m_session.participants.size())
                                           .arg(self->m_session.vault.taprootAddress,
                                                BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, self->m_session.collateralSat)),
                                       tr("Ağa Yayınla"), tr("İptal"), /*isDanger=*/false)) {
                    return;
                }
                self->setBusy(true, tr("Teminat işlemi ağa yayınlanıyor (sendrawtransaction)..."));
                self->m_controller->sendRawTransaction(txHex, [self, vaultVout](bool sOk, const UniValue& sRes, const QString& sErr) {
                    if (!self) return;
                    self->setBusy(false);
                    if (!sOk || !sRes.isStr()) {
                        self->setBanner(SharedMNController::formatRpcErrorForUser(sErr), BannerTone::Error);
                        return;
                    }
                    self->m_session.colTxid = QString::fromStdString(sRes.get_str());
                    self->m_session.colVout = vaultVout;
                    self->m_colConfs = 0;
                    self->m_colElapsedCsvSeconds = -1;
                    self->persistSession();
                    self->syncAllViewsFromSession();
                    if (self->m_colPollTimer) self->m_colPollTimer->start(15000);
                    self->setBanner(tr("✓ Teminat işlemi ağa yayınlandı (%1:%2). 15 onay bekleniyor...")
                                        .arg(self->m_session.colTxid.left(12))
                                        .arg(vaultVout),
                                    BannerTone::Success);
                });
            });
        });
    });
}

void SharedMNWizardDialog::onCheckCollateralConfsClicked()
{
    if (m_session.colTxid.trimmed().isEmpty() || m_session.colVout < 0) return;
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->getTxOut(m_session.colTxid, m_session.colVout, true, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Warning);
            return;
        }
        if (res.isNull()) {
            self->m_colConfs = -1;
            self->m_colElapsedCsvSeconds = -1;
            self->syncAllViewsFromSession();
            self->setBanner(tr("Teminat UTXO'su henüz mempool/UTXO setinde bulunamadı veya harcanmış."), BannerTone::Warning);
            return;
        }
        const int confs = find_value(res, "confirmations").isNum() ? find_value(res, "confirmations").get_int() : 0;
        self->m_colConfs = confs;
        qint64 elapsedCsvSecs = -1;
        if (confs > 0) {
            LOCK(cs_main);
            const CBlockIndex* tip = chainActive.Tip();
            if (tip && tip->nHeight >= confs - 1) {
                const int colHeight = tip->nHeight - confs + 1;
                const int prevHeight = std::max(0, colHeight - 1);
                const CBlockIndex* pPrevIdx = chainActive[prevHeight];
                if (pPrevIdx) {
                    elapsedCsvSecs = std::max<qint64>(0, tip->GetMedianTimePast() - pPrevIdx->GetMedianTimePast());
                }
            }
        }
        self->m_colElapsedCsvSeconds = elapsedCsvSecs;
        if (confs >= REQUIRED_COLLATERAL_CONFS &&
            static_cast<int>(self->m_session.stage) < static_cast<int>(SharedMNStage::Register)) {
            self->m_session.stage = SharedMNStage::Register;
            if (self->m_colPollTimer) self->m_colPollTimer->stop();
            self->persistSession();
        }
        self->syncAllViewsFromSession();
    });
}

void SharedMNWizardDialog::onGenerateLegacyVoteAddrClicked(bool forRotation)
{
    UniValue params(UniValue::VARR);
    params.push_back("");
    params.push_back("legacy");
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->callRpc(QStringLiteral("getnewaddress"), params, [self, forRotation](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isStr()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString addr = QString::fromStdString(res.get_str());
        if (forRotation && self->m_editRotVoteAddr) {
            self->m_editRotVoteAddr->setText(addr);
        } else if (!forRotation && self->m_editProtxVoteAddr) {
            self->m_editProtxVoteAddr->setText(addr);
        }
        self->setBanner(tr("P2PKH oylama adresi oluşturuldu: %1").arg(addr), BannerTone::Success);
    });
}

void SharedMNWizardDialog::runMuSig2Round1(bool isCoopExit)
{
    if (m_session.myPubKey.trimmed().isEmpty()) {
        setBanner(tr("Önce Adım 1'de yerel kimliğinizi üretin."), BannerTone::Error);
        return;
    }
    const QString msgHash = isCoopExit ? m_session.coopExit.keyPathMsgHash : m_session.protx.keyPathMsgHash;
    if (!IsHexFixedLen(msgHash, 64)) {
        setBanner(tr("Önce imzalanacak taslak işlem hazırlanmalıdır."), BannerTone::Warning);
        return;
    }
    if (!m_session.activeNonceHandle.isEmpty()) {
        setBanner(tr("RAM'de zaten aktif bir nonce oturumu var. Tur 2'yi tamamlayın veya Tur 1'i sıfırlayın."), BannerTone::Warning);
        return;
    }

    QString verifyErr;
    const bool draftOk = isCoopExit
        ? SharedMNController::verifyCoopExitDraftForSigning(m_session, verifyErr)
        : SharedMNController::verifyProRegDraftForSigning(m_session, verifyErr);
    if (!draftOk) {
        setBanner(tr("Güvenlik doğrulaması başarısız: %1").arg(verifyErr), BannerTone::Error);
        return;
    }

    // Hold m_musig2UnlockCtx across Round 1 -> Round 2 so CWallet::Lock() does not scrub RAM secnonces
    if (m_walletModel && !m_musig2UnlockCtx) {
        m_musig2UnlockCtx = std::make_unique<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!m_musig2UnlockCtx->isValid()) {
            m_musig2UnlockCtx.reset();
            setBanner(tr("MuSig2 nonce üretimi için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    const QStringList sortedPks = sortedMuSig2PubKeys();
    setBusy(true, tr("MuSig2 Tur 1 gizli nonce (RAM) ve genel pubNonce üretiliyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->musig2NonceGen(m_session.myPubKey, msgHash, sortedPks, m_session.vault.merkleRoot,
                                 nullptr, [self, isCoopExit, msgHash](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->releaseMuSig2Unlock();
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString handle = QString::fromStdString(find_value(res, "nonceHandle").get_str());
        const QString pubNonce = QString::fromStdString(find_value(res, "pubNonce").get_str());
        if (handle.isEmpty() || pubNonce.isEmpty()) {
            self->releaseMuSig2Unlock();
            self->setBanner(tr("musig2 nonce_gen eksik yanıt döndürdü."), BannerTone::Error);
            return;
        }
        self->m_session.activeNonceHandle = handle;
        self->m_session.activeNonceContext = (isCoopExit ? QStringLiteral("coop:") : QStringLiteral("protx:")) + msgHash;
        if (isCoopExit) {
            self->m_session.coopPubNonces.insert(self->m_session.myPubKey, pubNonce);
        } else {
            self->m_session.protxPubNonces.insert(self->m_session.myPubKey, pubNonce);
        }
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ Tur 1 pubNonce üretildi ve gizli nonce RAM'de kilitlendi. KTSM1 paketini kopyalayıp ortaklarla paylaşın."),
                        BannerTone::Success);
    });
}

void SharedMNWizardDialog::runMuSig2Round2(bool isCoopExit)
{
    if (m_session.activeNonceHandle.isEmpty()) {
        setBanner(tr("RAM'deki MuSig2 nonce oturumu kaybolmuş. 'Tur 1'i Yeniden Başlat' düğmesine basın."), BannerTone::Error);
        return;
    }
    QString verifyErr;
    const bool draftOk = isCoopExit
        ? SharedMNController::verifyCoopExitDraftForSigning(m_session, verifyErr)
        : SharedMNController::verifyProRegDraftForSigning(m_session, verifyErr);
    if (!draftOk) {
        setBanner(tr("Güvenlik doğrulaması başarısız: %1").arg(verifyErr), BannerTone::Error);
        return;
    }
    const QString msgHash = isCoopExit ? m_session.coopExit.keyPathMsgHash : m_session.protx.keyPathMsgHash;
    const QString expectedNonceCtx = (isCoopExit ? QStringLiteral("coop:") : QStringLiteral("protx:")) + msgHash;
    if (m_session.activeNonceContext != expectedNonceCtx) {
        setBanner(tr("Aktif MuSig2 nonce güncel işlem özetiyle eşleşmiyor; Tur 1'i yeniden başlatın."), BannerTone::Error);
        return;
    }
    const QStringList sortedPks = sortedMuSig2PubKeys();
    const QMap<QString, QString>& nonceMap = isCoopExit ? m_session.coopPubNonces : m_session.protxPubNonces;

    QStringList orderedNonces;
    for (const QString& pk : sortedPks) {
        const QString pn = nonceMap.value(pk);
        if (pn.isEmpty()) {
            setBanner(tr("Ortak %1 için Tur 1 pubNonce henüz gelmedi.").arg(pk.left(12)), BannerTone::Warning);
            return;
        }
        orderedNonces.append(pn);
    }

    if (m_walletModel && !m_musig2UnlockCtx) {
        m_musig2UnlockCtx = std::make_unique<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!m_musig2UnlockCtx->isValid()) {
            m_musig2UnlockCtx.reset();
            setBanner(tr("MuSig2 imzalama için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("MuSig2 Tur 2 kısmi imza oluşturuluyor (partial_sign)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->musig2PartialSign(m_session.activeNonceHandle, m_session.myPubKey, msgHash,
                                    sortedPks, orderedNonces, m_session.vault.merkleRoot,
                                    nullptr, [self, isCoopExit](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        // partial_sign scrubs secNonce on first attempt; clear RAM handle and release unlock context cleanly
        self->m_session.activeNonceHandle.clear();
        self->m_session.activeNonceContext.clear();
        self->releaseMuSig2Unlock();
        self->setBusy(false);

        if (!ok || !res.isObject()) {
            self->syncAllViewsFromSession();
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString pSig = QString::fromStdString(find_value(res, "partialSig").get_str());
        if (pSig.isEmpty()) {
            self->syncAllViewsFromSession();
            self->setBanner(tr("musig2 partial_sign boş kısmi imza döndürdü."), BannerTone::Error);
            return;
        }
        if (isCoopExit) {
            self->m_session.coopPartialSigs.insert(self->m_session.myPubKey, pSig);
        } else {
            self->m_session.protxPartialSigs.insert(self->m_session.myPubKey, pSig);
        }
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ Tur 2 kısmi imzanız oluşturuldu! KTSM1 paketini koordinatöre gönderin."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::resetMuSig2Rounds(bool isCoopExit)
{
    m_session.activeNonceHandle.clear();
    m_session.activeNonceContext.clear();
    releaseMuSig2Unlock();
    if (isCoopExit) {
        m_session.coopPubNonces.clear();
        m_session.coopPartialSigs.clear();
    } else {
        m_session.protxPubNonces.clear();
        m_session.protxPartialSigs.clear();
    }
    persistSession();
    syncAllViewsFromSession();
    setBanner(tr("MuSig2 turları sıfırlandı. Tüm ortaklar güncel KTSM1 paketi ile Tur 1'i yeniden başlatabilir."), BannerTone::Warning);
}

void SharedMNWizardDialog::onProtxPrepareClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const QString service = m_editProtxService->text().trimmed();
    const QString opBlsPub = m_editProtxOpBlsPub->text().trimmed().toLower();
    const QString opBlsPoP = m_editProtxOpBlsPoP->text().trimmed().toLower();
    const QString voteAddr = m_editProtxVoteAddr->text().trimmed();
    const int opRewardBps = static_cast<int>(std::llround(m_spinProtxOpRewardPct->value() * 100.0));

    if (service.isEmpty() || !IsHexFixedLen(opBlsPub, 96) || !IsHexFixedLen(opBlsPoP, 192)) {
        setBanner(tr("Geçerli VPS IP:Port, 96-hex BLS PubKey ve 192-hex BLS PoP girin."), BannerTone::Error);
        return;
    }
    if (!IsP2PKHDestination(voteAddr)) {
        setBanner(tr("Oylama adresi mutlaka P2PKH (legacy K...) adresi olmalıdır ('Yeni P2PKH Adres' kullanın)."), BannerTone::Error);
        return;
    }

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("ProRegTx taslağı oluşturmak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("ProRegTx taslağı hazırlanıyor (protx register_shared prepare)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->protxRegisterSharedPrepare(
        m_session.colTxid, m_session.colVout, service, m_session.vault.ownerPubKey,
        opBlsPub, voteAddr, opRewardBps, m_session.participants, opBlsPoP, unlockCtx,
        [self, service, opBlsPub, opBlsPoP, voteAddr, opRewardBps](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_session.protx.service = service;
        self->m_session.protx.opBlsPub = opBlsPub;
        self->m_session.protx.opBlsPoP = opBlsPoP;
        self->m_session.protx.voteAddr = voteAddr;
        self->m_session.protx.opRewardBps = opRewardBps;
        self->m_session.protx.txHex = QString::fromStdString(find_value(res, "txHex").get_str());
        self->m_session.protx.inputsHash = QString::fromStdString(find_value(res, "inputsHash").get_str());
        self->m_session.protx.signHash = QString::fromStdString(find_value(res, "signHash").get_str());
        self->m_session.protx.keyPathMsgHash = QString::fromStdString(find_value(res, "keyPathMsgHash").get_str());
        self->m_session.protxPubNonces.clear();
        self->m_session.protxPartialSigs.clear();
        self->m_session.activeNonceHandle.clear();
        self->m_session.activeNonceContext.clear();
        self->releaseMuSig2Unlock();
        self->m_session.stage = SharedMNStage::Register;
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("ProRegTx taslağı hazır! KTSM1 paketini ortaklara gönderip MuSig2 Tur 1'i başlatın."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onProtxRound1Clicked() { runMuSig2Round1(false); }
void SharedMNWizardDialog::onProtxRound2Clicked() { runMuSig2Round2(false); }
void SharedMNWizardDialog::onProtxResetRoundsClicked() { resetMuSig2Rounds(false); }

void SharedMNWizardDialog::onProtxBroadcastClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const QStringList sortedPks = sortedMuSig2PubKeys();
    QStringList nonces, pSigs;
    for (const QString& pk : sortedPks) {
        const QString n = m_session.protxPubNonces.value(pk);
        const QString s = m_session.protxPartialSigs.value(pk);
        if (n.isEmpty() || s.isEmpty()) {
            setBanner(tr("Ortak %1 için pubNonce veya partialSig eksik.").arg(pk.left(12)), BannerTone::Warning);
            return;
        }
        nonces.append(n);
        pSigs.append(s);
    }

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("ProRegTx yayınlamak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("MuSig2 imzaları birleştiriliyor ve ProRegTx ağa yayınlanıyor..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->musig2Aggregate(sortedPks, nonces, m_session.protx.keyPathMsgHash, pSigs, m_session.vault.merkleRoot,
                                  [self, unlockCtx](bool ok, const UniValue& aggRes, const QString& err) {
        if (!self) return;
        if (!ok || !aggRes.isObject()) {
            self->setBusy(false);
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString sig64 = QString::fromStdString(find_value(aggRes, "signature").get_str());
        self->m_controller->protxRegisterSharedKeypath(
            self->m_session.colTxid, self->m_session.colVout, self->m_session.protx.service,
            self->m_session.vault.ownerPubKey, self->m_session.protx.opBlsPub, self->m_session.protx.voteAddr,
            self->m_session.protx.opRewardBps, self->m_session.participants, self->m_session.protx.txHex,
            sig64, self->m_session.protx.opBlsPoP, unlockCtx,
            [self](bool pOk, const UniValue& pRes, const QString& pErr) {
            if (!self) return;
            self->setBusy(false);
            if (!pOk || !pRes.isStr()) {
                self->setBanner(SharedMNController::formatRpcErrorForUser(pErr), BannerTone::Error);
                return;
            }
            self->m_session.protx.proTxHash = QString::fromStdString(pRes.get_str());
            self->m_session.stage = SharedMNStage::Active;
            self->persistSession();
            self->syncAllViewsFromSession();
            self->setBanner(tr("✓ Paylaşımlı Masternode başarıyla kaydedildi! ProTxHash: %1").arg(self->m_session.protx.proTxHash),
                            BannerTone::Success);
            self->onProtxRefreshInfoClicked();
        });
    });
}

void SharedMNWizardDialog::onProtxRefreshInfoClicked()
{
    const QString proTx = m_session.protx.proTxHash.trimmed();
    if (proTx.isEmpty()) return;
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->protxInfo(proTx, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        if (!ok || !res.isObject()) {
            if (self->m_editProtxInfoSummary) {
                self->m_editProtxInfoSummary->setPlainText(SharedMNController::formatRpcErrorForUser(err));
            }
            return;
        }
        if (self->m_editProtxInfoSummary) {
            self->m_editProtxInfoSummary->setPlainText(QString::fromStdString(res.write(2)));
        }
    });
}

void SharedMNWizardDialog::onRotPrepareClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const QString proTx = m_editRotProTxHash->text().trimmed();
    const QString newPub = m_editRotOpBlsPub->text().trimmed().toLower();
    const QString newPoP = m_editRotOpBlsPoP->text().trimmed().toLower();
    const QString newVote = m_editRotVoteAddr->text().trimmed();

    if (!IsHexFixedLen(proTx, 64) || !IsHexFixedLen(newPub, 96) || !IsHexFixedLen(newPoP, 192)) {
        setBanner(tr("Geçerli ProTxHash (64 hex), yeni 96-hex BLS PubKey ve 192-hex BLS PoP girin."), BannerTone::Error);
        return;
    }
    if (!IsP2PKHDestination(newVote)) {
        setBanner(tr("Yeni oylama adresi P2PKH (legacy) formatında olmalıdır."), BannerTone::Error);
        return;
    }

    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("Operatör değişikliği taslağı için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("Operatör rotasyon işlemi hazırlanıyor (update_registrar_shared prepare)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->protxUpdateRegistrarPrepare(
        proTx, newPub, newVote, m_session.vault.leaf1ScriptHex, newPoP, unlockCtx,
        [self, proTx, newPub, newPoP, newVote](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_session.rotation.proTxHash = proTx;
        self->m_session.rotation.newOpBlsPub = newPub;
        self->m_session.rotation.newOpBlsPoP = newPoP;
        self->m_session.rotation.newVoteAddr = newVote;
        self->m_session.rotation.txHex = QString::fromStdString(find_value(res, "txHex").get_str());
        self->m_session.rotation.signHash = QString::fromStdString(find_value(res, "signHash").get_str());
        self->m_session.rotation.leafHash = QString::fromStdString(find_value(res, "leafHash").get_str());
        self->m_session.rotation.tapscriptMsgHash = QString::fromStdString(find_value(res, "tapscriptMsgHash").get_str());
        self->m_session.rotation.leafSignatures.clear();
        self->m_session.stage = SharedMNStage::RotateOperator;
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("Operatör değişikliği taslağı hazır. KTSM1 paketini en az %1 yöneticiye imzalatın.").arg(self->m_session.adminM),
                        BannerTone::Success);
    });
}

void SharedMNWizardDialog::onRotSignLeafClicked()
{
    if (m_session.rotation.signHash.isEmpty() || m_session.vault.leaf1ScriptHex.isEmpty() || m_session.vault.leaf1ControlBlockHex.isEmpty()) {
        setBanner(tr("Önce rotasyon taslağı ve kasa Tapscript yaprağı yüklenmelidir."), BannerTone::Warning);
        return;
    }
    QString verifyErr;
    if (!SharedMNController::verifyRotationDraftForSigning(m_session, verifyErr)) {
        setBanner(tr("Güvenlik doğrulaması başarısız: %1").arg(verifyErr), BannerTone::Error);
        return;
    }
    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("Yönetici yaprağını imzalamak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("Yönetici Tapscript yaprağı imzalanıyor (sign_protx_leaf)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->signProTxLeaf(
        m_session.rotation.signHash, m_session.vault.leaf1ScriptHex, m_session.vault.leaf1ControlBlockHex,
        m_session.myPubKey, m_session.rotation.leafSignatures, unlockCtx,
        [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const UniValue& sigsArr = find_value(res, "signatures");
        if (sigsArr.isArray()) {
            self->m_session.rotation.leafSignatures.clear();
            for (size_t i = 0; i < sigsArr.size(); ++i) {
                self->m_session.rotation.leafSignatures.append(sigsArr[i].isStr()
                    ? QString::fromStdString(sigsArr[i].get_str())
                    : QString());
            }
        }
        self->persistSession();
        self->syncAllViewsFromSession();
        const int signedCount = find_value(res, "signedCount").isNum() ? find_value(res, "signedCount").get_int() : 0;
        self->setBanner(tr("✓ Yönetici imzası eklendi (%1 / %2). KTSM1 paketini koordinatörle paylaşın.")
                            .arg(signedCount)
                            .arg(self->m_session.adminM),
                        BannerTone::Success);
    });
}

void SharedMNWizardDialog::onRotBroadcastClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
    if (m_walletModel) {
        unlockCtx = std::make_shared<WalletModel::UnlockContext>(m_walletModel->requestUnlock());
        if (!unlockCtx->isValid()) {
            setBanner(tr("Operatör değişikliği yayınlamak için cüzdan kilidi açılmadı."), BannerTone::Warning);
            return;
        }
    }

    setBusy(true, tr("Operatör değişikliği ağa yayınlanıyor (update_registrar_shared tapscript)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->protxUpdateRegistrarTapscript(
        m_session.rotation.proTxHash, m_session.rotation.newOpBlsPub, m_session.rotation.newVoteAddr,
        m_session.rotation.txHex, m_session.vault.leaf1ScriptHex, m_session.vault.leaf1ControlBlockHex,
        m_session.rotation.leafSignatures, m_session.rotation.newOpBlsPoP, unlockCtx,
        [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isStr()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString txid = QString::fromStdString(res.get_str());
        self->m_session.protx.opBlsPub = self->m_session.rotation.newOpBlsPub;
        self->m_session.protx.opBlsPoP = self->m_session.rotation.newOpBlsPoP;
        self->m_session.protx.voteAddr = self->m_session.rotation.newVoteAddr;
        self->m_session.stage = SharedMNStage::Active;
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("✓ Operatör değişikliği yayınlandı (ProUpRegTx TXID: %1)").arg(txid), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onCoopBuildClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    if (m_session.colTxid.isEmpty() || m_session.colVout < 0) {
        setBanner(tr("Ortak çıkış için geçerli teminat outpoint gerekli."), BannerTone::Warning);
        return;
    }
    setBusy(true, tr("Anında ortak çıkış işlemi hazırlanıyor (build_coop_exit)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->buildCoopExit(
        m_session.colTxid, m_session.colVout, m_session.csvLock, m_session.adminM,
        m_session.participants, m_session.refundFeeSat, m_session.collateralSat,
        [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        self->m_session.coopExit.txid = QString::fromStdString(find_value(res, "txid").get_str());
        self->m_session.coopExit.txHex = QString::fromStdString(find_value(res, "hex").get_str());
        self->m_session.coopExit.keyPathMsgHash = QString::fromStdString(find_value(res, "keyPathMsgHash").get_str());
        self->m_session.coopExit.feeSat = find_value(res, "feeSat").isNum() ? find_value(res, "feeSat").get_int64() : self->m_session.refundFeeSat;
        self->m_session.coopPubNonces.clear();
        self->m_session.coopPartialSigs.clear();
        if (self->m_session.activeNonceContext.startsWith(QStringLiteral("coop"))) {
            self->m_session.activeNonceHandle.clear();
            self->m_session.activeNonceContext.clear();
            self->releaseMuSig2Unlock();
        }
        if (self->m_tblCoopOutputs) {
            const UniValue& outs = find_value(res, "outputs");
            if (outs.isArray()) {
                self->m_tblCoopOutputs->setRowCount(0);
                for (size_t i = 0; i < outs.size(); ++i) {
                    const int r = self->m_tblCoopOutputs->rowCount();
                    self->m_tblCoopOutputs->insertRow(r);
                    self->m_tblCoopOutputs->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(find_value(outs[i], "address").get_str())));
                    const qint64 sat = find_value(outs[i], "amountSat").get_int64();
                    self->m_tblCoopOutputs->setItem(r, 1, new QTableWidgetItem(BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, sat)));
                }
            }
        }
        self->persistSession();
        self->syncAllViewsFromSession();
        self->setBanner(tr("Ortak çıkış taslağı hazır! KTSM1 paketini kopyalayıp tüm ortaklarla MuSig2 Tur 1'i çalıştırın."), BannerTone::Success);
    });
}

void SharedMNWizardDialog::onCoopRound1Clicked() { runMuSig2Round1(true); }
void SharedMNWizardDialog::onCoopRound2Clicked() { runMuSig2Round2(true); }
void SharedMNWizardDialog::onCoopResetRoundsClicked() { resetMuSig2Rounds(true); }

void SharedMNWizardDialog::onCoopBroadcastClicked()
{
    if (m_session.role != SharedMNRole::Coordinator) return;
    const QStringList sortedPks = sortedMuSig2PubKeys();
    QStringList nonces, pSigs;
    for (const QString& pk : sortedPks) {
        const QString n = m_session.coopPubNonces.value(pk);
        const QString s = m_session.coopPartialSigs.value(pk);
        if (n.isEmpty() || s.isEmpty()) {
            setBanner(tr("Ortak %1 için ortak çıkış pubNonce veya partialSig eksik.").arg(pk.left(12)), BannerTone::Warning);
            return;
        }
        nonces.append(n);
        pSigs.append(s);
    }

    QStringList summaryLines;
    for (const auto& p : m_session.participants) {
        summaryLines.append(QStringLiteral("• %1 → %2").arg(p.payoutAddress,
                                                              BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, m_session.exitPayoutForBps(p.shareBps))));
    }
    if (!showThemedConfirm(
            this,
            tr("Anında Ortak Çıkışı Onayla ve Yayınla?"),
            tr("Bu işlem teminat UTXO'sunu harcayarak Masternode'u kalıcı olarak sonlandıracak ve payları aşağıdaki adreslere dağıtacaktır:\n\n%1\n\nDevam edilsin mi?")
                .arg(summaryLines.join(QStringLiteral("\n"))),
            tr("Birleştir && Çıkışı Yayınla"), tr("İptal"), /*isDanger=*/true)) {
        return;
    }

    setBusy(true, tr("Ortak çıkış imzaları birleştiriliyor ve doğrulanıyor (musig2 aggregate + finalize_coop_exit)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->musig2Aggregate(sortedPks, nonces, m_session.coopExit.keyPathMsgHash, pSigs, m_session.vault.merkleRoot,
                                  [self](bool ok, const UniValue& aggRes, const QString& err) {
        if (!self) return;
        if (!ok || !aggRes.isObject()) {
            self->setBusy(false);
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        const QString sig64 = QString::fromStdString(find_value(aggRes, "signature").get_str());
        self->m_controller->finalizeCoopExit(self->m_session.coopExit.txHex, sig64, [self](bool fOk, const UniValue& fRes, const QString& fErr) {
            if (!self) return;
            if (!fOk || !fRes.isObject()) {
                self->setBusy(false);
                self->setBanner(SharedMNController::formatRpcErrorForUser(fErr), BannerTone::Error);
                return;
            }
            const QString finalHex = QString::fromStdString(find_value(fRes, "hex").get_str());
            self->m_controller->sendRawTransaction(finalHex, [self](bool sOk, const UniValue& sRes, const QString& sErr) {
                if (!self) return;
                self->setBusy(false);
                if (!sOk || !sRes.isStr()) {
                    self->setBanner(SharedMNController::formatRpcErrorForUser(sErr), BannerTone::Error);
                    return;
                }
                const QString txid = QString::fromStdString(sRes.get_str());
                self->m_session.stage = SharedMNStage::CoopExit;
                self->persistSession();
                if (self->m_editCoopTxidOut) self->m_editCoopTxidOut->setText(txid);
                self->syncAllViewsFromSession();
                self->setBanner(tr("✓ Anında ortak çıkış ağa yayınlandı! TXID: %1").arg(txid), BannerTone::Success);
            });
        });
    });
}

void SharedMNWizardDialog::onCtvExitClicked()
{
    const bool csvTimeBased = CsvLockIsTimeBased(m_session.csvLock);
    const int csvUnits = std::max(1, static_cast<int>(CsvLockRawUnits(m_session.csvLock)));
    const qint64 csvTargetSecs = static_cast<qint64>(csvUnits) * 512LL;
    const bool ctvMature = (!m_session.colTxid.isEmpty() && m_session.colVout >= 0 &&
                            (csvTimeBased
                                ? (m_colConfs > 0 && m_colElapsedCsvSeconds >= csvTargetSecs)
                                : (m_colConfs >= csvUnits)));
    if (!ctvMature) {
        setBanner(csvTimeBased
            ? tr("Zaman bazlı CSV kilidi (%1 gün) henüz dolmadı.").arg(QString::number(CsvBlocksToDays(m_session.csvLock), 'f', 1))
            : tr("CSV kilidi (%1 blok) henüz dolmadı.").arg(csvUnits),
            BannerTone::Warning);
        return;
    }

    setBusy(true, tr("Acil CTV çıkış şablonu doğrulanıyor (build_ctv_exit önizleme)..."));
    QPointer<SharedMNWizardDialog> self(this);
    m_controller->buildCtvExit(
        m_session.colTxid, m_session.colVout, m_session.csvLock, m_session.adminM,
        m_session.participants, m_session.refundFeeSat, /*signWithWallet=*/false,
        m_session.collateralSat, nullptr, [self](bool ok, const UniValue& res, const QString& err) {
        if (!self) return;
        self->setBusy(false);
        if (!ok || !res.isObject()) {
            self->setBanner(SharedMNController::formatRpcErrorForUser(err), BannerTone::Error);
            return;
        }
        QStringList outLines;
        const UniValue& outs = find_value(res, "outputs");
        if (outs.isArray()) {
            for (size_t i = 0; i < outs.size(); ++i) {
                const QString addr = QString::fromStdString(find_value(outs[i], "address").get_str());
                const qint64 sat = find_value(outs[i], "amountSat").get_int64();
                outLines.append(QStringLiteral("• %1 → %2").arg(addr, BitcoinUnits::formatWithUnit(BitcoinUnits::PIV, sat)));
            }
        }
        if (!showThemedConfirm(
                self,
                tr("Acil CTV Çıkışı (1/2): Çıktıları İncele"),
                tr("CTV şablonu aşağıdaki dağıtımı oluşturacaktır:\n\n%1\n\nDevam edilsin mi?")
                    .arg(outLines.join(QStringLiteral("\n"))),
                tr("Devam Et"), tr("İptal"), /*isDanger=*/true)) {
            return;
        }
        if (!showThemedConfirm(
                self,
                tr("Acil CTV Çıkışı (2/2): Kalıcı Yayın Onayı"),
                tr("Bu işlem tek taraflı acil çıkışı ağa kalıcı olarak yayınlayacak ve Masternode teminatını çözecektir.\n\nEmin misiniz?"),
                tr("İmzala && Ağa Yayınla"), tr("Vazgeç"), /*isDanger=*/true)) {
            return;
        }

        std::shared_ptr<WalletModel::UnlockContext> unlockCtx;
        if (self->m_walletModel) {
            unlockCtx = std::make_shared<WalletModel::UnlockContext>(self->m_walletModel->requestUnlock());
            if (!unlockCtx->isValid()) {
                self->setBanner(tr("CTV acil çıkış imzası için cüzdan kilidi açılmadı."), BannerTone::Warning);
                return;
            }
        }
        self->setBusy(true, tr("Acil CTV çıkışı imzalanıyor ve yayınlanıyor..."));
        self->m_controller->buildCtvExit(
            self->m_session.colTxid, self->m_session.colVout, self->m_session.csvLock, self->m_session.adminM,
            self->m_session.participants, self->m_session.refundFeeSat, /*signWithWallet=*/true,
            self->m_session.collateralSat, unlockCtx, [self](bool sOk, const UniValue& sRes, const QString& sErr) {
            if (!self) return;
            if (!sOk || !sRes.isObject()) {
                self->setBusy(false);
                self->setBanner(SharedMNController::formatRpcErrorForUser(sErr), BannerTone::Error);
                return;
            }
            const bool signedFlag = find_value(sRes, "signed").isBool() && find_value(sRes, "signed").get_bool();
            const QString txHex = QString::fromStdString(find_value(sRes, "hex").get_str());
            if (!signedFlag || txHex.isEmpty()) {
                self->setBusy(false);
                self->setBanner(tr("Cüzdan bu CTV çıkışındaki hiçbir katılımcı anahtarına sahip değil."), BannerTone::Error);
                return;
            }
            self->m_controller->sendRawTransaction(txHex, [self](bool bOk, const UniValue& bRes, const QString& bErr) {
                if (!self) return;
                self->setBusy(false);
                if (!bOk || !bRes.isStr()) {
                    self->setBanner(SharedMNController::formatRpcErrorForUser(bErr), BannerTone::Error);
                    return;
                }
                const QString txid = QString::fromStdString(bRes.get_str());
                self->m_session.stage = SharedMNStage::CtvExit;
                self->persistSession();
                if (self->m_editCtvTxidOut) self->m_editCtvTxidOut->setText(txid);
                self->syncAllViewsFromSession();
                self->setBanner(tr("✓ Acil CTV çıkışı yayınlandı! TXID: %1").arg(txid), BannerTone::Success);
            });
        });
    });
}

void SharedMNWizardDialog::applyModernTheme(bool isLight)
{
    if (!m_rootFrame) return;

    const QString canvasBg  = isLight ? QStringLiteral("#F8FAFC") : QStringLiteral("#0B1120");
    const QString cardBg    = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#131B2E");
    const QString cardBrd   = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#253554");
    const QString titleCol  = isLight ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9");
    const QString subCol    = isLight ? QStringLiteral("#475569") : QStringLiteral("#94A3B8");
    const QString inputBg   = isLight ? QStringLiteral("#FFFFFF") : QStringLiteral("#0F172A");
    const QString inputBrd  = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#2D3F63");
    const QString priBg     = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0");
    const QString priHov    = isLight ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2");
    const QString secBg     = isLight ? QStringLiteral("#F1F5F9") : QStringLiteral("#1D2A47");
    const QString secHov    = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#27385E");
    const QString secPress  = isLight ? QStringLiteral("#CBD5E1") : QStringLiteral("#152038");
    const QString secBrd    = isLight ? QStringLiteral("#94A3B8") : QStringLiteral("#364C7A");
    const QString pillBg    = isLight ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A");
    const QString pillFg    = isLight ? QStringLiteral("#3E5B94") : QStringLiteral("#A8C1EE");
    const QString disBg     = isLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E293B");
    const QString disFg     = isLight ? QStringLiteral("#94A3B8") : QStringLiteral("#64748B");
    const QString warnBg    = isLight ? QStringLiteral("#FFFBEB") : QStringLiteral("#78350F");
    const QString warnFg    = isLight ? QStringLiteral("#92400E") : QStringLiteral("#FDE68A");
    const QString warnBrd   = isLight ? QStringLiteral("#F59E0B") : QStringLiteral("#D97706");
    const QString dngBg     = isLight ? QStringLiteral("#DC2626") : QStringLiteral("#B91C1C");
    const QString dngHov    = isLight ? QStringLiteral("#B91C1C") : QStringLiteral("#991B1B");
    const QString chkIcon   = isLight ? QStringLiteral("://ic-check-active") : QStringLiteral("://ic-check-liliac-on");

    const QString css =
        QStringLiteral(
            "QFrame#smwRootFrame { background-color: %1; color: %4; }"
            "QFrame[smwCard=\"true\"] { background-color: %2; border: 1px solid %3; border-radius: 10px; color: %4; }"
            "QGroupBox { background-color: %2; border: 1px solid %3; border-radius: 10px; margin-top: 16px; padding-top: 14px; color: %4; font-size: 13px; font-weight: 700; }"
            "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 14px; top: 4px; padding: 2px 8px; background-color: %2; border-radius: 4px; color: %4; font-size: 13px; font-weight: 700; }"
            "QLabel { color: %4; background: transparent; font-size: 13px; }"
            "QLabel[smwTitle=\"true\"] { font-size: 18px; font-weight: 700; color: %4; }"
            "QLabel[smwCardTitle=\"true\"] { font-size: 13px; font-weight: 700; color: %4; margin-bottom: 2px; }"
            "QLabel[smwBold=\"true\"] { font-weight: 700; }"
            "QLabel[smwPill=\"true\"] { background-color: %5; color: %6; border: 1px solid %3; border-radius: 9px; padding: 4px 10px; font-size: 12px; font-weight: 600; }"
            "QLabel[smwWarnBox=\"true\"] { background-color: %7; color: %8; border: 1px solid %9; border-radius: 7px; padding: 8px 12px; font-size: 12px; font-weight: 600; }"
            "QCheckBox, QCheckBox:checked { color: %4; background: transparent; spacing: 8px; font-size: 13px; font-weight: 500; }"
        ).arg(canvasBg, cardBg, cardBrd, titleCol, pillBg, pillFg, warnBg, warnFg, warnBrd) +
        QStringLiteral(
            "QGroupBox::indicator, QCheckBox::indicator { width: 18px; height: 18px; }"
            "QGroupBox::indicator:unchecked, QCheckBox::indicator:unchecked { image: url(\"://ic-check-box\"); }"
            "QGroupBox::indicator:checked, QCheckBox::indicator:checked { image: url(\"%2\"); }"
            "QLineEdit, QPlainTextEdit { background-color: %3; color: %1; border: 1.5px solid %4; border-radius: 6px; padding: 5px 10px; font-size: 13px; }"
            "QLineEdit { min-height: 28px; }"
            "QSpinBox, QDoubleSpinBox { background-color: %3; color: %1; border: 1.5px solid %4; border-radius: 6px; padding: 4px 24px 4px 10px; min-height: 28px; font-size: 13px; }"
            "QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border: none; background: transparent; image: url(\"://ic-arrow-drop-up-purple\"); }"
            "QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border: none; background: transparent; image: url(\"://ic-arrow-drop-down-purple\"); }"
            "QComboBox { background-color: %3; color: %1; border: 1.5px solid %4; border-radius: 6px; padding: 4px 26px 4px 10px; min-height: 28px; font-size: 13px; }"
            "QTableWidget { background-color: %3; color: %1; border: 1px solid %4; border-radius: 6px; gridline-color: %5; font-size: 12px; }"
            "QTableWidget::item { padding: 4px 8px; }"
            "QDoubleSpinBox[smwTableSpin=\"true\"] { background-color: %3; color: %1; border: 1px solid %4; border-radius: 5px; padding: 0px 18px 0px 6px; min-height: 24px; font-size: 12px; }"
            "QDoubleSpinBox[smwTableSpin=\"true\"]::up-button { subcontrol-origin: padding; subcontrol-position: top right; right: 2px; width: 14px; border: none; background: transparent; image: url(\"://ic-arrow-drop-up-purple\"); }"
            "QDoubleSpinBox[smwTableSpin=\"true\"]::down-button { subcontrol-origin: padding; subcontrol-position: bottom right; right: 2px; width: 14px; border: none; background: transparent; image: url(\"://ic-arrow-drop-down-purple\"); }"
            "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }"
            "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px 0; }"
            "QScrollBar::handle:vertical { background: %5; border-radius: 4px; min-height: 30px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        ).arg(titleCol, chkIcon, inputBg, inputBrd, cardBrd) +
        QStringLiteral(
            "QHeaderView::section { background-color: %1; color: %2; border: none; border-bottom: 1px solid %3; padding: 6px 8px; font-size: 12px; font-weight: 600; }"
            "QTabWidget::pane { border: none; background: transparent; }"
            "QTabBar::tab { background-color: %4; color: %9; border: 1px solid %5; border-radius: 6px; padding: 7px 16px; margin-right: 6px; font-size: 13px; font-weight: 600; }"
            "QTabBar::tab:selected { background-color: %6; color: %7; border-color: %8; }"
        ).arg(cardBg, subCol, cardBrd, secBg, secBrd, pillBg, pillFg, priBg, titleCol) +
        QStringLiteral(
            "QPushButton[smwPrimary=\"true\"] { background-color: %1; color: #FFFFFF; border: 1px solid %1; border-radius: 7px; padding: 6px 14px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[smwPrimary=\"true\"]:hover:enabled { background-color: %2; border-color: %2; }"
            "QPushButton[smwPrimary=\"true\"]:pressed:enabled { background-color: %2; }"
            "QPushButton[smwDanger=\"true\"] { background-color: %3; color: #FFFFFF; border: 1px solid %3; border-radius: 7px; padding: 6px 14px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[smwDanger=\"true\"]:hover:enabled { background-color: %4; border-color: %4; }"
            "QPushButton[smwSecondary=\"true\"], QPushButton[smwStepBtn=\"true\"] { background-color: %5; color: %9; border: 1px solid %8; border-radius: 7px; padding: 6px 12px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[smwSecondary=\"true\"]:hover:enabled, QPushButton[smwStepBtn=\"true\"]:hover:enabled { background-color: %6; border-color: %1; }"
            "QPushButton[smwSecondary=\"true\"]:pressed:enabled, QPushButton[smwStepBtn=\"true\"]:pressed:enabled { background-color: %7; }"
            "QPushButton[smwTableBtn=\"true\"] { background-color: %5; color: %9; border: 1px solid %8; border-radius: 5px; padding: 0px 6px; font-size: 12px; font-weight: 500; }"
            "QPushButton[smwTableBtn=\"true\"]:hover:enabled { background-color: %6; border-color: %1; }"
            "QPushButton[smwTableBtn=\"true\"]:pressed:enabled { background-color: %7; }"
        ).arg(priBg, priHov, dngBg, dngHov, secBg, secHov, secPress, secBrd, titleCol) +
        QStringLiteral(
            "QPushButton[smwStepBtn=\"true\"]:checked { background-color: %2; color: %3; border: 1.5px solid %1; }"
            "QPushButton[smwPreset=\"true\"] { background-color: %4; color: %7; border: 1.5px solid %5; border-radius: 7px; padding: 6px 14px; min-height: 28px; font-size: 13px; font-weight: 600; }"
            "QPushButton[smwPreset=\"true\"]:hover:enabled { background-color: %2; color: %3; border-color: %1; }"
            "QPushButton[smwPreset=\"true\"]:pressed:enabled { background-color: %6; }"
            "QPushButton[smwPreset=\"true\"]:checked { background-color: %2; color: %3; border: 1.5px solid %1; font-weight: 700; }"
            "QPushButton[smwToggle=\"true\"] { background-color: transparent; color: %1; border: 1px dashed %5; border-radius: 6px; padding: 4px 10px; min-height: 24px; font-size: 12px; font-weight: 600; text-align: left; }"
            "QPushButton[smwToggle=\"true\"]:hover:enabled { background-color: %2; color: %3; border-color: %1; }"
            "QPushButton[smwToggle=\"true\"]:checked { background-color: %2; color: %3; border-style: solid; border-color: %1; }"
        ).arg(priBg, pillBg, pillFg, secBg, secBrd, secPress, titleCol) +
        QStringLiteral(
            "QFrame[smwCoach=\"true\"] { background-color: %8; border: 1.5px solid %7; border-radius: 10px; }"
            "QLabel[smwCoachTitle=\"true\"] { color: %9; font-size: 12px; font-weight: 700; }"
            "QPushButton:disabled { background-color: %1; color: %2; border-color: %3; }"
            "QProgressBar { min-height: 20px; border: 1px solid %5; border-radius: 6px; background-color: %4; color: %6; text-align: center; font-size: 12px; font-weight: 600; }"
            "QProgressBar::chunk { background-color: %7; border-radius: 5px; }"
        ).arg(disBg, disFg, secBrd, inputBg, inputBrd, titleCol, priBg, pillBg, pillFg);

    m_rootFrame->setStyleSheet(css);
}
