#pragma once

#include <QMetaType>
#include <QObject>
#include <QString>

#include <memory>

#include "ZEfg20p.h"

class QTimer;

Q_DECLARE_METATYPE(ZEfg20pStatus)

/**
 * ZEfg20pWorker —— 把 ZEfg20p 包装成 Qt 对象，跑在独立线程里。
 *
 * 线程纪律（与 PipetteWorker 相同）：
 *   1) 所有槽都必须尽快返回，串口读写都在本线程内完成；
 *   2) UI 线程不要直接碰 device_，一律通过信号槽；
 *   3) 本对象由 ZEfg20pService 创建、移动、销毁，只属于一个线程。
 */
class ZEfg20pWorker : public QObject {
    Q_OBJECT

public:
    explicit ZEfg20pWorker(QObject* parent = nullptr);
    ~ZEfg20pWorker() override;

public slots:
    // 打开串口并启动状态轮询（115200 8N1）。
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

private slots:
    void onPoll();

private:
    bool ensureOpen(const QString& action);

    std::unique_ptr<ZEfg20p> device_;
    QTimer* timer_ = nullptr;
    bool pollFailReported_ = false;
};
