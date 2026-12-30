#ifndef CONTROLPANEL_H
#define CONTROLPANEL_H

#include <QWidget>

class QPushButton;
class QSlider;
class QLabel;
class QDoubleSpinBox;
class QButtonGroup;

// 控制面板：播放 / 暂停 / 继续 / 复位 四个按钮 + 调速滑杆 + 精确倍率输入框 + 视角预设按钮
class ControlPanel : public QWidget
{
    Q_OBJECT

public:
    explicit ControlPanel(QWidget* parent = nullptr);

    // 根据场景运行状态（OSGB_STATE_*）更新按钮可用性
    void updateState(int state);

    // 当前调速倍率（1.0 = 正常速度）
    double timeScale() const;
    void setTimeScale(double scale);

    // 同步视角预设按钮高亮（传入 OSGB_CAMERA_FREE 或越界值时取消所有按钮的选中态）
    void setCameraPreset(int preset);
    // 动态飞机模型未加载时禁用「飞机跟随」按钮
    void setFollowEnabled(bool enabled);

signals:
    void playRequested();
    void pauseRequested();
    void resumeRequested();
    void resetRequested();
    // 调速变化（滑杆拖动或输入框确认，0.25× ~ 4.00×）
    void timeScaleChanged(double scale);
    // 用户在面板中点击了某个视角预设按钮（OSGB_CAMERA_OVERVIEW ~ FOLLOW_AIRCRAFT）
    void cameraPresetRequested(int preset);

private:
    void onSliderChanged(int value);
    void onSpinChanged(double value);

    QPushButton* m_btnPlay = nullptr;
    QPushButton* m_btnPause = nullptr;
    QPushButton* m_btnResume = nullptr;
    QPushButton* m_btnReset = nullptr;
    QSlider* m_timeScaleSlider = nullptr;
    QDoubleSpinBox* m_timeScaleSpin = nullptr;
    QLabel* m_timeScaleNote = nullptr;
    QButtonGroup* m_presetGroup = nullptr;
};

#endif // CONTROLPANEL_H
