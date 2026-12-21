#include "SessionStore.h"
#include "AnalysisEngine.h"
#include "SessionObservations.h"
#include "ActionScoring.h"
#include <QJsonArray>
#include <QHash>
namespace motion {
StoreResult calculateSessionMetrics(const QJsonObject& doc,const QJsonObject& rule,QJsonObject& out) {
    AnalysisConfig config;
    config.exercise = exerciseFromId(doc["actionType"].toString().toStdString());
    config.standingDeg = topAngle(config.exercise);
    config.bottomDeg = bottomAngle(config.exercise);
    const bool pushUp = config.exercise == Exercise::PushUp;
    const bool lunge = isLunge(config.exercise);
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
    const auto frames=doc["frames"].toArray();
    const SessionObservations observations(doc);
    QHash<qint64,int> timestampCounts;
    for(const auto& v:frames) ++timestampCounts[v.toObject()["timestampMs"].toInteger()];
    std::vector<PoseResult> sequence;
    int ambiguousTimeFrames=0, unprocessedFrames=0;
    const char* channels[]={"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow","rightElbow"};
    for(const auto& v:frames) {
        const auto f=v.toObject(); PoseResult p;
        p.sessionId=doc["sourceSessionId"].toString().toStdString();
        p.frameId=f["sourceFrameId"].toInteger(); p.timestampMs=f["timestampMs"].toInteger();
        if(timestampCounts[p.timestampMs]>1) {
            if(sequence.empty() || sequence.back().timestampMs!=p.timestampMs) {
                p.frameId=-1;
                sequence.push_back(p);
                ambiguousTimeFrames+=timestampCounts[p.timestampMs];
            }
            continue;
        }
        const auto observation=observations.at(f);
        if(!observation.observed) { ++unprocessedFrames; continue; }
        const auto angles=observation.angles;
        AngleSample* fields[]={&p.leftKnee,&p.rightKnee,&p.leftHip,&p.rightHip,&p.trunk,&p.leftElbow,&p.rightElbow};
        for(int i=0;i<7;++i) { const auto a=angles.value(QLatin1String(channels[i])); fields[i]->valid=a.isDouble(); fields[i]->degrees=a.toDouble(); }
        sequence.push_back(p);
    }
    const auto result=AnalysisEngine(config).analyze(sequence);
    if(result.result.status==Status::InvalidArgument) return {StoreStatus::InvalidData,QString::fromStdString(result.result.message)};
    const auto& m=result.metrics;
    QJsonArray cycles;
    for(const auto& c:m.cycles) cycles.append(QJsonObject{{"startMs",qint64(c.startMs)},{"endMs",qint64(c.endMs)},
        {lunge?"minFrontKneeDeg":pushUp?"minElbowDeg":"minKneeDeg",c.kneeMinDeg},
        {lunge?"maxFrontKneeDeg":pushUp?"maxElbowDeg":"maxKneeDeg",c.kneeMaxDeg},{"romDeg",c.kneeRomDeg}});
    out={{"valid",m.valid},{"repCount",qint64(m.cycles.size())},{"ruleVersion",QString::fromStdString(m.ruleVersion)},
        {"grade",m.qualityScoreAvailable?QString::fromStdString(m.grade):QString("未评分")},
        {"maximum",m.valid?QJsonValue(m.kneeMaxDeg):QJsonValue()},
        {"minimum",m.valid?QJsonValue(m.kneeMinDeg):QJsonValue()},
        {"rom",m.valid?QJsonValue(m.kneeRomDeg):QJsonValue()},
        {"peakSpeed",m.angularSpeedAvailable?QJsonValue(m.peakAngularSpeedDegPerSec):QJsonValue()},
        {"symmetry",m.symmetryAvailable?QJsonValue(m.symmetryScore):QJsonValue()},
        {"qualityScore",m.qualityScoreAvailable?QJsonValue(m.qualityScore):QJsonValue()},
        {"cycles",cycles},{"engineeringRuleEnabled",config.exercise == Exercise::Squat && config.quality.enabled},
        {"ambiguousTimeFrames",ambiguousTimeFrames},
        {"unprocessedFrames",unprocessedFrames},
        {"analysisSamplingPolicy","observed poses; unsampled video frames skipped; invalid poses interrupt"},
        {"analysisTimePolicy","capture-ms; repeated-ms groups treated as missing"}};
    if(doc.contains("actionScoringRule")) {
        QJsonObject scoring;
        const auto scored=calculateActionScores(doc,doc["actionScoringRule"].toObject(),scoring);
        if(!scored.ok())return scored;
        out["scoring"]=scoring;
    }
    return {};
}
}
