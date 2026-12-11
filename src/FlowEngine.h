#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include "FlowProgram.h"
#include "Pipette.h"
#include "ZEfg20p.h"

class MotorService;
class GripperService;
class ZEfg20pService;
class PipetteService;

/**
 * 流程引擎：跑在 GUI 线程里的异步状态机，不新增设备线程。
 *
 * 每步的节奏：
 *   下发命令 → 等设备回执 → 轮询状态判完成 → 完成后延时 → 下一步
 *
 * 之所以不用阻塞等待：四个设备的耗时操作都在各自工作线程里，阻塞只会卡住界面，
 * 而且停止按钮会失效。
 *
 * 注意：各设备的 actionFinished 只代表"命令已发送"，不代表动作完成。
 * 真正的完成判定在 stepDoneByStatus() 里按设备状态位做。
 */
class FlowEngine : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Running, Paused, Failed, Finished };
    Q_ENUM(State)

    explicit FlowEngine(MotorService* motor, GripperService* gripper, ZEfg20pService* zefg,
                        PipetteService* pipette, QObject* parent = nullptr);

    State state() const { return state_; }
    int currentIndex() const { return currentIndex_; }
    int completedCount() const { return completedCount_; }
    int totalCount() const { return totalEnabled_; }

    const FlowProgram& program() const { return program_; }
    void setProgram(const FlowProgram& program);

public slots:
    void start();
    void startFromStep(int index);
    void pause();
    void resume();
    void stepOnce();
    void stop();
    void retryCurrentStep();
    void skipCurrentStep();

signals:
    void stateChanged(FlowEngine::State state);
    void runStarted();
    void stepStarted(int index, const QString& description);
    void stepFinished(int index, bool ok, const QString& message);
    void stepSkipped(int index);
    void progressChanged(int completed, int total);
    void logMessage(const QString& text);

private slots:
    void onTick();
    void onMotorFinished(int axis, bool ok);
    void onMotorError(int axis, const QString& text);

    void onRotaryStatusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                               bool rotateValid, quint16 rotateState, quint16 rotateError,
                               qint32 targetPulses, qint32 actualPulses, bool rotating,
                               bool motorEnabled, int pulsesPerRev);
    void onRotaryActionFinished(const QString& action, bool ok, const QString& message);

    void onParallelStatusUpdated(const ZEfg20pStatus& status);
    void onParallelActionFinished(const QString& action, bool ok, const QString& message);

    void onPipetteStatusUpdated(const PipetteStatus& status);
    void onPipetteActionFinished(const QString& action, bool ok, const QString& message);

private:
    enum class Phase { Idle, WaitingAck, WaitingDone, Settling };

    bool beginRun(QString* error);
    void startStep(int index);
    void dispatchStep(const FlowStep& step);
    void finishStep(const QString& message);
    void failStep(const QString& message);
    void advance();
    void finishProgram();
    void startNextEnabled();
    void stopActiveDevice();
    int nextEnabledIndex(int from) const;
    const FlowStep* currentStep() const;

    /**
     * 返回 true 表示完成；failure 非空表示已经确定失败。
     * 两者都不满足表示继续等。
     */
    bool stepDoneByStatus(const FlowStep& step, QString* failure);

    void log(const QString& text);

    MotorService* motor_ = nullptr;
    GripperService* gripper_ = nullptr;
    ZEfg20pService* zefg_ = nullptr;
    PipetteService* pipette_ = nullptr;

    FlowProgram program_;
    State state_ = State::Idle;
    Phase phase_ = Phase::Idle;

    int currentIndex_ = -1;
    int completedCount_ = 0;
    int totalEnabled_ = 0;

    bool singleStep_ = false;
    bool pauseRequested_ = false;
    bool sawBusy_ = false;
    bool syncAxisPending_ = false;  // 旋转步骤里同时下发的轴2微移是否还没到位

    QTimer tickTimer_;
    QElapsedTimer stepElapsed_;
    QElapsedTimer settleElapsed_;

    // 旋转夹爪状态缓存
    bool rotaryGripValid_ = false;
    bool rotaryRotateValid_ = false;
    quint16 rotaryGripState_ = 0;
    quint16 rotaryGripError_ = 0;
    quint16 rotaryRotateError_ = 0;
    qint32 rotaryTarget_ = 0;
    qint32 rotaryActual_ = 0;
    bool rotaryRunning_ = false;

    // 旋转开始时快照，用来确认新命令已经被设备接收
    qint32 rotaryTargetAtStart_ = 0;
    qint32 rotaryActualAtStart_ = 0;
    bool rotaryCommandSeen_ = false;

    // 平行夹爪、移液枪状态缓存
    ZEfg20pStatus zefgStatus_;
    PipetteStatus pipetteStatus_;
};
