// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/mnrow.h"
#include "qt/kristatech/forms/ui_mnrow.h"
#include "qt/kristatech/qtutils.h"

#include <QFont>
#include <QLocale>

static QString deleteButtonStyleSheet(bool light)
{
    return QString(
        "QPushButton#pushButtonDelete { "
        "background-color: #C94A3E; color: #FFFFFF; border: 1px solid %1; "
        "border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: 600; }"
        "QPushButton#pushButtonDelete:hover { "
        "background-color: #A6362B; color: #FFFFFF; border-color: %2; }"
        "QPushButton#pushButtonDelete:pressed { "
        "background-color: #882920; color: #FFFFFF; border-color: %3; }"
    ).arg(light ? QStringLiteral("#9E3329") : QStringLiteral("#F08074"),
          light ? QStringLiteral("#7A231B") : QStringLiteral("#F5897C"),
          light ? QStringLiteral("#631B14") : QStringLiteral("#C94A3E"));
}

static QString secondaryActionStyleSheet(bool light)
{
    return QString(
        "QPushButton { "
        "background-color: %1; color: %2; border: 1px solid %3; "
        "border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { "
        "background-color: #5576B2; color: #FFFFFF; border-color: #4A679E; }"
        "QPushButton:pressed { "
        "background-color: #3E5B94; color: #FFFFFF; border-color: #3E5B94; }"
    ).arg(light ? QStringLiteral("#EEF3FA") : QStringLiteral("#1B2B4A"),
          light ? QStringLiteral("#3E5B94") : QStringLiteral("#DCE7F7"),
          light ? QStringLiteral("#7695CD") : QStringLiteral("#4A679E"));
}

static QString reviveActionStyleSheet(bool light, bool cooldownActive)
{
    if (cooldownActive) {
        return QString(
            "QPushButton { "
            "background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { "
            "background-color: %4; color: %2; border-color: %3; }"
        ).arg(light ? QStringLiteral("#F1F5F9") : QStringLiteral("#1C2942"),
              light ? QStringLiteral("#475569") : QStringLiteral("#94A3B8"),
              light ? QStringLiteral("#CBD5E1") : QStringLiteral("#33486E"),
              light ? QStringLiteral("#E2E8F0") : QStringLiteral("#26385A"));
    }
    return QString(
        "QPushButton { "
        "background-color: %1; color: #FFFFFF; border: 1px solid %2; "
        "border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { "
        "background-color: %3; color: #FFFFFF; border-color: %3; }"
        "QPushButton:pressed { "
        "background-color: %4; color: #FFFFFF; border-color: %4; }"
    ).arg(light ? QStringLiteral("#3E5B94") : QStringLiteral("#4A6AB0"),
          light ? QStringLiteral("#354F82") : QStringLiteral("#5B7CC4"),
          light ? QStringLiteral("#2F4A7D") : QStringLiteral("#5576B2"),
          light ? QStringLiteral("#253B66") : QStringLiteral("#3E5B94"));
}

MNRow::MNRow(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::MNRow)
{
    ui->setupUi(this);

    QFont monoFont(QStringLiteral("Monospace"));
    monoFont.setStyleHint(QFont::TypeWriter);
    monoFont.setPointSize(9);
    ui->labelAddress->setFont(monoFont);
    ui->labelTxId->setFont(monoFont);

    ui->frame_2->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    ui->statusContainer->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    ui->actionsContainer->setStyleSheet(QStringLiteral("background: transparent; border: none;"));

    ui->labelDate->setAlignment(Qt::AlignCenter);
    ui->labelDate->setMaximumHeight(24);
}

void MNRow::updateView(QString address, QString label, QString status, bool wasCollateralAccepted, QString txId, bool isWalletOwned, bool isInWalletMeta, bool isOnChainDip3, int lastPaidHeight, int posePenalty, int poseBanHeight, int collateralConfs, int requiredCollateralConfs, int poseCooldownRemaining, bool isPendingRevive)
{
    ui->labelName->setText(label);
    ui->labelAddress->setText(address);
    const bool isPoseBanned = (isOnChainDip3 && (poseBanHeight >= 0 || status == QStringLiteral("POSE_BAN")));
    const bool showRevive = isPoseBanned && isWalletOwned && !isPendingRevive;
    const bool showStart = !isPoseBanned && isWalletOwned && isInWalletMeta && !(isOnChainDip3 && status == QStringLiteral("ENABLED"));
    ui->pushButtonStart->setVisible(showRevive || showStart);
    ui->pushButtonDelete->setVisible(isWalletOwned && isInWalletMeta);
    bool isConfirming = false;
    if (isPoseBanned && isPendingRevive) {
        status = tr("REVIVING");
    } else if (!wasCollateralAccepted && status != "ENABLED" && status != "PRE_ENABLED") {
        if (collateralConfs >= 0 && requiredCollateralConfs > 0) {
            status = tr("Confirming (%1/%2)").arg(collateralConfs).arg(requiredCollateralConfs);
            isConfirming = true;
        } else {
            status = tr("Collateral tx not found");
        }
    }
    ui->labelDate->setText(status);

    const bool light = isLightTheme();
    ui->labelName->setStyleSheet(QString(
        "QLabel { color: %1; font-size: 13px; font-weight: 600; background: transparent; border: none; }"
    ).arg(light ? QStringLiteral("#0F172A") : QStringLiteral("#F1F5F9")));

    const QString metaStyle = QString(
        "QLabel { color: %1; font-size: 12px; background: transparent; border: none; }"
    ).arg(light ? QStringLiteral("#334155") : QStringLiteral("#CBD5E1"));
    ui->labelAddress->setStyleSheet(metaStyle);
    ui->labelTxId->setStyleSheet(metaStyle);

    if (isOnChainDip3) {
        const QLocale loc;
        QString poseCol = light ? QStringLiteral("#334155") : QStringLiteral("#CBD5E1");
        if (isPoseBanned && isPendingRevive) {
            ui->labelPaidPose->setText(tr("Pending block"));
            poseCol = light ? QStringLiteral("#3E5B94") : QStringLiteral("#93B4F0");
        } else if (isPoseBanned && poseCooldownRemaining > 0) {
            ui->labelPaidPose->setText(tr("Ban #%1 \u2022 %2 blk").arg(loc.toString(poseBanHeight), loc.toString(poseCooldownRemaining)));
            poseCol = light ? QStringLiteral("#C94A3E") : QStringLiteral("#FCA5A5");
        } else if (isPoseBanned) {
            ui->labelPaidPose->setText(tr("Ban #%1 \u2022 Ready").arg(loc.toString(poseBanHeight)));
            poseCol = light ? QStringLiteral("#B45309") : QStringLiteral("#FCD34D");
        } else {
            const QString paidStr = (lastPaidHeight > 0) ? QString("#%1").arg(loc.toString(lastPaidHeight)) : tr("Never");
            ui->labelPaidPose->setText(QStringLiteral("%1 \u2022 PoSe %2").arg(paidStr, loc.toString(posePenalty)));
            if (posePenalty > 0) {
                poseCol = light ? QStringLiteral("#B45309") : QStringLiteral("#FBBF24");
            }
        }
        ui->labelPaidPose->setStyleSheet(QString(
            "QLabel { color: %1; font-size: 12px; font-weight: %2; background: transparent; border: none; }"
        ).arg(poseCol, (posePenalty > 0 || poseBanHeight >= 0 || isPendingRevive) ? QStringLiteral("600") : QStringLiteral("500")));
    } else {
        ui->labelPaidPose->setText(QStringLiteral("\u2014"));
        ui->labelPaidPose->setStyleSheet(metaStyle);
    }
    ui->lblDivisory->setStyleSheet(QString("background-color: %1; border: none;")
        .arg(light ? QStringLiteral("#E2E8F0") : QStringLiteral("#1E2D4A")));

    const QString secCss = secondaryActionStyleSheet(light);
    ui->pushButtonInfo->setStyleSheet(secCss);
    if (showRevive) {
        ui->pushButtonStart->setText(tr("Revive"));
        ui->pushButtonStart->setStyleSheet(reviveActionStyleSheet(light, poseCooldownRemaining > 0));
        ui->pushButtonStart->setToolTip(poseCooldownRemaining > 0
            ? tr("PoSe revive cooldown active (%1 block(s) remaining) \u2014 click for details").arg(poseCooldownRemaining)
            : tr("Revive PoSe-banned Masternode on-chain (ProUpServTx)"));
    } else {
        ui->pushButtonStart->setText(tr("Start"));
        ui->pushButtonStart->setStyleSheet(secCss);
        ui->pushButtonStart->setToolTip(tr("Register/start Masternode"));
    }
    ui->pushButtonDelete->setStyleSheet(deleteButtonStyleSheet(light));

    QString pillColor = light ? "#475569" : "#CBD5E1";
    QString pillBg = "rgba(100, 116, 139, 0.14)";
    QString pillBorder = "rgba(100, 116, 139, 0.35)";
    if (status == "ENABLED") {
        pillColor = light ? "#3E5B94" : "#A8C1EE";
        pillBg = light ? "#EEF3FA" : "#1B2B4A";
        pillBorder = "#7695CD";
    } else if (status == "PRE_ENABLED" || (isPoseBanned && isPendingRevive)) {
        pillColor = light ? "#3E5B94" : "#93B4F0";
        pillBg = light ? "rgba(118, 149, 205, 0.16)" : "rgba(118, 149, 205, 0.22)";
        pillBorder = light ? "rgba(118, 149, 205, 0.55)" : "rgba(147, 180, 240, 0.50)";
    } else if (isConfirming || status == "EXPIRED" || status == "NEW_START_REQUIRED" || status == "WATCHDOG_EXPIRED") {
        pillColor = light ? "#B45309" : "#FBBF24";
        pillBg = light ? "rgba(245, 158, 11, 0.14)" : "rgba(245, 158, 11, 0.16)";
        pillBorder = "rgba(245, 158, 11, 0.45)";
    } else {
        pillColor = light ? "#C94A3E" : "#FCA5A5";
        pillBg = light ? "#FEF2F2" : "#2E1619";
        pillBorder = light ? "#F5B5AE" : "#7F2D28";
    }
    ui->labelDate->setStyleSheet(QString(
        "QLabel { color: %1; background-color: %2; border: 1px solid %3; "
        "border-radius: 11px; padding: 2px 10px; font-size: 11px; font-weight: 600; }"
    ).arg(pillColor, pillBg, pillBorder));

    if (txId.length() > 16) {
        ui->labelTxId->setText(txId.left(8) + "..." + txId.right(8));
    } else {
        ui->labelTxId->setText(txId);
    }
}

MNRow::~MNRow()
{
    delete ui;
}
