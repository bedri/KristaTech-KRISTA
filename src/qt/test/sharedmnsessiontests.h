// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_QT_TEST_SHAREDMNSESSIONTESTS_H
#define KRISTATECH_QT_TEST_SHAREDMNSESSIONTESTS_H

#include <QObject>
#include <QTest>

class SharedMNSessionTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void packageCodecAndValidationTests();
    void secretInjectionRejectionTests();
    void mergeAndReplayProtectionTests();
    void sessionStorePersistenceTests();
    void psbtAuditSafetyTests();
    void wizardSteps0to2GateAndThemeTests();
    void wizardSteps3to4AndCloseGuardTests();
    void sharedOffersUiAndMasterNodesScopeTests();
    void nestedOpaqueDialogOverlayTests();
    void savedSessionFirstOptionSelectAndDeleteTests();
    void csvTimeBasedCalculationTests();
    void draftSigningVerificationTests();
};

#endif // KRISTATECH_QT_TEST_SHAREDMNSESSIONTESTS_H
