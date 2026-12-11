#pragma once

#include <QWidget>

class GripperService;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

/**
 * 旋转夹爪页：串口连接 + 夹持板（夹/开）+ 旋转板（角度/速度）。
 *
 * 只负责界面，串口和线程由 GripperService 持有；主流程可以直接调
 * GripperService，不依赖这个页面。
 */
class GripperPage : public QWidget {
    Q_OBJECT

public:
    explicit GripperPage(GripperService* service, QWidget* parent = nullptr);

signals:
    void logMessage(const QString& text);

private slots:
    void onOpenClicked();
    void onOpened(bool ok, const QString& message, int pulsesPerRev);
    void onClosed();
    void onStatusUpdated(bool gripValid, quint16 gripState, quint16 gripError,
                         bool rotateValid, quint16 rotateState, quint16 rotateError,
                         qint32 targetPulses, qint32 actualPulses, bool rotating,
                         bool motorEnabled, int pulsesPerRev);
    void onActionFinished(const QString& action, bool ok, const QString& message);
    void onErrorOccurred(const QString& text);

private:
    void setPortUi(bool open);
    static QString gripperStateText(quint16 state);
    static QString angleText(qint32 pulses, int pulsesPerRev);

    GripperService* service_ = nullptr;

    QLineEdit* portEdit_ = nullptr;
    QSpinBox* gripIdSpin_ = nullptr;
    QSpinBox* rotateIdSpin_ = nullptr;
    QPushButton* openButton_ = nullptr;
    QLabel* portLabel_ = nullptr;

    // 夹持板
    QLabel* gripStateLabel_ = nullptr;
    QLabel* gripErrorLabel_ = nullptr;
    QSpinBox* gripSpeedSpin_ = nullptr;
    QPushButton* gripSpeedButton_ = nullptr;
    QPushButton* gripButton_ = nullptr;
    QPushButton* releaseButton_ = nullptr;

    // 旋转板
    QLabel* rotateStateLabel_ = nullptr;
    QLabel* rotateErrorLabel_ = nullptr;
    QLabel* targetLabel_ = nullptr;
    QLabel* actualLabel_ = nullptr;
    QDoubleSpinBox* relativeAngleSpin_ = nullptr;
    QDoubleSpinBox* absoluteAngleSpin_ = nullptr;
    QSpinBox* rotateSpeedSpin_ = nullptr;
    QPushButton* rotateSpeedButton_ = nullptr;
    QPushButton* rotateRelButton_ = nullptr;
    QPushButton* rotateAbsButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QPushButton* clearButton_ = nullptr;

    bool portOpen_ = false;
    bool opening_ = false;
    int pulsesPerRev_ = 8000;
};
