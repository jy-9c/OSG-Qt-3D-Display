#include "sceneassistantpanel.h"

#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStringList>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace
{
    // 助手回复的轻量 Markdown 渲染（**加粗**、`代码`、标题、项目符号、简单表格），
    // 避免直接把模型常输出的 Markdown 符号原样显示在对话区里。
    QString renderAssistantMarkdown(const QString& text)
    {
        static const QRegularExpression boldRe(QStringLiteral("\\*\\*(.+?)\\*\\*"),
                                               QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression codeRe(QStringLiteral("`([^`]+)`"));

        QStringList lines = text.split(QLatin1Char('\n'));
        QString out;
        auto inlineFormat = [](QString line) {
            line.replace(boldRe, QStringLiteral("<b>\\1</b>"));
            line.replace(codeRe, QStringLiteral("<code>\\1</code>"));
            return line;
        };
        auto splitTableRow = [](const QString& line) {
            QString trimmed = line.trimmed();
            if (trimmed.startsWith(QLatin1Char('|')))
            {
                trimmed.remove(0, 1);
            }
            if (trimmed.endsWith(QLatin1Char('|')))
            {
                trimmed.chop(1);
            }
            QStringList cells = trimmed.split(QLatin1Char('|'));
            for (QString& cell : cells)
            {
                cell = cell.trimmed();
            }
            return cells;
        };
        auto isTableSeparator = [](const QString& line) {
            const QString t = line.trimmed();
            if (!t.startsWith(QLatin1Char('|')))
            {
                return false;
            }
            static const QRegularExpression sepRe(QStringLiteral("^[\\|\\s:\\-]+$"));
            return t.contains(QLatin1Char('-')) && sepRe.match(t).hasMatch();
        };

        for (int i = 0; i < lines.size(); ++i)
        {
            QString line = lines.at(i);
            const QString trimmed = line.trimmed();

            // Markdown 表格：表头行 + 分隔行（| --- | --- |）+ 数据行
            if (trimmed.startsWith(QLatin1Char('|')) && i + 1 < lines.size() && isTableSeparator(lines.at(i + 1)))
            {
                const QStringList headers = splitTableRow(trimmed);
                out += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\" style=\"border-collapse:collapse;\">");
                out += QStringLiteral("<tr>");
                for (const QString& cell : headers)
                {
                    out += QStringLiteral("<th>%1</th>").arg(inlineFormat(cell.toHtmlEscaped()));
                }
                out += QStringLiteral("</tr>");
                int j = i + 2;
                while (j < lines.size() && lines.at(j).trimmed().startsWith(QLatin1Char('|')))
                {
                    const QStringList cells = splitTableRow(lines.at(j));
                    out += QStringLiteral("<tr>");
                    for (const QString& cell : cells)
                    {
                        out += QStringLiteral("<td>%1</td>").arg(inlineFormat(cell.toHtmlEscaped()));
                    }
                    out += QStringLiteral("</tr>");
                    ++j;
                }
                out += QStringLiteral("</table>");
                i = j - 1;
                continue;
            }

            QString html = inlineFormat(line.toHtmlEscaped());
            if (html.trimmed().startsWith(QStringLiteral("### ")))
            {
                html = QStringLiteral("<b>%1</b>").arg(html.trimmed().mid(4));
            }
            else if (html.trimmed().startsWith(QStringLiteral("## ")))
            {
                html = QStringLiteral("<b>%1</b>").arg(html.trimmed().mid(3));
            }
            else if (html.trimmed().startsWith(QStringLiteral("# ")))
            {
                html = QStringLiteral("<b>%1</b>").arg(html.trimmed().mid(2));
            }
            else if (html.trimmed().startsWith(QStringLiteral("- ")) || html.trimmed().startsWith(QStringLiteral("* ")))
            {
                html = QStringLiteral("• ") + html.trimmed().mid(2);
            }
            out += html;
            if (i + 1 < lines.size())
            {
                out += QStringLiteral("<br>");
            }
        }
        return out;
    }
}

SceneAssistantPanel::SceneAssistantPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(280);

    QFont titleFont = font();
    titleFont.setBold(true);

    auto* title = new QLabel(QStringLiteral("场景助手（自然语言操作三维场景）"), this);
    title->setFont(titleFont);
    title->setWordWrap(true);

    m_settingsButton = new QPushButton(QStringLiteral("模型设置"), this);
    m_settingsButton->setObjectName(QStringLiteral("assistantSettingsButton"));
    m_settingsButton->setMinimumHeight(26);
    m_settingsButton->setToolTip(QStringLiteral("更改模型名称与 API Key（保存后立即生效，无需重启程序）"));

    auto* titleRow = new QHBoxLayout;
    titleRow->setSpacing(6);
    titleRow->addWidget(title, 1);
    titleRow->addWidget(m_settingsButton, 0);

    m_chatView = new QTextBrowser(this);
    m_chatView->setObjectName(QStringLiteral("assistantChatView"));
    m_chatView->setOpenExternalLinks(false);
    m_chatView->setOpenLinks(false);
    m_chatView->setMinimumHeight(110);
    m_chatView->setStyleSheet(QStringLiteral(
        "QTextBrowser { background:#fbfbfb; border:1px solid #c8c8c8; border-radius:4px; padding:4px; }"));

    m_input = new QLineEdit(this);
    m_input->setObjectName(QStringLiteral("assistantInput"));
    m_input->setPlaceholderText(QStringLiteral("输入指令，例如：添加一架速度 0.8 的飞机，并切到飞机跟随视角"));
    m_input->setClearButtonEnabled(true);
    m_input->setMinimumHeight(28);
    m_input->setToolTip(QStringLiteral("用自然语言描述要对场景执行的操作或查询；按回车或点「发送」提交。"
                                       "模型会把指令解析成工具调用并真实作用于三维场景。"));

    m_sendButton = new QPushButton(QStringLiteral("发送"), this);
    m_sendButton->setObjectName(QStringLiteral("assistantSendButton"));
    m_sendButton->setMinimumHeight(28);
    m_sendButton->setMinimumWidth(56);
    m_sendButton->setToolTip(QStringLiteral("发送当前指令给场景助手（Ctrl+Enter 也可发送）"));

    m_clearButton = new QPushButton(QStringLiteral("清空"), this);
    m_clearButton->setObjectName(QStringLiteral("assistantClearButton"));
    m_clearButton->setMinimumHeight(28);
    m_clearButton->setMinimumWidth(56);
    m_clearButton->setToolTip(QStringLiteral("清空对话记录（不影响场景状态）"));

    auto* inputRow = new QHBoxLayout;
    inputRow->setSpacing(6);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_sendButton, 0);
    inputRow->addWidget(m_clearButton, 0);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("assistantStatusLabel"));
    m_statusLabel->setVisible(false);

    m_noticeLabel = new QLabel(this);
    m_noticeLabel->setObjectName(QStringLiteral("assistantNoticeLabel"));
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_noticeLabel->setText(QStringLiteral("模型就绪提示：额度不足或网络 / 服务异常时会在此提示"));
    m_noticeLabel->setToolTip(QStringLiteral("不显示剩余额度：模型接口返回的用量不含思考过程消耗的 token，本地无法准确核算。"
                                             "额度不足、鉴权/配置异常、网络或服务异常时会在此给出针对性提示。"));

    m_hintLabel = new QLabel(QStringLiteral(
        "支持：添加/删除/选择/修改飞机（速度、高度、航路点、航迹）、切换视角预设、播放/暂停/继续/复位、调速、查询状态。"),
        this);
    m_hintLabel->setObjectName(QStringLiteral("assistantHintLabel"));
    m_hintLabel->setWordWrap(true);
    {
        QFont hintFont = m_hintLabel->font();
        hintFont.setPointSizeF(qMax(8.0, hintFont.pointSizeF() - 1.0));
        m_hintLabel->setFont(hintFont);
    }

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(5);
    layout->addLayout(titleRow);
    layout->addWidget(m_chatView, 1);
    layout->addLayout(inputRow);
    layout->addWidget(m_statusLabel);
    layout->addWidget(m_noticeLabel);
    layout->addWidget(m_hintLabel);

    connect(m_sendButton, &QPushButton::clicked, this, &SceneAssistantPanel::sendCurrentInput);
    connect(m_input, &QLineEdit::returnPressed, this, &SceneAssistantPanel::sendCurrentInput);
    connect(m_input, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_sendButton->setEnabled(!m_busy && !m_configError && !text.trimmed().isEmpty());
    });
    connect(m_clearButton, &QPushButton::clicked, this, &SceneAssistantPanel::clearRequested);
    connect(m_settingsButton, &QPushButton::clicked, this, &SceneAssistantPanel::settingsRequested);
    m_sendButton->setEnabled(false);

    // 欢迎说明放在最前面
    appendHtml(QStringLiteral(
        "<div style=\"color:#424242; margin-bottom:4px;\"><b>场景助手已就绪。</b>"
        "用自然语言告诉我要对场景做什么，模型会解析为工具调用并在三维场景中真实执行。</div>"));
}

QString SceneAssistantPanel::toHtml(const QString& text)
{
    QString html = text.toHtmlEscaped();
    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    return html;
}

void SceneAssistantPanel::appendHtml(const QString& html)
{
    m_chatView->append(html);
    if (QScrollBar* bar = m_chatView->verticalScrollBar())
    {
        bar->setValue(bar->maximum());
    }
}

void SceneAssistantPanel::addUserMessage(const QString& text)
{
    appendHtml(QStringLiteral("<div style=\"margin:6px 0 2px 0;\">"
                              "<span style=\"color:#1565c0; font-weight:bold;\">你：</span>%1</div>")
                   .arg(toHtml(text)));
}

void SceneAssistantPanel::addAssistantMessage(const QString& text)
{
    appendHtml(QStringLiteral("<div style=\"margin:4px 0 8px 0;\">"
                              "<span style=\"color:#2e7d32; font-weight:bold;\">场景助手：</span>%1</div>")
                   .arg(renderAssistantMarkdown(text)));
}

void SceneAssistantPanel::addToolTrace(const QString& text)
{
    appendHtml(QStringLiteral("<div style=\"color:#616161; font-size:small; margin:1px 0;\">&nbsp;&nbsp;执行：%1</div>")
                   .arg(toHtml(text)));
}

void SceneAssistantPanel::addError(const QString& text)
{
    appendHtml(QStringLiteral("<div style=\"color:#b71c1c; margin:4px 0;\"><b>提示：</b>%1</div>").arg(toHtml(text)));
}

void SceneAssistantPanel::addSystemNote(const QString& text)
{
    appendHtml(QStringLiteral("<div style=\"color:#6d4c41; font-size:small; margin:3px 0;\">%1</div>").arg(toHtml(text)));
}

void SceneAssistantPanel::clearConversationView()
{
    m_chatView->clear();
    appendHtml(QStringLiteral(
        "<div style=\"color:#424242; margin-bottom:4px;\"><b>对话已清空。</b>"
        "可继续输入自然语言指令操作场景（场景状态不受影响）。</div>"));
}

void SceneAssistantPanel::setBusy(bool busy)
{
    m_busy = busy;
    const bool enabled = !busy && !m_configError;
    m_input->setEnabled(enabled);
    m_sendButton->setEnabled(enabled && !m_input->text().trimmed().isEmpty());
    m_clearButton->setEnabled(!busy);
    m_statusLabel->setVisible(busy);
    if (busy)
    {
        m_statusLabel->setText(QStringLiteral("正在请求模型并执行工具，请稍候…"));
        m_statusLabel->setStyleSheet(QStringLiteral("QLabel { color:#1565c0; }"));
    }
}

void SceneAssistantPanel::setModelReady(const QString& model)
{
    m_noticeLabel->setText(QStringLiteral("模型 %1 ｜ 服务正常").arg(model));
    m_noticeLabel->setStyleSheet(QStringLiteral("QLabel { color:#2e7d32; }"));
}

void SceneAssistantPanel::setNotice(const QString& text, bool severe)
{
    m_noticeLabel->setText(text);
    m_noticeLabel->setStyleSheet(QStringLiteral("QLabel { color:%1; }")
                                     .arg(severe ? QStringLiteral("#b71c1c") : QStringLiteral("#e65100")));
}

void SceneAssistantPanel::setConfigError(const QString& error)
{
    m_configError = true;
    m_input->setEnabled(false);
    m_sendButton->setEnabled(false);
    m_clearButton->setEnabled(true);
    m_statusLabel->setVisible(false);
    setNotice(QStringLiteral("场景助手不可用：配置或 API Key 加载失败"), true);
    addError(error);
}

void SceneAssistantPanel::clearConfigError()
{
    m_configError = false;
    m_input->setEnabled(true);
    m_sendButton->setEnabled(!m_busy && !m_input->text().trimmed().isEmpty());
}

void SceneAssistantPanel::sendCurrentInput()
{
    if (m_busy || m_configError)
    {
        return;
    }
    const QString text = m_input->text().trimmed();
    if (text.isEmpty())
    {
        return;
    }
    m_input->clear();
    addUserMessage(text);
    emit messageSubmitted(text);
}
