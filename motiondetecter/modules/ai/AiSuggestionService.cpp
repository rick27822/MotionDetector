#include "AiSuggestionService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace ai {
namespace {

QString endpointFor(const QString &baseUrl, QString &error) {
    auto url = baseUrl.trimmed();
    while (url.endsWith('/')) url.chop(1);
    if (!url.endsWith("/chat/completions")) url += "/chat/completions";
    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.host().isEmpty() ||
        (parsed.scheme() != "https" && parsed.scheme() != "http")) {
        error = "AI 接口地址无效，请填写完整的 http(s) 地址。";
        return {};
    }
    return parsed.toString();
}

QString responseError(QNetworkReply *reply, const QByteArray &body) {
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(body, &parseError);
    if (document.isObject()) {
        const auto error = document.object().value("error");
        if (error.isObject() && error.toObject().value("message").isString())
            return error.toObject().value("message").toString();
        if (error.isString()) return error.toString();
    }
    if (reply->error() != QNetworkReply::NoError)
        return reply->errorString();
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    return status > 0 ? QString("AI 接口返回 HTTP %1").arg(status) : "AI 接口返回了无法识别的错误。";
}

QString messageContent(const QJsonValue &value) {
    if (value.isString()) return value.toString();
    if (!value.isArray()) return {};
    QString result;
    for (const auto &part : value.toArray()) {
        if (part.isString()) result += part.toString();
        else if (part.isObject()) result += part.toObject().value("text").toString();
    }
    return result;
}

} // namespace

AiSuggestionService::AiSuggestionService(QObject *parent) : QObject(parent) {
    m_network = new QNetworkAccessManager(this);
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        if (m_reply) {
            m_reply->abort();
            // The finished handler turns the abort into a readable timeout error.
        }
    });
}

void AiSuggestionService::cancel() {
    if (!m_reply) return;
    auto *reply = m_reply;
    m_reply = nullptr;
    ++m_requestGeneration;
    m_timeout->stop();
    reply->abort();
    reply->deleteLater();
    emit busyChanged(false);
}

void AiSuggestionService::request(const QString &apiKey, const QString &baseUrl,
                                  const QString &model, const QJsonObject &analysisContext) {
    cancel();
    if (apiKey.trimmed().isEmpty()) {
        emit requestFailed("尚未配置 AI API Key，请先到“设置”页填写。");
        return;
    }
    if (model.trimmed().isEmpty()) {
        emit requestFailed("尚未配置 AI 模型名称，请先到“设置”页填写。");
        return;
    }
    QString endpointError;
    const auto endpoint = endpointFor(baseUrl, endpointError);
    if (endpoint.isEmpty()) {
        emit requestFailed(endpointError);
        return;
    }

    const auto context = QJsonDocument(analysisContext).toJson(QJsonDocument::Compact);
    const auto userPrompt = QStringLiteral(
        "请根据下方的动作会话数据给出建议。数据来源可能是合成样例或未核验文件，请在措辞中保持谨慎。\n"
        "动作会话数据（JSON）\n") + QString::fromUtf8(context);
    const QJsonArray messages{
        QJsonObject{{"role", "system"},
                    {"content", "你是动作训练辅助教练。根据结构化动作分析数据给出简洁、可执行的中文建议。"
                                "只讨论动作质量、训练调整和下一次复查重点，不做医疗诊断。"
                                "先指出最值得优先改进的1到2点，再给出2到4条具体建议。"
                                "明确区分数据观察和建议，避免编造数据。"}},
        QJsonObject{{"role", "user"}, {"content", userPrompt}}};
    QJsonObject payload{{"model", model.trimmed()},
                        {"messages", messages},
                        {"temperature", 0.3},
                        {"max_tokens", 700}};
    const QUrl url(endpoint);
    // DeepSeek defaults to thinking, which can exhaust the budget before producing advice.
    if (url.host() == "api.deepseek.com")
        payload["thinking"] = QJsonObject{{"type", "disabled"}};

    QNetworkRequest networkRequest{url};
    networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    networkRequest.setRawHeader("Authorization", "Bearer " + apiKey.trimmed().toUtf8());
    m_reply = m_network->post(networkRequest, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const auto generation = ++m_requestGeneration;
    m_timeout->start(45000);
    emit busyChanged(true);
    auto *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        if (generation != m_requestGeneration) {
            reply->deleteLater();
            return;
        }
        m_reply = nullptr;
        m_timeout->stop();
        const auto body = reply->readAll();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || (status >= 400 && status != 0)) {
            const bool timeout = reply->error() == QNetworkReply::OperationCanceledError;
            emit requestFailed(timeout ? "AI 请求超时，请检查网络或接口地址。"
                                       : "AI 请求失败：" + responseError(reply, body));
            reply->deleteLater();
            emit busyChanged(false);
            return;
        }
        const auto choices = QJsonDocument::fromJson(body).object().value("choices").toArray();
        const auto choice = choices.isEmpty() ? QJsonObject{} : choices.first().toObject();
        const auto message = choice.value("message").toObject();
        const auto text = messageContent(message.value("content")).trimmed();
        if (!text.isEmpty())
            emit suggestionsReady(text);
        else if (choice.value("finish_reason") == "length")
            emit requestFailed("模型达到输出上限，未生成建议正文。请重试或切换模型。");
        else if (!message.value("reasoning_content").toString().trimmed().isEmpty())
            emit requestFailed("模型只返回了思考过程，未生成建议正文。请重试或切换模型。");
        else if (message.isEmpty())
            emit requestFailed("AI 接口响应缺少 Chat Completions 消息，请检查接口地址和模型配置。");
        else
            emit requestFailed("模型返回的建议正文为空，请重试。");
        reply->deleteLater();
        emit busyChanged(false);
    });
}

} // namespace ai
