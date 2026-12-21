#pragma once

#include <QJsonObject>
#include <QObject>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace ai {

class AiSuggestionService final : public QObject {
    Q_OBJECT
  public:
    explicit AiSuggestionService(QObject *parent = nullptr);

    void request(const QString &apiKey, const QString &baseUrl, const QString &model,
                 const QJsonObject &analysisContext);
    void cancel();
    bool busy() const { return m_reply != nullptr; }

  signals:
    void suggestionsReady(const QString &text);
    void requestFailed(const QString &message);
    void busyChanged(bool busy);

  private:
    QNetworkAccessManager *m_network;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeout;
    quint64 m_requestGeneration = 0;
};

} // namespace ai
