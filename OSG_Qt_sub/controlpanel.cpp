#include "controlpanel.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QVBoxLayout>

#include "osg_bridge.h"

ControlPanel::ControlPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(220);

    m_btnPlay = new QPushButton(style()->standardIcon(QStyle::SP_MediaPlay), QStringLiteral("播放"), this);
    m_btnPause = new QPushButton(style()->standardIcon(QStyle::SP_MediaPause), QStringLiteral("暂停"), this);
    m_btnResume = new QPushButton(style()->standardIcon(QStyle::SP_MediaSeekForward), QStringLiteral("继续"), this);
    m_btnReset = new QPushButton(style()->standardIcon(QStyle::SP_BrowserReload), QStringLiteral("复位"), this);

    m_btnPlay->setToolTip(QStringLiteral("播放：仿真时间从 0 秒开始推进（未开始时可用）"));
    m_btnPause->setToolTip(QStringLiteral("暂停：冻结仿真时间，视角仍可拖动观察（运行中可用）"));
    m_btnResume->setToolTip(QStringLiteral("继续：从暂停时刻接着播放（暂停后可用）"));
    m_btnReset->setToolTip(QStringLiteral("复位：仿真时间归零，并把三维视角恢复到「日地月整体」初始预设"));

    const QList<QPushButton*> buttons = {m_btnPlay, m_btnPause, m_btnResume, m_btnReset};
    for (QPushButton* btn : buttons)
    {
        btn->setMinimumHeight(34);
        btn->setIconSize(QSize(18, 18));
    }

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    grid->addWidget(m_btnPlay, 0, 0);
    grid->addWidget(m_btnPause, 0, 1);
    grid->addWidget(m_btnResume, 1, 0);
    grid->addWidget(m_btnReset, 1, 1);

    connect(m_btnPlay, &QPushButton::clicked, this, &ControlPanel::playRequested);
    connect(m_btnPause, &QPushButton::clicked, this, &ControlPanel::pauseRequested);
    connect(m_btnResume, &QPushButton::clicked, this, &ControlPanel::resumeRequested);
    connect(m_btnReset, &QPushButton::clicked, this, &ControlPanel::resetRequested);

    QFont titleFont = font();
    titleFont.setBold(true);

    // ---------- 调速：仿真时间倍率 ----------
    auto* speedTitle = new QLabel(QStringLiteral("调速（仿真时间倍率）"), this);
    speedTitle->setFont(titleFont);

    m_timeScaleSlider = new QSlider(Qt::Horizontal, this);
    m_timeScaleSlider->setRange(static_cast<int>(OSGB_TIME_SCALE_MIN * 100.0 + 0.5),
                                static_cast<int>(OSGB_TIME_SCALE_MAX * 100.0 + 0.5));
    m_timeScaleSlider->setSingleStep(25);
    m_timeScaleSlider->setPageStep(50);
    m_timeScaleSlider->setTickPosition(QSlider::TicksBelow);
    m_timeScaleSlider->setTickInterval(25);
    m_timeScaleSlider->setValue(100);
    m_timeScaleSlider->setToolTip(QStringLiteral(
        "拖动调节仿真时间流速：0.25× 慢放 ~ 4.00× 快放，1.00× 为正常速度；播放 / 暂停时均可即时调整。"
        "需要精确倍率时可直接在右侧输入框填写并按回车"));

    // 右侧精确倍率输入框：与滑杆双向同步，支持两位小数；回车或失去焦点后生效。
    // 输入框自身放宽校验范围（0 ~ 999.99），提交时在 onSpinChanged 中夹到 0.25× ~ 4.00×，
    // 避免输入超出有效范围的数字时被 QDoubleSpinBox 校验器直接吞掉第一个字符。
    m_timeScaleSpin = new QDoubleSpinBox(this);
    m_timeScaleSpin->setObjectName(QStringLiteral("timeScaleSpin"));
    m_timeScaleSpin->setRange(0.0, 999.99);
    m_timeScaleSpin->setDecimals(2);
    m_timeScaleSpin->setSingleStep(0.05);
    m_timeScaleSpin->setSuffix(QStringLiteral("×"));
    m_timeScaleSpin->setKeyboardTracking(false);
    m_timeScaleSpin->setValue(1.0);
    m_timeScaleSpin->setMinimumWidth(82);
    m_timeScaleSpin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_timeScaleSpin->setToolTip(QStringLiteral(
        "输入精确倍率（0.25× ~ 4.00×，两位小数），按回车或移开焦点生效；超出范围会自动限制到边界"));

    auto* speedRow = new QHBoxLayout;
    speedRow->setSpacing(8);
    speedRow->addWidget(m_timeScaleSlider, 1);
    speedRow->addWidget(m_timeScaleSpin, 0);

    // 滑杆下方文字与右侧输入框同步，实时显示当前倍率（如 1.00×）
    m_timeScaleNote = new QLabel(this);
    m_timeScaleNote->setObjectName(QStringLiteral("timeScaleNote"));
    m_timeScaleNote->setWordWrap(true);

    connect(m_timeScaleSlider, &QSlider::valueChanged, this, &ControlPanel::onSliderChanged);
    connect(m_timeScaleSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            &ControlPanel::onSpinChanged);

    // ---------- 视角预设：按钮切换（相机 → 观察目标） ----------
    auto* presetTitle = new QLabel(QStringLiteral("视角预设（相机 → 观察目标）"), this);
    presetTitle->setFont(titleFont);

    struct PresetDef
    {
        int id;
        const char* text;
        const char* tip;
    };
    const PresetDef presetDefs[] = {
        {OSGB_CAMERA_OVERVIEW, "日地月整体",
         "相机：太阳斜上方俯视（距原点约 61 单位）\n目标：太阳（世界原点）\n"
         "同屏观察太阳、地球公转轨道、地球与月球；约 0.85 秒平滑过渡"},
        {OSGB_CAMERA_EARTH_MOON, "地月系统",
         "相机：地球向阳侧偏上方（距地心约 11.6 单位）\n目标：地球中心\n"
         "完整观察地球、月球轨道与月球，随地球公转持续跟踪"},
        {OSGB_CAMERA_EARTH_CLOSE, "地球近景",
         "相机：地球向阳侧近距俯视（距地心约 3.6 单位）\n目标：地球中心\n"
         "近距离观察地球，相机始终跟着地球并朝向受光面"},
        {OSGB_CAMERA_FOLLOW_AIRCRAFT, "飞机跟随",
         "相机：当前选中飞机后上方偏右（距飞机约 1.55 单位）\n目标：当前选中飞机位置\n"
         "上方向对齐飞机当地天顶，随飞机沿航线飞行持续跟随；切换选中飞机会自动改跟新目标；无可用飞机时不可用"}};

    m_presetGroup = new QButtonGroup(this);
    m_presetGroup->setExclusive(true);
    auto* presetGrid = new QGridLayout;
    presetGrid->setHorizontalSpacing(8);
    presetGrid->setVerticalSpacing(6);
    for (int i = 0; i < 4; ++i)
    {
        const PresetDef& def = presetDefs[i];
        auto* btn = new QPushButton(QString::fromUtf8(def.text), this);
        btn->setObjectName(QStringLiteral("cameraPresetButton%1").arg(def.id));
        btn->setCheckable(true);
        btn->setMinimumHeight(30);
        btn->setToolTip(QString::fromUtf8(def.tip));
        m_presetGroup->addButton(btn, def.id);
        presetGrid->addWidget(btn, i / 2, i % 2);
    }
    connect(m_presetGroup, &QButtonGroup::idClicked, this, &ControlPanel::cameraPresetRequested);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 5, 8, 5);
    layout->setSpacing(4);
    layout->addLayout(grid);
    layout->addWidget(speedTitle);
    layout->addLayout(speedRow);
    layout->addWidget(m_timeScaleNote);
    layout->addWidget(presetTitle);
    layout->addLayout(presetGrid);
    layout->addStretch(1);

    onSliderChanged(m_timeScaleSlider->value());
    updateState(0);
    setCameraPreset(OSGB_CAMERA_OVERVIEW);
}

void ControlPanel::onSliderChanged(int value)
{
    const double scale = static_cast<double>(value) / 100.0;
    const QString text = QStringLiteral("%1×").arg(scale, 0, 'f', 2);
    m_timeScaleNote->setText(text);
    {
        // 同步右侧输入框，不回发 valueChanged（滑杆是本次变化的来源）
        const QSignalBlocker blocker(m_timeScaleSpin);
        m_timeScaleSpin->setValue(scale);
    }
    emit timeScaleChanged(scale);
}

void ControlPanel::onSpinChanged(double value)
{
    // 输入框校验范围比有效倍率宽，这里统一夹到 [0.25, 4.00]
    double clamped = value;
    if (clamped < OSGB_TIME_SCALE_MIN)
    {
        clamped = OSGB_TIME_SCALE_MIN;
    }
    if (clamped > OSGB_TIME_SCALE_MAX)
    {
        clamped = OSGB_TIME_SCALE_MAX;
    }
    // 把滑杆对齐到相同倍率（滑杆分辨率 0.01，与两位小数一致）
    int sliderValue = static_cast<int>(clamped * 100.0 + 0.5);
    if (sliderValue < m_timeScaleSlider->minimum())
    {
        sliderValue = m_timeScaleSlider->minimum();
    }
    if (sliderValue > m_timeScaleSlider->maximum())
    {
        sliderValue = m_timeScaleSlider->maximum();
    }
    if (m_timeScaleSlider->value() != sliderValue)
    {
        m_timeScaleSlider->setValue(sliderValue); // 触发 onSliderChanged：统一刷新显示（含输入框回写）并发出信号
        return;
    }

    // 滑杆已处于该倍率（含输入越界被夹回边界的情况）：回写输入框并刷新文字，照常发出信号
    const double scale = static_cast<double>(sliderValue) / 100.0;
    m_timeScaleNote->setText(QStringLiteral("%1×").arg(scale, 0, 'f', 2));
    {
        const QSignalBlocker blocker(m_timeScaleSpin);
        m_timeScaleSpin->setValue(scale);
    }
    emit timeScaleChanged(scale);
}

double ControlPanel::timeScale() const
{
    return static_cast<double>(m_timeScaleSlider->value()) / 100.0;
}

void ControlPanel::setTimeScale(double scale)
{
    if (scale < OSGB_TIME_SCALE_MIN) scale = OSGB_TIME_SCALE_MIN;
    if (scale > OSGB_TIME_SCALE_MAX) scale = OSGB_TIME_SCALE_MAX;
    const int value = static_cast<int>(scale * 100.0 + 0.5);
    {
        const QSignalBlocker blocker(m_timeScaleSlider);
        m_timeScaleSlider->setValue(value);
    }
    {
        const QSignalBlocker blocker(m_timeScaleSpin);
        m_timeScaleSpin->setValue(static_cast<double>(value) / 100.0);
    }
    const double snapped = static_cast<double>(value) / 100.0;
    m_timeScaleNote->setText(QStringLiteral("%1×").arg(snapped, 0, 'f', 2));
}

void ControlPanel::setCameraPreset(int preset)
{
    if (preset >= OSGB_CAMERA_OVERVIEW && preset <= OSGB_CAMERA_FOLLOW_AIRCRAFT)
    {
        if (QAbstractButton* btn = m_presetGroup->button(preset))
        {
            if (btn->isEnabled())
            {
                btn->setChecked(true);
            }
        }
        return;
    }

    // 非预设视角（自由视角 / 自定义轨道相机）：取消所有按钮的选中态（互斥组需临时关闭 exclusivity 才能全部取消）
    const bool wasExclusive = m_presetGroup->exclusive();
    m_presetGroup->setExclusive(false);
    const QList<QAbstractButton*> presetButtons = m_presetGroup->buttons();
    for (QAbstractButton* btn : presetButtons)
    {
        btn->setChecked(false);
    }
    m_presetGroup->setExclusive(wasExclusive);
}

void ControlPanel::setFollowEnabled(bool enabled)
{
    if (QAbstractButton* btn = m_presetGroup->button(OSGB_CAMERA_FOLLOW_AIRCRAFT))
    {
        btn->setEnabled(enabled);
        if (!enabled && btn->isChecked())
        {
            setCameraPreset(OSGB_CAMERA_FREE);
        }
    }
}

void ControlPanel::updateState(int state)
{
    const bool idle = (state == OSGB_STATE_IDLE);
    const bool running = (state == OSGB_STATE_RUNNING);
    const bool paused = (state == OSGB_STATE_PAUSED);

    // 每个按钮只在语义有效的状态下可用，避免误操作
    m_btnPlay->setEnabled(idle);
    m_btnPause->setEnabled(running);
    m_btnResume->setEnabled(paused);
    m_btnReset->setEnabled(true);
}
