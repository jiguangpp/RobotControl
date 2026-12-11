#pragma once

#include <QObject>
#include <QPointer>

#include "Pipette.h"

class PipetteWorker;
class QThread;

/**
 * 移液枪设备服务：主控制流程里的“移液枪线程”入口。
 *
 * 与 MotorService / GripperService 结构相同：持有 QThread + PipetteWorker，
 * 和界面无关。主流程（自动移液序列等）直接持有 PipetteService 调槽函数即可。
 *
 * 所有槽都在 GUI 线程被调用，内部再排队投递到工作线程，不会阻塞界面。
 * 注意：libmodbus 上下文不是线程安全的，所有串口操作都只在工作线程里执行。
 */
class PipetteService : public QObject {
    Q_OBJECT

public:
    explicit PipetteService(QObject* parent = nullptr);
    ~PipetteService() override;

    bool portOpen() const { return portOpen_; }

public slots:
    void openPort(const QString& port, int slaveId);
    void closePort();

    // Z 轴
    void moveZAbsolute(double positionMm, double speedMmPerSec);
    void moveZRelative(double deltaMm, double speedMmPerSec);
    void resetZ();

    // 移液
    void aspirate(double volumeUl, double speedUlPerSec, double preVolumeUl);
    void dispense(double volumeUl, double speedUlPerSec, double returnVolumeUl,
                  double returnSpeedUlPerSec);
    void ejectTip();

    // 通用
    void home();
    void stop();

signals:
    void opened(bool ok, const QString& message, quint16 deviceType, quint16 version);
    void closed();

    void statusUpdated(const PipetteStatus& status);
    void actionFinished(const QString& action, bool ok, const QString& message);
    void errorOccurred(const QString& text);

private:
    QThread* thread_ = nullptr;
    QPointer<PipetteWorker> worker_;
    bool portOpen_ = false;
};
