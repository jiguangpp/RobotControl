#include "MainWindow.h"

#include <QDateTime>
#include <QDockWidget>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QTabWidget>

#include "GripperPage.h"
#include "GripperService.h"
#include "FlowEngine.h"
#include "FlowPage.h"
#include "MotorPage.h"
#include "MotorService.h"
#include "PipettePage.h"
#include "PipetteService.h"
#include "ZEfg20pPage.h"
#include "ZEfg20pService.h"

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("主控系统 —— 电机 / 夹爪 / 移液枪调试"));
    resize(1180, 720);

    auto* tabs = new QTabWidget(this);
    motorService_ = new MotorService(this);
    motorPage_ = new MotorPage(motorService_, this);
    tabs->addTab(motorPage_, QStringLiteral("电机控制"));

    gripperService_ = new GripperService(this);
    gripperPage_ = new GripperPage(gripperService_, this);
    tabs->addTab(gripperPage_, QStringLiteral("旋转夹爪"));

    zefgService_ = new ZEfg20pService(this);
    zefgPage_ = new ZEfg20pPage(zefgService_, this);
    tabs->addTab(zefgPage_, QStringLiteral("平行夹爪 Z-EFG"));

    pipetteService_ = new PipetteService(this);
    pipettePage_ = new PipettePage(pipetteService_, this);
    tabs->addTab(pipettePage_, QStringLiteral("移液枪"));

    // 总流程页放在第一个标签，设备调试页全部保留
    flowEngine_ = new FlowEngine(motorService_, gripperService_, zefgService_, pipetteService_,
                                 this);
    flowPage_ = new FlowPage(flowEngine_, motorService_, gripperService_, zefgService_,
                             pipetteService_, this);
    tabs->insertTab(0, flowPage_, QStringLiteral("总流程"));
    tabs->setCurrentIndex(0);

    setCentralWidget(tabs);

    logView_ = new QPlainTextEdit(this);
    logView_->setReadOnly(true);
    logView_->setMaximumBlockCount(3000);
    logView_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto* dock = new QDockWidget(QStringLiteral("运行日志"), this);
    dock->setObjectName(QStringLiteral("logDock"));
    dock->setWidget(logView_);
    addDockWidget(Qt::BottomDockWidgetArea, dock);
    resizeDocks({dock}, {180}, Qt::Vertical);

    connect(motorPage_, &MotorPage::logMessage, this, &MainWindow::appendLog);
    connect(motorPage_, &MotorPage::busStateChanged, this, [this](const QString& state) {
        statusBar()->showMessage(state);
    });
    connect(gripperPage_, &GripperPage::logMessage, this, &MainWindow::appendLog);
    connect(zefgPage_, &ZEfg20pPage::logMessage, this, &MainWindow::appendLog);
    connect(pipettePage_, &PipettePage::logMessage, this, &MainWindow::appendLog);
    connect(flowPage_, &FlowPage::logMessage, this, &MainWindow::appendLog);

    // 流程运行/暂停时锁住四个设备调试页，避免手动命令和流程互相干扰
    connect(flowEngine_, &FlowEngine::stateChanged, this, [tabs](FlowEngine::State state) {
        const bool lock = state == FlowEngine::State::Running ||
                          state == FlowEngine::State::Paused;
        for (int i = 1; i < tabs->count(); ++i) {
            tabs->setTabEnabled(i, !lock);
        }
    });

    appendLog(QStringLiteral(
        "程序启动。电机页请先打开总线；夹爪页、移液枪页请先打开串口。"
        "设备就绪后在“总流程”页开始运行。"));
}

void MainWindow::appendLog(const QString& text)
{
    logView_->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz  ") + text);
}
