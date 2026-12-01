#include "modules/analysis/ConfigStore.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>
using namespace motion;
static int count=0;
static void check(bool v,const char* name) { if(!v) throw std::runtime_error(name); ++count; std::cout<<"PASS "<<name<<'\n'; }
static QByteArray bytes(const QString& path) { QFile f(path); if(!f.open(QIODevice::ReadOnly)) return {}; return f.readAll(); }
static void write(const QString& path,const QByteArray& data) {
    QFile f(path); if(!f.open(QIODevice::WriteOnly) || f.write(data)!=data.size()) throw std::runtime_error("fixture write");
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    // A fresh process must observe persisted changes without any shared in-memory cache.
    if(app.arguments().size()==3 && app.arguments()[1]=="--read-child") {
        ConfigStore store(app.arguments()[2]); QJsonObject o;
        return store.load(o).ok() && o["pose"].toObject()["confidenceThreshold"].toDouble()==0.75 ? 0 : 2;
    }
    QTemporaryDir temp;
    check(temp.isValid(),"temporary workspace");
    ConfigStore store(temp.filePath("配置 数据"));
    QJsonObject out{{"sentinel",42}};
    check(store.load(out).status==ConfigStatus::NotFound && out["sentinel"].toInt()==42,"first load does not mutate output");
    check(!QFile::exists(store.configPath()),"first load does not create defaults on disk");
    check(ConfigStore::validate(ConfigStore::defaults()).ok(),"default schema valid");
    check(store.update({{"pose",QJsonObject{{"confidenceThreshold",0.75}}}}).ok(),"partial first save creates complete defaults");
    check(store.load(out).ok() && out["pose"].toObject()["confidenceThreshold"].toDouble()==0.75,"load saved value");
    ConfigStore restarted(temp.filePath("配置 数据")); QJsonObject disk;
    check(restarted.load(disk).ok() && disk==out,"new instance restores exact settings");
    QProcess child; child.start(QCoreApplication::applicationFilePath(),{"--read-child",temp.filePath("配置 数据")});
    check(child.waitForStarted() && child.waitForFinished(15000) && child.exitStatus()==QProcess::NormalExit && child.exitCode()==0,"independent process restores config");
    check(store.update({{"settings",QJsonObject{{"savePath","D:/训练 数据"}}},
                       {"futureExtension",QJsonObject{{"flag",true}}},
                       {"pose",QJsonObject{{"vendorExtra",123}}}}).ok(),"UTF8 path and extension fields");
    check(restarted.update({{"capture",QJsonObject{{"fps",60}}}}).ok(),"second writer merges latest disk value");
    check(store.load(out).ok() && out["futureExtension"].toObject()["flag"].toBool() &&
          out["pose"].toObject()["vendorExtra"].toInt()==123 && out["capture"].toObject()["fps"].toInt()==60 &&
          out["settings"].toObject()["savePath"].toString()=="D:/训练 数据","partial update preserves other sections and unknowns");
    const auto original=bytes(store.configPath());
    check(store.update({{"pose",QJsonObject{{"confidenceThreshold",1.01}}}}).status==ConfigStatus::InvalidData,"out of range rejected");
    check(bytes(store.configPath())==original,"failed validation preserves original file");
    check(!store.update({{"capture",QJsonObject{{"fps",30.5}}}}).ok(),"fractional frame rate rejected by proposed schema");
    check(!store.update({{"pose",QJsonObject{{"model","Unknown"}}}}).ok(),"unsupported model rejected");
    check(!store.update({{"pose",QJsonObject{{"keypointMask","0x200000000"}}}}).ok(),"unknown keypoint bits rejected");
    check(!store.update({{"pose",QJsonObject{{"threads",0}}}}).ok(),"zero threads rejected");
    check(!store.update({{"capture",QJsonObject{{"mirror","false"}}}}).ok(),"wrong JSON type rejected");
    check(!store.update({{"settings",QJsonObject{{"savePath"," "}}}}).ok(),"blank storage path rejected");
    check(!store.update({{"pose",QJsonValue::Null}}).ok(),"required section cannot be erased");
    QLockFile lock(store.configPath()+".lock"); check(lock.tryLock(0),"fixture holds writer lock");
    check(store.update({}).status==ConfigStatus::Busy && bytes(store.configPath())==original,"competing writer does not overwrite");
    lock.unlock();
    QJsonObject unchanged{{"sentinel",99}};
    write(store.configPath(),"{broken");
    check(store.load(unchanged).status==ConfigStatus::InvalidData && unchanged["sentinel"].toInt()==99,"corrupt JSON leaves caller output intact");
    check(!store.save(ConfigStore::defaults()).ok() && bytes(store.configPath())=="{broken","ordinary save refuses corrupt file");
    check(!store.reset().ok() && bytes(store.configPath())=="{broken","normal reset refuses corruption");
    check(store.reset(true).ok() && store.load(out).ok() && out==ConfigStore::defaults(),"explicit recovery restores defaults");
    auto future=ConfigStore::defaults(); future["schemaVersion"]=2;
    const auto futureBytes=QJsonDocument(future).toJson(); write(store.configPath(),futureBytes);
    check(store.load(out).status==ConfigStatus::UnsupportedVersion,"future schema detected");
    check(store.update({}).status==ConfigStatus::UnsupportedVersion && !store.reset(true).ok() &&
          bytes(store.configPath())==futureBytes,"future config never silently downgraded");
    write(store.configPath(),QJsonDocument(ConfigStore::defaults()).toJson());
    check(store.update({{"pose",QJsonObject{{"nmsThreshold",0},{"smoothingAlpha",1},{"keypointMask","0"}}}}).ok(),"legal range boundaries and zero mask");
    check(store.reset().ok() && store.load(out).ok() && out==ConfigStore::defaults(),"normal reset persisted");
    auto huge=ConfigStore::defaults(); huge["extension"]=QString(1024*1024,QLatin1Char('x'));
    const auto before=bytes(store.configPath());
    check(!store.save(huge).ok() && bytes(store.configPath())==before,"oversized save preserves existing config");
    write(store.configPath(),QByteArray(1024*1024+1,'x'));
    check(store.load(out).status==ConfigStatus::InvalidData,"oversized input rejected");
    const auto blocker=temp.filePath("file-not-directory"); write(blocker,"keep");
    ConfigStore impossible(blocker+"/child");
    check(impossible.save(ConfigStore::defaults()).status==ConfigStatus::IoError && bytes(blocker)=="keep","filesystem failure reports error without changing blocker");
    ConfigStore empty(" ");
    check(empty.load(out).status==ConfigStatus::InvalidData && !empty.save(ConfigStore::defaults()).ok(),"empty directory rejected");
    std::cout<<count<<" config checks passed\n";
}
