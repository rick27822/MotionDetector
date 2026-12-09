#include "modules/analysis/ActionScoring.h"
#include "examples/data_fixture.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace motion;
static int checks=0;
static void check(bool value,const char *name) {if(!value)throw std::runtime_error(name);++checks;std::cout<<"PASS "<<name<<'\n';}
static QByteArray read(const QString &path) {QFile f(path);return f.open(QFile::ReadOnly)?f.readAll():QByteArray();}
static bool near(double a,double b) {return std::abs(a-b)<1e-7;}
int main(int argc,char **argv) try {
    QCoreApplication app(argc,argv);QJsonObject out,rule=defaultActionScoringRule();rule["view"]="side";
    auto doc=syntheticSession("score-test");
    check(calculateActionScores(doc,rule,out).ok(),"side-view rule computes");
    check(out["completeCycles"].toInt()==1 && out["scoredCycles"].toInt()==1,"one complete scored cycle");
    check(near(out["romScore"].toDouble(),100*80./90) && near(out["total"].toDouble(),94.44444444444444),"known weighted score uses per-cycle ROM");
    check(out["grade"]=="A" && out["experimental"]==true,"engineering grade and trial status");
    QJsonObject unknown;calculateActionScores(doc,defaultActionScoringRule(),unknown);
    check(unknown["total"].isNull() && unknown["reasons"].toArray().contains("VIEW_NOT_SELECTED"),"unconfirmed view does not produce a composite");
    const auto hash=out["ruleHash"];
    QJsonObject again;calculateActionScores(doc,rule,again);check(out==again,"same input and rule deterministic");
    auto boundary=rule;boundary["gradeA"]=out["total"].toDouble();calculateActionScores(doc,boundary,again);
    check(again["grade"]=="A","grade threshold applied before rounding");
    auto reduced=rule;reduced["targetRomDeg"]=160;calculateActionScores(doc,reduced,again);
    check(again["total"].toDouble()<out["total"].toDouble(),"harder ROM target cannot increase score");
    auto invalid=rule;invalid["trunkBadDeg"]=5;check(!calculateActionScores(doc,invalid,again).ok(),"invalid trunk threshold ordering rejected");
    invalid=rule;invalid["romWeight"]=0;check(!calculateActionScores(doc,invalid,again).ok(),"zero weight rejected rather than dropping a component");
    invalid=rule;invalid["symmetryBad"]=.05;check(!calculateActionScores(doc,invalid,again).ok(),"invalid symmetry thresholds rejected");
    invalid=rule;invalid["targetRomDeg"]=QJsonValue();check(!calculateActionScores(doc,invalid,again).ok(),"null parameter rejected");
    auto missing=doc;auto poses=missing["poses"].toArray();auto p=poses[2].toObject(),angles=p["anglesDeg"].toObject();angles["trunk"]=QJsonValue();p["anglesDeg"]=angles;poses[2]=p;missing["poses"]=poses;
    calculateActionScores(missing,rule,again);check(again["completeCycles"].toInt()==1 && again["total"].isNull(),"missing cycle trunk produces unavailable total, never zero");
    auto two=doc;auto fs=doc["frames"].toArray(),ps=doc["poses"].toArray();
    for(int i=0;i<5;++i) {auto f=missing["frames"].toArray()[i].toObject(),q=missing["poses"].toArray()[i].toObject();
        f["sourceFrameId"]=30+i;f["timestampMs"]=qint64(6200+i*200);f["pts"]=qint64(180000+i*18000);
        q["sourceFrameId"]=30+i;q["timestampMs"]=qint64(6200+i*200);fs.append(f);ps.append(q);}
    two["frames"]=fs;two["poses"]=ps;calculateActionScores(two,rule,again);
    check(again["completeCycles"].toInt()==2 && again["scoredCycles"].toInt()==1 && near(again["total"].toDouble(),out["total"].toDouble()),"invalid cycle excluded from mean without penalizing valid cycle");
    auto shortDoc=doc;fs=doc["frames"].toArray();ps=doc["poses"].toArray();fs.removeLast();ps.removeLast();shortDoc["frames"]=fs;shortDoc["poses"]=ps;
    calculateActionScores(shortDoc,rule,again);check(again["total"].isNull() && again["completeCycles"].toInt()==0,"incomplete attempt not scored");
    auto front=syntheticSession("front-test");fs={};ps={};
    const double heights[]={.4,.4,.3,.2,.3,.4,.4};
    const double left[]={175,175,170,162,168,174,175},right[]={175,175,168,155,164,173,175};
    for(int i=0;i<7;++i) {
        auto q=doc["poses"].toArray()[0].toObject();QJsonArray points=q["keypoints"].toArray();
        for(int index:{23,24}) {auto k=points[index].toObject();k["y"]=.8-heights[i];points[index]=k;}
        for(int index:{25,26}) {auto k=points[index].toObject();k["y"]=.7;points[index]=k;}
        for(int index:{27,28}) {auto k=points[index].toObject();k["y"]=.8;points[index]=k;}
        QJsonObject a{{"leftKnee",left[i]},{"rightKnee",right[i]},{"trunk",0}};
        q["keypoints"]=points;q["anglesDeg"]=a;q["sourceFrameId"]=i;q["timestampMs"]=i*200;
        ps.append(q);fs.append(QJsonObject{{"sourceFrameId",i},{"timestampMs",i*200},{"pts",i*18000},{"anglesDeg",a}});
    }
    front["frames"]=fs;front["poses"]=ps;auto frontal=rule;frontal["view"]="front";
    calculateActionScores(front,frontal,again);
    check(again["completeCycles"].toInt()==1,"front-view calibrated hip motion detects a cycle");
    check(again["total"].isNull() && again["romScore"].isNull() && again["trunkScore"].isNull(),"front view never invents depth, trunk or composite scores");
    front["poses"]=QJsonArray();calculateActionScores(front,frontal,again);check(again["completeCycles"].toInt()==0,"angle-only front data cannot manufacture hip motion");
    QTemporaryDir directory;SessionStore store(directory.path());check(store.saveSession(doc).ok(),"scoring session persisted");
    QJsonObject saved;check(store.scoreSession("score-test",rule,saved).ok(),"explicit scoring saves rule and result");
    check(saved["actionScoringRule"].toObject()["view"]=="side" && saved["metrics"].toObject()["scoring"].toObject()["ruleHash"]==hash,"snapshot and result agree");
    check(store.scoreSession("score-test",reduced,saved).ok() && saved["scoringHistory"].toArray().size()==1,"changed rule retains preceding scored snapshot");
    check(!store.scoreSession("score-test",invalid,again).ok() && store.loadSession("score-test",saved).ok() && saved["actionScoringRule"]==reduced,"invalid rescore preserves previous result");
    const auto html=directory.filePath("scores.html"),md=directory.filePath("scores.md"),csv=directory.filePath("scores.csv");
    check(store.exportReport("score-test",html,"html").ok() && read(html).contains("squat-trial-v0.2") && read(html).contains("romWeight"),"HTML exports per-cycle score and full rule snapshot");
    check(store.exportReport("score-test",md,"markdown").ok() && read(md).contains("|1|"),"Markdown contains scored cycles");
    check(store.exportScoresCsv("score-test",csv).ok() && read(csv).count('\n')==3 && read(csv).contains("synthetic"),"score CSV carries summary, cycle and provenance");
    check(!store.exportScoresCsv("score-test",directory.filePath("sessions.sqlite")).ok(),"score export cannot overwrite database");
    std::cout<<checks<<" scoring checks passed\n";return 0;
} catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
