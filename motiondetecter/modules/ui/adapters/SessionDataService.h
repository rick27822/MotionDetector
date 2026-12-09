#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QThread>

namespace ui {
// All SQLite handles are created, used and destroyed on the same storage thread.
class SessionDataService : public QObject {
    Q_OBJECT
public:
    SessionDataService(QString directory, QObject *parent = nullptr);
    ~SessionDataService() override;
    void list();
    void load(const QString &id, quint64 request);
    void importRecording(const QString &path, const QJsonArray &poses, const QJsonObject &context, quint64 request);
    void exportFile(const QString &id, const QString &path, const QString &format);
    void score(const QString &id, const QJsonObject &rule, quint64 request);
    void drain();
signals:
    void listed(const QJsonArray &, const QString &error);
    void loaded(const QString &id, quint64 request, const QJsonObject &, const QString &error);
    void imported(quint64 request, const QJsonObject &, const QString &error);
    void exported(const QString &id, const QString &path, const QString &error);
    void scored(const QString &id, quint64 request, const QJsonObject &, const QString &error);
private:
    QString m_directory;
    QThread m_thread;
    QObject *m_worker;
};
}
