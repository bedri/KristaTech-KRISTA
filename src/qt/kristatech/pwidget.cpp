// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/pwidget.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/loadingdialog.h"
#include "clientmodel.h"
#include "guiutil.h"
#include <QEvent>
#include <QRunnable>
#include <QThreadPool>

PWidget::PWidget(KRISTATECHGUI* _window, QWidget *parent) : QWidget((parent) ? parent : _window), window(_window) { init(); }
PWidget::PWidget(PWidget* parent) : QWidget(parent), window(parent->getWindow()) { init(); }
PWidget::~PWidget()
{
    std::unique_lock<std::mutex> lk(m_taskMutex);
    m_taskCv.wait(lk, [this]() { return !m_taskRunning; });
    lk.unlock();
    m_activeUnlockCtx.reset();
}

void PWidget::init()
{
    m_appliedLightTheme = isLightTheme();
    if (window)
        connect(window, &KRISTATECHGUI::themeChanged, this, &PWidget::onChangeTheme);
}

void PWidget::setClientModel(ClientModel* model)
{
    if (this->clientModel && this->clientModel != model) {
        disconnect(this->clientModel, nullptr, this, nullptr);
    }
    this->clientModel = model;
    if (model) {
        loadClientModel();
    }
}

void PWidget::setWalletModel(WalletModel* model)
{
    if (this->walletModel && this->walletModel != model) {
        disconnect(this->walletModel, nullptr, this, nullptr);
    }
    this->walletModel = model;
    if (model) {
        loadWalletModel();
    }
}

void PWidget::clearModels()
{
    if (this->clientModel) {
        disconnect(this->clientModel, nullptr, this, nullptr);
        this->clientModel = nullptr;
    }
    if (this->walletModel) {
        disconnect(this->walletModel, nullptr, this, nullptr);
        this->walletModel = nullptr;
    }
}

void PWidget::onChangeTheme(bool isLightTheme, QString& theme)
{
    if (!isVisible()) {
        if (isLightTheme == m_appliedLightTheme) {
            m_themeDirty = false;
            m_pendingThemeCss.clear();
            return;
        }
        m_themeDirty = true;
        m_pendingLightTheme = isLightTheme;
        m_pendingThemeCss = (isWindow() || !parentWidget()) ? theme : QString();
        return;
    }
    applyThemeNow(isLightTheme, theme);
}

void PWidget::applyThemeNow(bool isLightTheme, QString& theme)
{
    m_themeDirty = false;
    m_appliedLightTheme = isLightTheme;
    if (isWindow() || !parentWidget()) {
        this->setStyleSheet(theme);
    }
    changeTheme(isLightTheme, theme);
}

void PWidget::flushPendingTheme()
{
    if (!m_themeDirty) return;
    m_themeDirty = false;
    QString css = m_pendingThemeCss;
    m_pendingThemeCss.clear();
    if (css.isEmpty() && (isWindow() || !parentWidget())) {
        css = GUIUtil::loadStyleSheet();
    }
    m_flushingOnShow = true;
    applyThemeNow(m_pendingLightTheme, css);
    m_flushingOnShow = false;
}

bool PWidget::event(QEvent* e)
{
    if (e && e->type() == QEvent::Show && m_themeDirty) {
        flushPendingTheme();
    }
    return QWidget::event(e);
}

void PWidget::showHideOp(bool show)
{
    Q_EMIT showHide(show);
}

void PWidget::inform(const QString& message)
{
    emitMessage("", message, CClientUIInterface::MSG_INFORMATION_SNACK);
}

void PWidget::warn(const QString& title, const QString& message)
{
    emitMessage(title, message, CClientUIInterface::MSG_ERROR);
}

bool PWidget::ask(const QString& title, const QString& message)
{
    bool ret = false;
    emitMessage(title, message, CClientUIInterface::MSG_INFORMATION | CClientUIInterface::BTN_MASK | CClientUIInterface::MODAL, &ret);
    return ret;
}

void PWidget::showDialog(QDialog *dlg, int xDiv, int yDiv)
{
    Q_EMIT execDialog(dlg, xDiv, yDiv);
}

void PWidget::emitMessage(const QString& title, const QString& body, unsigned int style, bool* ret)
{
    Q_EMIT message(title, body, style, ret);
}

class PWidgetRunnable : public QRunnable
{
public:
    PWidgetRunnable(PWidget* owner, int runType, uint64_t seq)
        : m_owner(owner), m_type(runType), m_seq(seq)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        bool hasErr = false;
        QString errStr;
        try {
            m_owner->run(m_type);
        } catch (const std::exception& e) {
            hasErr = true;
            errStr = QString::fromStdString(e.what());
        } catch (...) {
            hasErr = true;
            errStr = QStringLiteral("Unknown error running background task");
        }
        // Release UnlockContext and report errors strictly on the GUI thread.
        QMetaObject::invokeMethod(
            m_owner,
            [owner = m_owner, type = m_type, seq = m_seq, hasErr, errStr]() {
                if (owner->m_taskSeq == seq) {
                    owner->m_activeUnlockCtx.reset();
                }
                if (hasErr) {
                    owner->onError(errStr, type);
                }
            },
            Qt::QueuedConnection);
        {
            std::lock_guard<std::mutex> lk(m_owner->m_taskMutex);
            m_owner->m_taskRunning = false;
        }
        m_owner->m_taskCv.notify_all();
    }

private:
    PWidget* m_owner;
    int m_type;
    uint64_t m_seq;
    friend class PWidget;
};

bool PWidget::execute(int type, std::unique_ptr<WalletModel::UnlockContext> pctx)
{
    {
        std::lock_guard<std::mutex> lk(m_taskMutex);
        if (m_taskRunning) {
            return false;
        }
        m_taskRunning = true;
    }
    m_activeUnlockCtx = std::move(pctx);
    const uint64_t seq = ++m_taskSeq;
    QThreadPool::globalInstance()->start(new PWidgetRunnable(this, type, seq));
    return true;
}

void PWidget::errorString(QString error, int type)
{
    onError(error, type);
}


////////////////////////////////////////////////////////////////
//////////////////Override methods//////////////////////////////
////////////////////////////////////////////////////////////////


void PWidget::loadClientModel() { /* override*/ }
void PWidget::loadWalletModel() { /* override*/ }
void PWidget::changeTheme(bool isLightTheme, QString& theme) { /* override*/ }
void PWidget::run(int type) { /* override*/ }
void PWidget::onError(QString error, int type) { /* override*/ }
