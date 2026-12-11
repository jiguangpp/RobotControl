#include "PipetteService.h"

#include <QMetaObject>
#include <QThread>

#include "PipetteWorker.h"

PipetteService::PipetteService(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PipetteStatus>("PipetteStatus");

    thread_ = new QThread(this);
    worker_ = new PipetteWorker;
    worker_->moveToThread(thread_);

    connect(thread_, &QThread::finished, worker_.data(), &QObject::deleteLater);

    connect(worker_.data(), &PipetteWorker::opened, this,
            [this](bool ok, const QString& message, quint16 deviceType, quint16 version) {
                portOpen_ = ok;
                emit opened(ok, message, deviceType, version);
            });
    connect(worker_.data(), &PipetteWorker::closed, this, [this]() {
        portOpen_ = false;
        emit closed();
    });
    connect(worker_.data(), &PipetteWorker::statusUpdated, this,
            &PipetteService::statusUpdated);
    connect(worker_.data(), &PipetteWorker::actionFinished, this,
            &PipetteService::actionFinished);
    connect(worker_.data(), &PipetteWorker::errorOccurred, this,
            &PipetteService::errorOccurred);

    thread_->start();
}

PipetteService::~PipetteService()
{
    if (thread_ != nullptr && thread_->isRunning()) {
        if (!worker_.isNull()) {
            QMetaObject::invokeMethod(worker_.data(), "closePort", Qt::BlockingQueuedConnection);
        }
        thread_->quit();
        thread_->wait(3000);
    }
}

void PipetteService::openPort(const QString& port, int slaveId)
{
    if (worker_.isNull()) {
        emit opened(false, QStringLiteral("移液枪工作线程不可用"), 0, 0);
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "openPort", Qt::QueuedConnection,
                              Q_ARG(QString, port), Q_ARG(int, slaveId));
}

void PipetteService::closePort()
{
    if (worker_.isNull()) {
        return;
    }
    portOpen_ = false;
    QMetaObject::invokeMethod(worker_.data(), "closePort", Qt::QueuedConnection);
}

void PipetteService::moveZAbsolute(double positionMm, double speedMmPerSec)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "moveZAbsolute", Qt::QueuedConnection,
                              Q_ARG(double, positionMm), Q_ARG(double, speedMmPerSec));
}

void PipetteService::moveZRelative(double deltaMm, double speedMmPerSec)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "moveZRelative", Qt::QueuedConnection,
                              Q_ARG(double, deltaMm), Q_ARG(double, speedMmPerSec));
}

void PipetteService::resetZ()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "resetZ", Qt::QueuedConnection);
}

void PipetteService::aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "aspirate", Qt::QueuedConnection,
                              Q_ARG(double, volumeUl), Q_ARG(double, speedUlPerSec),
                              Q_ARG(double, preVolumeUl));
}

void PipetteService::dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl,
                              double returnSpeedUlPerSec)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "dispense", Qt::QueuedConnection,
                              Q_ARG(double, volumeUl), Q_ARG(double, speedUlPerSec),
                              Q_ARG(double, returnVolumeUl),
                              Q_ARG(double, returnSpeedUlPerSec));
}

void PipetteService::ejectTip()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "ejectTip", Qt::QueuedConnection);
}

void PipetteService::home()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "home", Qt::QueuedConnection);
}

void PipetteService::stop()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "stop", Qt::QueuedConnection);
}
