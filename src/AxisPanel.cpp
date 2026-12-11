#include "AxisPanel.h"

#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

QString hexText(quint16 value)
{
    return QStringLiteral("0x") + QString::number(value, 16).rightJustified(4, QLatin1Char('0')).toUpper();
}

QString motionText(int motionState)
{
    switch (motionState) {
    case 1:
        return QStringLiteral("运动中");
    case 2:
        return QStringLiteral("到位");
    case 3:
        return QStringLiteral("错误");
    default:
        return QStringLiteral("空闲");
    }
}

}  // namespace

AxisPanel::AxisPanel(int axis, QWidget* parent) : QGroupBox(parent), axis_(axis)
{
    setTitle(QStringLiteral("轴 %1").arg(axis + 1));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);
    root->setContentsMargins(12, 18, 12, 12);

    // ---- 位置 + 使能指示 ----
    auto* positionRow = new QHBoxLayout;
    positionLabel_ = new QLabel(QStringLiteral("--"), this);
    QFont positionFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    positionFont.setPointSize(22);
    positionFont.setBold(true);
    positionLabel_->setFont(positionFont);
    positionLabel_->setMinimumWidth(130);

    auto* unitLabel = new QLabel(QStringLiteral("脉冲"), this);
    unitLabel->setStyleSheet(QStringLiteral("color:#666;"));

    indicator_ = new QLabel(this);
    indicator_->setFixedSize(12, 12);
    enabledLabel_ = new QLabel(QStringLiteral("未使能"), this);

    positionRow->addWidget(positionLabel_);
    positionRow->addWidget(unitLabel);
    positionRow->addStretch();
    positionRow->addWidget(indicator_);
    positionRow->addWidget(enabledLabel_);
    root->addLayout(positionRow);

    // ---- 状态字 / 错误码 / 运动状态 ----
    infoLabel_ = new QLabel(QStringLiteral("状态字 0x----   错误码 0x----   运动 --"), this);
    infoLabel_->setStyleSheet(QStringLiteral("color:#555;"));
    root->addWidget(infoLabel_);

    // ---- 使能 / 复位 / 停止 ----
    auto* commandRow = new QHBoxLayout;
    enableButton_ = new QPushButton(QStringLiteral("使能"), this);
    disableButton_ = new QPushButton(QStringLiteral("去使能"), this);
    resetButton_ = new QPushButton(QStringLiteral("复位报警"), this);
    stopButton_ = new QPushButton(QStringLiteral("停止"), this);
    stopButton_->setStyleSheet(
        QStringLiteral("QPushButton { color:#b00020; font-weight:bold; }"
                       "QPushButton:disabled { color:#aaa; font-weight:normal; }"));

    commandRow->addWidget(enableButton_);
    commandRow->addWidget(disableButton_);
    commandRow->addWidget(resetButton_);
    commandRow->addStretch();
    commandRow->addWidget(stopButton_);
    root->addLayout(commandRow);

    // ---- 步长 / 目标 + 运动 ----
    auto* moveGrid = new QGridLayout;
    moveGrid->setHorizontalSpacing(8);
    moveGrid->setVerticalSpacing(8);

    auto* targetLabel = new QLabel(QStringLiteral("目标 / 步长"), this);
    targetSpin_ = new QSpinBox(this);
    targetSpin_->setRange(-10000000, 10000000);
    targetSpin_->setSingleStep(1000);
    targetSpin_->setValue(1000);
    targetSpin_->setSuffix(QStringLiteral(" 脉冲"));
    targetSpin_->setToolTip(QStringLiteral("相对运动时作为步长，绝对运动时作为目标位置"));

    relativePlusButton_ = new QPushButton(QStringLiteral("相对 +"), this);
    relativeMinusButton_ = new QPushButton(QStringLiteral("相对 -"), this);
    absoluteButton_ = new QPushButton(QStringLiteral("绝对定位"), this);

    relativePlusButton_->setToolTip(QStringLiteral("按当前值正向走一段"));
    relativeMinusButton_->setToolTip(QStringLiteral("按当前值反向走一段"));
    absoluteButton_->setToolTip(QStringLiteral("走到当前值对应的绝对位置"));

    moveGrid->addWidget(targetLabel, 0, 0);
    moveGrid->addWidget(targetSpin_, 0, 1, 1, 3);

    moveGrid->addWidget(relativePlusButton_, 1, 1);
    moveGrid->addWidget(relativeMinusButton_, 1, 2);
    moveGrid->addWidget(absoluteButton_, 1, 3);
    moveGrid->setColumnStretch(1, 1);
    moveGrid->setColumnStretch(2, 1);
    moveGrid->setColumnStretch(3, 1);
    root->addLayout(moveGrid);

    connect(enableButton_, &QPushButton::clicked, this, [this] { emit enableRequested(axis_); });
    connect(disableButton_, &QPushButton::clicked, this, [this] { emit disableRequested(axis_); });
    connect(resetButton_, &QPushButton::clicked, this, [this] { emit resetRequested(axis_); });
    connect(stopButton_, &QPushButton::clicked, this, [this] { emit stopRequested(axis_); });
    connect(relativePlusButton_, &QPushButton::clicked, this, [this] {
        emit moveRelativeRequested(axis_, targetSpin_->value());
    });
    connect(relativeMinusButton_, &QPushButton::clicked, this, [this] {
        emit moveRelativeRequested(axis_, -targetSpin_->value());
    });
    connect(absoluteButton_, &QPushButton::clicked, this, [this] {
        emit moveAbsoluteRequested(axis_, targetSpin_->value());
    });

    updateIndicator();
    updateButtons();
}

void AxisPanel::setBusReady(bool ready)
{
    busReady_ = ready;
    if (!ready) {
        present_ = false;
        enabled_ = false;
        moving_ = false;
        hasError_ = false;
        positionLabel_->setText(QStringLiteral("--"));
        infoLabel_->setText(QStringLiteral("状态字 0x----   错误码 0x----   运动 --"));
    }
    updateIndicator();
    updateButtons();
}

void AxisPanel::setPresent(bool present)
{
    present_ = present;
    if (busReady_ && !present_) {
        infoLabel_->setText(QStringLiteral("未检测到该轴"));
        enabled_ = false;
        moving_ = false;
    }
    updateIndicator();
    updateButtons();
}

void AxisPanel::setEnabledState(bool enabled)
{
    enabled_ = enabled;
    if (!enabled) {
        moving_ = false;
    }
    updateIndicator();
    updateButtons();
}

void AxisPanel::setStatus(quint16 statusWord, quint16 errorCode, int motionState)
{
    hasError_ = (errorCode != 0) || (motionState == 3);
    moving_ = (motionState == 1);

    infoLabel_->setText(QStringLiteral("状态字 %1   错误码 %2   运动 %3")
                            .arg(hexText(statusWord), hexText(errorCode), motionText(motionState)));
    updateIndicator();
    updateButtons();
}

void AxisPanel::setPosition(qint32 pulses)
{
    positionLabel_->setText(QLocale().toString(pulses));
}

void AxisPanel::updateButtons()
{
    const bool ready = busReady_ && present_;
    enableButton_->setEnabled(ready && !enabled_);
    disableButton_->setEnabled(ready && enabled_);
    resetButton_->setEnabled(ready);
    stopButton_->setEnabled(ready && moving_);
    relativePlusButton_->setEnabled(ready && enabled_ && !moving_);
    relativeMinusButton_->setEnabled(ready && enabled_ && !moving_);
    absoluteButton_->setEnabled(ready && enabled_ && !moving_);
    targetSpin_->setEnabled(ready);
}

void AxisPanel::updateIndicator()
{
    QString color = QStringLiteral("#bdc3c7");  // 未使能
    QString text = QStringLiteral("未使能");

    if (!busReady_ || !present_) {
        text = QStringLiteral("离线");
    } else if (hasError_) {
        color = QStringLiteral("#e74c3c");
        text = QStringLiteral("故障");
    } else if (enabled_) {
        color = QStringLiteral("#2ecc71");
        text = QStringLiteral("已使能");
    }

    indicator_->setStyleSheet(
        QStringLiteral("background:%1; border-radius:6px;").arg(color));
    enabledLabel_->setText(text);
}
