#pragma once

#include <QMainWindow>

class GripperPage;
class GripperService;
class FlowEngine;
class FlowPage;
class MotorPage;
class MotorService;
class PipettePage;
class PipetteService;
class QPlainTextEdit;
class ZEfg20pPage;
class ZEfg20pService;

/**
 * 主窗口：设备页由 QTabWidget 管理（电机控制 / 旋转夹爪 / 移液枪）。
 *
 * 后续增加机器人、相机等设备时，在这里再 addTab 一个新的设备页，
 * 日志仍共用底部 dock，不需要改已有页面。
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void appendLog(const QString& text);

private:
    MotorService* motorService_ = nullptr;
    MotorPage* motorPage_ = nullptr;
    GripperService* gripperService_ = nullptr;
    GripperPage* gripperPage_ = nullptr;
    PipetteService* pipetteService_ = nullptr;
    PipettePage* pipettePage_ = nullptr;
    ZEfg20pService* zefgService_ = nullptr;
    ZEfg20pPage* zefgPage_ = nullptr;
    FlowEngine* flowEngine_ = nullptr;
    FlowPage* flowPage_ = nullptr;
    QPlainTextEdit* logView_ = nullptr;
};
