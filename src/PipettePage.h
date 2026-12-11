#pragma once

#include <QWidget>

#include "Pipette.h"

class PipetteService;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

/**
 * 移液枪页：串口连接 + 状态显示 + Z 轴控制 + 吸/吐液 + 退 Tip 头。
 *
 * 只负责界面，串口和线程由 PipetteService 持有；主流程可以直接调
 * PipetteService，不依赖这个页面。
 */
class PipettePage : public QWidget {
    Q_OBJECT

public:
    explicit PipettePage(PipetteService* service, QWidget* parent = nullptr);

signals:
    void logMessage(const QString& text);

private slots:
    void onOpenClicked();
    void onOpened(bool ok, const QString& message, quint16 deviceType, quint16 version);
    void onClosed();
    void onStatusUpdated(const PipetteStatus& status);
    void onActionFinished(const QString& action, bool ok, const QString& message);
    void onErrorOccurred(const QString& text);

private:
    void setPortUi(bool open);
    void updateActionEnabled();
    static QString runStateText(quint16 state);
    static QString versionText(quint16 version);

    PipetteService* service_ = nullptr;

    // 连接
    QLineEdit* portEdit_ = nullptr;
    QSpinBox* idSpin_ = nullptr;
    QPushButton* openButton_ = nullptr;
    QLabel* portLabel_ = nullptr;

    // 状态
    QLabel* runStateLabel_ = nullptr;
    QLabel* errorLabel_ = nullptr;
    QLabel* tipLabel_ = nullptr;
    QLabel* zPositionLabel_ = nullptr;
    QLabel* zSpeedLabel_ = nullptr;
    QLabel* volumeLabel_ = nullptr;
    QLabel* pressureLabel_ = nullptr;
    QLabel* tempLabel_ = nullptr;

    // Z 轴
    QDoubleSpinBox* absPositionSpin_ = nullptr;
    QDoubleSpinBox* zSpeedSpin_ = nullptr;
    QDoubleSpinBox* relStepSpin_ = nullptr;
    QPushButton* moveAbsButton_ = nullptr;
    QPushButton* moveRelButton_ = nullptr;
    QPushButton* moveUpButton_ = nullptr;
    QPushButton* moveDownButton_ = nullptr;
    QPushButton* zResetButton_ = nullptr;

    // 移液
    QDoubleSpinBox* aspirateVolumeSpin_ = nullptr;
    QDoubleSpinBox* aspirateSpeedSpin_ = nullptr;
    QDoubleSpinBox* preVolumeSpin_ = nullptr;
    QPushButton* aspirateButton_ = nullptr;
    QDoubleSpinBox* dispenseVolumeSpin_ = nullptr;
    QDoubleSpinBox* dispenseSpeedSpin_ = nullptr;
    QDoubleSpinBox* returnVolumeSpin_ = nullptr;
    QDoubleSpinBox* returnSpeedSpin_ = nullptr;
    QPushButton* dispenseButton_ = nullptr;
    QPushButton* ejectButton_ = nullptr;

    QPushButton* homeButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;

    bool portOpen_ = false;
    bool busy_ = false;
};
