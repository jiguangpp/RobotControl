#include "ZEfg20pService.h"

#include <QMetaObject>
#include <QThread>

#include "ZEfg20pWorker.h"

ZEfg20pService::ZEfg20pService(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<ZEfg20pStatus>("ZEfg20pStatus");

    thread_ = new QThread(this);
    worker_ = new ZEfg20pWorker;
    worker_->moveToThread(thread_);

    connect(thread_, &QThread::finished, worker_.data(), &QObject::deleteLater);

    connect(worker_.data(), &ZEfg20pWorker::opened, this,
            [this](bool ok, const QString& message) {
                portOpen_ = ok;
                emit opened(ok, message);
            });
    connect(worker_.data(), &ZEfg20pWorker::closed, this, [this]() {
        portOpen_ = false;
        emit closed();
    });
    connect(worker_.data(), &ZEfg20pWorker::statusUpdated, this,
            &ZEfg20pService::statusUpdated);
    connect(worker_.data(), &ZEfg20pWorker::actionFinished, this,
            &ZEfg20pService::actionFinished);
    connect(worker_.data(), &ZEfg20pWorker::errorOccurred, this,
            &ZEfg20pService::errorOccurred);

    thread_->start();
}

ZEfg20pService::~ZEfg20pService()
{
    if (thread_ != nullptr && thread_->isRunning()) {
        if (!worker_.isNull()) {
            QMetaObject::invokeMethod(worker_.data(), "closePort", Qt::BlockingQueuedConnection);
        }
        thread_->quit();
        thread_->wait(3000);
    }
}

void ZEfg20pService::openPort(const QString& port, int slaveId)
{
    if (worker_.isNull()) {
        emit opened(false, QStringLiteral("夹爪工作线程不可用"));
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "openPort", Qt::QueuedConnection,
                              Q_ARG(QString, port), Q_ARG(int, slaveId));
}

void ZEfg20pService::closePort()
{
    if (worker_.isNull()) {
        return;
    }
    portOpen_ = false;
    QMetaObject::invokeMethod(worker_.data(), "closePort", Qt::QueuedConnection);
}

void ZEfg20pService::initialize()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "initialize", Qt::QueuedConnection);
}

void ZEfg20pService::grasp(double positionMm)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "grasp", Qt::QueuedConnection,
                              Q_ARG(double, positionMm));
}

void ZEfg20pService::release()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "release", Qt::QueuedConnection);
}

void ZEfg20pService::setSpeed(double mmPerSec)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "setSpeed", Qt::QueuedConnection,
                              Q_ARG(double, mmPerSec));
}

void ZEfg20pService::setCurrent(double ampere)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "setCurrent", Qt::QueuedConnection,
                              Q_ARG(double, ampere));
}
