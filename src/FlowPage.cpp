#include "FlowPage.h"

#include <QAbstractItemView>
#include <QBrush>
#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

#include "GripperService.h"
#include "MotorService.h"
#include "PipetteService.h"
#include "ZEfg20pService.h"

namespace {

const char* kDeviceColor[] = {"#6b7280", "#15803d", "#b45309"};

QString statusColor(FlowEngine::State state)
{
    switch (state) {
    case FlowEngine::State::Idle:
        return QStringLiteral("#6b7280");
    case FlowEngine::State::Running:
        return QStringLiteral("#1d4ed8");
    case FlowEngine::State::Paused:
        return QStringLiteral("#b45309");
    case FlowEngine::State::Failed:
        return QStringLiteral("#b91c1c");
    case FlowEngine::State::Finished:
        return QStringLiteral("#15803d");
    }
    return QStringLiteral("#6b7280");
}

QString statusText(FlowEngine::State state)
{
    switch (state) {
    case FlowEngine::State::Idle:
        return QStringLiteral("空闲");
    case FlowEngine::State::Running:
        return QStringLiteral("运行中");
    case FlowEngine::State::Paused:
        return QStringLiteral("已暂停");
    case FlowEngine::State::Failed:
        return QStringLiteral("失败");
    case FlowEngine::State::Finished:
        return QStringLiteral("已完成");
    }
    return QStringLiteral("空闲");
}

}  // namespace

FlowPage::FlowPage(FlowEngine* engine, MotorService* motor, GripperService* gripper,
                   ZEfg20pService* zefg, PipetteService* pipette, QWidget* parent)
    : QWidget(parent),
      engine_(engine),
      motor_(motor),
      gripper_(gripper),
      zefg_(zefg),
      pipette_(pipette)
{
    program_ = FlowProgram::defaultProgram();
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));

    buildUi();
    connectServices();
    connectEngine();

    loadProgram();
    engine_->setProgram(program_);
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));

    refreshTable();
    selectRow(0);
    populateStep(0);
    setDirty(false);
    updateStateLabel();
    updateControls();
    refreshDeviceLabels();
}

// ---------------------------------------------------------------------------
//  界面
// ---------------------------------------------------------------------------
void FlowPage::buildUi()
{
    auto* root = new QVBoxLayout(this);

    // 顶部设备状态
    auto* statusRow = new QHBoxLayout;
    motorStateLabel_ = new QLabel(this);
    rotaryStateLabel_ = new QLabel(this);
    parallelStateLabel_ = new QLabel(this);
    pipetteStateLabel_ = new QLabel(this);
    checkButton_ = new QPushButton(QStringLiteral("检查设备"), this);

    statusRow->addWidget(motorStateLabel_);
    statusRow->addSpacing(14);
    statusRow->addWidget(rotaryStateLabel_);
    statusRow->addSpacing(14);
    statusRow->addWidget(parallelStateLabel_);
    statusRow->addSpacing(14);
    statusRow->addWidget(pipetteStateLabel_);
    statusRow->addStretch();
    statusRow->addWidget(checkButton_);
    root->addLayout(statusRow);

    auto* hint = new QLabel(
        QStringLiteral("使用顺序：先在各自的设备页打开总线/串口并完成初始化，再回到本页开始。"
                       "运行中四个设备页会被锁定，防止手动命令和流程冲突。"),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#6b7280;"));
    root->addWidget(hint);

    // 步骤表
    stepsTable_ = new QTableWidget(0, 7, this);
    stepsTable_->setHorizontalHeaderLabels({QStringLiteral("#"), QStringLiteral("启用"),
                                            QStringLiteral("设备"), QStringLiteral("动作"),
                                            QStringLiteral("参数"), QStringLiteral("超时"),
                                            QStringLiteral("状态")});
    stepsTable_->verticalHeader()->setVisible(false);
    stepsTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    stepsTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    stepsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    stepsTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    stepsTable_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    stepsTable_->setColumnWidth(0, 44);

    auto* tableBox = new QWidget(this);
    auto* tableLayout = new QVBoxLayout(tableBox);
    tableLayout->setContentsMargins(0, 0, 0, 0);
    tableLayout->addWidget(stepsTable_);

    addButton_ = new QPushButton(QStringLiteral("插入"), this);
    deleteButton_ = new QPushButton(QStringLiteral("删除"), this);
    upButton_ = new QPushButton(QStringLiteral("上移"), this);
    downButton_ = new QPushButton(QStringLiteral("下移"), this);
    restoreButton_ = new QPushButton(QStringLiteral("恢复默认"), this);
    saveButton_ = new QPushButton(QStringLiteral("保存参数"), this);
    reloadButton_ = new QPushButton(QStringLiteral("重新加载"), this);

    auto* editRow = new QHBoxLayout;
    editRow->addWidget(addButton_);
    editRow->addWidget(deleteButton_);
    editRow->addWidget(upButton_);
    editRow->addWidget(downButton_);
    editRow->addWidget(restoreButton_);
    editRow->addWidget(saveButton_);
    editRow->addWidget(reloadButton_);
    editRow->addStretch();
    tableLayout->addLayout(editRow);

    // 参数编辑
    paramGroup_ = new QGroupBox(QStringLiteral("步骤参数"), this);
    paramGroup_->setMinimumWidth(330);
    auto* paramLayout = new QVBoxLayout(paramGroup_);

    stepTitleLabel_ = new QLabel(QStringLiteral("未选择步骤"), paramGroup_);
    QFont titleFont = stepTitleLabel_->font();
    titleFont.setBold(true);
    stepTitleLabel_->setFont(titleFont);
    paramLayout->addWidget(stepTitleLabel_);

    paramForm_ = new QFormLayout;
    paramLayout->addLayout(paramForm_);

    metaForm_ = new QFormLayout;
    timeoutSpin_ = new QSpinBox(paramGroup_);
    timeoutSpin_->setRange(1, 600);
    timeoutSpin_->setSuffix(QStringLiteral(" s"));
    settleSpin_ = new QSpinBox(paramGroup_);
    settleSpin_->setRange(0, 10000);
    settleSpin_->setSuffix(QStringLiteral(" ms"));
    noteEdit_ = new QLineEdit(paramGroup_);
    metaForm_->addRow(QStringLiteral("超时"), timeoutSpin_);
    metaForm_->addRow(QStringLiteral("完成后延时"), settleSpin_);
    metaForm_->addRow(QStringLiteral("备注"), noteEdit_);
    paramLayout->addLayout(metaForm_);

    auto* applyButton = new QPushButton(QStringLiteral("应用"), paramGroup_);
    auto* resetStepButton = new QPushButton(QStringLiteral("恢复此步默认"), paramGroup_);
    auto* paramButtons = new QHBoxLayout;
    paramButtons->addWidget(applyButton);
    paramButtons->addWidget(resetStepButton);
    paramButtons->addStretch();
    paramLayout->addLayout(paramButtons);

    fileLabel_ = new QLabel(paramGroup_);
    fileLabel_->setWordWrap(true);
    fileLabel_->setStyleSheet(QStringLiteral("color:#6b7280;"));
    paramLayout->addWidget(fileLabel_);
    paramLayout->addStretch();

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(tableBox);
    splitter->addWidget(paramGroup_);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({760, 380});
    root->addWidget(splitter, 1);

    // 运行控制
    startButton_ = new QPushButton(QStringLiteral("开始"), this);
    startFromButton_ = new QPushButton(QStringLiteral("从选中步开始"), this);
    pauseButton_ = new QPushButton(QStringLiteral("暂停"), this);
    stepButton_ = new QPushButton(QStringLiteral("单步"), this);
    stopButton_ = new QPushButton(QStringLiteral("停止"), this);
    retryButton_ = new QPushButton(QStringLiteral("重试当前步"), this);
    skipButton_ = new QPushButton(QStringLiteral("跳过当前步"), this);

    auto* controlRow = new QHBoxLayout;
    controlRow->addWidget(startButton_);
    controlRow->addWidget(startFromButton_);
    controlRow->addWidget(pauseButton_);
    controlRow->addWidget(stepButton_);
    controlRow->addWidget(stopButton_);
    controlRow->addWidget(retryButton_);
    controlRow->addWidget(skipButton_);
    controlRow->addStretch();

    stateLabel_ = new QLabel(this);
    progressLabel_ = new QLabel(QStringLiteral("进度 0/0"), this);
    controlRow->addWidget(stateLabel_);
    controlRow->addSpacing(16);
    controlRow->addWidget(progressLabel_);
    root->addLayout(controlRow);

    currentLabel_ = new QLabel(QStringLiteral("当前：—"), this);
    currentLabel_->setWordWrap(true);
    root->addWidget(currentLabel_);

    // 按钮连接
    connect(applyButton, &QPushButton::clicked, this, &FlowPage::onApplyStep);
    connect(resetStepButton, &QPushButton::clicked, this, &FlowPage::onResetStep);
    connect(startButton_, &QPushButton::clicked, this, &FlowPage::onStart);
    connect(startFromButton_, &QPushButton::clicked, this, &FlowPage::onStartFromSelected);
    connect(pauseButton_, &QPushButton::clicked, this, &FlowPage::onPauseResume);
    connect(stepButton_, &QPushButton::clicked, this, &FlowPage::onStepOnce);
    connect(stopButton_, &QPushButton::clicked, this, &FlowPage::onStop);
    connect(retryButton_, &QPushButton::clicked, this, &FlowPage::onRetry);
    connect(skipButton_, &QPushButton::clicked, this, &FlowPage::onSkip);
    connect(addButton_, &QPushButton::clicked, this, &FlowPage::onAddStep);
    connect(deleteButton_, &QPushButton::clicked, this, &FlowPage::onDeleteStep);
    connect(upButton_, &QPushButton::clicked, this, &FlowPage::onMoveUp);
    connect(downButton_, &QPushButton::clicked, this, &FlowPage::onMoveDown);
    connect(restoreButton_, &QPushButton::clicked, this, &FlowPage::onRestoreDefaults);
    connect(saveButton_, &QPushButton::clicked, this, &FlowPage::onSave);
    connect(reloadButton_, &QPushButton::clicked, this, &FlowPage::onReload);
    connect(checkButton_, &QPushButton::clicked, this, &FlowPage::onCheckDevices);
    connect(stepsTable_, &QTableWidget::itemChanged, this, &FlowPage::onTableItemChanged);
    connect(stepsTable_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &FlowPage::onSelectionChanged);
}

void FlowPage::connectServices()
{
    connect(motor_, &MotorService::opened, this, [this](bool ok, const QString&) {
        motorOpen_ = ok;
        refreshDeviceLabels();
    });
    connect(motor_, &MotorService::closed, this, [this] {
        motorOpen_ = false;
        axisEnabled_[0] = false;
        axisEnabled_[1] = false;
        refreshDeviceLabels();
    });
    connect(motor_, &MotorService::enabledChanged, this, [this](int axis, bool enabled) {
        if (axis >= 0 && axis < 2) {
            axisEnabled_[axis] = enabled;
            refreshDeviceLabels();
        }
    });

    connect(gripper_, &GripperService::opened, this,
            [this](bool ok, const QString&, int) {
                rotaryOpen_ = ok;
                refreshDeviceLabels();
            });
    connect(gripper_, &GripperService::closed, this, [this] {
        rotaryOpen_ = false;
        refreshDeviceLabels();
    });

    connect(zefg_, &ZEfg20pService::opened, this, [this](bool ok, const QString&) {
        parallelOpen_ = ok;
        refreshDeviceLabels();
    });
    connect(zefg_, &ZEfg20pService::closed, this, [this] {
        parallelOpen_ = false;
        refreshDeviceLabels();
    });
    connect(zefg_, &ZEfg20pService::statusUpdated, this, [this](const ZEfg20pStatus& status) {
        zefgInitState_ = status.initState;
        refreshDeviceLabels();
    });

    connect(pipette_, &PipetteService::opened, this,
            [this](bool ok, const QString&, quint16, quint16) {
                pipetteOpen_ = ok;
                refreshDeviceLabels();
            });
    connect(pipette_, &PipetteService::closed, this, [this] {
        pipetteOpen_ = false;
        refreshDeviceLabels();
    });
    connect(pipette_, &PipetteService::statusUpdated, this, [this](const PipetteStatus& status) {
        pipetteRunState_ = status.runState;
        refreshDeviceLabels();
    });
}

void FlowPage::connectEngine()
{
    connect(engine_, &FlowEngine::stateChanged, this, &FlowPage::onEngineStateChanged);
    connect(engine_, &FlowEngine::runStarted, this, &FlowPage::onRunStarted);
    connect(engine_, &FlowEngine::stepStarted, this, &FlowPage::onStepStarted);
    connect(engine_, &FlowEngine::stepFinished, this, &FlowPage::onStepFinished);
    connect(engine_, &FlowEngine::stepSkipped, this, &FlowPage::onStepSkipped);
    connect(engine_, &FlowEngine::progressChanged, this, &FlowPage::onProgressChanged);
    connect(engine_, &FlowEngine::logMessage, this, &FlowPage::logMessage);
}

// ---------------------------------------------------------------------------
//  表格与参数
// ---------------------------------------------------------------------------
void FlowPage::refreshTable()
{
    const int keepRow = selectedRow();
    updatingTable_ = true;

    stepsTable_->clearContents();
    stepsTable_->setRowCount(program_.steps.size());

    for (int i = 0; i < program_.steps.size(); ++i) {
        const FlowStep& step = program_.steps.at(i);
        const FlowActionSpec* spec = FlowProgram::findSpec(step.action);
        QString status =
            i < stepStates_.size() ? stepStates_.at(i) : QStringLiteral("待执行");
        if (!step.enabled) {
            status = QStringLiteral("已禁用");
        }

        auto* indexItem = new QTableWidgetItem(QString::number(i + 1));
        auto* enabledItem = new QTableWidgetItem;
        enabledItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                              Qt::ItemIsUserCheckable);
        enabledItem->setCheckState(step.enabled ? Qt::Checked : Qt::Unchecked);
        auto* deviceItem = new QTableWidgetItem(spec != nullptr ? spec->deviceLabel
                                                                : QStringLiteral("?"));
        auto* actionItem = new QTableWidgetItem(spec != nullptr ? spec->actionLabel
                                                                : QStringLiteral("?"));
        auto* paramItem = new QTableWidgetItem(step.paramSummary());
        auto* timeoutItem = new QTableWidgetItem(
            QStringLiteral("%1 s").arg(step.timeoutMs / 1000.0, 0, 'f', 1));
        auto* statusItem = new QTableWidgetItem(status);

        for (QTableWidgetItem* item :
             {indexItem, enabledItem, deviceItem, actionItem, paramItem, timeoutItem,
              statusItem}) {
            item->setTextAlignment(Qt::AlignCenter);
        }
        deviceItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        actionItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        paramItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);

        if (!step.note.isEmpty()) {
            actionItem->setToolTip(step.note);
            paramItem->setToolTip(step.note);
        }

        QColor background;
        if (status == QStringLiteral("执行中")) {
            background = QColor(QStringLiteral("#dbeafe"));
        } else if (status == QStringLiteral("完成")) {
            background = QColor(QStringLiteral("#dcfce7"));
        } else if (status == QStringLiteral("失败")) {
            background = QColor(QStringLiteral("#fee2e2"));
        } else if (status == QStringLiteral("跳过")) {
            background = QColor(QStringLiteral("#fef3c7"));
        }

        if (!step.enabled) {
            const QBrush gray(QColor(QStringLiteral("#9ca3af")));
            for (QTableWidgetItem* item :
                 {indexItem, enabledItem, deviceItem, actionItem, paramItem, timeoutItem,
                  statusItem}) {
                item->setForeground(gray);
            }
        }
        if (background.isValid()) {
            const QBrush brush(background);
            for (QTableWidgetItem* item :
                 {indexItem, enabledItem, deviceItem, actionItem, paramItem, timeoutItem,
                  statusItem}) {
                item->setBackground(brush);
            }
        }

        stepsTable_->setItem(i, 0, indexItem);
        stepsTable_->setItem(i, 1, enabledItem);
        stepsTable_->setItem(i, 2, deviceItem);
        stepsTable_->setItem(i, 3, actionItem);
        stepsTable_->setItem(i, 4, paramItem);
        stepsTable_->setItem(i, 5, timeoutItem);
        stepsTable_->setItem(i, 6, statusItem);
    }

    updatingTable_ = false;

    int select = keepRow;
    const FlowEngine::State state = engine_->state();
    if ((state == FlowEngine::State::Running || state == FlowEngine::State::Paused ||
         state == FlowEngine::State::Failed) &&
        engine_->currentIndex() >= 0) {
        select = engine_->currentIndex();
    }
    selectRow(select);
    updateControls();
}

void FlowPage::populateStep(int row)
{
    clearParamForm();

    if (row < 0 || row >= program_.steps.size()) {
        stepTitleLabel_->setText(QStringLiteral("未选择步骤"));
        timeoutSpin_->setValue(15);
        settleSpin_->setValue(200);
        noteEdit_->clear();
        paramGroup_->setEnabled(false);
        return;
    }

    paramGroup_->setEnabled(true);

    const FlowStep& step = program_.steps.at(row);
    const FlowActionSpec* spec = FlowProgram::findSpec(step.action);
    if (spec == nullptr) {
        stepTitleLabel_->setText(QStringLiteral("未知动作"));
        return;
    }

    stepTitleLabel_->setText(QStringLiteral("第 %1 步：%2 - %3")
                                 .arg(row + 1)
                                 .arg(spec->deviceLabel)
                                 .arg(spec->actionLabel));

    for (const FlowParamSpec& param : spec->params) {
        const double value = step.params.value(param.key, param.defaultValue).toDouble();
        QWidget* editor = nullptr;

        if (param.decimals == 0) {
            auto* spin = new QSpinBox(paramGroup_);
            spin->setRange(qRound(param.minValue), qRound(param.maxValue));
            spin->setSingleStep(qMax(1, qRound(param.step)));
            spin->setValue(qRound(value));
            if (!param.unit.isEmpty()) {
                spin->setSuffix(QStringLiteral(" ") + param.unit);
            }
            editor = spin;
        } else {
            auto* spin = new QDoubleSpinBox(paramGroup_);
            spin->setDecimals(param.decimals);
            spin->setRange(param.minValue, param.maxValue);
            spin->setSingleStep(param.step);
            spin->setValue(value);
            if (!param.unit.isEmpty()) {
                spin->setSuffix(QStringLiteral(" ") + param.unit);
            }
            editor = spin;
        }

        paramEditors_.insert(param.key, editor);
        paramForm_->addRow(param.label, editor);
    }

    timeoutSpin_->setValue(qRound(step.timeoutMs / 1000.0));
    settleSpin_->setValue(step.settleMs);
    noteEdit_->setText(step.note);

    updateControls();
}

void FlowPage::clearParamForm()
{
    // QFormLayout 不能像 QBoxLayout 那样用 takeAt(0) 清空：
    // 布局为空时 takeAt(0) 会打印 "QFormLayout::takeAt: Invalid index 0"。
    // 这里改用 removeRow，并手动销毁行内的控件。
    while (paramForm_->rowCount() > 0) {
        QLayoutItem* labelItem = paramForm_->itemAt(0, QFormLayout::LabelRole);
        if (labelItem != nullptr && labelItem->widget() != nullptr) {
            labelItem->widget()->deleteLater();
        }
        QLayoutItem* fieldItem = paramForm_->itemAt(0, QFormLayout::FieldRole);
        if (fieldItem != nullptr && fieldItem->widget() != nullptr) {
            fieldItem->widget()->deleteLater();
        }
        paramForm_->removeRow(0);
    }
    paramEditors_.clear();
}

void FlowPage::onTableItemChanged(QTableWidgetItem* item)
{
    if (updatingTable_ || item == nullptr || item->column() != 1) {
        return;
    }

    const int row = item->row();
    if (row < 0 || row >= program_.steps.size()) {
        return;
    }

    const bool enabled = item->checkState() == Qt::Checked;
    if (program_.steps.at(row).enabled == enabled) {
        return;
    }
    program_.steps[row].enabled = enabled;
    applyProgramChange();
    updateControls();
}

void FlowPage::onSelectionChanged()
{
    if (updatingTable_) {
        return;
    }
    populateStep(selectedRow());
    updateControls();
}

void FlowPage::onApplyStep()
{
    const int row = selectedRow();
    if (row < 0 || row >= program_.steps.size()) {
        return;
    }

    FlowStep& step = program_.steps[row];
    for (auto it = paramEditors_.constBegin(); it != paramEditors_.constEnd(); ++it) {
        if (auto* spin = qobject_cast<QSpinBox*>(it.value())) {
            step.params.insert(it.key(), spin->value());
        } else if (auto* spin = qobject_cast<QDoubleSpinBox*>(it.value())) {
            step.params.insert(it.key(), spin->value());
        }
    }
    step.timeoutMs = timeoutSpin_->value() * 1000;
    step.settleMs = settleSpin_->value();
    step.note = noteEdit_->text().trimmed();

    applyProgramChange();
    refreshTable();
    selectRow(row);
    populateStep(row);
    log(QStringLiteral("第 %1 步参数已更新").arg(row + 1));
}

void FlowPage::onResetStep()
{
    const int row = selectedRow();
    if (row < 0 || row >= program_.steps.size()) {
        return;
    }

    const bool enabled = program_.steps.at(row).enabled;
    program_.steps[row] = FlowProgram::defaultStep(program_.steps.at(row).action);
    program_.steps[row].enabled = enabled;

    applyProgramChange();
    refreshTable();
    selectRow(row);
    populateStep(row);
    log(QStringLiteral("第 %1 步已恢复默认参数").arg(row + 1));
}

// ---------------------------------------------------------------------------
//  运行控制
// ---------------------------------------------------------------------------
void FlowPage::onStart()
{
    engine_->start();
}

void FlowPage::onStartFromSelected()
{
    const int row = selectedRow();
    if (row < 0) {
        log(QStringLiteral("请先在表格里选中一个步骤"));
        return;
    }
    engine_->startFromStep(row);
}

void FlowPage::onPauseResume()
{
    if (engine_->state() == FlowEngine::State::Paused) {
        engine_->resume();
    } else {
        engine_->pause();
    }
}

void FlowPage::onStepOnce()
{
    engine_->stepOnce();
}

void FlowPage::onStop()
{
    engine_->stop();
}

void FlowPage::onRetry()
{
    engine_->retryCurrentStep();
}

void FlowPage::onSkip()
{
    engine_->skipCurrentStep();
}

// ---------------------------------------------------------------------------
//  步骤编辑
// ---------------------------------------------------------------------------
void FlowPage::onAddStep()
{
    const QVector<FlowActionSpec>& specs = FlowProgram::actionSpecs();
    QStringList labels;
    for (const FlowActionSpec& spec : specs) {
        labels << spec.deviceLabel + QStringLiteral(" - ") + spec.actionLabel;
    }

    bool ok = false;
    const QString choice = QInputDialog::getItem(this, QStringLiteral("插入步骤"),
                                                 QStringLiteral("选择动作："), labels, 0,
                                                 false, &ok);
    if (!ok) {
        return;
    }

    const int specIndex = labels.indexOf(choice);
    if (specIndex < 0) {
        return;
    }

    const int row = selectedRow();
    const int insertAt = row >= 0 ? row + 1 : program_.steps.size();
    program_.steps.insert(insertAt, FlowProgram::defaultStep(specs.at(specIndex).action));

    applyProgramChange();
    refreshTable();
    selectRow(insertAt);
    populateStep(insertAt);
    log(QStringLiteral("已在第 %1 步后插入新步骤").arg(row + 1));
}

void FlowPage::onDeleteStep()
{
    if (program_.steps.size() <= 1) {
        log(QStringLiteral("流程至少保留一步"));
        return;
    }

    const int row = selectedRow();
    if (row < 0) {
        log(QStringLiteral("请先选中要删除的步骤"));
        return;
    }

    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除步骤"),
        QStringLiteral("确定删除第 %1 步？").arg(row + 1));
    if (answer != QMessageBox::Yes) {
        return;
    }

    program_.steps.removeAt(row);
    applyProgramChange();
    refreshTable();
    const int nextRow = qMin(row, program_.steps.size() - 1);
    selectRow(nextRow);
    populateStep(nextRow);
    log(QStringLiteral("已删除第 %1 步").arg(row + 1));
}

void FlowPage::onMoveUp()
{
    const int row = selectedRow();
    if (row <= 0 || row >= program_.steps.size()) {
        return;
    }
    program_.steps.swapItemsAt(row, row - 1);

    applyProgramChange();
    refreshTable();
    selectRow(row - 1);
    populateStep(row - 1);
}

void FlowPage::onMoveDown()
{
    const int row = selectedRow();
    if (row < 0 || row >= program_.steps.size() - 1) {
        return;
    }
    program_.steps.swapItemsAt(row, row + 1);

    applyProgramChange();
    refreshTable();
    selectRow(row + 1);
    populateStep(row + 1);
}

void FlowPage::onRestoreDefaults()
{
    const auto answer = QMessageBox::question(
        this, QStringLiteral("恢复默认"),
        QStringLiteral("恢复默认 20 步流程？当前修改会丢失。"));
    if (answer != QMessageBox::Yes) {
        return;
    }

    program_ = FlowProgram::defaultProgram();
    applyProgramChange();
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));
    refreshTable();
    selectRow(0);
    populateStep(0);
    log(QStringLiteral("已恢复默认 20 步流程"));
}

// ---------------------------------------------------------------------------
//  参数文件
// ---------------------------------------------------------------------------
void FlowPage::onSave()
{
    if (saveProgram()) {
        setDirty(false);
        log(QStringLiteral("参数已保存：%1").arg(configPath()));
    }
}

void FlowPage::onReload()
{
    if (dirty_) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("重新加载"),
            QStringLiteral("当前有未保存的修改，重新加载会丢弃，继续？"));
        if (answer != QMessageBox::Yes) {
            return;
        }
    }

    if (!loadProgram()) {
        return;
    }

    engine_->setProgram(program_);
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));
    refreshTable();
    selectRow(0);
    populateStep(0);
    setDirty(false);
    updateControls();
}

bool FlowPage::loadProgram()
{
    const QString path = configPath();
    QFile file(path);
    if (!file.exists()) {
        log(QStringLiteral("未找到参数文件 %1，当前使用默认流程").arg(path));
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        log(QStringLiteral("无法读取参数文件：%1").arg(path));
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        log(QStringLiteral("参数文件解析失败：%1").arg(parseError.errorString()));
        return false;
    }

    FlowProgram loaded;
    QString error;
    if (!FlowProgram::fromJson(document.object(), &loaded, &error)) {
        log(QStringLiteral("参数文件内容无效：%1").arg(error));
        return false;
    }

    program_ = loaded;
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));
    log(QStringLiteral("已加载参数文件：%1").arg(path));
    return true;
}

bool FlowPage::saveProgram()
{
    const QString path = configPath();
    QDir dir(QFileInfo(path).absolutePath());
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        log(QStringLiteral("无法创建配置目录：%1").arg(dir.absolutePath()));
        return false;
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        log(QStringLiteral("无法写入参数文件：%1").arg(path));
        return false;
    }

    const QByteArray data =
        QJsonDocument(program_.toJson()).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size()) {
        log(QStringLiteral("写入参数文件失败：%1").arg(path));
        return false;
    }
    return true;
}

void FlowPage::applyProgramChange()
{
    engine_->setProgram(program_);
    setDirty(true);
}

void FlowPage::setDirty(bool dirty)
{
    dirty_ = dirty;
    updateFileLabel();
}

void FlowPage::updateFileLabel()
{
    const QString path = configPath();
    const bool exists = QFile::exists(path);

    QString state;
    if (dirty_) {
        state = QStringLiteral("有未保存的修改");
    } else if (exists) {
        state = QStringLiteral("已保存 / 已加载");
    } else {
        state = QStringLiteral("尚未保存（当前为默认流程）");
    }

    fileLabel_->setText(QStringLiteral("参数文件：%1\n%2").arg(path, state));
}

// ---------------------------------------------------------------------------
//  设备状态
// ---------------------------------------------------------------------------
void FlowPage::onCheckDevices()
{
    QStringList problems;

    if (!motorOpen_) {
        problems << QStringLiteral("电机总线未打开");
    } else if (!axisEnabled_[0] || !axisEnabled_[1]) {
        problems << QStringLiteral("轴1/轴2 未使能");
    }

    if (!rotaryOpen_) {
        problems << QStringLiteral("旋转夹爪串口未打开");
    }

    if (!parallelOpen_) {
        problems << QStringLiteral("平行夹爪串口未打开");
    } else if (zefgInitState_ != 5) {
        problems << QStringLiteral("平行夹爪未初始化（请先在设备页初始化）");
    }

    if (!pipetteOpen_) {
        problems << QStringLiteral("移液枪串口未打开");
    } else if (pipetteRunState_ == 88) {
        problems << QStringLiteral("移液枪未复位");
    } else if (pipetteRunState_ == 99) {
        problems << QStringLiteral("移液枪处于错误状态");
    }

    if (problems.isEmpty()) {
        log(QStringLiteral("设备检查通过，可以开始流程。"));
    } else {
        log(QStringLiteral("设备检查未通过：\n  - %1").arg(problems.join(QStringLiteral("\n  - "))));
    }
}

void FlowPage::refreshDeviceLabels()
{
    const QString axis1 = axisEnabled_[0] ? QStringLiteral("使能") : QStringLiteral("未使能");
    const QString axis2 = axisEnabled_[1] ? QStringLiteral("使能") : QStringLiteral("未使能");
    setDeviceLabel(motorStateLabel_,
                   motorOpen_ ? QStringLiteral("电机总线：已打开（轴1 %1 / 轴2 %2）")
                                    .arg(axis1, axis2)
                              : QStringLiteral("电机总线：未打开"),
                   motorOpen_ ? ((axisEnabled_[0] && axisEnabled_[1]) ? 1 : 2) : 0);

    setDeviceLabel(rotaryStateLabel_,
                   rotaryOpen_ ? QStringLiteral("旋转夹爪：已打开")
                               : QStringLiteral("旋转夹爪：未打开"),
                   rotaryOpen_ ? 1 : 0);

    if (!parallelOpen_) {
        setDeviceLabel(parallelStateLabel_, QStringLiteral("平行夹爪：未打开"), 0);
    } else if (zefgInitState_ != 5) {
        setDeviceLabel(parallelStateLabel_, QStringLiteral("平行夹爪：已打开，未初始化"), 2);
    } else {
        setDeviceLabel(parallelStateLabel_, QStringLiteral("平行夹爪：已打开，已初始化"), 1);
    }

    if (!pipetteOpen_) {
        setDeviceLabel(pipetteStateLabel_, QStringLiteral("移液枪：未打开"), 0);
    } else if (pipetteRunState_ == 88) {
        setDeviceLabel(pipetteStateLabel_, QStringLiteral("移液枪：已打开，未复位"), 2);
    } else if (pipetteRunState_ == 99) {
        setDeviceLabel(pipetteStateLabel_, QStringLiteral("移液枪：已打开，错误状态"), 2);
    } else {
        setDeviceLabel(pipetteStateLabel_, QStringLiteral("移液枪：已打开"), 1);
    }
}

void FlowPage::setDeviceLabel(QLabel* label, const QString& text, int level)
{
    if (label == nullptr) {
        return;
    }
    const int index = qBound(0, level, 2);
    label->setStyleSheet(QStringLiteral("color:%1;")
                             .arg(QString::fromLatin1(kDeviceColor[index])));
    if (label->text() != text) {
        label->setText(text);
    }
}

// ---------------------------------------------------------------------------
//  引擎回调
// ---------------------------------------------------------------------------
void FlowPage::onEngineStateChanged(FlowEngine::State state)
{
    Q_UNUSED(state)
    updateStateLabel();
    updateControls();
}

void FlowPage::onRunStarted()
{
    stepStates_ = QVector<QString>(program_.steps.size(), QStringLiteral("待执行"));
    currentLabel_->setText(QStringLiteral("当前：准备开始"));
    refreshTable();
}

void FlowPage::onStepStarted(int index, const QString& description)
{
    if (index >= 0 && index < stepStates_.size()) {
        stepStates_[index] = QStringLiteral("执行中");
    }
    currentLabel_->setText(QStringLiteral("当前：第 %1 步 - %2").arg(index + 1).arg(description));
    refreshTable();
    selectRow(index);
}

void FlowPage::onStepFinished(int index, bool ok, const QString& message)
{
    if (index >= 0 && index < stepStates_.size()) {
        stepStates_[index] = ok ? QStringLiteral("完成") : QStringLiteral("失败");
    }

    if (ok) {
        currentLabel_->setText(QStringLiteral("第 %1 步完成").arg(index + 1));
    } else {
        currentLabel_->setText(
            QStringLiteral("第 %1 步失败：%2").arg(index + 1).arg(message));
    }

    refreshTable();
    selectRow(index);
}

void FlowPage::onStepSkipped(int index)
{
    if (index >= 0 && index < stepStates_.size()) {
        stepStates_[index] = QStringLiteral("跳过");
    }
    currentLabel_->setText(QStringLiteral("已跳过第 %1 步").arg(index + 1));
    refreshTable();
}

void FlowPage::onProgressChanged(int completed, int total)
{
    progressLabel_->setText(QStringLiteral("进度 %1/%2").arg(completed).arg(total));
}

void FlowPage::updateStateLabel()
{
    const FlowEngine::State state = engine_->state();
    stateLabel_->setText(QStringLiteral("状态：%1").arg(statusText(state)));
    stateLabel_->setStyleSheet(
        QStringLiteral("color:%1; font-weight:bold;").arg(statusColor(state)));
}

void FlowPage::updateControls()
{
    const FlowEngine::State state = engine_->state();
    const bool running = state == FlowEngine::State::Running;
    const bool paused = state == FlowEngine::State::Paused;
    const bool failed = state == FlowEngine::State::Failed;
    const bool locked = running || paused || failed;
    const int row = selectedRow();

    startButton_->setEnabled(!locked);
    startFromButton_->setEnabled(!locked && row >= 0);
    pauseButton_->setEnabled(running || paused);
    pauseButton_->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    stepButton_->setEnabled(!running && !failed);
    stopButton_->setEnabled(state != FlowEngine::State::Idle);
    retryButton_->setEnabled(failed);
    skipButton_->setEnabled(failed);

    stepsTable_->setEnabled(!locked);
    paramGroup_->setEnabled(!locked && row >= 0);

    addButton_->setEnabled(!locked);
    deleteButton_->setEnabled(!locked);
    upButton_->setEnabled(!locked);
    downButton_->setEnabled(!locked);
    restoreButton_->setEnabled(!locked);
    saveButton_->setEnabled(!locked);
    reloadButton_->setEnabled(!locked);
}

// ---------------------------------------------------------------------------
//  工具
// ---------------------------------------------------------------------------
void FlowPage::selectRow(int row)
{
    if (row >= 0 && row < stepsTable_->rowCount()) {
        stepsTable_->selectRow(row);
        stepsTable_->setCurrentCell(row, 0);
    } else {
        stepsTable_->clearSelection();
    }
}

int FlowPage::selectedRow() const
{
    if (stepsTable_ == nullptr || stepsTable_->selectionModel() == nullptr) {
        return -1;
    }
    const QModelIndexList rows = stepsTable_->selectionModel()->selectedRows();
    return rows.isEmpty() ? -1 : rows.first().row();
}

QString FlowPage::configPath() const
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/config/flow.json");
}

void FlowPage::log(const QString& text)
{
    emit logMessage(text);
}
