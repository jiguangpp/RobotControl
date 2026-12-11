#include "EcatWorker.h"

#include <QTimer>

namespace {

/* 与 CiA402 状态字对齐 */
constexpr quint16 kSwOperationEnabled = 0x0027;
constexpr quint16 kSwMask = 0x006F;  // bits 0-3,5,6；bit5 属于状态编码，不能用 0x004F

constexpr int kTickMs = 5;        // 2~5ms 都行；PP 模式下 5ms 足够
constexpr int kStatusEveryNTick = 10;  // 50ms 一次，20Hz

}  // namespace

EcatWorker::EcatWorker(QObject* parent) : QObject(parent)
{
    timer_ = new QTimer(this);
    timer_->setTimerType(Qt::PreciseTimer);
    timer_->setInterval(kTickMs);
    connect(timer_, &QTimer::timeout, this, &EcatWorker::onTick);
}

EcatWorker::~EcatWorker()
{
    close();
}

// ---------------------------------------------------------------------------
void EcatWorker::open(const QString& ifname, int pulsesPerRev, double mmPerRev)
{
    if (core_.opened()) {
        close();
    }

    stf05::EcatCore::Config cfg;
    cfg.ifname = ifname.toStdString();
    for (auto& axis : cfg.axis) {
        axis.pulsesPerRev = pulsesPerRev > 0 ? pulsesPerRev : 20000;
        axis.mmPerRev = mmPerRev;
    }

    if (!core_.open(cfg)) {
        emit opened(false, QStringLiteral("打开总线失败，看终端输出的 AL 状态"));
        return;
    }

    for (int i = 0; i < kAxisCount; ++i) {
        enabled_[i] = false;
        moving_[i] = false;
    }
    tickCounter_ = 0;
    timer_->start();

    for (int i = 0; i < kAxisCount; ++i) {
        emit axisPresentChanged(i, core_.axisPresent(i));
    }

    emit opened(true, QStringLiteral("已进入 OP"));
}

void EcatWorker::close()
{
    if (timer_ != nullptr) {
        timer_->stop();
    }
    if (core_.opened()) {
        core_.close();
    }
    for (int i = 0; i < kAxisCount; ++i) {
        moving_[i] = false;
        enabled_[i] = false;
    }
}

// ---------------------------------------------------------------------------
void EcatWorker::enable(int axis)
{
    /* 非阻塞：真正的握手在 onTick 里推进 */
    if (axis >= 0 && axis < kAxisCount) {
        core_.requestEnable(axis);
    }
}

void EcatWorker::disable(int axis)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    core_.requestStop(axis);
    core_.requestDisable(axis);
}

void EcatWorker::reset(int axis)
{
    if (axis >= 0 && axis < kAxisCount) {
        core_.requestFaultReset(axis);
    }
}

void EcatWorker::setSpeed(int pulsesPerSecond)
{
    if (pulsesPerSecond <= 0) {
        return;
    }
    /* Config 只在 open 时生效，这里改运行参数要重建——保持简单，先提示 */
    emit errorOccurred(-1, QStringLiteral("运行中改速度暂不支持，请在 open 前设定"));
}

// ---------------------------------------------------------------------------
void EcatWorker::moveAbsolutePulses(int axis, int pulses)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    beginMove(axis, core_.startMove(axis, pulses, false),
              QStringLiteral("轴%1 绝对点位").arg(axis + 1));
}

void EcatWorker::moveRelativePulses(int axis, int pulses)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    beginMove(axis, core_.startMove(axis, pulses, true),
              QStringLiteral("轴%1 相对点位").arg(axis + 1));
}

void EcatWorker::moveRelativePulsesAtSpeed(int axis, int pulses, int pulsesPerSecond)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    const std::uint32_t velocity =
        pulsesPerSecond > 0 ? static_cast<std::uint32_t>(pulsesPerSecond) : 0;
    beginMove(axis, core_.startMove(axis, pulses, true, velocity),
              QStringLiteral("轴%1 相对点位（%2 脉冲/秒）")
                  .arg(axis + 1)
                  .arg(pulsesPerSecond));
}

void EcatWorker::moveAbsoluteMm(int axis, double mm)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    beginMove(axis, core_.startMoveMm(axis, mm, false),
              QStringLiteral("轴%1 绝对点位").arg(axis + 1));
}

void EcatWorker::moveRelativeMm(int axis, double mm)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    beginMove(axis, core_.startMoveMm(axis, mm, true),
              QStringLiteral("轴%1 相对点位").arg(axis + 1));
}

void EcatWorker::stop(int axis)
{
    if (axis < 0 || axis >= kAxisCount) {
        return;
    }
    core_.requestStop(axis);
    moving_[axis] = false;
    emit motionFinished(axis, false);
}

void EcatWorker::beginMove(int axis, bool ok, const QString& what)
{
    if (!ok) {
        emit errorOccurred(axis, what + QStringLiteral("：未使能或上一段运动未结束"));
        return;
    }
    moving_[axis] = true;
}

// ---------------------------------------------------------------------------
void EcatWorker::onTick()
{
    core_.tick();

    for (int i = 0; i < kAxisCount; ++i) {
        if (!core_.axisPresent(i)) {
            continue;
        }
        const stf05::Feedback& fb = core_.feedback(i);

        /* 使能状态变化 */
        const bool en = (fb.statusWord & kSwMask) == kSwOperationEnabled;
        if (en != enabled_[i]) {
            enabled_[i] = en;
            emit enabledChanged(i, en);
        }

        /* 运动结束 */
        if (moving_[i]) {
            const stf05::MotionState st = core_.motionState(i);
            if (st == stf05::MotionState::Done) {
                moving_[i] = false;
                core_.clearMotion(i);
                emit motionFinished(i, true);
            } else if (st == stf05::MotionState::Error) {
                moving_[i] = false;
                core_.clearMotion(i);
                emit errorOccurred(i, QStringLiteral("轴%1 运动出错，错误码 0x%2")
                                          .arg(i + 1)
                                          .arg(fb.errorCode, 4, 16, QChar('0')));
                emit motionFinished(i, false);
            }
        }
    }

    /* 状态上报：不要每个 tick 都发，UI 受不了 */
    if (++tickCounter_ >= kStatusEveryNTick) {
        tickCounter_ = 0;
        for (int i = 0; i < kAxisCount; ++i) {
            if (!core_.axisPresent(i)) {
                continue;
            }
            const stf05::Feedback& fb = core_.feedback(i);
            emit statusUpdated(i, fb.statusWord, fb.position, fb.errorCode,
                               static_cast<int>(core_.motionState(i)));
        }
    }
}
