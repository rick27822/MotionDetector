#include "SessionStore.h"
#include "SessionObservations.h"
#include "ActionScoring.h"
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QStringList>
namespace motion {
namespace {
QStringList names() { return {"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow",
    "rightElbow","leftShoulder","rightShoulder","neck","leftAnkle","rightAnkle"}; }
QString csvText(QString s) {
    if(!s.isEmpty() && QString("=+-@\t\r").contains(s.front())) s.prepend(QChar(0x27));
    s.replace("\"","\"\""); return "\""+s+"\"";
}
StoreResult writeFile(const QString& path,const QByteArray& data,const QJsonObject& d,const QString& databaseDirectory) {
    if(path.trimmed().isEmpty()) return {StoreStatus::InvalidData,"导出路径为空"};
    auto resolved=[](const QString& p) { const auto f=QFileInfo(p); return f.canonicalFilePath().isEmpty()?f.absoluteFilePath():f.canonicalFilePath(); };
    const auto target=resolved(path);
    if(target==resolved(QDir(databaseDirectory).filePath("sessions.sqlite")))
        return {StoreStatus::InvalidData,"导出路径不能覆盖会话数据库"};
    // Export must never replace the source video or frame index.
    for(const char* k:{"videoPath","frameIndexPath","recordingManifestPath"})
        if(!d[QLatin1String(k)].toString().isEmpty() && resolved(d[QLatin1String(k)].toString())==target)
            return {StoreStatus::InvalidData,"导出路径不能覆盖源录像或索引"};
    QSaveFile f(path); f.setDirectWriteFallback(false);
    if(!f.open(QIODevice::WriteOnly)) return {StoreStatus::IoError,f.errorString()};
    if(f.write(data)!=data.size()) { f.cancelWriting(); return {StoreStatus::IoError,"导出写入不完整"}; }
    if(!f.commit()) return {StoreStatus::IoError,f.errorString()};
    return {};
}
QHash<qint64,QJsonObject> posesById(const QJsonObject& d) {
    QHash<qint64,QJsonObject> result;
    for(const auto& v:d["poses"].toArray()) { auto p=v.toObject(); result.insert(p["sourceFrameId"].toInteger(),p); }
    return result;
}
QString metric(const QJsonObject& m,const char* key,const QString& unit={}) {
    const auto v=m.value(QLatin1String(key)); return v.isDouble()?QString::number(v.toDouble(),'f',3)+unit:QString("暂无结果");
}
QString curveSvg(const QJsonObject& d) {
    const auto frames=d["frames"].toArray();
    const SessionObservations observations(d);
    const double maxPts=qMax(1.0,frames.last().toObject()["pts"].toDouble());
    const auto exercise=exerciseFromId(d["actionType"].toString().toStdString());
    const bool pushUp=exercise==Exercise::PushUp;
    const bool rightLead=exercise==Exercise::LungeRight;
    const char *channel=pushUp?"leftElbow":rightLead?"rightKnee":"leftKnee";
    const QString joint=isLunge(exercise)?(rightLead?"前膝（右）":"前膝（左）"):pushUp?"左肘":"左膝";
    QString svg="<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 800 260' role='img' aria-label='"+joint+"角度随视频时间变化'><rect width='800' height='260' fill='#f6f6f6'/>";
    QString segment;
    const auto base=d["timeBase"].toArray();
    const double ticksToMs=1000*base[0].toDouble()/base[1].toDouble();
    double previousPts=-1;
    auto flush=[&] { if(!segment.isEmpty()) { svg+="<polyline fill='none' stroke='#007d92' stroke-width='2' points='"+segment+"'/>"; segment.clear(); } };
    for(const auto& v:frames) {
        const auto f=v.toObject();
        const auto observation=observations.at(f);
        if(!observation.observed) continue;
        const auto angles=observation.angles;
        if(!angles[channel].isDouble()) { flush(); continue; }
        const double pts=f["pts"].toDouble();
        if(previousPts>=0 && (pts-previousPts)*ticksToMs>500) flush();
        const auto x=QString::number(30+740*pts/maxPts,'f',2);
        const auto y=QString::number(220-200*angles[channel].toDouble()/180,'f',2);
        segment+=x+","+y+" ";
        svg+="<circle cx='"+x+"' cy='"+y+"' r='2' fill='#007d92'/>";
        previousPts=pts;
    }
    flush();
    const double duration=frames.last().toObject()["pts"].toDouble()*base[0].toDouble()/base[1].toDouble();
    return svg+"<text x='30' y='250'>视频时间 0–"+QString::number(duration,'f',2)+" 秒；"+joint+" 0–180°，缺失段不连线</text></svg>";
}
}
StoreResult SessionStore::exportCsv(const QString& id,const QString& path) const {
    QJsonObject d; auto loaded=loadSession(id,d); if(!loaded.ok()) return loaded;
    const auto byId=posesById(d); const auto base=d["timeBase"].toArray();
    QByteArray csv="\xEF\xBB\xBF";
    csv+="session_id,source_session_id,source_kind,source_frame_id,capture_timestamp_ms,video_pts,video_time_ms,pose_present,keypoints_available";
    for(const auto& name:names()) csv+=(","+name+"_deg").toUtf8();
    csv+="\n";
    for(const auto& v:d["frames"].toArray()) {
        const auto f=v.toObject(); const auto frame=f["sourceFrameId"].toInteger();
        const auto p=byId.value(frame); const auto angles=byId.contains(frame)?p["anglesDeg"].toObject():f["anglesDeg"].toObject();
        QStringList cells={csvText(id),csvText(d["sourceSessionId"].toString()),csvText(d["sourceKind"].toString()),
            QString::number(frame),QString::number(f["timestampMs"].toInteger()),QString::number(f["pts"].toInteger()),
            QString::number(f["pts"].toDouble()*base[0].toDouble()/base[1].toDouble()*1000,'f',3),
            byId.contains(frame)?"1":"0",p["keypointsAvailable"].toBool()?"1":"0"};
        for(const auto& n:names()) cells.append(angles[n].isDouble()?QString::number(angles[n].toDouble(),'f',6):QString());
        csv+=cells.join(',').toUtf8()+"\n";
    }
    return writeFile(path,csv,d,directory_);
}
StoreResult SessionStore::exportReport(const QString& id,const QString& path,const QString& format) const {
    if(format!="html" && format!="markdown") return {StoreStatus::UnsupportedFormat,"本版本支持HTML和Markdown，未实现PDF"};
    QJsonObject d; auto loaded=loadSession(id,d); if(!loaded.ok()) return loaded;
    const auto m=d["metrics"].toObject();
    const auto scoring=m["scoring"].toObject();
    const auto exercise=exerciseFromId(d["actionType"].toString().toStdString());
    const bool lunge=isLunge(exercise), pushUp=exercise==Exercise::PushUp;
    const QString action=exerciseName(exercise);
    const QString joint=lunge?"前膝":pushUp?"左肘":"左膝";
    const int complete=scoring.isEmpty()?m["repCount"].toInt():scoring["completeCycles"].toInt();
    const auto displayedGrade=scoring.isEmpty()?m["grade"].toString():scoring["grade"].toString();
    const auto displayedScore=scoring.isEmpty()?metric(m,"qualityScore"):metric(scoring,"total");
    QString content;
    if(format=="html") {
        content="<!doctype html><html lang='zh-CN'><meta charset='utf-8'><title>动作分析报告</title>"
            "<style>body{font:16px sans-serif;max-width:960px;margin:40px auto;line-height:1.7}svg{width:100%}td{padding:5px 20px}</style>"
            "<h1>"+d["name"].toString().toHtmlEscaped()+"</h1><p>会话："+id.toHtmlEscaped()+
            "；动作："+action+"；来源："+d["sourceKind"].toString().toHtmlEscaped()+"；规则："+m["ruleVersion"].toString().toHtmlEscaped()+"</p>"
            "<p>本报告描述输入数据。工程评分未经过真人标注验证，来源为synthetic或external-unverified时不能作为真人识别验收证据。</p><table>";
        if(m["ambiguousTimeFrames"].toInt()>0)
            content+="<caption>同一采集毫秒内的帧组按缺失处理，避免虚假角速度或计次；原始帧保留于CSV。</caption>";
        QList<QPair<QString,QString>> rows={{"完整次数",QString::number(complete)},
            {"最大"+joint+"角",metric(m,"maximum","°")},{joint+"ROM",metric(m,"rom","°")},
            {"峰值角速度",metric(m,"peakSpeed","°/s")},
            {scoring.isEmpty()?(lunge?"质量分":"旧试验质量分（0–10）"):"工程总分（0–100）",displayedScore},{"等级",displayedGrade}};
        if (!lunge) rows.insert(4,{pushUp?"双肘ROM对称性（0–1）":"双膝ROM对称性（0–1）",metric(m,"symmetry")});
        for(const auto& row:rows)
            content+="<tr><td>"+row.first.toHtmlEscaped()+"</td><td>"+row.second.toHtmlEscaped()+"</td></tr>";
        content+="</table>"+curveSvg(d)+actionScoringHtml(m["scoring"].toObject())+"<p>建议：先核对有效采样、拍摄视角与完整动作周期。</p></html>";
    } else {
        // Escape raw names/IDs as HTML entities so Markdown renderers cannot interpret injected markup.
        content="# 动作分析报告\n\n会话："+id.toHtmlEscaped()+"\n\n来源："+d["sourceKind"].toString().toHtmlEscaped()+
            "\n\n动作："+action+"\n\n完整次数："+QString::number(complete)+
            "\n\n"+joint+"ROM："+metric(m,"rom","°")+
            "\n\n峰值角速度："+metric(m,"peakSpeed","°/s")+"\n\n评分："+displayedScore+
            "\n\n等级："+displayedGrade.toHtmlEscaped()+"\n\n规则版本："+m["ruleVersion"].toString().toHtmlEscaped()+
            "\n\n工程评分未经真人标注验证；完整图表见HTML报告。\n";
        if(m["ambiguousTimeFrames"].toInt()>0)
            content+="\n同一采集毫秒内的帧组按缺失处理；原始帧保留于CSV。\n";
        content+=actionScoringMarkdown(m["scoring"].toObject());
    }
    return writeFile(path,content.toUtf8(),d,directory_);
}
StoreResult SessionStore::exportScoresCsv(const QString& id,const QString& path) const {
    QJsonObject document; const auto loaded=loadSession(id,document);if(!loaded.ok())return loaded;
    const auto score=document["metrics"].toObject()["scoring"].toObject();
    if(score.isEmpty())return {StoreStatus::InvalidData,"请先计算动作评分"};
    const auto exercise=exerciseFromId(document["actionType"].toString().toStdString());
    const bool lunge=isLunge(exercise);
    QByteArray data="\xEF\xBB\xBF";
    data+="row_type,session_id,source_kind,rule_version,rule_hash,view,cycle,start_video_ms,end_video_ms,";
    data+=lunge ? "front_rom_deg,rear_rom_deg,rom_score,trunk_score,total_100,grade,reasons,advice,rule_json,front_leg\n"
                : "left_rom_deg,right_rom_deg,rom_score,symmetry_score,trunk_score,total_100,grade,reasons,advice,rule_json\n";
    const QStringList columns=lunge?QStringList{"index","startVideoMs","endVideoMs","frontRom","rearRom","romScore","trunkScore","total"}:
                                    QStringList{"index","startVideoMs","endVideoMs","leftRom","rightRom","romScore","symmetryScore","trunkScore","total"};
    auto row=[&](const QJsonObject &cycle,bool summary) {
        QStringList cells={summary?"session":"cycle",csvText(id),csvText(document["sourceKind"].toString()),
            csvText(score["version"].toString()),csvText(score["ruleHash"].toString()),csvText(score["view"].toString())};
        for(const auto &key:columns) {
            const auto v=cycle[key];cells.append(v.isDouble()?QString::number(v.toDouble(),'f',6):QString());
        }
        cells<<csvText(cycle["grade"].toString());
        QStringList reasons;for(const auto &v:cycle["reasons"].toArray())reasons<<v.toString();
        cells<<csvText(reasons.join(";"));
        QStringList advice;for(const auto &v:cycle["advice"].toArray())advice<<v.toString();cells<<csvText(advice.join(";"));
        cells<<csvText(QString::fromUtf8(QJsonDocument(score["rule"].toObject()).toJson(QJsonDocument::Compact)));
        if (lunge) cells<< (exercise==Exercise::LungeRight?"right":"left");
        data+=cells.join(',').toUtf8()+"\n";
    };
    row(score,true);for(const auto &v:score["cycles"].toArray())row(v.toObject(),false);
    return writeFile(path,data,document,directory_);
}
}
