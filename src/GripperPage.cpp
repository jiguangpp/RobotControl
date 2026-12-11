#include "GripperPage.h"

#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "GripperService.h"

namespace {

const QString kOkStyle =
    QStringLiteral("color:#27ae60; font-weight:bold;");
const QString kErrorStyle =
    QStringLiteral("color:#c0392b; font-weight:bold;");
const QString kPendingStyle =
    QStringLiteral("color:#e67e22; font-weight:bold;");
const QString kIdleStyle = QStringLiteral("color:#666;");

}  // namespace

GripperPage::GripperPage(GripperService* service, QWidget* parent)
    : QWidget(parent), service_(service)
{
    Q_ASSERT(service_ != nullptr);

    connect(service_, &GripperService::opened, this, &GripperPage::onOpened);
    connect(service_, &GripperService::closed, this, &GripperPage::onClosed);
    connect(service_, &GripperService::statusUpdated, this, &GripperPage::onStatusUpdated);
    connect(service_, &GripperService::actionFinished, this, &GripperPage::onActionFinished);
    connect(service_, &GripperService::errorOccurred, this, &GripperPage::onErrorOccurred);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(12);

    // ---- 串口连接 ----
    auto* portBox = new QGroupBox(QStringLiteral("Modbus RTU 连接"), this);
    auto* portLayout = new QHBoxLayout(portBox);
    portLayout->setSpacing(8);

    portLayout->addWidget(new QLabel(QStringLiteral("串口"), this));
    portEdit_ = new QLineEdit(QStringLiteral("/dev/ttyUSB0"), this);
    portEdit_->setMinimumWidth(130);
    portLayout->addWidget(portEdit_);

    portLayout->addWidget(new QLabel(QStringLiteral("夹持板 ID"), this));
    gripIdSpin_ = new QSpinBox(this);
    gripIdSpin_->setRange(1, 247);
    gripIdSpin_->setValue(1);
    portLayout->addWidget(gripIdSpin_);

    portLayout->addWidget(new QLabel(QStringLiteral("旋转板 ID"), this));
    rotateIdSpin_ = new QSpinBox(this);
    rotateIdSpin_->setRange(1, 247);
    rotateIdSpin_->setValue(2);
    portLayout->addWidget(rotateIdSpin_);

    openButton_ = new QPushButton(QStringLiteral("打开串口"), this);
    openButton_->setMinimumWidth(100);
    portLayout->addWidget(openButton_);

    portLabel_ = new QLabel(QStringLiteral("未连接"), this);
    portLabel_->setStyleSheet(kErrorStyle);
    portLayout->addWidget(portLabel_);
    portLayout->addStretch();

    root->addWidget(portBox);

    auto* hint = new QLabel(
        QStringLiteral("波特率 115200 8N1。夹持板负责“夹 / 开”，旋转板负责角度和速度。"), this);
    hint->setStyleSheet(kIdleStyle);
    root->addWidget(hint);

    // ---- 夹持板 / 旋转板 ----
    auto* boardRow = new QHBoxLayout;
    boardRow->setSpacing(12);

    auto* gripBox = new QGroupBox(QStringLiteral("夹持板（夹取 / 张开）"), this);
    auto* gripLayout = new QVBoxLayout(gripBox);
    gripLayout->setSpacing(8);

    gripStateLabel_ = new QLabel(QStringLiteral("夹爪状态：--"), gripBox);
    gripErrorLabel_ = new QLabel(QStringLiteral("故障码：--"), gripBox);
    gripErrorLabel_->setStyleSheet(kIdleStyle);
    gripLayout->addWidget(gripStateLabel_);
    gripLayout->addWidget(gripErrorLabel_);

    auto* gripSpeedRow = new QHBoxLayout;
    gripSpeedRow->addWidget(new QLabel(QStringLiteral("夹持速度"), gripBox));
    gripSpeedSpin_ = new QSpinBox(gripBox);
    gripSpeedSpin_->setRange(1, 65535);
    gripSpeedSpin_->setValue(50);
    gripSpeedSpin_->setSuffix(QStringLiteral(" 毫米/秒"));
    gripSpeedRow->addWidget(gripSpeedSpin_);
    gripSpeedButton_ = new QPushButton(QStringLiteral("设置"), gripBox);
    gripSpeedRow->addWidget(gripSpeedButton_);
    gripSpeedRow->addStretch();
    gripLayout->addLayout(gripSpeedRow);

    auto* gripRow = new QHBoxLayout;
    gripButton_ = new QPushButton(QStringLiteral("夹取"), gripBox);
    releaseButton_ = new QPushButton(QStringLiteral("张开"), gripBox);
    gripButton_->setMinimumHeight(32);
    releaseButton_->setMinimumHeight(32);
    gripRow->addWidget(gripButton_);
    gripRow->addWidget(releaseButton_);
    gripLayout->addLayout(gripRow);
    gripLayout->addStretch();

    auto* rotateBox = new QGroupBox(QStringLiteral("旋转板（角度 / 速度）"), this);
    auto* rotateLayout = new QVBoxLayout(rotateBox);
    rotateLayout->setSpacing(8);

    rotateStateLabel_ = new QLabel(QStringLiteral("轴状态：--    电机：--"), rotateBox);
    rotateErrorLabel_ = new QLabel(QStringLiteral("故障码：--"), rotateBox);
    rotateErrorLabel_->setStyleSheet(kIdleStyle);
    targetLabel_ = new QLabel(QStringLiteral("目标位置：--"), rotateBox);
    actualLabel_ = new QLabel(QStringLiteral("实际位置：--"), rotateBox);
    rotateLayout->addWidget(rotateStateLabel_);
    rotateLayout->addWidget(rotateErrorLabel_);
    rotateLayout->addWidget(targetLabel_);
    rotateLayout->addWidget(actualLabel_);

    auto* relativeRow = new QHBoxLayout;
    relativeRow->addWidget(new QLabel(QStringLiteral("相对角度"), rotateBox));
    relativeAngleSpin_ = new QDoubleSpinBox(rotateBox);
    relativeAngleSpin_->setRange(-36000.0, 36000.0);
    relativeAngleSpin_->setDecimals(2);
    relativeAngleSpin_->setSingleStep(1.0);
    relativeAngleSpin_->setSuffix(QStringLiteral(" °"));
    relativeAngleSpin_->setValue(90.0);
    relativeRow->addWidget(relativeAngleSpin_);
    rotateRelButton_ = new QPushButton(QStringLiteral("相对旋转"), rotateBox);
    relativeRow->addWidget(rotateRelButton_);
    relativeRow->addStretch();
    rotateLayout->addLayout(relativeRow);

    auto* absoluteRow = new QHBoxLayout;
    absoluteRow->addWidget(new QLabel(QStringLiteral("绝对角度"), rotateBox));
    absoluteAngleSpin_ = new QDoubleSpinBox(rotateBox);
    absoluteAngleSpin_->setRange(-36000.0, 36000.0);
    absoluteAngleSpin_->setDecimals(2);
    absoluteAngleSpin_->setSingleStep(1.0);
    absoluteAngleSpin_->setSuffix(QStringLiteral(" °"));
    absoluteAngleSpin_->setValue(0.0);
    absoluteRow->addWidget(absoluteAngleSpin_);
    rotateAbsButton_ = new QPushButton(QStringLiteral("旋转到"), rotateBox);
    absoluteRow->addWidget(rotateAbsButton_);
    absoluteRow->addStretch();
    rotateLayout->addLayout(absoluteRow);

    auto* speedRow = new QHBoxLayout;
    speedRow->addWidget(new QLabel(QStringLiteral("旋转速度"), rotateBox));
    rotateSpeedSpin_ = new QSpinBox(rotateBox);
    rotateSpeedSpin_->setRange(1, 100);
    rotateSpeedSpin_->setValue(1);
    rotateSpeedSpin_->setSuffix(QStringLiteral(" 圈/秒"));
    speedRow->addWidget(rotateSpeedSpin_);
    rotateSpeedButton_ = new QPushButton(QStringLiteral("设置"), rotateBox);
    speedRow->addWidget(rotateSpeedButton_);
    speedRow->addStretch();
    rotateLayout->addLayout(speedRow);

    auto* actionRow = new QHBoxLayout;
    stopButton_ = new QPushButton(QStringLiteral("停止"), rotateBox);
    clearButton_ = new QPushButton(QStringLiteral("清除故障"), rotateBox);
    stopButton_->setMinimumHeight(32);
    clearButton_->setMinimumHeight(32);
    actionRow->addWidget(stopButton_);
    actionRow->addWidget(clearButton_);
    rotateLayout->addLayout(actionRow);
    rotateLayout->addStretch();

    boardRow->addWidget(gripBox);
    boardRow->addWidget(rotateBox);
    root->addLayout(boardRow);
    root->addStretch();

    // ---- 界面请求 -> GripperService（内部再投递到工作线程） ----
    connect(openButton_, &QPushButton::clicked, this, &GripperPage::onOpenClicked);
    connect(gripButton_, &QPushButton::clicked, service_, &GripperService::grip);
    connect(releaseButton_, &QPushButton::clicked, service_, &GripperService::release);
    connect(stopButton_, &QPushButton::clicked, service_, &GripperService::stop);
    connect(clearButton_, &QPushButton::clicked, service_, &GripperService::clearFault);
    connect(rotateRelButton_, &QPushButton::clicked, this,
            [this]() { service_->rotateRelative(relativeAngleSpin_->value()); });
    connect(rotateAbsButton_, &QPushButton::clicked, this,
            [this]() { service_->rotateAbsolute(absoluteAngleSpin_->value()); });
    connect(rotateSpeedButton_, &QPushButton::clicked, this,
            [this]() { service_->setRotationSpeed(rotateSpeedSpin_->value()); });
    connect(gripSpeedButton_, &QPushButton::clicked, this,
            [this]() { service_->setGripSpeed(gripSpeedSpin_->value()); });

    setPortUi(false);
}

QString GripperPage::gripperStateText(quint16 state)
{
    switch (state) {
    case 0: return QStringLiteral("初始状态");
    case 1: return QStringLiteral("开");
    case 2: return QStringLiteral("开中");
    case 3: return QStringLiteral("夹");
    case 4: return QStringLiteral("夹中");
    case 5: return QStringLiteral("夹料失败");
    default: return QStringLiteral("未知");
    }
}

QString GripperPage::angleText(qint32 pulses, int pulsesPerRev)
{
    if (pulsesPerRev <= 0) {
        return QStringLiteral("%1 脉冲").arg(pulses);
    }
    const double degrees = pulses * 360.0 / static_cast<double>(pulsesPerRev);
    return QStringLiteral("%1 脉冲 = %2°").arg(pulses).arg(degrees, 0, 'f', 2);
}

void GripperPage::onOpenClicked()
{
    if (opening_) {
        return;
    }

    if (portOpen_) {
        service_->closePort();
        return;
    }

    const QString port = portEdit_->text().trimmed();
    if (port.isEmpty()) {
        emit logMessage(QStringLiteral("串口名不能为空"));
        return;
    }

    opening_ = true;
    openButton_->setEnabled(false);
    portLabel_->setText(QStringLiteral("正在打开..."));
    portLabel_->setStyleSheet(kPendingStyle);

    emit logMessage(QStringLiteral("正在打开夹爪串口 %1 ...").arg(port));
    service_->openPort(port, gripIdSpin_->value(), rotateIdSpin_->value());
}

void GripperPage::onOpened(bool ok, const QString& message, int pulsesPerRev)
{
    opening_ = false;
    setPortUi(ok);

    if (ok) {
        pulsesPerRev_ = pulsesPerRev > 0 ? pulsesPerRev : 8000;
        portLabel_->setText(QStringLiteral("已连接（%1 脉冲/圈）").arg(pulsesPerRev_));
        portLabel_->setStyleSheet(kOkStyle);
        emit logMessage(QStringLiteral("夹爪串口已打开：%1").arg(message));
    } else {
        portLabel_->setText(QStringLiteral("打开失败"));
        portLabel_->setStyleSheet(kErrorStyle);
        emit logMessage(QStringLiteral("打开夹爪串口失败：%1").arg(message));
    }
}

void GripperPage::onClosed()
{
    opening_ = false;
    setPortUi(false);

    gripStateLabel_->setText(QStringLiteral("夹爪状态：--"));
    gripErrorLabel_->setText(QStringLiteral("故障码：--"));
    gripErrorLabel_->setStyleSheet(kIdleStyle);
    rotateStateLabel_->setText(QStringLiteral("轴状态：--    电机：--"));
    rotateErrorLabel_->setText(QStringLiteral("故障码：--"));
    rotateErrorLabel_->setStyleSheet(kIdleStyle);
    targetLabel_->setText(QStringLiteral("目标位置：--"));
    actualLabel_->setText(QStringLiteral("实际位置：--"));

    emit logMessage(QStringLiteral("夹爪串口已关闭"));
}

void GripperPage::onStatusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                                  bool rotateValid, quint16 rotateState, quint16 rotateError,
                                  qint32 targetPulses, qint32 actualPulses, bool rotating,
                                  bool motorEnabled, int pulsesPerRev)
{
    Q_UNUSED(rotateState);

    if (pulsesPerRev > 0) {
        pulsesPerRev_ = pulsesPerRev;
    }

    if (gripValid) {
        gripStateLabel_->setText(QStringLiteral("夹爪状态：%1(%2)")
                                     .arg(gripperStateText(gripState))
                                     .arg(gripState));
        gripErrorLabel_->setText(QStringLiteral("故障码：%1").arg(gripError));
        gripErrorLabel_->setStyleSheet(gripError == 0 ? kIdleStyle : kErrorStyle);
    } else {
        gripStateLabel_->setText(QStringLiteral("夹爪状态：读取失败"));
        gripErrorLabel_->setText(QStringLiteral("故障码：--"));
        gripErrorLabel_->setStyleSheet(kIdleStyle);
    }

    if (rotateValid) {
        rotateStateLabel_->setText(
            QStringLiteral("轴状态：%1    电机：%2")
                .arg(rotating ? QStringLiteral("运行") : QStringLiteral("停止"),
                     motorEnabled ? QStringLiteral("使能") : QStringLiteral("失效")));
        rotateErrorLabel_->setText(QStringLiteral("故障码：%1").arg(rotateError));
        rotateErrorLabel_->setStyleSheet(rotateError == 0 ? kIdleStyle : kErrorStyle);
        targetLabel_->setText(
            QStringLiteral("目标位置：%1").arg(angleText(targetPulses, pulsesPerRev_)));
        actualLabel_->setText(
            QStringLiteral("实际位置：%1").arg(angleText(actualPulses, pulsesPerRev_)));
    } else {
        rotateStateLabel_->setText(QStringLiteral("轴状态：读取失败"));
        rotateErrorLabel_->setText(QStringLiteral("故障码：--"));
        rotateErrorLabel_->setStyleSheet(kIdleStyle);
        targetLabel_->setText(QStringLiteral("目标位置：--"));
        actualLabel_->setText(QStringLiteral("实际位置：--"));
    }
}

void GripperPage::onActionFinished(const QString& action, bool ok, const QString& message)
{
    if (ok) {
        emit logMessage(QStringLiteral("%1：%2").arg(action, message));
    } else {
        emit logMessage(QStringLiteral("%1 失败：%2").arg(action, message));
    }
}

void GripperPage::onErrorOccurred(const QString& text)
{
    emit logMessage(QStringLiteral("[夹爪] %1").arg(text));
}

void GripperPage::setPortUi(bool open)
{
    portOpen_ = open;

    openButton_->setEnabled(true);
    openButton_->setText(open ? QStringLiteral("关闭串口") : QStringLiteral("打开串口"));
    portEdit_->setEnabled(!open);
    gripIdSpin_->setEnabled(!open);
    rotateIdSpin_->setEnabled(!open);

    gripButton_->setEnabled(open);
    releaseButton_->setEnabled(open);
    gripSpeedButton_->setEnabled(open);
    rotateRelButton_->setEnabled(open);
    rotateAbsButton_->setEnabled(open);
    rotateSpeedButton_->setEnabled(open);
    stopButton_->setEnabled(open);
    clearButton_->setEnabled(open);

    if (open) {
        portLabel_->setText(QStringLiteral("已连接"));
        portLabel_->setStyleSheet(kOkStyle);
    } else {
        portLabel_->setText(QStringLiteral("未连接"));
        portLabel_->setStyleSheet(kErrorStyle);
    }
}
