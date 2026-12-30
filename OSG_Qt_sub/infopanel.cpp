#include "infopanel.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace
{
    enum InfoRow
    {
        RowObjectName = 0,
        RowState,
        RowCameraPreset,
        RowSimTime,
        RowAircraftCount,
        RowLatitude,
        RowLongitude,
        RowHeading,
        RowAltitude,
        RowSpeed,
        RowPeriod,
        RowWaypoints,
        RowCount
    };

    // 飞机模式（默认）的行标签
    const QStringList& aircraftRowLabels()
    {
        static const QStringList labels = {
            QStringLiteral("对象类型"),
            QStringLiteral("运行状态"),
            QStringLiteral("当前视角"),
            QStringLiteral("仿真时间 / 倍率"),
            QStringLiteral("飞机数量"),
            QStringLiteral("当前位置（纬度）"),
            QStringLiteral("当前位置（经度）"),
            QStringLiteral("航向"),
            QStringLiteral("巡航高度"),
            QStringLiteral("飞行速度"),
            QStringLiteral("航线周期"),
            QStringLiteral("航路点")
        };
        return labels;
    }

    // 天体模式（太阳 / 地球 / 月球）的行标签
    const QStringList& bodyRowLabels()
    {
        static const QStringList labels = {
            QStringLiteral("对象类型"),
            QStringLiteral("运行状态"),
            QStringLiteral("当前视角"),
            QStringLiteral("仿真时间 / 倍率"),
            QStringLiteral("距太阳中心距离"),
            QStringLiteral("半径"),
            QStringLiteral("公转轨道半径"),
            QStringLiteral("公转周期（演示）"),
            QStringLiteral("自转周期（演示）"),
            QStringLiteral("自转轴倾角"),
            QStringLiteral("当前公转相位"),
            QStringLiteral("世界坐标（X, Y, Z）")
        };
        return labels;
    }

    QString bodyName(int id, bool withCenterSuffix)
    {
        switch (id)
        {
        case OSGB_CAMERA_REF_SUN:
            return withCenterSuffix ? QStringLiteral("太阳") : QStringLiteral("太阳");
        case OSGB_CAMERA_REF_EARTH:
            return withCenterSuffix ? QStringLiteral("地球中心") : QStringLiteral("地球");
        case OSGB_CAMERA_REF_MOON:
            return withCenterSuffix ? QStringLiteral("月球中心") : QStringLiteral("月球");
        default:
            return QStringLiteral("未知");
        }
    }
}

InfoPanel::InfoPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumHeight(120);

    // 当前对象选择：初始只有太阳 / 地球 / 月球；有飞机时由 syncObjectCombo 把「飞机 #N（当前选中）」
    // 插到首位（首次默认选中飞机），无飞机（含删空）时不出现飞机项
    m_objectCombo = new QComboBox(this);
    m_objectCombo->setObjectName(QStringLiteral("infoObjectCombo"));
    m_objectCombo->addItem(QStringLiteral("太阳"), OSGB_BODY_SUN);
    m_objectCombo->addItem(QStringLiteral("地球"), OSGB_BODY_EARTH);
    m_objectCombo->addItem(QStringLiteral("月球"), OSGB_BODY_MOON);
    m_objectCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_objectCombo->setMinimumHeight(28);
    m_objectCombo->setToolTip(QStringLiteral("选择要查看参数的对象：当前选中的飞机（没有飞机时不显示该项），或太阳 / 地球 / 月球（仅切换查看对象，不影响场景运行）"));
    connect(m_objectCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { emit currentObjectChanged(); });

    auto* objectRow = new QHBoxLayout;
    objectRow->setContentsMargins(0, 0, 0, 0);
    objectRow->setSpacing(6);
    objectRow->addWidget(new QLabel(QStringLiteral("当前对象："), this));
    objectRow->addWidget(m_objectCombo);
    objectRow->addStretch(1);

    m_table = new QTableWidget(RowCount, 2, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("信息项"), QStringLiteral("当前值")});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->setColumnWidth(0, 130);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);

    // 行高按当前字体计算（不同系统字体 / DPI 下自动调整），并据此保证表格完整显示全部行；
    // 默认 QHeaderView 的最小行高由字体撑大（约 23），这里放宽到 18 让 12 行能在底部面板高度内完整显示
    m_table->horizontalHeader()->setFixedHeight(24);
    m_table->verticalHeader()->setMinimumSectionSize(18);
    const int rowHeight = std::max(20, m_table->fontMetrics().height() + 2);
    const QStringList& names = aircraftRowLabels();
    for (int row = 0; row < RowCount; ++row)
    {
        auto* nameItem = new QTableWidgetItem(names.at(row));
        QFont f = nameItem->font();
        f.setBold(true);
        nameItem->setFont(f);
        m_table->setItem(row, 0, nameItem);
        m_table->setItem(row, 1, new QTableWidgetItem(QStringLiteral("-")));
        m_table->setRowHeight(row, rowHeight);
    }
    m_table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_table->setMinimumHeight(RowCount * rowHeight + 24 + 2 * m_table->frameWidth() + 2);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);
    layout->addLayout(objectRow);
    layout->addWidget(m_table);

    // 面板最小高度 = 下拉行 + 下拉与表格间距 + 表格最小高度 + 上下边距，避免底部行被压住
    setMinimumHeight(28 + 4 + m_table->minimumHeight() + 8);
}

int InfoPanel::currentObjectKind() const
{
    return m_objectCombo->currentData().toInt();
}

void InfoPanel::setValue(int row, const QString& text)
{
    if (QTableWidgetItem* item = m_table->item(row, 1))
    {
        if (item->text() != text)
        {
            item->setText(text);
        }
    }
}

void InfoPanel::setRowLabel(int row, const QString& text)
{
    if (QTableWidgetItem* item = m_table->item(row, 0))
    {
        if (item->text() != text)
        {
            item->setText(text);
        }
    }
}

void InfoPanel::updateBodyRows(const OsgBridgeBodyInfo* body, int kind)
{
    if (!body || body->body != kind)
    {
        for (int row = RowAircraftCount; row < RowCount; ++row)
        {
            setValue(row, QStringLiteral("-"));
        }
        return;
    }

    // 距太阳中心距离：地球恒为 18（圆轨道），月球随公转在约 14.6 ~ 21.4 之间变化
    setValue(RowAircraftCount, QStringLiteral("%1（场景单位）").arg(body->distanceToSun, 0, 'f', 2));
    setValue(RowLatitude, QStringLiteral("%1（场景单位）").arg(body->radius, 0, 'f', 2));

    if (kind == OSGB_BODY_SUN)
    {
        setValue(RowLongitude, QStringLiteral("—（位于世界原点）"));
        setValue(RowHeading, QStringLiteral("—（场景中心天体）"));
        setValue(RowAltitude, QStringLiteral("—（演示中不旋转）"));
        setValue(RowSpeed, QStringLiteral("—（未设置）"));
        setValue(RowPeriod, QStringLiteral("—"));
    }
    else
    {
        setValue(RowLongitude,
                 kind == OSGB_BODY_EARTH
                     ? QStringLiteral("%1（绕太阳）").arg(body->orbitRadius, 0, 'f', 2)
                     : QStringLiteral("%1（绕地球）").arg(body->orbitRadius, 0, 'f', 2));
        setValue(RowHeading, QStringLiteral("%1 s（演示时间压缩）").arg(body->revolutionPeriod, 0, 'f', 2));
        setValue(RowAltitude,
                 kind == OSGB_BODY_MOON
                     ? QStringLiteral("%1 s（潮汐锁定，与公转同步）").arg(body->rotationPeriod, 0, 'f', 2)
                     : QStringLiteral("%1 s（演示时间压缩）").arg(body->rotationPeriod, 0, 'f', 2));
        setValue(RowSpeed, body->axialTiltDeg > 0.0
                               ? QStringLiteral("%1°").arg(body->axialTiltDeg, 0, 'f', 2)
                               : QStringLiteral("—（未倾斜）"));
        setValue(RowPeriod, QStringLiteral("%1°（0° = 起始位置）").arg(body->orbitPhaseDeg, 0, 'f', 1));
    }

    setValue(RowWaypoints, QStringLiteral("(%1, %2, %3)")
                               .arg(body->worldX, 0, 'f', 2)
                               .arg(body->worldY, 0, 'f', 2)
                               .arg(body->worldZ, 0, 'f', 2));
}

void InfoPanel::syncObjectCombo(const OsgBridgeInfo& info)
{
    const bool hasAircraft = info.aircraftCount > 0 && info.selectedAircraftId > 0;
    const int aircraftIndex = m_objectCombo->findData(ObjectAircraft);
    bool switchedToSun = false;
    {
        const QSignalBlocker blocker(m_objectCombo);
        if (hasAircraft)
        {
            const QString text = QStringLiteral("飞机 #%1（当前选中）").arg(info.selectedAircraftId);
            if (aircraftIndex < 0)
            {
                m_objectCombo->insertItem(0, text, ObjectAircraft);
                // 首次加载到飞机：默认选中当前飞机（与原界面默认查看飞机的行为一致）
                if (m_initialAircraftSelectionPending)
                {
                    m_objectCombo->setCurrentIndex(0);
                }
            }
            else if (m_objectCombo->itemText(aircraftIndex) != text)
            {
                m_objectCombo->setItemText(aircraftIndex, text);
            }
            m_initialAircraftSelectionPending = false;
        }
        else if (aircraftIndex >= 0)
        {
            // 无飞机时移除「飞机 #N（当前选中）」项；若正在查看飞机则自动切到太阳
            const bool viewingAircraft = m_objectCombo->currentIndex() == aircraftIndex;
            m_objectCombo->removeItem(aircraftIndex);
            if (viewingAircraft || m_objectCombo->currentIndex() < 0)
            {
                const int sunIndex = m_objectCombo->findData(OSGB_BODY_SUN);
                m_objectCombo->setCurrentIndex(sunIndex >= 0 ? sunIndex : 0);
                switchedToSun = true;
            }
            m_initialAircraftSelectionPending = false;
        }
    }
    if (switchedToSun)
    {
        // 通知主窗口立即按新对象（太阳）刷新一次，避免这一帧短暂显示「-」
        QTimer::singleShot(0, this, [this]() { emit currentObjectChanged(); });
    }
}

void InfoPanel::updateInfo(const OsgBridgeInfo& info, const OsgBridgeAircraftStatus* aircraft,
                           int cameraReference, const OsgBridgeBodyInfo* body)
{
    // 更新「当前对象」下拉框：有飞机时显示「飞机 #N（当前选中）」，无飞机时不出现飞机项
    syncObjectCombo(info);

    const int kind = currentObjectKind();
    const bool bodySelected = kind >= OSGB_BODY_SUN && kind <= OSGB_BODY_MOON;
    const QStringList& labels = bodySelected ? bodyRowLabels() : aircraftRowLabels();
    for (int row = 0; row < RowCount; ++row)
    {
        setRowLabel(row, labels.at(row));
    }

    // 对象类型
    if (bodySelected)
    {
        switch (kind)
        {
        case OSGB_BODY_SUN:
            setValue(RowObjectName, QStringLiteral("恒星（太阳）"));
            break;
        case OSGB_BODY_EARTH:
            setValue(RowObjectName, QStringLiteral("行星（地球）"));
            break;
        default:
            setValue(RowObjectName, QStringLiteral("天然卫星（月球）"));
            break;
        }
    }
    else
    {
        setValue(RowObjectName, aircraft
                                    ? QStringLiteral("飞机 #%1（DynamicAircraft）").arg(aircraft->id)
                                    : QStringLiteral("无（没有可用飞机）"));
    }

    // 运行状态（所有对象共用同一仿真时钟）
    QString stateText;
    switch (info.state)
    {
    case OSGB_STATE_RUNNING:
        stateText = QStringLiteral("运行中（所有飞机同步）");
        break;
    case OSGB_STATE_PAUSED:
        stateText = QStringLiteral("已暂停（所有飞机冻结）");
        break;
    default:
        stateText = QStringLiteral("就绪（未开始）");
        break;
    }
    setValue(RowState, stateText);

    // 当前视角预设及其观察目标（相机→目标对应关系）
    QString presetText;
    switch (info.cameraPreset)
    {
    case OSGB_CAMERA_OVERVIEW:
        presetText = QStringLiteral("日地月整体（目标：太阳 / 世界原点）");
        break;
    case OSGB_CAMERA_EARTH_MOON:
        presetText = QStringLiteral("地月系统（目标：地球中心）");
        break;
    case OSGB_CAMERA_EARTH_CLOSE:
        presetText = QStringLiteral("地球近景（目标：地球中心，向阳侧）");
        break;
    case OSGB_CAMERA_FOLLOW_AIRCRAFT:
        presetText = aircraft
                         ? QStringLiteral("飞机跟随（目标：当前选中 飞机 #%1）").arg(aircraft->id)
                         : QStringLiteral("飞机跟随（目标：当前选中飞机）");
        break;
    case OSGB_CAMERA_CUSTOM:
    {
        QString targetText;
        switch (info.cameraTarget)
        {
        case OSGB_CAMERA_TARGET_SUN:
            targetText = QStringLiteral("太阳");
            break;
        case OSGB_CAMERA_TARGET_EARTH:
            targetText = QStringLiteral("地球中心");
            break;
        case OSGB_CAMERA_TARGET_MOON:
            targetText = QStringLiteral("月球中心");
            break;
        case OSGB_CAMERA_TARGET_AIRCRAFT:
            targetText = aircraft ? QStringLiteral("当前选中 飞机 #%1").arg(aircraft->id)
                                  : QStringLiteral("当前选中飞机");
            break;
        default:
            targetText = QStringLiteral("未知目标");
            break;
        }
        QString lockText;
        if (cameraReference >= OSGB_CAMERA_REF_SUN && cameraReference <= OSGB_CAMERA_REF_MOON)
        {
            int targetBody = -1;
            if (info.cameraTarget == OSGB_CAMERA_TARGET_SUN)
            {
                targetBody = OSGB_CAMERA_REF_SUN;
            }
            else if (info.cameraTarget == OSGB_CAMERA_TARGET_EARTH)
            {
                targetBody = OSGB_CAMERA_REF_EARTH;
            }
            else if (info.cameraTarget == OSGB_CAMERA_TARGET_MOON)
            {
                targetBody = OSGB_CAMERA_REF_MOON;
            }
            const QString targetName = targetBody >= 0 ? bodyName(targetBody, false) : targetText;
            lockText = QStringLiteral("，视线锁定 %1→%2").arg(targetName, bodyName(cameraReference, false));
        }
        const QString trackText = info.cameraTrack != 0 ? QStringLiteral("跟随") : QStringLiteral("固定机位");
        presetText = QStringLiteral("自定义视角（目标：%1，%2%3，距离 %4，方位角 %5°，俯仰角 %6°）")
                         .arg(targetText, trackText, lockText)
                         .arg(info.cameraDistance, 0, 'f', 2)
                         .arg(info.cameraAzimuthDeg, 0, 'f', 1)
                         .arg(info.cameraElevationDeg, 0, 'f', 1);
        break;
    }
    default:
        presetText = QStringLiteral("自由视角（鼠标拖动 / 滚轮）");
        break;
    }
    setValue(RowCameraPreset, presetText);

    // 仿真时间与调速倍率（合并为一行，节省纵向空间）
    setValue(RowSimTime, QStringLiteral("%1 s ｜ %2×%3")
                             .arg(info.simTime, 0, 'f', 2)
                             .arg(info.timeScale, 0, 'f', 2)
                             .arg(std::fabs(info.timeScale - 1.0) < 1e-6
                                      ? QStringLiteral("（正常速度）")
                                      : (info.timeScale < 1.0 ? QStringLiteral("（慢放）")
                                                              : QStringLiteral("（快放）"))));

    // 天体模式：显示太阳 / 地球 / 月球的参数与实时坐标
    if (bodySelected)
    {
        updateBodyRows(body, kind);
        return;
    }

    // 飞机模式：飞机数量与当前选中对象
    if (info.aircraftCount > 0 && info.selectedAircraftId > 0)
    {
        setValue(RowAircraftCount, QStringLiteral("%1 架（当前选中 飞机 #%2，上限 %3 架）")
                                       .arg(info.aircraftCount)
                                       .arg(info.selectedAircraftId)
                                       .arg(OSGB_MAX_AIRCRAFT));
    }
    else
    {
        setValue(RowAircraftCount, QStringLiteral("%1 架").arg(info.aircraftCount));
    }

    if (!aircraft)
    {
        setValue(RowLatitude, QStringLiteral("-"));
        setValue(RowLongitude, QStringLiteral("-"));
        setValue(RowHeading, QStringLiteral("-"));
        setValue(RowAltitude, QStringLiteral("-"));
        setValue(RowSpeed, QStringLiteral("-"));
        setValue(RowPeriod, QStringLiteral("-"));
        setValue(RowWaypoints, QStringLiteral("-"));
        return;
    }

    // 当前位置
    setValue(RowLatitude,
             QStringLiteral("%1° %2")
                 .arg(std::fabs(aircraft->latitude), 0, 'f', 2)
                 .arg(aircraft->latitude >= 0.0 ? QStringLiteral("N（北纬）") : QStringLiteral("S（南纬）")));
    setValue(RowLongitude,
             QStringLiteral("%1° %2")
                 .arg(std::fabs(aircraft->longitude), 0, 'f', 2)
                 .arg(aircraft->longitude >= 0.0 ? QStringLiteral("E（东经）") : QStringLiteral("W（西经）")));

    // 航向（正北 0°，顺时针）
    setValue(RowHeading, QStringLiteral("%1°（正北 = 0°，顺时针）").arg(aircraft->heading, 0, 'f', 1));

    // 当前选中飞机的参数
    setValue(RowAltitude, QStringLiteral("%1（场景单位，高于地表）").arg(aircraft->altitude, 0, 'f', 2));
    setValue(RowSpeed, QStringLiteral("%1（场景单位/秒）").arg(aircraft->speed, 0, 'f', 2));
    setValue(RowPeriod, QStringLiteral("%1 s").arg(aircraft->period, 0, 'f', 2));
    setValue(RowWaypoints,
             QStringLiteral("%1 个（%2）")
                 .arg(aircraft->waypointCount)
                 .arg(aircraft->waypointCount <= 1 ? QStringLiteral("绕纬度圈循环")
                                                   : QStringLiteral("大圆折线闭环")));
}
