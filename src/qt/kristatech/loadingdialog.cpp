// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/kristatech/loadingdialog.h"
#include "qt/kristatech/forms/ui_loadingdialog.h"
#include <QMovie>

void Worker::process(){
    if (runnable) {
        try {
            runnable->run(type);
        } catch (std::exception &e) {
            QString errorStr = QString::fromStdString(e.what());
            Q_EMIT error(errorStr, type);
        } catch (...) {
            QString errorStr = QString::fromStdString("Unknown error running background task");
            Q_EMIT error(errorStr, type);
        }
    } else {
        Q_EMIT error("Null runnable", type);
    }
    Q_EMIT finished();
};

LoadingDialog::LoadingDialog(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::LoadingDialog)
{
    ui->setupUi(this);

    if (parent) {
        this->setStyleSheet(parent->styleSheet());
    }

    ui->frame->setProperty("cssClass", "container-loading");

    QMovie *movie = new QMovie("://ani-loading-dark", QByteArray(), this);
    ui->labelMovie->setText("");
    ui->labelMovie->setMovie(movie);
    movie->start();

    ui->labelMessage->setProperty("cssClass", "text-loading");
    ui->labelDots->setProperty("cssClass", "text-loading");
}

void LoadingDialog::execute(Runnable *runnable, int type, std::unique_ptr<WalletModel::UnlockContext> pctx)
{
    m_pctx = std::move(pctx);

    loadingTimer = new QTimer(this);
    connect(loadingTimer, &QTimer::timeout, this, &LoadingDialog::loadingTextChange);
    loadingTimer->start(250);

    QThread* thread = new QThread;
    m_workerThread = thread;
    Worker* worker = new Worker(runnable, type);
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &Worker::process);
    connect(worker, &Worker::error, this, [runnable](const QString& err, int errType) {
        if (runnable) {
            runnable->onError(err, errType);
        }
    }, Qt::QueuedConnection);
    connect(worker, &Worker::finished, thread, &QThread::quit);
    connect(worker, &Worker::finished, worker, &Worker::deleteLater);
    connect(thread, &QThread::finished, thread, &QThread::deleteLater);
    connect(worker, &Worker::finished, this, &LoadingDialog::finished, Qt::QueuedConnection);
    thread->start();
}

void LoadingDialog::loadingTextChange(){
    if (loading == 4) {
        loading = 0;
    } else {
        loading++;
    }
    switch (loading) {
        case 1:
            ui->labelDots->setText("");
            break;
        case 2:
            ui->labelDots->setText(".");
            break;
        case 3:
            ui->labelDots->setText("..");
            break;
        case 4:
            ui->labelDots->setText("...");
            break;
    }
}

void LoadingDialog::finished(){
    if (loadingTimer) loadingTimer->stop();
    m_pctx.reset();
    accept();
    deleteLater();
}

LoadingDialog::~LoadingDialog()
{
    if (loadingTimer) loadingTimer->stop();
    if (m_workerThread && m_workerThread->isRunning()) {
        m_workerThread->quit();
        m_workerThread->wait();
    }
    m_pctx.reset();
    delete ui;
}
