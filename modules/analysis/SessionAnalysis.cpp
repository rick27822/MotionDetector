#include "SessionStore.h"
#include "AnalysisEngine.h"
#include <QJsonArray>
#include <QHash>
namespace motion {
StoreResult calculateSessionMetrics(const QJsonObject& doc,const QJsonObject& rule,QJsonObject& out) {
    AnalysisConfig config;
    if(!rule.isEmpty()) {
        if(!rule.value("enabled").isBool()) return {StoreStatus::InvalidData,"评分规则必须声明enabled"};
        config.quality.enabled=rule.value("enabled").toBool();
        if(config.quality.enabled) {
            // This call enables only the engineering rule. Approval is a team process, not inferred here.
            if(rule.value("version").toString().trimmed().isEmpty())
                return {StoreStatus::InvalidData,"启用规则必须指定版本"};
            const char* keys[]={"targetRomDeg","trunkLimitDeg","romWeight","symmetryWeight","trunkWeight","gradeA","gradeB"};
            for(const auto k:keys) if(!rule.value(QLatin1String(k)).isDouble())
                return {StoreStatus::InvalidData,"启用规则须提供完整数值参数"};
            config.quality.version=rule.value("version").toString().toStdString();
            config.quality.targetRomDeg=rule["targetRomDeg"].toDouble();
            config.quality.trunkLimitDeg=rule["trunkLimitDeg"].toDouble();
            config.quality.romWeight=rule["romWeight"].toDouble();
            config.quality.symmetryWeight=rule["symmetryWeight"].toDouble();
            config.quality.trunkWeight=rule["trunkWeight"].toDouble();
            config.quality.gradeA=rule["gradeA"].toDouble(); config.quality.gradeB=rule["gradeB"].toDouble();
        }
    }
    const auto frames=doc["frames"].toArray(),poses=doc["poses"].toArray();
    QHash<qint64,QJsonObject> byId;
    for(const auto& v:poses) { const auto p=v.toObject(); byId.insert(p["sourceFrameId"].toInteger(),p); }
    std::vector<PoseResult> sequence;
    int ambiguousTimeFrames=0;
    const char* channels[]={"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow","rightElbow"};
    for(const auto& v:frames) {
        const auto f=v.toObject(); PoseResult p;
        p.sessionId=doc["sourceSessionId"].toString().toStdString();
        p.frameId=f["sourceFrameId"].toInteger(); p.timestampMs=f["timestampMs"].toInteger();
        // Full pose is authoritative, including detected=false and empty angles.
        const auto id=f["sourceFrameId"].toInteger();
        const auto angles=byId.contains(id) ? byId[id]["anglesDeg"].toObject() : f["anglesDeg"].toObject();
        AngleSample* fields[]={&p.leftKnee,&p.rightKnee,&p.leftHip,&p.rightHip,&p.trunk,&p.leftElbow,&p.rightElbow};
        for(int i=0;i<7;++i) { const auto a=angles.value(QLatin1String(channels[i])); fields[i]->valid=a.isDouble(); fields[i]->degrees=a.toDouble(); }
        if(!sequence.empty() && sequence.back().timestampMs==p.timestampMs) {
            // No ordering within a rounded millisecond can be inferred. Retain all
            // source frames in storage/export, but invalidate the entire group for
            // derivatives and cycle detection. Never manufacture a +1ms timestamp.
            if(sequence.back().frameId>=0) ++ambiguousTimeFrames;
            ++ambiguousTimeFrames;
            auto& previous=sequence.back();
            previous.frameId=-1;
            previous.leftKnee.valid=previous.rightKnee.valid=previous.leftHip.valid=false;
            previous.rightHip.valid=previous.trunk.valid=previous.leftElbow.valid=previous.rightElbow.valid=false;
        } else sequence.push_back(p);
    }
    const auto result=AnalysisEngine(config).analyze(sequence);
    if(result.result.status==Status::InvalidArgument) return {StoreStatus::InvalidData,QString::fromStdString(result.result.message)};
    const auto& m=result.metrics;
    QJsonArray cycles;
    for(const auto& c:m.cycles) cycles.append(QJsonObject{{"startMs",qint64(c.startMs)},{"endMs",qint64(c.endMs)},
        {"minKneeDeg",c.kneeMinDeg},{"maxKneeDeg",c.kneeMaxDeg},{"romDeg",c.kneeRomDeg}});
    out={{"valid",m.valid},{"repCount",qint64(m.cycles.size())},{"ruleVersion",QString::fromStdString(m.ruleVersion)},
        {"grade",m.qualityScoreAvailable?QString::fromStdString(m.grade):QString("未评分")},
        {"maximum",m.valid?QJsonValue(m.kneeMaxDeg):QJsonValue()},
        {"minimum",m.valid?QJsonValue(m.kneeMinDeg):QJsonValue()},
        {"rom",m.valid?QJsonValue(m.kneeRomDeg):QJsonValue()},
        {"peakSpeed",m.angularSpeedAvailable?QJsonValue(m.peakAngularSpeedDegPerSec):QJsonValue()},
        {"symmetry",m.symmetryAvailable?QJsonValue(m.symmetryScore):QJsonValue()},
        {"qualityScore",m.qualityScoreAvailable?QJsonValue(m.qualityScore):QJsonValue()},
        {"cycles",cycles},{"engineeringRuleEnabled",config.quality.enabled},
        {"ambiguousTimeFrames",ambiguousTimeFrames},
        {"analysisTimePolicy","capture-ms; repeated-ms groups treated as missing"}};
    return {};
}
}
