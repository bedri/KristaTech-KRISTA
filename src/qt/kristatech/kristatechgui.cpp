// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/kristatechgui.h"

#ifdef Q_OS_MAC
#include "macdockiconhandler.h"
#endif

#include "qt/guiutil.h"
#include "clientmodel.h"
#include "optionsmodel.h"
#include "networkstyle.h"
#include "notificator.h"
#include "guiinterface.h"
#include "qt/kristatech/qtutils.h"
#include "qt/kristatech/defaultdialog.h"
#include "qt/kristatech/minerhubwidget.h"
#include "qt/kristatech/settings/settingsfaqwidget.h"
#include "qt/kristatech/smartcontractwidget.h"
#include "qt/kristatech/statswidget.h"

#include "init.h"
#include "util.h"

#include <boost/bind/bind.hpp>

#include <QApplication>
#include <QColor>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QPalette>
#include <QScreen>
#include <QShortcut>
#include <QThreadPool>
#include <QTimer>
#include <QToolTip>
#include <QWindowStateChangeEvent>

using namespace boost::placeholders;

namespace {
void syncToolTipPalette(bool lightTheme)
{
    QPalette tipPal = QToolTip::palette();
    const QColor bgColor = lightTheme ? QColor("#F8FAFC") : QColor("#182642");
    const QColor fgColor = lightTheme ? QColor("#1E293B") : QColor("#F8FAFC");
    tipPal.setColor(QPalette::Inactive, QPalette::ToolTipBase, bgColor);
    tipPal.setColor(QPalette::Inactive, QPalette::ToolTipText, fgColor);
    tipPal.setColor(QPalette::Active, QPalette::ToolTipBase, bgColor);
    tipPal.setColor(QPalette::Active, QPalette::ToolTipText, fgColor);
    tipPal.setColor(QPalette::Disabled, QPalette::ToolTipBase, bgColor);
    tipPal.setColor(QPalette::Disabled, QPalette::ToolTipText, fgColor);
    QToolTip::setPalette(tipPal);
}
} // namespace


#define BASE_WINDOW_WIDTH 1280
#define BASE_WINDOW_HEIGHT 760
#define BASE_WINDOW_MIN_HEIGHT 620
#define BASE_WINDOW_MIN_WIDTH 1120


const QString KRISTATECHGUI::DEFAULT_WALLET = "~Default";

KRISTATECHGUI::KRISTATECHGUI(const NetworkStyle* networkStyle, QWidget* parent) :
        QMainWindow(parent),
        clientModel(0){

    /* Open CSS when configured */
    this->setStyleSheet(GUIUtil::loadStyleSheet());
    syncToolTipPalette(isLightTheme());
    this->setMinimumSize(BASE_WINDOW_MIN_WIDTH, BASE_WINDOW_MIN_HEIGHT);


    // Adapt screen size
    QRect rec = QGuiApplication::primaryScreen()->geometry();
    int adaptedHeight = (rec.height() < BASE_WINDOW_HEIGHT) ?  BASE_WINDOW_MIN_HEIGHT : BASE_WINDOW_HEIGHT;
    int adaptedWidth = (rec.width() < BASE_WINDOW_WIDTH) ?  BASE_WINDOW_MIN_WIDTH : BASE_WINDOW_WIDTH;
    GUIUtil::restoreWindowGeometry(
            "nWindow",
            QSize(adaptedWidth, adaptedHeight),
            this
    );

#ifdef ENABLE_WALLET
    /* if compiled with wallet support, -disablewallet can still disable the wallet */
    enableWallet = !GetBoolArg("-disablewallet", false);
#else
    enableWallet = false;
#endif // ENABLE_WALLET

    QString windowTitle = QString::fromStdString(GetArg("-windowtitle", ""));
    if (windowTitle.isEmpty()) {
        windowTitle = tr("KristaTech") + " - ";
        windowTitle += ((enableWallet) ? tr("Wallet") : tr("Node"));
    }
    windowTitle += " " + networkStyle->getTitleAddText();
    setWindowTitle(windowTitle);

    QApplication::setWindowIcon(networkStyle->getAppIcon());
    setWindowIcon(networkStyle->getAppIcon());

#ifdef ENABLE_WALLET
    // Create wallet frame
    if (enableWallet) {
        QFrame* centralWidget = new QFrame(this);
        this->setMinimumWidth(BASE_WINDOW_MIN_WIDTH);
        this->setMinimumHeight(BASE_WINDOW_MIN_HEIGHT);
        QVBoxLayout* centralWidgetLayouot = new QVBoxLayout();
        centralWidget->setLayout(centralWidgetLayouot);
        centralWidgetLayouot->setContentsMargins(0,0,0,0);
        centralWidgetLayouot->setSpacing(0);

        centralWidget->setObjectName("centralWalletFrame");
        centralWidget->setProperty("cssClass", "container");
        centralWidget->setStyleSheet("QFrame#centralWalletFrame { padding: 0px; border: none; margin: 0px; }");

        // The nav menu is now horizontal and merged inside TopBar
        navMenu = nullptr;

        this->setCentralWidget(centralWidget);
        this->setContentsMargins(0,0,0,0);

        // Insert the topbar
        topBar = new TopBar(this);
        topBar->setContentsMargins(0,0,0,0);
        centralWidgetLayouot->addWidget(topBar);

        // Now stacked widget
        stackedContainer = new QStackedWidget(this);
        QSizePolicy sizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        stackedContainer->setSizePolicy(sizePolicy);
        stackedContainer->setContentsMargins(0,0,0,0);
        centralWidgetLayouot->addWidget(stackedContainer);

        // Init
        dashboard = new DashboardWidget(this);
        minerHubPage = dashboard->getMinerHubPage();
        sendWidget = new SendWidget(this);
        receiveWidget = new ReceiveWidget(this);
        addressesWidget = new AddressesWidget(this);
        masterNodesWidget = new MasterNodesWidget(this);
        settingsWidget = new SettingsWidget(this);
        smartContractWidget = new SmartContractWidget(this);
        statsWidget = new StatsWidget(this);

        // Add to parent
        stackedContainer->addWidget(dashboard);
        if (minerHubPage) stackedContainer->addWidget(minerHubPage);
        stackedContainer->addWidget(sendWidget);
        stackedContainer->addWidget(receiveWidget);
        stackedContainer->addWidget(smartContractWidget);
        stackedContainer->addWidget(addressesWidget);
        stackedContainer->addWidget(masterNodesWidget);
        stackedContainer->addWidget(statsWidget);
        stackedContainer->addWidget(settingsWidget);
        stackedContainer->setCurrentWidget(dashboard);
        stackedContainer->setFocusPolicy(Qt::ClickFocus);
        stackedContainer->setFocus(Qt::OtherFocusReason);

    } else
#endif
    {
        // When compiled without wallet or -disablewallet is provided,
        // the central widget is the rpc console.
        rpcConsole = new RPCConsole(enableWallet ? this : 0);
        setCentralWidget(rpcConsole);
    }

    // Create actions for the toolbar, menu bar and tray/dock icon
    createActions(networkStyle);

    // Create system tray icon and notification
    createTrayIcon(networkStyle);

    // Connect events
    connectActions();

    // TODO: Add event filter??
    // // Install event filter to be able to catch status tip events (QEvent::StatusTip)
    //    this->installEventFilter(this);

    // Subscribe to notifications from core
    subscribeToCoreSignals();

}

void KRISTATECHGUI::createActions(const NetworkStyle* networkStyle)
{
    toggleHideAction = new QAction(networkStyle->getAppIcon(), tr("&Show / Hide"), this);
    toggleHideAction->setStatusTip(tr("Show or hide the main Window"));

    auto addWindowAction = [this](const QString& text, const QString& tip, auto slot) -> QAction* {
        QAction* act = new QAction(text, this);
        act->setStatusTip(tip);
        connect(act, &QAction::triggered, this, [this, slot]() {
            showNormalIfMinimized();
            (this->*slot)();
        });
        return act;
    };
    auto addDirectAction = [this](const QString& text, const QString& tip, auto slot) -> QAction* {
        QAction* act = new QAction(text, this);
        act->setStatusTip(tip);
        connect(act, &QAction::triggered, this, slot);
        return act;
    };

    if (enableWallet) {
        sendAction = addWindowAction(tr("&Send"), tr("Send coins to a KristaTech address"), &KRISTATECHGUI::goToSend);
        receiveAction = addWindowAction(tr("&Receive"), tr("Request payments and manage receiving addresses"), &KRISTATECHGUI::goToReceive);
        minerHubAction = addWindowAction(tr("&Miner Hub"), tr("Open ADAM Miner Hub and mining controls"), &KRISTATECHGUI::goToMinerHub);
        smartContractsAction = addWindowAction(tr("Smart &Contracts"), tr("Open Visual MESCAL Taproot Contract Designer"), &KRISTATECHGUI::goToSmartContract);
        masternodesAction = addWindowAction(tr("Masternodes"), tr("Manage deterministic KTDIP3 Masternodes"), &KRISTATECHGUI::goToMasterNodes);

        signMessageAction = addWindowAction(tr("Sign &message..."), tr("Sign messages with your KristaTech addresses to prove you own them"), &KRISTATECHGUI::goToSignMessage);
        verifyMessageAction = addWindowAction(tr("&Verify message..."), tr("Verify messages to ensure they were signed with specified KristaTech addresses"), &KRISTATECHGUI::goToVerifyMessage);

        optionsAction = addWindowAction(tr("&Options..."), tr("Modify configuration options for KristaTech Core"), &KRISTATECHGUI::goToOptions);
        walletRepairAction = addWindowAction(tr("&Wallet Repair"), tr("Show wallet repair options"), &KRISTATECHGUI::goToWalletRepair);
    }

    infoAction = addWindowAction(tr("&Information"), tr("Show general overview of node and blockchain state"), &KRISTATECHGUI::goToSettingsInfo);
    debugConsoleAction = addWindowAction(tr("&Debug console"), tr("Open RPC debugging and diagnostic console"), &KRISTATECHGUI::goToDebugConsole);
    networkMonitorAction = addDirectAction(tr("&Network Monitor"), tr("Show network traffic and P2P bandwidth monitor"), &KRISTATECHGUI::openNetworkMonitor);
    peersListAction = addDirectAction(tr("&Peers list"), tr("Show connected network peers"), &KRISTATECHGUI::showPeers);

    openDebugLogAction = addDirectAction(tr("Open debug &log file"), tr("Open debug.log from the current data directory"), &KRISTATECHGUI::openDebugLogfile);
    openConfigAction = addDirectAction(tr("Open wallet &configuration file"), tr("Open kristatech.conf in an external editor"), &KRISTATECHGUI::openConfigfile);
    openActiveMnConfigAction = addDirectAction(tr("Open &activemasternode.conf (Hot)"), tr("Open or initialize activemasternode.conf for VPS multi-masternode"), &KRISTATECHGUI::openActiveMNConfigfile);
    showBackupsAction = addDirectAction(tr("Show Automatic &Backups"), tr("Open folder containing automatic wallet backups"), &KRISTATECHGUI::showBackups);

    quitAction = new QAction(QIcon(":/icons/quit"), tr("E&xit"), this);
    quitAction->setStatusTip(tr("Quit application"));
    quitAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    quitAction->setMenuRole(QAction::QuitRole);

    connect(toggleHideAction, &QAction::triggered, this, &KRISTATECHGUI::toggleHidden);
    connect(quitAction, &QAction::triggered, qApp, &QApplication::quit);
}

/**
 * Here add every event connection
 */
void KRISTATECHGUI::connectActions()
{
    QShortcut *consoleShort = new QShortcut(this);
    consoleShort->setKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    connect(consoleShort, &QShortcut::activated, [this](){
        if (topBar) topBar->selectTab("settings");
        settingsWidget->showDebugConsole();
        goToSettings();
    });
    connect(topBar, &TopBar::showHide, this, &KRISTATECHGUI::showHide);
    connect(topBar, &TopBar::themeChanged, this, &KRISTATECHGUI::changeTheme);
    connect(dashboard, &DashboardWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(smartContractWidget, &SmartContractWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(statsWidget, &StatsWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(settingsWidget, &SettingsWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(sendWidget, &SendWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(receiveWidget, &ReceiveWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(addressesWidget, &AddressesWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(masterNodesWidget, &MasterNodesWidget::showHide, this, &KRISTATECHGUI::showHide);
    connect(dashboard, &DashboardWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(smartContractWidget, &SmartContractWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(statsWidget, &StatsWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(masterNodesWidget, &MasterNodesWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(settingsWidget, &SettingsWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(sendWidget, &SendWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(receiveWidget, &ReceiveWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    connect(addressesWidget, &AddressesWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    if (MinerHubWidget* minerHub = qobject_cast<MinerHubWidget*>(minerHubPage)) {
        connect(minerHub, &MinerHubWidget::showHide, this, &KRISTATECHGUI::showHide);
        connect(minerHub, &MinerHubWidget::execDialog, this, &KRISTATECHGUI::execDialog);
    }
}


void KRISTATECHGUI::createTrayIcon(const NetworkStyle* networkStyle)
{
#ifndef Q_OS_MAC
    trayIcon = new QSystemTrayIcon(this);
    QString toolTip = tr("KristaTech client") + " " + networkStyle->getTitleAddText();
    trayIcon->setToolTip(toolTip);
    trayIcon->setIcon(networkStyle->getAppIcon());
    trayIcon->hide();
#endif
    notificator = new Notificator(QApplication::applicationName(), trayIcon, this);
}

KRISTATECHGUI::~KRISTATECHGUI()
{
    // Unsubscribe from notifications from core
    unsubscribeFromCoreSignals();

    GUIUtil::saveWindowGeometry("nWindow", this);
    if (trayIcon) // Hide tray icon, as deleting will let it linger until quit (on Ubuntu)
        trayIcon->hide();
#ifdef Q_OS_MAC
    MacDockIconHandler::cleanup();
#endif
}


/** Get restart command-line parameters and request restart */
void KRISTATECHGUI::handleRestart(QStringList args)
{
    if (!ShutdownRequested()) {
        prepareForShutdown();
        Q_EMIT requestedRestart(args);
    }
}

void KRISTATECHGUI::prepareForShutdown()
{
    for (QTimer* t : findChildren<QTimer*>()) {
        if (t && t->isActive()) {
            t->stop();
        }
    }
    if (dashboard) {
        dashboard->shutdownMinerWorkers();
    }
    if (settingsWidget) {
        settingsWidget->shutdownConsoleExecutor();
    }
    if (this->clientModel) {
        disconnect(this->clientModel, nullptr, this, nullptr);
    }
    if (rpcConsole) {
        rpcConsole->setClientModel(nullptr);
    }
    for (PWidget* pw : findChildren<PWidget*>()) {
        if (pw) {
            pw->clearModels();
        }
    }
    if (topBar) {
        disconnect(topBar, &TopBar::walletSynced, dashboard, nullptr);
    }
    QThreadPool::globalInstance()->waitForDone();
}

void KRISTATECHGUI::setClientModel(ClientModel* clientModel)
{
    if (this->clientModel && this->clientModel != clientModel) {
        disconnect(this->clientModel, nullptr, this, nullptr);
    }
    this->clientModel = clientModel;
    if (this->clientModel) {
        // Create system tray menu (or setup the dock menu) that late to prevent users from calling actions,
        // while the client has not yet fully loaded
        createTrayIconMenu();

        topBar->setClientModel(clientModel);
        dashboard->setClientModel(clientModel);
        if (statsWidget) statsWidget->setClientModel(clientModel);
        sendWidget->setClientModel(clientModel);
        settingsWidget->setClientModel(clientModel);

        // Receive and report messages from client model
        connect(clientModel, &ClientModel::message, this, &KRISTATECHGUI::message);
        connect(topBar, &TopBar::walletSynced, dashboard, &DashboardWidget::walletSynced);
        
        // Get restart command-line parameters and handle restart
        connect(settingsWidget, &SettingsWidget::handleRestart, [this](QStringList arg){handleRestart(arg);});

        if (rpcConsole) {
            rpcConsole->setClientModel(clientModel);
        }

        if (trayIcon) {
            trayIcon->show();
        }
    } else {
        if (rpcConsole) {
            rpcConsole->setClientModel(nullptr);
        }
        for (PWidget* pw : findChildren<PWidget*>()) {
            if (pw) {
                pw->clearModels();
            }
        }
        // Disable possibility to show main window via action
        toggleHideAction->setEnabled(false);
        if (trayIconMenu) {
            // Disable context menu on tray icon
            trayIconMenu->clear();
        }
    }
}

void KRISTATECHGUI::createTrayIconMenu()
{
#ifndef Q_OS_MAC
    // return if trayIcon is unset (only on non-macOSes)
    if (!trayIcon)
        return;

    if (!trayIconMenu) {
        trayIconMenu = new QMenu(this);
        trayIcon->setContextMenu(trayIconMenu);
        connect(trayIcon, &QSystemTrayIcon::activated, this, &KRISTATECHGUI::trayIconActivated, Qt::UniqueConnection);
    } else {
        trayIconMenu->clear();
    }
#else
    // Note: On macOS, the Dock icon is used to provide the tray's functionality.
    MacDockIconHandler* dockIconHandler = MacDockIconHandler::instance();
    connect(dockIconHandler, &MacDockIconHandler::dockIconClicked, this, &KRISTATECHGUI::macosDockIconActivated, Qt::UniqueConnection);

    if (!trayIconMenu) {
        trayIconMenu = new QMenu(this);
        trayIconMenu->setAsDockMenu();
    } else {
        trayIconMenu->clear();
    }
#endif

    // Configuration of the tray icon (or Dock icon) icon menu
    if (toggleHideAction) {
        toggleHideAction->setEnabled(true);
        trayIconMenu->addAction(toggleHideAction);
    }

    if (enableWallet) {
        trayIconMenu->addSeparator();
        trayIconMenu->addAction(sendAction);
        trayIconMenu->addAction(receiveAction);
        trayIconMenu->addAction(minerHubAction);
        trayIconMenu->addAction(smartContractsAction);
        trayIconMenu->addAction(masternodesAction);

        trayIconMenu->addSeparator();
        trayIconMenu->addAction(signMessageAction);
        trayIconMenu->addAction(verifyMessageAction);
    }

    trayIconMenu->addSeparator();
    if (enableWallet) {
        trayIconMenu->addAction(optionsAction);
        trayIconMenu->addAction(infoAction);
        trayIconMenu->addAction(debugConsoleAction);
        trayIconMenu->addAction(networkMonitorAction);
        trayIconMenu->addAction(peersListAction);
        trayIconMenu->addAction(walletRepairAction);
    } else if (rpcConsole) {
        trayIconMenu->addAction(infoAction);
        trayIconMenu->addAction(debugConsoleAction);
        trayIconMenu->addAction(networkMonitorAction);
        trayIconMenu->addAction(peersListAction);
    }

    trayIconMenu->addSeparator();
    trayIconMenu->addAction(openDebugLogAction);
    trayIconMenu->addAction(openConfigAction);
    trayIconMenu->addAction(openActiveMnConfigAction);
    trayIconMenu->addAction(showBackupsAction);

#ifndef Q_OS_MAC // This is built-in on macOS
    trayIconMenu->addSeparator();
    trayIconMenu->addAction(quitAction);
#endif
}

#ifndef Q_OS_MAC
void KRISTATECHGUI::trayIconActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger) {
        // Click on system tray icon triggers show/hide of the main window
        toggleHidden();
    }
}
#else
void KRISTATECHGUI::macosDockIconActivated()
 {
     show();
     activateWindow();
 }
#endif

void KRISTATECHGUI::changeEvent(QEvent* e)
{
    QMainWindow::changeEvent(e);
#ifndef Q_OS_MAC // Ignored on Mac
    if (e->type() == QEvent::WindowStateChange) {
        if (clientModel && clientModel->getOptionsModel() && clientModel->getOptionsModel()->getMinimizeToTray()) {
            QWindowStateChangeEvent* wsevt = static_cast<QWindowStateChangeEvent*>(e);
            if (!(wsevt->oldState() & Qt::WindowMinimized) && isMinimized()) {
                QTimer::singleShot(0, this, &KRISTATECHGUI::hide);
                e->ignore();
            }
        }
    }
#endif
}

void KRISTATECHGUI::closeEvent(QCloseEvent* event)
{
#ifndef Q_OS_MAC // Ignored on Mac
    if (clientModel && clientModel->getOptionsModel()) {
        if (!clientModel->getOptionsModel()->getMinimizeOnClose()) {
            QApplication::quit();
        }
    }
#endif
    QMainWindow::closeEvent(event);
}


void KRISTATECHGUI::messageInfo(const QString& text)
{
    if (!this->snackBar) this->snackBar = new SnackBar(this, this);
    this->snackBar->setText(text);
    this->snackBar->resize(this->width(), snackBar->height());
    openDialog(this->snackBar, this);
}


void KRISTATECHGUI::message(const QString& title, const QString& message, unsigned int style, bool* ret)
{
    QString strTitle =  tr("KristaTech"); // default title
    // Default to information icon
    int nNotifyIcon = Notificator::Information;

    QString msgType;

    // Prefer supplied title over style based title
    if (!title.isEmpty()) {
        msgType = title;
    } else {
        switch (style) {
            case CClientUIInterface::MSG_ERROR:
                msgType = tr("Error");
                break;
            case CClientUIInterface::MSG_WARNING:
                msgType = tr("Warning");
                break;
            case CClientUIInterface::MSG_INFORMATION:
                msgType = tr("Information");
                break;
            default:
                msgType = tr("System Message");
                break;
        }
    }

    // Check for error/warning icon
    if (style & CClientUIInterface::ICON_ERROR) {
        nNotifyIcon = Notificator::Critical;
    } else if (style & CClientUIInterface::ICON_WARNING) {
        nNotifyIcon = Notificator::Warning;
    }

    // Display message
    if (style & CClientUIInterface::MODAL) {
        // Check for buttons, use OK as default, if none was supplied
        int r = 0;
        showNormalIfMinimized();
        const unsigned int cancelChoiceMask = CClientUIInterface::BTN_MASK & ~(CClientUIInterface::BTN_OK | CClientUIInterface::BTN_CLOSE);
        if (style & cancelChoiceMask) {
            r = openStandardDialog(
                    (title.isEmpty() ? strTitle : title), message, tr("OK"), tr("CANCEL")
                );
        } else {
            r = openStandardDialog((title.isEmpty() ? strTitle : title), message, tr("OK"), "");
        }
        if (ret != NULL)
            *ret = r;
    } else if (style & CClientUIInterface::MSG_INFORMATION_SNACK) {
        messageInfo(message);
    } else {
        // Append title to "KRISTA - "
        if (!msgType.isEmpty())
            strTitle += " - " + msgType;
        notificator->notify((Notificator::Class) nNotifyIcon, strTitle, message);
    }
}

bool KRISTATECHGUI::openStandardDialog(QString title, QString body, QString okBtn, QString cancelBtn)
{
    DefaultDialog *dialog;
    if (isVisible()) {
        showHide(true);
        dialog = new DefaultDialog(this);
        dialog->setText(title, body, okBtn, cancelBtn);
        dialog->adjustSize();
        openDialogWithOpaqueBackground(dialog, this);
    } else {
        dialog = new DefaultDialog();
        dialog->setText(title, body, okBtn, cancelBtn);
        dialog->setWindowTitle(tr("KristaTech"));
        dialog->adjustSize();
        dialog->raise();
        dialog->exec();
    }
    bool ret = dialog->isOk;
    dialog->deleteLater();
    return ret;
}


void KRISTATECHGUI::showNormalIfMinimized(bool fToggleHidden)
{
    if (!clientModel)
        return;
    if (!isHidden() && !isMinimized() && !GUIUtil::isObscured(this) && fToggleHidden) {
        hide();
    } else {
        GUIUtil::bringToFront(this);
    }
}

void KRISTATECHGUI::toggleHidden()
{
    showNormalIfMinimized(true);
}

void KRISTATECHGUI::detectShutdown()
{
    if (ShutdownRequested()) {
        if (rpcConsole)
            rpcConsole->hide();
        qApp->exit(0);
    }
}

void KRISTATECHGUI::goToDashboard()
{
    if (fMinerHubFullScreen && dashboard && stackedContainer && stackedContainer->currentWidget() != dashboard) {
        dashboard->setMinerHubFullScreenMode(false);
    }
    if (stackedContainer->currentWidget() != dashboard) {
        QWidget* fw = focusWidget();
        if (fw && stackedContainer->isAncestorOf(fw)) {
            focusActiveContent();
        }
        stackedContainer->setCurrentWidget(dashboard);
        if (!fMinerHubFullScreen && topBar) topBar->showTop();
    }
    if (!fMinerHubFullScreen && topBar) topBar->selectTab("dash");
}

void KRISTATECHGUI::goToSend()
{
    showTop(sendWidget);
}

void KRISTATECHGUI::goToSendWithAddress(const QString& address, const QString& label)
{
    goToSend();
    if (sendWidget && !address.trimmed().isEmpty()) {
        sendWidget->setRecipientAddress(address.trimmed(), label);
    }
}

bool KRISTATECHGUI::handlePaymentRequest(const SendCoinsRecipient& rcp)
{
    goToSend();
    return sendWidget ? sendWidget->handlePaymentRequest(rcp) : false;
}

void KRISTATECHGUI::goToAddresses()
{
    showTop(addressesWidget);
}

void KRISTATECHGUI::goToMasterNodes()
{
    showTop(masterNodesWidget);
}

void KRISTATECHGUI::goToSettings(){
    showTop(settingsWidget);
}

void KRISTATECHGUI::openSettingsSection(const std::function<void(SettingsWidget*)>& openFn,
                                        const std::function<void(RPCConsole*)>& consoleFallbackFn)
{
    if (settingsWidget) {
        if (topBar) topBar->selectTab("settings");
        openFn(settingsWidget);
        goToSettings();
    } else if (rpcConsole && consoleFallbackFn) {
        consoleFallbackFn(rpcConsole);
        GUIUtil::bringToFront(rpcConsole);
    }
}

void KRISTATECHGUI::openDesktopResource(bool (*openFn)(), const QString& errMsg)
{
    if (!openFn()) {
        message(tr("Warning"), errMsg, CClientUIInterface::MSG_WARNING);
    }
}

void KRISTATECHGUI::goToSettingsInfo()
{
    openSettingsSection(
        [](SettingsWidget* sw) { sw->showInformation(); },
        [](RPCConsole* rc) { rc->showInfo(); });
}

void KRISTATECHGUI::goToDebugConsole()
{
    openSettingsSection(
        [](SettingsWidget* sw) { sw->showDebugConsole(); },
        [](RPCConsole* rc) { rc->showConsole(); });
}

void KRISTATECHGUI::goToSignMessage()
{
    openSettingsSection([](SettingsWidget* sw) { sw->showSignMessage(true); });
}

void KRISTATECHGUI::goToVerifyMessage()
{
    openSettingsSection([](SettingsWidget* sw) { sw->showSignMessage(false); });
}

void KRISTATECHGUI::goToOptions()
{
    openSettingsSection([](SettingsWidget* sw) { sw->showOptions(); });
}

void KRISTATECHGUI::goToWalletRepair()
{
    openSettingsSection([](SettingsWidget* sw) { sw->showWalletRepair(); });
}

void KRISTATECHGUI::goToReceive()
{
    showTop(receiveWidget);
}

void KRISTATECHGUI::goToMinerHub()
{
    if (minerHubPage) {
        showTop(minerHubPage);
    }
}

void KRISTATECHGUI::goToSmartContract()
{
    showTop(smartContractWidget);
}

void KRISTATECHGUI::goToStats()
{
    if (statsWidget) statsWidget->showView(0);
    showTop(statsWidget);
}

void KRISTATECHGUI::goToTelemetry()
{
    if (statsWidget) statsWidget->showView(1);
    showTop(statsWidget);
}

void KRISTATECHGUI::openNetworkMonitor()
{
    if (settingsWidget) {
        settingsWidget->openNetworkMonitor();
    } else if (rpcConsole) {
        rpcConsole->showNetwork();
        GUIUtil::bringToFront(rpcConsole);
    }
}

void KRISTATECHGUI::showPeers()
{
    if (settingsWidget) {
        settingsWidget->showPeers();
    } else if (rpcConsole) {
        rpcConsole->showPeers();
        GUIUtil::bringToFront(rpcConsole);
    }
}

void KRISTATECHGUI::openDebugLogfile()
{
    openDesktopResource(GUIUtil::openDebugLogfile, tr("Unable to open debug.log with default application"));
}

void KRISTATECHGUI::openConfigfile()
{
    openDesktopResource(GUIUtil::openConfigfile, tr("Unable to open kristatech.conf with default application"));
}

void KRISTATECHGUI::openActiveMNConfigfile()
{
    openDesktopResource(GUIUtil::openActiveMNConfigfile, tr("Unable to open activemasternode.conf with default application"));
}

void KRISTATECHGUI::showBackups()
{
    openDesktopResource(GUIUtil::showBackups, tr("Unable to open backups folder"));
}

void KRISTATECHGUI::showTop(QWidget* view)
{
    if (fMinerHubFullScreen && dashboard && view != minerHubPage) {
        dashboard->setMinerHubFullScreenMode(false);
    }
    if (stackedContainer->currentWidget() != view) {
        QWidget* fw = focusWidget();
        if (fw && stackedContainer->isAncestorOf(fw)) {
            focusActiveContent();
        }
        stackedContainer->setCurrentWidget(view);
        topBar->showTop();
    }
    if (topBar) {
        if (view == sendWidget) topBar->selectTab("send");
        else if (view == receiveWidget) topBar->selectTab("receive");
        else if (minerHubPage && view == minerHubPage) topBar->selectTab("minerhub");
        else if (view == addressesWidget) topBar->selectTab("address");
        else if (view == masterNodesWidget) topBar->selectTab("master");
        else if (view == settingsWidget) topBar->selectTab("settings");
        else if (view == statsWidget) topBar->selectTab("stats");
        else if (view == smartContractWidget) topBar->selectTab("smartcontract");
    }
}

void KRISTATECHGUI::setMinerHubFullScreen(bool enable)
{
    if (fMinerHubFullScreen == enable) return;
    fMinerHubFullScreen = enable;
    if (enable) {
        prevWindowStateBeforeMinerFullScreen = this->windowState();
        if (minerHubPage && stackedContainer && stackedContainer->currentWidget() != minerHubPage) {
            stackedContainer->setCurrentWidget(minerHubPage);
        }
        if (navMenu) navMenu->setVisible(false);
        if (topBar) topBar->setVisible(false);
        if (!(prevWindowStateBeforeMinerFullScreen & Qt::WindowFullScreen)) {
            this->showFullScreen();
        }
    } else {
        if (navMenu) navMenu->setVisible(true);
        if (topBar) {
            topBar->setVisible(true);
            if (stackedContainer && stackedContainer->currentWidget() == dashboard) {
                topBar->showTop();
                topBar->selectTab("dash");
            } else {
                topBar->showTop();
                if (minerHubPage && stackedContainer && stackedContainer->currentWidget() == minerHubPage) {
                    topBar->selectTab("minerhub");
                }
            }
        }
        if (prevWindowStateBeforeMinerFullScreen & Qt::WindowFullScreen) {
            this->showFullScreen();
        } else if (prevWindowStateBeforeMinerFullScreen & Qt::WindowMaximized) {
            this->showMaximized();
        } else {
            this->showNormal();
        }
    }
}

void KRISTATECHGUI::changeTheme(bool isLightTheme)
{
    this->setUpdatesEnabled(false);
    QString css = GUIUtil::loadStyleSheet();
    this->setStyleSheet(css);
    syncToolTipPalette(isLightTheme);

    // Notify (visible PWidgets update immediately; hidden ones flush on QEvent::Show)
    Q_EMIT themeChanged(isLightTheme, css);

    this->setUpdatesEnabled(true);
    this->update();
}

void KRISTATECHGUI::setPinAdvancedTabs(bool pin)
{
    if (topBar) {
        topBar->setAdvancedTabsPinned(pin);
    }
}

void KRISTATECHGUI::resizeEvent(QResizeEvent* event)
{
    // Parent..
    QMainWindow::resizeEvent(event);
    // background
    showHide(opEnabled);
    // Notify
    Q_EMIT windowResizeEvent(event);
}

bool KRISTATECHGUI::execDialog(QDialog *dialog, int xDiv, int yDiv)
{
    return openDialogWithOpaqueBackgroundY(dialog, this);
}

void KRISTATECHGUI::pushOpaqueDialog(QDialog* dialog)
{
    for (int i = opaqueDialogs.size() - 1; i >= 0; --i) {
        if (!opaqueDialogs[i] || opaqueDialogs[i] == dialog) {
            opaqueDialogs.removeAt(i);
        }
    }
    if (dialog) {
        opaqueDialogs.append(QPointer<QDialog>(dialog));
    }
    showHide(true);
}

void KRISTATECHGUI::popOpaqueDialog(QDialog* dialog)
{
    for (int i = opaqueDialogs.size() - 1; i >= 0; --i) {
        if (!opaqueDialogs[i] || opaqueDialogs[i] == dialog) {
            opaqueDialogs.removeAt(i);
        }
    }
    while (!opaqueDialogs.isEmpty() && (!opaqueDialogs.last() || !opaqueDialogs.last()->isVisible())) {
        opaqueDialogs.removeLast();
    }
    if (!opaqueDialogs.isEmpty()) {
        showHide(true);
        if (QDialog* topDlg = opaqueDialogs.last()) {
            topDlg->activateWindow();
            topDlg->setFocus();
        }
    } else {
        showHide(false);
    }
}

bool KRISTATECHGUI::isOpaqueOverlayVisible() const
{
    return opEnabled && op && op->isVisible();
}

void KRISTATECHGUI::showHide(bool show)
{
    if (!op) {
        op = new QLabel(this);
        op->setObjectName(QStringLiteral("opaqueOverlayBackdrop"));
        op->setAttribute(Qt::WA_NoMousePropagation, true);
    }
    for (int i = opaqueDialogs.size() - 1; i >= 0; --i) {
        if (!opaqueDialogs[i]) {
            opaqueDialogs.removeAt(i);
        }
    }
    if (!show) {
        bool hasActiveStackedDialog = false;
        for (const QPointer<QDialog>& dlg : opaqueDialogs) {
            if (dlg && dlg->isVisible()) {
                hasActiveStackedDialog = true;
                break;
            }
        }
        if (!hasActiveStackedDialog) {
            opaqueDialogs.clear();
            op->setVisible(false);
            opEnabled = false;
            return;
        }
    }

    const QString overlayCss = isLightTheme()
        ? "background-color: rgba(15, 23, 42, 145); border: none;"
        : "background-color: rgba(4, 8, 18, 188); border: none;";
    op->setStyleSheet(overlayCss);
    op->setAutoFillBackground(false);
    op->move(0, 0);
    op->resize(width(), height());
    if (!opaqueDialogs.isEmpty()) {
        for (int i = 0; i + 1 < opaqueDialogs.size(); ++i) {
            if (QDialog* lower = opaqueDialogs[i]; lower && lower->isVisible()) {
                lower->raise();
            }
        }
        op->raise();
        op->setVisible(true);
        if (QDialog* topDlg = opaqueDialogs.last()) {
            topDlg->raise();
        }
    } else {
        op->raise();
        op->setVisible(true);
        for (QDialog* dlg : findChildren<QDialog*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (dlg && dlg->isVisible()) {
                dlg->raise();
            }
        }
    }
    opEnabled = true;
}

int KRISTATECHGUI::getNavWidth()
{
    if (navMenu) {
        return this->navMenu->width();
    }
    return 0;
}

void KRISTATECHGUI::focusActiveContent()
{
    if (stackedContainer) {
        stackedContainer->setFocus(Qt::OtherFocusReason);
    }
}

void KRISTATECHGUI::openFAQ(int section)
{
    if (settingsWidget) {
        settingsWidget->showFaq(section);
    }
    goToSettings();
}


#ifdef ENABLE_WALLET
bool KRISTATECHGUI::addWallet(const QString& name, WalletModel* walletModel)
{
    LogPrintf("==== DASHBOARD TRANSITION: addWallet START ====\n");
    // Single wallet supported for now..
    if (!stackedContainer || !clientModel || !walletModel)
        return false;

    // set the model for every view
    if (navMenu) navMenu->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: navMenu setWalletModel DONE ====\n");
    dashboard->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: dashboard setWalletModel DONE ====\n");
    topBar->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: topBar setWalletModel DONE ====\n");
    receiveWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: receiveWidget setWalletModel DONE ====\n");
    sendWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: sendWidget setWalletModel DONE ====\n");
    addressesWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: addressesWidget setWalletModel DONE ====\n");
    masterNodesWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: masterNodesWidget setWalletModel DONE ====\n");
    settingsWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: settingsWidget setWalletModel DONE ====\n");
    smartContractWidget->setWalletModel(walletModel);
    statsWidget->setWalletModel(walletModel);
    LogPrintf("==== DASHBOARD TRANSITION: smartContractWidget setWalletModel DONE ====\n");

    // Connect actions..
    connect(walletModel, &WalletModel::message, this, &KRISTATECHGUI::message);
    connect(dashboard, &DashboardWidget::message, this, &KRISTATECHGUI::message);
    if (MinerHubWidget* minerHub = qobject_cast<MinerHubWidget*>(minerHubPage)) {
        connect(minerHub, &MinerHubWidget::message, this, &KRISTATECHGUI::message);
    }
    connect(smartContractWidget, &SmartContractWidget::message, this, &KRISTATECHGUI::message);
    connect(statsWidget, &StatsWidget::message, this, &KRISTATECHGUI::message);
    connect(masterNodesWidget, &MasterNodesWidget::message, this, &KRISTATECHGUI::message);
    connect(topBar, &TopBar::message, this, &KRISTATECHGUI::message);
    connect(sendWidget, &SendWidget::message,this, &KRISTATECHGUI::message);
    connect(receiveWidget, &ReceiveWidget::message,this, &KRISTATECHGUI::message);
    connect(addressesWidget, &AddressesWidget::message,this, &KRISTATECHGUI::message);
    connect(settingsWidget, &SettingsWidget::message, this, &KRISTATECHGUI::message);

    // Pass through transaction notifications
    connect(dashboard, &DashboardWidget::incomingTransaction, this, &KRISTATECHGUI::incomingTransaction);

    LogPrintf("==== DASHBOARD TRANSITION: addWallet ALL DONE ====\n");
    return true;
}

bool KRISTATECHGUI::setCurrentWallet(const QString& name)
{
    // Single wallet supported.
    return true;
}

void KRISTATECHGUI::removeAllWallets()
{
    prepareForShutdown();
}

void KRISTATECHGUI::incomingTransaction(const QString& date, int unit, const CAmount& amount, const QString& type, const QString& address)
{
    // Suppress zero-amount masternode/stake reward notifications
    if (amount == 0 && (type == tr("Masternode Reward") || type == tr("Orphan Masternode Reward") || type == tr("Stake Reward") ||
                        type.contains("Masternode", Qt::CaseInsensitive) || type.contains("Stake", Qt::CaseInsensitive) ||
                        type.contains(tr("Masternode"), Qt::CaseInsensitive) || type.contains(tr("Stake"), Qt::CaseInsensitive))) {
        return;
    }

    // Only send notifications when not disabled
    if (!bdisableSystemnotifications) {
        // On new transaction, make an info balloon
        message((amount) < 0 ? tr("Sent transaction") : tr("Incoming transaction"),
            tr("Date: %1\n"
               "Amount: %2\n"
               "Type: %3\n"
               "Address: %4\n")
                .arg(date)
                .arg(BitcoinUnits::formatWithUnit(unit, amount, true))
                .arg(type)
                .arg(address),
            CClientUIInterface::MSG_INFORMATION);
    }
}

#endif // ENABLE_WALLET


static bool ThreadSafeMessageBox(KRISTATECHGUI* gui, const std::string& message, const std::string& caption, unsigned int style)
{
    bool modal = (style & CClientUIInterface::MODAL);
    const bool secure = (style & CClientUIInterface::SECURE);
    style &= ~CClientUIInterface::SECURE;
    bool ret = false;
    if (!secure) {
        std::cout << "thread safe box: " << message << std::endl;
    }
    // In case of modal message, use blocking connection to wait for user to click a button
    QMetaObject::invokeMethod(gui, "message",
              modal ? GUIUtil::blockingGUIThreadConnection() : Qt::QueuedConnection,
              Q_ARG(QString, QString::fromStdString(caption)),
              Q_ARG(QString, QString::fromStdString(message)),
              Q_ARG(unsigned int, style),
              Q_ARG(bool*, &ret));
    return ret;
}


void KRISTATECHGUI::subscribeToCoreSignals()
{
    // Connect signals to client
    uiInterface.ThreadSafeMessageBox.connect(boost::bind(ThreadSafeMessageBox, this, _1, _2, _3));
}

void KRISTATECHGUI::unsubscribeFromCoreSignals()
{
    // Disconnect signals from client
    uiInterface.ThreadSafeMessageBox.disconnect(boost::bind(ThreadSafeMessageBox, this, _1, _2, _3));
}
