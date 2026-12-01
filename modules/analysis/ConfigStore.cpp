#include "ConfigStore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLockFile>
#include <QSaveFile>
#include <cmath>
#include <utility>
namespace motion {
namespace {
ConfigResult failure(ConfigStatus code, const QString& text) { return {code,text}; }
bool number(const QJsonObject& o,const char* key,double lo,double hi,bool integer=false) {
    const auto v=o.value(QLatin1String(key));
    if(!v.isDouble()) return false;
    const auto n=v.toDouble();
    return std::isfinite(n) && n>=lo && n<=hi && (!integer || std::floor(n)==n);
}
bool boolean(const QJsonObject& o,const char* key) { return o.value(QLatin1String(key)).isBool(); }
QJsonObject merge(QJsonObject base,const QJsonObject& patch) {
    for(auto i=patch.begin();i!=patch.end();++i) {
        if(i.value().isObject() && base.value(i.key()).isObject())
            base.insert(i.key(),merge(base.value(i.key()).toObject(),i.value().toObject()));
        else base.insert(i.key(),i.value());
    }
    return base;
}
}
ConfigStore::ConfigStore(QString directory) : directory_(directory.trimmed().isEmpty() ? QString() : QDir(directory).absolutePath()) {}
QString ConfigStore::configPath() const { return QDir(directory_).filePath("app-config.json"); }
QJsonObject ConfigStore::defaults() {
    return {{"schemaVersion",1},
        {"pose",QJsonObject{{"model","MoveNet"},{"confidenceThreshold",0.55},
            {"nmsThreshold",0.4},{"smoothingAlpha",0.35},{"keypointPreset",17},
            {"keypointMask","0x1FFFFFFFF"},{"interpolateMissing",true},{"enableNose",true},
            {"useGpu",true},{"threads",4},{"inputWidth",256},{"inputHeight",256}}},
        {"capture",QJsonObject{{"width",1280},{"height",720},{"fps",30},{"mirror",false}}},
        {"settings",QJsonObject{{"savePath","data"},{"language","简体中文"},
            {"startupPage",0},{"autoConnect",true},{"showFpsOverlay",true}}}};
}
ConfigResult ConfigStore::validate(const QJsonObject& o) {
    if(!number(o,"schemaVersion",1,1,true)) {
        if(o.value("schemaVersion").isDouble() && o.value("schemaVersion").toDouble()>1)
            return failure(ConfigStatus::UnsupportedVersion,"配置版本高于当前支持版本");
        return failure(ConfigStatus::InvalidData,"配置版本无效");
    }
    if(!o.value("pose").isObject() || !o.value("capture").isObject() || !o.value("settings").isObject())
        return failure(ConfigStatus::InvalidData,"缺少配置分区");
    const auto p=o.value("pose").toObject(),c=o.value("capture").toObject(),s=o.value("settings").toObject();
    const QStringList models={"BlazePose","MoveNet","HRNet","YOLOv8Pose"};
    if(!p.value("model").isString() || !models.contains(p.value("model").toString()) ||
       !number(p,"confidenceThreshold",0,1) || !number(p,"nmsThreshold",0,1) ||
       !number(p,"smoothingAlpha",0,1) || !number(p,"keypointPreset",16,33,true) ||
       !QList<int>{16,17,33}.contains(p.value("keypointPreset").toInt()) ||
       !number(p,"threads",1,64,true) || !number(p,"inputWidth",1,8192,true) ||
       !number(p,"inputHeight",1,8192,true) || !boolean(p,"interpolateMissing") ||
       !boolean(p,"enableNose") || !boolean(p,"useGpu"))
        return failure(ConfigStatus::InvalidData,"姿态配置字段或范围无效");
    const auto mask=p.value("keypointMask");
    bool maskOk=false;
    const auto bits=mask.toString().toULongLong(&maskOk,0);
    if(!mask.isString() || !maskOk || bits>0x1FFFFFFFFull)
        return failure(ConfigStatus::InvalidData,"关键点掩码必须为33位以内的整数字符串");
    if(!number(c,"width",1,8192,true) || !number(c,"height",1,8192,true) ||
       !number(c,"fps",1,240,true) || !boolean(c,"mirror"))
        return failure(ConfigStatus::InvalidData,"采集配置字段或范围无效");
    const auto path=s.value("savePath");
    if(!path.isString() || path.toString().trimmed().isEmpty() || path.toString().contains(QChar(0)) ||
       !s.value("language").isString() || s.value("language").toString().trimmed().isEmpty() ||
       !number(s,"startupPage",0,5,true) || !boolean(s,"autoConnect") || !boolean(s,"showFpsOverlay"))
        return failure(ConfigStatus::InvalidData,"系统配置字段或范围无效");
    return {};
}
ConfigResult ConfigStore::load(QJsonObject& out) const {
    if(directory_.isEmpty()) return failure(ConfigStatus::InvalidData,"配置目录不能为空");
    QFile file(configPath());
    if(!file.exists()) return failure(ConfigStatus::NotFound,"尚无配置文件");
    if(!file.open(QIODevice::ReadOnly)) return failure(ConfigStatus::IoError,file.errorString());
    if(file.size()>1024*1024) return failure(ConfigStatus::InvalidData,"配置文件超过1MiB限制");
    const auto bytes=file.readAll();
    if(file.error()!=QFileDevice::NoError) return failure(ConfigStatus::IoError,file.errorString());
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError || !doc.isObject())
        return failure(ConfigStatus::InvalidData,"配置JSON损坏："+error.errorString());
    auto checked=validate(doc.object());
    if(!checked.ok()) return checked;
    out=doc.object(); return {};
}
ConfigResult ConfigStore::writeLocked(const QJsonObject& value) const {
    const auto checked=validate(value);
    if(!checked.ok()) return checked;
    const auto bytes=QJsonDocument(value).toJson(QJsonDocument::Indented);
    if(bytes.size()>1024*1024) return failure(ConfigStatus::InvalidData,"配置超过1MiB限制");
    QSaveFile file(configPath());
    file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly)) return failure(ConfigStatus::IoError,file.errorString());
    if(file.write(bytes)!=bytes.size()) {
        file.cancelWriting(); return failure(ConfigStatus::IoError,"配置写入不完整");
    }
    if(!file.commit()) return failure(ConfigStatus::IoError,file.errorString());
    return {};
}
ConfigResult ConfigStore::save(const QJsonObject& value) const {
    if(directory_.isEmpty()) return failure(ConfigStatus::InvalidData,"配置目录不能为空");
    const auto checked=validate(value); if(!checked.ok()) return checked;
    if(!QDir().mkpath(directory_)) return failure(ConfigStatus::IoError,"无法创建配置目录");
    QLockFile lock(configPath()+".lock");
    if(!lock.tryLock(0)) return failure(ConfigStatus::Busy,"配置正在由其他写入者使用，或锁文件无法创建");
    QJsonObject previous;
    const auto existing=load(previous);
    if(!existing.ok() && existing.status!=ConfigStatus::NotFound) return existing;
    return writeLocked(value);
}
ConfigResult ConfigStore::update(const QJsonObject& patch) const {
    if(directory_.isEmpty()) return failure(ConfigStatus::InvalidData,"配置目录不能为空");
    if(!QDir().mkpath(directory_)) return failure(ConfigStatus::IoError,"无法创建配置目录");
    QLockFile lock(configPath()+".lock");
    if(!lock.tryLock(0)) return failure(ConfigStatus::Busy,"配置正在由其他写入者使用，或锁文件无法创建");
    QJsonObject value;
    const auto existing=load(value);
    if(existing.status==ConfigStatus::NotFound) value=defaults();
    else if(!existing.ok()) return existing;
    return writeLocked(merge(value,patch));
}
ConfigResult ConfigStore::reset(bool recoverInvalid) const {
    if(directory_.isEmpty()) return failure(ConfigStatus::InvalidData,"配置目录不能为空");
    if(!QDir().mkpath(directory_)) return failure(ConfigStatus::IoError,"无法创建配置目录");
    QLockFile lock(configPath()+".lock");
    if(!lock.tryLock(0)) return failure(ConfigStatus::Busy,"配置正在由其他写入者使用，或锁文件无法创建");
    QJsonObject existing;
    const auto loaded=load(existing);
    if(!loaded.ok() && loaded.status!=ConfigStatus::NotFound &&
       !(recoverInvalid && loaded.status==ConfigStatus::InvalidData)) return loaded;
    return writeLocked(defaults());
}
}
