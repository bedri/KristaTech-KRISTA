// Copyright (c) 2011-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "guiutil.h"

#include "bitcoinaddressvalidator.h"
#include "bitcoinunits.h"
#include "chainparams.h"
#include "qvalidatedlineedit.h"
#include "walletmodel.h"

#include "init.h"
#include "main.h"
#include "crypto/sha256.h"
#include "primitives/transaction.h"
#include "protocol.h"
#include "script/script.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "util.h"
#include "qt/kristatech/qtutils.h"

#ifdef WIN32
#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif
#define _WIN32_WINNT 0x0501
#ifdef _WIN32_IE
#undef _WIN32_IE
#endif
#define _WIN32_IE 0x0501
#define WIN32_LEAN_AND_MEAN 1
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "shellapi.h"
#include "shlobj.h"
#include "shlwapi.h"
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QLocale>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QFileDialog>
#include <QFont>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProcess>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTextDocument> // for Qt::mightBeRichText
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <QVariant>
#include <QMouseEvent>



#if defined(Q_OS_MAC)
extern double NSAppKitVersionNumber;
#if !defined(NSAppKitVersionNumber10_8)
#define NSAppKitVersionNumber10_8 1187
#endif
#if !defined(NSAppKitVersionNumber10_9)
#define NSAppKitVersionNumber10_9 1265
#endif
#endif

#define URI_SCHEME "kristatech"

#if defined(Q_OS_MAC)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

#include <CoreServices/CoreServices.h>
#include <QProcess>

void ForceActivation();
#endif

namespace GUIUtil
{
QString dateTimeStr(const QDateTime& date)
{
    return QLocale().toString(date.date(), QLocale::ShortFormat) + QString(" ") + date.toString("hh:mm");
}

QString dateTimeStrWithSeconds(const QDateTime& date)
{
    return QLocale().toString(date.date(), QLocale::ShortFormat) + QString(" ") + date.toString("hh:mm:ss");
}

QString dateTimeStr(qint64 nTime)
{
    return dateTimeStr(QDateTime::fromSecsSinceEpoch(nTime));
}

QFont bitcoinAddressFont()
{
    QFont font("Monospace");
    font.setStyleHint(QFont::Monospace);
    return font;
}

/**
 * Parse a string into a number of base monetary units and
 * return validity.
 * @note Must return 0 if !valid.
 */
CAmount parseValue(const QString& text, int displayUnit, bool* valid_out)
{
    CAmount val = 0;
    bool valid = BitcoinUnits::parse(displayUnit, text, &val);
    if (valid) {
        if (val < 0 || val > BitcoinUnits::maxMoney())
            valid = false;
    }
    if (valid_out)
        *valid_out = valid;
    return valid ? val : 0;
}

QString formatBalance(CAmount amount, int nDisplayUnit)
{
    return (amount == 0) ? ("0.00 " + BitcoinUnits::name(nDisplayUnit)) : BitcoinUnits::floorHtmlWithUnit(nDisplayUnit, amount, false, BitcoinUnits::separatorAlways, true);
}

void setupAddressWidget(QValidatedLineEdit* widget, QWidget* parent)
{
    parent->setFocusProxy(widget);

    widget->setFont(bitcoinAddressFont());
    // We don't want translators to use own addresses in translations
    // and this is the only place, where this address is supplied.
    widget->setPlaceholderText(QObject::tr("Enter KRISTA address (KT... / kt1q... / kt1p...)"));
    widget->setValidator(new BitcoinAddressEntryValidator(parent));
    widget->setCheckValidator(new BitcoinAddressCheckValidator(parent));
}

void setupAmountWidget(QLineEdit* widget, QWidget* parent)
{
    QRegularExpression rx("^(\\d{0,8})(\\.\\d{1,8})?$");
    QValidator *validator = new QRegularExpressionValidator(rx, widget);
    widget->setValidator(validator);
}

void updateWidgetTextAndCursorPosition(QLineEdit* widget, const QString& str)
{
    const int cpos = widget->cursorPosition();
    widget->setText(str);
    if (cpos > str.size()) return;
    widget->setCursorPosition(cpos);
}

bool parseBitcoinURI(const QUrl& uri, SendCoinsRecipient* out)
{
    // return if URI is not valid or is no KRISTA: URI
    if (!uri.isValid() || uri.scheme() != QString(URI_SCHEME))
        return false;

    SendCoinsRecipient rv;
    rv.address = uri.path();
    // Trim any following forward slash which may have been added by the OS
    if (rv.address.endsWith("/")) {
        rv.address.truncate(rv.address.length() - 1);
    }
    rv.amount = 0;

    QUrlQuery uriQuery(uri);
    QList<QPair<QString, QString> > items = uriQuery.queryItems();
    for (QList<QPair<QString, QString> >::iterator i = items.begin(); i != items.end(); i++)
    {
        bool fShouldReturnFalse = false;
        if (i->first.startsWith("req-")) {
            i->first.remove(0, 4);
            fShouldReturnFalse = true;
        }

        if (i->first == "label") {
            rv.label = i->second;
            fShouldReturnFalse = false;
        }
        if (i->first == "message") {
            rv.message = i->second;
            fShouldReturnFalse = false;
        } else if (i->first == "amount") {
            if (!i->second.isEmpty()) {
                const QString& amtStr = i->second;
                bool validUriAmt = true;
                bool seenDot = false;
                int digitsBeforeDot = 0;
                int digitsAfterDot = 0;
                for (const QChar& ch : amtStr) {
                    if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) {
                        if (seenDot) {
                            ++digitsAfterDot;
                        } else {
                            ++digitsBeforeDot;
                        }
                    } else if (ch == QLatin1Char('.') && !seenDot) {
                        seenDot = true;
                    } else {
                        validUriAmt = false;
                        break;
                    }
                }
                if (!validUriAmt || digitsBeforeDot == 0 || (seenDot && digitsAfterDot == 0)) {
                    return false;
                }
                if (!BitcoinUnits::parse(BitcoinUnits::PIV, amtStr, &rv.amount)) {
                    return false;
                }
                if (rv.amount < 0 || !Params().GetConsensus().MoneyRange(rv.amount)) {
                    return false;
                }
            }
            fShouldReturnFalse = false;
        }

        if (fShouldReturnFalse)
            return false;
    }
    if (out) {
        *out = rv;
    }
    return true;
}

bool parseBitcoinURI(QString uri, SendCoinsRecipient* out)
{
    // Convert kristatech:// to kristatech:
    //
    //    Cannot handle this later, because kristatech:// will cause Qt to see the part after // as host,
    //    which will lower-case it (and thus invalidate the address).
    if (uri.startsWith(URI_SCHEME "://", Qt::CaseInsensitive)) {
        uri.replace(0, std::strlen(URI_SCHEME) + 3, URI_SCHEME ":");
    }
    QUrl uriInstance(uri);
    return parseBitcoinURI(uriInstance, out);
}

QString formatBitcoinURI(const SendCoinsRecipient& info)
{
    QString ret = QString(URI_SCHEME ":%1").arg(info.address);
    int paramCount = 0;

    if (info.amount) {
        ret += QString("?amount=%1").arg(BitcoinUnits::format(BitcoinUnits::PIV, info.amount, false, BitcoinUnits::separatorNever));
        paramCount++;
    }

    if (!info.label.isEmpty()) {
        QString lbl(QUrl::toPercentEncoding(info.label));
        ret += QString("%1label=%2").arg(paramCount == 0 ? "?" : "&").arg(lbl);
        paramCount++;
    }

    if (!info.message.isEmpty()) {
        QString msg(QUrl::toPercentEncoding(info.message));
        ret += QString("%1message=%2").arg(paramCount == 0 ? "?" : "&").arg(msg);
        paramCount++;
    }

    return ret;
}

bool isDust(const QString& address, const CAmount& amount)
{
    CTxDestination dest = DecodeDestination(address.toStdString());
    CScript script = GetScriptForDestination(dest);
    CTxOut txOut(amount, script);
    return txOut.IsDust(::minRelayTxFee);
}

QString HtmlEscape(const QString& str, bool fMultiLine)
{
    QString escaped = str.toHtmlEscaped();
    escaped = escaped.replace(" ", "&nbsp;");
    if (fMultiLine) {
        escaped = escaped.replace("\n", "<br>\n");
    }
    return escaped;
}

QString HtmlEscape(const std::string& str, bool fMultiLine)
{
    return HtmlEscape(QString::fromStdString(str), fMultiLine);
}

void copyEntryData(QAbstractItemView* view, int column, int role)
{
    if (!view || !view->selectionModel())
        return;
    QModelIndexList selection = view->selectionModel()->selectedRows(column);

    if (!selection.isEmpty()) {
        // Copy first item
        setClipboard(selection.at(0).data(role).toString());
    }
}

QVariant getEntryData(QAbstractItemView *view, int column, int role)
{
    if (!view || !view->selectionModel())
        return QVariant();
    QModelIndexList selection = view->selectionModel()->selectedRows(column);

    if (!selection.isEmpty()) {
        // Return first item
        return (selection.at(0).data(role));
    }
    return QVariant();
}

QString getSaveFileName(QWidget* parent, const QString& caption, const QString& dir, const QString& filter, QString* selectedSuffixOut)
{
    QString selectedFilter;
    QString myDir;
    if (dir.isEmpty()) // Default to user documents location
    {
        myDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    else
    {
        myDir = dir;
    }
    /* Directly convert path to native OS path separators */
    QString result = QDir::toNativeSeparators(QFileDialog::getSaveFileName(parent, caption, myDir, filter, &selectedFilter));

    /* Extract first suffix from filter pattern "Description (*.foo)" or "Description (*.foo *.bar ...)" */
    const QRegularExpression filter_re(QRegularExpression::anchoredPattern(QStringLiteral(".* \\(\\*\\.(.*)[ \\)]")));
    QString selectedSuffix;
    const QRegularExpressionMatch filterMatch = filter_re.match(selectedFilter);
    if (filterMatch.hasMatch()) {
        selectedSuffix = filterMatch.captured(1);
    }

    /* Add suffix if needed */
    QFileInfo info(result);
    if (!result.isEmpty()) {
        if (info.suffix().isEmpty() && !selectedSuffix.isEmpty()) {
            /* No suffix specified, add selected suffix */
            if (!result.endsWith("."))
                result.append(".");
            result.append(selectedSuffix);
        }
    }

    /* Return selected suffix if asked to */
    if (selectedSuffixOut) {
        *selectedSuffixOut = selectedSuffix;
    }
    return result;
}

QString getOpenFileName(QWidget* parent, const QString& caption, const QString& dir, const QString& filter, QString* selectedSuffixOut)
{
    QString selectedFilter;
    QString myDir;
    if (dir.isEmpty()) // Default to user documents location
    {
        myDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    else
    {
        myDir = dir;
    }
    /* Directly convert path to native OS path separators */
    QString result = QDir::toNativeSeparators(QFileDialog::getOpenFileName(parent, caption, myDir, filter, &selectedFilter));

    if (selectedSuffixOut) {
        /* Extract first suffix from filter pattern "Description (*.foo)" or "Description (*.foo *.bar ...)" */
        const QRegularExpression filter_re(QRegularExpression::anchoredPattern(QStringLiteral(".* \\(\\*\\.(.*)[ \\)]")));
        QString selectedSuffix;
        const QRegularExpressionMatch filterMatch = filter_re.match(selectedFilter);
        if (filterMatch.hasMatch()) {
            selectedSuffix = filterMatch.captured(1);
        }
        *selectedSuffixOut = selectedSuffix;
    }
    return result;
}

Qt::ConnectionType blockingGUIThreadConnection()
{
    if (QThread::currentThread() != qApp->thread()) {
        return Qt::BlockingQueuedConnection;
    } else {
        return Qt::DirectConnection;
    }
}

bool checkPoint(const QPoint& p, const QWidget* w)
{
    QWidget* atW = QApplication::widgetAt(w->mapToGlobal(p));
    if (!atW) return false;
    return atW->topLevelWidget() == w;
}

bool isObscured(QWidget* w)
{
    return !(checkPoint(QPoint(0, 0), w) && checkPoint(QPoint(w->width() - 1, 0), w) && checkPoint(QPoint(0, w->height() - 1), w) && checkPoint(QPoint(w->width() - 1, w->height() - 1), w) && checkPoint(QPoint(w->width() / 2, w->height() / 2), w));
}

void bringToFront(QWidget* w)
{
#ifdef Q_OS_MAC
    ForceActivation();
#endif

    if (w) {
        // activateWindow() (sometimes) helps with keyboard focus on Windows
        if (w->isMinimized()) {
            w->showNormal();
        } else {
            w->show();
        }
        w->activateWindow();
        w->raise();
    }
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
static QString queryDefaultMimeDesktop(const QString& mimeType)
{
    const QString xdgMimeBin = QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    if (xdgMimeBin.isEmpty()) {
        return QString();
    }
    QProcess proc;
    proc.start(xdgMimeBin, QStringList{QStringLiteral("query"), QStringLiteral("default"), mimeType});
    if (!proc.waitForFinished(300) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return QString();
    }
    const QByteArray out = proc.readAllStandardOutput();
    if (out.isEmpty()) {
        return QString();
    }
    return QString::fromUtf8(out.constData(), out.size()).trimmed().toLower();
}
#endif

/* Open file with the associated application */
bool openFile(fs::path path, bool isTextFile)
{
    bool ret = false;
    boost::system::error_code ec;
    if (fs::exists(path, ec)) {
        const QString qPath = boostPathToQString(path);
#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
        // Static Qt 5.9 runs via XWayland without xdg_activation_v1 tokens; single-instance
        // Wayland apps (Dolphin, Nautilus, Kate) silently open a tab in an existing background
        // window without raising it unless explicitly asked to open a new window.
        const bool isDir = fs::is_directory(path, ec);
        const QByteArray rawDesktopEnv = qgetenv("XDG_CURRENT_DESKTOP") + ":" + qgetenv("DESKTOP_SESSION");
        const QString desktopEnv = QString::fromLocal8Bit(rawDesktopEnv.constData(), rawDesktopEnv.size()).toLower();
        const bool isKde = desktopEnv.contains(QStringLiteral("kde")) || desktopEnv.contains(QStringLiteral("plasma")) || !qgetenv("KDE_FULL_SESSION").isEmpty();
        const bool isGnome = desktopEnv.contains(QStringLiteral("gnome")) || desktopEnv.contains(QStringLiteral("ubuntu"));

        if (isDir) {
            const QString defaultDirApp = queryDefaultMimeDesktop(QStringLiteral("inode/directory"));
            if (defaultDirApp.contains(QStringLiteral("dolphin")) || (defaultDirApp.isEmpty() && isKde)) {
                const QString bin = QStandardPaths::findExecutable(QStringLiteral("dolphin"));
                if (!bin.isEmpty() && QProcess::startDetached(bin, QStringList{QStringLiteral("--new-window"), qPath})) {
                    return true;
                }
            } else if (defaultDirApp.contains(QStringLiteral("nautilus")) || (defaultDirApp.isEmpty() && isGnome)) {
                const QString bin = QStandardPaths::findExecutable(QStringLiteral("nautilus"));
                if (!bin.isEmpty() && QProcess::startDetached(bin, QStringList{QStringLiteral("--new-window"), qPath})) {
                    return true;
                }
            } else {
                const char* fmCandidates[] = {"nemo", "thunar", "caja", "pcmanfm-qt", "pcmanfm"};
                for (const char* fm : fmCandidates) {
                    const QString fmName = QString::fromLatin1(fm);
                    if (defaultDirApp.contains(fmName)) {
                        const QString bin = QStandardPaths::findExecutable(fmName);
                        if (!bin.isEmpty() && QProcess::startDetached(bin, QStringList{qPath})) {
                            return true;
                        }
                    }
                }
            }
        } else if (isTextFile) {
            const QString defaultTextApp = queryDefaultMimeDesktop(QStringLiteral("text/plain"));
            if (defaultTextApp.contains(QStringLiteral("kate"))) {
                const QString bin = QStandardPaths::findExecutable(QStringLiteral("kate"));
                if (!bin.isEmpty() && QProcess::startDetached(bin, QStringList{QStringLiteral("-n"), qPath})) {
                    return true;
                }
            }
        }
#endif
        ret = QDesktopServices::openUrl(QUrl::fromLocalFile(qPath));
#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
        if (!ret) {
            const QString xdgOpenBin = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
            if (!xdgOpenBin.isEmpty()) {
                ret = QProcess::startDetached(xdgOpenBin, QStringList{qPath});
            }
        }
#endif
#ifdef Q_OS_MAC
        // Workaround for macOS-specific behavior; see btc@15409.
        if (isTextFile && !ret) {
            ret = QProcess::startDetached("/usr/bin/open", QStringList{"-t", qPath});
        }
#endif
    }
    return ret;
}

bool openDebugLogfile()
{
    return openFile(GetDataDir() / "debug.log", true);
}

bool openConfigfile()
{
    return openFile(GetConfigFile(), true);
}

bool openActiveMNConfigfile()
{
    fs::path activePath = GetActiveMasternodeConfigFile();
    if (!fs::exists(activePath)) {
        const std::string header =
            "# KristaTech Hot Multi-Masternode Configuration (Single-IP Multi-MN)\n"
            "# IMPORTANT: Never put masternodeprivkey=... inside kristatech.conf!\n"
            "# Format: <alias> <activemasternodeprivkey_wif> [optional_bls_privkey_hex]\n"
            "# Example:\n"
            "# mn1 7TSBtVu...your_operator_wif_key_here\n";
#ifndef WIN32
        const int fd = ::open(activePath.string().c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
        FILE* fp = nullptr;
        if (fd >= 0) {
            (void)::fchmod(fd, S_IRUSR | S_IWUSR);
            fp = ::fdopen(fd, "w");
            if (!fp) {
                ::close(fd);
            }
        }
#else
        FILE* fp = fopen(activePath.string().c_str(), "w");
#endif
        if (fp) {
            fwrite(header.data(), 1, header.size(), fp);
            fclose(fp);
        }
    }
    return openFile(activePath, true);
}

bool showBackups()
{
    fs::path backupsDir = GetDataDir() / "backups";
    boost::system::error_code ec;
    if (!fs::exists(backupsDir, ec)) {
        if (fs::create_directories(backupsDir, ec)) {
#ifndef WIN32
            chmod(backupsDir.string().c_str(), 0700);
#endif
        }
    }
    return openFile(backupsDir, false);
}

void SubstituteFonts(const QString& language)
{
#if defined(Q_OS_MAC)
// Background:
// OSX's default font changed in 10.9 and QT is unable to find it with its
// usual fallback methods when building against the 10.7 sdk or lower.
// The 10.8 SDK added a function to let it find the correct fallback font.
// If this fallback is not properly loaded, some characters may fail to
// render correctly.
//
// The same thing happened with 10.10. .Helvetica Neue DeskInterface is now default.
//
// Solution: If building with the 10.7 SDK or lower and the user's platform
// is 10.9 or higher at runtime, substitute the correct font. This needs to
// happen before the QApplication is created.
#if defined(MAC_OS_X_VERSION_MAX_ALLOWED) && MAC_OS_X_VERSION_MAX_ALLOWED < MAC_OS_X_VERSION_10_8
    if (floor(NSAppKitVersionNumber) > NSAppKitVersionNumber10_8) {
        if (floor(NSAppKitVersionNumber) <= NSAppKitVersionNumber10_9)
            /* On a 10.9 - 10.9.x system */
            QFont::insertSubstitution(".Lucida Grande UI", "Lucida Grande");
        else {
            /* 10.10 or later system */
            if (language == "zh_CN" || language == "zh_TW" || language == "zh_HK") // traditional or simplified Chinese
                QFont::insertSubstitution(".Helvetica Neue DeskInterface", "Heiti SC");
            else if (language == "ja") // Japanesee
                QFont::insertSubstitution(".Helvetica Neue DeskInterface", "Songti SC");
            else
                QFont::insertSubstitution(".Helvetica Neue DeskInterface", "Lucida Grande");
        }
    }
#endif
#endif
}

void setRichToolTip(QWidget* widget, const QString& richHtml)
{
    if (!widget) return;
    QString normalized = richHtml;
    if (!normalized.isEmpty() && !normalized.startsWith(QLatin1String("<qt"), Qt::CaseInsensitive)) {
        normalized = QStringLiteral("<qt>") + normalized + QStringLiteral("</qt>");
    }
    widget->setProperty("_krista_esc_tip", normalized);
    widget->setToolTip(normalized);
}

ToolTipToRichTextFilter::ToolTipToRichTextFilter(int size_threshold, QObject* parent) : QObject(parent),
                                                                                        size_threshold(size_threshold),
                                                                                        m_adjustingTip(false)
{
}

static void FixToolTipPopupGeometry(QLabel* tip, bool updateSize, bool updatePos)
{
    if (!tip) return;

    QWidget* owner = tip->property("_q_stylesheet_parent").value<QWidget*>();
    if (!owner) owner = tip->parentWidget();
    QWidget* topWin = (owner && (owner->windowFlags() & Qt::WindowType_Mask) != Qt::ToolTip)
                          ? owner->window()
                          : QApplication::activeWindow();
    if (topWin && (topWin->windowFlags() & Qt::WindowType_Mask) == Qt::ToolTip) {
        topWin = nullptr;
    }

    if (updateSize) {
        tip->ensurePolished();
        tip->setMinimumSize(0, 0);
        tip->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        tip->setAlignment(Qt::AlignLeft | Qt::AlignTop);

        int maxTipWidth = 440;
        if (topWin && topWin->isVisible() && topWin->width() > 240) {
            maxTipWidth = std::min(maxTipWidth, topWin->width() - 24);
        }

        // Measure unconstrained single-line/explicit-<br/> size first to avoid Qt 5.9 QLabel word-wrap squish
        tip->setWordWrap(false);
        const QSize unwrapped = tip->sizeHint();
        QSize targetSize;
        if (unwrapped.width() <= maxTipWidth) {
            targetSize = QSize(unwrapped.width() + 4, unwrapped.height() + 2);
        } else {
            tip->setWordWrap(true);
            int wrappedH = tip->heightForWidth(maxTipWidth);
            if (wrappedH <= 0) wrappedH = tip->sizeHint().height();
            targetSize = QSize(maxTipWidth, std::max(wrappedH, unwrapped.height()) + 8);
        }
        if (tip->size() != targetSize) {
            tip->resize(targetSize);
        }
    }

    if (updatePos) {
        const QPoint cursorPos = QCursor::pos();
        QScreen* targetScreen = QGuiApplication::screenAt(cursorPos);
        if (!targetScreen) {
            targetScreen = QGuiApplication::primaryScreen();
        }
        QRect bounds = targetScreen ? targetScreen->availableGeometry() : QRect(0, 0, 1920, 1080);

        if (topWin && topWin->isVisible()) {
            const QRect winClientRect(topWin->mapToGlobal(QPoint(0, 0)), topWin->size());
            if (winClientRect.width() >= tip->width() + 16 && winClientRect.height() >= tip->height() + 16) {
                const QRect intersected = bounds.intersected(winClientRect.adjusted(6, 6, -6, -6));
                if (intersected.width() >= tip->width() && intersected.height() >= tip->height()) {
                    bounds = intersected;
                }
            }
        }

        int x = tip->x();
        int y = tip->y();
        const int w = tip->width();
        const int h = tip->height();

        if (y + h > bounds.bottom()) {
            y = cursorPos.y() - h - 12;
        }
        if (y < bounds.top()) {
            y = bounds.top();
        }
        if (x + w > bounds.right()) {
            x = bounds.right() - w;
        }
        if (x < bounds.left()) {
            x = bounds.left();
        }

        // Never place the tooltip directly underneath the cursor (prevents X11/Wayland Leave flicker)
        if (QRect(x, y, w, h).adjusted(-2, -2, 2, 2).contains(cursorPos)) {
            if (cursorPos.y() - h - 12 >= bounds.top()) {
                y = cursorPos.y() - h - 12;
            } else if (cursorPos.y() + 18 + h <= bounds.bottom()) {
                y = cursorPos.y() + 18;
            } else if (cursorPos.x() - w - 12 >= bounds.left()) {
                x = cursorPos.x() - w - 12;
            } else if (cursorPos.x() + 16 + w <= bounds.right()) {
                x = cursorPos.x() + 16;
            }
        }

        if (QPoint(x, y) != tip->pos()) {
            tip->move(x, y);
        }
    }
}

bool ToolTipToRichTextFilter::eventFilter(QObject* obj, QEvent* evt)
{
    if (evt->type() == QEvent::ToolTipChange) {
        QWidget* widget = static_cast<QWidget*>(obj);
        QString tooltip = widget->toolTip();
        if (tooltip.isEmpty()) {
            widget->setProperty("_krista_esc_tip", QVariant());
            return false;
        }
        if ((tooltip.size() > size_threshold || Qt::mightBeRichText(tooltip)) &&
            widget->property("_krista_esc_tip").toString() != tooltip) {
            // Unconditionally escape HTML metacharacters so untrusted metadata cannot inject rich text
            tooltip = "<qt>" + HtmlEscape(tooltip, true) + "</qt>";
            widget->setProperty("_krista_esc_tip", tooltip);
            widget->setToolTip(tooltip);
            return true;
        }
    } else if (!m_adjustingTip && obj && obj->isWidgetType()) {
        const QEvent::Type t = evt->type();
        if (t == QEvent::StyleChange || t == QEvent::Polish || t == QEvent::Show || t == QEvent::Move) {
            QWidget* w = static_cast<QWidget*>(obj);
            if ((w->windowFlags() & Qt::WindowType_Mask) == Qt::ToolTip) {
                if (QLabel* tip = qobject_cast<QLabel*>(w)) {
                    m_adjustingTip = true;
                    const bool doSize = (t == QEvent::StyleChange || t == QEvent::Polish || t == QEvent::Show);
                    const bool doPos = (t == QEvent::Show || (t == QEvent::Move && tip->isVisible()));
                    FixToolTipPopupGeometry(tip, doSize, doPos);
                    if (t == QEvent::StyleChange && tip->isVisible() && !tip->property("_krista_pos_queued").toBool()) {
                        tip->setProperty("_krista_pos_queued", true);
                        QPointer<QLabel> safeTip(tip);
                        QTimer::singleShot(0, tip, [this, safeTip]() {
                            if (!safeTip) return;
                            safeTip->setProperty("_krista_pos_queued", false);
                            if (!safeTip->isVisible() || m_adjustingTip) return;
                            m_adjustingTip = true;
                            FixToolTipPopupGeometry(safeTip.data(), false, true);
                            m_adjustingTip = false;
                        });
                    }
                    m_adjustingTip = false;
                }
            }
        }
    }
    return QObject::eventFilter(obj, evt);
}

void TableViewLastColumnResizingFixer::connectViewHeadersSignals()
{
    connect(tableView->horizontalHeader(), &QHeaderView::sectionResized, this, &TableViewLastColumnResizingFixer::on_sectionResized);
    connect(tableView->horizontalHeader(), &QHeaderView::geometriesChanged, this, &TableViewLastColumnResizingFixer::on_geometriesChanged);
}

// We need to disconnect these while handling the resize events, otherwise we can enter infinite loops.
void TableViewLastColumnResizingFixer::disconnectViewHeadersSignals()
{
    disconnect(tableView->horizontalHeader(), &QHeaderView::sectionResized, this, &TableViewLastColumnResizingFixer::on_sectionResized);
    disconnect(tableView->horizontalHeader(), &QHeaderView::geometriesChanged, this, &TableViewLastColumnResizingFixer::on_geometriesChanged);
}

// Setup the resize mode, handles compatibility for Qt5 and below as the method signatures changed.
// Refactored here for readability.
void TableViewLastColumnResizingFixer::setViewHeaderResizeMode(int logicalIndex, QHeaderView::ResizeMode resizeMode)
{
    tableView->horizontalHeader()->setSectionResizeMode(logicalIndex, resizeMode);
}

void TableViewLastColumnResizingFixer::resizeColumn(int nColumnIndex, int width)
{
    tableView->setColumnWidth(nColumnIndex, width);
    tableView->horizontalHeader()->resizeSection(nColumnIndex, width);
}

int TableViewLastColumnResizingFixer::getColumnsWidth()
{
    int nColumnsWidthSum = 0;
    for (int i = 0; i < columnCount; i++) {
        nColumnsWidthSum += tableView->horizontalHeader()->sectionSize(i);
    }
    return nColumnsWidthSum;
}

int TableViewLastColumnResizingFixer::getAvailableWidthForColumn(int column)
{
    int nResult = lastColumnMinimumWidth;
    int nTableWidth = tableView->horizontalHeader()->width();

    if (nTableWidth > 0) {
        int nOtherColsWidth = getColumnsWidth() - tableView->horizontalHeader()->sectionSize(column);
        nResult = std::max(nResult, nTableWidth - nOtherColsWidth);
    }

    return nResult;
}

// Make sure we don't make the columns wider than the tables viewport width.
void TableViewLastColumnResizingFixer::adjustTableColumnsWidth()
{
    disconnectViewHeadersSignals();
    resizeColumn(lastColumnIndex, getAvailableWidthForColumn(lastColumnIndex));
    connectViewHeadersSignals();

    int nTableWidth = tableView->horizontalHeader()->width();
    int nColsWidth = getColumnsWidth();
    if (nColsWidth > nTableWidth) {
        resizeColumn(secondToLastColumnIndex, getAvailableWidthForColumn(secondToLastColumnIndex));
    }
}

// Make column use all the space available, useful during window resizing.
void TableViewLastColumnResizingFixer::stretchColumnWidth(int column)
{
    disconnectViewHeadersSignals();
    resizeColumn(column, getAvailableWidthForColumn(column));
    connectViewHeadersSignals();
}

// When a section is resized this is a slot-proxy for ajustAmountColumnWidth().
void TableViewLastColumnResizingFixer::on_sectionResized(int logicalIndex, int oldSize, int newSize)
{
    adjustTableColumnsWidth();
    int remainingWidth = getAvailableWidthForColumn(logicalIndex);
    if (newSize > remainingWidth) {
        resizeColumn(logicalIndex, remainingWidth);
    }
}

// When the tabless geometry is ready, we manually perform the stretch of the "Message" column,
// as the "Stretch" resize mode does not allow for interactive resizing.
void TableViewLastColumnResizingFixer::on_geometriesChanged()
{
    if ((getColumnsWidth() - this->tableView->horizontalHeader()->width()) != 0) {
        disconnectViewHeadersSignals();
        resizeColumn(secondToLastColumnIndex, getAvailableWidthForColumn(secondToLastColumnIndex));
        connectViewHeadersSignals();
    }
}

/**
 * Initializes all internal variables and prepares the
 * the resize modes of the last 2 columns of the table and
 */
TableViewLastColumnResizingFixer::TableViewLastColumnResizingFixer(QTableView* table, int lastColMinimumWidth, int allColsMinimumWidth) : tableView(table),
                                                                                                                                          lastColumnMinimumWidth(lastColMinimumWidth),
                                                                                                                                          allColumnsMinimumWidth(allColsMinimumWidth)
{
    columnCount = tableView->horizontalHeader()->count();
    lastColumnIndex = columnCount - 1;
    secondToLastColumnIndex = columnCount - 2;
    tableView->horizontalHeader()->setMinimumSectionSize(allColumnsMinimumWidth);
    setViewHeaderResizeMode(secondToLastColumnIndex, QHeaderView::Interactive);
    setViewHeaderResizeMode(lastColumnIndex, QHeaderView::Interactive);
}

/**
 * Class constructor.
 * @param[in] seconds   Number of seconds to convert to a DHMS string
 */
DHMSTableWidgetItem::DHMSTableWidgetItem(const int64_t seconds) : QTableWidgetItem(),
                                                                  value(seconds)
{
    this->setText(QString::fromStdString(DurationToDHMS(seconds)));
}

/**
 * Comparator overload to ensure that the "DHMS"-type durations as used in
 * the "active-since" list in the masternode tab are sorted by the elapsed
 * duration (versus the string value being sorted).
 * @param[in] item      Right hand side of the less than operator
 */
bool DHMSTableWidgetItem::operator<(QTableWidgetItem const& item) const
{
    DHMSTableWidgetItem const* rhs =
        dynamic_cast<DHMSTableWidgetItem const*>(&item);

    if (!rhs)
        return QTableWidgetItem::operator<(item);

    return value < rhs->value;
}

#ifdef WIN32
fs::path static StartupShortcutPath()
{
    return GetSpecialFolderPath(CSIDL_STARTUP) / "kristatech.lnk";
}

bool GetStartOnSystemStartup()
{
    // check for kristatech.lnk
    return fs::exists(StartupShortcutPath());
}

bool SetStartOnSystemStartup(bool fAutoStart)
{
    // If the shortcut exists already, remove it for updating
    fs::remove(StartupShortcutPath());

    if (fAutoStart) {
        CoInitialize(NULL);

        // Get a pointer to the IShellLink interface.
        IShellLink* psl = NULL;
        HRESULT hres = CoCreateInstance(CLSID_ShellLink, NULL,
            CLSCTX_INPROC_SERVER, IID_IShellLink,
            reinterpret_cast<void**>(&psl));

        if (SUCCEEDED(hres)) {
            // Get the current executable path
            TCHAR pszExePath[MAX_PATH];
            GetModuleFileName(NULL, pszExePath, sizeof(pszExePath));

            TCHAR pszArgs[5] = TEXT("-min");

            // Set the path to the shortcut target
            psl->SetPath(pszExePath);
            PathRemoveFileSpec(pszExePath);
            psl->SetWorkingDirectory(pszExePath);
            psl->SetShowCmd(SW_SHOWMINNOACTIVE);
            psl->SetArguments(pszArgs);

            // Query IShellLink for the IPersistFile interface for
            // saving the shortcut in persistent storage.
            IPersistFile* ppf = NULL;
            hres = psl->QueryInterface(IID_IPersistFile,
                reinterpret_cast<void**>(&ppf));
            if (SUCCEEDED(hres)) {
                WCHAR pwsz[MAX_PATH];
                // Ensure that the string is ANSI.
                MultiByteToWideChar(CP_ACP, 0, StartupShortcutPath().string().c_str(), -1, pwsz, MAX_PATH);
                // Save the link by calling IPersistFile::Save.
                hres = ppf->Save(pwsz, TRUE);
                ppf->Release();
                psl->Release();
                CoUninitialize();
                return true;
            }
            psl->Release();
        }
        CoUninitialize();
        return false;
    }
    return true;
}

#elif defined(Q_OS_LINUX)

// Follow the Desktop Application Autostart Spec:
//  http://standards.freedesktop.org/autostart-spec/autostart-spec-latest.html

fs::path static GetAutostartDir()
{
    char* pszConfigHome = getenv("XDG_CONFIG_HOME");
    if (pszConfigHome) return fs::path(pszConfigHome) / "autostart";
    char* pszHome = getenv("HOME");
    if (pszHome) return fs::path(pszHome) / ".config" / "autostart";
    return fs::path();
}

fs::path static GetAutostartFilePath()
{
    return GetAutostartDir() / "kristatech.desktop";
}

bool GetStartOnSystemStartup()
{
    fs::ifstream optionFile(GetAutostartFilePath());
    if (!optionFile.good())
        return false;
    // Scan through file for "Hidden=true":
    std::string line;
    while (!optionFile.eof()) {
        getline(optionFile, line);
        if (line.find("Hidden") != std::string::npos &&
            line.find("true") != std::string::npos)
            return false;
    }
    optionFile.close();

    return true;
}

bool SetStartOnSystemStartup(bool fAutoStart)
{
    if (!fAutoStart)
        fs::remove(GetAutostartFilePath());
    else {
        char pszExePath[MAX_PATH + 1];
        memset(pszExePath, 0, sizeof(pszExePath));
        if (readlink("/proc/self/exe", pszExePath, sizeof(pszExePath) - 1) == -1)
            return false;

        fs::create_directories(GetAutostartDir());

        fs::ofstream optionFile(GetAutostartFilePath(), std::ios_base::out | std::ios_base::trunc);
        if (!optionFile.good())
            return false;
        // Write a kristatech.desktop file to the autostart directory:
        optionFile << "[Desktop Entry]\n";
        optionFile << "Type=Application\n";
        optionFile << "Name=KristaTech\n";
        optionFile << "Exec=" << pszExePath << " -min\n";
        optionFile << "Terminal=false\n";
        optionFile << "Hidden=false\n";
        optionFile.close();
    }
    return true;
}


#elif defined(Q_OS_MAC)
// based on: https://github.com/Mozketo/LaunchAtLoginController/blob/master/LaunchAtLoginController.m

LSSharedFileListItemRef findStartupItemInList(LSSharedFileListRef list, CFURLRef findUrl);
LSSharedFileListItemRef findStartupItemInList(LSSharedFileListRef list, CFURLRef findUrl)
{
    // loop through the list of startup items and try to find the kristatech app
    CFArrayRef listSnapshot = LSSharedFileListCopySnapshot(list, NULL);
    for (int i = 0; i < CFArrayGetCount(listSnapshot); i++) {
        LSSharedFileListItemRef item = (LSSharedFileListItemRef)CFArrayGetValueAtIndex(listSnapshot, i);
        UInt32 resolutionFlags = kLSSharedFileListNoUserInteraction | kLSSharedFileListDoNotMountVolumes;
        CFURLRef currentItemURL = NULL;

#if defined(MAC_OS_X_VERSION_MAX_ALLOWED) && MAC_OS_X_VERSION_MAX_ALLOWED >= 10100
    if (&LSSharedFileListItemCopyResolvedURL)
        currentItemURL = LSSharedFileListItemCopyResolvedURL(item, resolutionFlags, NULL);
#if defined(MAC_OS_X_VERSION_MIN_REQUIRED) && MAC_OS_X_VERSION_MIN_REQUIRED < 10100
    else
        LSSharedFileListItemResolve(item, resolutionFlags, &currentItemURL, NULL);
#endif
#else
    LSSharedFileListItemResolve(item, resolutionFlags, &currentItemURL, NULL);
#endif

        if (currentItemURL && CFEqual(currentItemURL, findUrl)) {
            // found
            CFRelease(currentItemURL);
            return item;
        }
        if (currentItemURL) {
            CFRelease(currentItemURL);
        }
    }
    return NULL;
}

bool GetStartOnSystemStartup()
{
    CFURLRef bitcoinAppUrl = CFBundleCopyBundleURL(CFBundleGetMainBundle());
    LSSharedFileListRef loginItems = LSSharedFileListCreate(NULL, kLSSharedFileListSessionLoginItems, NULL);
    LSSharedFileListItemRef foundItem = findStartupItemInList(loginItems, bitcoinAppUrl);
    return !!foundItem; // return boolified object
}

bool SetStartOnSystemStartup(bool fAutoStart)
{
    CFURLRef bitcoinAppUrl = CFBundleCopyBundleURL(CFBundleGetMainBundle());
    LSSharedFileListRef loginItems = LSSharedFileListCreate(NULL, kLSSharedFileListSessionLoginItems, NULL);
    LSSharedFileListItemRef foundItem = findStartupItemInList(loginItems, bitcoinAppUrl);

    if (fAutoStart && !foundItem) {
        // add kristatech app to startup item list
        LSSharedFileListInsertItemURL(loginItems, kLSSharedFileListItemBeforeFirst, NULL, NULL, bitcoinAppUrl, NULL, NULL);
    } else if (!fAutoStart && foundItem) {
        // remove item
        LSSharedFileListItemRemove(loginItems, foundItem);
    }
    return true;
}
#pragma GCC diagnostic pop
#else

bool GetStartOnSystemStartup()
{
    return false;
}
bool SetStartOnSystemStartup(bool fAutoStart) { return false; }

#endif

void saveWindowGeometry(const QString& strSetting, QWidget* parent)
{
    QSettings settings;
    settings.setValue(strSetting + "Pos", parent->pos());
    settings.setValue(strSetting + "Size", parent->size());
}

void restoreWindowGeometry(const QString& strSetting, const QSize& defaultSize, QWidget* parent)
{
    QSettings settings;
    QPoint pos = settings.value(strSetting + "Pos").toPoint();
    QSize size = settings.value(strSetting + "Size", defaultSize).toSize();

    QRect screen = QGuiApplication::primaryScreen()->geometry();
    if ((!pos.x() && !pos.y()) || pos.x() >= screen.width() - 50 || pos.y() >= screen.height() - 50 || pos.x() < 0 || pos.y() < 0) {
        pos.setX(std::max(0, (screen.width() - size.width()) / 2));
        pos.setY(std::max(0, (screen.height() - size.height()) / 2));
    }

    parent->resize(size);
    parent->move(pos);
}

// Check whether a theme is not build-in
bool isExternal(QString theme)
{
    if (theme.isEmpty())
        return false;

    return (theme != QLatin1String("default") && theme != QLatin1String("default-dark"));
}

// Open CSS when configured
QString loadStyleSheet()
{
    QSettings settings;
    QString theme = settings.value("theme", "").toString();

    if (isExternal(theme)) {
        // External CSS
        if (!settings.value("fCSSexternal", false).toBool()) {
            settings.setValue("fCSSexternal", true);
        }
        fs::path pathAddr = GetDataDir() / "themes/";
        const QString cssName = pathAddr.string().c_str() + theme + "/css/theme.css";
        QFile qFile(cssName);
        if (qFile.open(QFile::ReadOnly)) {
            return QLatin1String(qFile.readAll());
        }
        return QString();
    }

    // Build-in CSS
    if (settings.value("fCSSexternal", true).toBool()) {
        settings.setValue("fCSSexternal", false);
    }
    if (theme.isEmpty()) {
        theme = QStringLiteral("default-dark");
        setTheme(false);
    }

    const bool isLight = (theme == QLatin1String("default"));
    static QString cachedLightCss;
    static QString cachedDarkCss;
    QString& cached = isLight ? cachedLightCss : cachedDarkCss;
    if (!cached.isEmpty()) {
        return cached;
    }

    QFile qFile(QStringLiteral(":/css/") + theme);
    if (qFile.open(QFile::ReadOnly)) {
        cached = QLatin1String(qFile.readAll());
    }
    return cached;
}

static uint64_t s_sensitiveClipToken = 0;
static uint256 s_sensitiveClipHash;

static uint256 HashClipboardUtf8(const QString& text)
{
    uint256 digest;
    QByteArray utf8 = text.toUtf8();
    CSHA256()
        .Write(reinterpret_cast<const unsigned char*>(utf8.constData()), static_cast<size_t>(utf8.size()))
        .Finalize(digest.begin());
    if (!utf8.isEmpty()) {
        memory_cleanse(utf8.data(), static_cast<size_t>(utf8.size()));
    }
    return digest;
}

static void ClearSensitiveClipboardIfMatching()
{
    QClipboard* cb = QApplication::clipboard();
    if (!cb || s_sensitiveClipHash.IsNull()) return;
    QString current = cb->text(QClipboard::Clipboard);
    const uint256 currentHash = HashClipboardUtf8(current);
    current.fill(QChar('0'));
    if (currentHash == s_sensitiveClipHash) {
        cb->clear(QClipboard::Clipboard);
        s_sensitiveClipHash.SetNull();
    }
}

void setClipboard(const QString& str)
{
    QClipboard* cb = QApplication::clipboard();
    if (!cb) return;
    cb->setText(str, QClipboard::Clipboard);
    cb->setText(str, QClipboard::Selection);
}

void setSensitiveClipboard(const QString& str, int clearAfterMs)
{
    QClipboard* cb = QApplication::clipboard();
    if (!cb) return;
    cb->setText(str, QClipboard::Clipboard);

    const uint64_t myToken = ++s_sensitiveClipToken;
    s_sensitiveClipHash = HashClipboardUtf8(str);

    if (qApp) {
        static bool quitHookInstalled = false;
        if (!quitHookInstalled) {
            quitHookInstalled = true;
            QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, []() {
                ClearSensitiveClipboardIfMatching();
            });
        }
        const int delayMs = std::max(1, clearAfterMs);
        QTimer::singleShot(delayMs, qApp, [myToken]() {
            if (myToken == s_sensitiveClipToken) {
                ClearSensitiveClipboardIfMatching();
            }
        });
    }
}

fs::path qstringToBoostPath(const QString& path)
{
#ifdef WIN32
    return fs::path(path.toStdWString());
#else
    return fs::path(path.toUtf8().constData());
#endif
}

QString boostPathToQString(const fs::path& path)
{
#ifdef WIN32
    return QString::fromStdWString(path.wstring());
#else
    return QString::fromUtf8(path.string().c_str());
#endif
}

QString formatDurationStr(int secs)
{
    QStringList strList;
    int days = secs / 86400;
    int hours = (secs % 86400) / 3600;
    int mins = (secs % 3600) / 60;
    int seconds = secs % 60;

    if (days)
        strList.append(QString(QObject::tr("%1 d")).arg(days));
    if (hours)
        strList.append(QString(QObject::tr("%1 h")).arg(hours));
    if (mins)
        strList.append(QString(QObject::tr("%1 m")).arg(mins));
    if (seconds || (!days && !hours && !mins))
        strList.append(QString(QObject::tr("%1 s")).arg(seconds));

    return strList.join(" ");
}

QString formatServicesStr(quint64 mask)
{
    QStringList strList;

    for (int i = 0; i < 64; i++) {
        uint64_t check = uint64_t{1} << i;
        if (mask & check) {
            switch (check) {
            case NODE_NETWORK:
                strList.append(QObject::tr("NETWORK"));
                break;
            case NODE_BLOOM:
            case NODE_BLOOM_WITHOUT_MN:
                strList.append(QObject::tr("BLOOM"));
                break;
            case NODE_WITNESS:
                strList.append(QObject::tr("WITNESS"));
                break;
            case NODE_COMPACT_FILTERS:
                strList.append(QObject::tr("COMPACT_FILTERS"));
                break;
            case NODE_NETWORK_LIMITED:
                strList.append(QObject::tr("NETWORK_LIMITED"));
                break;
            case NODE_P2P_V2:
                strList.append(QObject::tr("P2P_V2"));
                break;
            default:
                strList.append(QString("%1[%2]").arg(QObject::tr("UNKNOWN")).arg(check));
            }
        }
    }

    if (strList.size())
        return strList.join(" & ");
    else
        return QObject::tr("None");
}

QString formatPingTime(double dPingTime)
{
    return dPingTime == 0 ? QObject::tr("N/A") : QString(QObject::tr("%1 ms")).arg(QString::number((int)(dPingTime * 1000), 10));
}

QString formatTimeOffset(int64_t nTimeOffset)
{
  return QString(QObject::tr("%1 s")).arg(QString::number((int)nTimeOffset, 10));
}

} // namespace GUIUtil
