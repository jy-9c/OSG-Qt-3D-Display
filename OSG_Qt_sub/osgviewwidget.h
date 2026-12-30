#ifndef OSGVIEWWIDGET_H
#define OSGVIEWWIDGET_H

#include <QWidget>
#include <QTimer>
#include <QSize>
#include <QString>
#include <QList>

#include "osg_bridge.h"

// OSG 三维视图宿主控件：
// 在自身原生窗口里创建 OSG 子窗口（由 osg_bridge.dll 完成 OpenGL 上下文与渲染），
// 用 60Hz 定时器驱动 osgb_frame，并提供播放/暂停/继续/复位、调速、多架飞机管理、视角预设等控制接口。
class OsgViewWidget : public QWidget
{
    Q_OBJECT

public:
    explicit OsgViewWidget(QWidget* parent = nullptr);
    ~OsgViewWidget() override;

    bool isReady() const { return m_bridge != nullptr; }

    // 场景控制（实际作用于 OSG 场景的仿真时钟与相机；所有飞机统一响应）
    void play();
    void pause();
    void resume();
    void reset();

    // 调速：仿真时间倍率（1.0 = 正常速度），范围 OSGB_TIME_SCALE_MIN ~ OSGB_TIME_SCALE_MAX
    void setTimeScale(double scale);
    double timeScale() const;

    // ---------- 多架飞机（增删 / 选择 / 查询 / 修改） ----------
    int aircraftCount() const;
    // 按编号升序返回当前所有飞机编号
    QList<int> aircraftIds() const;
    int selectedAircraft() const;
    bool setSelectedAircraft(int id);

    // 添加一架飞机：成功返回新编号（>0），并自动选中；失败返回 0 并写入 error
    int addAircraft(QString* error = nullptr);
    // 删除指定飞机（允许删到 0 架）：成功返回 true；失败（如编号不存在）写入 error
    bool removeAircraft(int id, QString* error = nullptr);

    // 查询指定飞机的参数与当前位姿；编号不存在返回 false
    bool aircraftStatus(int id, OsgBridgeAircraftStatus* out) const;
    // 应用配置（速度 / 高度 / 航路点 / 航迹开关）：成功返回 true；失败写入 error
    bool updateAircraft(int id, const OsgBridgeAircraftConfig& config, QString* error = nullptr);
    // 恢复默认配置：成功返回 true；失败写入 error
    bool resetAircraftDefault(int id, QString* error = nullptr);
    // 切换指定飞机航迹（拖尾）显示
    bool setTrailVisible(int id, bool visible);

    // 视角预设（OSGB_CAMERA_*）：切换时平滑过渡并持续跟踪目标；用户操作视图后自动进入自由视角
    bool setCameraPreset(int preset);
    int cameraPreset() const;

    // 通用参数化轨道相机：围绕目标（OSGB_CAMERA_TARGET_*）设置距离 / 方位角 / 俯仰角，track=true 每帧跟随目标；
    // reference（OSGB_CAMERA_REF_*）非 AUTO 时锁定「目标 → 参考天体」视线方向
    bool setCameraOrbit(int target, bool track, double distance, double azimuthDeg, double elevationDeg,
                        int reference = OSGB_CAMERA_REF_AUTO, QString* error = nullptr);
    // 当前自定义相机的方位参考（OSGB_CAMERA_REF_*；非自定义视角返回 AUTO）
    int cameraReference() const;

    // 资源加载失败说明（空表示全部加载成功）
    QString resourceError() const;
    // 桥接初始化失败说明（空表示初始化成功）
    QString initError() const { return m_initError; }

    // 提前释放 OSG 上下文与子窗口（在主窗口关闭时、Windows 销毁窗口句柄之前调用）
    void shutdown();

    // 场景全局信息（来自场景的真实状态）
    OsgBridgeInfo info() const;

    // 查询太阳 / 地球 / 月球（OSGB_BODY_*）的参数与当前世界坐标；场景未就绪或参数无效返回 false
    bool bodyInfo(int body, OsgBridgeBodyInfo* out) const;

signals:
    // 桥接初始化成功（首次显示后）
    void bridgeReady();
    // 桥接初始化失败（OpenGL 上下文/子窗口创建失败）
    void bridgeFailed(const QString& message);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void ensureBridge();
    void syncViewport();

    void* m_bridge = nullptr;      // osgb_create 返回的句柄
    QTimer m_frameTimer;           // 渲染节奏定时器（约 60Hz）
    QSize m_lastPixelSize;         // 上次同步给 OSG 的物理像素尺寸
    double m_timeScale = 1.0;      // 调速倍率（桥接未就绪时先缓存，创建后下发）
    QString m_initError;           // 初始化失败原因
};

#endif // OSGVIEWWIDGET_H
