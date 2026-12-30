#include "osgviewwidget.h"

#include <QCoreApplication>
#include <QDir>
#include <QResizeEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <cmath>

namespace
{
    // 物理像素尺寸：Qt 按设备像素比缩放，OSG 窗口/视口需要物理像素
    QSize pixelSizeOf(const QWidget& w)
    {
        const qreal dpr = w.devicePixelRatioF();
        return QSize(qMax(1, qRound(w.width() * dpr)),
                     qMax(1, qRound(w.height() * dpr)));
    }

    QString messageFromBuffer(const char* buf, int rc, const QString& fallback)
    {
        const QString text = QString::fromUtf8(buf);
        if (!text.isEmpty())
        {
            return text;
        }
        return QStringLiteral("%1（错误码 %2）").arg(fallback).arg(rc);
    }
}

OsgViewWidget::OsgViewWidget(QWidget* parent)
    : QWidget(parent)
{
    // 必须有原生窗口句柄，OSG 才能在它内部挂子窗口
    setAttribute(Qt::WA_NativeWindow, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setMinimumSize(320, 200);

    m_frameTimer.setTimerType(Qt::PreciseTimer);
    m_frameTimer.setInterval(16);
    connect(&m_frameTimer, &QTimer::timeout, this, [this]() {
        if (m_bridge)
        {
            osgb_frame(m_bridge);
        }
    });
}

OsgViewWidget::~OsgViewWidget()
{
    shutdown();
}

void OsgViewWidget::shutdown()
{
    m_frameTimer.stop();
    if (m_bridge)
    {
        osgb_destroy(m_bridge);
        m_bridge = nullptr;
    }
}

void OsgViewWidget::ensureBridge()
{
    if (m_bridge)
    {
        return;
    }

    // assets 目录部署在 exe 同级目录下，把 exe 目录作为资源根目录传给桥接 DLL
    const QString baseDir = QDir::cleanPath(QCoreApplication::applicationDirPath());
    const QSize px = pixelSizeOf(*this);

    m_bridge = osgb_create(reinterpret_cast<void*>(winId()), px.width(), px.height(),
                           baseDir.toUtf8().constData());
    if (m_bridge)
    {
        m_initError.clear();
        osgb_set_time_scale(m_bridge, m_timeScale); // 把控件缓存的调速倍率下发到场景
        m_lastPixelSize = px;
        m_frameTimer.start();
        emit bridgeReady();
    }
    else
    {
        m_initError = QStringLiteral("三维场景初始化失败：无法创建 OSG OpenGL 上下文或子窗口，"
                                     "请检查显卡驱动与 OSG 运行时文件是否部署完整。");
        emit bridgeFailed(m_initError);
    }
}

void OsgViewWidget::syncViewport()
{
    if (!m_bridge)
    {
        return;
    }
    const QSize px = pixelSizeOf(*this);
    if (px == m_lastPixelSize)
    {
        return;
    }
    m_lastPixelSize = px;
    osgb_resize(m_bridge, px.width(), px.height());
}

void OsgViewWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    ensureBridge();
    syncViewport();
    if (m_bridge && !m_frameTimer.isActive())
    {
        m_frameTimer.start();
    }
}

void OsgViewWidget::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_frameTimer.stop();
}

void OsgViewWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    // 窗口缩放、面板显隐/停靠导致视口尺寸变化时，同步 OSG 子窗口、相机视口与投影宽高比
    syncViewport();
}

void OsgViewWidget::play()
{
    if (m_bridge)
    {
        osgb_play(m_bridge);
    }
}

void OsgViewWidget::pause()
{
    if (m_bridge)
    {
        osgb_pause(m_bridge);
    }
}

void OsgViewWidget::resume()
{
    if (m_bridge)
    {
        osgb_resume(m_bridge);
    }
}

void OsgViewWidget::reset()
{
    if (m_bridge)
    {
        osgb_reset(m_bridge);
    }
}

void OsgViewWidget::setTimeScale(double scale)
{
    if (!std::isfinite(scale))
    {
        return;
    }
    if (scale < OSGB_TIME_SCALE_MIN) scale = OSGB_TIME_SCALE_MIN;
    if (scale > OSGB_TIME_SCALE_MAX) scale = OSGB_TIME_SCALE_MAX;
    m_timeScale = scale;
    if (m_bridge)
    {
        osgb_set_time_scale(m_bridge, m_timeScale);
    }
}

double OsgViewWidget::timeScale() const
{
    return m_bridge ? osgb_get_time_scale(m_bridge) : m_timeScale;
}

// ============================================================================
// 多架飞机
// ============================================================================

int OsgViewWidget::aircraftCount() const
{
    return m_bridge ? osgb_get_aircraft_count(m_bridge) : 0;
}

QList<int> OsgViewWidget::aircraftIds() const
{
    QList<int> result;
    if (!m_bridge)
    {
        return result;
    }
    int ids[OSGB_MAX_AIRCRAFT] = {0};
    const int count = osgb_get_aircraft_ids(m_bridge, ids, OSGB_MAX_AIRCRAFT);
    for (int i = 0; i < count; ++i)
    {
        result.append(ids[i]);
    }
    return result;
}

int OsgViewWidget::selectedAircraft() const
{
    return m_bridge ? osgb_get_selected_aircraft(m_bridge) : 0;
}

bool OsgViewWidget::setSelectedAircraft(int id)
{
    if (!m_bridge || id <= 0)
    {
        return false;
    }
    return osgb_set_selected_aircraft(m_bridge, id) != 0;
}

int OsgViewWidget::addAircraft(QString* error)
{
    if (error)
    {
        error->clear();
    }
    if (!m_bridge)
    {
        if (error)
        {
            *error = QStringLiteral("三维场景尚未就绪，无法添加飞机。");
        }
        return 0;
    }
    char errorBuf[512] = {0};
    const int id = osgb_add_aircraft(m_bridge, errorBuf, static_cast<int>(sizeof(errorBuf)));
    if (id <= 0 && error)
    {
        *error = messageFromBuffer(errorBuf, id, QStringLiteral("添加飞机失败"));
    }
    return id;
}

bool OsgViewWidget::removeAircraft(int id, QString* error)
{
    if (error)
    {
        error->clear();
    }
    if (!m_bridge)
    {
        if (error)
        {
            *error = QStringLiteral("三维场景尚未就绪，无法删除飞机。");
        }
        return false;
    }
    char errorBuf[512] = {0};
    const int rc = osgb_remove_aircraft(m_bridge, id, errorBuf, static_cast<int>(sizeof(errorBuf)));
    if (rc != 0)
    {
        if (error)
        {
            *error = messageFromBuffer(errorBuf, rc, QStringLiteral("删除飞机失败"));
        }
        return false;
    }
    return true;
}

bool OsgViewWidget::aircraftStatus(int id, OsgBridgeAircraftStatus* out) const
{
    if (!out)
    {
        return false;
    }
    *out = OsgBridgeAircraftStatus{};
    if (!m_bridge || id <= 0)
    {
        return false;
    }
    return osgb_get_aircraft_status(m_bridge, id, out) != 0;
}

bool OsgViewWidget::updateAircraft(int id, const OsgBridgeAircraftConfig& config, QString* error)
{
    if (error)
    {
        error->clear();
    }
    if (!m_bridge)
    {
        if (error)
        {
            *error = QStringLiteral("三维场景尚未就绪，无法修改飞机参数。");
        }
        return false;
    }
    char errorBuf[512] = {0};
    const int rc = osgb_update_aircraft(m_bridge, id, &config, errorBuf, static_cast<int>(sizeof(errorBuf)));
    if (rc != 0)
    {
        if (error)
        {
            *error = messageFromBuffer(errorBuf, rc, QStringLiteral("参数未应用"));
        }
        return false;
    }
    return true;
}

bool OsgViewWidget::resetAircraftDefault(int id, QString* error)
{
    if (error)
    {
        error->clear();
    }
    if (!m_bridge)
    {
        if (error)
        {
            *error = QStringLiteral("三维场景尚未就绪，无法恢复默认参数。");
        }
        return false;
    }
    char errorBuf[512] = {0};
    const int rc = osgb_reset_aircraft_default(m_bridge, id, errorBuf, static_cast<int>(sizeof(errorBuf)));
    if (rc != 0)
    {
        if (error)
        {
            *error = messageFromBuffer(errorBuf, rc, QStringLiteral("恢复默认失败"));
        }
        return false;
    }
    return true;
}

bool OsgViewWidget::setTrailVisible(int id, bool visible)
{
    if (!m_bridge || id <= 0)
    {
        return false;
    }
    return osgb_set_trail_visible(m_bridge, id, visible ? 1 : 0) != 0;
}

bool OsgViewWidget::setCameraPreset(int preset)
{
    if (!m_bridge)
    {
        return false;
    }
    return osgb_set_camera_preset(m_bridge, preset) != 0;
}

int OsgViewWidget::cameraPreset() const
{
    if (!m_bridge)
    {
        return OSGB_CAMERA_FREE;
    }
    return osgb_get_camera_preset(m_bridge);
}

int OsgViewWidget::cameraReference() const
{
    if (!m_bridge)
    {
        return OSGB_CAMERA_REF_AUTO;
    }
    return osgb_get_camera_reference(m_bridge);
}

bool OsgViewWidget::setCameraOrbit(int target, bool track, double distance, double azimuthDeg, double elevationDeg,
                                   int reference, QString* error)
{
    if (!m_bridge)
    {
        if (error)
        {
            *error = QStringLiteral("三维场景尚未就绪，无法设置相机。");
        }
        return false;
    }
    char errorBuf[512] = {0};
    const int rc = osgb_set_camera_orbit_ref(m_bridge, target, track ? 1 : 0, reference, distance,
                                             azimuthDeg, elevationDeg, errorBuf,
                                             static_cast<int>(sizeof(errorBuf)));
    if (rc <= 0)
    {
        if (error)
        {
            *error = messageFromBuffer(errorBuf, rc, QStringLiteral("设置相机失败"));
        }
        return false;
    }
    return true;
}

QString OsgViewWidget::resourceError() const
{
    const OsgBridgeInfo current = info();
    return QString::fromUtf8(current.resourceError);
}

OsgBridgeInfo OsgViewWidget::info() const
{
    OsgBridgeInfo result{};
    if (m_bridge)
    {
        osgb_get_info(m_bridge, &result);
    }
    return result;
}

bool OsgViewWidget::bodyInfo(int body, OsgBridgeBodyInfo* out) const
{
    if (!out)
    {
        return false;
    }
    *out = OsgBridgeBodyInfo{};
    if (!m_bridge)
    {
        return false;
    }
    return osgb_get_body_info(m_bridge, body, out) != 0;
}
