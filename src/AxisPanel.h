#pragma once

#include <QGroupBox>

class QLabel;
class QPushButton;
class QSpinBox;

/**
 * 单个轴的控制面板：位置、状态、使能、相对/绝对运动。
 * 只发请求，不直接碰总线；由 MotorPage 转发给工作线程。
 */
class AxisPanel : public QGroupBox {
    Q_OBJECT

public:
    explicit AxisPanel(int axis, QWidget* parent = nullptr);

    int axis() const { return axis_; }

    void setBusReady(bool ready);
    void setPresent(bool present);
    void setEnabledState(bool enabled);
    void setStatus(quint16 statusWord, quint16 errorCode, int motionState);
    void setPosition(qint32 pulses);

signals:
    void enableRequested(int axis);
    void disableRequested(int axis);
    void resetRequested(int axis);
    void stopRequested(int axis);
    void moveRelativeRequested(int axis, int pulses);
    void moveAbsoluteRequested(int axis, int pulses);

private:
    void updateButtons();
    void updateIndicator();

    int axis_ = 0;
    bool busReady_ = false;
    bool present_ = false;
    bool enabled_ = false;
    bool moving_ = false;
    bool hasError_ = false;

    QLabel* positionLabel_ = nullptr;
    QLabel* indicator_ = nullptr;
    QLabel* enabledLabel_ = nullptr;
    QLabel* infoLabel_ = nullptr;
    QSpinBox* targetSpin_ = nullptr;

    QPushButton* enableButton_ = nullptr;
    QPushButton* disableButton_ = nullptr;
    QPushButton* resetButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QPushButton* relativePlusButton_ = nullptr;
    QPushButton* relativeMinusButton_ = nullptr;
    QPushButton* absoluteButton_ = nullptr;
};
