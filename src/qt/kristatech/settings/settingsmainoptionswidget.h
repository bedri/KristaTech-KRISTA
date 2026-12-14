// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef SETTINGSMAINOPTIONSWIDGET_H
#define SETTINGSMAINOPTIONSWIDGET_H

#include "qt/kristatech/pwidget.h"

#include <QCheckBox>
#include <QSpinBox>
#include <QWidget>

QT_BEGIN_NAMESPACE
class QDataWidgetMapper;
class QShowEvent;
QT_END_NAMESPACE

namespace Ui {
class SettingsMainOptionsWidget;
}

class SettingsMainOptionsWidget : public PWidget
{
    Q_OBJECT

public:
    explicit SettingsMainOptionsWidget(KRISTATECHGUI* _window, QWidget *parent = nullptr);
    ~SettingsMainOptionsWidget();

    void setMapper(QDataWidgetMapper *mapper);

Q_SIGNALS:
    void saveSettings();
    void discardSettings();

public Q_SLOTS:
    void onResetClicked();

protected:
    void showEvent(QShowEvent* event) override;

private Q_SLOTS:
    void changeTheme(bool isLightTheme, QString& theme) override;

private:
    Ui::SettingsMainOptionsWidget *ui;
    QWidget* modernRoot = nullptr;
    QCheckBox* checkBoxPrune = nullptr;
    QSpinBox* spinBoxPruneSize = nullptr;
    void applyTheme(bool isLight);
    void updatePruneFieldsEnabled(bool enabled);
};

#endif // SETTINGSMAINOPTIONSWIDGET_H
