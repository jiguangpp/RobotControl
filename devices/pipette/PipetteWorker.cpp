#include "PipetteWorker.h"

#include <QTimer>

#include <string>
#include <utility>

namespace {

constexpr int kPollIntervalMs = 250;  // 状态轮询周期：4 次/秒

QString toQString(const std::string& text)
{
    return QString::fromStdString(text);
}

}  // namespace

PipetteWorker::PipetteWorker(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PipetteStatus>("PipetteStatus");

    timer_ = new QTimer(this);
    timer_->setInterval(kPollIntervalMs);
    connect(timer_, &QTimer::timeout, this, &PipetteWorker::onPoll);
}

PipetteWorker::~PipetteWorker()
{
    closePort();
}

void PipetteWorker::openPort(const QString& port, int slaveId)
{
    closePort();

    Pipette::Config config;
    config.port = port.toStdString();
    config.slaveId = slaveId;

    auto device = std::make_unique<Pipette>(config);
    std::string error;
    if (!device->openPort(&error)) {
        emit opened(false, toQString(error), 0, 0);
        return;
    }

    // 用“读设备类型/版本”做一次连通性检查，避免串口打开成功但设备无响应。
    Pipette::DeviceInfo info;
    if (!device->readDeviceInfo(&info, &error)) {
        device->closePort();
        emit opened(false, toQString(error), 0, 0);
        return;
    }

    device_ = std::move(device);
    pollFailReported_ = false;
    timer_->start();

    emit opened(true, QStringLiteral("串口已打开"), info.deviceType, info.version);
    onPoll();
}

void PipetteWorker::closePort()
{
    if (timer_ != nullptr) {
        timer_->stop();
    }

    const bool wasOpen = device_ != nullptr;
    device_.reset();
    if (wasOpen) {
        emit closed();
    }
}

bool PipetteWorker::ensureOpen(const QString& action)
{
    if (device_) {
        return true;
    }
    emit actionFinished(action, false, QStringLiteral("串口未打开"));
    return false;
}

// ---------------------------------------------------------------------------
//  Z 轴
// ---------------------------------------------------------------------------
void PipetteWorker::moveZAbsolute(double positionMm, double speedMmPerSec)
{
    const QString action = QStringLiteral("Z 轴移动到 %1 mm").arg(positionMm, 0, 'f', 1);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->moveZAbsolute(positionMm, speedMmPerSec, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void PipetteWorker::moveZRelative(double deltaMm, double speedMmPerSec)
{
    const QString action = QStringLiteral("Z 轴相对移动 %1 mm").arg(deltaMm, 0, 'f', 1);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->moveZRelative(deltaMm, speedMmPerSec, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void PipetteWorker::resetZ()
{
    const QString action = QStringLiteral("Z 轴复位");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->resetZ(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

// ---------------------------------------------------------------------------
//  移液
// ---------------------------------------------------------------------------
void PipetteWorker::aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl)
{
    const QString action = QStringLiteral("吸液 %1 uL").arg(volumeUl, 0, 'f', 1);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->aspirate(volumeUl, speedUlPerSec, preVolumeUl, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void PipetteWorker::dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl,
                             double returnSpeedUlPerSec)
{
    const QString action = QStringLiteral("吐液 %1 uL").arg(volumeUl, 0, 'f', 1);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->dispense(volumeUl, speedUlPerSec, returnVolumeUl,
                                      returnSpeedUlPerSec, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void PipetteWorker::ejectTip()
{
    const QString action = QStringLiteral("退 Tip 头");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->ejectTip(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

// ---------------------------------------------------------------------------
//  通用
// ---------------------------------------------------------------------------
void PipetteWorker::home()
{
    const QString action = QStringLiteral("归位");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->home(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void PipetteWorker::stop()
{
    const QString action = QStringLiteral("停止");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->stop(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

// ---------------------------------------------------------------------------
//  状态轮询
// ---------------------------------------------------------------------------
void PipetteWorker::onPoll()
{
    if (!device_) {
        return;
    }

    PipetteStatus status;
    std::string error;
    if (device_->readStatus(&status, &error)) {
        pollFailReported_ = false;
        emit statusUpdated(status);
        return;
    }

    // 读失败只上报一次，避免每 250ms 刷屏。
    if (!pollFailReported_) {
        pollFailReported_ = true;
        emit errorOccurred(QStringLiteral("读取状态失败：%1").arg(toQString(error)));
    }
}
