// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H
#define KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H

#include "qt/kristatech/sharedmncontroller.h"
#include "qt/walletmodel.h"

#include <univalue.h>

#include <boost/signals2/connection.hpp>

#include <QVector>
#include <QWidget>

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTimer;
class QVBoxLayout;

/** Embedded marketplace & lifecycle view for KTIP-0013 Rev 3 Shared Masternodes:
 *  - Sub-Tab 0 (default): Card-based Open Offers marketplace (`shmnoffer` / KTSMOFFER1)
 *    with slot KRISTA amounts, live wallet eligibility badges, Quick Publish & Quick Join modals.
 *  - Sub-Tab 1: Live on-chain Shared Masternodes (`v3`) with management actions.
 *  - Sub-Tab 2: Incoming/Outgoing P2P Join Requests (`shmnjoin`) & Saved Local Sessions. */
class SharedMNOffersWidget : public QWidget
{
    Q_OBJECT

public:
    struct EligibleUtxoItem {
        QString txid;
        int vout{0};
        qint64 amountSat{0};
        int confs{0};
        QString address;
    };

    explicit SharedMNOffersWidget(WalletModel* walletModel = nullptr, QWidget* parent = nullptr);
    ~SharedMNOffersWidget() override;

    void setWalletModel(WalletModel* model);
    void refreshAll();
    void applyModernTheme(bool isLight);

    // Deterministic data-population & inspection APIs (also used in Qt unit tests)
    void populateActiveSharedMNsFromJson(const UniValue& protxListJson);
    void populateOffersFromJson(const UniValue& offersJson);
    void populateJoinRequestsFromJson(const UniValue& joinsJson);
    void reloadLocalDrafts();

    int activeSharedRowCount() const;
    int openOffersRowCount() const;
    int incomingJoinRequestsCount() const;
    int outgoingJoinRequestsCount() const;
    int currentSubTabIndex() const;
    void setCurrentSubTab(int index);

    bool offerRowHasStallWarning(int row) const;
    QString offerRowContactDisplayText(int row) const;
    bool offerRowContactIsPlainText(int row) const;
    bool joinRequestContactIsPlainText(int row, bool incoming) const;
    bool acceptJoinRequestForTesting(const QString& joinId, QString* sessionIdOut = nullptr);

Q_SIGNALS:
    void requestCreateSharedMN();
    void requestResumeSession(const QString& sessionId);
    void requestJoinOffer(const UniValue& offerJson, const QString& offerPackage);
    void requestManageActiveSharedMN(const QString& proTxHash,
                                     const QString& colTxid,
                                     int colVout,
                                     int targetStageInt);
    void countsUpdated(int activeSharedCount, int openOffersCount);
    void incomingRequestsCountUpdated(int incomingCount);

private Q_SLOTS:
    void onPasteImportClicked();
    void onImportFileClicked();
    void onQuickPublishOfferClicked();
    void onApplyFilters();

private:
    void buildUi();
    void renderFilteredOffers();
    void renderJoinRequests();
    void updateSubTabBadges();
    void updateWalletEligibilityPill();
    void setStatusMessage(const QString& msg, bool isError = false);
    void importPackageText(const QString& packageText);
    void openQuickJoinDialog(const UniValue& offer);
    void cancelOwnedOffer(const QString& offerId);
    bool acceptJoinRequest(const UniValue& joinObj, bool emitResume, QString* sessionIdOut = nullptr);
    qint64 resolveActiveCollateralSat() const;
    qint64 minCoOwnerSlotAmountSat(const UniValue& offer) const;
    qint64 largestEligibleUtxoSat() const;
    QVector<EligibleUtxoItem> filterUtxosForAmount(qint64 minSat) const;

    WalletModel* m_walletModel{nullptr};
    SharedMNController* m_controller{nullptr};
    QTimer* m_refreshDebounceTimer{nullptr};
    boost::signals2::scoped_connection m_offerSignalConn;

    UniValue m_cachedOffersJson{UniValue::VARR};
    UniValue m_cachedJoinsJson{UniValue::VARR};
    QVector<EligibleUtxoItem> m_eligibleUtxos;
    QVector<QFrame*> m_renderedOfferCards;
    QVector<bool> m_renderedOfferStallWarnings;
    QVector<QLabel*> m_renderedOfferContactLabels;

    int m_lastActiveSharedCount{0};
    int m_lastOpenOffersCount{0};
    int m_lastIncomingJoinsCount{0};
    int m_lastOutgoingJoinsCount{0};
    int m_lastLocalDraftsCount{0};

    QFrame* m_rootContainer{nullptr};
    QLabel* m_lblStatusBanner{nullptr};

    // Header sub-tabs & primary actions
    QPushButton* m_btnTabOffers{nullptr};
    QPushButton* m_btnTabActive{nullptr};
    QPushButton* m_btnTabSessions{nullptr};
    QPushButton* m_btnQuickPublish{nullptr};
    QPushButton* m_btnOpenWizard{nullptr};
    QPushButton* m_btnPasteImport{nullptr};
    QPushButton* m_btnImportFile{nullptr};
    QPushButton* m_btnRefresh{nullptr};
    QStackedWidget* m_subStack{nullptr};

    // Sub-tab 0: Open Offers Marketplace (Cards)
    QLabel* m_lblWalletEligPill{nullptr};
    QLineEdit* m_editSearch{nullptr};
    QSpinBox* m_spinMinOpenSlots{nullptr};
    QSpinBox* m_spinMaxCsvDays{nullptr};
    QSpinBox* m_spinMaxSharePct{nullptr};
    QCheckBox* m_chkOnlyEligible{nullptr};
    QVBoxLayout* m_offersCardsLayout{nullptr};
    QWidget* m_offersCardsHost{nullptr};
    QFrame* m_offersEmptyState{nullptr};

    // Sub-tab 1: Active on-chain shared MNs
    QTableWidget* m_tblActiveShared{nullptr};
    QFrame* m_activeEmptyState{nullptr};

    // Sub-tab 2: Incoming/Outgoing join requests + local saved sessions
    QFrame* m_incomingCard{nullptr};
    QTableWidget* m_tblIncomingJoins{nullptr};
    QFrame* m_outgoingCard{nullptr};
    QTableWidget* m_tblOutgoingJoins{nullptr};
    QFrame* m_draftsCard{nullptr};
    QTableWidget* m_tblLocalDrafts{nullptr};
    QFrame* m_sessionsEmptyState{nullptr};
};

#endif // KRISTATECH_QT_SHAREDMNOFFERSWIDGET_H
