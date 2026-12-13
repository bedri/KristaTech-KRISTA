// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/snackbar.h"
#include "qt/kristatech/forms/ui_snackbar.h"
#include "qt/kristatech/qtutils.h"
#include <QFontMetrics>
#include <QMargins>
#include <QPropertyAnimation>
#include <QTimer>
#include <algorithm>


SnackBar::SnackBar(KRISTATECHGUI* _window, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::SnackBar),
    window(_window),
    timeout(MIN_TIMEOUT)
{
    ui->setupUi(this);

    setWindowFlags(Qt::CustomizeWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFocusPolicy(Qt::NoFocus);
    setModal(false);

    ui->snackContainer->setProperty("cssClass", "container-snackbar");
    ui->label->setProperty("cssClass", "text-snackbar");
    ui->label->setTextFormat(Qt::PlainText);
    ui->label->setWordWrap(true);
    ui->pushButton->setProperty("cssClass", "ic-close");
    ui->pushButton->setFocusPolicy(Qt::NoFocus);

    hideAnimTimer = new QTimer(this);
    hideAnimTimer->setSingleShot(true);
    connect(hideAnimTimer, &QTimer::timeout, this, &SnackBar::hideAnim);

    hideTimer = new QTimer(this);
    hideTimer->setSingleShot(true);
    hideTimer->setInterval(310);
    connect(hideTimer, &QTimer::timeout, this, &QDialog::hide);

    connect(ui->pushButton, &QPushButton::clicked, this, &SnackBar::dismissNow);
    if (window)
        connect(window, &KRISTATECHGUI::windowResizeEvent, this, &SnackBar::windowResizeEvent);
    else {
        ui->horizontalLayout->setContentsMargins(0,0,0,0);
        ui->label->setStyleSheet("font-size: 15px; color: white; background: transparent;");
    }
}

void SnackBar::updateGeometryForHost(QWidget* hostOverride)
{
    QWidget* host = hostOverride ? hostOverride : (window ? static_cast<QWidget*>(window) : qobject_cast<QWidget*>(parent()));
    const int targetW = (host && host->width() > 0) ? host->width() : std::max(this->width(), 400);

    const QMargins outerM = ui->horizontalLayout ? ui->horizontalLayout->contentsMargins() : QMargins();
    const QMargins innerM = ui->horizontalLayout_2 ? ui->horizontalLayout_2->contentsMargins() : QMargins(20, 10, 20, 10);
    const int spacing = ui->horizontalLayout_2 ? std::max(0, ui->horizontalLayout_2->spacing()) : 12;
    const int labelAvailW = std::max(120, targetW - outerM.left() - outerM.right() - innerM.left() - innerM.right() - 24 - 24 - 2 * spacing);

    ui->label->ensurePolished();
    const QFontMetrics fm(ui->label->font());
    const QRect textRect = fm.boundingRect(QRect(0, 0, labelAvailW, 10000), Qt::AlignCenter | Qt::TextWordWrap, ui->label->text());
    const int hfw = ui->label->hasHeightForWidth() ? ui->label->heightForWidth(labelAvailW) : ui->label->sizeHint().height();
    const int labelH = std::max(textRect.height(), hfw);

    int targetH = outerM.top() + outerM.bottom() + innerM.top() + innerM.bottom() + 3 + labelH + 4;
    targetH = std::max(MIN_HEIGHT, targetH);
    if (host && host->height() > MIN_HEIGHT) {
        targetH = std::min(targetH, std::max(MIN_HEIGHT, host->height() - 24));
    }

    this->resize(targetW, targetH);
    if (ui->horizontalLayout) {
        ui->horizontalLayout->activate();
    }
    if (ui->horizontalLayout_2) {
        ui->horizontalLayout_2->activate();
    }
    if (host && this->isVisible()) {
        this->move(QPoint(0, host->height() - targetH));
    }
}

void SnackBar::windowResizeEvent(QResizeEvent* event) {
    Q_UNUSED(event);
    updateGeometryForHost();
    QWidget* host = window ? static_cast<QWidget*>(window) : qobject_cast<QWidget*>(parent());
    if (!host) return;
    this->move(QPoint(0, host->height() - this->height()));
}

void SnackBar::restartTimers()
{
    if (hideTimer) hideTimer->stop();
    if (hideAnimTimer) {
        hideAnimTimer->stop();
        hideAnimTimer->start(timeout);
    }
}

void SnackBar::dismissNow()
{
    if (hideAnimTimer) hideAnimTimer->stop();
    if (hideTimer) hideTimer->stop();
    for (QPropertyAnimation* anim : findChildren<QPropertyAnimation*>()) {
        anim->stop();
        anim->deleteLater();
    }
    hide();
}

void SnackBar::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    restartTimers();
}

void SnackBar::hideAnim()
{
    if (hideAnimTimer) hideAnimTimer->stop();
    if (window) {
        closeDialog(this, window);
        if (hideTimer) hideTimer->start(310);
    } else {
        hide();
    }
}

void SnackBar::setText(const QString& text)
{
    ui->label->setText(text);
    setTimeoutForText(text);
    updateGeometryForHost();
    if (isVisible()) {
        restartTimers();
    }
}

void SnackBar::setTimeoutForText(const QString& text)
{
    timeout = std::max(MIN_TIMEOUT, std::min(MAX_TIMEOUT, GetTimeout(text)));
}

int SnackBar::GetTimeout(const QString& message)
{
    // 50 milliseconds per char
    return (50 * message.length());
}

SnackBar::~SnackBar()
{
    delete ui;
}

const int SnackBar::MIN_TIMEOUT;
const int SnackBar::MAX_TIMEOUT;
const int SnackBar::MIN_HEIGHT;
