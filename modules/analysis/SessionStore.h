#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QString>
namespace motion {
enum class StoreStatus { Ok, InvalidData, NotFound, IoError, DatabaseError, UnsupportedVersion, UnsupportedFormat };
struct StoreResult {
    StoreStatus status=StoreStatus::Ok;
    QString message;
    bool ok() const { return status==StoreStatus::Ok; }
};
// One owner thread per instance. JSON boundary avoids conflicting core/types headers.
class SessionStore {
    QString directory_, connection_;
    QSqlDatabase db_;
    StoreResult ready_;
    StoreResult writeDocument(const QJsonObject& value);
public:
    explicit SessionStore(const QString& directory);
    ~SessionStore();
    SessionStore(const SessionStore&)=delete;
    SessionStore& operator=(const SessionStore&)=delete;
    StoreResult status() const { return ready_; }
    StoreResult saveSession(const QJsonObject& document);
    StoreResult loadSession(const QString& id,QJsonObject& out) const;
    StoreResult listSessions(QJsonArray& out) const;
    StoreResult importRecording(const QString& directory,const QJsonArray& fullPoses,
                                const QJsonObject& context);
    StoreResult analyzeSession(const QString& id,const QJsonObject& rule,QJsonObject& out);
    StoreResult scoreSession(const QString& id,const QJsonObject& rule,QJsonObject& out);
    StoreResult exportCsv(const QString& id,const QString& path) const;
    StoreResult exportScoresCsv(const QString& id,const QString& path) const;
    StoreResult exportReport(const QString& id,const QString& path,const QString& format) const;
    static StoreResult validate(const QJsonObject& document);
};
// Implemented in separate TU against existing AnalysisEngine, not included by UI consumers.
StoreResult calculateSessionMetrics(const QJsonObject& document,const QJsonObject& rule,QJsonObject& out);
}
