#include "sceneassistantclient.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

namespace
{
    const char* const kDefaultConfigRelativePath = "config/scene_assistant.json";

    QString envValue(const char* name)
    {
        return qEnvironmentVariable(name).trimmed();
    }

    // 判断服务端错误码 / 错误文本是否属于「额度不足 / 欠费」类
    bool looksLikeQuotaError(const QString& lowerCode, const QString& lowerDetail)
    {
        static const char* const quotaKeywords[] = {
            "quota", "insufficient_quota", "allocationquota", "allocation quota", "free_tier", "freetier",
            "arrearage", "billing", "payment", "余额", "欠费", "额度", "费用不足", "免费额度"
        };
        const QString combined = lowerCode + QLatin1Char(' ') + lowerDetail;
        for (const char* keyword : quotaKeywords)
        {
            if (combined.contains(QString::fromUtf8(keyword)))
            {
                return true;
            }
        }
        return false;
    }
}

SceneAssistantClient::SceneAssistantClient(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
    QString error;
    if (!loadConfig(&error))
    {
        m_configError = error;
    }
}

SceneAssistantClient::~SceneAssistantClient()
{
    abort();
}

QString SceneAssistantClient::expandEnv(const QString& text)
{
    // 支持 ${VAR} 形式的环境变量占位符；未定义的环境变量保持原样
    QString out;
    out.reserve(text.size());
    int i = 0;
    while (i < text.size())
    {
        if (text.at(i) == QLatin1Char('$') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('{'))
        {
            const int end = text.indexOf(QLatin1Char('}'), i + 2);
            if (end > 0)
            {
                const QString name = text.mid(i + 2, end - (i + 2));
                const QString value = envValue(name.toUtf8().constData());
                out += value.isEmpty() ? text.mid(i, end - i + 1) : value;
                i = end + 1;
                continue;
            }
        }
        out += text.at(i);
        ++i;
    }
    return out;
}

QString SceneAssistantClient::resolvePathIn(const QString& baseDir, const QString& value)
{
    const QString expanded = expandEnv(value);
    if (expanded.isEmpty())
    {
        return QString();
    }
    if (QDir::isAbsolutePath(expanded))
    {
        return QDir::cleanPath(expanded);
    }
    return QDir::cleanPath(baseDir + QLatin1Char('/') + expanded);
}

QString SceneAssistantClient::cleanKeyText(QString text)
{
    // 去掉 BOM 与首尾空白 / 换行，密钥内容本身不写入日志
    if (text.startsWith(QChar(0xFEFF)))
    {
        text.remove(0, 1);
    }
    while (!text.isEmpty() && (text.endsWith(QLatin1Char('\n')) || text.endsWith(QLatin1Char('\r')) ||
                               text.endsWith(QLatin1Char(' ')) || text.endsWith(QLatin1Char('\t'))))
    {
        text.chop(1);
    }
    while (!text.isEmpty() && (text.startsWith(QLatin1Char('\n')) || text.startsWith(QLatin1Char('\r')) ||
                               text.startsWith(QLatin1Char(' ')) || text.startsWith(QLatin1Char('\t'))))
    {
        text.remove(0, 1);
    }
    return text;
}

bool SceneAssistantClient::loadConfig(QString* error)
{
    // 配置位置：环境变量 SCENE_ASSISTANT_CONFIG 优先，否则用 exe 同级 config/scene_assistant.json
    QString path = envValue("SCENE_ASSISTANT_CONFIG");
    if (path.isEmpty())
    {
        path = QDir(QCoreApplication::applicationDirPath()).filePath(QString::fromUtf8(kDefaultConfigRelativePath));
    }
    const QString configPath = QDir::cleanPath(path);
    const QString configDir = QFileInfo(configPath).absolutePath();
    // 先记录配置路径：即使加载失败，错误对话框与后续修复也能定位到该文件
    m_configPath = configPath;
    m_configDir = configDir;

    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (error)
        {
            *error = QStringLiteral("找不到场景助手配置文件：%1（应位于程序目录的 config 子目录下，"
                                    "或通过环境变量 SCENE_ASSISTANT_CONFIG 指定）").arg(configPath);
        }
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (error)
        {
            *error = QStringLiteral("场景助手配置文件不是有效的 JSON：%1").arg(configPath);
        }
        return false;
    }
    const QJsonObject obj = doc.object();

    QString apiBaseUrl = obj.value(QStringLiteral("api_base_url")).toString().trimmed();
    const QString model = obj.value(QStringLiteral("model")).toString().trimmed();
    if (apiBaseUrl.isEmpty() || model.isEmpty())
    {
        if (error)
        {
            *error = QStringLiteral("场景助手配置缺少 api_base_url 或 model：%1").arg(configPath);
        }
        return false;
    }
    while (apiBaseUrl.endsWith(QLatin1Char('/')))
    {
        apiBaseUrl.chop(1);
    }
    const QString endpoint = apiBaseUrl.endsWith(QStringLiteral("/chat/completions"))
                                 ? apiBaseUrl
                                 : apiBaseUrl + QStringLiteral("/chat/completions");

    int maxToolRounds = obj.value(QStringLiteral("max_tool_rounds")).toInt(5);
    maxToolRounds = qBound(1, maxToolRounds, 10);
    int timeoutMs = obj.value(QStringLiteral("request_timeout_ms")).toInt(60000);
    timeoutMs = qBound(5000, timeoutMs, 180000);
    const bool enableThinking = obj.value(QStringLiteral("enable_thinking")).toBool(false);

    // API Key：优先环境变量（api_key_env 指定的变量），其次密钥文件（api_key_file，相对配置文件目录）
    const QString keyEnvName = obj.value(QStringLiteral("api_key_env")).toString().trimmed();
    QString apiKey;
    if (!keyEnvName.isEmpty())
    {
        apiKey = envValue(keyEnvName.toUtf8().constData());
    }
    const QString keyFileValue = obj.value(QStringLiteral("api_key_file")).toString().trimmed();
    const QString keyFilePath = keyFileValue.isEmpty()
                                    ? QDir::cleanPath(configDir + QStringLiteral("/scene_assistant_key.txt"))
                                    : resolvePathIn(configDir, keyFileValue);
    if (apiKey.isEmpty())
    {
        QFile keyFile(keyFilePath);
        if (!keyFile.open(QIODevice::ReadOnly))
        {
            if (error)
            {
                *error = QStringLiteral("无法读取 API Key 文件：%1（请点击「模型设置」输入 API Key，"
                                        "或检查 api_key_file 配置 / 环境变量 %2）")
                             .arg(keyFilePath, keyEnvName.isEmpty() ? QStringLiteral("DASHSCOPE_API_KEY") : keyEnvName);
            }
            return false;
        }
        apiKey = cleanKeyText(QString::fromUtf8(keyFile.readAll()));
    }
    if (apiKey.isEmpty())
    {
        if (error)
        {
            *error = QStringLiteral("场景助手的 API Key 为空（配置文件：%1）。请点击「模型设置」输入 API Key。").arg(configPath);
        }
        return false;
    }

    // 全部解析成功后再一次性写入成员，避免失败时留下半更新状态
    m_configPath = configPath;
    m_configDir = configDir;
    m_keyFilePath = keyFilePath;
    m_apiBaseUrl = apiBaseUrl;
    m_endpoint = endpoint;
    m_model = model;
    m_apiKey = apiKey;
    m_maxToolRounds = maxToolRounds;
    m_timeoutMs = timeoutMs;
    m_enableThinking = enableThinking;
    m_configError.clear();
    return true;
}

bool SceneAssistantClient::reloadConfig(QString* error)
{
    QString err;
    if (!loadConfig(&err))
    {
        m_configError = err;
        if (error)
        {
            *error = err;
        }
        return false;
    }
    m_configError.clear();
    return true;
}

bool SceneAssistantClient::updateCredentials(const QString& model, const QString& apiKey, QString* error)
{
    const QString trimmedModel = model.trimmed();
    if (trimmedModel.isEmpty())
    {
        if (error)
        {
            *error = QStringLiteral("模型名称不能为空。");
        }
        return false;
    }
    const QString cleanedKey = cleanKeyText(apiKey);
    for (const QChar ch : cleanedKey)
    {
        if (ch.isSpace())
        {
            if (error)
            {
                *error = QStringLiteral("API Key 不能包含空格、换行等空白字符。");
            }
            return false;
        }
    }

    // 配置文件路径：启动加载失败时 m_configPath 也可能尚未确定，这里按与 loadConfig 相同的规则重新定位
    QString configPath = m_configPath;
    if (configPath.isEmpty())
    {
        QString path = envValue("SCENE_ASSISTANT_CONFIG");
        if (path.isEmpty())
        {
            path = QDir(QCoreApplication::applicationDirPath()).filePath(QString::fromUtf8(kDefaultConfigRelativePath));
        }
        configPath = QDir::cleanPath(path);
    }

    QFile configFile(configPath);
    if (!configFile.open(QIODevice::ReadOnly))
    {
        if (error)
        {
            *error = QStringLiteral("无法读取配置文件，无法保存设置：%1").arg(configPath);
        }
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(configFile.readAll(), &parseError);
    configFile.close();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (error)
        {
            *error = QStringLiteral("配置文件不是有效的 JSON，无法保存设置：%1").arg(configPath);
        }
        return false;
    }
    QJsonObject obj = doc.object();
    obj.insert(QStringLiteral("model"), trimmedModel);

    const QString configDir = QFileInfo(configPath).absolutePath();
    if (!cleanedKey.isEmpty())
    {
        const QString keyFileValue = obj.value(QStringLiteral("api_key_file")).toString().trimmed();
        const QString keyFilePath = keyFileValue.isEmpty()
                                        ? QDir::cleanPath(configDir + QStringLiteral("/scene_assistant_key.txt"))
                                        : resolvePathIn(configDir, keyFileValue);
        const QString keyDir = QFileInfo(keyFilePath).absolutePath();
        if (!QDir().mkpath(keyDir))
        {
            if (error)
            {
                *error = QStringLiteral("无法创建密钥文件所在目录：%1").arg(keyDir);
            }
            return false;
        }
        QSaveFile keyFile(keyFilePath);
        if (!keyFile.open(QIODevice::WriteOnly) ||
            keyFile.write(cleanedKey.toUtf8() + "\n") < 0 ||
            !keyFile.commit())
        {
            if (error)
            {
                *error = QStringLiteral("无法写入 API Key 文件：%1").arg(keyFilePath);
            }
            return false;
        }
        // 若配置的环境变量里也有 Key，它会覆盖密钥文件；通过界面明确输入的新 Key 应优先生效，因此清空该项
        const QString envName = obj.value(QStringLiteral("api_key_env")).toString().trimmed();
        if (!envName.isEmpty() && !envValue(envName.toUtf8().constData()).isEmpty())
        {
            obj.insert(QStringLiteral("api_key_env"), QString());
        }
    }

    QSaveFile out(configPath);
    if (!out.open(QIODevice::WriteOnly) ||
        out.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) < 0 ||
        !out.commit())
    {
        if (error)
        {
            *error = QStringLiteral("无法写入配置文件：%1").arg(configPath);
        }
        return false;
    }

    QString reloadError;
    if (!reloadConfig(&reloadError))
    {
        if (error)
        {
            *error = QStringLiteral("设置已写入，但重新加载配置失败：") + reloadError;
        }
        return false;
    }
    return true;
}

bool SceneAssistantClient::canSend(QString* reason) const
{
    if (!m_configError.isEmpty())
    {
        if (reason)
        {
            *reason = m_configError;
        }
        return false;
    }
    if (m_reply)
    {
        if (reason)
        {
            *reason = QStringLiteral("场景助手正在等待上一条请求返回，请稍候。");
        }
        return false;
    }
    return true;
}

void SceneAssistantClient::abort()
{
    if (m_reply)
    {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        emit busyChanged(false);
    }
}

void SceneAssistantClient::sendChat(const QJsonArray& messages, const QJsonArray& tools)
{
    if (m_reply)
    {
        return;
    }
    if (!m_configError.isEmpty())
    {
        emit requestFailed(m_configError, 0, static_cast<int>(AssistantErrorConfig));
        return;
    }

    QJsonObject body;
    body.insert(QStringLiteral("model"), m_model);
    body.insert(QStringLiteral("messages"), messages);
    body.insert(QStringLiteral("tools"), tools);
    body.insert(QStringLiteral("tool_choice"), QStringLiteral("auto"));
    body.insert(QStringLiteral("stream"), false);
    body.insert(QStringLiteral("enable_thinking"), m_enableThinking);

    QNetworkRequest request{QUrl(m_endpoint)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Authorization", QByteArray("Bearer ") + m_apiKey.toUtf8());
    request.setTransferTimeout(m_timeoutMs);

    m_reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::finished, this, &SceneAssistantClient::onReplyFinished);
    emit busyChanged(true);
}

void SceneAssistantClient::onReplyFinished()
{
    QNetworkReply* reply = qobject_cast<QNetworkReply*>(sender());
    if (!reply || reply != m_reply)
    {
        if (reply)
        {
            reply->deleteLater();
        }
        return;
    }
    m_reply = nullptr;

    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int httpStatus = statusAttr.isValid() ? statusAttr.toInt() : 0;
    const QByteArray payload = reply->readAll();
    const QNetworkReply::NetworkError netError = reply->error();
    const QString netErrorText = reply->errorString();
    reply->deleteLater();
    emit busyChanged(false);

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseError);
    const QJsonObject root = doc.isObject() ? doc.object() : QJsonObject();

    if (httpStatus != 200)
    {
        // 优先用服务端返回的错误码 / 错误说明
        QString detail;
        QString code;
        const QJsonValue errVal = root.value(QStringLiteral("error"));
        if (errVal.isObject())
        {
            const QJsonObject errObj = errVal.toObject();
            detail = errObj.value(QStringLiteral("message")).toString();
            code = errObj.value(QStringLiteral("code")).toString();
            if (code.isEmpty())
            {
                code = errObj.value(QStringLiteral("type")).toString();
            }
        }
        else if (errVal.isString())
        {
            detail = errVal.toString();
        }
        if (detail.isEmpty())
        {
            detail = root.value(QStringLiteral("message")).toString();
        }
        if (code.isEmpty())
        {
            code = root.value(QStringLiteral("code")).toString();
        }
        detail = detail.trimmed();
        code = code.trimmed();
        const QString detailSuffix = detail.isEmpty() ? QString() : QStringLiteral(" 详情：") + detail;

        const bool quota = (httpStatus != 0) &&
                           (httpStatus == 402 || looksLikeQuotaError(code.toLower(), detail.toLower()));
        const bool rateLimited = !quota && (httpStatus == 429 || code.toLower().contains(QStringLiteral("throttl")));

        QString message;
        int kind = static_cast<int>(AssistantErrorOther);
        if (quota)
        {
            kind = static_cast<int>(AssistantErrorQuota);
            message = QStringLiteral("额度不足：当前模型 %1 的可用额度已用尽、账户余额不足或免费额度已用完（HTTP %2）。"
                                     "请点击场景助手面板右上角的「模型设置」更换模型或 API Key，"
                                     "或检查账户余额 / 付费设置。%3")
                          .arg(m_model)
                          .arg(httpStatus)
                          .arg(detailSuffix);
        }
        else if (httpStatus == 0)
        {
            kind = static_cast<int>(AssistantErrorNetwork);
            if (netError == QNetworkReply::OperationCanceledError)
            {
                message = QStringLiteral("网络异常：请求超时（超过 %1 秒未返回），请检查网络连接后重试。")
                              .arg(m_timeoutMs / 1000);
            }
            else
            {
                message = QStringLiteral("网络异常：无法连接模型服务（%1），请检查网络连接、代理或接口地址后重试。")
                              .arg(netErrorText);
            }
        }
        else if (httpStatus == 401)
        {
            kind = static_cast<int>(AssistantErrorAuth);
            message = QStringLiteral("鉴权失败：API Key 无效，或 API Key 与接入地域不匹配（HTTP 401）。"
                                     "请点击「模型设置」检查模型名与 API Key，或检查 config/scene_assistant.json 的 api_base_url。%1")
                          .arg(detailSuffix);
        }
        else if (httpStatus == 404)
        {
            kind = static_cast<int>(AssistantErrorConfig);
            message = QStringLiteral("配置异常：接口地址或模型名不存在（HTTP 404），请点击「模型设置」检查模型名，"
                                     "或检查 config/scene_assistant.json 的 api_base_url。%1")
                          .arg(detailSuffix);
        }
        else if (httpStatus >= 500)
        {
            kind = static_cast<int>(AssistantErrorService);
            message = QStringLiteral("服务异常：模型服务暂时不可用（HTTP %1），请稍后重试。%2")
                          .arg(httpStatus)
                          .arg(detailSuffix);
        }
        else if (rateLimited)
        {
            kind = static_cast<int>(AssistantErrorService);
            message = QStringLiteral("服务限流：请求过于频繁或达到速率限制（HTTP 429），请稍后重试。%1")
                          .arg(detailSuffix);
        }
        else if (httpStatus == 403)
        {
            kind = static_cast<int>(AssistantErrorService);
            message = QStringLiteral("服务异常：请求被拒绝（HTTP 403），可能无权访问当前模型或额度受限，"
                                     "请检查模型权限、更换模型或稍后重试。%1")
                          .arg(detailSuffix);
        }
        else
        {
            message = QStringLiteral("请求异常（HTTP %1）：%2")
                          .arg(httpStatus)
                          .arg(detail.isEmpty() ? QStringLiteral("模型服务返回错误，请稍后重试。") : detail);
        }
        emit requestFailed(message, httpStatus, kind);
        return;
    }

    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        const QString text = netError != QNetworkReply::NoError
                                 ? QStringLiteral("服务响应异常：网络请求未正常完成（%1）。").arg(netErrorText)
                                 : QStringLiteral("服务响应异常：模型接口返回内容不是有效 JSON（%1），请稍后重试。")
                                       .arg(parseError.errorString());
        emit requestFailed(text, httpStatus, static_cast<int>(AssistantErrorService));
        return;
    }

    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty() || !choices.first().isObject())
    {
        QString detail;
        if (root.value(QStringLiteral("error")).isObject())
        {
            detail = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
        }
        const QString suffix = detail.trimmed().isEmpty() ? QString() : QStringLiteral(" 详情：") + detail.trimmed();
        emit requestFailed(QStringLiteral("服务响应异常：模型接口未返回有效内容，请稍后重试。%1").arg(suffix),
                           httpStatus, static_cast<int>(AssistantErrorService));
        return;
    }
    const QJsonObject firstChoice = choices.first().toObject();
    const QJsonObject message = firstChoice.value(QStringLiteral("message")).toObject();
    const QString finishReason = firstChoice.value(QStringLiteral("finish_reason")).toString();

    emit replyReceived(message, finishReason);
}
