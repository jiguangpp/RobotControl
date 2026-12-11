#include "MotorPage.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "AxisPanel.h"
#include "MotorService.h"

MotorPage::MotorPage(MotorService* service, QWidget* parent)
    : QWidget(parent), service_(service)
{
    Q_ASSERT(service_ != nullptr);

    connect(service_, &MotorService::opened, this, &MotorPage::onOpened);
    connect(service_, &MotorService::axisPresentChanged, this, &MotorPage::onAxisPresent);
    connect(service_, &MotorService::enabledChanged, this, &MotorPage::onEnabledChanged);
    connect(service_, &MotorService::statusUpdated, this, &MotorPage::onStatusUpdated);
    connect(service_, &MotorService::motionFinished, this, &MotorPage::onMotionFinished);
    connect(service_, &MotorService::errorOccurred, this, &MotorPage::onErrorOccurred);

    // ---- 总线设置 ----
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(12);

    auto* busBox = new QGroupBox(QStringLiteral("EtherCAT 总线"), this);
    auto* busLayout = new QHBoxLayout(busBox);
    busLayout->setSpacing(8);

    busLayout->addWidget(new QLabel(QStringLiteral("网卡"), this));
    ifnameEdit_ = new QLineEdit(QStringLiteral("enp2s0"), this);
    ifnameEdit_->setMinimumWidth(110);
    busLayout->addWidget(ifnameEdit_);

    busLayout->addWidget(new QLabel(QStringLiteral("编码器分辨率"), this));
    pprSpin_ = new QSpinBox(this);
    pprSpin_->setRange(100, 1000000);
    pprSpin_->setSingleStep(1000);
    pprSpin_->setValue(20000);
    pprSpin_->setSuffix(QStringLiteral(" 脉冲/转"));
    busLayout->addWidget(pprSpin_);

    openButton_ = new QPushButton(QStringLiteral("打开总线"), this);
    openButton_->setMinimumWidth(100);
    busLayout->addWidget(openButton_);

    busLabel_ = new QLabel(QStringLiteral("未连接"), this);
    busLabel_->setStyleSheet(QStringLiteral("color:#c0392b; font-weight:bold;"));
    busLayout->addWidget(busLabel_);
    busLayout->addStretch();

    root->addWidget(busBox);

    auto* hint = new QLabel(
        QStringLiteral("两轴共用同一帧过程数据；轴 2 对象基址 0x800。运动前需先使能对应轴。"), this);
    hint->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(hint);

    // ---- 两轴面板 ----
    auto* axisRow = new QHBoxLayout;
    axisRow->setSpacing(12);
    for (int i = 0; i < 2; ++i) {
        panels_[i] = new AxisPanel(i, this);
        axisRow->addWidget(panels_[i]);
    }
    root->addLayout(axisRow);
    root->addStretch();

    // ---- 面板请求 -> MotorService（同线程直接调用，内部再投递到工作线程） ----
    for (int i = 0; i < 2; ++i) {
        connect(panels_[i], &AxisPanel::enableRequested, service_, &MotorService::enable);
        connect(panels_[i], &AxisPanel::disableRequested, service_, &MotorService::disable);
        connect(panels_[i], &AxisPanel::resetRequested, service_, &MotorService::reset);
        connect(panels_[i], &AxisPanel::stopRequested, service_, &MotorService::stop);
        connect(panels_[i], &AxisPanel::moveRelativeRequested, service_,
                &MotorService::moveRelative);
        connect(panels_[i], &AxisPanel::moveAbsoluteRequested, service_,
                &MotorService::moveAbsolute);
    }

    connect(openButton_, &QPushButton::clicked, this, &MotorPage::onOpenClicked);

    setBusUi(false);
}

AxisPanel* MotorPage::panelForAxis(int axis) const
{
    if (axis < 0 || axis >= 2) {
        return nullptr;
    }
    return panels_[axis];
}

void MotorPage::onOpenClicked()
{
    if (opening_) {
        return;
    }

    if (busOpen_) {
        busOpen_ = false;
        service_->closeBus();
        setBusUi(false);
        emit logMessage(QStringLiteral("总线已关闭"));
        emit busStateChanged(QStringLiteral("EtherCAT: 未连接"));
        return;
    }

    const QString ifname = ifnameEdit_->text().trimmed();
    if (ifname.isEmpty()) {
        emit logMessage(QStringLiteral("网卡名不能为空"));
        return;
    }

    opening_ = true;
    openButton_->setEnabled(false);
    ifnameEdit_->setEnabled(false);
    pprSpin_->setEnabled(false);
    busLabel_->setText(QStringLiteral("正在打开..."));
    busLabel_->setStyleSheet(QStringLiteral("color:#e67e22; font-weight:bold;"));

    emit logMessage(QStringLiteral("正在打开 %1（约 1-3 秒）...").arg(ifname));
    emit busStateChanged(QStringLiteral("EtherCAT: 正在打开..."));
    service_->openBus(ifname, pprSpin_->value());
}

void MotorPage::onOpened(bool ok, const QString& message)
{
    opening_ = false;
    busOpen_ = ok;
    setBusUi(ok);

    if (ok) {
        emit logMessage(QStringLiteral("总线已进入 OP，轴 1 / 轴 2 已加入 PDO"));
        emit busStateChanged(QStringLiteral("EtherCAT: 已连接 OP"));
    } else {
        emit logMessage(QStringLiteral("打开总线失败：%1").arg(message));
        emit busStateChanged(QStringLiteral("EtherCAT: 打开失败"));
    }
}

void MotorPage::onAxisPresent(int axis, bool present)
{
    AxisPanel* panel = panelForAxis(axis);
    if (panel == nullptr) {
        return;
    }
    panel->setPresent(present);
    emit logMessage(QStringLiteral("轴%1：%2").arg(axis + 1).arg(present ? QStringLiteral("在线")
                                                                       : QStringLiteral("未检测到")));
}

void MotorPage::onEnabledChanged(int axis, bool enabled)
{
    AxisPanel* panel = panelForAxis(axis);
    if (panel == nullptr) {
        return;
    }
    panel->setEnabledState(enabled);
    emit logMessage(QStringLiteral("轴%1 %2").arg(axis + 1).arg(enabled ? QStringLiteral("已使能")
                                                                      : QStringLiteral("已去使能")));
}

void MotorPage::onStatusUpdated(int axis, quint16 statusWord, qint32 position, quint16 errorCode,
                                int motionState)
{
    AxisPanel* panel = panelForAxis(axis);
    if (panel == nullptr) {
        return;
    }
    panel->setPosition(position);
    panel->setStatus(statusWord, errorCode, motionState);
}

void MotorPage::onMotionFinished(int axis, bool ok)
{
    emit logMessage(QStringLiteral("轴%1 %2").arg(axis + 1).arg(ok ? QStringLiteral("到位")
                                                                  : QStringLiteral("运动结束（未到位/被停止）")));
}

void MotorPage::onErrorOccurred(int axis, const QString& text)
{
    if (axis < 0) {
        emit logMessage(QStringLiteral("[系统] %1").arg(text));
        return;
    }
    emit logMessage(QStringLiteral("[轴%1] %2").arg(axis + 1).arg(text));
}

void MotorPage::setBusUi(bool open)
{
    openButton_->setEnabled(true);
    openButton_->setText(open ? QStringLiteral("关闭总线") : QStringLiteral("打开总线"));
    ifnameEdit_->setEnabled(!open);
    pprSpin_->setEnabled(!open);

    for (auto* panel : panels_) {
        panel->setBusReady(open);
    }

    if (open) {
        busLabel_->setText(QStringLiteral("已连接（OP）"));
        busLabel_->setStyleSheet(QStringLiteral("color:#27ae60; font-weight:bold;"));
    } else {
        busLabel_->setText(QStringLiteral("未连接"));
        busLabel_->setStyleSheet(QStringLiteral("color:#c0392b; font-weight:bold;"));
    }
}
