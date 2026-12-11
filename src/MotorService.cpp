#include "MotorService.h"

#include <QMetaObject>
#include <QThread>

#include "EcatWorker.h"

MotorService::MotorService(QObject* parent) : QObject(parent)
{
    thread_ = new QThread(this);
    worker_ = new EcatWorker;
    worker_->moveToThread(thread_);

    connect(thread_, &QThread::finished, worker_.data(), &QObject::deleteLater);

    connect(worker_.data(), &EcatWorker::opened, this, [this](bool ok, const QString& message) {
        busOpen_ = ok;
        emit opened(ok, message);
    });
    connect(worker_.data(), &EcatWorker::axisPresentChanged, this,
            &MotorService::axisPresentChanged);
    connect(worker_.data(), &EcatWorker::enabledChanged, this, &MotorService::enabledChanged);
    connect(worker_.data(), &EcatWorker::statusUpdated, this, &MotorService::statusUpdated);
    connect(worker_.data(), &EcatWorker::motionFinished, this, &MotorService::motionFinished);
    connect(worker_.data(), &EcatWorker::errorOccurred, this, &MotorService::errorOccurred);

    thread_->start();
}

MotorService::~MotorService()
{
    if (thread_ != nullptr && thread_->isRunning()) {
        if (!worker_.isNull()) {
            // 阻塞关闭总线，确保退出前驱动器被去使能
            QMetaObject::invokeMethod(worker_.data(), "close", Qt::BlockingQueuedConnection);
        }
        thread_->quit();
        thread_->wait(3000);
    }
}

void MotorService::openBus(const QString& ifname, int pulsesPerRev)
{
    if (worker_.isNull()) {
        emit opened(false, QStringLiteral("电机工作线程不可用"));
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "open", Qt::QueuedConnection,
                              Q_ARG(QString, ifname), Q_ARG(int, pulsesPerRev),
                              Q_ARG(double, 0.0));
}

void MotorService::closeBus()
{
    if (worker_.isNull()) {
        return;
    }
    busOpen_ = false;
    QMetaObject::invokeMethod(worker_.data(), "close", Qt::QueuedConnection);
    emit closed();
}

void MotorService::enable(int axis)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "enable", Qt::QueuedConnection, Q_ARG(int, axis));
}

void MotorService::disable(int axis)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "disable", Qt::QueuedConnection, Q_ARG(int, axis));
}

void MotorService::reset(int axis)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "reset", Qt::QueuedConnection, Q_ARG(int, axis));
}

void MotorService::stop(int axis)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "stop", Qt::QueuedConnection, Q_ARG(int, axis));
}

void MotorService::moveRelative(int axis, int pulses)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "moveRelativePulses", Qt::QueuedConnection,
                              Q_ARG(int, axis), Q_ARG(int, pulses));
}

void MotorService::moveRelativeAtSpeed(int axis, int pulses, int pulsesPerSecond)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "moveRelativePulsesAtSpeed", Qt::QueuedConnection,
                              Q_ARG(int, axis), Q_ARG(int, pulses),
                              Q_ARG(int, pulsesPerSecond));
}

void MotorService::moveAbsolute(int axis, int pulses)
{
    if (worker_.isNull()) {
        return;
    }
    QMetaObject::invokeMethod(worker_.data(), "moveAbsolutePulses", Qt::QueuedConnection,
                              Q_ARG(int, axis), Q_ARG(int, pulses));
}
