#include "SessionStore.h"
#include "ActionScoring.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <cmath>
namespace motion {
namespace {
constexpr qint64 limit=128*1024*1024;
StoreResult bad(const QString& s) { return {StoreStatus::InvalidData,s}; }
bool integer(const QJsonValue& v,qint64 minimum=0) {
    return v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble()>=double(minimum) &&
        v.toDouble()<=9007199254740991.0 && std::floor(v.toDouble())==v.toDouble();
}
QStringList channels() { return {"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow",
    "rightElbow","leftShoulder","rightShoulder","neck","leftAnkle","rightAnkle"}; }
bool angleObject(const QJsonValue& value) {
    if(!value.isObject()) return false;
    const auto o=value.toObject();
    for(auto i=o.begin();i!=o.end();++i) {
        if(!channels().contains(i.key())) return false;
        if(i.value().isNull()) continue;
        if(!i.value().isDouble() || !std::isfinite(i.value().toDouble()) || i.value().toDouble()<0 ||
           i.value().toDouble()>(i.key()=="trunk"?90:180)) return false;
    }
    return true;
}
StoreResult readJson(const QString& path,QJsonObject& out) {
    QFile f(path); if(!f.open(QIODevice::ReadOnly)) return {StoreStatus::IoError,f.errorString()};
    if(f.size()>limit) return bad("文件超过128MiB限制");
    QJsonParseError pe; auto doc=QJsonDocument::fromJson(f.readAll(),&pe);
    if(f.error()!=QFileDevice::NoError) return {StoreStatus::IoError,f.errorString()};
    if(pe.error!=QJsonParseError::NoError || !doc.isObject()) return bad("JSON格式错误");
    out=doc.object(); return {};
}
}
SessionStore::SessionStore(const QString& directory) {
    if(directory.trimmed().isEmpty() || !QDir().mkpath(directory)) {
        ready_={StoreStatus::IoError,"会话目录无效或无法创建"}; return;
    }
    directory_=QDir(directory).absolutePath();
    connection_="analysis-sessions-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    db_=QSqlDatabase::addDatabase("QSQLITE",connection_);
    db_.setDatabaseName(QDir(directory_).filePath("sessions.sqlite"));
    db_.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
    if(!db_.open()) { ready_={StoreStatus::DatabaseError,db_.lastError().text()}; return; }
    QSqlQuery q(db_);
    if(!q.exec("PRAGMA user_version") || !q.next()) { ready_={StoreStatus::DatabaseError,q.lastError().text()}; return; }
    const int version=q.value(0).toInt(); q.finish();
    if(version>1) { ready_={StoreStatus::UnsupportedVersion,"数据库版本高于当前支持版本"}; return; }
    if(version==0) {
        if(!q.exec("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'") ||
           !q.next() || q.value(0).toInt()!=0) { ready_=bad("未识别的旧数据库，拒绝覆盖迁移"); return; }
        q.finish();
        if(!db_.transaction() || !q.exec("CREATE TABLE sessions (id TEXT PRIMARY KEY NOT NULL, name TEXT NOT NULL, started_utc TEXT NOT NULL, document TEXT NOT NULL)") ||
           !q.exec("PRAGMA user_version=1") || !db_.commit()) {
            db_.rollback(); ready_={StoreStatus::DatabaseError,q.lastError().text()}; return;
        }
    }
    if(!q.exec("PRAGMA quick_check") || !q.next() || q.value(0).toString()!="ok")
        ready_={StoreStatus::DatabaseError,"数据库完整性检查失败"};
    else ready_={};
}
SessionStore::~SessionStore() {
    if(db_.isValid()) db_.close();
    db_=QSqlDatabase();
    if(!connection_.isEmpty()) QSqlDatabase::removeDatabase(connection_);
}
StoreResult SessionStore::validate(const QJsonObject& d) {
    if(d.value("schemaVersion")!=QJsonValue(1))
        return {StoreStatus::UnsupportedVersion,"仅支持会话schemaVersion=1"};
    for(const char* key:{"id","name","sourceSessionId","startedAtUtc","sourceKind"})
        if(!d.value(QLatin1String(key)).isString() || d.value(QLatin1String(key)).toString().trimmed().isEmpty())
            return bad("缺少会话身份、时间或来源字段");
    const auto kind=d["sourceKind"].toString();
    if(!QStringList{"real-capture","synthetic","external-unverified"}.contains(kind)) return bad("来源标记无效");
    const auto time=QDateTime::fromString(d["startedAtUtc"].toString(),Qt::ISODateWithMs);
    if(!time.isValid() || !d["startedAtUtc"].toString().endsWith('Z')) return bad("startedAtUtc必须为ISO8601 UTC时间");
    if(!d.value("videoPath").isString() || !d.value("frameIndexPath").isString() ||
       !d.value("frames").isArray() || !d.value("poses").isArray()) return bad("缺少视频路径、帧索引或姿态数组");
    const auto base=d["timeBase"].toArray();
    if(base.size()!=2 || !integer(base[0],1) || !integer(base[1],1)) return bad("视频timeBase无效");
    if(d.contains("analysisRule") && !d["analysisRule"].isObject()) return bad("analysisRule必须为对象");
    if(d.contains("actionScoringRule") && !d["actionScoringRule"].isObject()) return bad("actionScoringRule必须为对象");
    if(d.contains("actionType")) {
        const auto id = d["actionType"].toString();
        if(id != exerciseId(exerciseFromId(id.toStdString()))) return bad("会话动作类型无效");
    }
    if(d.contains("scoringHistory") && !d["scoringHistory"].isArray()) return bad("scoringHistory必须为数组");
    const auto frames=d["frames"].toArray(),poses=d["poses"].toArray();
    if(frames.isEmpty() || frames.size()>100000 || poses.size()>frames.size()) return bad("短片段帧数必须为1至100000，姿态不能多于帧数");
    QHash<qint64,qint64> identity;
    qint64 lastId=-1,lastMs=-1,lastPts=-1;
    for(const auto& v:frames) {
        if(!v.isObject()) return bad("帧索引必须为对象");
        const auto f=v.toObject();
        if(!integer(f["sourceFrameId"]) || !integer(f["timestampMs"]) || !integer(f["pts"]) ||
           !angleObject(f["anglesDeg"])) return bad("帧身份、时间、PTS或角度无效");
        const auto id=f["sourceFrameId"].toInteger(),ms=f["timestampMs"].toInteger(),pts=f["pts"].toInteger();
        // Millisecond rounding can give distinct encoded frames the same capture ms.
        // Frame IDs and PTS remain strict; never rewrite the original capture clock.
        if(id<=lastId || ms<lastMs || pts<=lastPts) return bad("帧号和PTS必须严格递增，采集毫秒不能倒退");
        identity.insert(id,ms); lastId=id; lastMs=ms; lastPts=pts;
    }
    QSet<qint64> seen;
    qint64 lastPose=-1;
    for(const auto& v:poses) {
        if(!v.isObject()) return bad("姿态必须为对象");
        const auto p=v.toObject();
        if(!integer(p["sourceFrameId"]) || !integer(p["timestampMs"]) || !p["detected"].isBool() ||
           !p["keypoints"].isArray() || !p["keypointsAvailable"].isBool() ||
           !p["modelName"].isString() || !angleObject(p["anglesDeg"])) return bad("姿态字段无效");
        if(p.value("sourceSessionId")!=d.value("sourceSessionId")) return bad("完整姿态的采集会话不匹配");
        const auto id=p["sourceFrameId"].toInteger();
        if(!identity.contains(id) || identity[id]!=p["timestampMs"].toInteger() || seen.contains(id) || id<=lastPose)
            return bad("姿态必须按源帧排序并与录像帧号及毫秒完全匹配");
        seen.insert(id); lastPose=id;
        const auto a=p["anglesDeg"].toObject();
        if(!p["detected"].toBool()) {
            for(auto i=a.begin();i!=a.end();++i) if(!i.value().isNull()) return bad("无人体帧不能含有效角度");
        }
        const auto points=p["keypoints"].toArray();
        if(p["keypointsAvailable"].toBool()!=(!points.isEmpty()) || (!points.isEmpty() && points.size()!=33))
            return bad("完整关键点数组必须为33个槽位或明确不可用");
        for(const auto& point:points) {
            if(!point.isObject()) return bad("关键点格式无效");
            const auto k=point.toObject();
            if(!k["valid"].isBool() || !k["x"].isDouble() || !k["y"].isDouble() || !k["confidence"].isDouble()) return bad("关键点字段缺失");
            for(const char* key:{"x","y","confidence"}) {
                const auto n=k[QLatin1String(key)].toDouble();
                if(!std::isfinite(n) || (k["valid"].toBool() && (n<0 || n>1))) return bad("有效关键点必须为归一化坐标/置信度");
            }
            if(!p["detected"].toBool() && k["valid"].toBool()) return bad("无人体帧不能保留有效关键点");
        }
    }
    if(QJsonDocument(d).toJson(QJsonDocument::Compact).size()>limit) return bad("会话超过128MiB限制");
    return {};
}
StoreResult SessionStore::writeDocument(const QJsonObject& d) {
    QSqlQuery q(db_);
    q.prepare("INSERT INTO sessions(id,name,started_utc,document) VALUES(?,?,?,?) ON CONFLICT(id) DO UPDATE SET name=excluded.name,started_utc=excluded.started_utc,document=excluded.document");
    q.addBindValue(d["id"].toString()); q.addBindValue(d["name"].toString()); q.addBindValue(d["startedAtUtc"].toString());
    q.addBindValue(QString::fromUtf8(QJsonDocument(d).toJson(QJsonDocument::Compact)));
    if(!db_.transaction()) return {StoreStatus::DatabaseError,db_.lastError().text()};
    if(!q.exec() || !db_.commit()) { db_.rollback(); return {StoreStatus::DatabaseError,q.lastError().text()}; }
    return {};
}
StoreResult SessionStore::saveSession(const QJsonObject& input) {
    if(!ready_.ok()) return ready_;
    const auto checked=validate(input); if(!checked.ok()) return checked;
    QJsonObject d=input,metrics;
    d["analysisRule"]=d.value("analysisRule").toObject();
    const auto analyzed=calculateSessionMetrics(d,d["analysisRule"].toObject(),metrics);
    if(!analyzed.ok()) return analyzed;
    d["metrics"]=metrics;
    return writeDocument(d);
}
StoreResult SessionStore::loadSession(const QString& id,QJsonObject& out) const {
    if(!ready_.ok()) return ready_;
    QSqlQuery q(db_); q.prepare("SELECT document FROM sessions WHERE id=?"); q.addBindValue(id);
    if(!q.exec()) return {StoreStatus::DatabaseError,q.lastError().text()};
    if(!q.next()) return {StoreStatus::NotFound,"会话不存在"};
    QJsonParseError pe; const auto doc=QJsonDocument::fromJson(q.value(0).toString().toUtf8(),&pe);
    if(pe.error!=QJsonParseError::NoError || !doc.isObject()) return bad("存储的会话JSON损坏");
    const auto checked=validate(doc.object()); if(!checked.ok()) return checked;
    auto document=doc.object();
    QJsonObject metrics;
    const auto analyzed=calculateSessionMetrics(document,document["analysisRule"].toObject(),metrics);
    if(!analyzed.ok()) return analyzed;
    // Refresh historical derived metrics without rewriting the original recording
    // or database. All consumers (UI and exports) see the same sampling policy.
    document["metrics"]=metrics;
    out=document; return {};
}
StoreResult SessionStore::listSessions(QJsonArray& out) const {
    if(!ready_.ok()) return ready_;
    QSqlQuery q(db_); if(!q.exec("SELECT id,name,started_utc FROM sessions ORDER BY started_utc DESC,id"))
        return {StoreStatus::DatabaseError,q.lastError().text()};
    QJsonArray result;
    while(q.next()) result.append(QJsonObject{{"id",q.value(0).toString()},{"name",q.value(1).toString()},{"startedAtUtc",q.value(2).toString()}});
    if(q.lastError().isValid()) return {StoreStatus::DatabaseError,q.lastError().text()};
    out=result; return {};
}
StoreResult SessionStore::analyzeSession(const QString& id,const QJsonObject& rule,QJsonObject& out) {
    QJsonObject d,metrics; auto loaded=loadSession(id,d); if(!loaded.ok()) return loaded;
    const auto analyzed=calculateSessionMetrics(d,rule,metrics); if(!analyzed.ok()) return analyzed;
    d["analysisRule"]=rule; d["metrics"]=metrics;
    const auto written=writeDocument(d); if(!written.ok()) return written;
    out=metrics; return {};
}
StoreResult SessionStore::scoreSession(const QString& id,const QJsonObject& rule,QJsonObject& out) {
    QJsonObject document;
    const auto loaded=loadSession(id,document);if(!loaded.ok())return loaded;
    QJsonObject scored;
    const auto calculated=calculateActionScores(document,rule,scored);if(!calculated.ok())return calculated;
    const auto old=document["metrics"].toObject()["scoring"].toObject();
    if(!old.isEmpty() && old["ruleHash"]!=scored["ruleHash"]) {
        auto history=document["scoringHistory"].toArray();
        history.append(QJsonObject{{"savedAtUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},{"result",old}});
        while(history.size()>40)history.removeFirst();
        document["scoringHistory"]=history;
    }
    document["actionScoringRule"]=scored["rule"];
    const auto saved=saveSession(document);if(!saved.ok())return saved;
    return loadSession(id,out);
}
StoreResult SessionStore::importRecording(const QString& directory,const QJsonArray& poses,const QJsonObject& context) {
    QJsonObject summary; auto read=readJson(QDir(directory).filePath("recording.json"),summary); if(!read.ok()) return read;
    if(summary["schemaVersion"]!=QJsonValue(1) || summary["video"].toString()!="video.mp4" ||
       summary["frameIndex"].toString()!="frames.jsonl" || !summary["recordingId"].isString() ||
       summary["recordingId"].toString().isEmpty() || summary["sessionId"].toString().isEmpty() || !integer(summary["frames"],1))
        return bad("不兼容的录像清单");
    const auto root=QDir(directory).absolutePath();
    const auto video=QDir(root).filePath("video.mp4");
    if(!QFileInfo(video).isFile() || QFileInfo(video).size()==0) return {StoreStatus::NotFound,"录像文件不存在或为空"};
    QFile index(QDir(root).filePath("frames.jsonl"));
    if(!index.open(QIODevice::ReadOnly)) return {StoreStatus::IoError,index.errorString()};
    if(index.size()>limit) return bad("索引超过128MiB限制");
    QJsonArray frames;
    while(!index.atEnd()) {
        const auto line=index.readLine(); if(line.trimmed().isEmpty()) continue;
        QJsonParseError pe; const auto row=QJsonDocument::fromJson(line,&pe);
        if(pe.error!=QJsonParseError::NoError || !row.isObject()) return bad("录像索引JSON损坏");
        auto value=row.object(); if(!value.contains("anglesDeg")) value["anglesDeg"]=QJsonObject();
        frames.append(value); if(frames.size()>100000) return bad("录像超过短片段导入限制");
    }
    if(index.error()!=QFileDevice::NoError) return {StoreStatus::IoError,index.errorString()};
    if(frames.size()!=summary["frames"].toInteger()) return bad("录像声明帧数与索引不一致");
    QJsonObject d=context;
    d["schemaVersion"]=1; d["id"]=summary["recordingId"]; d["sourceSessionId"]=summary["sessionId"];
    d["videoPath"]=video; d["frameIndexPath"]=index.fileName(); d["timeBase"]=summary["timeBase"];
    d["recordingManifestPath"]=QDir(root).filePath("recording.json");
    d["frames"]=frames; d["poses"]=poses; d["recordingManifest"]=summary;
    return saveSession(d);
}
}
