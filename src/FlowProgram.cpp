#include "FlowProgram.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QtMath>

namespace {

const FlowActionSpec* findSpecByKey(const QString& key)
{
    const QVector<FlowActionSpec>& specs = FlowProgram::actionSpecs();
    for (const FlowActionSpec& spec : specs) {
        if (spec.key == key) {
            return &spec;
        }
    }
    return nullptr;
}

}  // namespace

// ---------------------------------------------------------------------------
//  动作定义
// ---------------------------------------------------------------------------
const QVector<FlowActionSpec>& FlowProgram::actionSpecs()
{
    static const QVector<FlowActionSpec> specs = [] {
        QVector<FlowActionSpec> list;

        FlowActionSpec motor;
        motor.action = FlowAction::MotorMoveAbsolute;
        motor.device = FlowDevice::Motor;
        motor.key = QStringLiteral("motor.moveAbsolute");
        motor.deviceLabel = QStringLiteral("轴1/轴2电机");
        motor.actionLabel = QStringLiteral("绝对移动");
        motor.defaultTimeoutMs = 15000;
        motor.params = {
            FlowParamSpec{QStringLiteral("axis"), QStringLiteral("轴号"), QString(), 1, 2, 1, 0, 1},
            FlowParamSpec{QStringLiteral("pulses"), QStringLiteral("目标位置"),
                          QStringLiteral("脉冲"), -10000000, 10000000, 1000, 0, 0},
        };
        list.append(motor);

        FlowActionSpec rotaryGrip;
        rotaryGrip.action = FlowAction::RotaryGrip;
        rotaryGrip.device = FlowDevice::RotaryGripper;
        rotaryGrip.key = QStringLiteral("rotaryGripper.grip");
        rotaryGrip.deviceLabel = QStringLiteral("旋转夹爪");
        rotaryGrip.actionLabel = QStringLiteral("夹持");
        rotaryGrip.defaultTimeoutMs = 5000;
        list.append(rotaryGrip);

        FlowActionSpec rotaryRelease;
        rotaryRelease.action = FlowAction::RotaryRelease;
        rotaryRelease.device = FlowDevice::RotaryGripper;
        rotaryRelease.key = QStringLiteral("rotaryGripper.release");
        rotaryRelease.deviceLabel = QStringLiteral("旋转夹爪");
        rotaryRelease.actionLabel = QStringLiteral("释放");
        rotaryRelease.defaultTimeoutMs = 5000;
        list.append(rotaryRelease);

        FlowActionSpec rotaryRotate;
        rotaryRotate.action = FlowAction::RotaryRotateRelative;
        rotaryRotate.device = FlowDevice::RotaryGripper;
        rotaryRotate.key = QStringLiteral("rotaryGripper.rotateRelative");
        rotaryRotate.deviceLabel = QStringLiteral("旋转夹爪");
        rotaryRotate.actionLabel = QStringLiteral("相对旋转");
        rotaryRotate.defaultTimeoutMs = 15000;
        rotaryRotate.params = {
            FlowParamSpec{QStringLiteral("degrees"), QStringLiteral("角度"),
                          QStringLiteral("°"), -36000, 36000, 90, 1, 540},
            FlowParamSpec{QStringLiteral("syncPulses"), QStringLiteral("轴2同步位移"),
                          QStringLiteral("脉冲"), -100000, 100000, 50, 0, 0.0},
            FlowParamSpec{QStringLiteral("syncSpeed"), QStringLiteral("轴2同步速度"),
                          QStringLiteral("脉冲/秒"), 1, 60000, 50, 0, 200.0},
        };
        list.append(rotaryRotate);

        FlowActionSpec parallelGrasp;
        parallelGrasp.action = FlowAction::ParallelGrasp;
        parallelGrasp.device = FlowDevice::ParallelGripper;
        parallelGrasp.key = QStringLiteral("parallelGripper.grasp");
        parallelGrasp.deviceLabel = QStringLiteral("平行夹爪");
        parallelGrasp.actionLabel = QStringLiteral("夹取");
        parallelGrasp.defaultTimeoutMs = 5000;
        parallelGrasp.params = {
            FlowParamSpec{QStringLiteral("positionMm"), QStringLiteral("目标开口"),
                          QStringLiteral("mm"), 0, 20, 0.5, 2, 5.0},
        };
        list.append(parallelGrasp);

        FlowActionSpec parallelRelease;
        parallelRelease.action = FlowAction::ParallelRelease;
        parallelRelease.device = FlowDevice::ParallelGripper;
        parallelRelease.key = QStringLiteral("parallelGripper.release");
        parallelRelease.deviceLabel = QStringLiteral("平行夹爪");
        parallelRelease.actionLabel = QStringLiteral("释放");
        parallelRelease.defaultTimeoutMs = 5000;
        list.append(parallelRelease);

        FlowActionSpec pipetteZ;
        pipetteZ.action = FlowAction::PipetteMoveZAbsolute;
        pipetteZ.device = FlowDevice::Pipette;
        pipetteZ.key = QStringLiteral("pipette.moveZAbsolute");
        pipetteZ.deviceLabel = QStringLiteral("移液枪");
        pipetteZ.actionLabel = QStringLiteral("Z轴绝对移动");
        pipetteZ.defaultTimeoutMs = 10000;
        pipetteZ.params = {
            FlowParamSpec{QStringLiteral("positionMm"), QStringLiteral("目标位置"),
                          QStringLiteral("mm"), 0, 180, 1, 2, 50.0},
            FlowParamSpec{QStringLiteral("speedMmPerSec"), QStringLiteral("速度"),
                          QStringLiteral("mm/s"), 1, 400, 5, 1, 50.0},
        };
        list.append(pipetteZ);

        FlowActionSpec pipetteAspirate;
        pipetteAspirate.action = FlowAction::PipetteAspirate;
        pipetteAspirate.device = FlowDevice::Pipette;
        pipetteAspirate.key = QStringLiteral("pipette.aspirate");
        pipetteAspirate.deviceLabel = QStringLiteral("移液枪");
        pipetteAspirate.actionLabel = QStringLiteral("吸液");
        pipetteAspirate.defaultTimeoutMs = 15000;
        pipetteAspirate.params = {
            FlowParamSpec{QStringLiteral("volumeUl"), QStringLiteral("体积"),
                          QStringLiteral("uL"), 0.1, 1000, 10, 1, 500.0},
            FlowParamSpec{QStringLiteral("speedUlPerSec"), QStringLiteral("速度"),
                          QStringLiteral("uL/s"), 1, 1000, 10, 1, 100.0},
            FlowParamSpec{QStringLiteral("preVolumeUl"), QStringLiteral("预吸量"),
                          QStringLiteral("uL"), 0, 1000, 5, 1, 0.0},
        };
        list.append(pipetteAspirate);

        FlowActionSpec pipetteDispense;
        pipetteDispense.action = FlowAction::PipetteDispense;
        pipetteDispense.device = FlowDevice::Pipette;
        pipetteDispense.key = QStringLiteral("pipette.dispense");
        pipetteDispense.deviceLabel = QStringLiteral("移液枪");
        pipetteDispense.actionLabel = QStringLiteral("吐液");
        pipetteDispense.defaultTimeoutMs = 15000;
        pipetteDispense.params = {
            FlowParamSpec{QStringLiteral("volumeUl"), QStringLiteral("体积"),
                          QStringLiteral("uL"), 0.1, 1000, 10, 1, 500.0},
            FlowParamSpec{QStringLiteral("speedUlPerSec"), QStringLiteral("速度"),
                          QStringLiteral("uL/s"), 1, 1000, 10, 1, 100.0},
            FlowParamSpec{QStringLiteral("returnVolumeUl"), QStringLiteral("回吐量"),
                          QStringLiteral("uL"), 0, 1000, 1, 1, 0.0},
            FlowParamSpec{QStringLiteral("returnSpeedUlPerSec"), QStringLiteral("回吐速度"),
                          QStringLiteral("uL/s"), 0, 1000, 1, 1, 10.0},
        };
        list.append(pipetteDispense);

        return list;
    }();

    return specs;
}

const FlowActionSpec* FlowProgram::findSpec(FlowAction action)
{
    const QVector<FlowActionSpec>& specs = actionSpecs();
    for (const FlowActionSpec& spec : specs) {
        if (spec.action == action) {
            return &spec;
        }
    }
    return nullptr;
}

FlowStep FlowProgram::defaultStep(FlowAction action)
{
    FlowStep step;
    step.action = action;
    step.settleMs = 200;

    const FlowActionSpec* spec = findSpec(action);
    if (spec != nullptr) {
        step.timeoutMs = spec->defaultTimeoutMs;
        for (const FlowParamSpec& param : spec->params) {
            step.params.insert(param.key, param.defaultValue);
        }
    }
    return step;
}

// ---------------------------------------------------------------------------
//  默认 20 步
// ---------------------------------------------------------------------------
FlowProgram FlowProgram::defaultProgram()
{
    FlowProgram program;

    auto add = [&program](FlowAction action, const QVariantMap& params, const QString& note) {
        FlowStep step = FlowProgram::defaultStep(action);
        for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
            step.params.insert(it.key(), it.value());
        }
        step.note = note;
        program.steps.append(step);
    };

    auto motorStep = [](int axis, int pulses) {
        return QVariantMap{{QStringLiteral("axis"), axis},
                           {QStringLiteral("pulses"), pulses}};
    };

    add(FlowAction::ParallelGrasp,
        QVariantMap{{QStringLiteral("positionMm"), 5.0}},
        QStringLiteral("平行夹爪闭合"));

    add(FlowAction::MotorMoveAbsolute, motorStep(1, -210000), QStringLiteral("轴1移到取料位"));
    add(FlowAction::MotorMoveAbsolute, motorStep(2, 55000), QStringLiteral("轴2移到取料位"));

    add(FlowAction::RotaryGrip, QVariantMap(), QStringLiteral("旋转夹爪闭合"));
    add(FlowAction::RotaryRotateRelative,
        QVariantMap{{QStringLiteral("degrees"), 540.0}},
        QStringLiteral("正向旋转540度"));

    add(FlowAction::MotorMoveAbsolute, motorStep(2, 0), QStringLiteral("轴2回0"));
    add(FlowAction::MotorMoveAbsolute, motorStep(1, 85000), QStringLiteral("轴1移到吸液位"));

    add(FlowAction::PipetteMoveZAbsolute,
        QVariantMap{{QStringLiteral("positionMm"), 50.0},
                    {QStringLiteral("speedMmPerSec"), 50.0}},
        QStringLiteral("Z轴下到50mm"));

    add(FlowAction::PipetteAspirate,
        QVariantMap{{QStringLiteral("volumeUl"), 500.0},
                    {QStringLiteral("speedUlPerSec"), 100.0},
                    {QStringLiteral("preVolumeUl"), 0.0}},
        QStringLiteral("吸液500uL"));

    add(FlowAction::PipetteMoveZAbsolute,
        QVariantMap{{QStringLiteral("positionMm"), 0.0},
                    {QStringLiteral("speedMmPerSec"), 50.0}},
        QStringLiteral("Z轴回0"));

    add(FlowAction::MotorMoveAbsolute, motorStep(1, 195000), QStringLiteral("轴1移到吐液位"));

    add(FlowAction::PipetteMoveZAbsolute,
        QVariantMap{{QStringLiteral("positionMm"), 50.0},
                    {QStringLiteral("speedMmPerSec"), 50.0}},
        QStringLiteral("Z轴下到50mm"));

    add(FlowAction::PipetteDispense,
        QVariantMap{{QStringLiteral("volumeUl"), 500.0},
                    {QStringLiteral("speedUlPerSec"), 100.0},
                    {QStringLiteral("returnVolumeUl"), 0.0},
                    {QStringLiteral("returnSpeedUlPerSec"), 10.0}},
        QStringLiteral("吐液500uL"));

    add(FlowAction::PipetteMoveZAbsolute,
        QVariantMap{{QStringLiteral("positionMm"), 0.0},
                    {QStringLiteral("speedMmPerSec"), 50.0}},
        QStringLiteral("Z轴回0"));

    add(FlowAction::MotorMoveAbsolute, motorStep(1, -210000), QStringLiteral("轴1回取料位"));
    add(FlowAction::MotorMoveAbsolute, motorStep(2, 55000), QStringLiteral("轴2到取料位"));

    add(FlowAction::RotaryRotateRelative,
        QVariantMap{{QStringLiteral("degrees"), -540.0},
                    {QStringLiteral("syncPulses"), 300},
                    {QStringLiteral("syncSpeed"), 200}},
        QStringLiteral("反向旋转540度（轴2低速跟随拧盖）"));
    add(FlowAction::RotaryRelease, QVariantMap(), QStringLiteral("旋转夹爪释放"));

    add(FlowAction::MotorMoveAbsolute, motorStep(2, 0), QStringLiteral("轴2回0"));
    add(FlowAction::MotorMoveAbsolute, motorStep(1, 0), QStringLiteral("轴1回0"));

    return program;
}

// ---------------------------------------------------------------------------
//  描述文本
// ---------------------------------------------------------------------------
QString FlowStep::paramSummary() const
{
    switch (action) {
    case FlowAction::MotorMoveAbsolute:
        return QStringLiteral("轴%1 → %2 脉冲")
            .arg(params.value(QStringLiteral("axis")).toInt())
            .arg(qRound64(params.value(QStringLiteral("pulses")).toDouble()));
    case FlowAction::RotaryGrip:
    case FlowAction::RotaryRelease:
    case FlowAction::ParallelRelease:
        return QString();
    case FlowAction::RotaryRotateRelative: {
        QString text = QStringLiteral("%1°")
                           .arg(params.value(QStringLiteral("degrees")).toDouble(), 0, 'f', 1);
        const double syncPulses = params.value(QStringLiteral("syncPulses")).toDouble();
        if (qAbs(syncPulses) > 1e-9) {
            text += QStringLiteral("，轴2同步 %1 脉冲 @ %2 脉冲/秒")
                        .arg(qRound64(syncPulses))
                        .arg(qRound64(params.value(QStringLiteral("syncSpeed")).toDouble()));
        }
        return text;
    }
    case FlowAction::ParallelGrasp:
        return QStringLiteral("夹取到 %1 mm")
            .arg(params.value(QStringLiteral("positionMm")).toDouble(), 0, 'f', 2);
    case FlowAction::PipetteMoveZAbsolute:
        return QStringLiteral("Z → %1 mm @ %2 mm/s")
            .arg(params.value(QStringLiteral("positionMm")).toDouble(), 0, 'f', 2)
            .arg(params.value(QStringLiteral("speedMmPerSec")).toDouble(), 0, 'f', 1);
    case FlowAction::PipetteAspirate:
        return QStringLiteral("%1 uL @ %2 uL/s，预吸 %3 uL")
            .arg(params.value(QStringLiteral("volumeUl")).toDouble(), 0, 'f', 1)
            .arg(params.value(QStringLiteral("speedUlPerSec")).toDouble(), 0, 'f', 1)
            .arg(params.value(QStringLiteral("preVolumeUl")).toDouble(), 0, 'f', 1);
    case FlowAction::PipetteDispense:
        return QStringLiteral("%1 uL @ %2 uL/s，回吐 %3 uL")
            .arg(params.value(QStringLiteral("volumeUl")).toDouble(), 0, 'f', 1)
            .arg(params.value(QStringLiteral("speedUlPerSec")).toDouble(), 0, 'f', 1)
            .arg(params.value(QStringLiteral("returnVolumeUl")).toDouble(), 0, 'f', 1);
    }
    return QString();
}

QString FlowStep::describe() const
{
    const FlowActionSpec* spec = FlowProgram::findSpec(action);
    if (spec == nullptr) {
        return QStringLiteral("未知动作");
    }

    QString text = spec->deviceLabel + QStringLiteral(" ") + spec->actionLabel;
    const QString summary = paramSummary();
    if (!summary.isEmpty()) {
        text += QStringLiteral("：") + summary;
    }
    return text;
}

// ---------------------------------------------------------------------------
//  JSON
// ---------------------------------------------------------------------------
QJsonObject FlowProgram::toJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);

    QJsonArray array;
    for (const FlowStep& step : steps) {
        const FlowActionSpec* spec = findSpec(step.action);
        if (spec == nullptr) {
            continue;
        }

        QJsonObject object;
        object.insert(QStringLiteral("enabled"), step.enabled);
        object.insert(QStringLiteral("action"), spec->key);
        object.insert(QStringLiteral("timeoutMs"), step.timeoutMs);
        object.insert(QStringLiteral("settleMs"), step.settleMs);
        object.insert(QStringLiteral("note"), step.note);

        QJsonObject params;
        for (const FlowParamSpec& param : spec->params) {
            params.insert(param.key, step.params.value(param.key, param.defaultValue).toDouble());
        }
        object.insert(QStringLiteral("params"), params);

        array.append(object);
    }

    root.insert(QStringLiteral("steps"), array);
    return root;
}

bool FlowProgram::fromJson(const QJsonObject& object, FlowProgram* program, QString* error)
{
    if (program == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("内部错误：程序指针为空");
        }
        return false;
    }

    const QJsonValue stepsValue = object.value(QStringLiteral("steps"));
    if (!stepsValue.isArray()) {
        if (error != nullptr) {
            *error = QStringLiteral("缺少 steps 数组");
        }
        return false;
    }

    FlowProgram result;
    const QJsonArray array = stepsValue.toArray();
    for (int i = 0; i < array.size(); ++i) {
        if (!array.at(i).isObject()) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步不是对象").arg(i + 1);
            }
            return false;
        }

        const QJsonObject stepObject = array.at(i).toObject();
        const QString actionKey = stepObject.value(QStringLiteral("action")).toString();
        const FlowActionSpec* spec = findSpecByKey(actionKey);
        if (spec == nullptr) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步动作未知：%2").arg(i + 1).arg(actionKey);
            }
            return false;
        }

        FlowStep step = defaultStep(spec->action);
        step.enabled = stepObject.value(QStringLiteral("enabled")).toBool(true);
        step.timeoutMs = stepObject.value(QStringLiteral("timeoutMs")).toInt(step.timeoutMs);
        step.settleMs = stepObject.value(QStringLiteral("settleMs")).toInt(step.settleMs);
        step.note = stepObject.value(QStringLiteral("note")).toString();

        const QJsonObject params = stepObject.value(QStringLiteral("params")).toObject();
        for (const FlowParamSpec& param : spec->params) {
            step.params.insert(param.key,
                               params.value(param.key).toDouble(param.defaultValue));
        }

        result.steps.append(step);
    }

    if (result.steps.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("流程为空");
        }
        return false;
    }

    *program = result;
    return true;
}

// ---------------------------------------------------------------------------
//  校验
// ---------------------------------------------------------------------------
bool FlowProgram::validate(QString* error) const
{
    int enabled = 0;

    for (int i = 0; i < steps.size(); ++i) {
        const FlowStep& step = steps.at(i);
        if (!step.enabled) {
            continue;
        }
        ++enabled;

        const FlowActionSpec* spec = findSpec(step.action);
        if (spec == nullptr) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步动作类型无效").arg(i + 1);
            }
            return false;
        }

        for (const FlowParamSpec& param : spec->params) {
            if (!step.params.contains(param.key)) {
                if (error != nullptr) {
                    *error = QStringLiteral("第 %1 步缺少参数「%2」").arg(i + 1).arg(param.label);
                }
                return false;
            }

            const double value = step.params.value(param.key).toDouble();
            if (value < param.minValue - 1e-9 || value > param.maxValue + 1e-9) {
                if (error != nullptr) {
                    *error = QStringLiteral("第 %1 步「%2」超出范围（%3 ~ %4）")
                                 .arg(i + 1)
                                 .arg(param.label)
                                 .arg(param.minValue)
                                 .arg(param.maxValue);
                }
                return false;
            }
        }

        if (step.action == FlowAction::MotorMoveAbsolute) {
            const double axis = step.params.value(QStringLiteral("axis")).toDouble();
            if (qAbs(axis - qRound(axis)) > 1e-9) {
                if (error != nullptr) {
                    *error = QStringLiteral("第 %1 步轴号必须是 1 或 2").arg(i + 1);
                }
                return false;
            }
        }

        if (step.action == FlowAction::RotaryRotateRelative &&
            qAbs(step.params.value(QStringLiteral("degrees")).toDouble()) < 1e-9) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步旋转角度不能为 0").arg(i + 1);
            }
            return false;
        }

        if (step.timeoutMs < 1000 || step.timeoutMs > 600000) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步超时必须在 1 ~ 600 秒之间").arg(i + 1);
            }
            return false;
        }

        if (step.settleMs < 0 || step.settleMs > 10000) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 步完成延时必须在 0 ~ 10000 ms 之间").arg(i + 1);
            }
            return false;
        }
    }

    if (enabled == 0) {
        if (error != nullptr) {
            *error = QStringLiteral("没有启用的步骤");
        }
        return false;
    }

    return true;
}

int FlowProgram::enabledCount() const
{
    int count = 0;
    for (const FlowStep& step : steps) {
        if (step.enabled) {
            ++count;
        }
    }
    return count;
}
