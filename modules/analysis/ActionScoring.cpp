#include "ActionScoring.h"
#include "AnalysisEngine.h"
#include "SessionObservations.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace motion {
QJsonObject defaultActionScoringRule(Exercise exercise) {
    const bool lunge = isLunge(exercise);
    if (lunge || exercise == Exercise::PushUp) {
        auto rule = defaultActionScoringRule();
        rule["version"] = lunge ? "lunge-trial-v1" : "push-up-trial-v1";
        rule["standingDeg"] = topAngle(exercise);
        rule["bottomDeg"] = bottomAngle(exercise);
        rule["targetRomDeg"] = lunge ? 55 : 65;
        rule["trunkBadDeg"] = lunge ? 45 : 35;
        rule["romWeight"] = 60;
        rule["symmetryWeight"] = 0;
        rule["trunkWeight"] = 40;
        if (lunge) rule["rearBottomDeg"] = lungeRearBottomDeg;
        return rule;
    }
    return {{"version","squat-trial-v0.2"},{"view","unconfirmed"},{"targetRomDeg",90},
        {"symmetryGood",0.10},{"symmetryBad",0.30},{"trunkGoodDeg",10},{"trunkBadDeg",45},
        {"romWeight",50},{"symmetryWeight",30},{"trunkWeight",20},{"gradeA",80},{"gradeB",60},
        {"standingDeg",160},{"bottomDeg",120},{"minCycleMs",500},{"maxGapMs",500},
        {"frontStandingRatio",0.85},{"frontBottomRatio",0.60},{"experimental",true}};
}
StoreResult normalizeActionScoringRule(const QJsonObject &input, QJsonObject &rule) {
    const bool pushUp = input["version"] == "push-up-trial-v1";
    const bool lunge = input["version"] == "lunge-trial-v1";
    const bool useSymmetry = !pushUp && !lunge;
    auto r=defaultActionScoringRule(lunge ? Exercise::LungeLeft : pushUp ? Exercise::PushUp : Exercise::Squat);
    for(auto i=input.begin();i!=input.end();++i) {
        if(!r.contains(i.key())) return {StoreStatus::InvalidData,"未知评分参数："+i.key()};
        r[i.key()]=i.value();
    }
    const QStringList views = useSymmetry ? QStringList{"unconfirmed", "side", "oblique", "front"}
                                         : QStringList{"unconfirmed", "side", "oblique"};
    if((useSymmetry && r["version"]!="squat-trial-v0.2") || r["experimental"]!=true ||
       !views.contains(r["view"].toString()))
        return {StoreStatus::InvalidData,"评分版本或拍摄视角无效"};
    auto number=[&](const char *key,double low,double high) {
        const auto v=r[QLatin1String(key)]; return v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble()>=low && v.toDouble()<=high;
    };
    if(!number("targetRomDeg",1,180) || !number("symmetryGood",0,.99) || !number("symmetryBad",.01,1) ||
       !number("trunkGoodDeg",0,89) || !number("trunkBadDeg",1,90) ||
       !number("romWeight",.01,100) || !number("symmetryWeight",useSymmetry?.01:0,useSymmetry?100:0) || !number("trunkWeight",.01,100) ||
       (lunge && r["rearBottomDeg"] != lungeRearBottomDeg) ||
       !number("gradeA",1,100) || !number("gradeB",0,99) || !number("standingDeg",1,180) ||
       !number("bottomDeg",0,179) || !number("minCycleMs",0,10000) || !number("maxGapMs",1,5000) ||
       !number("frontStandingRatio",.1,1) || !number("frontBottomRatio",.01,.99) ||
       r["symmetryGood"].toDouble()>=r["symmetryBad"].toDouble() ||
       r["trunkGoodDeg"].toDouble()>=r["trunkBadDeg"].toDouble() ||
       r["gradeB"].toDouble()>=r["gradeA"].toDouble() ||
       r["bottomDeg"].toDouble()>=r["standingDeg"].toDouble() ||
       r["frontBottomRatio"].toDouble()>=r["frontStandingRatio"].toDouble())
        return {StoreStatus::InvalidData,"评分参数范围或顺序无效，请检查阈值、权重和等级"};
    rule=r; return {};
}
QString actionScoringReason(const QString &code) {
    static const QHash<QString,QString> reasons={
        {"VIEW_NOT_SELECTED","请先选择拍摄视角"},{"NO_COMPLETE_CYCLE","没有检测到完整的站立—下蹲—站立周期"},
        {"NO_PUSH_UP_CYCLE","没有检测到完整的伸肘—下放—推起周期"},
        {"NO_LUNGE_CYCLE","没有检测到符合前后膝角度阈值的完整弓步蹲"},
        {"MISSING_LUNGE_ANGLE","周期内缺少前后膝角度或躯干倾角"},
        {"MISSING_PUSH_UP_ANGLE","周期内缺少左肘或左髋角度"},
        {"FRONT_VIEW_LIMIT","正面二维角度不适合评估蹲深和躯干控制，仅提供观测一致性分项"},
        {"FRONT_REQUIRES_KEYPOINTS","正面辅助计次需要有效髋、膝、踝关键点及站立校准"},
        {"MISSING_ANGLE","周期内存在缺失的双膝或躯干角度"},{"GAP_EXCEEDED","周期内采样间隔超过允许值"},
        {"INSUFFICIENT_MOTION","配对角度样本或运动幅度不足"}};
    return reasons.value(code,code);
}
namespace {
struct Row { PoseResult pose; QJsonObject full; qint64 videoMs=0; };
bool usable(const AngleSample &a,double high=180) { return a.valid && std::isfinite(a.degrees) && a.degrees>=0 && a.degrees<=high; }
QString grade(double value,const QJsonObject &rule) { return value>=rule["gradeA"].toDouble()?"A":value>=rule["gradeB"].toDouble()?"B":"C"; }
void reason(QJsonArray &reasons,const QString &code) { if(!reasons.contains(code)) reasons.append(code); }
QString reasonsText(const QJsonArray &a) { QStringList text; for(const auto &v:a) text<<actionScoringReason(v.toString()); return text.join("；"); }
double limited(double v) { return std::clamp(v,0.0,100.0); }
QJsonValue mean(const QVector<double> &v) { if(v.isEmpty()) return QJsonValue(); double sum=0;for(double n:v)sum+=n;return sum/v.size(); }
QString scoreText(const QJsonValue &v) { return v.isDouble()?QString::number(v.toDouble(),'f',1):QString("未评分"); }
bool frontHeight(const Row &row,double &height) {
    const auto k=row.full["keypoints"].toArray();
    if(!row.full["detected"].toBool() || k.size()!=33) return false;
    for(int index:{23,24,25,26,27,28}) {
        const auto p=k[index].toObject(); const double y=p["y"].toDouble(-1);
        if(!p["valid"].toBool() || !std::isfinite(y) || y<0 || y>1) return false;
    }
    height=(k[27].toObject()["y"].toDouble()+k[28].toObject()["y"].toDouble()-
            k[23].toObject()["y"].toDouble()-k[24].toObject()["y"].toDouble())/2;
    return height>1e-4;
}
}
StoreResult calculateActionScores(const QJsonObject &doc,const QJsonObject &input,QJsonObject &out) {
    const auto exercise = exerciseFromId(doc["actionType"].toString().toStdString());
    const bool pushUp = exercise == Exercise::PushUp;
    const bool lunge = isLunge(exercise);
    const bool rightLead = exercise == Exercise::LungeRight;
    auto requested = input;
    const auto expectedVersion = defaultActionScoringRule(exercise)["version"].toString();
    if (!requested.contains("version")) requested["version"] = expectedVersion;
    QJsonObject rule; const auto checked=normalizeActionScoringRule(requested,rule); if(!checked.ok()) return checked;
    if (rule["version"] != expectedVersion) return {StoreStatus::InvalidData,"评分规则与会话动作不匹配"};
    const auto frames=doc["frames"].toArray(),base=doc["timeBase"].toArray();
    if(frames.isEmpty() || base.size()!=2 || base[1].toDouble()<=0) return {StoreStatus::InvalidData,"评分缺少录像帧或时间基准"};
    SessionObservations observations(doc); QHash<qint64,QJsonObject> poses; QHash<qint64,int> timeCounts;
    for(const auto &v:doc["poses"].toArray()) { const auto p=v.toObject();poses[p["sourceFrameId"].toInteger()]=p; }
    for(const auto &v:frames) ++timeCounts[v.toObject()["timestampMs"].toInteger()];
    QVector<Row> rows; std::vector<PoseResult> sequence;
    for(const auto &v:frames) {
        const auto f=v.toObject(); const auto observed=observations.at(f);
        const auto ms=f["timestampMs"].toInteger();
        const bool ambiguous=timeCounts[ms]>1;
        if(ambiguous && !rows.isEmpty() && rows.last().pose.timestampMs==ms) continue;
        if(!ambiguous && !observed.observed) continue;
        Row row; row.pose.timestampMs=ms; row.pose.frameId=f["sourceFrameId"].toInteger();
        row.pose.sessionId=doc["sourceSessionId"].toString().toStdString();
        row.videoMs=qRound64(f["pts"].toDouble()*base[0].toDouble()/base[1].toDouble()*1000);
        if(!ambiguous) {
            row.full=poses.value(row.pose.frameId);
            const auto a=observed.angles;
            row.pose.leftKnee={a["leftKnee"].toDouble(),a["leftKnee"].isDouble()};
            row.pose.rightKnee={a["rightKnee"].toDouble(),a["rightKnee"].isDouble()};
            row.pose.trunk={a["trunk"].toDouble(),a["trunk"].isDouble()};
            row.pose.leftElbow={a["leftElbow"].toDouble(),a["leftElbow"].isDouble()};
            row.pose.rightElbow={a["rightElbow"].toDouble(),a["rightElbow"].isDouble()};
            row.pose.leftHip={a["leftHip"].toDouble(),a["leftHip"].isDouble()};
        }
        if(!rows.isEmpty() && ms<=rows.last().pose.timestampMs) return {StoreStatus::InvalidData,"评分时间戳必须递增"};
        sequence.push_back(row.pose); rows.append(row);
    }
    AnalysisConfig config; config.standingDeg=rule["standingDeg"].toDouble();config.bottomDeg=rule["bottomDeg"].toDouble();
    config.exercise = exercise;
    config.minCycleMs=qRound64(rule["minCycleMs"].toDouble());config.maxGapMs=qRound64(rule["maxGapMs"].toDouble());
    QVector<QPair<int,int>> cycles; const auto view=rule["view"].toString(); bool frontCalibrated=false;
    if(view=="front") {
        int standing=-1; bool lowered=false; double baseline=0; qint64 last=-1;
        for(int i=0;i<rows.size();++i) {
            const auto &row=rows[i];double height=0;
            if(!frontHeight(row,height)) { standing=-1;lowered=false;continue; }
            if(last>=0 && row.pose.timestampMs-last>config.maxGapMs) { standing=-1;lowered=false; }
            last=row.pose.timestampMs;
            if(baseline==0) {
                if(!usable(row.pose.leftKnee) || !usable(row.pose.rightKnee) ||
                   row.pose.leftKnee.degrees<config.standingDeg || row.pose.rightKnee.degrees<config.standingDeg) continue;
                baseline=height;
                frontCalibrated=true;
            }
            const double ratio=height/baseline;
            if(ratio>=rule["frontStandingRatio"].toDouble()) {
                if(lowered && standing>=0 && row.pose.timestampMs-rows[standing].pose.timestampMs>=config.minCycleMs)
                    cycles.append({standing,i});
                baseline=std::max(baseline,height);standing=i;lowered=false;
            } else if(standing>=0 && ratio<=rule["frontBottomRatio"].toDouble()) lowered=true;
        }
    } else {
        const auto analysis=AnalysisEngine(config).analyze(sequence);
        for(const auto &cycle:analysis.metrics.cycles) {
            const auto find=[&](qint64 ms) {return std::lower_bound(rows.cbegin(),rows.cend(),ms,[](const Row &r,qint64 t){return r.pose.timestampMs<t;});};
            const auto first=find(cycle.startMs),last=find(cycle.endMs);
            if(first!=rows.cend() && last!=rows.cend() && first<last && first->pose.timestampMs==cycle.startMs && last->pose.timestampMs==cycle.endMs)
                cycles.append({int(first-rows.cbegin()),int(last-rows.cbegin())});
        }
    }
    QJsonArray results,sessionReasons; QVector<double> totals,romScores,symmetryScores,trunkScores;
    if(view=="unconfirmed") reason(sessionReasons,"VIEW_NOT_SELECTED");
    if(view=="front") { reason(sessionReasons,"FRONT_VIEW_LIMIT");if(!frontCalibrated)reason(sessionReasons,"FRONT_REQUIRES_KEYPOINTS"); }
    if(cycles.isEmpty())reason(sessionReasons,lunge?"NO_LUNGE_CYCLE":pushUp?"NO_PUSH_UP_CYCLE":"NO_COMPLETE_CYCLE");
    for(const auto &bounds:cycles) {
        const int first=bounds.first,last=bounds.second;
        bool allLeft=true,allRight=true,trunk=true,gap=false;
        double leftLo=180,leftHi=0,rightLo=180,rightHi=0,maxTrunk=0;
        int paired=0, leftCount=0;
        for(int i=first;i<=last;++i) {
            const auto &p=rows[i].pose;
            const auto left = pushUp ? p.leftElbow : rightLead ? p.rightKnee : p.leftKnee;
            const auto right = pushUp ? p.rightElbow : rightLead ? p.leftKnee : p.rightKnee;
            const bool both=usable(left)&&usable(right);
            allLeft=allLeft&&usable(left); allRight=allRight&&usable(right);
            const bool bodyAvailable=pushUp?usable(p.leftHip):usable(p.trunk,90);
            trunk=trunk&&bodyAvailable;
            if(both) ++paired;
            if(both || (pushUp && usable(left))) {
                ++leftCount;leftLo=std::min(leftLo,left.degrees);leftHi=std::max(leftHi,left.degrees);
            }
            if(both) { rightLo=std::min(rightLo,right.degrees);rightHi=std::max(rightHi,right.degrees); }
            if(bodyAvailable)maxTrunk=std::max(maxTrunk,pushUp?180-p.leftHip.degrees:p.trunk.degrees);
            if(i>first && p.timestampMs-rows[i-1].pose.timestampMs>config.maxGapMs)gap=true;
        }
        QJsonArray why,advice;QJsonValue rom,symmetry,trunkPart,total,difference;
        const double leftRom=leftHi-leftLo,rightRom=rightHi-rightLo;
        const bool bothSides=allLeft&&allRight;
        if(pushUp ? (!allLeft || !trunk) : (!bothSides || (view!="front" && !trunk)))
            reason(why,lunge?"MISSING_LUNGE_ANGLE":pushUp?"MISSING_PUSH_UP_ANGLE":"MISSING_ANGLE");
        if(gap)reason(why,"GAP_EXCEEDED");
        if(pushUp ? (leftCount<3 || leftRom<=1e-6) : (paired<3 || std::max(leftRom,rightRom)<=1e-6))
            reason(why,"INSUFFICIENT_MOTION");
        if(view=="front")reason(why,"FRONT_VIEW_LIMIT");
        if(view=="unconfirmed")reason(why,"VIEW_NOT_SELECTED");
        if(!lunge && bothSides && !gap && paired>=3 && std::max(leftRom,rightRom)>1e-6) {
            const double d=std::abs(leftRom-rightRom)/std::max(leftRom,rightRom);difference=d;
            symmetry=limited(100*(rule["symmetryBad"].toDouble()-d)/(rule["symmetryBad"].toDouble()-rule["symmetryGood"].toDouble()));
            symmetryScores.append(symmetry.toDouble());
        }
        const bool romAvailable = pushUp ? allLeft&&leftCount>=3&&leftRom>1e-6 :
                                  lunge ? bothSides&&paired>=3&&leftRom>1e-6 : symmetry.isDouble();
        if(!gap && view!="front" && romAvailable) {
            rom=limited(100*leftRom/rule["targetRomDeg"].toDouble());romScores.append(rom.toDouble());
        }
        if(trunk && !gap && view!="front") {
            trunkPart=limited(100*(rule["trunkBadDeg"].toDouble()-maxTrunk)/(rule["trunkBadDeg"].toDouble()-rule["trunkGoodDeg"].toDouble()));
            trunkScores.append(trunkPart.toDouble());
        }
        if(why.isEmpty() && rom.isDouble() && (pushUp || lunge || symmetry.isDouble()) && trunkPart.isDouble()) {
            const double rw=rule["romWeight"].toDouble(),sw=rule["symmetryWeight"].toDouble(),tw=rule["trunkWeight"].toDouble();
            total=limited((rw*rom.toDouble()+sw*symmetry.toDouble()+tw*trunkPart.toDouble())/(rw+sw+tw));totals.append(total.toDouble());
        }
        if(rom.isDouble() && rom.toDouble()<80)
            advice.append(lunge?"前腿膝关节活动幅度低于参考目标，请核对前腿选择和下蹲幅度":
                          pushUp?"肘关节活动幅度低于参考目标，请核对机位和屈伸幅度":"观测幅度低于试验目标，请先核对机位和膝关节识别");
        if(symmetry.isDouble() && symmetry.toDouble()<80)advice.append("观测到双侧活动幅度差异，请核对遮挡及动作一致性");
        if(trunkPart.isDouble() && trunkPart.toDouble()<80)advice.append(pushUp?"肩、髋、膝的侧面连线偏离直线，请回看下放和推起时的髋部位置":"观测躯干倾角偏大，请核对拍摄角度和动作控制");
        for(const auto &r:why)reason(sessionReasons,r.toString());
        results.append(QJsonObject{{"index",results.size()+1},{"startMs",qint64(rows[first].pose.timestampMs)},
            {"endMs",qint64(rows[last].pose.timestampMs)},{"startVideoMs",rows[first].videoMs},{"endVideoMs",rows[last].videoMs},
            {lunge?"frontRom":"leftRom",(pushUp?allLeft:bothSides)?QJsonValue(leftRom):QJsonValue()},
            {lunge?"rearRom":"rightRom",bothSides?QJsonValue(rightRom):QJsonValue()},
            {"differenceRatio",difference},{pushUp?"maxBodyDeviationDeg":"maxTrunk",trunk?QJsonValue(maxTrunk):QJsonValue()},
            {"romScore",rom},{"symmetryScore",symmetry},{"trunkScore",trunkPart},{"total",total},
            {"grade",total.isDouble()?grade(total.toDouble(),rule):"未评分"},{"reasons",why},{"advice",advice}});
    }
    const auto total=mean(totals);
    out={{"version",rule["version"]},{"experimental",true},{"view",view},{"rule",rule},
        {"ruleHash",QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(rule).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex())},
        {"sourceKind",doc["sourceKind"]},{"completeCycles",cycles.size()},{"scoredCycles",totals.size()},
        {"unscoredCycles",cycles.size()-totals.size()},{"total",total},{"grade",total.isDouble()?grade(total.toDouble(),rule):"未评分"},
        {"romScore",mean(romScores)},{"symmetryScore",mean(symmetryScores)},{"trunkScore",mean(trunkScores)},
        {"cycles",results},{"reasons",sessionReasons},{"notice","工程试验参考；二维观测结果未经真人评分校准，不用于专业动作认证"}};
    if (exercise != Exercise::Squat) out["actionType"] = exerciseId(exercise);
    return {};
}
QString actionScoringHtml(const QJsonObject &s) {
    if(s.isEmpty())return "<h2>动作评分</h2><p>尚未计算工程试验评分。</p>";
    const bool lunge=isLunge(exerciseFromId(s["actionType"].toString().toStdString()));
    QString html="<h2>工程试验动作评分</h2><p>"+s["notice"].toString().toHtmlEscaped()+"</p><p>总分："+scoreText(s["total"])+
        " /100；等级："+s["grade"].toString().toHtmlEscaped()+QString("；完整周期%1，可评%2，未评%3。</p>").arg(s["completeCycles"].toInt()).arg(s["scoredCycles"].toInt()).arg(s["unscoredCycles"].toInt());
    const QString bodyLabel=s["actionType"]=="push-up"?"身体对齐":"躯干";
    html+="<p>"+reasonsText(s["reasons"].toArray()).toHtmlEscaped()+"</p><table><tr><th>次数</th><th>视频区间(s)</th>"+
          (lunge?"<th>前膝幅度</th>":"<th>幅度</th><th>一致性</th>")+"<th>"+bodyLabel+"</th><th>总分</th><th>等级</th><th>说明</th></tr>";
    const QStringList columns=lunge?QStringList{"romScore","trunkScore","total"}:
                                    QStringList{"romScore","symmetryScore","trunkScore","total"};
    for(const auto &v:s["cycles"].toArray()) { const auto c=v.toObject(); html+="<tr><td>"+QString::number(c["index"].toInt())+"</td><td>"+
        QString::number(c["startVideoMs"].toDouble()/1000,'f',2)+"–"+QString::number(c["endVideoMs"].toDouble()/1000,'f',2)+"</td>";
        for(const auto &key:columns)html+="<td>"+scoreText(c[key])+"</td>";
        html+="<td>"+c["grade"].toString().toHtmlEscaped()+"</td><td>"+reasonsText(c["reasons"].toArray()).toHtmlEscaped();
        for(const auto &a:c["advice"].toArray())html+=" "+a.toString().toHtmlEscaped();html+="</td></tr>";
    }
    return html+"</table><p>规则快照（含阈值、权重和视角）：</p><pre>"+QString::fromUtf8(QJsonDocument(s["rule"].toObject()).toJson()).toHtmlEscaped()+
        "</pre><p>规则摘要："+s["ruleHash"].toString().toHtmlEscaped()+"</p>";
}
QString actionScoringMarkdown(const QJsonObject &s) {
    if(s.isEmpty())return "\n## 动作评分\n\n尚未计算工程试验评分。\n";
    const bool lunge=isLunge(exerciseFromId(s["actionType"].toString().toStdString()));
    const QString bodyLabel=s["actionType"]=="push-up"?"身体对齐":"躯干";
    QString text="\n## 工程试验动作评分\n\n"+s["notice"].toString()+"\n\n总分："+scoreText(s["total"])+" /100；等级："+s["grade"].toString()+
        QString("；完整周期%1，可评%2，未评%3。\n\n").arg(s["completeCycles"].toInt()).arg(s["scoredCycles"].toInt()).arg(s["unscoredCycles"].toInt())+
        reasonsText(s["reasons"].toArray())+"\n\n|次数|视频区间(s)|"+
        (lunge?"前膝幅度|":"幅度|一致性|")+bodyLabel+"|总分|等级|说明|\n"+
        (lunge?"|---|---|---|---|---|---|---|\n":"|---|---|---|---|---|---|---|---|\n");
    const QStringList columns=lunge?QStringList{"romScore","trunkScore","total"}:
                                    QStringList{"romScore","symmetryScore","trunkScore","total"};
    for(const auto &v:s["cycles"].toArray()) { const auto c=v.toObject();text+="|"+QString::number(c["index"].toInt())+"|"+
        QString::number(c["startVideoMs"].toDouble()/1000,'f',2)+"–"+QString::number(c["endVideoMs"].toDouble()/1000,'f',2)+"|";
        for(const auto &key:columns)text+=scoreText(c[key])+"|";
        QStringList details;details<<reasonsText(c["reasons"].toArray());
        for(const auto &a:c["advice"].toArray())details<<a.toString();
        text+=c["grade"].toString()+"|"+details.join("；")+"|\n";
    }
    return text+"\n规则快照：\n\n```json\n"+QString::fromUtf8(QJsonDocument(s["rule"].toObject()).toJson())+"```\n\n规则摘要："+s["ruleHash"].toString()+"\n";
}
}
