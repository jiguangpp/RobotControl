#pragma once

// ============================================================================
//  EcatWorker —— 把 EcatCore 包装成 Qt 对象，跑在独立线程里
//
//  一个 worker 持有整条总线（两轴共用一帧过程数据），不要为每个轴各起一个
//  worker：SOEM 是全局单例，两个 worker 会互相覆盖 iomap 并重复发帧。
//
//  线程模型（在 MainWindow 里这样接）：
//
//      auto* thread = new QThread;
//      auto* worker = new EcatWorker;
//      worker->moveToThread(thread);
//      connect(thread, &QThread::finished, worker, &QObject::deleteLater);
//
//      connect(this,  &MainWindow::requestOpen,   worker, &EcatWorker::open);
//      connect(worker, &EcatWorker::statusUpdated, this, &MainWindow::onStatus);
//      connect(worker, &EcatWorker::motionFinished, this, &MainWindow::onMotionDone);
//
//      thread->start();
//
//  两条纪律：
//    1) 所有槽函数都必须立刻返回，绝不在这里等电机到位（否则停止按钮失效）
//    2) UI 线程不要直接调 core_，一律走信号槽
//
//  轴号 axis 从 0 开始：0 = 轴1，1 = 轴2（对象偏移 0x800）。
// ============================================================================

#include <QObject>
#include <QString>

#include "EcatCore.h"

class QTimer;

class EcatWorker : public QObject {
    Q_OBJECT

public:
    explicit EcatWorker(QObject* parent = nullptr);
    ~EcatWorker() override;

public slots:
    /* ppr / mmPerRev 同时应用到两个轴；两轴传动比不同时用脉冲接口 */
    void open(const QString& ifname, int pulsesPerRev, double mmPerRev);
    void close();

    void enable(int axis);
    void disable(int axis);
    void reset(int axis);

    void moveAbsolutePulses(int axis, int pulses);
    void moveRelativePulses(int axis, int pulses);
    /* 本次相对移动临时使用 pulsesPerSecond 速度（脉冲/s），0 表示用总线配置速度 */
    void moveRelativePulsesAtSpeed(int axis, int pulses, int pulsesPerSecond);
    void moveAbsoluteMm(int axis, double mm);
    void moveRelativeMm(int axis, double mm);
    void stop(int axis);

    void setSpeed(int pulsesPerSecond);

signals:
    void opened(bool ok, const QString& message);
    void axisPresentChanged(int axis, bool present);
    void enabledChanged(int axis, bool enabled);
    void statusUpdated(int axis, quint16 statusWord, qint32 position, quint16 errorCode,
                       int motionState);
    void motionFinished(int axis, bool ok);
    void errorOccurred(int axis, const QString& text);

private slots:
    void onTick();

private:
    static constexpr int kAxisCount = stf05::EcatCore::kAxisCount;

    void beginMove(int axis, bool ok, const QString& what);

    stf05::EcatCore core_;
    QTimer* timer_ = nullptr;
    bool moving_[kAxisCount] = {false, false};
    bool enabled_[kAxisCount] = {false, false};
    int tickCounter_ = 0;
};
