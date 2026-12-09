#include "modules/analysis/SessionStore.h"
#include "modules/analysis/DataManager.h"
#include "modules/analysis/FullPoseAdapter.h"
#include "examples/data_fixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>
using namespace motion;
static int count=0;
static void check(bool ok,const char* name) { if(!ok) throw std::runtime_error(name); ++count; std::cout<<"PASS "<<name<<'\n'; }
static void write(const QString& path,const QByteArray& value) { QFile f(path); if(!f.open(QFile::WriteOnly) || f.write(value)!=value.size()) throw std::runtime_error("fixture IO"); }
static QByteArray read(const QString& path) { QFile f(path); if(!f.open(QFile::ReadOnly)) return {}; return f.readAll(); }
static QJsonObject rule() {
    return {{"enabled",true},{"version","engineering-test-v1"},{"targetRomDeg",80},{"trunkLimitDeg",45},
        {"romWeight",0.5},{"symmetryWeight",0.3},{"trunkWeight",0.2},{"gradeA",8},{"gradeB",6}};
}
// Contract shape mock: no teammate source is imported into this branch.
enum class Joint { LeftKnee, RightKnee, LeftHip, RightHip, Trunk, LeftElbow, RightElbow, LeftShoulder, RightShoulder, Neck, LeftAnkle, RightAnkle };
struct Point { float x=0.5f,y=0.5f,confidence=1; bool valid=true; };
struct PoseShape {
    qint64 timestampMs=4200; int frameId=10,keypointCount=33; bool detected=true;
    float inferenceMs=0; QString modelName="shape"; QVector<Point> keypoints=QVector<Point>(33);
    bool hasAngle(Joint j) const { return j==Joint::Trunk; }
    float angle(Joint) const { return 0; }
};
int main(int argc,char** argv) try {
    std::cout.setf(std::ios::unitbuf);
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==3 && app.arguments()[1]=="--child-read") {
        SessionStore child(app.arguments()[2]); QJsonObject d;
        return child.loadSession("a",d).ok() && d["poses"].toArray().size()==5 &&
            d["metrics"].toObject()["repCount"].toInt()==1 ? 0:2;
    }
    QTemporaryDir temp; check(temp.isValid(),"temporary test directory");
    const auto root=temp.filePath("会话 数据"); SessionStore store(root);
    check(store.status().ok(),"SQLite schema initialized");
    QJsonObject out{{"sentinel",7}};
    check(store.loadSession("missing",out).status==StoreStatus::NotFound && out["sentinel"].toInt()==7,"missing leaves output intact");
    auto input=syntheticSession("a"); input["name"]="<script>alert(1)</script>";
    check(store.saveSession(input).ok(),"save complete pose and frame data");
    auto roundtrip=store.loadSession("a",out);
    if(!roundtrip.ok()) std::cerr<<roundtrip.message.toStdString()<<std::endl;
    if(roundtrip.ok() && out["poses"]!=input["poses"]) std::cerr<<QJsonDocument(out["poses"].toArray().first().toObject()).toJson().toStdString()<<QJsonDocument(input["poses"].toArray().first().toObject()).toJson().toStdString();
    check(roundtrip.ok() && out["poses"]==input["poses"] && out["frames"]==input["frames"],"complete pose geometry timestamps and PTS round trip");
    auto metrics=out["metrics"].toObject();
    check(metrics["repCount"].toInt()==1 && metrics["rom"].toDouble()==80 && metrics["peakSpeed"].toDouble()==250,"known offline metrics");
    check(metrics["qualityScore"].isNull() && metrics["grade"]==QJsonValue("未评分"),"no unapproved score");
    auto sparse=syntheticSession("sparse-inference");
    QJsonArray sparseFrames,sparsePoses;
    const auto denseFrames=sparse["frames"].toArray(),densePoses=sparse["poses"].toArray();
    for(int i=0;i<denseFrames.size();++i) {
        auto frame=denseFrames[i].toObject(),pose=densePoses[i].toObject();
        frame["sourceFrameId"]=10+i*3; pose["sourceFrameId"]=10+i*3;
        sparseFrames.append(frame); sparsePoses.append(pose);
        if(i+1<denseFrames.size()) for(int gap=1;gap<=2;++gap) {
            auto skipped=frame; skipped["sourceFrameId"]=10+i*3+gap;
            skipped["timestampMs"]=frame["timestampMs"].toInteger()+gap*60;
            skipped["pts"]=frame["pts"].toInteger()+gap*5400;
            skipped["anglesDeg"]=QJsonObject(); sparseFrames.append(skipped);
        }
    }
    sparse["frames"]=sparseFrames; sparse["poses"]=sparsePoses;
    QJsonObject sparseMetrics;
    check(calculateSessionMetrics(sparse,{},sparseMetrics).ok() && sparseMetrics["repCount"].toInt()==1 &&
          sparseMetrics["peakSpeed"].toDouble()==250,"unsampled video frames do not interrupt observed squat or speed");
    const auto sparseRoot=temp.filePath("sparse-data"); SessionStore sparseStore(sparseRoot);
    check(sparseStore.saveSession(sparse).ok(),"save sparse observations with full video frame index");
    auto legacySparse=sparse;
    legacySparse["metrics"]=QJsonObject{{"repCount",0}};
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE","fixture-old-metrics");
        db.setDatabaseName(QDir(sparseRoot).filePath("sessions.sqlite")); check(db.open(),"old metrics fixture opens");
        {
            QSqlQuery q(db); q.prepare("UPDATE sessions SET document=? WHERE id='sparse-inference'");
            q.addBindValue(QString::fromUtf8(QJsonDocument(legacySparse).toJson(QJsonDocument::Compact)));
            check(q.exec(),"simulate old persisted metrics");
        }
        db.close();
    }
    QSqlDatabase::removeDatabase("fixture-old-metrics");
    check(sparseStore.loadSession("sparse-inference",out).ok() && out["metrics"].toObject()["repCount"].toInt()==1,
          "historical sparse recordings recompute metrics when loaded");
    auto sparseLost=sparse; auto lostPoses=sparseLost["poses"].toArray();
    auto lost=lostPoses[2].toObject(); lost["anglesDeg"]=QJsonObject(); lostPoses[2]=lost; sparseLost["poses"]=lostPoses;
    check(calculateSessionMetrics(sparseLost,{},sparseMetrics).ok() && sparseMetrics["repCount"].toInt()==0,
          "explicit missing pose still interrupts sparse cycle");
    QProcess child; child.start(QCoreApplication::applicationFilePath(),{"--child-read",root});
    check(child.waitForStarted() && child.waitForFinished(15000) && child.exitCode()==0 && child.exitStatus()==QProcess::NormalExit,"new process restores full history");
    QJsonArray list; check(store.listSessions(list).ok() && list.size()==1 && !list[0].toObject().contains("poses"),"metadata-only list");
    check(store.saveSession(input).ok() && store.listSessions(list).ok() && list.size()==1,"same identity updates without duplication");
    auto bad=input; auto poses=bad["poses"].toArray(); auto p=poses[0].toObject(); p["timestampMs"]=4201; poses[0]=p; bad["poses"]=poses;
    check(!store.saveSession(bad).ok(),"reject pose and frame timestamp mismatch");
    check(store.loadSession("a",out).ok() && out["poses"]==input["poses"],"failed save preserves prior session");
    bad=input; poses=bad["poses"].toArray(); p=poses[0].toObject(); p["keypoints"]=QJsonArray(); poses[0]=p; bad["poses"]=poses;
    check(!store.saveSession(bad).ok(),"keypoints available flag must agree");
    bad=input; poses=bad["poses"].toArray(); p=poses[0].toObject(); p["detected"]=false; poses[0]=p; bad["poses"]=poses;
    check(!store.saveSession(bad).ok(),"undetected pose cannot retain angles");
    bad=input; auto frames=bad["frames"].toArray(); frames[1]=frames[0]; bad["frames"]=frames;
    check(!store.saveSession(bad).ok(),"duplicate video index rejected");
    bad=input; bad["poses"]=QJsonArray(); bad["id"]="angle-only";
    check(store.saveSession(bad).ok() && store.loadSession("angle-only",out).ok() && out["poses"].toArray().isEmpty(),"angle-only recording never fabricates skeleton");
    check(store.analyzeSession("a",rule(),metrics).ok() && metrics["qualityScore"].toDouble()==10 && metrics["grade"]==QJsonValue("A"),"versioned engineering rule explicitly enabled");
    auto invalid=rule(); invalid["romWeight"]=-1;
    check(!store.analyzeSession("a",invalid,metrics).ok(),"bad scoring rule rejected");
    check(store.loadSession("a",out).ok() && out["metrics"].toObject()["qualityScore"].toDouble()==10,"failed analysis preserves previous result");
    check(store.analyzeSession("a",{},metrics).ok() && metrics["qualityScore"].isNull(),"disable rule removes prior score");
    bad=input; poses=bad["poses"].toArray(); p=poses[0].toObject(); p["sourceSessionId"]="different-capture"; poses[0]=p; bad["poses"]=poses;
    check(!store.saveSession(bad).ok(),"matching frame numbers cannot cross capture sessions");
    bad=input; poses=bad["poses"].toArray(); p=poses[2].toObject(); p["detected"]=false;
    QJsonObject emptyAngles; p["anglesDeg"]=emptyAngles; p["keypoints"]=QJsonArray(); p["keypointsAvailable"]=false;
    poses[2]=p; bad["poses"]=poses; bad["id"]="gap-session";
    check(store.saveSession(bad).ok() && store.loadSession("gap-session",out).ok() &&
          out["metrics"].toObject()["repCount"].toInt()==0,"missing full pose overrides stale index angles without bridging cycle");
    const auto csv=temp.filePath("报告.csv"),html=temp.filePath("报告.html"),md=temp.filePath("报告.md");
    check(store.exportCsv("a",csv).ok() && read(csv).startsWith("\xEF\xBB\xBF") && read(csv).count('\n')==6,"real CSV with BOM and every encoded frame");
    check(read(csv).contains("4200,0,0.000,1,1") && read(csv).contains("synthetic"),"CSV capture time distinct from video PTS and source labeled");
    check(store.exportReport("a",html,"html").ok() && read(html).contains("<svg") && read(html).contains("&lt;script&gt;") && !read(html).contains("<script>"),"self-contained chart report with escaped names");
    check(QString::fromUtf8(read(html)).contains("未评分") && !read(html).contains("qualityScore=0"),"report missing score not fabricated zero");
    check(store.exportReport("a",md,"markdown").ok() && !read(md).isEmpty(),"Markdown report");
    check(store.exportReport("a",temp.filePath("a.pdf"),"pdf").status==StoreStatus::UnsupportedFormat,"PDF explicitly unsupported");
    check(!store.exportCsv("a",temp.filePath("absent/out.csv")).ok(),"export filesystem failure reported");
    check(!store.exportCsv("a",QDir(root).filePath("sessions.sqlite")).ok() && store.loadSession("a",out).ok(),"cannot overwrite live database through export");
    const auto recording=temp.filePath("recording"); QDir().mkpath(recording);
    write(QDir(recording).filePath("video.mp4"),"fixture-placeholder-not-decoded");
    auto summary=QJsonObject{{"schemaVersion",1},{"recordingId","camera-1"},{"sessionId","capture-test"},{"frames",5},
        {"timeBase",QJsonArray{1,90000}},{"video","video.mp4"},{"frameIndex","frames.jsonl"}};
    write(QDir(recording).filePath("recording.json"),QJsonDocument(summary).toJson());
    QByteArray lines; for(const auto& f:input["frames"].toArray()) lines+=QJsonDocument(f.toObject()).toJson(QJsonDocument::Compact)+"\n";
    write(QDir(recording).filePath("frames.jsonl"),lines);
    QJsonObject context{{"name","相机导入测试"},{"startedAtUtc","2026-11-30T00:00:00.000Z"},{"sourceKind","synthetic"}};
    check(store.importRecording(recording,input["poses"].toArray(),context).ok(),"imports actual upstream manifest and frame-index shape");
    check(store.loadSession("camera-1",out).ok() && out["sourceSessionId"]==QJsonValue("capture-test") && out["poses"]==input["poses"],"recording and capture identities kept separate");
    check(!store.exportCsv("camera-1",QDir(recording).filePath("video.mp4")).ok(),"export cannot overwrite source video");
    summary["frames"]=6; write(QDir(recording).filePath("recording.json"),QJsonDocument(summary).toJson());
    check(!store.importRecording(recording,{},context).ok(),"index count mismatch rejects import");
    PoseShape shape; auto archived=archiveFullPose<Joint>(shape,"capture-test");
    check(archived["keypoints"].toArray().size()==33 && archived["anglesDeg"].toObject()["trunk"]==QJsonValue(0),"thin adapter preserves full keypoints and valid zero");
    shape.detected=false; archived=archiveFullPose<Joint>(shape,"capture-test");
    check(archived["anglesDeg"].toObject()["trunk"].isNull() && !archived["keypoints"].toArray()[0].toObject()["valid"].toBool(),"adapter clears stale detection validity");
    const auto legacyRoot=temp.filePath("legacy");
    DataManager legacy(legacyRoot);
    SessionRecord record; record.id="legacy-1"; record.startedAtUtc="2026-11-30T00:00:00.000Z"; record.durationMs=800;
    const double legacyAngles[]={170,140,90,140,170};
    for(int i=0;i<5;++i) { PoseResult v; v.sessionId=record.id; v.timestampMs=i*200; v.leftKnee={legacyAngles[i],true}; record.poses.push_back(v); }
    check(legacy.saveSession(record).ok(),"existing IDataManager has real save implementation");
    SessionRecord restored; check(legacy.loadSession(record.id,restored).ok() && restored.poses.size()==5 && restored.metrics.cycles.size()==1,"legacy load recomputes metrics");
    check(legacy.listSessions().size()==1 && legacy.listSessions()[0].poses.empty(),"legacy metadata list");
    AppConfig config; config.storageDirectory="D:/数据"; config.pose.enabledKeypoints={1,5,32}; config.pose.confidenceThreshold=0.7;
    check(legacy.saveConfig(config).ok() && legacy.loadConfig().pose.enabledKeypoints==config.pose.enabledKeypoints,"legacy config persistence maps keypoint mask");
    check(legacy.exportCsv(record.id,temp.filePath("legacy.csv").toStdString()).ok(),"legacy CSV interface operational");
    check(legacy.exportReport(record.id,temp.filePath("legacy.html").toStdString(),ReportFormat::Html).ok(),"legacy report interface operational");
    const auto future=temp.filePath("future"); QDir().mkpath(future);
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE","fixture-future"); db.setDatabaseName(QDir(future).filePath("sessions.sqlite"));
        check(db.open(),"future schema fixture opens"); { QSqlQuery q(db); check(q.exec("PRAGMA user_version=2"),"future version fixture"); } db.close();
    }
    QSqlDatabase::removeDatabase("fixture-future");
    SessionStore incompatible(future); check(incompatible.status().status==StoreStatus::UnsupportedVersion,"future database not downgraded");
    const auto corrupt=temp.filePath("corrupt"); QDir().mkpath(corrupt); write(QDir(corrupt).filePath("sessions.sqlite"),"broken");
    SessionStore broken(corrupt); check(!broken.status().ok(),"corrupt database reported without overwrite");
    std::cout<<count<<" data checks passed\n";
}

catch(const std::exception& e) { std::cerr << e.what() << std::endl; return 1; }
