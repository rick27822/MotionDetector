#include "DataManager.h"
#include "AnalysisEngine.h"
#include <QDateTime>
#include <QDir>
namespace motion {
namespace {
Result result(const StoreResult& r) {
    Status code=Status::Ok;
    switch(r.status) {
    case StoreStatus::Ok: break;
    case StoreStatus::NotFound: code=Status::NotFound; break;
    case StoreStatus::InvalidData: code=Status::InvalidArgument; break;
    case StoreStatus::IoError: code=Status::IoError; break;
    case StoreStatus::DatabaseError: code=Status::DatabaseError; break;
    case StoreStatus::UnsupportedVersion: code=Status::UnsupportedVersion; break;
    case StoreStatus::UnsupportedFormat: code=Status::NotImplemented; break;
    }
    return {code,r.message.toStdString()};
}
Result configResult(const ConfigResult& r) {
    Status code=Status::Ok;
    switch(r.status) {
    case ConfigStatus::Ok: break;
    case ConfigStatus::NotFound: code=Status::NotFound; break;
    case ConfigStatus::InvalidData: code=Status::InvalidArgument; break;
    case ConfigStatus::UnsupportedVersion: code=Status::UnsupportedVersion; break;
    case ConfigStatus::IoError: code=Status::IoError; break;
    case ConfigStatus::Busy: code=Status::Busy; break;
    }
    return {code,r.message.toStdString()};
}
const char* names[]={"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow","rightElbow"};
}
DataManager::DataManager(const QString& directory) : sessions_(directory.trimmed().isEmpty()?QString():QDir(directory).filePath("sessions")),configs_(directory.trimmed().isEmpty()?QString():QDir(directory).filePath("config")) {}
Result DataManager::saveSession(const SessionRecord& record) {
    if(record.schemaVersion!=1 || record.id.empty() || record.durationMs<0 || record.poses.empty())
        return {Status::InvalidArgument,"Invalid legacy session metadata or empty poses"};
    QJsonArray frames,poses;
    const auto origin=record.poses.front().timestampMs;
    for(std::size_t i=0;i<record.poses.size();++i) {
        const auto& p=record.poses[i];
        if((!p.sessionId.empty() && p.sessionId!=record.id) || p.timestampMs<origin ||
           p.timestampMs-origin>9007199254740991ll/90 || p.timestampMs>record.durationMs)
            return {Status::InvalidArgument,"Legacy pose identity/time does not match session"};
        QJsonObject a;
        const AngleSample* fields[]={&p.leftKnee,&p.rightKnee,&p.leftHip,&p.rightHip,&p.trunk,&p.leftElbow,&p.rightElbow};
        bool detected=false;
        for(int j=0;j<7;++j) { a[QLatin1String(names[j])]=fields[j]->valid?QJsonValue(fields[j]->degrees):QJsonValue(); detected=detected||fields[j]->valid; }
        const qint64 id=p.frameId>=0?p.frameId:qint64(i);
        frames.append(QJsonObject{{"sourceFrameId",id},{"timestampMs",qint64(p.timestampMs)},{"pts",qint64((p.timestampMs-origin)*90)},{"anglesDeg",a}});
        poses.append(QJsonObject{{"sourceSessionId",QString::fromStdString(record.id)},{"sourceFrameId",id},{"timestampMs",qint64(p.timestampMs)},{"anglesDeg",a},
            {"detected",detected},{"keypointsAvailable",false},{"keypoints",QJsonArray()},{"modelName","legacy-angle-only"}});
    }
    QJsonObject d{{"schemaVersion",1},{"id",QString::fromStdString(record.id)},
        {"name",QString::fromStdString(record.id)},{"sourceSessionId",QString::fromStdString(record.id)},
        {"startedAtUtc",QString::fromStdString(record.startedAtUtc)},{"sourceKind","external-unverified"},
        {"videoPath",QString::fromStdString(record.videoPath)},{"frameIndexPath",""},{"timeBase",QJsonArray{1,90000}},
        {"frames",frames},{"poses",poses},{"legacyDurationMs",qint64(record.durationMs)}};
    last_=sessions_.saveSession(d); return result(last_);
}
std::vector<SessionRecord> DataManager::listSessions() const {
    QJsonArray values; last_=sessions_.listSessions(values); std::vector<SessionRecord> out;
    if(!last_.ok()) return out;
    for(const auto& v:values) {
        const auto o=v.toObject(); SessionRecord r; r.id=o["id"].toString().toStdString(); r.startedAtUtc=o["startedAtUtc"].toString().toStdString();
        QJsonObject d; last_=sessions_.loadSession(o["id"].toString(),d); if(!last_.ok()) return {};
        r.videoPath=d["videoPath"].toString().toStdString(); r.durationMs=d["legacyDurationMs"].toInteger(); out.push_back(r);
    }
    return out;
}
Result DataManager::loadSession(const std::string& id,SessionRecord& out) const {
    QJsonObject d; last_=sessions_.loadSession(QString::fromStdString(id),d); if(!last_.ok()) return result(last_);
    SessionRecord pending; pending.id=id; pending.startedAtUtc=d["startedAtUtc"].toString().toStdString();
    pending.videoPath=d["videoPath"].toString().toStdString(); pending.durationMs=d["legacyDurationMs"].toInteger();
    for(const auto& v:d["poses"].toArray()) {
        const auto o=v.toObject(); const auto angles=o["anglesDeg"].toObject(); PoseResult p;
        p.sessionId=id; p.frameId=o["sourceFrameId"].toInteger(); p.timestampMs=o["timestampMs"].toInteger();
        AngleSample* fields[]={&p.leftKnee,&p.rightKnee,&p.leftHip,&p.rightHip,&p.trunk,&p.leftElbow,&p.rightElbow};
        for(int i=0;i<7;++i) { const auto a=angles[QLatin1String(names[i])]; fields[i]->valid=a.isDouble(); fields[i]->degrees=a.toDouble(); }
        pending.poses.push_back(p);
    }
    // Reuse the engine rather than restoring untrusted caller-supplied cached metrics.
    pending.metrics=AnalysisEngine().analyze(pending.poses).metrics;
    out=std::move(pending); return {};
}
Result DataManager::saveConfig(const AppConfig& c) {
    if(c.schemaVersion!=1) return {Status::InvalidArgument,"Unsupported config version"};
    quint64 mask=0;
    for(int k:c.pose.enabledKeypoints) { if(k<0 || k>32) return {Status::InvalidArgument,"Keypoint outside 0..32"}; mask|=1ull<<k; }
    return configResult(configs_.update({{"pose",QJsonObject{{"model",QString::fromStdString(c.pose.model)},
        {"confidenceThreshold",c.pose.confidenceThreshold},{"nmsThreshold",c.pose.nmsThreshold},
        {"smoothingAlpha",c.pose.smoothing},{"keypointMask",QString::number(mask)}}},
        {"settings",QJsonObject{{"savePath",QString::fromStdString(c.storageDirectory)}}}}));
}
AppConfig DataManager::loadConfig() const {
    QJsonObject d; const auto loaded=configs_.load(d);
    if(loaded.status==ConfigStatus::NotFound) d=ConfigStore::defaults();
    else if(!loaded.ok()) { last_={StoreStatus::IoError,loaded.message}; return {}; }
    const auto p=d["pose"].toObject(); AppConfig out;
    out.pose.model=p["model"].toString().toStdString(); out.pose.confidenceThreshold=p["confidenceThreshold"].toDouble();
    out.pose.nmsThreshold=p["nmsThreshold"].toDouble(); out.pose.smoothing=p["smoothingAlpha"].toDouble();
    const auto mask=p["keypointMask"].toString().toULongLong(nullptr,0);
    for(int i=0;i<33;++i) if(mask&(1ull<<i)) out.pose.enabledKeypoints.push_back(i);
    out.storageDirectory=d["settings"].toObject()["savePath"].toString().toStdString(); last_={}; return out;
}
Result DataManager::resetConfig() { return configResult(configs_.reset()); }
Result DataManager::exportCsv(const std::string& id,const std::string& path) const {
    last_=sessions_.exportCsv(QString::fromStdString(id),QString::fromStdString(path)); return result(last_);
}
Result DataManager::exportReport(const std::string& id,const std::string& path,ReportFormat f) const {
    const auto format=f==ReportFormat::Html?"html":f==ReportFormat::Markdown?"markdown":"pdf";
    last_=sessions_.exportReport(QString::fromStdString(id),QString::fromStdString(path),format); return result(last_);
}
}
