#ifndef SCENEASSISTANTTOOLS_H
#define SCENEASSISTANTTOOLS_H

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

class OsgViewWidget;

// 场景助手的系统提示词（中文，说明可用操作、范围与回答规则）
QString sceneAssistantSystemPrompt();

// OpenAI 兼容的函数调用定义数组（供请求体 tools 字段使用）
QJsonArray sceneAssistantToolDefinitions();

// 执行一次工具调用：解析参数、校验范围、调用 OsgViewWidget 修改或查询真实场景。
// 返回 JSON：成功 {ok:true, summary:"中文结果说明", ...数据}；失败 {ok:false, error:"中文原因"}。
QJsonObject executeSceneTool(const QString& name, const QJsonObject& args, OsgViewWidget* view);

// 把工具调用参数压缩成一句话，用于对话区的执行轨迹显示
QString describeSceneToolCall(const QString& name, const QJsonObject& args);

#endif // SCENEASSISTANTTOOLS_H
