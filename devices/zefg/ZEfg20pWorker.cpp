#include "ZEfg20pWorker.h"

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

ZEfg20pWorker::ZEfg20pWorker(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<ZEfg20pStatus>("ZEfg20pStatus");

    timer_ = new QTimer(this);
    timer_->setInterval(kPollIntervalMs);
    connect(timer_, &QTimer::timeout, this, &ZEfg20pWorker::onPoll);
}

ZEfg20pWorker::~ZEfg20pWorker()
{
    closePort();
}

void ZEfg20pWorker::openPort(const QString& port, int slaveId)
{
    closePort();

    ZEfg20p::Config config;
    config.port = port.toStdString();
    config.slaveId = slaveId;

    auto device = std::make_unique<ZEfg20p>(config);
    std::string error;
    if (!device->openPort(&error)) {
        emit opened(false, toQString(error));
        return;
    }

    // 读一次状态做连通性检查，避免串口打开成功但设备无响应。
    ZEfg20pStatus status;
    if (!device->readStatus(&status, &error)) {
        device->closePort();
        emit opened(false, toQString(error));
        return;
    }

    device_ = std::move(device);
    pollFailReported_ = false;
    timer_->start();

    emit opened(true, QStringLiteral("串口已打开，ID %1").arg(slaveId));
    onPoll();
}

void ZEfg20pWorker::closePort()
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

bool ZEfg20pWorker::ensureOpen(const QString& action)
{
    if (device_) {
        return true;
    }
    emit actionFinished(action, false, QStringLiteral("串口未打开"));
    return false;
}

// ---------------------------------------------------------------------------
//  控制
// ---------------------------------------------------------------------------
void ZEfg20pWorker::initialize()
{
    const QString action = QStringLiteral("初始化(校准)");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->initialize(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void ZEfg20pWorker::grasp(double positionMm)
{
    const QString action = QStringLiteral("夹取到 %1 mm").arg(positionMm, 0, 'f', 2);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->grasp(positionMm, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void ZEfg20pWorker::release()
{
    const QString action = QStringLiteral("释放(张开)");
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->release(&error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("命令已发送") : toQString(error));
    onPoll();
}

void ZEfg20pWorker::setSpeed(double mmPerSec)
{
    const QString action = QStringLiteral("设置夹持速度 %1 mm/s").arg(mmPerSec, 0, 'f', 1);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->setSpeed(mmPerSec, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("已生效") : toQString(error));
}

void ZEfg20pWorker::setCurrent(double ampere)
{
    const QString action = QStringLiteral("设置夹持电流 %1 A").arg(ampere, 0, 'f', 2);
    if (!ensureOpen(action)) {
        return;
    }

    std::string error;
    const bool ok = device_->setCurrent(ampere, &error);
    emit actionFinished(action, ok,
                        ok ? QStringLiteral("已生效") : toQString(error));
}

// ---------------------------------------------------------------------------
//  状态轮询
// ---------------------------------------------------------------------------
void ZEfg20pWorker::onPoll()
{
    if (!device_) {
        return;
    }

    ZEfg20pStatus status;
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
