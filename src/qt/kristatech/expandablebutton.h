// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef EXPANDABLEBUTTON2_H
#define EXPANDABLEBUTTON2_H

#include <QWidget>
#include <QEnterEvent>
#include <QEvent>
#include <QString>
#include <iostream>

#include <QPropertyAnimation>
#include <atomic>

namespace Ui {
class ExpandableButton;
}

class ExpandableButton : public QWidget
{
    Q_OBJECT

public:
    explicit ExpandableButton(QWidget *parent = nullptr);
    ~ExpandableButton();

    void setButtonClassStyle(const char *name, const QVariant &value, bool forceUpdate = false);
    void setButtonText(const QString& _text);
    void setButtonToolTip(const QString& _tip);
    void setNoIconText(const QString& _text);
    void setIcon(QString path);

    bool isChecked();
    void setChecked(bool check);
    void setCheckable(bool checkable);
    void setSuppressToolTip(bool suppress) { suppressToolTip = suppress; }
    void setKeepExpanded(bool _keepExpended){
        this->keepExpanded = _keepExpended;
    }
    void setSmall();
    void setExpanded();
Q_SIGNALS:
    void Mouse_Pressed();
    void Mouse_Hover();
    void Mouse_HoverLeave();

public Q_SLOTS:
    void setText2(QString text2);

    QString getText(){
        return this->text;
    }

protected:
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    bool event(QEvent *e) override;

private Q_SLOTS:

    void on_pushButton_clicked(bool checked);

    void innerMousePressEvent();
private:
    QString effectiveToolTip() const;

    Ui::ExpandableButton *ui;
    QString notExpandedText;
    QString text;
    QString customToolTip;
    std::atomic<bool> isAnimating;
    QPropertyAnimation *animation = nullptr;
    bool isExpanded = false;
    bool keepExpanded = false;
    bool suppressToolTip = false;
};

#endif // EXPANDABLEBUTTON2_H
