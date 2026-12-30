#ifndef AIRCRAFTPARAMSPANEL_H
#define AIRCRAFTPARAMSPANEL_H

#include <QWidget>
#include <QMetaType>
#include <QList>

#include "osg_bridge.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QListWidget;
class QTableWidget;
class QCheckBox;

Q_DECLARE_METATYPE(OsgBridgeAircraftConfig)

// 飞机与航线面板（左侧停靠）：
//   - 飞机列表：选择当前操作对象，支持添加 / 删除飞机；
//   - 巡航参数：修改当前选中飞机的速度、高度；
//   - 航路点表格：增删 / 编辑航路点定义航线（1 个 = 绕纬度圈，2 个及以上 = 大圆折线闭环）；
//   - 航迹开关：控制当前选中飞机的航迹（拖尾）显示；
//   - 校验失败 / 资源加载失败时在面板内给出明确提示。
class AircraftParamsPanel : public QWidget
{
    Q_OBJECT

public:
    explicit AircraftParamsPanel(QWidget* parent = nullptr);

    QSize sizeHint() const override { return QSize(340, 560); }

    // 重建飞机列表并选中指定编号（不触发 aircraftSelected）
    void setAircraftList(const QList<int>& ids, int selectedId);
    // 把一辆飞机的参数与航路点填入界面（不触发修改）
    void loadAircraft(const OsgBridgeAircraftStatus& status);
    // 清空当前显示（没有飞机时）
    void clearAircraft();
    // 显示资源加载失败等警示（warningText 为完整提示，空则隐藏）；aircraftReady 决定飞机操作是否可用
    void setResourceStatus(const QString& warningText, bool aircraftReady);
    // 在面板内显示应用结果（error=true 为红色错误提示，否则绿色成功提示）
    void showMessage(const QString& text, bool error);

    int selectedAircraftId() const;

signals:
    void aircraftSelected(int id);
    void addAircraftRequested();
    void removeAircraftRequested(int id);
    void applyRequested(int id, const OsgBridgeAircraftConfig& config);
    void resetRequested(int id);
    void trailToggled(int id, bool visible);

private:
    void onCurrentRowChanged(int row);
    void onAddWaypoint();
    void onRemoveWaypoint();
    void onApply();
    void onReset();
    void onTrailClicked(bool checked);
    void updateControlStates();
    void setWaypointRow(int row, double latitude, double longitude);

    QLabel* m_warningLabel = nullptr;
    QLabel* m_messageLabel = nullptr;

    QListWidget* m_aircraftList = nullptr;
    QPushButton* m_addAircraftButton = nullptr;
    QPushButton* m_removeAircraftButton = nullptr;

    QLineEdit* m_speedEdit = nullptr;
    QLineEdit* m_altitudeEdit = nullptr;

    QTableWidget* m_waypointTable = nullptr;
    QPushButton* m_addWaypointButton = nullptr;
    QPushButton* m_removeWaypointButton = nullptr;

    QCheckBox* m_trailCheck = nullptr;
    QPushButton* m_applyButton = nullptr;
    QPushButton* m_resetButton = nullptr;

    bool m_resourceReady = false;
};

#endif // AIRCRAFTPARAMSPANEL_H
