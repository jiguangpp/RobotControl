#pragma once

#include <QObject>
#include <QString>

#include <memory>

#include "RotaryGripper.h"

class QTimer;

/**
 * GripperWorker —— 把 RotaryGripper 包装成 Qt 对象，跑在独立线程里。
 *
 * 线程纪律（与 EcatWorker 相同）：
 *   1) 所有槽都必须尽快返回，串口读写都在本线程内完成；
 *   2) UI 线程不要直接碰 device_，一律通过信号槽；
 *   3) 本对象由 GripperService 创建、移动、销毁，只属于一个线程。
 */
class GripperWorker : public QObject {
    Q_OBJECT

public:
    explicit GripperWorker(QObject* parent = nullptr);
    ~GripperWorker() override;

public slots:
    // 打开串口并启动状态轮询（115200 8N1）。
    void openPort(const QString& port, int gripSlaveId, int rotateSlaveId);
    void closePort();

    void grip();
    void release();
    void rotateAbsolute(double degrees);
    void rotateRelative(double degrees);
    void stop();
    void clearFault();
    void setRotationSpeed(int revolutionsPerSecond);
    void setGripSpeed(int mmPerSecond);

signals:
    void opened(bool ok, const QString& message, int pulsesPerRev);
    void closed();

    // gripValid / rotateValid 表示对应从站本次读取是否成功。
    void statusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                       bool rotateValid, quint16 rotateState, quint16 rotateError,
                       qint32 targetPulses, qint32 actualPulses, bool rotating,
                       bool motorEnabled, int pulsesPerRev);

    void actionFinished(const QString& action, bool ok, const QString& message);
    void errorOccurred(const QString& text);

private slots:
    void onPoll();

private:
    std::unique_ptr<RotaryGripper> device_;
    QTimer* timer_ = nullptr;
    int pulsesPerRev_ = 8000;
    bool pollFailReported_ = false;
};
