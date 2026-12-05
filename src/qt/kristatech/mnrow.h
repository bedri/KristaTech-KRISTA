// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef MNROW_H
#define MNROW_H

#include <QWidget>

namespace Ui {
class MNRow;
}

class MNRow : public QWidget
{
    Q_OBJECT

public:
    explicit MNRow(QWidget *parent = nullptr);
    ~MNRow();

    void updateView(QString address, QString label, QString status, bool wasCollateralAccepted, QString txId, bool isWalletOwned = true, bool isInWalletMeta = true, bool isOnChainDip3 = false, int lastPaidHeight = 0, int posePenalty = 0, int poseBanHeight = -1, int collateralConfs = -1, int requiredCollateralConfs = 15, int poseCooldownRemaining = 0, bool isPendingRevive = false);

Q_SIGNALS:
    void onMenuClicked();
private:
    Ui::MNRow *ui;
};

#endif // MNROW_H
