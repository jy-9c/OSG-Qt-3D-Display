#include "aircraftparamspanel.h"

#include <QCheckBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <cmath>
#include <cstring>

namespace
{
    QString formatNumber(double value)
    {
        return QString::number(value, 'f', 2);
    }

    double normalizeLongitude(double lon)
    {
        lon = std::fmod(lon + 180.0, 360.0);
        if (lon < 0.0)
        {
            lon += 360.0;
        }
        return lon - 180.0;
    }

    // 解析单个输入框：空值 / 非数字 / 非有限值都给出针对该字段的提示
    bool parseField(QLineEdit* edit, const QString& fieldName, double& out, QString& error)
    {
        const QString text = edit->text().trimmed();
        if (text.isEmpty())
        {
            error = QStringLiteral("%1不能为空，请输入有效数值。").arg(fieldName);
            return false;
        }
        bool ok = false;
        const double value = text.toDouble(&ok);
        if (!ok || !std::isfinite(value))
        {
            error = QStringLiteral("%1无效：「%2」不是有效数字，请输入数值（可带小数）。")
                        .arg(fieldName, text);
            return false;
        }
        out = value;
        return true;
    }

    // 解析航路点表格中的单元格（行号从 1 开始显示）
    bool parseCell(QTableWidget* table, int row, int col, const QString& fieldName,
                   double& out, QString& error)
    {
        QTableWidgetItem* item = table->item(row, col);
        const QString text = item ? item->text().trimmed() : QString();
        if (text.isEmpty())
        {
            error = QStringLiteral("第 %1 个航路点%2不能为空，请输入有效数值。")
                        .arg(row + 1).arg(fieldName);
            return false;
        }
        bool ok = false;
        const double value = text.toDouble(&ok);
        if (!ok || !std::isfinite(value))
        {
            error = QStringLiteral("第 %1 个航路点%2无效：「%3」不是有效数字，请输入数值（可带小数）。")
                        .arg(row + 1).arg(fieldName, text);
            return false;
        }
        out = value;
        return true;
    }
}

AircraftParamsPanel::AircraftParamsPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(280);

    // ---------- 资源加载失败提示条（默认隐藏） ----------
    m_warningLabel = new QLabel(this);
    m_warningLabel->setWordWrap(true);
    m_warningLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_warningLabel->setStyleSheet(QStringLiteral(
        "QLabel { color:#8a2a12; background:#fff3e0; border:1px solid #ffb74d; "
        "border-radius:4px; padding:6px; }"));
    m_warningLabel->setVisible(false);

    // ---------- 飞机列表：选择当前操作对象 + 增删 ----------
    auto* listTitle = new QLabel(QStringLiteral("飞机列表（选择对象后修改其参数 / 航线）"), this);
    QFont smallTitleFont = font();
    smallTitleFont.setBold(true);
    listTitle->setFont(smallTitleFont);

    m_aircraftList = new QListWidget(this);
    m_aircraftList->setObjectName(QStringLiteral("aircraftList"));
    m_aircraftList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_aircraftList->setMinimumHeight(64);
    m_aircraftList->setMaximumHeight(68);
    m_aircraftList->setToolTip(QStringLiteral("每架飞机独立保存速度 / 高度 / 航路点 / 航迹；点击切换当前选中对象"));

    m_addAircraftButton = new QPushButton(QStringLiteral("添加飞机"), this);
    m_addAircraftButton->setObjectName(QStringLiteral("addAircraftButton"));
    m_addAircraftButton->setMinimumHeight(26);
    m_addAircraftButton->setToolTip(QStringLiteral("新增一架飞机（默认速度 / 高度与错开的赤道起始经度），自动选中新飞机"));

    m_removeAircraftButton = new QPushButton(QStringLiteral("删除飞机"), this);
    m_removeAircraftButton->setObjectName(QStringLiteral("removeAircraftButton"));
    m_removeAircraftButton->setMinimumHeight(26);
    m_removeAircraftButton->setToolTip(QStringLiteral("删除当前选中的飞机（可全部删除；删空后可点「添加飞机」重新添加，编号可复用）"));

    auto* aircraftButtonRow = new QHBoxLayout;
    aircraftButtonRow->setSpacing(8);
    aircraftButtonRow->addWidget(m_addAircraftButton);
    aircraftButtonRow->addWidget(m_removeAircraftButton);

    // ---------- 巡航参数：速度 / 高度 ----------
    m_speedEdit = new QLineEdit(this);
    m_speedEdit->setObjectName(QStringLiteral("speedEdit"));
    m_speedEdit->setPlaceholderText(QStringLiteral("%1 ~ %2")
                                        .arg(OSGB_SPEED_MIN, 0, 'f', 2)
                                        .arg(OSGB_SPEED_MAX, 0, 'f', 2));
    m_speedEdit->setToolTip(QStringLiteral("当前选中飞机的飞行速度：沿航线方向的线速度，有效范围 %1 ~ %2 场景单位/秒")
                                .arg(OSGB_SPEED_MIN, 0, 'f', 2)
                                .arg(OSGB_SPEED_MAX, 0, 'f', 2));

    m_altitudeEdit = new QLineEdit(this);
    m_altitudeEdit->setObjectName(QStringLiteral("altitudeEdit"));
    m_altitudeEdit->setPlaceholderText(QStringLiteral("%1 ~ %2")
                                           .arg(OSGB_ALTITUDE_MIN, 0, 'f', 2)
                                           .arg(OSGB_ALTITUDE_MAX, 0, 'f', 2));
    m_altitudeEdit->setToolTip(QStringLiteral("当前选中飞机的巡航高度：飞机模型原点高于地表的高度，有效范围 %1 ~ %2 场景单位")
                                   .arg(OSGB_ALTITUDE_MIN, 0, 'f', 2)
                                   .arg(OSGB_ALTITUDE_MAX, 0, 'f', 2));

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(5);
    form->addRow(QStringLiteral("飞行速度（单位/秒）"), m_speedEdit);
    form->addRow(QStringLiteral("巡航高度（场景单位）"), m_altitudeEdit);

    // ---------- 航路点表格 ----------
    auto* waypointTitle = new QLabel(QStringLiteral("航路点（按顺序闭环；1 个 = 绕纬度圈）"), this);
    waypointTitle->setFont(smallTitleFont);

    m_waypointTable = new QTableWidget(0, 2, this);
    m_waypointTable->setObjectName(QStringLiteral("waypointTable"));
    m_waypointTable->setHorizontalHeaderLabels(
        {QStringLiteral("纬度（%1~%2°N）")
             .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MIN))
             .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MAX)),
         QStringLiteral("经度（%1~%2°E）")
             .arg(static_cast<int>(OSGB_WAYPOINT_LON_MIN))
             .arg(static_cast<int>(OSGB_WAYPOINT_LON_MAX))});
    m_waypointTable->verticalHeader()->setVisible(false);
    m_waypointTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_waypointTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_waypointTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_waypointTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_waypointTable->setMinimumHeight(72);
    m_waypointTable->setMaximumHeight(78);
    m_waypointTable->setToolTip(QStringLiteral(
        "双击单元格编辑经纬度（单位：度；纬度北纬为正，经度东经为正）。\n"
        "合法范围：纬度 %1 ~ %2，经度 %3 ~ %4；超出范围应用时会被拒绝并提示。\n"
        "1 个航路点：绕该纬度圈向东循环；2 个及以上：按表格顺序沿大圆飞行，末点回到首点循环。")
                                    .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MIN))
                                    .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MAX))
                                    .arg(static_cast<int>(OSGB_WAYPOINT_LON_MIN))
                                    .arg(static_cast<int>(OSGB_WAYPOINT_LON_MAX)));

    // 经纬度合法范围提示：直接显示在表格下方，不依赖表头宽度或鼠标悬停
    auto* waypointRangeHint = new QLabel(
        QStringLiteral("纬度 %1~%2（北纬为正），经度 %3~%4（东经为正）")
            .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MIN))
            .arg(static_cast<int>(OSGB_WAYPOINT_LAT_MAX))
            .arg(static_cast<int>(OSGB_WAYPOINT_LON_MIN))
            .arg(static_cast<int>(OSGB_WAYPOINT_LON_MAX)),
        this);
    waypointRangeHint->setObjectName(QStringLiteral("waypointRangeHint"));
    waypointRangeHint->setWordWrap(true);
    {
        QFont rangeFont = waypointRangeHint->font();
        rangeFont.setPointSizeF(qMax(8.0, rangeFont.pointSizeF() - 1.0));
        waypointRangeHint->setFont(rangeFont);
    }
    waypointRangeHint->setStyleSheet(QStringLiteral("color:#5f6368;"));

    m_addWaypointButton = new QPushButton(QStringLiteral("添加航路点"), this);
    m_addWaypointButton->setObjectName(QStringLiteral("addWaypointButton"));
    m_addWaypointButton->setMinimumHeight(24);
    m_addWaypointButton->setToolTip(QStringLiteral("在航线末尾添加一个航路点（默认纬度 0，经度比上一个点向东 60°）"));

    m_removeWaypointButton = new QPushButton(QStringLiteral("删除航路点"), this);
    m_removeWaypointButton->setObjectName(QStringLiteral("removeWaypointButton"));
    m_removeWaypointButton->setMinimumHeight(24);
    m_removeWaypointButton->setToolTip(QStringLiteral("删除表格中选中的航路点（至少保留 1 个）"));

    auto* waypointButtonRow = new QHBoxLayout;
    waypointButtonRow->setSpacing(8);
    waypointButtonRow->addWidget(m_addWaypointButton);
    waypointButtonRow->addWidget(m_removeWaypointButton);

    // ---------- 航迹显示开关 ----------
    m_trailCheck = new QCheckBox(QStringLiteral("显示该飞机的航迹（拖尾）"), this);
    m_trailCheck->setObjectName(QStringLiteral("trailCheck"));
    m_trailCheck->setToolTip(QStringLiteral("即时显示 / 隐藏当前选中飞机的航迹；不同飞机的航迹独立控制"));

    // ---------- 应用 / 恢复默认 ----------
    m_applyButton = new QPushButton(QStringLiteral("应用参数"), this);
    m_applyButton->setObjectName(QStringLiteral("applyParamsButton"));
    m_applyButton->setMinimumHeight(28);
    m_applyButton->setToolTip(QStringLiteral("校验并立即把当前选中飞机的速度 / 高度 / 航路点应用到三维场景"));

    m_resetButton = new QPushButton(QStringLiteral("恢复默认"), this);
    m_resetButton->setObjectName(QStringLiteral("resetParamsButton"));
    m_resetButton->setMinimumHeight(28);
    m_resetButton->setToolTip(QStringLiteral("把当前选中飞机恢复为默认速度 / 高度 / 单航路点赤道航线，并显示航迹"));

    auto* buttonRow = new QHBoxLayout;
    buttonRow->setSpacing(8);
    buttonRow->addWidget(m_applyButton);
    buttonRow->addWidget(m_resetButton);

    // ---------- 应用结果 / 错误提示（默认隐藏） ----------
    m_messageLabel = new QLabel(this);
    m_messageLabel->setObjectName(QStringLiteral("paramsMessageLabel"));
    m_messageLabel->setWordWrap(true);
    m_messageLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_messageLabel->setVisible(false);

    auto* hint = new QLabel(this);
    hint->setWordWrap(true);
    QFont hintFont = hint->font();
    hintFont.setPointSizeF(qMax(8.0, hintFont.pointSizeF() - 1.0));
    hint->setFont(hintFont);
    hint->setText(QStringLiteral(
        "• 1 个航路点绕纬度圈循环；≥2 个按顺序沿大圆闭环；改航路点后从新航线首点重新出发。\n"
        "• 改速度/高度保持当前位置；所有飞机共用时钟，统一播放/暂停/复位。"));

    // 面板内容放进滚动区：窗口较矮或底部信息面板较高时也能滚动访问全部按钮
    auto* content = new QWidget(this);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(4);
    layout->addWidget(m_warningLabel);
    layout->addWidget(listTitle);
    layout->addWidget(m_aircraftList);
    layout->addLayout(aircraftButtonRow);
    layout->addLayout(form);
    layout->addWidget(waypointTitle);
    layout->addWidget(m_waypointTable);
    layout->addWidget(waypointRangeHint);
    layout->addLayout(waypointButtonRow);
    layout->addWidget(m_trailCheck);
    layout->addLayout(buttonRow);
    layout->addWidget(m_messageLabel);
    layout->addWidget(hint);
    layout->addStretch(1);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("aircraftPanelScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    connect(m_aircraftList, &QListWidget::currentRowChanged, this, &AircraftParamsPanel::onCurrentRowChanged);
    connect(m_addAircraftButton, &QPushButton::clicked, this, &AircraftParamsPanel::addAircraftRequested);
    connect(m_removeAircraftButton, &QPushButton::clicked, this, [this]() {
        const int id = selectedAircraftId();
        if (id > 0)
        {
            emit removeAircraftRequested(id);
        }
    });
    connect(m_addWaypointButton, &QPushButton::clicked, this, &AircraftParamsPanel::onAddWaypoint);
    connect(m_removeWaypointButton, &QPushButton::clicked, this, &AircraftParamsPanel::onRemoveWaypoint);
    connect(m_applyButton, &QPushButton::clicked, this, &AircraftParamsPanel::onApply);
    connect(m_resetButton, &QPushButton::clicked, this, &AircraftParamsPanel::onReset);
    connect(m_trailCheck, &QCheckBox::toggled, this, &AircraftParamsPanel::onTrailClicked);
    connect(m_speedEdit, &QLineEdit::returnPressed, this, &AircraftParamsPanel::onApply);
    connect(m_altitudeEdit, &QLineEdit::returnPressed, this, &AircraftParamsPanel::onApply);

    // 初始显示默认值，桥接就绪后由 MainWindow 调用 loadAircraft 刷新
    m_speedEdit->setText(formatNumber(OSGB_DEFAULT_SPEED));
    m_altitudeEdit->setText(formatNumber(OSGB_DEFAULT_ALTITUDE));
    updateControlStates();
}

void AircraftParamsPanel::setWaypointRow(int row, double latitude, double longitude)
{
    auto* latItem = new QTableWidgetItem(formatNumber(latitude));
    auto* lonItem = new QTableWidgetItem(formatNumber(longitude));
    latItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    lonItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_waypointTable->setItem(row, 0, latItem);
    m_waypointTable->setItem(row, 1, lonItem);
}

void AircraftParamsPanel::setAircraftList(const QList<int>& ids, int selectedId)
{
    const QSignalBlocker blocker(m_aircraftList);
    m_aircraftList->clear();
    int selectedRow = -1;
    for (int i = 0; i < ids.size(); ++i)
    {
        const int id = ids.at(i);
        auto* item = new QListWidgetItem(QStringLiteral("飞机 #%1").arg(id), m_aircraftList);
        item->setData(Qt::UserRole, id);
        item->setSizeHint(QSize(0, 21));
        if (id == selectedId)
        {
            selectedRow = i;
        }
    }
    if (selectedRow >= 0)
    {
        m_aircraftList->setCurrentRow(selectedRow);
    }
    updateControlStates();
}

int AircraftParamsPanel::selectedAircraftId() const
{
    QListWidgetItem* item = m_aircraftList->currentItem();
    if (!item)
    {
        return 0;
    }
    return item->data(Qt::UserRole).toInt();
}

void AircraftParamsPanel::loadAircraft(const OsgBridgeAircraftStatus& status)
{
    if (status.id <= 0)
    {
        clearAircraft();
        return;
    }

    {
        const QSignalBlocker listBlocker(m_aircraftList);
        if (selectedAircraftId() != status.id)
        {
            for (int row = 0; row < m_aircraftList->count(); ++row)
            {
                QListWidgetItem* item = m_aircraftList->item(row);
                if (item && item->data(Qt::UserRole).toInt() == status.id)
                {
                    m_aircraftList->setCurrentRow(row);
                    break;
                }
            }
        }
    }

    m_speedEdit->setText(formatNumber(status.speed));
    m_altitudeEdit->setText(formatNumber(status.altitude));

    {
        const QSignalBlocker tableBlocker(m_waypointTable);
        const int count = qBound(0, status.waypointCount, OSGB_MAX_WAYPOINTS);
        m_waypointTable->setRowCount(count);
        for (int row = 0; row < count; ++row)
        {
            m_waypointTable->setRowHeight(row, 24);
            setWaypointRow(row, status.waypoints[row].latitude, status.waypoints[row].longitude);
        }
    }

    {
        const QSignalBlocker checkBlocker(m_trailCheck);
        m_trailCheck->setChecked(status.trailVisible != 0);
    }

    updateControlStates();
}

void AircraftParamsPanel::clearAircraft()
{
    {
        const QSignalBlocker listBlocker(m_aircraftList);
        m_aircraftList->clear();
    }
    m_speedEdit->clear();
    m_altitudeEdit->clear();
    {
        const QSignalBlocker tableBlocker(m_waypointTable);
        m_waypointTable->setRowCount(0);
    }
    {
        const QSignalBlocker checkBlocker(m_trailCheck);
        m_trailCheck->setChecked(false);
    }
    updateControlStates();
}

void AircraftParamsPanel::setResourceStatus(const QString& warningText, bool aircraftReady)
{
    if (!warningText.isEmpty())
    {
        QString text = warningText;
        if (!aircraftReady)
        {
            text += QStringLiteral("\n动态飞机模型未能加载，飞机演示与参数修改不可用；场景其余部分仍可正常观察。");
        }
        m_warningLabel->setText(text);
        m_warningLabel->setVisible(true);
    }
    else if (!aircraftReady)
    {
        m_warningLabel->setText(QStringLiteral(
            "当前没有可用飞机（动态飞机模型未加载成功），飞机演示与参数修改不可用；场景其余部分仍可正常观察。"));
        m_warningLabel->setVisible(true);
    }
    else
    {
        m_warningLabel->clear();
        m_warningLabel->setVisible(false);
    }

    m_resourceReady = aircraftReady;
    updateControlStates();
}

void AircraftParamsPanel::showMessage(const QString& text, bool error)
{
    if (text.isEmpty())
    {
        m_messageLabel->clear();
        m_messageLabel->setVisible(false);
        return;
    }
    m_messageLabel->setText(text);
    m_messageLabel->setStyleSheet(error
        ? QStringLiteral("QLabel { color:#b00020; background:#fdecea; border:1px solid #f3b8b5; "
                         "border-radius:4px; padding:6px; }")
        : QStringLiteral("QLabel { color:#1b5e20; background:#e8f5e9; border:1px solid #a5d6a7; "
                         "border-radius:4px; padding:6px; }"));
    m_messageLabel->setVisible(true);
}

void AircraftParamsPanel::updateControlStates()
{
    const bool hasSelection = m_aircraftList->count() > 0 && selectedAircraftId() > 0;
    const bool canEdit = m_resourceReady && hasSelection;

    m_aircraftList->setEnabled(m_resourceReady);
    m_addAircraftButton->setEnabled(m_resourceReady);
    // 允许删除最后一架（删空后可再添加；编号可复用）
    m_removeAircraftButton->setEnabled(canEdit);

    m_speedEdit->setEnabled(canEdit);
    m_altitudeEdit->setEnabled(canEdit);
    m_waypointTable->setEnabled(canEdit);
    m_addWaypointButton->setEnabled(canEdit && m_waypointTable->rowCount() < OSGB_MAX_WAYPOINTS);
    m_removeWaypointButton->setEnabled(canEdit && m_waypointTable->rowCount() > 1);
    m_trailCheck->setEnabled(canEdit);
    m_applyButton->setEnabled(canEdit);
    m_resetButton->setEnabled(canEdit);
}

void AircraftParamsPanel::onCurrentRowChanged(int row)
{
    updateControlStates();
    if (row >= 0 && m_aircraftList->currentItem())
    {
        emit aircraftSelected(m_aircraftList->currentItem()->data(Qt::UserRole).toInt());
    }
}

void AircraftParamsPanel::onAddWaypoint()
{
    if (m_waypointTable->rowCount() >= OSGB_MAX_WAYPOINTS)
    {
        showMessage(QStringLiteral("航路点数量已达上限（%1 个），无法继续添加。").arg(OSGB_MAX_WAYPOINTS), true);
        return;
    }

    // 默认纬度 0，经度在上一个航路点基础上向东 60°（无有效上一点时取 0°）
    double lat = 0.0;
    double lon = 0.0;
    const int rows = m_waypointTable->rowCount();
    if (rows > 0 && m_waypointTable->item(rows - 1, 1))
    {
        bool ok = false;
        const double lastLon = m_waypointTable->item(rows - 1, 1)->text().trimmed().toDouble(&ok);
        if (ok && std::isfinite(lastLon))
        {
            lon = normalizeLongitude(lastLon + 60.0);
        }
    }

    const int row = m_waypointTable->rowCount();
    m_waypointTable->insertRow(row);
    m_waypointTable->setRowHeight(row, 24);
    setWaypointRow(row, lat, lon);
    m_waypointTable->setCurrentCell(row, 0);
    m_waypointTable->editItem(m_waypointTable->item(row, 0));
    showMessage(QString(), false);
    updateControlStates();
}

void AircraftParamsPanel::onRemoveWaypoint()
{
    const int rows = m_waypointTable->rowCount();
    if (rows <= 1)
    {
        showMessage(QStringLiteral("航线至少需要保留 1 个航路点，无法删除最后一个。"), true);
        return;
    }
    int row = m_waypointTable->currentRow();
    if (row < 0 || row >= rows)
    {
        row = rows - 1;
    }
    m_waypointTable->removeRow(row);
    showMessage(QString(), false);
    updateControlStates();
}

void AircraftParamsPanel::onTrailClicked(bool checked)
{
    const int id = selectedAircraftId();
    if (id > 0)
    {
        emit trailToggled(id, checked);
    }
}

void AircraftParamsPanel::onApply()
{
    const int id = selectedAircraftId();
    if (id <= 0)
    {
        showMessage(QStringLiteral("请先在飞机列表中选择一架飞机。"), true);
        return;
    }

    double speed = 0.0;
    double altitude = 0.0;
    QString error;
    if (!parseField(m_speedEdit, QStringLiteral("飞行速度"), speed, error) ||
        !parseField(m_altitudeEdit, QStringLiteral("巡航高度"), altitude, error))
    {
        showMessage(QStringLiteral("参数未应用：") + error, true);
        return;
    }

    const int rows = m_waypointTable->rowCount();
    if (rows < 1)
    {
        showMessage(QStringLiteral("参数未应用：航线至少需要 1 个航路点，请点击「添加航路点」。"), true);
        return;
    }
    if (rows > OSGB_MAX_WAYPOINTS)
    {
        showMessage(QStringLiteral("参数未应用：航路点数量不能超过 %1 个。").arg(OSGB_MAX_WAYPOINTS), true);
        return;
    }

    OsgBridgeAircraftConfig cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.speed = speed;
    cfg.altitude = altitude;
    cfg.trailVisible = m_trailCheck->isChecked() ? 1 : 0;
    cfg.waypointCount = rows;
    for (int row = 0; row < rows; ++row)
    {
        double lat = 0.0;
        double lon = 0.0;
        if (!parseCell(m_waypointTable, row, 0, QStringLiteral("纬度"), lat, error) ||
            !parseCell(m_waypointTable, row, 1, QStringLiteral("经度"), lon, error))
        {
            showMessage(QStringLiteral("参数未应用：") + error, true);
            return;
        }
        cfg.waypoints[row].latitude = lat;
        cfg.waypoints[row].longitude = lon;
    }

    emit applyRequested(id, cfg);
}

void AircraftParamsPanel::onReset()
{
    const int id = selectedAircraftId();
    if (id <= 0)
    {
        showMessage(QStringLiteral("请先在飞机列表中选择一架飞机。"), true);
        return;
    }
    showMessage(QString(), false);
    emit resetRequested(id);
}
