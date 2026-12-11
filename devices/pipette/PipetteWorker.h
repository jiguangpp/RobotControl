#pragma once

#include <QMetaType>
#include <QObject>
#include <QString>

#include <memory>

#include "Pipette.h"

class QTimer;

Q_DECLARE_METATYPE(PipetteStatus)

/**
 * PipetteWorker —— 把 Pipette 包装成 Qt 对象，跑在独立线程里。
 *
 * 线程纪律（与 GripperWorker 相同）：
 *   1) 所有槽都必须尽快返回，串口读写都在本线程内完成；
 *   2) UI 线程不要直接碰 device_，一律通过信号槽；
 *   3) 本对象由 PipetteService 创建、移动、销毁，只属于一个线程。
 */
class PipetteWorker : public QObject {
    Q_OBJECT

public:
    explicit PipetteWorker(QObject* parent = nullptr);
    ~PipetteWorker() override;

public slots:
    // 打开串口并启动状态轮询（115200 8N1）。
    void openPort(const QString& port, int slaveId);
    void closePort();

    void home();
    void stop();
    void aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl);
    void dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl,
                  double returnSpeedUlPerSec);
    void ejectTip();

    void moveZAbsolute(double positionMm, double speedMmPerSec);
    void moveZRelative(double deltaMm, double speedMmPerSec);
    void resetZ();

signals:
    void opened(bool ok, const QString& message, quint16 deviceType, quint16 version);
    void closed();

    void statusUpdated(const PipetteStatus& status);
    void actionFinished(const QString& action, bool ok, const QString& message);
    void errorOccurred(const QString& text);

private slots:
    void onPoll();

private:
    bool ensureOpen(const QString& action);

    std::unique_ptr<Pipette> device_;
    QTimer* timer_ = nullptr;
    bool pollFailReported_ = false;
};
