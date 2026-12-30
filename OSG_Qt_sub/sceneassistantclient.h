#ifndef SCENEASSISTANTCLIENT_H
#define SCENEASSISTANTCLIENT_H

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

// 请求失败分类：用于界面给出「额度不足 / 网络异常 / 服务异常」等针对性提示
enum AssistantErrorKind
{
    AssistantErrorNone = 0,
    AssistantErrorQuota,    // 额度不足 / 欠费 / 免费额度用完
    AssistantErrorAuth,     // API Key 无效或与接入地域不匹配
    AssistantErrorNetwork,  // 无法连接、超时
    AssistantErrorService,  // 服务端 5xx、限流、响应无法解析
    AssistantErrorConfig,   // 接口地址或模型名错误
    AssistantErrorOther     // 其他 4xx 请求错误
};

// 场景助手模型 API 客户端（OpenAI 兼容 /chat/completions，非流式，支持函数调用）：
//   - 从 config/scene_assistant.json 读取接入地址、模型名、API Key 位置、超时与工具轮数等；
//   - 单次只发一个请求（异步），返回 assistant 消息与 finish_reason；
//   - 不做本地 token 计数 / 剩余额度显示（模型接口返回的用量不含思考过程消耗的 token），
//     而是在服务端返回额度不足、鉴权失败、网络或服务异常时给出分类提示。
class SceneAssistantClient : public QObject
{
    Q_OBJECT

public:
    explicit SceneAssistantClient(QObject* parent = nullptr);
    ~SceneAssistantClient() override;

    bool isConfigured() const { return m_configError.isEmpty(); }
    QString configError() const { return m_configError; }
    QString configPath() const { return m_configPath; }
    QString model() const { return m_model; }
    QString apiBaseUrl() const { return m_apiBaseUrl; }
    QString endpoint() const { return m_endpoint; }
    int maxToolRounds() const { return m_maxToolRounds; }
    int timeoutSeconds() const { return m_timeoutMs / 1000; }
    bool isBusy() const { return m_reply != nullptr; }

    // 是否允许发送：未配置或正在等待上一条回复时返回 false，并在 reason 中写入提示
    bool canSend(QString* reason = nullptr) const;

    // 发送一轮 chat/completions 请求（messages 为完整消息数组，tools 为函数定义数组）
    void sendChat(const QJsonArray& messages, const QJsonArray& tools);
    void abort();

    // 重新读取配置文件（界面修改模型名 / API Key 后立即生效）
    bool reloadConfig(QString* error = nullptr);
    // 更新模型名称与 API Key 并写入配置文件 / 密钥文件，然后重新加载：
    //   apiKey 为空表示保持当前 API Key 不变；两者均立即生效，无需重启程序。
    bool updateCredentials(const QString& model, const QString& apiKey, QString* error = nullptr);
    QString keyFilePath() const { return m_keyFilePath; }

signals:
    void replyReceived(const QJsonObject& message, const QString& finishReason);
    // errorKind 为 AssistantErrorKind 值
    void requestFailed(const QString& message, int httpStatus, int errorKind);
    void busyChanged(bool busy);

private slots:
    void onReplyFinished();

private:
    bool loadConfig(QString* error);
    static QString resolvePathIn(const QString& baseDir, const QString& value);
    static QString expandEnv(const QString& text);
    static QString cleanKeyText(QString text);

    QNetworkAccessManager* m_network = nullptr;
    QNetworkReply* m_reply = nullptr;

    QString m_configPath;
    QString m_configDir;
    QString m_keyFilePath;
    QString m_configError;
    QString m_apiBaseUrl;
    QString m_endpoint;
    QString m_model;
    QString m_apiKey;
    int m_maxToolRounds = 5;
    int m_timeoutMs = 60000;
    bool m_enableThinking = false;
};

#endif // SCENEASSISTANTCLIENT_H
