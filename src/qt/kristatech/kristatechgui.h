// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_CORE_NEW_GUI_KRISTATECHGUI_H
#define KRISTATECH_CORE_NEW_GUI_KRISTATECHGUI_H

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include <functional>

#include <QDialog>
#include <QMainWindow>
#include <QPointer>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QLabel>
#include <QVector>

#include "qt/kristatech/navmenuwidget.h"
#include "qt/kristatech/topbar.h"
#include "qt/kristatech/dashboardwidget.h"
#include "qt/kristatech/send.h"
#include "qt/kristatech/receivewidget.h"
#include "qt/kristatech/addresseswidget.h"
#include "qt/kristatech/masternodeswidget.h"
#include "qt/kristatech/snackbar.h"
#include "qt/kristatech/settings/settingswidget.h"
#include "qt/rpcconsole.h"


class ClientModel;
class NetworkStyle;
class Notificator;
class WalletModel;
class SmartContractWidget;


/**
  KristaTech GUI main class. This class represents the main window of the KristaTech UI. It communicates with both the client and
  wallet models to give the user an up-to-date view of the current core state.
*/
class KRISTATECHGUI : public QMainWindow
{
    Q_OBJECT

public:
    static const QString DEFAULT_WALLET;

    explicit KRISTATECHGUI(const NetworkStyle* networkStyle, QWidget* parent = 0);
    ~KRISTATECHGUI();

    /** Set the client model.
        The client model represents the part of the core that communicates with the P2P network, and is wallet-agnostic.
    */
    void setClientModel(ClientModel* clientModel);
    void prepareForShutdown();


    void resizeEvent(QResizeEvent *event) override;
    void showHide(bool show);
    void pushOpaqueDialog(QDialog* dialog);
    void popOpaqueDialog(QDialog* dialog);
    bool isOpaqueOverlayVisible() const;
    int getNavWidth();
    void focusActiveContent();
    void setMinerHubFullScreen(bool enable);
    bool isMinerHubFullScreen() const { return fMinerHubFullScreen; }
Q_SIGNALS:
    void themeChanged(bool isLightTheme, QString& theme);
    void windowResizeEvent(QResizeEvent* event);
public Q_SLOTS:
    void changeTheme(bool isLightTheme);
    void setPinAdvancedTabs(bool pin);
    void goToDashboard();
    void goToSend();
    void goToSendWithAddress(const QString& address, const QString& label = QString());
    bool handlePaymentRequest(const SendCoinsRecipient& rcp);
    void goToReceive();
    void goToMinerHub();
    void goToSmartContract();
    void goToAddresses();
    void goToStats();
    void goToTelemetry();
    void goToMasterNodes();
    void goToSettings();
    void goToSettingsInfo();
    void goToDebugConsole();
    /** Open Settings -> Sign Message mode. */
    void goToSignMessage();
    /** Open Settings -> Verify Message mode. */
    void goToVerifyMessage();
    /** Open Settings -> Main Options. */
    void goToOptions();
    /** Open Settings -> Wallet Repair. */
    void goToWalletRepair();
    void openNetworkMonitor();
	void showPeers();
    /** Open debug.log in the default desktop viewer. */
    void openDebugLogfile();
    /** Open kristatech.conf in the default desktop editor. */
    void openConfigfile();
    /** Open or initialize activemasternode.conf in the default desktop editor. */
    void openActiveMNConfigfile();
    /** Open the automatic wallet backups folder. */
    void showBackups();

    void connectActions();

    /** Get restart command-line parameters and request restart */
    void handleRestart(QStringList args);

    /** Notify the user of an event from the core network or transaction handling code.
       @param[in] title     the message box / notification title
       @param[in] message   the displayed text
       @param[in] style     modality and style definitions (icon and used buttons - buttons only for message boxes)
                            @see CClientUIInterface::MessageBoxFlags
       @param[in] ret       pointer to a bool that will be modified to whether Ok was clicked (modal only)
    */
    void message(const QString& title, const QString& message, unsigned int style, bool* ret = nullptr);
    void messageInfo(const QString& message);
    bool execDialog(QDialog *dialog, int xDiv = 3, int yDiv = 5);
    /** Open FAQ dialog **/
    void openFAQ(int section = 0);

    /** Show incoming transaction notification for new transactions. */
    void incomingTransaction(const QString& date, int unit, const CAmount& amount, const QString& type, const QString& address);
#ifdef ENABLE_WALLET
    /** Set the wallet model.
        The wallet model represents a bitcoin wallet, and offers access to the list of transactions, address book and sending
        functionality.
    */
    bool addWallet(const QString& name, WalletModel* walletModel);
    bool setCurrentWallet(const QString& name);
    void removeAllWallets();
#endif // ENABLE_WALLET

protected:

    void changeEvent(QEvent* e) override;
    void closeEvent(QCloseEvent* event) override;

    /*
    void dragEnterEvent(QDragEnterEvent* event);
    void dropEvent(QDropEvent* event);
    bool eventFilter(QObject* object, QEvent* event);
     */

private:
    bool enableWallet;
    ClientModel* clientModel = nullptr;

    // Actions
    QAction* quitAction = nullptr;
    QAction* toggleHideAction = nullptr;
    QAction* sendAction = nullptr;
    QAction* receiveAction = nullptr;
    QAction* minerHubAction = nullptr;
    QAction* smartContractsAction = nullptr;
    QAction* masternodesAction = nullptr;
    QAction* signMessageAction = nullptr;
    QAction* verifyMessageAction = nullptr;
    QAction* optionsAction = nullptr;
    QAction* infoAction = nullptr;
    QAction* debugConsoleAction = nullptr;
    QAction* networkMonitorAction = nullptr;
    QAction* peersListAction = nullptr;
    QAction* walletRepairAction = nullptr;
    QAction* openDebugLogAction = nullptr;
    QAction* openConfigAction = nullptr;
    QAction* openActiveMnConfigAction = nullptr;
    QAction* showBackupsAction = nullptr;


    // Frame
    NavMenuWidget *navMenu = nullptr;
    TopBar *topBar = nullptr;
    QStackedWidget *stackedContainer = nullptr;

    DashboardWidget *dashboard = nullptr;
    QWidget *minerHubPage = nullptr;
    SendWidget *sendWidget = nullptr;
    ReceiveWidget *receiveWidget = nullptr;
    AddressesWidget *addressesWidget = nullptr;
    MasterNodesWidget *masterNodesWidget = nullptr;
    SettingsWidget* settingsWidget = nullptr;
    SmartContractWidget *smartContractWidget = nullptr;
    class StatsWidget *statsWidget = nullptr;

    SnackBar *snackBar = nullptr;

    RPCConsole* rpcConsole = nullptr;

    //
    QSystemTrayIcon* trayIcon = nullptr;
    QMenu* trayIconMenu = nullptr;
    Notificator* notificator = nullptr;

    QLabel *op = nullptr;
    bool opEnabled = false;
    QVector<QPointer<QDialog>> opaqueDialogs;
    bool fMinerHubFullScreen = false;
    Qt::WindowStates prevWindowStateBeforeMinerFullScreen = Qt::WindowNoState;

    /** Create the main UI actions. */
    void createActions(const NetworkStyle* networkStyle);
    /** Create system tray icon and notification */
    void createTrayIcon(const NetworkStyle* networkStyle);
    /** Create system tray menu (or setup the dock menu) */
    void createTrayIconMenu();

    void showTop(QWidget *view);
    void openSettingsSection(const std::function<void(SettingsWidget*)>& openFn,
                             const std::function<void(RPCConsole*)>& consoleFallbackFn = {});
    void openDesktopResource(bool (*openFn)(), const QString& errMsg);
    bool openStandardDialog(QString title = "", QString body = "", QString okBtn = "OK", QString cancelBtn = "CANCEL");

    /** Connect core signals to GUI client */
    void subscribeToCoreSignals();
    /** Disconnect core signals from GUI client */
    void unsubscribeFromCoreSignals();

public Q_SLOTS:
    /** called by a timer to check if fRequestShutdown has been set **/
    void detectShutdown();

private Q_SLOTS:
    /** Show window if hidden, unminimize when minimized, rise when obscured or show if hidden and fToggleHidden is true */
    void showNormalIfMinimized(bool fToggleHidden = false);

    /** Simply calls showNormalIfMinimized(true) for use in SLOT() macro */
    void toggleHidden();

#ifndef Q_OS_MAC
    /** Handle tray icon clicked */
    void trayIconActivated(QSystemTrayIcon::ActivationReason reason);
#else
    /** Handle macOS Dock icon clicked */
     void macosDockIconActivated();
#endif

Q_SIGNALS:
    /** Signal raised when a URI was entered or dragged to the GUI */
    void receivedURI(const QString& uri);
    /** Restart handling */
    void requestedRestart(QStringList args);

};


#endif //KRISTATECH_CORE_NEW_GUI_KRISTATECHGUI_H
