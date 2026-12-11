#pragma once

#include <QWidget>

class AxisPanel;
class MotorService;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

/**
 * 电机设备页：总线开关 + 轴 1 / 轴 2 控制面板。
 *
 * 只负责界面，线程和总线由 MotorService 持有；主流程可以直接调 MotorService，
 * 不依赖这个页面。
 */
class MotorPage : public QWidget {
    Q_OBJECT

public:
    explicit MotorPage(MotorService* service, QWidget* parent = nullptr);

signals:
    void logMessage(const QString& text);
    void busStateChanged(const QString& state);

private slots:
    void onOpenClicked();
    void onOpened(bool ok, const QString& message);
    void onAxisPresent(int axis, bool present);
    void onEnabledChanged(int axis, bool enabled);
    void onStatusUpdated(int axis, quint16 statusWord, qint32 position, quint16 errorCode,
                         int motionState);
    void onMotionFinished(int axis, bool ok);
    void onErrorOccurred(int axis, const QString& text);

private:
    void setBusUi(bool open);
    AxisPanel* panelForAxis(int axis) const;

    MotorService* service_ = nullptr;

    QLineEdit* ifnameEdit_ = nullptr;
    QSpinBox* pprSpin_ = nullptr;
    QPushButton* openButton_ = nullptr;
    QLabel* busLabel_ = nullptr;
    AxisPanel* panels_[2] = {nullptr, nullptr};

    bool busOpen_ = false;
    bool opening_ = false;
};
