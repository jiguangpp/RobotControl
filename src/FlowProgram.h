#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QVector>

/**
 * 总流程的数据模型。
 *
 * 这里只描述"要做什么"，不关心设备怎么连、线程怎么跑：
 *   - FlowActionSpec 声明每种动作有哪些参数、单位、范围（界面按它自动生成输入框）
 *   - FlowStep       是一步具体的动作 + 参数 + 超时
 *   - FlowProgram    是整条流程，可保存成 JSON、可从 JSON 读回
 *
 * 以后加机械臂时，只需要在这里增加动作类型和参数声明，界面和 KV 文件格式都能复用。
 */

enum class FlowDevice {
    Motor,           // 轴1 / 轴2（EtherCAT）
    RotaryGripper,   // 旋转夹爪
    ParallelGripper, // 平行夹爪 Z-EFG
    Pipette          // 移液枪
};

enum class FlowAction {
    MotorMoveAbsolute,
    RotaryGrip,
    RotaryRelease,
    RotaryRotateRelative,
    ParallelGrasp,
    ParallelRelease,
    PipetteMoveZAbsolute,
    PipetteAspirate,
    PipetteDispense
};

struct FlowParamSpec {
    QString key;           // JSON / 内部使用的参数名
    QString label;         // 界面显示名
    QString unit;          // 单位，空表示无单位
    double minValue = 0.0;
    double maxValue = 0.0;
    double step = 1.0;
    int decimals = 0;      // 0 用整数输入框，>0 用小数输入框
    double defaultValue = 0.0;
};

struct FlowActionSpec {
    FlowAction action;
    FlowDevice device;
    QString key;            // JSON 里的动作名，例如 "motor.moveAbsolute"
    QString deviceLabel;    // 界面显示，例如 "轴1/轴2电机"
    QString actionLabel;    // 界面显示，例如 "绝对移动"
    int defaultTimeoutMs = 15000;
    QVector<FlowParamSpec> params;
};

struct FlowStep {
    bool enabled = true;
    FlowAction action = FlowAction::MotorMoveAbsolute;
    QVariantMap params;
    int timeoutMs = 15000;
    int settleMs = 200;
    QString note;

    /** 只返回参数摘要，例如 "轴1 → -210000 脉冲"。 */
    QString paramSummary() const;

    /** 完整描述，例如 "轴1/轴2电机 绝对移动：轴1 → -210000 脉冲"。 */
    QString describe() const;
};

struct FlowProgram {
    QVector<FlowStep> steps;

    /** 界面里可选的 9 种动作及其参数定义。 */
    static const QVector<FlowActionSpec>& actionSpecs();
    static const FlowActionSpec* findSpec(FlowAction action);

    /** 按动作类型创建一步，参数填默认值。 */
    static FlowStep defaultStep(FlowAction action);

    /** 当前需求的默认 20 步流程。 */
    static FlowProgram defaultProgram();

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject& object, FlowProgram* program, QString* error);

    /** 校验启用的步骤：参数范围、轴号、超时等。 */
    bool validate(QString* error) const;
    int enabledCount() const;
};
