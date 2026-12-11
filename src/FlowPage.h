#pragma once

#include <QHash>
#include <QVector>
#include <QWidget>

#include "FlowEngine.h"
#include "FlowProgram.h"

class GripperService;
class MotorService;
class PipetteService;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;
class ZEfg20pService;

/**
 * 总流程页：步骤表 + 参数编辑 + 运行控制 + 设备状态。
 *
 * 只负责界面和参数文件，执行逻辑全部在 FlowEngine。
 * 四个设备调试页保持原样，这里不修改它们。
 */
class FlowPage : public QWidget {
    Q_OBJECT

public:
    explicit FlowPage(FlowEngine* engine, MotorService* motor, GripperService* gripper,
                      ZEfg20pService* zefg, PipetteService* pipette, QWidget* parent = nullptr);

signals:
    void logMessage(const QString& text);

private slots:
    void onTableItemChanged(QTableWidgetItem* item);
    void onSelectionChanged();
    void onApplyStep();
    void onResetStep();
    void onStart();
    void onStartFromSelected();
    void onPauseResume();
    void onStepOnce();
    void onStop();
    void onRetry();
    void onSkip();
    void onAddStep();
    void onDeleteStep();
    void onMoveUp();
    void onMoveDown();
    void onRestoreDefaults();
    void onSave();
    void onReload();
    void onCheckDevices();

    void onEngineStateChanged(FlowEngine::State state);
    void onRunStarted();
    void onStepStarted(int index, const QString& description);
    void onStepFinished(int index, bool ok, const QString& message);
    void onStepSkipped(int index);
    void onProgressChanged(int completed, int total);

private:
    void buildUi();
    void connectServices();
    void connectEngine();
    void refreshTable();
    void populateStep(int row);
    void clearParamForm();
    void updateControls();
    void updateStateLabel();
    void updateFileLabel();
    void refreshDeviceLabels();
    void setDeviceLabel(QLabel* label, const QString& text, int level);
    void selectRow(int row);
    int selectedRow() const;
    void setDirty(bool dirty);
    void applyProgramChange();
    bool loadProgram();
    bool saveProgram();
    void log(const QString& text);
    QString configPath() const;

    FlowEngine* engine_ = nullptr;
    MotorService* motor_ = nullptr;
    GripperService* gripper_ = nullptr;
    ZEfg20pService* zefg_ = nullptr;
    PipetteService* pipette_ = nullptr;

    FlowProgram program_;
    QVector<QString> stepStates_;
    bool updatingTable_ = false;
    bool dirty_ = false;

    // 设备状态缓存（只存界面需要的最小信息）
    bool motorOpen_ = false;
    bool axisEnabled_[2] = {false, false};
    bool rotaryOpen_ = false;
    bool parallelOpen_ = false;
    bool pipetteOpen_ = false;
    quint16 zefgInitState_ = 0;
    quint16 pipetteRunState_ = 0;

    // 顶部设备状态
    QLabel* motorStateLabel_ = nullptr;
    QLabel* rotaryStateLabel_ = nullptr;
    QLabel* parallelStateLabel_ = nullptr;
    QLabel* pipetteStateLabel_ = nullptr;

    // 步骤表
    QTableWidget* stepsTable_ = nullptr;

    // 参数编辑
    QGroupBox* paramGroup_ = nullptr;
    QLabel* stepTitleLabel_ = nullptr;
    QFormLayout* paramForm_ = nullptr;
    QFormLayout* metaForm_ = nullptr;
    QHash<QString, QWidget*> paramEditors_;
    QSpinBox* timeoutSpin_ = nullptr;
    QSpinBox* settleSpin_ = nullptr;
    QLineEdit* noteEdit_ = nullptr;
    QLabel* fileLabel_ = nullptr;

    // 控制按钮
    QPushButton* startButton_ = nullptr;
    QPushButton* startFromButton_ = nullptr;
    QPushButton* pauseButton_ = nullptr;
    QPushButton* stepButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QPushButton* retryButton_ = nullptr;
    QPushButton* skipButton_ = nullptr;

    // 编辑按钮
    QPushButton* addButton_ = nullptr;
    QPushButton* deleteButton_ = nullptr;
    QPushButton* upButton_ = nullptr;
    QPushButton* downButton_ = nullptr;
    QPushButton* restoreButton_ = nullptr;
    QPushButton* saveButton_ = nullptr;
    QPushButton* reloadButton_ = nullptr;
    QPushButton* checkButton_ = nullptr;

    // 底部状态
    QLabel* stateLabel_ = nullptr;
    QLabel* progressLabel_ = nullptr;
    QLabel* currentLabel_ = nullptr;
};
