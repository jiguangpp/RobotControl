#pragma once

#include <QObject>
#include <QPointer>

class GripperWorker;
class QThread;

/**
 * 夹爪设备服务：主控制流程里的“夹爪线程”入口。
 *
 * 与 MotorService 结构相同：持有 QThread + GripperWorker，和界面无关。
 * 所有槽都在 GUI 线程被调用，内部再排队投递到工作线程，不会阻塞界面。
 *
 * 注意：libmodbus 上下文不是线程安全的，所有串口操作都只在工作线程里执行。
 */
class GripperService : public QObject {
    Q_OBJECT

public:
    explicit GripperService(QObject* parent = nullptr);
    ~GripperService() override;

    bool portOpen() const { return portOpen_; }

public slots:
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

    void statusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                       bool rotateValid, quint16 rotateState, quint16 rotateError,
                       qint32 targetPulses, qint32 actualPulses, bool rotating,
                       bool motorEnabled, int pulsesPerRev);

    void actionFinished(const QString& action, bool ok, const QString& message);
    void errorOccurred(const QString& text);

private:
    QThread* thread_ = nullptr;
    QPointer<GripperWorker> worker_;
    bool portOpen_ = false;
};
