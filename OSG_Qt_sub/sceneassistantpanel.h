#ifndef SCENEASSISTANTPANEL_H
#define SCENEASSISTANTPANEL_H

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;

// 场景助手面板（停靠面板）：
//   - 对话区：显示用户消息、助手回复、工具执行轨迹与错误提示；
//   - 输入区：输入自然语言指令并发送（回车或点「发送」）；
//   - 底部：服务提示条（模型就绪；额度不足、网络或服务异常时给出针对性提示）。
//     不显示剩余额度：模型接口返回的用量不含思考过程消耗的 token，本地无法准确核算剩余额度。
class SceneAssistantPanel : public QWidget
{
    Q_OBJECT

public:
    explicit SceneAssistantPanel(QWidget* parent = nullptr);

    QSize sizeHint() const override { return QSize(380, 320); }

    void addUserMessage(const QString& text);
    void addAssistantMessage(const QString& text);
    void addToolTrace(const QString& text);
    void addError(const QString& text);
    void addSystemNote(const QString& text);
    void clearConversationView();

    void setBusy(bool busy);
    // 请求成功后恢复为正常状态：显示当前模型，就绪
    void setModelReady(const QString& model);
    // 异常提示：severe=true 为红色（额度不足 / 鉴权或配置异常），false 为橙色（网络或服务异常）
    void setNotice(const QString& text, bool severe);
    void setConfigError(const QString& error);
    // 配置已通过「模型设置」修复后恢复可输入状态
    void clearConfigError();

signals:
    void messageSubmitted(const QString& text);
    void clearRequested();
    // 点击「模型设置」按钮：由主窗口弹出模型名称与 API Key 输入对话框
    void settingsRequested();

private:
    void sendCurrentInput();
    void appendHtml(const QString& html);
    static QString toHtml(const QString& text);

    QTextBrowser* m_chatView = nullptr;
    QLineEdit* m_input = nullptr;
    QPushButton* m_sendButton = nullptr;
    QPushButton* m_clearButton = nullptr;
    QPushButton* m_settingsButton = nullptr;
    QLabel* m_noticeLabel = nullptr;
    QLabel* m_hintLabel = nullptr;
    QLabel* m_statusLabel = nullptr;

    bool m_busy = false;
    bool m_configError = false;
};

#endif // SCENEASSISTANTPANEL_H
