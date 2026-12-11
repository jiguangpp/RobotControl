#include "FlowEngine.h"

#include <QtMath>

#include "GripperService.h"
#include "MotorService.h"
#include "PipetteService.h"
#include "ZEfg20pService.h"

namespace {

constexpr int kTickMs = 50;                   // 状态判定周期
constexpr qint64 kGraceMs = 400;              // 命令下发后的状态宽限期
constexpr double kRotateTolerancePulses = 50; // 旋转到位容差
constexpr double kZPositionToleranceMm = 0.5; // 移液枪 Z 轴到位容差
constexpr int kSyncAxis = 1;                  // 旋转时同步微移的轴（0 起步：1 = 轴2）

}  // namespace

FlowEngine::FlowEngine(MotorService* motor, GripperService* gripper, ZEfg20pService* zefg,
                       PipetteService* pipette, QObject* parent)
    : QObject(parent), motor_(motor), gripper_(gripper), zefg_(zefg), pipette_(pipette)
{
    tickTimer_.setInterval(kTickMs);
    connect(&tickTimer_, &QTimer::timeout, this, &FlowEngine::onTick);

    connect(motor_, &MotorService::motionFinished, this, &FlowEngine::onMotorFinished);
    connect(motor_, &MotorService::errorOccurred, this, &FlowEngine::onMotorError);

    connect(gripper_, &GripperService::statusUpdated, this, &FlowEngine::onRotaryStatusUpdated);
    connect(gripper_, &GripperService::actionFinished, this,
            &FlowEngine::onRotaryActionFinished);

    connect(zefg_, &ZEfg20pService::statusUpdated, this, &FlowEngine::onParallelStatusUpdated);
    connect(zefg_, &ZEfg20pService::actionFinished, this,
            &FlowEngine::onParallelActionFinished);

    connect(pipette_, &PipetteService::statusUpdated, this, &FlowEngine::onPipetteStatusUpdated);
    connect(pipette_, &PipetteService::actionFinished, this,
            &FlowEngine::onPipetteActionFinished);
}

void FlowEngine::setProgram(const FlowProgram& program)
{
    if (state_ == State::Running || state_ == State::Paused || state_ == State::Failed) {
        return;
    }
    program_ = program;
}

// ---------------------------------------------------------------------------
//  启动 / 停止
// ---------------------------------------------------------------------------
bool FlowEngine::beginRun(QString* error)
{
    if (state_ == State::Running || state_ == State::Paused) {
        if (error != nullptr) {
            *error = QStringLiteral("流程正在运行");
        }
        return false;
    }

    if (!program_.validate(error)) {
        return false;
    }

    if (!motor_->busOpen()) {
        if (error != nullptr) {
            *error = QStringLiteral("电机总线未打开，请先在“电机控制”页打开总线");
        }
        return false;
    }
    if (!gripper_->portOpen()) {
        if (error != nullptr) {
            *error = QStringLiteral("旋转夹爪串口未打开，请先在“旋转夹爪”页打开串口");
        }
        return false;
    }
    if (!zefg_->portOpen()) {
        if (error != nullptr) {
            *error = QStringLiteral("平行夹爪串口未打开，请先在“平行夹爪 Z-EFG”页打开串口");
        }
        return false;
    }
    if (!pipette_->portOpen()) {
        if (error != nullptr) {
            *error = QStringLiteral("移液枪串口未打开，请先在“移液枪”页打开串口");
        }
        return false;
    }

    totalEnabled_ = program_.enabledCount();
    completedCount_ = 0;
    currentIndex_ = -1;
    phase_ = Phase::Idle;
    singleStep_ = false;
    pauseRequested_ = false;
    sawBusy_ = false;

    state_ = State::Running;
    tickTimer_.start();

    emit stateChanged(state_);
    emit runStarted();
    emit progressChanged(0, totalEnabled_);
    log(QStringLiteral("流程开始，共 %1 步").arg(totalEnabled_));
    return true;
}

void FlowEngine::start()
{
    QString error;
    if (!beginRun(&error)) {
        log(error);
        return;
    }
    startNextEnabled();
}

void FlowEngine::startFromStep(int index)
{
    if (state_ == State::Running || state_ == State::Paused) {
        return;
    }
    if (index < 0 || index >= program_.steps.size()) {
        return;
    }
    if (!program_.steps.at(index).enabled) {
        log(QStringLiteral("第 %1 步已禁用，不能从这一步开始").arg(index + 1));
        return;
    }

    QString error;
    if (!beginRun(&error)) {
        log(error);
        return;
    }
    log(QStringLiteral("从第 %1 步开始").arg(index + 1));
    startStep(index);
}

void FlowEngine::stepOnce()
{
    if (state_ == State::Running) {
        return;
    }
    if (state_ == State::Failed) {
        log(QStringLiteral("当前步已失败，请先重试或跳过"));
        return;
    }

    if (state_ == State::Paused) {
        singleStep_ = true;
        pauseRequested_ = false;
        state_ = State::Running;
        tickTimer_.start();
        emit stateChanged(state_);
        startNextEnabled();
        return;
    }

    QString error;
    if (!beginRun(&error)) {
        log(error);
        return;
    }
    singleStep_ = true;
    startNextEnabled();
}

void FlowEngine::pause()
{
    if (state_ != State::Running || pauseRequested_) {
        return;
    }
    pauseRequested_ = true;
    log(QStringLiteral("将在当前步完成后暂停"));
}

void FlowEngine::resume()
{
    if (state_ != State::Paused) {
        return;
    }
    pauseRequested_ = false;
    singleStep_ = false;
    state_ = State::Running;
    tickTimer_.start();
    emit stateChanged(state_);
    log(QStringLiteral("继续运行"));
    startNextEnabled();
}

void FlowEngine::stop()
{
    if (state_ == State::Idle) {
        return;
    }

    // 先改状态，后续设备因停止而发出的 motionFinished/actionFinished 会被忽略
    state_ = State::Idle;
    phase_ = Phase::Idle;
    tickTimer_.stop();

    if (motor_->busOpen()) {
        motor_->stop(0);
        motor_->stop(1);
    }
    if (gripper_->portOpen()) {
        gripper_->stop();
    }
    if (pipette_->portOpen()) {
        pipette_->stop();
    }
    currentIndex_ = -1;
    completedCount_ = 0;
    singleStep_ = false;
    pauseRequested_ = false;

    emit stateChanged(state_);
    emit progressChanged(0, totalEnabled_);
    log(QStringLiteral("流程已停止"));
}

void FlowEngine::retryCurrentStep()
{
    if (state_ != State::Failed || currentIndex_ < 0) {
        return;
    }

    state_ = State::Running;
    emit stateChanged(state_);
    tickTimer_.start();
    log(QStringLiteral("重试第 %1 步").arg(currentIndex_ + 1));
    startStep(currentIndex_);
}

void FlowEngine::skipCurrentStep()
{
    if (state_ != State::Failed || currentIndex_ < 0) {
        return;
    }

    const int index = currentIndex_;
    emit stepSkipped(index);
    log(QStringLiteral("跳过第 %1 步").arg(index + 1));

    state_ = State::Running;
    emit stateChanged(state_);
    tickTimer_.start();
    startNextEnabled();
}

// ---------------------------------------------------------------------------
//  单步调度
// ---------------------------------------------------------------------------
void FlowEngine::startStep(int index)
{
    if (state_ != State::Running || index < 0 || index >= program_.steps.size()) {
        return;
    }

    currentIndex_ = index;
    phase_ = Phase::WaitingAck;
    sawBusy_ = false;
    syncAxisPending_ = false;
    rotaryCommandSeen_ = false;
    rotaryTargetAtStart_ = rotaryTarget_;
    rotaryActualAtStart_ = rotaryActual_;

    const FlowStep& step = program_.steps.at(index);
    stepElapsed_.start();

    emit stepStarted(index, step.describe());
    log(QStringLiteral("第 %1 步：%2").arg(index + 1).arg(step.describe()));

    dispatchStep(step);
}

void FlowEngine::dispatchStep(const FlowStep& step)
{
    switch (step.action) {
    case FlowAction::MotorMoveAbsolute: {
        const int axis = step.params.value(QStringLiteral("axis")).toInt();
        const int pulses = qRound(step.params.value(QStringLiteral("pulses")).toDouble());
        // 电机没有"命令回执"，直接等 motionFinished
        phase_ = Phase::WaitingDone;
        motor_->moveAbsolute(axis - 1, pulses);
        break;
    }
    case FlowAction::RotaryGrip:
        gripper_->grip();
        break;
    case FlowAction::RotaryRelease:
        gripper_->release();
        break;
    case FlowAction::RotaryRotateRelative: {
        // 可选：旋转的同时让轴2低速微移（拧盖时跟随螺纹下沉）
        const int syncPulses = qRound(step.params.value(QStringLiteral("syncPulses")).toDouble());
        if (syncPulses != 0) {
            syncAxisPending_ = true;
            motor_->moveRelativeAtSpeed(
                kSyncAxis, syncPulses,
                qRound(step.params.value(QStringLiteral("syncSpeed")).toDouble()));
        }
        gripper_->rotateRelative(step.params.value(QStringLiteral("degrees")).toDouble());
        break;
    }
    case FlowAction::ParallelGrasp:
        zefg_->grasp(step.params.value(QStringLiteral("positionMm")).toDouble());
        break;
    case FlowAction::ParallelRelease:
        zefg_->release();
        break;
    case FlowAction::PipetteMoveZAbsolute:
        pipette_->moveZAbsolute(step.params.value(QStringLiteral("positionMm")).toDouble(),
                                step.params.value(QStringLiteral("speedMmPerSec")).toDouble());
        break;
    case FlowAction::PipetteAspirate:
        pipette_->aspirate(step.params.value(QStringLiteral("volumeUl")).toDouble(),
                           step.params.value(QStringLiteral("speedUlPerSec")).toDouble(),
                           step.params.value(QStringLiteral("preVolumeUl")).toDouble());
        break;
    case FlowAction::PipetteDispense:
        pipette_->dispense(step.params.value(QStringLiteral("volumeUl")).toDouble(),
                           step.params.value(QStringLiteral("speedUlPerSec")).toDouble(),
                           step.params.value(QStringLiteral("returnVolumeUl")).toDouble(),
                           step.params.value(QStringLiteral("returnSpeedUlPerSec")).toDouble());
        break;
    }
}

void FlowEngine::finishStep(const QString& message)
{
    if (state_ != State::Running || currentIndex_ < 0) {
        return;
    }

    const int index = currentIndex_;
    ++completedCount_;
    phase_ = Phase::Settling;
    settleElapsed_.start();

    emit stepFinished(index, true, message);
    emit progressChanged(completedCount_, totalEnabled_);
    log(QStringLiteral("第 %1 步完成").arg(index + 1));
}

void FlowEngine::failStep(const QString& message)
{
    if (state_ != State::Running || currentIndex_ < 0) {
        return;
    }

    const int index = currentIndex_;
    // 先切状态，避免停止设备时产生的回调再次进入
    state_ = State::Failed;
    phase_ = Phase::Idle;
    tickTimer_.stop();

    stopActiveDevice();

    emit stepFinished(index, false, message);
    emit stateChanged(state_);
    emit progressChanged(completedCount_, totalEnabled_);
    log(QStringLiteral("第 %1 步失败：%2").arg(index + 1).arg(message));
}

void FlowEngine::advance()
{
    if (state_ != State::Running) {
        return;
    }

    if (pauseRequested_ || singleStep_) {
        pauseRequested_ = false;
        singleStep_ = false;
        state_ = State::Paused;
        tickTimer_.stop();
        emit stateChanged(state_);
        log(currentIndex_ >= 0 ? QStringLiteral("已暂停在第 %1 步").arg(currentIndex_ + 1)
                               : QStringLiteral("流程已暂停"));
        return;
    }

    startNextEnabled();
}

void FlowEngine::finishProgram()
{
    tickTimer_.stop();
    state_ = State::Finished;
    phase_ = Phase::Idle;
    emit stateChanged(state_);
    emit progressChanged(completedCount_, totalEnabled_);
    log(QStringLiteral("流程完成，共完成 %1/%2 步").arg(completedCount_).arg(totalEnabled_));
}

void FlowEngine::startNextEnabled()
{
    if (state_ != State::Running) {
        return;
    }

    const int next = nextEnabledIndex(currentIndex_ + 1);
    if (next < 0) {
        finishProgram();
        return;
    }
    startStep(next);
}

void FlowEngine::stopActiveDevice()
{
    const FlowStep* step = currentStep();
    if (step == nullptr) {
        return;
    }

    switch (step->action) {
    case FlowAction::MotorMoveAbsolute:
        motor_->stop(step->params.value(QStringLiteral("axis")).toInt() - 1);
        break;
    case FlowAction::RotaryGrip:
    case FlowAction::RotaryRelease:
        if (gripper_->portOpen()) {
            gripper_->stop();
        }
        break;
    case FlowAction::RotaryRotateRelative:
        if (syncAxisPending_ && motor_->busOpen()) {
            motor_->stop(kSyncAxis);
        }
        syncAxisPending_ = false;
        if (gripper_->portOpen()) {
            gripper_->stop();
        }
        break;
    case FlowAction::PipetteMoveZAbsolute:
    case FlowAction::PipetteAspirate:
    case FlowAction::PipetteDispense:
        if (pipette_->portOpen()) {
            pipette_->stop();
        }
        break;
    case FlowAction::ParallelGrasp:
    case FlowAction::ParallelRelease:
        // Z-EFG 协议没有停止命令，只能等它自己到位
        break;
    }
}

int FlowEngine::nextEnabledIndex(int from) const
{
    for (int i = qMax(0, from); i < program_.steps.size(); ++i) {
        if (program_.steps.at(i).enabled) {
            return i;
        }
    }
    return -1;
}

const FlowStep* FlowEngine::currentStep() const
{
    if (currentIndex_ < 0 || currentIndex_ >= program_.steps.size()) {
        return nullptr;
    }
    return &program_.steps.at(currentIndex_);
}

// ---------------------------------------------------------------------------
//  周期判定
// ---------------------------------------------------------------------------
void FlowEngine::onTick()
{
    if (state_ != State::Running) {
        return;
    }

    const FlowStep* step = currentStep();
    if (step == nullptr) {
        return;
    }

    if (phase_ == Phase::Settling) {
        if (settleElapsed_.elapsed() >= step->settleMs) {
            advance();
        }
        return;
    }

    if (stepElapsed_.elapsed() > step->timeoutMs) {
        failStep(QStringLiteral("超时（%1 秒）").arg(step->timeoutMs / 1000.0, 0, 'f', 1));
        return;
    }

    if (phase_ == Phase::WaitingAck) {
        return;
    }
    if (phase_ != Phase::WaitingDone) {
        return;
    }

    if (stepElapsed_.elapsed() < kGraceMs) {
        return;
    }

    // 电机由 motionFinished 判定，这里不查
    if (step->action == FlowAction::MotorMoveAbsolute) {
        return;
    }

    QString failure;
    if (stepDoneByStatus(*step, &failure)) {
        finishStep(QString());
    } else if (!failure.isEmpty()) {
        failStep(failure);
    }
}

bool FlowEngine::stepDoneByStatus(const FlowStep& step, QString* failure)
{
    failure->clear();
    const qint64 elapsed = stepElapsed_.elapsed();

    switch (step.action) {
    case FlowAction::RotaryGrip:
        if (!rotaryGripValid_) {
            return false;
        }
        if (rotaryGripError_ != 0) {
            *failure = QStringLiteral("旋转夹爪错误码 %1").arg(rotaryGripError_);
            return false;
        }
        if (rotaryGripState_ == 5) {
            *failure = QStringLiteral("旋转夹爪夹料失败");
            return false;
        }
        return rotaryGripState_ == 3;

    case FlowAction::RotaryRelease:
        if (!rotaryGripValid_) {
            return false;
        }
        if (rotaryGripError_ != 0) {
            *failure = QStringLiteral("旋转夹爪错误码 %1").arg(rotaryGripError_);
            return false;
        }
        return rotaryGripState_ == 1;

    case FlowAction::RotaryRotateRelative: {
        if (!rotaryRotateValid_) {
            return false;
        }
        if (rotaryRotateError_ != 0) {
            *failure = QStringLiteral("旋转夹爪错误码 %1").arg(rotaryRotateError_);
            return false;
        }
        if (rotaryRunning_) {
            rotaryCommandSeen_ = true;
            return false;
        }
        if (rotaryTarget_ != rotaryTargetAtStart_ || rotaryActual_ != rotaryActualAtStart_) {
            rotaryCommandSeen_ = true;
        }
        if (!rotaryCommandSeen_) {
            return false;
        }
        // 同时下发的轴2微移也必须先到位
        if (syncAxisPending_) {
            return false;
        }
        return qAbs(rotaryActual_ - rotaryTarget_) <= kRotateTolerancePulses;
    }

    case FlowAction::ParallelGrasp:
        if (!zefgStatus_.valid) {
            return false;
        }
        if (zefgStatus_.errorCode != 0) {
            *failure = QStringLiteral("平行夹爪错误码 %1").arg(zefgStatus_.errorCode);
            return false;
        }
        if (zefgStatus_.gripState == 3) {
            *failure = QStringLiteral("平行夹爪掉落或夹取失败");
            return false;
        }
        return zefgStatus_.gripState == 2 || zefgStatus_.gripState == 0;

    case FlowAction::ParallelRelease:
        if (!zefgStatus_.valid) {
            return false;
        }
        if (zefgStatus_.errorCode != 0) {
            *failure = QStringLiteral("平行夹爪错误码 %1").arg(zefgStatus_.errorCode);
            return false;
        }
        return zefgStatus_.gripState == 0;

    case FlowAction::PipetteMoveZAbsolute: {
        if (!pipetteStatus_.valid) {
            return false;
        }
        if (pipetteStatus_.runState == 99) {
            *failure = QStringLiteral("移液枪处于错误状态");
            return false;
        }
        const double target = step.params.value(QStringLiteral("positionMm")).toDouble();
        return qAbs(pipetteStatus_.zPositionMm - target) <= kZPositionToleranceMm;
    }

    case FlowAction::PipetteAspirate:
    case FlowAction::PipetteDispense: {
        if (!pipetteStatus_.valid) {
            return false;
        }
        if (pipetteStatus_.runState == 99) {
            *failure = QStringLiteral("移液枪处于错误状态");
            return false;
        }
        if (pipetteStatus_.runState == 88) {
            *failure = QStringLiteral("移液枪未复位");
            return false;
        }
        if (pipetteStatus_.errorCode != 0) {
            *failure = QStringLiteral("移液枪错误码 %1").arg(pipetteStatus_.errorCode);
            return false;
        }

        const bool aspirating = step.action == FlowAction::PipetteAspirate;
        const quint16 busyState = aspirating ? 1 : 2;
        if (pipetteStatus_.runState == busyState) {
            sawBusy_ = true;
            return false;
        }

        // 0 空闲、5 保持中，都算动作结束
        const bool idle = pipetteStatus_.runState == 0 || pipetteStatus_.runState == 5;
        if (!idle) {
            return false;
        }
        if (sawBusy_) {
            return true;
        }

        // 动作太快，轮询没看到忙碌状态：按"体积 / 速度"估算最短时间，避免提前判完成
        const double volume = step.params.value(QStringLiteral("volumeUl")).toDouble();
        const double speed =
            qMax(1.0, step.params.value(QStringLiteral("speedUlPerSec")).toDouble());
        const qint64 estimatedMs = static_cast<qint64>(volume / speed * 1000.0);
        return elapsed >= qMax<qint64>(qint64(800), static_cast<qint64>(estimatedMs * 0.9));
    }

    case FlowAction::MotorMoveAbsolute:
        return false;
    }

    return false;
}

// ---------------------------------------------------------------------------
//  设备回调
// ---------------------------------------------------------------------------
void FlowEngine::onMotorFinished(int axis, bool ok)
{
    if (state_ != State::Running) {
        return;
    }

    // 旋转步骤里的轴2同步微移：不受 WaitingDone 相位限制，避免回执早到被丢掉
    if (syncAxisPending_ && axis == kSyncAxis) {
        const FlowStep* s = currentStep();
        if (s != nullptr && s->action == FlowAction::RotaryRotateRelative) {
            syncAxisPending_ = false;
            if (!ok) {
                failStep(QStringLiteral("轴2 同步微移未完成"));
            }
            return;
        }
    }

    if (phase_ != Phase::WaitingDone) {
        return;
    }
    const FlowStep* step = currentStep();
    if (step == nullptr || step->action != FlowAction::MotorMoveAbsolute) {
        return;
    }
    if (step->params.value(QStringLiteral("axis")).toInt() - 1 != axis) {
        return;
    }

    if (!ok) {
        failStep(QStringLiteral("轴%1 运动未完成").arg(axis + 1));
        return;
    }
    finishStep(QStringLiteral("轴%1 到位").arg(axis + 1));
}

void FlowEngine::onMotorError(int axis, const QString& text)
{
    if (state_ != State::Running) {
        return;
    }
    if (syncAxisPending_ && axis == kSyncAxis) {
        const FlowStep* s = currentStep();
        if (s != nullptr && s->action == FlowAction::RotaryRotateRelative) {
            syncAxisPending_ = false;
            failStep(text);
            return;
        }
    }
    if (phase_ != Phase::WaitingDone) {
        return;
    }
    const FlowStep* step = currentStep();
    if (step == nullptr || step->action != FlowAction::MotorMoveAbsolute) {
        return;
    }
    if (step->params.value(QStringLiteral("axis")).toInt() - 1 != axis) {
        return;
    }
    failStep(text);
}

void FlowEngine::onRotaryStatusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                                       bool rotateValid, quint16, quint16 rotateError,
                                       qint32 targetPulses, qint32 actualPulses, bool rotating,
                                       bool, int)
{
    rotaryGripValid_ = gripValid;
    rotaryGripState_ = gripState;
    rotaryGripError_ = gripError;
    rotaryRotateValid_ = rotateValid;
    rotaryRotateError_ = rotateError;
    rotaryTarget_ = targetPulses;
    rotaryActual_ = actualPulses;
    rotaryRunning_ = rotating;
}

void FlowEngine::onRotaryActionFinished(const QString&, bool ok, const QString& message)
{
    if (state_ != State::Running || phase_ != Phase::WaitingAck) {
        return;
    }
    const FlowStep* step = currentStep();
    if (step == nullptr) {
        return;
    }
    switch (step->action) {
    case FlowAction::RotaryGrip:
    case FlowAction::RotaryRelease:
    case FlowAction::RotaryRotateRelative:
        break;
    default:
        return;
    }

    if (!ok) {
        failStep(message);
        return;
    }
    phase_ = Phase::WaitingDone;
}

void FlowEngine::onParallelStatusUpdated(const ZEfg20pStatus& status)
{
    zefgStatus_ = status;
}

void FlowEngine::onParallelActionFinished(const QString&, bool ok, const QString& message)
{
    if (state_ != State::Running || phase_ != Phase::WaitingAck) {
        return;
    }
    const FlowStep* step = currentStep();
    if (step == nullptr) {
        return;
    }
    if (step->action != FlowAction::ParallelGrasp &&
        step->action != FlowAction::ParallelRelease) {
        return;
    }

    if (!ok) {
        failStep(message);
        return;
    }
    phase_ = Phase::WaitingDone;
}

void FlowEngine::onPipetteStatusUpdated(const PipetteStatus& status)
{
    pipetteStatus_ = status;
}

void FlowEngine::onPipetteActionFinished(const QString&, bool ok, const QString& message)
{
    if (state_ != State::Running || phase_ != Phase::WaitingAck) {
        return;
    }
    const FlowStep* step = currentStep();
    if (step == nullptr) {
        return;
    }
    switch (step->action) {
    case FlowAction::PipetteMoveZAbsolute:
    case FlowAction::PipetteAspirate:
    case FlowAction::PipetteDispense:
        break;
    default:
        return;
    }

    if (!ok) {
        failStep(message);
        return;
    }
    phase_ = Phase::WaitingDone;
}

void FlowEngine::log(const QString& text)
{
    emit logMessage(QStringLiteral("[流程] ") + text);
}
