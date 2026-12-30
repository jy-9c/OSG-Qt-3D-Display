#ifndef INFOPANEL_H
#define INFOPANEL_H

#include <QWidget>

#include "osg_bridge.h"

class QComboBox;
class QTableWidget;

// 对象信息 / 状态面板：可在「当前对象」下拉框中选择飞机（当前选中）或太阳 / 地球 / 月球，
// 显示对应对象的参数、运行状态、视角与仿真信息（数据全部来自场景实时状态）
class InfoPanel : public QWidget
{
    Q_OBJECT

public:
    explicit InfoPanel(QWidget* parent = nullptr);

    QSize sizeHint() const override { return QSize(520, 360); }

    // 当前对象选择：OSGB_BODY_SUN / OSGB_BODY_EARTH / OSGB_BODY_MOON 或 ObjectAircraft
    enum CurrentObject
    {
        ObjectAircraft = 3
    };
    int currentObjectKind() const;

    // aircraft 为当前选中飞机的实时状态；没有飞机时传 nullptr
    // cameraReference 为自定义相机的方位参考（OSGB_CAMERA_REF_*，用于显示视线锁定方向）
    // body 为当前选择的天体参数（currentObjectKind() 为天体时使用；场景未就绪传 nullptr）
    void updateInfo(const OsgBridgeInfo& info, const OsgBridgeAircraftStatus* aircraft,
                    int cameraReference = OSGB_CAMERA_REF_AUTO,
                    const OsgBridgeBodyInfo* body = nullptr);

signals:
    // 用户在「当前对象」下拉框中切换了查看对象
    void currentObjectChanged();

private:
    void setValue(int row, const QString& text);
    void setRowLabel(int row, const QString& text);
    void syncObjectCombo(const OsgBridgeInfo& info);
    void updateBodyRows(const OsgBridgeBodyInfo* body, int kind);

    QComboBox* m_objectCombo = nullptr;
    QTableWidget* m_table = nullptr;
    // 首次加载到飞机时默认把「当前对象」设为飞机（与原界面默认行为一致）；之后不再自动切换
    bool m_initialAircraftSelectionPending = true;
};

#endif // INFOPANEL_H
