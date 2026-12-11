#include "GripperService.h"

#include <QMetaObject>
#include <QThread>

#include "GripperWorker.h"

GripperService::GripperService(QObject* parent) : QObject(parent)
{
    thread_ = new QThread(this);
    worker_ = new GripperWorker;
    worker_->moveToThread(thread_);

    connect(thread_, &QThread::finished, worker_.data(), &QObject::deleteLater);

    connect(worker_.data(), &GripperWorker::opened, this,
            [this](bool ok, const QString& message, int pulsesPerRev) {
                portOpen_ = ok;
                emit opened(ok, message, pulsesPerRev);
            });
    connect(worker_.data(), &GripperWorker::closed, this, [this]() {
        portOpen_ = false;
        emit closed();
    });
    connect(worker_.data(), &GripperWorker::statusUpdated, this,
            &GripperService::statusUpdated);
    connect(worker_.data(), &GripperWorker::actionFinished, this,
            &GripperService::actionFinished);
    connect(worker_.data(), &GripperWorker::errorOccurred, this,
            &GripperService::errorOccurred);

    thread_->start();
}

GripperService::~GripperService()
{
    if (thread_ != nullptr && thread_->isRunning()) {
        if (!worker_.isNull()) {
            // 阻塞关闭串口，确保退出前串口被释放。
            QMetaObject::invokeMethod(worker_.data(), "closePort",
                                      Qt::BlockingQueuedConnection);
        }
        thread_->quit();
        thread_->wait(3000);
    }
}

void GripperService::openPort(const QString& port, int gripSlaveId, int rotateSlaveId)
{
    if (worker_.isNull()) {
        emit opened(false, QStringLiteral("夹爪工作线程不可用"), 0);
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "openPort", Qt::QueuedConnection,
                              Q_ARG(QString, port), Q_ARG(int, gripSlaveId),
                              Q_ARG(int, rotateSlaveId));
}

void GripperService::closePort()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "closePort", Qt::QueuedConnection);
}

void GripperService::grip()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "grip", Qt::QueuedConnection);
}

void GripperService::release()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "release", Qt::QueuedConnection);
}

void GripperService::rotateAbsolute(double degrees)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "rotateAbsolute", Qt::QueuedConnection,
                              Q_ARG(double, degrees));
}

void GripperService::rotateRelative(double degrees)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "rotateRelative", Qt::QueuedConnection,
                              Q_ARG(double, degrees));
}

void GripperService::stop()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "stop", Qt::QueuedConnection);
}

void GripperService::clearFault()
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "clearFault", Qt::QueuedConnection);
}

void GripperService::setRotationSpeed(int revolutionsPerSecond)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "setRotationSpeed", Qt::QueuedConnection,
                              Q_ARG(int, revolutionsPerSecond));
}

void GripperService::setGripSpeed(int mmPerSecond)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "setGripSpeed", Qt::QueuedConnection,
                              Q_ARG(int, mmPerSecond));
}
