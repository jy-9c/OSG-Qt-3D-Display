#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QString>
#include <QJsonArray>
#include <QJsonObject>

#include "DockManager.h"
#include "DockWidget.h"
#include "osg_bridge.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class OsgViewWidget;
class ControlPanel;
class InfoPanel;
class AircraftParamsPanel;
class SceneAssistantPanel;
class SceneAssistantClient;
class QAction;
namespace ads { class CDockAreaWidget; }

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void createDocks();
    void createActions();
    void createMenus();
    void createToolBar();
    void applyDefaultLayout();
    void restoreDockLayout();

    void onPlay();
    void onPause();
    void onResume();
    void onReset();
    void onTimeScaleChanged(double scale);
    void onCameraPresetRequested(int preset);
    void onBridgeFailed(const QString& message);

    // 多机：选择、增删、修改参数/航线、航迹、默认配置
    void onAircraftSelected(int id);
    void onAddAircraft();
    void onRemoveAircraft(int id);
    void onApplyConfig(int id, const OsgBridgeAircraftConfig& config);
    void onResetConfig(int id);
    void onTrailToggled(int id, bool visible);

    // 场景助手：自然语言 -> 模型函数调用 -> 真实场景操作 / 查询
    void setupSceneAssistant();
    void onAssistantMessageSubmitted(const QString& text);
    void onAssistantReply(const QJsonObject& message, const QString& finishReason);
    void onAssistantFailed(const QString& message, int httpStatus, int errorKind);
    void onAssistantClearRequested();
    void onAssistantSettingsRequested();
    void assistantSendWork();
    void finishAssistantTurn();
    void syncSceneUiAfterAssistantTool();

    void refreshInfo();
    void refreshState();
    void refreshAircraftPanel();
    void updateResourceStatus(const OsgBridgeInfo& info);

    Ui::MainWindow* ui = nullptr;
    ads::CDockManager* m_dockManager = nullptr;

    OsgViewWidget* m_view = nullptr;
    ControlPanel* m_controlPanel = nullptr;
    InfoPanel* m_infoPanel = nullptr;
    AircraftParamsPanel* m_paramsPanel = nullptr;
    SceneAssistantPanel* m_assistantPanel = nullptr;
    SceneAssistantClient* m_assistantClient = nullptr;

    ads::CDockWidget* m_viewDock = nullptr;
    ads::CDockWidget* m_controlDock = nullptr;
    ads::CDockWidget* m_infoDock = nullptr;
    ads::CDockWidget* m_paramsDock = nullptr;
    ads::CDockWidget* m_assistantDock = nullptr;
    ads::CDockAreaWidget* m_paramsArea = nullptr;
    ads::CDockAreaWidget* m_infoArea = nullptr;

    QAction* m_actPlay = nullptr;
    QAction* m_actPause = nullptr;
    QAction* m_actResume = nullptr;
    QAction* m_actReset = nullptr;
    QAction* m_actDefaultLayout = nullptr;

    QTimer m_infoTimer;
    int m_lastState = OSGB_STATE_IDLE;
    QString m_lastResourceError;
    int m_lastAircraftModelReady = -1;   // 飞机模型是否加载成功（1/0）
    int m_lastHasAircraft = -1;          // 当前场景是否有飞机（1/0，用于禁用/启用「飞机跟随」）
    int m_lastCameraPreset = -2;
    int m_lastAircraftCount = -1;
    int m_lastSelectedAircraftId = -1;
    bool m_bridgeFailureShown = false;

    // 场景助手对话状态：history 只保留纯文本问答（节省 token），work 是当前一轮含工具调用的完整消息
    QJsonArray m_assistantHistory;
    QJsonArray m_assistantWork;
    bool m_assistantTurnActive = false;
    int m_assistantToolRounds = 0;
};

#endif // MAINWINDOW_H
