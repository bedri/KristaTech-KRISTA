// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H
#define KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H

#include "qt/kristatech/sharedmncontroller.h"
#include "qt/walletmodel.h"

#include <univalue.h>

#include <QVector>
#include <QWidget>

class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

/** Embedded discovery and lifecycle view for KTIP-0013 Rev 3 Shared Masternodes:
 *  - Section 1: Live on-chain Shared Masternodes + saved local wizard sessions
 *  - Section 2: Open P2P / pasted / .ktsm-imported KTSMOFFER1 offers ready to join */
class SharedMNOffersWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SharedMNOffersWidget(WalletModel* walletModel = nullptr, QWidget* parent = nullptr);
    ~SharedMNOffersWidget() override = default;

    void setWalletModel(WalletModel* model);
    void refreshAll();
    void applyModernTheme(bool isLight);

    // Deterministic data-population & inspection APIs (also used in Qt unit tests)
    void populateActiveSharedMNsFromJson(const UniValue& protxListJson);
    void populateOffersFromJson(const UniValue& offersJson);
    void reloadLocalDrafts();

    int activeSharedRowCount() const;
    int openOffersRowCount() const;
    bool offerRowHasStallWarning(int row) const;
    QString offerRowContactDisplayText(int row) const;
    bool offerRowContactIsPlainText(int row) const;

Q_SIGNALS:
    void requestCreateSharedMN();
    void requestResumeSession(const QString& sessionId);
    void requestJoinOffer(const UniValue& offerJson, const QString& offerPackage);
    void requestManageActiveSharedMN(const QString& proTxHash,
                                     const QString& colTxid,
                                     int colVout,
                                     int targetStageInt);
    void countsUpdated(int activeSharedCount, int openOffersCount);

private Q_SLOTS:
    void onPasteOfferClicked();
    void onImportOfferFileClicked();
    void onApplyFilters();

private:
    void buildUi();
    void renderFilteredOffers();
    void setStatusMessage(const QString& msg, bool isError = false);
    void importOfferPackageText(const QString& packageText);

    WalletModel* m_walletModel{nullptr};
    SharedMNController* m_controller{nullptr};

    UniValue m_cachedOffersJson{UniValue::VARR};
    int m_lastActiveSharedCount{0};
    int m_lastOpenOffersCount{0};

    QFrame* m_rootContainer{nullptr};
    QLabel* m_lblStatusBanner{nullptr};

    // Section 1: Active on-chain shared MNs & local drafts
    QLabel* m_lblActiveCountPill{nullptr};
    QTableWidget* m_tblActiveShared{nullptr};
    QFrame* m_draftsCard{nullptr};
    QTableWidget* m_tblLocalDrafts{nullptr};

    // Section 2: Open P2P / imported offers
    QLabel* m_lblOffersCountPill{nullptr};
    QPushButton* m_btnPasteOffer{nullptr};
    QPushButton* m_btnImportOfferFile{nullptr};
    QPushButton* m_btnNewSharedMN{nullptr};
    QPushButton* m_btnRefresh{nullptr};
    QLineEdit* m_editSearch{nullptr};
    QSpinBox* m_spinMinOpenSlots{nullptr};
    QSpinBox* m_spinMaxCsvDays{nullptr};
    QSpinBox* m_spinMaxSharePct{nullptr};
    QTableWidget* m_tblOpenOffers{nullptr};
};

#endif // KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H
