#pragma once

#include <QObject>
#include <QPointer>

#include "ZEfg20p.h"

class QThread;
class ZEfg20pWorker;

/**
 * Z-EFG-20P 夹爪设备服务：主控制流程里的“夹爪线程”入口。
 *
 * 与 PipetteService / GripperService 结构相同：持有 QThread + ZEfg20pWorker，
 * 和界面无关。主流程（自动抓取序列等）直接持有 ZEfg20pService 调槽函数即可。
 *
 * 所有槽都在 GUI 线程被调用，内部再排队投递到工作线程，不会阻塞界面。
 * 注意：libmodbus 上下文不是线程安全的，所有串口操作都只在工作线程里执行。
 */
class ZEfg20pService : public QObject {
    Q_OBJECT

public:
    explicit ZEfg20pService(QObject* parent = nullptr);
    ~ZEfg20pService() override;

    bool portOpen() const { return portOpen_; }

public slots:
    void openPort(const QString& port, int slaveId);
    void closePort();

    void initialize();
    void grasp(double positionMm);
    void release();
    void setSpeed(double mmPerSec);
    void setCurrent(double ampere);

signals:
    void opened(bool ok, const QString& message);
    void closed();

    void statusUpdated(const ZEfg20pStatus& status);
    void actionFinished(const QString& action, bool ok, const QString& message);
    void errorOccurred(const QString& text);

private:
    QThread* thread_ = nullptr;
    QPointer<ZEfg20pWorker> worker_;
    bool portOpen_ = false;
};
