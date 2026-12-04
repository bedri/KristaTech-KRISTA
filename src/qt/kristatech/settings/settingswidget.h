// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef SETTINGSWIDGET_H
#define SETTINGSWIDGET_H

#include <QWidget>
#include "qt/kristatech/pwidget.h"
#include "qt/kristatech/settings/settingsbackupwallet.h"
#include "qt/kristatech/settings/settingsexportcsv.h"
#include "qt/kristatech/settings/settingsbittoolwidget.h"
#include "qt/kristatech/settings/settingssignmessagewidgets.h"
#include "qt/kristatech/settings/settingswalletrepairwidget.h"
#include "qt/kristatech/settings/settingswalletoptionswidget.h"
#include "qt/kristatech/settings/settingsmainoptionswidget.h"
#include "qt/kristatech/settings/settingsdisplayoptionswidget.h"
#include "qt/kristatech/settings/settingsinformationwidget.h"
#include "qt/kristatech/settings/settingsconsolewidget.h"

class KRISTATECHGUI;

QT_BEGIN_NAMESPACE
class QDataWidgetMapper;
QT_END_NAMESPACE

namespace Ui {
class SettingsWidget;
}

class SettingsAboutWidget;
class SettingsFaqWidget;

class SettingsWidget : public PWidget
{
    Q_OBJECT

public:
    explicit SettingsWidget(KRISTATECHGUI* parent);
    ~SettingsWidget();

    void loadClientModel() override;
    void loadWalletModel() override;
    void setMapper();
    void showDebugConsole();
    void showFaq(int section = 0);
    void showBackupWallet();
    void showWalletRepair();
    /** Open the Sign / Verify Message view in the requested mode. */
    void showSignMessage(bool isSign = true);
    /** Open the Main Options preferences view. */
    void showOptions();
    void showInformation();
    void openNetworkMonitor();
	void showPeers();
    void shutdownConsoleExecutor();

Q_SIGNALS:
    /** Get restart command-line parameters and handle restart */
    void handleRestart(QStringList args);

private Q_SLOTS:
    // File
    void onFileClicked();
    void onBackupWalletClicked();
    void onSignMessageClicked();

    // Wallet Configuration
    void onConfigurationClicked();
    void onBipToolClicked();
    void onExportCSVClicked();

    // Options
    void onOptionsClicked();
    void onMainOptionsClicked();
    void onWalletOptionsClicked();
    void onDisplayOptionsClicked();

    void onDiscardChanges();

    // Tools
    void onToolsClicked();
    void onInformationClicked();
    void onDebugConsoleClicked();
    void onFaqClicked();
    void onWalletRepairClicked();

    // Help
    void onHelpClicked();
    void onAboutClicked();
    void onResetAction();
    void onSaveOptionsClicked();

private:
    Ui::SettingsWidget *ui;
    int navAreaBaseHeight{0};

    SettingsBackupWallet *settingsBackupWallet;
    SettingsExportCSV *settingsExportCsvWidget;
    SettingsBitToolWidget *settingsBitToolWidget;
    SettingsSignMessageWidgets *settingsSingMessageWidgets;
    SettingsWalletRepairWidget *settingsWalletRepairWidget;
    SettingsWalletOptionsWidget *settingsWalletOptionsWidget;
    SettingsMainOptionsWidget *settingsMainOptionsWidget;
    SettingsDisplayOptionsWidget *settingsDisplayOptionsWidget;
    SettingsInformationWidget *settingsInformationWidget;
    SettingsConsoleWidget *settingsConsoleWidget;
    SettingsFaqWidget *settingsFaqWidget = nullptr;
    SettingsAboutWidget *settingsAboutWidget = nullptr;
    QPushButton* btnFaqGuide = nullptr;

    QDataWidgetMapper* mapper;

    QList<QPushButton*> options;
    // Map of: menu button -> sub menu items
    QMap <QPushButton*, QWidget*> menus;

    void selectOption(QPushButton* option);
    bool openStandardDialog(const QString& title = "", const QString& body = "", const QString& okBtn = "OK", const QString& cancelBtn = "");
    void selectMenu(QPushButton* btn);
};

#endif // SETTINGSWIDGET_H
