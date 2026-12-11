#pragma once

#include <QWidget>

#include "ZEfg20p.h"

class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class ZEfg20pService;

/**
 * Z-EFG-20P 夹爪页：串口连接 + 状态显示 + 夹取/释放。
 *
 * 只负责界面，串口和线程由 ZEfg20pService 持有；主流程可以直接调
 * ZEfg20pService，不依赖这个页面。
 */
class ZEfg20pPage : public QWidget {
    Q_OBJECT

public:
    explicit ZEfg20pPage(ZEfg20pService* service, QWidget* parent = nullptr);

signals:
    void logMessage(const QString& text);

private slots:
    void onOpenClicked();
    void onOpened(bool ok, const QString& message);
    void onClosed();
    void onStatusUpdated(const ZEfg20pStatus& status);
    void onActionFinished(const QString& action, bool ok, const QString& message);
    void onErrorOccurred(const QString& text);

private:
    void setPortUi(bool open);
    void updateActionEnabled();

    static QString initStateText(quint16 state);
    static QString gripStateText(quint16 state);

    ZEfg20pService* service_ = nullptr;

    // 连接
    QLineEdit* portEdit_ = nullptr;
    QSpinBox* idSpin_ = nullptr;
    QPushButton* openButton_ = nullptr;
    QLabel* portLabel_ = nullptr;

    // 状态
    QLabel* initStateLabel_ = nullptr;
    QLabel* gripStateLabel_ = nullptr;
    QLabel* positionLabel_ = nullptr;
    QLabel* errorLabel_ = nullptr;

    // 控制
    QDoubleSpinBox* positionSpin_ = nullptr;
    QDoubleSpinBox* speedSpin_ = nullptr;
    QDoubleSpinBox* currentSpin_ = nullptr;
    QPushButton* graspButton_ = nullptr;
    QPushButton* releaseButton_ = nullptr;
    QPushButton* initButton_ = nullptr;

    bool portOpen_ = false;
    bool busy_ = false;
};
