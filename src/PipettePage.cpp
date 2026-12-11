#include "PipettePage.h"

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

#include "PipetteService.h"

namespace {

const QString kOkStyle = QStringLiteral("color:#27ae60; font-weight:bold;");
const QString kErrorStyle = QStringLiteral("color:#c0392b; font-weight:bold;");
const QString kBusyStyle = QStringLiteral("color:#e67e22; font-weight:bold;");
const QString kIdleStyle = QStringLiteral("color:#666;");

QLabel* makeValueLabel(QWidget* parent)
{
    auto* label = new QLabel(QStringLiteral("--"), parent);
    label->setMinimumWidth(180);
    return label;
}

}  // namespace

PipettePage::PipettePage(PipetteService* service, QWidget* parent)
    : QWidget(parent), service_(service)
{
    Q_ASSERT(service_ != nullptr);

    connect(service_, &PipetteService::opened, this, &PipettePage::onOpened);
    connect(service_, &PipetteService::closed, this, &PipettePage::onClosed);
    connect(service_, &PipetteService::statusUpdated, this, &PipettePage::onStatusUpdated);
    connect(service_, &PipetteService::actionFinished, this, &PipettePage::onActionFinished);
    connect(service_, &PipetteService::errorOccurred, this, &PipettePage::onErrorOccurred);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(12);

    // ---- 串口连接 ----
    auto* portBox = new QGroupBox(QStringLiteral("Modbus RTU 连接（115200 8N1）"), this);
    auto* portLayout = new QHBoxLayout(portBox);
    portLayout->setSpacing(8);

    portLayout->addWidget(new QLabel(QStringLiteral("串口"), portBox));
    portEdit_ = new QLineEdit(QStringLiteral("/dev/ttyUSB1"), portBox);
    portEdit_->setMinimumWidth(130);
    portLayout->addWidget(portEdit_);

    portLayout->addWidget(new QLabel(QStringLiteral("设备 ID"), portBox));
    idSpin_ = new QSpinBox(portBox);
    idSpin_->setRange(1, 247);
    idSpin_->setValue(1);
    portLayout->addWidget(idSpin_);

    openButton_ = new QPushButton(QStringLiteral("打开串口"), portBox);
    openButton_->setMinimumWidth(100);
    portLayout->addWidget(openButton_);

    portLabel_ = new QLabel(QStringLiteral("未连接"), portBox);
    portLabel_->setStyleSheet(kErrorStyle);
    portLayout->addWidget(portLabel_);
    portLayout->addStretch();

    root->addWidget(portBox);

    auto* hint = new QLabel(
        QStringLiteral("Z 轴以顶部光电位为 0 点（行程 180 mm）；首次使用请先归位。"
                       "退 Tip 前请确认下方有 Tip 收集盒。"),
        this);
    hint->setStyleSheet(kIdleStyle);
    root->addWidget(hint);

    // ---- 实时状态 ----
    auto* statusBox = new QGroupBox(QStringLiteral("实时状态"), this);
    auto* statusLayout = new QGridLayout(statusBox);
    statusLayout->setHorizontalSpacing(16);
    statusLayout->setVerticalSpacing(6);

    runStateLabel_ = makeValueLabel(statusBox);
    errorLabel_ = makeValueLabel(statusBox);
    tipLabel_ = makeValueLabel(statusBox);
    zPositionLabel_ = makeValueLabel(statusBox);
    zSpeedLabel_ = makeValueLabel(statusBox);
    volumeLabel_ = makeValueLabel(statusBox);
    pressureLabel_ = makeValueLabel(statusBox);
    tempLabel_ = makeValueLabel(statusBox);

    statusLayout->addWidget(runStateLabel_, 0, 0);
    statusLayout->addWidget(errorLabel_, 0, 1);
    statusLayout->addWidget(tipLabel_, 0, 2);
    statusLayout->addWidget(zPositionLabel_, 1, 0);
    statusLayout->addWidget(zSpeedLabel_, 1, 1);
    statusLayout->addWidget(volumeLabel_, 1, 2);
    statusLayout->addWidget(pressureLabel_, 2, 0);
    statusLayout->addWidget(tempLabel_, 2, 1);
    statusLayout->setColumnStretch(2, 1);

    root->addWidget(statusBox);

    // ---- Z 轴 / 移液 ----
    auto* deviceRow = new QHBoxLayout;
    deviceRow->setSpacing(12);

    auto* zBox = new QGroupBox(QStringLiteral("Z 轴运动"), this);
    auto* zLayout = new QGridLayout(zBox);
    zLayout->setHorizontalSpacing(8);
    zLayout->setVerticalSpacing(8);

    absPositionSpin_ = new QDoubleSpinBox(zBox);
    absPositionSpin_->setRange(0.0, 180.0);
    absPositionSpin_->setDecimals(1);
    absPositionSpin_->setSingleStep(1.0);
    absPositionSpin_->setSuffix(QStringLiteral(" mm"));
    absPositionSpin_->setValue(50.0);

    zSpeedSpin_ = new QDoubleSpinBox(zBox);
    zSpeedSpin_->setRange(1.0, 400.0);
    zSpeedSpin_->setDecimals(1);
    zSpeedSpin_->setSingleStep(5.0);
    zSpeedSpin_->setSuffix(QStringLiteral(" mm/s"));
    zSpeedSpin_->setValue(50.0);

    relStepSpin_ = new QDoubleSpinBox(zBox);
    relStepSpin_->setRange(0.1, 180.0);
    relStepSpin_->setDecimals(1);
    relStepSpin_->setSingleStep(1.0);
    relStepSpin_->setSuffix(QStringLiteral(" mm"));
    relStepSpin_->setValue(5.0);

    moveAbsButton_ = new QPushButton(QStringLiteral("绝对移动"), zBox);
    moveRelButton_ = new QPushButton(QStringLiteral("相对移动"), zBox);
    moveUpButton_ = new QPushButton(QStringLiteral("上升"), zBox);
    moveDownButton_ = new QPushButton(QStringLiteral("下降"), zBox);
    zResetButton_ = new QPushButton(QStringLiteral("Z 轴复位"), zBox);
    for (QPushButton* button :
         {moveAbsButton_, moveRelButton_, moveUpButton_, moveDownButton_, zResetButton_}) {
        button->setMinimumHeight(30);
    }

    zLayout->addWidget(new QLabel(QStringLiteral("目标位置"), zBox), 0, 0);
    zLayout->addWidget(absPositionSpin_, 0, 1);
    zLayout->addWidget(moveAbsButton_, 0, 2);
    zLayout->addWidget(new QLabel(QStringLiteral("速度"), zBox), 1, 0);
    zLayout->addWidget(zSpeedSpin_, 1, 1);
    zLayout->addWidget(new QLabel(QStringLiteral("相对位移"), zBox), 2, 0);
    zLayout->addWidget(relStepSpin_, 2, 1);
    zLayout->addWidget(moveRelButton_, 2, 2);
    zLayout->addWidget(moveUpButton_, 3, 0);
    zLayout->addWidget(moveDownButton_, 3, 1);
    zLayout->addWidget(zResetButton_, 3, 2);
    zLayout->addWidget(new QLabel(QStringLiteral("上升 = 负位移，下降 = 正位移"), zBox), 4, 0,
                       1, 3);

    auto* pipetteBox = new QGroupBox(QStringLiteral("吸液 / 吐液 / 退 Tip"), this);
    auto* pipetteLayout = new QGridLayout(pipetteBox);
    pipetteLayout->setHorizontalSpacing(8);
    pipetteLayout->setVerticalSpacing(8);

    aspirateVolumeSpin_ = new QDoubleSpinBox(pipetteBox);
    aspirateVolumeSpin_->setRange(0.1, 1000.0);
    aspirateVolumeSpin_->setDecimals(1);
    aspirateVolumeSpin_->setSingleStep(10.0);
    aspirateVolumeSpin_->setSuffix(QStringLiteral(" uL"));
    aspirateVolumeSpin_->setValue(100.0);

    aspirateSpeedSpin_ = new QDoubleSpinBox(pipetteBox);
    aspirateSpeedSpin_->setRange(1.0, 1000.0);
    aspirateSpeedSpin_->setDecimals(1);
    aspirateSpeedSpin_->setSingleStep(10.0);
    aspirateSpeedSpin_->setSuffix(QStringLiteral(" uL/s"));
    aspirateSpeedSpin_->setValue(100.0);

    preVolumeSpin_ = new QDoubleSpinBox(pipetteBox);
    preVolumeSpin_->setRange(0.0, 1000.0);
    preVolumeSpin_->setDecimals(1);
    preVolumeSpin_->setSingleStep(10.0);
    preVolumeSpin_->setSuffix(QStringLiteral(" uL"));
    preVolumeSpin_->setValue(0.0);

    dispenseVolumeSpin_ = new QDoubleSpinBox(pipetteBox);
    dispenseVolumeSpin_->setRange(0.1, 1000.0);
    dispenseVolumeSpin_->setDecimals(1);
    dispenseVolumeSpin_->setSingleStep(10.0);
    dispenseVolumeSpin_->setSuffix(QStringLiteral(" uL"));
    dispenseVolumeSpin_->setValue(100.0);

    dispenseSpeedSpin_ = new QDoubleSpinBox(pipetteBox);
    dispenseSpeedSpin_->setRange(1.0, 1000.0);
    dispenseSpeedSpin_->setDecimals(1);
    dispenseSpeedSpin_->setSingleStep(10.0);
    dispenseSpeedSpin_->setSuffix(QStringLiteral(" uL/s"));
    dispenseSpeedSpin_->setValue(100.0);

    returnVolumeSpin_ = new QDoubleSpinBox(pipetteBox);
    returnVolumeSpin_->setRange(0.0, 1000.0);
    returnVolumeSpin_->setDecimals(1);
    returnVolumeSpin_->setSingleStep(1.0);
    returnVolumeSpin_->setSuffix(QStringLiteral(" uL"));
    returnVolumeSpin_->setValue(10.0);

    returnSpeedSpin_ = new QDoubleSpinBox(pipetteBox);
    returnSpeedSpin_->setRange(0.0, 1000.0);
    returnSpeedSpin_->setDecimals(1);
    returnSpeedSpin_->setSingleStep(1.0);
    returnSpeedSpin_->setSuffix(QStringLiteral(" uL/s"));
    returnSpeedSpin_->setValue(10.0);

    aspirateButton_ = new QPushButton(QStringLiteral("吸液"), pipetteBox);
    dispenseButton_ = new QPushButton(QStringLiteral("吐液"), pipetteBox);
    ejectButton_ = new QPushButton(QStringLiteral("退 Tip 头"), pipetteBox);
    for (QPushButton* button : {aspirateButton_, dispenseButton_, ejectButton_}) {
        button->setMinimumHeight(30);
    }

    pipetteLayout->addWidget(new QLabel(QStringLiteral("吸液量"), pipetteBox), 0, 0);
    pipetteLayout->addWidget(aspirateVolumeSpin_, 0, 1);
    pipetteLayout->addWidget(new QLabel(QStringLiteral("吸液速度"), pipetteBox), 0, 2);
    pipetteLayout->addWidget(aspirateSpeedSpin_, 0, 3);
    pipetteLayout->addWidget(new QLabel(QStringLiteral("预吸量"), pipetteBox), 1, 0);
    pipetteLayout->addWidget(preVolumeSpin_, 1, 1);
    pipetteLayout->addWidget(aspirateButton_, 1, 2, 1, 2);

    pipetteLayout->addWidget(new QLabel(QStringLiteral("吐液量"), pipetteBox), 2, 0);
    pipetteLayout->addWidget(dispenseVolumeSpin_, 2, 1);
    pipetteLayout->addWidget(new QLabel(QStringLiteral("吐液速度"), pipetteBox), 2, 2);
    pipetteLayout->addWidget(dispenseSpeedSpin_, 2, 3);
    pipetteLayout->addWidget(new QLabel(QStringLiteral("回吸量"), pipetteBox), 3, 0);
    pipetteLayout->addWidget(returnVolumeSpin_, 3, 1);
    pipetteLayout->addWidget(new QLabel(QStringLiteral("回吸速度"), pipetteBox), 3, 2);
    pipetteLayout->addWidget(returnSpeedSpin_, 3, 3);
    pipetteLayout->addWidget(dispenseButton_, 4, 0, 1, 2);

    auto* ejectHint = new QLabel(
        QStringLiteral("退 Tip 速度/距离使用设备内参数（出厂 20 mm/s、5 mm）"), pipetteBox);
    ejectHint->setStyleSheet(kIdleStyle);
    pipetteLayout->addWidget(ejectHint, 5, 0, 1, 4);
    pipetteLayout->addWidget(ejectButton_, 6, 0, 1, 2);

    deviceRow->addWidget(zBox);
    deviceRow->addWidget(pipetteBox);
    root->addLayout(deviceRow);

    // ---- 通用动作 ----
    auto* actionRow = new QHBoxLayout;
    homeButton_ = new QPushButton(QStringLiteral("设备归位（移液轴 + Z 轴）"), this);
    stopButton_ = new QPushButton(QStringLiteral("停止 / 中止当前动作"), this);
    homeButton_->setMinimumHeight(34);
    stopButton_->setMinimumHeight(34);
    stopButton_->setStyleSheet(QStringLiteral("QPushButton { color:#c0392b; font-weight:bold; }"));
    actionRow->addWidget(homeButton_);
    actionRow->addWidget(stopButton_);
    actionRow->addStretch();
    root->addLayout(actionRow);
    root->addStretch();

    // ---- 界面请求 -> PipetteService（内部再投递到工作线程） ----
    connect(openButton_, &QPushButton::clicked, this, &PipettePage::onOpenClicked);
    connect(moveAbsButton_, &QPushButton::clicked, this, [this]() {
        service_->moveZAbsolute(absPositionSpin_->value(), zSpeedSpin_->value());
    });
    connect(moveRelButton_, &QPushButton::clicked, this, [this]() {
        service_->moveZRelative(relStepSpin_->value(), zSpeedSpin_->value());
    });
    connect(moveUpButton_, &QPushButton::clicked, this, [this]() {
        service_->moveZRelative(-std::fabs(relStepSpin_->value()), zSpeedSpin_->value());
    });
    connect(moveDownButton_, &QPushButton::clicked, this, [this]() {
        service_->moveZRelative(std::fabs(relStepSpin_->value()), zSpeedSpin_->value());
    });
    connect(zResetButton_, &QPushButton::clicked, service_, &PipetteService::resetZ);
    connect(aspirateButton_, &QPushButton::clicked, this, [this]() {
        service_->aspirate(aspirateVolumeSpin_->value(), aspirateSpeedSpin_->value(),
                           preVolumeSpin_->value());
    });
    connect(dispenseButton_, &QPushButton::clicked, this, [this]() {
        service_->dispense(dispenseVolumeSpin_->value(), dispenseSpeedSpin_->value(),
                           returnVolumeSpin_->value(), returnSpeedSpin_->value());
    });
    connect(ejectButton_, &QPushButton::clicked, service_, &PipetteService::ejectTip);
    connect(homeButton_, &QPushButton::clicked, service_, &PipetteService::home);
    connect(stopButton_, &QPushButton::clicked, service_, &PipetteService::stop);

    setPortUi(false);
}

QString PipettePage::runStateText(quint16 state)
{
    return QString::fromStdString(Pipette::runStateText(state));
}

QString PipettePage::versionText(quint16 version)
{
    return QStringLiteral("V%1.%2.%3")
        .arg(version >> 12)
        .arg((version >> 8) & 0x0F)
        .arg(version & 0xFF);
}

void PipettePage::onOpenClicked()
{
    if (portOpen_) {
        service_->closePort();
        return;
    }

    const QString port = portEdit_->text().trimmed();
    if (port.isEmpty()) {
        emit logMessage(QStringLiteral("串口名不能为空"));
        return;
    }

    openButton_->setEnabled(false);
    portLabel_->setText(QStringLiteral("正在打开..."));
    portLabel_->setStyleSheet(kBusyStyle);

    emit logMessage(QStringLiteral("正在打开移液枪串口 %1 ...").arg(port));
    service_->openPort(port, idSpin_->value());
}

void PipettePage::onOpened(bool ok, const QString& message, quint16 deviceType,
                           quint16 version)
{
    setPortUi(ok);
    if (ok) {
        portLabel_->setText(QStringLiteral("已连接（0x%1 / %2）")
                                .arg(deviceType, 4, 16, QChar('0'))
                                .arg(versionText(version)));
        portLabel_->setStyleSheet(kOkStyle);
        emit logMessage(QStringLiteral("移液枪串口已打开：设备类型 0x%1，固件 %2")
                            .arg(deviceType, 4, 16, QChar('0'))
                            .arg(versionText(version)));
    } else {
        portLabel_->setText(QStringLiteral("打开失败"));
        portLabel_->setStyleSheet(kErrorStyle);
        emit logMessage(QStringLiteral("打开移液枪串口失败：%1").arg(message));
    }
}

void PipettePage::onClosed()
{
    setPortUi(false);
    runStateLabel_->setText(QStringLiteral("运行状态：--"));
    runStateLabel_->setStyleSheet(kIdleStyle);
    errorLabel_->setText(QStringLiteral("故障码：--"));
    errorLabel_->setStyleSheet(kIdleStyle);
    tipLabel_->setText(QStringLiteral("Tip：--"));
    tipLabel_->setStyleSheet(kIdleStyle);
    zPositionLabel_->setText(QStringLiteral("Z 位置：--"));
    zSpeedLabel_->setText(QStringLiteral("Z 速度：--"));
    volumeLabel_->setText(QStringLiteral("容量 / 剩余：--"));
    pressureLabel_->setText(QStringLiteral("气压：--"));
    tempLabel_->setText(QStringLiteral("温度：--"));
    emit logMessage(QStringLiteral("移液枪串口已关闭"));
}

void PipettePage::onStatusUpdated(const PipetteStatus& status)
{
    // 只有 1 吸液 / 2 吐液 / 3 退Tip / 4 探液 / 6 复位 才算忙碌。
    // 5 保持中表示 Tip 内已有液体、正在防滴落，是正常待命状态，
    // 必须允许继续吐液、退 Tip 或移动 Z 轴。
    busy_ = status.runState == 1 || status.runState == 2 || status.runState == 3 ||
            status.runState == 4 || status.runState == 6;
    updateActionEnabled();

    runStateLabel_->setText(
        QStringLiteral("运行状态：%1 (%2)")
            .arg(runStateText(status.runState))
            .arg(status.runState));
    runStateLabel_->setStyleSheet(busy_ ? kBusyStyle
                                        : (status.runState == 99 ? kErrorStyle : kOkStyle));

    errorLabel_->setText(QStringLiteral("故障码：%1").arg(status.errorCode));
    errorLabel_->setStyleSheet(status.errorCode == 0 ? kIdleStyle : kErrorStyle);

    tipLabel_->setText(status.tipPresent != 0 ? QStringLiteral("Tip：在位")
                                              : QStringLiteral("Tip：不在位"));
    tipLabel_->setStyleSheet(status.tipPresent != 0 ? kOkStyle : kErrorStyle);

    zPositionLabel_->setText(
        QStringLiteral("Z 位置：%1 mm").arg(status.zPositionMm, 0, 'f', 1));
    zSpeedLabel_->setText(
        QStringLiteral("Z 速度：%1 mm/s").arg(status.zSpeedMmPerSec, 0, 'f', 1));
    volumeLabel_->setText(QStringLiteral("容量 / 剩余：%1 / %2 uL")
                              .arg(status.maxVolumeUl, 0, 'f', 1)
                              .arg(status.remainingVolumeUl, 0, 'f', 1));
    pressureLabel_->setText(
        QStringLiteral("气压：%1 Pa（峰峰 %2）").arg(status.pressurePa).arg(status.pressurePeakToPeakPa));
    tempLabel_->setText(QStringLiteral("温度：%1 ℃    电容：%2 pF")
                            .arg(status.chamberTempC, 0, 'f', 1)
                            .arg(status.capacitancePf));
}

void PipettePage::onActionFinished(const QString& action, bool ok, const QString& message)
{
    if (ok) {
        emit logMessage(QStringLiteral("[移液枪] %1：%2").arg(action, message));
    } else {
        emit logMessage(QStringLiteral("[移液枪] %1 失败：%2").arg(action, message));
    }
}

void PipettePage::onErrorOccurred(const QString& text)
{
    emit logMessage(QStringLiteral("[移液枪] %1").arg(text));
}

void PipettePage::setPortUi(bool open)
{
    portOpen_ = open;
    if (!open) {
        busy_ = false;
    }

    openButton_->setEnabled(true);
    openButton_->setText(open ? QStringLiteral("关闭串口") : QStringLiteral("打开串口"));
    portEdit_->setEnabled(!open);
    idSpin_->setEnabled(!open);
    updateActionEnabled();
}

void PipettePage::updateActionEnabled()
{
    const bool ready = portOpen_ && !busy_;

    moveAbsButton_->setEnabled(ready);
    moveRelButton_->setEnabled(ready);
    moveUpButton_->setEnabled(ready);
    moveDownButton_->setEnabled(ready);
    zResetButton_->setEnabled(ready);
    aspirateButton_->setEnabled(ready);
    dispenseButton_->setEnabled(ready);
    ejectButton_->setEnabled(ready);
    homeButton_->setEnabled(ready);
    stopButton_->setEnabled(portOpen_);
}
