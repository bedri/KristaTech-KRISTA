// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef ADDRESSLABELROW_H
#define ADDRESSLABELROW_H

#include <QEnterEvent>
#include <QWidget>

namespace Ui {
class AddressLabelRow;
}

class AddressLabelRow : public QWidget
{
    Q_OBJECT

public:
    explicit AddressLabelRow(QWidget *parent = nullptr);
    ~AddressLabelRow();

    void init(bool isLightTheme, bool isHover);

    void updateState(bool isLightTheme, bool isHovered, bool isSelected);
    void updateView(QString address, QString label);
protected:
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    Ui::AddressLabelRow *ui;
};

#endif // ADDRESSLABELROW_H
