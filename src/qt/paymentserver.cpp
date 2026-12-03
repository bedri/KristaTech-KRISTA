// Copyright (c) 2011-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "paymentserver.h"

#include "guiutil.h"
#include "optionsmodel.h"

#include "base58.h"
#include "chainparams.h"
#include "guiinterface.h"
#include "util.h"

#include <cstdlib>

#include <QByteArray>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFileOpenEvent>
#include <QHash>
#include <QList>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QUrl>
#include <QUrlQuery>


const int BITCOIN_IPC_CONNECT_TIMEOUT = 1000; // milliseconds
const QString BITCOIN_IPC_PREFIX("kristatech:");
// Max IPC URI message size in bytes (DoS protection)
static const qint64 IPC_MAX_URI_SIZE = 50000;

//
// Create a name that is unique for:
//  testnet / non-testnet
//  data directory
//
static QString ipcServerName()
{
    QString name("KristaTechQt");

    // Append a simple hash of the datadir
    // Note that GetDataDir(true) returns a different path
    // for -testnet versus main net
    QString ddir(QString::fromStdString(GetDataDir(true).string()));
    name.append(QString::number(qHash(ddir)));

    return name;
}

//
// We store payment URIs received before
// the main GUI window is up and ready to ask the user
// to send payment.
//
static QList<QString> savedPaymentRequests;

//
// Sending to the server is done synchronously, at startup.
// If the server isn't already running, startup continues,
// and the items in savedPaymentRequests will be handled
// when uiReady() is called.
//
// Warning: ipcSendCommandLine() is called early in init,
// so don't use "emit message()", but "QMessageBox::"!
//
void PaymentServer::ipcParseCommandLine(int argc, char* argv[])
{
    for (int i = 1; i < argc; i++) {
        QString arg(argv[i]);
        if (arg.startsWith("-"))
            continue;

        if (arg.startsWith(BITCOIN_IPC_PREFIX, Qt::CaseInsensitive)) // kristatech: URI
        {
            savedPaymentRequests.append(arg);

            SendCoinsRecipient r;
            if (GUIUtil::parseBitcoinURI(arg, &r) && !r.address.isEmpty()) {
                if (IsValidDestinationString(r.address.toStdString(), Params(CBaseChainParams::MAIN))) {
                    SelectParams(CBaseChainParams::MAIN);
                } else if (IsValidDestinationString(r.address.toStdString(), Params(CBaseChainParams::TESTNET))) {
                    SelectParams(CBaseChainParams::TESTNET);
                }
            }
        }
    }
}

//
// Sending to the server is done synchronously, at startup.
// If the server isn't already running, startup continues,
// and the items in savedPaymentRequests will be handled
// when uiReady() is called.
//
bool PaymentServer::ipcSendCommandLine()
{
    bool fResult = false;
    for (const QString& r : savedPaymentRequests) {
        QLocalSocket* socket = new QLocalSocket();
        socket->connectToServer(ipcServerName(), QIODevice::WriteOnly);
        if (!socket->waitForConnected(BITCOIN_IPC_CONNECT_TIMEOUT)) {
            delete socket;
            socket = NULL;
            return false;
        }

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_0);
        out << r;
        out.device()->seek(0);

        socket->write(block);
        socket->flush();
        socket->waitForBytesWritten(BITCOIN_IPC_CONNECT_TIMEOUT);
        socket->disconnectFromServer();

        delete socket;
        socket = NULL;
        fResult = true;
    }

    return fResult;
}

PaymentServer::PaymentServer(QObject* parent, bool startLocalServer) : QObject(parent),
                                                                       saveURIs(true),
                                                                       uriServer(0),
                                                                       optionsModel(0)
{
    // Install global event filter to catch QFileOpenEvents
    // on Mac: sent when you click kristatech: links
    if (parent)
        parent->installEventFilter(this);

    QString name = ipcServerName();

    // Clean up old socket leftover from a crash:
    QLocalServer::removeServer(name);

    if (startLocalServer) {
        uriServer = new QLocalServer(this);
        uriServer->setSocketOptions(QLocalServer::UserAccessOption);

        if (!uriServer->listen(name)) {
            // constructor is called early in init, so don't use "emit message()" here
            QMessageBox::critical(0, tr("Payment request error"),
                tr("Cannot start kristatech: click-to-pay handler"));
        } else {
            connect(uriServer, &QLocalServer::newConnection, this, &PaymentServer::handleURIConnection);
        }
    }
}

PaymentServer::~PaymentServer()
{
}

//
// OSX-specific way of handling kristatech: URIs
//
bool PaymentServer::eventFilter(QObject* object, QEvent* event)
{
    // clicking on kristatech: URIs creates FileOpen events on the Mac
    if (event->type() == QEvent::FileOpen) {
        QFileOpenEvent* fileEvent = static_cast<QFileOpenEvent*>(event);
        if (!fileEvent->file().isEmpty())
            handleURIOrFile(fileEvent->file());
        else if (!fileEvent->url().isEmpty())
            handleURIOrFile(fileEvent->url().toString());

        return true;
    }

    return QObject::eventFilter(object, event);
}

void PaymentServer::uiReady()
{
    saveURIs = false;
    for (const QString& s : savedPaymentRequests) {
        handleURIOrFile(s);
    }
    savedPaymentRequests.clear();
}

void PaymentServer::handleURIOrFile(const QString& s)
{
    if (saveURIs) {
        savedPaymentRequests.append(s);
        return;
    }

    if (s.startsWith(BITCOIN_IPC_PREFIX, Qt::CaseInsensitive)) // kristatech: URI
    {
        QUrlQuery uri((QUrl(s)));
        if (uri.hasQueryItem("r")) // BIP70 payment request URI
        {
            Q_EMIT message(tr("URI handling"),
                tr("Payment request URIs (BIP70) are no longer supported."),
                CClientUIInterface::ICON_WARNING);
            return;
        }

        SendCoinsRecipient recipient;
        if (GUIUtil::parseBitcoinURI(s, &recipient)) {
            if (!IsValidDestinationString(recipient.address.toStdString(), Params())) {
                Q_EMIT message(tr("URI handling"), tr("Invalid payment address %1").arg(recipient.address),
                    CClientUIInterface::MSG_ERROR);
            } else {
                Q_EMIT receivedPaymentRequest(recipient);
            }
        } else {
            Q_EMIT message(tr("URI handling"),
                tr("URI cannot be parsed! This can be caused by an invalid KRISTA address or malformed URI parameters."),
                CClientUIInterface::ICON_WARNING);
        }
    }
}

void PaymentServer::handleURIConnection()
{
    QLocalSocket* clientConnection = uriServer->nextPendingConnection();
    if (!clientConnection) {
        return;
    }
    connect(clientConnection, &QLocalSocket::disconnected, clientConnection, &QLocalSocket::deleteLater);

    QElapsedTimer timer;
    timer.start();
    auto waitMore = [&]() -> bool {
        const int remaining = BITCOIN_IPC_CONNECT_TIMEOUT - static_cast<int>(timer.elapsed());
        if (remaining <= 0 || clientConnection->state() != QLocalSocket::ConnectedState) {
            return false;
        }
        return clientConnection->waitForReadyRead(remaining);
    };

    while (clientConnection->bytesAvailable() < static_cast<qint64>(sizeof(quint32))) {
        if (!waitMore()) {
            clientConnection->disconnectFromServer();
            return;
        }
    }

    quint32 msgByteLen = 0;
    {
        QByteArray lenBytes = clientConnection->peek(static_cast<qint64>(sizeof(quint32)));
        if (lenBytes.size() < static_cast<int>(sizeof(quint32))) {
            clientConnection->disconnectFromServer();
            return;
        }
        QDataStream lenStream(&lenBytes, QIODevice::ReadOnly);
        lenStream.setVersion(QDataStream::Qt_4_0);
        lenStream >> msgByteLen;
    }
    if (msgByteLen == 0 || msgByteLen == 0xFFFFFFFFU || msgByteLen > static_cast<quint32>(IPC_MAX_URI_SIZE)) {
        clientConnection->disconnectFromServer();
        return;
    }
    while (clientConnection->bytesAvailable() < static_cast<qint64>(sizeof(quint32) + msgByteLen)) {
        if (!waitMore()) {
            clientConnection->disconnectFromServer();
            return;
        }
    }

    QDataStream in(clientConnection);
    in.setVersion(QDataStream::Qt_4_0);
    QString msg;
    in >> msg;
    clientConnection->disconnectFromServer();
    if (in.status() != QDataStream::Ok || msg.isEmpty()) {
        return;
    }

    handleURIOrFile(msg);
}

void PaymentServer::setOptionsModel(OptionsModel* optionsModel)
{
    this->optionsModel = optionsModel;
}
