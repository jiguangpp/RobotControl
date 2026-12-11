#include "ZEfg20pPage.h"

#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "ZEfg20pService.h"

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

ZEfg20pPage::ZEfg20pPage(ZEfg20pService* service, QWidget* parent)
    : QWidget(parent), service_(service)
{
    Q_ASSERT(service_ != nullptr);

    connect(service_, &ZEfg20pService::opened, this, &ZEfg20pPage::onOpened);
    connect(service_, &ZEfg20pService::closed, this, &ZEfg20pPage::onClosed);
    connect(service_, &ZEfg20pService::statusUpdated, this, &ZEfg20pPage::onStatusUpdated);
    connect(service_, &ZEfg20pService::actionFinished, this, &ZEfg20pPage::onActionFinished);
    connect(service_, &ZEfg20pService::errorOccurred, this, &ZEfg20pPage::onErrorOccurred);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(12);

    // ---- 串口连接 ----
    auto* portBox = new QGroupBox(QStringLiteral("Modbus RTU 连接（115200 8N1）"), this);
    auto* portLayout = new QHBoxLayout(portBox);
    portLayout->setSpacing(8);

    portLayout->addWidget(new QLabel(QStringLiteral("串口"), portBox));
    portEdit_ = new QLineEdit(QStringLiteral("/dev/ttyUSB2"), portBox);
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
        QStringLiteral("位置 0 mm 为闭合、20 mm 为全开；初始化时两指之间不能有遮挡物。"
                       "插拔后 /dev/ttyUSBx 编号可能变化，可用 /dev/serial/by-id/ 下的固定名称。"),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(kIdleStyle);
    root->addWidget(hint);

    // ---- 实时状态 ----
    auto* statusBox = new QGroupBox(QStringLiteral("实时状态"), this);
    auto* statusLayout = new QGridLayout(statusBox);
    statusLayout->setHorizontalSpacing(16);
    statusLayout->setVerticalSpacing(6);

    initStateLabel_ = makeValueLabel(statusBox);
    gripStateLabel_ = makeValueLabel(statusBox);
    positionLabel_ = makeValueLabel(statusBox);
    errorLabel_ = makeValueLabel(statusBox);

    statusLayout->addWidget(initStateLabel_, 0, 0);
    statusLayout->addWidget(gripStateLabel_, 0, 1);
    statusLayout->addWidget(positionLabel_, 1, 0);
    statusLayout->addWidget(errorLabel_, 1, 1);
    statusLayout->setColumnStretch(1, 1);

    root->addWidget(statusBox);

    // ---- 控制 ----
    auto* controlBox = new QGroupBox(QStringLiteral("夹取 / 释放"), this);
    auto* controlLayout = new QGridLayout(controlBox);
    controlLayout->setHorizontalSpacing(8);
    controlLayout->setVerticalSpacing(8);

    positionSpin_ = new QDoubleSpinBox(controlBox);
    positionSpin_->setRange(0.0, 20.0);
    positionSpin_->setDecimals(2);
    positionSpin_->setSingleStep(0.5);
    positionSpin_->setSuffix(QStringLiteral(" mm"));
    positionSpin_->setValue(0.0);

    speedSpin_ = new QDoubleSpinBox(controlBox);
    speedSpin_->setRange(1.0, 200.0);
    speedSpin_->setDecimals(1);
    speedSpin_->setSingleStep(10.0);
    speedSpin_->setSuffix(QStringLiteral(" mm/s"));
    speedSpin_->setValue(50.0);

    currentSpin_ = new QDoubleSpinBox(controlBox);
    currentSpin_->setRange(0.1, 0.5);
    currentSpin_->setDecimals(2);
    currentSpin_->setSingleStep(0.05);
    currentSpin_->setSuffix(QStringLiteral(" A"));
    currentSpin_->setValue(0.30);

    graspButton_ = new QPushButton(QStringLiteral("夹取"), controlBox);
    releaseButton_ = new QPushButton(QStringLiteral("释放"), controlBox);
    initButton_ = new QPushButton(QStringLiteral("初始化（校准）"), controlBox);
    for (QPushButton* button : {graspButton_, releaseButton_, initButton_}) {
        button->setMinimumHeight(34);
    }

    controlLayout->addWidget(new QLabel(QStringLiteral("夹取位置"), controlBox), 0, 0);
    controlLayout->addWidget(positionSpin_, 0, 1);
    controlLayout->addWidget(graspButton_, 0, 2);
    controlLayout->addWidget(new QLabel(QStringLiteral("夹持速度"), controlBox), 1, 0);
    controlLayout->addWidget(speedSpin_, 1, 1);
    controlLayout->addWidget(releaseButton_, 1, 2);
    controlLayout->addWidget(new QLabel(QStringLiteral("夹持电流"), controlBox), 2, 0);
    controlLayout->addWidget(currentSpin_, 2, 1);
    controlLayout->addWidget(initButton_, 2, 2);
    controlLayout->setColumnStretch(3, 1);

    root->addWidget(controlBox);
    root->addStretch();

    // ---- 界面请求 -> ZEfg20pService（内部再投递到工作线程） ----
    connect(openButton_, &QPushButton::clicked, this, &ZEfg20pPage::onOpenClicked);
    connect(graspButton_, &QPushButton::clicked, this, [this]() {
        // 动作参数先下发，再触发位置指令。
        service_->setSpeed(speedSpin_->value());
        service_->setCurrent(currentSpin_->value());
        service_->grasp(positionSpin_->value());
        emit logMessage(QStringLiteral("夹取：目标 %1 mm，速度 %2 mm/s，电流 %3 A")
                            .arg(positionSpin_->value(), 0, 'f', 2)
                            .arg(speedSpin_->value(), 0, 'f', 1)
                            .arg(currentSpin_->value(), 0, 'f', 2));
    });
    connect(releaseButton_, &QPushButton::clicked, this, [this]() {
        service_->setSpeed(speedSpin_->value());
        service_->setCurrent(currentSpin_->value());
        service_->release();
        emit logMessage(QStringLiteral("释放：张开到 20 mm"));
    });
    connect(initButton_, &QPushButton::clicked, this, [this]() {
        service_->initialize();
        emit logMessage(QStringLiteral("开始初始化（校准）"));
    });

    setPortUi(false);
}

QString ZEfg20pPage::initStateText(quint16 state)
{
    switch (state) {
    case 0: return QStringLiteral("未初始化");
    case 5: return QStringLiteral("初始化完成");
    default: return QStringLiteral("初始化中");
    }
}

QString ZEfg20pPage::gripStateText(quint16 state)
{
    return QString::fromStdString(ZEfg20p::gripStateText(state));
}

void ZEfg20pPage::onOpenClicked()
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

    emit logMessage(QStringLiteral("正在打开夹爪串口 %1 ...").arg(port));
    service_->openPort(port, idSpin_->value());
}

void ZEfg20pPage::onOpened(bool ok, const QString& message)
{
    setPortUi(ok);
    if (ok) {
        portLabel_->setText(QStringLiteral("已连接"));
        portLabel_->setStyleSheet(kOkStyle);
        emit logMessage(QStringLiteral("夹爪串口已打开：%1").arg(message));
    } else {
        portLabel_->setText(QStringLiteral("打开失败"));
        portLabel_->setStyleSheet(kErrorStyle);
        emit logMessage(QStringLiteral("打开夹爪串口失败：%1").arg(message));
    }
}

void ZEfg20pPage::onClosed()
{
    setPortUi(false);
    initStateLabel_->setText(QStringLiteral("初始化状态：--"));
    initStateLabel_->setStyleSheet(kIdleStyle);
    gripStateLabel_->setText(QStringLiteral("夹持状态：--"));
    gripStateLabel_->setStyleSheet(kIdleStyle);
    positionLabel_->setText(QStringLiteral("位置反馈：--"));
    positionLabel_->setStyleSheet(kIdleStyle);
    errorLabel_->setText(QStringLiteral("错误码：--"));
    errorLabel_->setStyleSheet(kIdleStyle);
    emit logMessage(QStringLiteral("夹爪串口已关闭"));
}

void ZEfg20pPage::onStatusUpdated(const ZEfg20pStatus& status)
{
    // 运动中，或初始化未完成（0=未初始化，5=完成，其它=初始化中）时禁止操作。
    busy_ = status.gripState == ZEfg20p::StateMoving ||
            (status.initState != 0 && status.initState != 5);
    updateActionEnabled();

    initStateLabel_->setText(
        QStringLiteral("初始化状态：%1").arg(initStateText(status.initState)));
    initStateLabel_->setStyleSheet(status.initState == 5 ? kOkStyle : kErrorStyle);

    gripStateLabel_->setText(
        QStringLiteral("夹持状态：%1").arg(gripStateText(status.gripState)));
    if (status.gripState == ZEfg20p::StateMoving) {
        gripStateLabel_->setStyleSheet(kBusyStyle);
    } else if (status.gripState == ZEfg20p::StateGrasped) {
        gripStateLabel_->setStyleSheet(kOkStyle);
    } else if (status.gripState == ZEfg20p::StateDropped) {
        gripStateLabel_->setStyleSheet(kErrorStyle);
    } else {
        gripStateLabel_->setStyleSheet(kIdleStyle);
    }

    positionLabel_->setText(
        QStringLiteral("位置反馈：%1 mm").arg(status.positionMm, 0, 'f', 2));

    errorLabel_->setText(QStringLiteral("错误码：%1").arg(status.errorCode));
    errorLabel_->setStyleSheet(status.errorCode == 0 ? kIdleStyle : kErrorStyle);
}

void ZEfg20pPage::onActionFinished(const QString& action, bool ok, const QString& message)
{
    if (ok) {
        emit logMessage(QStringLiteral("[夹爪] %1：%2").arg(action, message));
    } else {
        emit logMessage(QStringLiteral("[夹爪] %1 失败：%2").arg(action, message));
    }
}

void ZEfg20pPage::onErrorOccurred(const QString& text)
{
    emit logMessage(QStringLiteral("[夹爪] %1").arg(text));
}

void ZEfg20pPage::setPortUi(bool open)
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

void ZEfg20pPage::updateActionEnabled()
{
    const bool ready = portOpen_ && !busy_;

    graspButton_->setEnabled(ready);
    releaseButton_->setEnabled(ready);
    initButton_->setEnabled(ready);
}
