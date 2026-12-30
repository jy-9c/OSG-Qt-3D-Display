#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFont>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>

#include "aircraftparamspanel.h"
#include "controlpanel.h"
#include "infopanel.h"
#include "osgviewwidget.h"
#include "sceneassistantclient.h"
#include "sceneassistantpanel.h"
#include "sceneassistanttools.h"

namespace
{
    const QString kSettingsOrg = QStringLiteral("OSG_Qt");
    const QString kSettingsApp = QStringLiteral("OSG_Qt_sub");
    // 布局调整（场景助手从左侧标签页移到右下角）后改为 v3：一次性重置旧布局
    const QString kDockLayoutKey = QStringLiteral("dockLayout_v3");
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    setWindowTitle(QStringLiteral("OSG项目演示"));

    // 初始窗口尺寸：默认 1280x860，若屏幕较小则收缩到可用区域内
    QSize initial(1280, 860);
    if (QScreen* scr = screen())
    {
        const QRect avail = scr->availableGeometry();
        initial.setWidth(qMin(initial.width(), qMax(800, avail.width() - 40)));
        initial.setHeight(qMin(initial.height(), qMax(600, avail.height() - 60)));
    }
    resize(initial);

    // ADS 停靠管理器：自己铺满主窗口内容区
    m_dockManager = new ads::CDockManager(this);

    createDocks();
    createActions();
    createMenus();
    createToolBar();
    setupSceneAssistant();

    // 状态栏常驻操作提示
    statusBar()->showMessage(QStringLiteral("左键旋转·滚轮缩放·中键平移"));

    // 三维场景首次初始化完成后刷新一次界面状态
    connect(m_view, &OsgViewWidget::bridgeReady, this, [this]() {
        refreshState();
        refreshInfo();
    });
    connect(m_view, &OsgViewWidget::bridgeFailed, this, &MainWindow::onBridgeFailed);

    // 信息面板以 10Hz 刷新，数据来自场景实时状态
    m_infoTimer.setInterval(100);
    connect(&m_infoTimer, &QTimer::timeout, this, &MainWindow::refreshInfo);
    m_infoTimer.start();

    // 恢复上次退出时保存的停靠布局（首次启动没有记录，保持默认布局）
    restoreDockLayout();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::createDocks()
{
    // 三维场景：作为中央部件，固定不可关闭 / 浮动 / 拖动，保证原生窗口句柄稳定
    m_view = new OsgViewWidget(this);
    m_viewDock = new ads::CDockWidget(QStringLiteral("三维场景"), this);
    m_viewDock->setWidget(m_view);
    m_viewDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
    m_viewDock->setFeature(ads::CDockWidget::DockWidgetFloatable, false);
    m_viewDock->setFeature(ads::CDockWidget::DockWidgetMovable, false);
    m_viewDock->setIcon(style()->standardIcon(QStyle::SP_ComputerIcon));
    m_dockManager->setCentralWidget(m_viewDock);

    // 飞机与航线面板：左侧停靠（飞机列表/增删、参数、航路点表格、航迹开关、校验与资源提示）
    m_paramsPanel = new AircraftParamsPanel(this);
    m_paramsDock = new ads::CDockWidget(QStringLiteral("飞机与航线"), this);
    m_paramsDock->setWidget(m_paramsPanel);
    m_paramsDock->setIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    m_paramsArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_paramsDock);

    // 控制面板：右侧停靠
    m_controlPanel = new ControlPanel(this);
    m_controlDock = new ads::CDockWidget(QStringLiteral("控制面板"), this);
    m_controlDock->setWidget(m_controlPanel);
    m_controlDock->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_controlDock);

    // 对象信息 / 状态面板：底部停靠（靠左）
    m_infoPanel = new InfoPanel(this);
    m_infoDock = new ads::CDockWidget(QStringLiteral("对象信息 / 状态"), this);
    m_infoDock->setWidget(m_infoPanel);
    m_infoDock->setIcon(style()->standardIcon(QStyle::SP_FileDialogInfoView));
    m_infoArea = m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_infoDock);

    // 场景助手面板：停靠在对象信息面板的右侧（右下角）
    m_assistantPanel = new SceneAssistantPanel(this);
    m_assistantDock = new ads::CDockWidget(QStringLiteral("场景助手"), this);
    m_assistantDock->setWidget(m_assistantPanel);
    m_assistantDock->setIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));
    m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_assistantDock, m_infoArea);

    connect(m_controlPanel, &ControlPanel::playRequested, this, &MainWindow::onPlay);
    connect(m_controlPanel, &ControlPanel::pauseRequested, this, &MainWindow::onPause);
    connect(m_controlPanel, &ControlPanel::resumeRequested, this, &MainWindow::onResume);
    connect(m_controlPanel, &ControlPanel::resetRequested, this, &MainWindow::onReset);
    connect(m_controlPanel, &ControlPanel::timeScaleChanged, this, &MainWindow::onTimeScaleChanged);
    connect(m_controlPanel, &ControlPanel::cameraPresetRequested, this, &MainWindow::onCameraPresetRequested);

    connect(m_paramsPanel, &AircraftParamsPanel::aircraftSelected, this, &MainWindow::onAircraftSelected);
    connect(m_paramsPanel, &AircraftParamsPanel::addAircraftRequested, this, &MainWindow::onAddAircraft);
    connect(m_paramsPanel, &AircraftParamsPanel::removeAircraftRequested, this, &MainWindow::onRemoveAircraft);
    connect(m_paramsPanel, &AircraftParamsPanel::applyRequested, this, &MainWindow::onApplyConfig);
    connect(m_paramsPanel, &AircraftParamsPanel::resetRequested, this, &MainWindow::onResetConfig);
    connect(m_paramsPanel, &AircraftParamsPanel::trailToggled, this, &MainWindow::onTrailToggled);

    // 属性面板切换查看对象（飞机 / 太阳 / 地球 / 月球）后立即刷新显示
    connect(m_infoPanel, &InfoPanel::currentObjectChanged, this, &MainWindow::refreshInfo);
}

void MainWindow::createActions()
{
    m_actPlay = new QAction(style()->standardIcon(QStyle::SP_MediaPlay), QStringLiteral("播放"), this);
    m_actPlay->setToolTip(QStringLiteral("播放：仿真时间从当前时刻开始推进，所有飞机同步运动（未开始时可用）"));

    m_actPause = new QAction(style()->standardIcon(QStyle::SP_MediaPause), QStringLiteral("暂停"), this);
    m_actPause->setToolTip(QStringLiteral("暂停：冻结仿真时钟，所有飞机统一停止，仍可拖动视角观察（运行中可用）"));

    m_actResume = new QAction(style()->standardIcon(QStyle::SP_MediaSeekForward), QStringLiteral("继续"), this);
    m_actResume->setToolTip(QStringLiteral("继续：所有飞机从暂停时刻接着飞行（暂停后可用）"));

    m_actReset = new QAction(style()->standardIcon(QStyle::SP_BrowserReload), QStringLiteral("复位"), this);
    m_actReset->setToolTip(QStringLiteral("复位：仿真时间归零，所有飞机回到各自航线起点，视角恢复为整体预设"));

    connect(m_actPlay, &QAction::triggered, this, &MainWindow::onPlay);
    connect(m_actPause, &QAction::triggered, this, &MainWindow::onPause);
    connect(m_actResume, &QAction::triggered, this, &MainWindow::onResume);
    connect(m_actReset, &QAction::triggered, this, &MainWindow::onReset);

    m_actDefaultLayout = new QAction(QStringLiteral("重置面板布局"), this);
    connect(m_actDefaultLayout, &QAction::triggered, this, &MainWindow::applyDefaultLayout);
}

void MainWindow::createMenus()
{
    // 文件
    QMenu* fileMenu = ui->menubar->addMenu(QStringLiteral("文件(&F)"));
    QAction* actQuit = fileMenu->addAction(QStringLiteral("退出(&X)"));
    actQuit->setShortcut(QKeySequence::Quit);
    connect(actQuit, &QAction::triggered, this, &QWidget::close);

    // 控制
    QMenu* controlMenu = ui->menubar->addMenu(QStringLiteral("控制(&C)"));
    controlMenu->addAction(m_actPlay);
    controlMenu->addAction(m_actPause);
    controlMenu->addAction(m_actResume);
    controlMenu->addAction(m_actReset);

    // 视图：面板显隐由 ADS 的 toggleViewAction 自动维护勾选状态
    QMenu* viewMenu = ui->menubar->addMenu(QStringLiteral("视图(&V)"));
    QAction* toggleParams = m_paramsDock->toggleViewAction();
    QAction* toggleAssistant = m_assistantDock->toggleViewAction();
    QAction* toggleControl = m_controlDock->toggleViewAction();
    QAction* toggleInfo = m_infoDock->toggleViewAction();
    toggleControl->setToolTip(QStringLiteral("显示 / 隐藏控制面板"));
    toggleParams->setToolTip(QStringLiteral("显示 / 隐藏飞机与航线面板"));
    toggleInfo->setToolTip(QStringLiteral("显示 / 隐藏对象信息面板"));
    toggleAssistant->setToolTip(QStringLiteral("显示 / 隐藏场景助手面板（自然语言操作场景）"));
    viewMenu->addAction(toggleControl);
    viewMenu->addAction(toggleParams);
    viewMenu->addAction(toggleInfo);
    viewMenu->addAction(toggleAssistant);
    viewMenu->addSeparator();
    viewMenu->addAction(m_actDefaultLayout);
}

void MainWindow::createToolBar()
{
    QToolBar* toolBar = addToolBar(QStringLiteral("主工具栏"));
    toolBar->setObjectName(QStringLiteral("mainToolBar"));
    toolBar->setMovable(false);
    toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolBar->setIconSize(QSize(18, 18));

    toolBar->addAction(m_actPlay);
    toolBar->addAction(m_actPause);
    toolBar->addAction(m_actResume);
    toolBar->addAction(m_actReset);
    toolBar->addSeparator();
    toolBar->addAction(m_controlDock->toggleViewAction());
    toolBar->addAction(m_paramsDock->toggleViewAction());
    toolBar->addAction(m_infoDock->toggleViewAction());
    toolBar->addAction(m_assistantDock->toggleViewAction());
}

void MainWindow::onPlay()
{
    m_view->play();
    refreshState();
    refreshInfo();
}

void MainWindow::onPause()
{
    m_view->pause();
    refreshState();
    refreshInfo();
}

void MainWindow::onResume()
{
    m_view->resume();
    refreshState();
    refreshInfo();
}

void MainWindow::onReset()
{
    m_view->reset();
    refreshState();
    refreshInfo();
}

void MainWindow::onTimeScaleChanged(double scale)
{
    m_view->setTimeScale(scale);
    refreshInfo();
}

void MainWindow::onCameraPresetRequested(int preset)
{
    if (!m_view->setCameraPreset(preset))
    {
        // 切换失败（如没有可用飞机跟随）：按钮状态回退到场景实际预设
        m_controlPanel->setCameraPreset(m_view->cameraPreset());
        return;
    }
    m_lastCameraPreset = preset;
    m_controlPanel->setCameraPreset(preset);
    refreshInfo();
}

void MainWindow::onBridgeFailed(const QString& message)
{
    m_paramsPanel->setResourceStatus(message, false);
    if (!m_bridgeFailureShown)
    {
        m_bridgeFailureShown = true;
        QTimer::singleShot(0, this, [this, message]() {
            QMessageBox::warning(this, QStringLiteral("三维场景初始化失败"), message);
        });
    }
}

// ============================================================================
// 多架飞机：选择 / 增删 / 应用配置 / 航迹
// ============================================================================

void MainWindow::refreshAircraftPanel()
{
    if (!m_view->isReady())
    {
        return;
    }
    const QList<int> ids = m_view->aircraftIds();
    const int selected = m_view->selectedAircraft();
    m_paramsPanel->setAircraftList(ids, selected);

    OsgBridgeAircraftStatus status{};
    if (selected > 0 && m_view->aircraftStatus(selected, &status))
    {
        m_paramsPanel->loadAircraft(status);
    }
    else
    {
        m_paramsPanel->clearAircraft();
    }
    updateResourceStatus(m_view->info());
}

void MainWindow::onAircraftSelected(int id)
{
    if (!m_view->setSelectedAircraft(id))
    {
        return;
    }
    OsgBridgeAircraftStatus status{};
    if (m_view->aircraftStatus(id, &status))
    {
        m_paramsPanel->loadAircraft(status);
    }
    m_lastSelectedAircraftId = id;
    m_lastAircraftCount = m_view->aircraftCount();
    m_paramsPanel->showMessage(QString(), false);
    refreshInfo();
}

void MainWindow::onAddAircraft()
{
    QString error;
    const int newId = m_view->addAircraft(&error);
    if (newId <= 0)
    {
        m_paramsPanel->showMessage(QStringLiteral("添加飞机失败：") + error, true);
        return;
    }
    // refreshInfo 会检测到飞机数量与选中编号变化，重新加载列表和参数面板
    refreshInfo();
    m_paramsPanel->showMessage(
        QStringLiteral("已添加 飞机 #%1 并自动选中（默认速度 %2、高度 %3、赤道单航路点起始经度按编号错开）。")
            .arg(newId)
            .arg(OSGB_DEFAULT_SPEED, 0, 'f', 2)
            .arg(OSGB_DEFAULT_ALTITUDE, 0, 'f', 2),
        false);
}

void MainWindow::onRemoveAircraft(int id)
{
    QString error;
    if (!m_view->removeAircraft(id, &error))
    {
        m_paramsPanel->showMessage(QStringLiteral("删除飞机失败：") + error, true);
        return;
    }
    refreshInfo();
    const int selected = m_view->selectedAircraft();
    if (selected > 0)
    {
        m_paramsPanel->showMessage(
            QStringLiteral("已删除 飞机 #%1，当前选中 飞机 #%2。").arg(id).arg(selected), false);
    }
    else
    {
        m_paramsPanel->showMessage(
            QStringLiteral("已删除 飞机 #%1，当前场景已无飞机；可点击「添加飞机」重新添加（编号从 #1 开始复用）。").arg(id),
            false);
    }
}

void MainWindow::onApplyConfig(int id, const OsgBridgeAircraftConfig& config)
{
    QString error;
    if (!m_view->updateAircraft(id, config, &error))
    {
        m_paramsPanel->showMessage(QStringLiteral("参数未应用：") + error, true);
        return;
    }

    OsgBridgeAircraftStatus applied{};
    const bool hasApplied = m_view->aircraftStatus(id, &applied);
    if (hasApplied)
    {
        m_paramsPanel->loadAircraft(applied);
        const QString routeText = (applied.waypointCount <= 1)
                                      ? QStringLiteral("绕纬度圈循环")
                                      : QStringLiteral("%1 个航路点大圆闭环").arg(applied.waypointCount);
        m_paramsPanel->showMessage(
            QStringLiteral("飞机 #%1 参数已生效：速度 %2 单位/秒，巡航高度 %3，%4；航迹%5。")
                .arg(id)
                .arg(applied.speed, 0, 'f', 2)
                .arg(applied.altitude, 0, 'f', 2)
                .arg(routeText)
                .arg(applied.trailVisible ? QStringLiteral("显示") : QStringLiteral("隐藏")),
            false);
    }
    refreshInfo();
}

void MainWindow::onResetConfig(int id)
{
    QString error;
    if (!m_view->resetAircraftDefault(id, &error))
    {
        m_paramsPanel->showMessage(QStringLiteral("恢复默认失败：") + error, true);
        return;
    }

    OsgBridgeAircraftStatus applied{};
    if (m_view->aircraftStatus(id, &applied))
    {
        m_paramsPanel->loadAircraft(applied);
        m_paramsPanel->showMessage(
            QStringLiteral("飞机 #%1 已恢复默认配置：速度 %2，高度 %3，单航路点赤道航线，航迹显示。")
                .arg(id)
                .arg(applied.speed, 0, 'f', 2)
                .arg(applied.altitude, 0, 'f', 2),
            false);
    }
    refreshInfo();
}

void MainWindow::onTrailToggled(int id, bool visible)
{
    m_view->setTrailVisible(id, visible);
    refreshInfo();
}

// ============================================================================
// 定时刷新与资源状态
// ============================================================================

void MainWindow::updateResourceStatus(const OsgBridgeInfo& info)
{
    if (!m_view->isReady())
    {
        return;
    }
    const QString resourceError = QString::fromUtf8(info.resourceError);
    // 「模型是否加载成功」与「当前有没有飞机」是两件事：
    // 前者决定能否添加/编辑飞机与是否提示资源错误；后者决定「飞机跟随」视角按钮是否可用
    const int modelReady = info.aircraftModelLoaded ? 1 : 0;
    const int hasAircraft = (info.aircraftCount > 0) ? 1 : 0;
    if (resourceError == m_lastResourceError && modelReady == m_lastAircraftModelReady &&
        hasAircraft == m_lastHasAircraft)
    {
        return;
    }
    m_lastResourceError = resourceError;
    m_lastAircraftModelReady = modelReady;
    m_lastHasAircraft = hasAircraft;

    const QString warning = resourceError.isEmpty()
                                ? QString()
                                : QStringLiteral("资源加载失败：") + resourceError;
    m_paramsPanel->setResourceStatus(warning, modelReady != 0);
    // 无飞机（删空）或模型未加载时禁用「飞机跟随」视角按钮
    m_controlPanel->setFollowEnabled(modelReady != 0 && hasAircraft != 0);
}

void MainWindow::refreshState()
{
    const int state = m_view->info().state;
    m_lastState = state;

    m_controlPanel->updateState(state);

    // 工具栏 / 菜单的四个动作与按钮保持同一套可用性规则
    m_actPlay->setEnabled(state == OSGB_STATE_IDLE);
    m_actPause->setEnabled(state == OSGB_STATE_RUNNING);
    m_actResume->setEnabled(state == OSGB_STATE_PAUSED);
    m_actReset->setEnabled(true);
}

void MainWindow::refreshInfo()
{
    if (!m_view->isReady())
    {
        return;
    }
    const OsgBridgeInfo info = m_view->info();
    if (info.state != m_lastState)
    {
        refreshState();
    }

    // 飞机数量或当前选中对象发生变化（添加 / 删除 / 桥接初始化）时，重新加载左侧面板
    if (info.aircraftCount != m_lastAircraftCount || info.selectedAircraftId != m_lastSelectedAircraftId)
    {
        m_lastAircraftCount = info.aircraftCount;
        m_lastSelectedAircraftId = info.selectedAircraftId;
        refreshAircraftPanel();
    }

    OsgBridgeAircraftStatus status{};
    const bool hasAircraft = info.selectedAircraftId > 0 &&
                             m_view->aircraftStatus(info.selectedAircraftId, &status);

    // 属性面板当前查看的是天体（太阳 / 地球 / 月球）时，向桥接层查询其参数与当前世界坐标
    OsgBridgeBodyInfo bodyStatus{};
    const int objectKind = m_infoPanel->currentObjectKind();
    const bool hasBody = objectKind >= OSGB_BODY_SUN && objectKind <= OSGB_BODY_MOON &&
                         m_view->bodyInfo(objectKind, &bodyStatus);
    m_infoPanel->updateInfo(info, hasAircraft ? &status : nullptr, m_view->cameraReference(),
                            hasBody ? &bodyStatus : nullptr);
    updateResourceStatus(info);

    // 用户在三维视图里拖动 / 滚轮后预设会变为自由视角，这里同步取消按钮高亮
    if (info.cameraPreset != m_lastCameraPreset)
    {
        m_lastCameraPreset = info.cameraPreset;
        m_controlPanel->setCameraPreset(info.cameraPreset);
    }
}

// ============================================================================
// 场景助手：自然语言 -> 模型函数调用 -> 参数解析 / 工具执行 / 结果反馈
// ============================================================================

void MainWindow::setupSceneAssistant()
{
    m_assistantClient = new SceneAssistantClient(this);

    connect(m_assistantPanel, &SceneAssistantPanel::messageSubmitted, this, &MainWindow::onAssistantMessageSubmitted);
    connect(m_assistantPanel, &SceneAssistantPanel::clearRequested, this, &MainWindow::onAssistantClearRequested);
    connect(m_assistantPanel, &SceneAssistantPanel::settingsRequested, this, &MainWindow::onAssistantSettingsRequested);
    connect(m_assistantClient, &SceneAssistantClient::replyReceived, this, &MainWindow::onAssistantReply);
    connect(m_assistantClient, &SceneAssistantClient::requestFailed, this, &MainWindow::onAssistantFailed);

    if (!m_assistantClient->isConfigured())
    {
        m_assistantPanel->setConfigError(m_assistantClient->configError());
        return;
    }
    m_assistantPanel->setModelReady(m_assistantClient->model());
}

void MainWindow::onAssistantMessageSubmitted(const QString& text)
{
    if (!m_assistantClient)
    {
        return;
    }
    QString reason;
    if (!m_assistantClient->canSend(&reason))
    {
        m_assistantPanel->addError(reason);
        return;
    }
    if (!m_view->isReady())
    {
        m_assistantPanel->addError(QStringLiteral("三维场景尚未就绪，请等待场景加载完成后再试。"));
        return;
    }
    if (m_assistantTurnActive)
    {
        m_assistantPanel->addError(QStringLiteral("上一轮指令仍在执行，请稍候。"));
        return;
    }

    // 跨轮历史只保留纯文本问答（最多 12 条），避免把工具调用记录重复回传、浪费 token
    QJsonObject userMsg;
    userMsg.insert(QStringLiteral("role"), QStringLiteral("user"));
    userMsg.insert(QStringLiteral("content"), text);
    m_assistantHistory.append(userMsg);
    while (m_assistantHistory.size() > 12)
    {
        m_assistantHistory.removeFirst();
    }

    QJsonObject systemMsg;
    systemMsg.insert(QStringLiteral("role"), QStringLiteral("system"));
    systemMsg.insert(QStringLiteral("content"), sceneAssistantSystemPrompt());
    m_assistantWork = QJsonArray{systemMsg};
    for (const QJsonValue& value : m_assistantHistory)
    {
        m_assistantWork.append(value);
    }

    m_assistantTurnActive = true;
    m_assistantToolRounds = 0;
    m_assistantPanel->setBusy(true);
    assistantSendWork();
}

void MainWindow::assistantSendWork()
{
    if (!m_assistantTurnActive || !m_assistantClient)
    {
        return;
    }
    QString reason;
    if (!m_assistantClient->canSend(&reason))
    {
        m_assistantPanel->addError(reason);
        finishAssistantTurn();
        return;
    }
    m_assistantClient->sendChat(m_assistantWork, sceneAssistantToolDefinitions());
}

void MainWindow::onAssistantReply(const QJsonObject& message, const QString& finishReason)
{
    if (!m_assistantTurnActive || !m_assistantClient)
    {
        return;
    }
    // 能正常收到回复说明服务可用：把底部提示恢复为正常状态（之前若有网络/服务异常提示则清除）
    m_assistantPanel->setModelReady(m_assistantClient->model());

    const QJsonArray toolCalls = message.value(QStringLiteral("tool_calls")).toArray();
    if (!toolCalls.isEmpty())
    {
        if (m_assistantToolRounds >= m_assistantClient->maxToolRounds())
        {
            m_assistantPanel->addError(
                QStringLiteral("工具调用轮数已达到上限（%1 轮），已停止本轮操作；请把指令拆开后再试。")
                    .arg(m_assistantClient->maxToolRounds()));
            finishAssistantTurn();
            return;
        }

        // 把带 tool_calls 的 assistant 消息原样回传（去掉 reasoning_content 等不必要字段以省 token）
        QJsonObject assistantMsg;
        assistantMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
        const QJsonValue contentVal = message.value(QStringLiteral("content"));
        if (contentVal.isString() && !contentVal.toString().isEmpty())
        {
            assistantMsg.insert(QStringLiteral("content"), contentVal.toString());
        }
        else
        {
            assistantMsg.insert(QStringLiteral("content"), QJsonValue::Null);
        }
        assistantMsg.insert(QStringLiteral("tool_calls"), toolCalls);
        m_assistantWork.append(assistantMsg);

        bool sceneChanged = false;
        for (const QJsonValue& callValue : toolCalls)
        {
            const QJsonObject callObj = callValue.toObject();
            const QString callId = callObj.value(QStringLiteral("id")).toString();
            const QJsonObject functionObj = callObj.value(QStringLiteral("function")).toObject();
            const QString toolName = functionObj.value(QStringLiteral("name")).toString();
            const QString argumentsText = functionObj.value(QStringLiteral("arguments")).toString();

            // 解析模型生成的参数（arguments 为 JSON 字符串）
            QJsonObject args;
            QString argsError;
            if (!argumentsText.trimmed().isEmpty())
            {
                QJsonParseError parseError{};
                const QJsonDocument argDoc = QJsonDocument::fromJson(argumentsText.toUtf8(), &parseError);
                if (parseError.error != QJsonParseError::NoError || !argDoc.isObject())
                {
                    argsError = QStringLiteral("工具参数不是有效的 JSON 对象：%1").arg(parseError.errorString());
                }
                else
                {
                    args = argDoc.object();
                }
            }

            QJsonObject result;
            if (!argsError.isEmpty())
            {
                result.insert(QStringLiteral("ok"), false);
                result.insert(QStringLiteral("error"), argsError);
            }
            else
            {
                result = executeSceneTool(toolName, args, m_view);
            }

            const bool ok = result.value(QStringLiteral("ok")).toBool(false);
            if (ok && toolName != QStringLiteral("query_scene"))
            {
                sceneChanged = true;
            }

            const QString traceDetail = ok ? result.value(QStringLiteral("summary")).toString()
                                           : result.value(QStringLiteral("error")).toString();
            m_assistantPanel->addToolTrace(QStringLiteral("%1 → %2%3")
                                               .arg(describeSceneToolCall(toolName, args),
                                                    ok ? QString() : QStringLiteral("失败："),
                                                    traceDetail));

            // 把工具的真实执行结果回传给模型，作为最终答复依据
            QJsonObject toolMsg;
            toolMsg.insert(QStringLiteral("role"), QStringLiteral("tool"));
            toolMsg.insert(QStringLiteral("tool_call_id"), callId);
            toolMsg.insert(QStringLiteral("content"),
                           QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)));
            m_assistantWork.append(toolMsg);
        }

        ++m_assistantToolRounds;
        if (sceneChanged)
        {
            syncSceneUiAfterAssistantTool();
        }
        m_assistantPanel->setBusy(true); // 等待模型最终答复期间保持忙碌态
        assistantSendWork();
        return;
    }

    // 最终答复
    QString content;
    const QJsonValue contentVal = message.value(QStringLiteral("content"));
    if (contentVal.isString())
    {
        content = contentVal.toString().trimmed();
    }
    else if (contentVal.isArray())
    {
        const QJsonArray parts = contentVal.toArray();
        QStringList texts;
        for (const QJsonValue& part : parts)
        {
            if (part.isObject())
            {
                const QString partText = part.toObject().value(QStringLiteral("text")).toString();
                if (!partText.isEmpty())
                {
                    texts.append(partText);
                }
            }
        }
        content = texts.join(QString()).trimmed();
    }

    if (content.isEmpty())
    {
        if (finishReason == QStringLiteral("length"))
        {
            m_assistantPanel->addError(QStringLiteral("模型输出达到长度上限，未返回完整答复；请重试，或把指令拆开执行。"));
        }
        else
        {
            m_assistantPanel->addError(QStringLiteral("模型未返回文字答复（finish_reason=%1）。")
                                           .arg(finishReason.isEmpty() ? QStringLiteral("未知") : finishReason));
        }
    }
    else
    {
        m_assistantPanel->addAssistantMessage(content);
        if (finishReason == QStringLiteral("length"))
        {
            m_assistantPanel->addSystemNote(QStringLiteral("回答可能因长度上限被截断。"));
        }
        QJsonObject assistantMsg;
        assistantMsg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
        assistantMsg.insert(QStringLiteral("content"), content);
        m_assistantHistory.append(assistantMsg);
        while (m_assistantHistory.size() > 12)
        {
            m_assistantHistory.removeFirst();
        }
    }
    finishAssistantTurn();
}

void MainWindow::onAssistantFailed(const QString& message, int httpStatus, int errorKind)
{
    Q_UNUSED(httpStatus);
    if (!m_assistantPanel)
    {
        return;
    }
    // 详细原因写入对话区，底部提示条给出简短、可操作的提示
    m_assistantPanel->addError(message);
    switch (errorKind)
    {
    case AssistantErrorQuota:
        m_assistantPanel->setNotice(
            QStringLiteral("额度不足：当前模型无法继续调用。请点击「模型设置」更换模型或 API Key，"
                           "或检查账户余额 / 付费设置"),
            true);
        break;
    case AssistantErrorAuth:
        m_assistantPanel->setNotice(QStringLiteral("鉴权异常：请点击「模型设置」检查 API Key，并确认其与接入地域（api_base_url）匹配"), true);
        break;
    case AssistantErrorNetwork:
        m_assistantPanel->setNotice(QStringLiteral("网络异常：无法连接模型服务或请求超时，请检查网络后重试"), false);
        break;
    case AssistantErrorService:
        m_assistantPanel->setNotice(QStringLiteral("服务异常：模型服务暂时不可用、限流或返回异常，请稍后重试"), false);
        break;
    case AssistantErrorConfig:
        m_assistantPanel->setNotice(QStringLiteral("配置异常：请点击「模型设置」检查模型名，或检查接口地址（api_base_url）"), true);
        break;
    default:
        m_assistantPanel->setNotice(QStringLiteral("请求异常：请查看对话区提示后重试"), false);
        break;
    }
    if (m_assistantTurnActive)
    {
        finishAssistantTurn();
    }
    else
    {
        m_assistantPanel->setBusy(false);
    }
}

void MainWindow::onAssistantClearRequested()
{
    if (m_assistantClient && m_assistantClient->isBusy())
    {
        m_assistantClient->abort();
    }
    m_assistantTurnActive = false;
    m_assistantWork = QJsonArray();
    m_assistantToolRounds = 0;
    m_assistantHistory = QJsonArray();
    m_assistantPanel->setBusy(false);
    m_assistantPanel->clearConversationView();
    if (m_assistantClient && !m_assistantClient->isConfigured())
    {
        m_assistantPanel->setConfigError(m_assistantClient->configError());
    }
}

void MainWindow::onAssistantSettingsRequested()
{
    if (!m_assistantClient)
    {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("模型设置 — 场景助手"));
    dialog.setModal(true);
    dialog.setMinimumWidth(480);

    auto* titleLabel = new QLabel(QStringLiteral("更改模型名称与 API Key（保存后立即生效，无需重启程序）"), &dialog);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setWordWrap(true);

    auto* modelEdit = new QLineEdit(&dialog);
    modelEdit->setObjectName(QStringLiteral("assistantModelEdit"));
    modelEdit->setText(m_assistantClient->model());
    modelEdit->setPlaceholderText(QStringLiteral("例如：qwen4-max"));
    modelEdit->setClearButtonEnabled(true);
    modelEdit->setMinimumHeight(28);

    auto* keyEdit = new QLineEdit(&dialog);
    keyEdit->setObjectName(QStringLiteral("assistantKeyEdit"));
    keyEdit->setEchoMode(QLineEdit::Password);
    keyEdit->setPlaceholderText(QStringLiteral("留空表示不修改当前 API Key"));
    keyEdit->setMinimumHeight(28);
    keyEdit->setToolTip(QStringLiteral("出于安全考虑不显示已保存的明文；只有填写了新 Key 才会覆盖本地密钥文件"));

    auto* showKeyBox = new QCheckBox(QStringLiteral("显示"), &dialog);
    showKeyBox->setObjectName(QStringLiteral("assistantShowKeyBox"));
    connect(showKeyBox, &QCheckBox::toggled, &dialog, [keyEdit](bool checked) {
        keyEdit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
    });

    auto* keyRow = new QHBoxLayout;
    keyRow->setSpacing(6);
    keyRow->addWidget(keyEdit, 1);
    keyRow->addWidget(showKeyBox, 0);

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(QStringLiteral("模型名称："), modelEdit);
    form->addRow(QStringLiteral("API Key："), keyRow);

    auto* infoLabel = new QLabel(&dialog);
    infoLabel->setObjectName(QStringLiteral("assistantSettingsInfo"));
    infoLabel->setWordWrap(true);
    infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoLabel->setStyleSheet(QStringLiteral("QLabel { color:#616161; }"));
    const QString configPath = m_assistantClient->configPath();
    infoLabel->setText(QStringLiteral("当前模型：%1\nAPI Key：已配置（为安全起见不回显明文；只有填写新 Key 才会覆盖）\n配置文件：%2")
                           .arg(m_assistantClient->model().isEmpty() ? QStringLiteral("（未加载）") : m_assistantClient->model(),
                                configPath.isEmpty() ? QStringLiteral("（未找到）") : configPath));

    auto* errorLabel = new QLabel(&dialog);
    errorLabel->setObjectName(QStringLiteral("assistantSettingsError"));
    errorLabel->setWordWrap(true);
    errorLabel->setStyleSheet(QStringLiteral("QLabel { color:#b71c1c; }"));
    errorLabel->setVisible(false);

    auto* hintLabel = new QLabel(QStringLiteral(
        "说明：保存后会更新 config/scene_assistant.json 中的模型名称，并把新 API Key 写入本地密钥文件；"
        "更换模型会清空当前对话上下文，场景状态不受影响。"), &dialog);
    hintLabel->setWordWrap(true);
    hintLabel->setStyleSheet(QStringLiteral("QLabel { color:#757575; }"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    if (QPushButton* okButton = buttons->button(QDialogButtonBox::Ok))
    {
        okButton->setText(QStringLiteral("保存"));
        okButton->setObjectName(QStringLiteral("assistantSettingsSave"));
        okButton->setDefault(true);
    }
    if (QPushButton* cancelButton = buttons->button(QDialogButtonBox::Cancel))
    {
        cancelButton->setText(QStringLiteral("取消"));
    }
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        const QString model = modelEdit->text().trimmed();
        if (model.isEmpty())
        {
            errorLabel->setText(QStringLiteral("模型名称不能为空。"));
            errorLabel->setVisible(true);
            modelEdit->setFocus();
            return;
        }
        if (m_assistantClient->isBusy())
        {
            m_assistantClient->abort();
        }
        QString error;
        if (!m_assistantClient->updateCredentials(model, keyEdit->text(), &error))
        {
            errorLabel->setText(error);
            errorLabel->setVisible(true);
            return;
        }
        dialog.accept();
    });

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);
    layout->addWidget(titleLabel);
    layout->addLayout(form);
    layout->addWidget(infoLabel);
    layout->addWidget(errorLabel);
    layout->addWidget(hintLabel);
    layout->addWidget(buttons);

    modelEdit->selectAll();
    modelEdit->setFocus();

    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    // 配置已成功保存并重新加载：清空对话上下文，避免把旧模型的上下文带给新模型
    m_assistantTurnActive = false;
    m_assistantWork = QJsonArray();
    m_assistantHistory = QJsonArray();
    m_assistantToolRounds = 0;
    m_assistantPanel->setBusy(false);
    m_assistantPanel->clearConfigError();
    m_assistantPanel->setModelReady(m_assistantClient->model());
    const bool keyChanged = !keyEdit->text().trimmed().isEmpty();
    m_assistantPanel->addSystemNote(
        QStringLiteral("设置已更新：模型 %1，API Key %2；已清空对话上下文，场景状态不受影响。")
            .arg(m_assistantClient->model(),
                 keyChanged ? QStringLiteral("已更新") : QStringLiteral("未修改")));
}

void MainWindow::finishAssistantTurn()
{
    m_assistantTurnActive = false;
    m_assistantWork = QJsonArray();
    m_assistantToolRounds = 0;
    if (m_assistantPanel)
    {
        m_assistantPanel->setBusy(false);
    }
    if (m_view && m_view->isReady())
    {
        refreshState();
        refreshInfo();
    }
}

void MainWindow::syncSceneUiAfterAssistantTool()
{
    if (!m_view || !m_view->isReady())
    {
        return;
    }
    refreshState();
    refreshAircraftPanel();
    m_controlPanel->setTimeScale(m_view->timeScale());
    refreshInfo();
}

void MainWindow::applyDefaultLayout()
{
    m_dockManager->removeDockWidget(m_assistantDock);
    m_dockManager->removeDockWidget(m_paramsDock);
    m_dockManager->removeDockWidget(m_controlDock);
    m_dockManager->removeDockWidget(m_infoDock);
    m_assistantDock->toggleView(true);
    m_paramsDock->toggleView(true);
    m_controlDock->toggleView(true);
    m_infoDock->toggleView(true);
    m_paramsArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_paramsDock);
    m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_controlDock);
    m_infoArea = m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_infoDock);
    m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_assistantDock, m_infoArea);
}

void MainWindow::restoreDockLayout()
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    const QByteArray saved = settings.value(kDockLayoutKey).toByteArray();
    if (!saved.isEmpty())
    {
        if (!m_dockManager->restoreState(saved))
        {
            applyDefaultLayout();
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    settings.setValue(kDockLayoutKey, m_dockManager->saveState());

    // 趁主窗口句柄还有效时释放 OSG 的 OpenGL 上下文与子窗口
    m_infoTimer.stop();
    m_view->shutdown();

    QMainWindow::closeEvent(event);
}
