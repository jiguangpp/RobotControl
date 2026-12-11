#pragma once

#include <QObject>
#include <QPointer>

class EcatWorker;
class QThread;

/**
 * 电机设备服务：主控制流程里的“电机线程”入口。
 *
 * 它拥有 QThread + EcatWorker，和界面无关。后续主流程（自动序列、PLC 逻辑等）
 * 直接持有 MotorService 调槽函数即可，不需要经过任何界面。
 *
 * 所有槽都在 GUI 线程被调用，内部再排队投递到工作线程，因此不会阻塞界面。
 */
class MotorService : public QObject {
    Q_OBJECT

public:
    explicit MotorService(QObject* parent = nullptr);
    ~MotorService() override;

    bool busOpen() const { return busOpen_; }

public slots:
    void openBus(const QString& ifname, int pulsesPerRev);
    void closeBus();

    void enable(int axis);
    void disable(int axis);
    void reset(int axis);
    void stop(int axis);

    void moveRelative(int axis, int pulses);
    void moveAbsolute(int axis, int pulses);
    /* 本次相对移动临时使用 pulsesPerSecond 速度（脉冲/s），完成后其他步骤仍用原速度 */
    void moveRelativeAtSpeed(int axis, int pulses, int pulsesPerSecond);

signals:
    void opened(bool ok, const QString& message);
    void closed();

    void axisPresentChanged(int axis, bool present);
    void enabledChanged(int axis, bool enabled);
    void statusUpdated(int axis, quint16 statusWord, qint32 position, quint16 errorCode,
                       int motionState);
    void motionFinished(int axis, bool ok);
    void errorOccurred(int axis, const QString& text);

private:
    QThread* thread_ = nullptr;
    QPointer<EcatWorker> worker_;
    bool busOpen_ = false;
};
