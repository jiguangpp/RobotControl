#include "GripperWorker.h"

#include <QTimer>

#include <string>
#include <utility>

namespace {

constexpr int kPollIntervalMs = 300;  // 状态轮询周期：3 次/秒
constexpr int kDefaultPulsesPerRev = 8000;

QString toQString(const std::string& text)
{
    return QString::fromStdString(text);
}

}  // namespace

GripperWorker::GripperWorker(QObject* parent) : QObject(parent)
{
    timer_ = new QTimer(this);
    timer_->setInterval(kPollIntervalMs);
    connect(timer_, &QTimer::timeout, this, &GripperWorker::onPoll);
}

GripperWorker::~GripperWorker()
{
    closePort();
}

void GripperWorker::openPort(const QString& port, int gripSlaveId, int rotateSlaveId)
{
    closePort();

    RotaryGripper::Config config;
    config.port = port.toStdString();
    config.gripSlaveId = gripSlaveId;
    config.rotateSlaveId = rotateSlaveId;

    auto device = std::make_unique<RotaryGripper>(config);
    std::string error;
    if (!device->openPort(&error)) {
        emit opened(false, toQString(error), 0);
        return;
    }

    device_ = std::move(device);

    // 一圈脉冲数只读一次；读失败按 8000 处理，不影响后续使用。
    int pulsesPerRev = device_->pulsesPerRev(&error);
    if (pulsesPerRev <= 0) {
        pulsesPerRev = kDefaultPulsesPerRev;
    }
    pulsesPerRev_ = pulsesPerRev;
    pollFailReported_ = false;

    timer_->start();
    emit opened(true, QStringLiteral("串口已打开"), pulsesPerRev);
    onPoll();
}

void GripperWorker::closePort()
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

// ---------------------------------------------------------------------------
//  夹持板
// ---------------------------------------------------------------------------
void GripperWorker::grip()
{
    const QString action = QStringLiteral("夹取");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->grip(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void GripperWorker::release()
{
    const QString action = QStringLiteral("张开");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->release(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void GripperWorker::setGripSpeed(int mmPerSecond)
{
    const QString action = QStringLiteral("设置夹持速度");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->setGripSpeed(mmPerSecond, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("已设置为 %1 毫米/秒").arg(mmPerSecond)
                           : toQString(error));
}

// ---------------------------------------------------------------------------
//  旋转板
// ---------------------------------------------------------------------------
void GripperWorker::rotateAbsolute(double degrees)
{
    const QString action = QStringLiteral("旋转到 %1°").arg(degrees, 0, 'f', 2);
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->rotateTo(degrees, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void GripperWorker::rotateRelative(double degrees)
{
    const QString action = QStringLiteral("相对旋转 %1°").arg(degrees, 0, 'f', 2);
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->rotateBy(degrees, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void GripperWorker::setRotationSpeed(int revolutionsPerSecond)
{
    const QString action = QStringLiteral("设置旋转速度");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->setRotationSpeed(revolutionsPerSecond, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("已设置为 %1 圈/秒").arg(revolutionsPerSecond)
                           : toQString(error));
}

// ---------------------------------------------------------------------------
//  通用
// ---------------------------------------------------------------------------
void GripperWorker::stop()
{
    const QString action = QStringLiteral("停止");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->stop(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void GripperWorker::clearFault()
{
    const QString action = QStringLiteral("清除故障");
    if (!device_) {
        emit actionFinished(action, false, QStringLiteral("串口未打开"));
        return;
    }

    std::string error;
    const bool ok = device_->clearFault(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

// ---------------------------------------------------------------------------
//  状态轮询
// ---------------------------------------------------------------------------
void GripperWorker::onPoll()
{
    if (!device_) {
        return;
    }

    RotaryGripper::Status gripStatus;
    RotaryGripper::Status rotateStatus;
    std::string gripError;
    std::string rotateError;

    const bool gripOk = device_->readStatus(device_->gripSlaveId(), &gripStatus, &gripError);
    const bool rotateOk =
        device_->readStatus(device_->rotateSlaveId(), &rotateStatus, &rotateError);

    // 两块板都读不到时才在日志里报一次，避免每 300ms 刷屏。
    if (!gripOk && !rotateOk) {
        if (!pollFailReported_) {
            pollFailReported_ = true;
            emit errorOccurred(QStringLiteral("读取状态失败：%1").arg(toQString(gripError)));
        }
    } else {
        pollFailReported_ = false;
    }

    emit statusUpdated(gripOk, gripStatus.gripperState, gripStatus.errorCode, rotateOk,
                       rotateStatus.gripperState, rotateStatus.errorCode,
                       rotateStatus.targetPosition, rotateStatus.actualPosition,
                       rotateStatus.axisRunning != 0, rotateStatus.motorEnabled != 0,
                       pulsesPerRev_);
}
