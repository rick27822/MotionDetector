#include "modules/analysis/ConfigStore.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTextStream>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv); QTextStream out(stdout);
    if(app.arguments().size()!=3) { out<<"Usage: config_demo <directory> --write-demo|--read\n"; return 2; }
    motion::ConfigStore store(app.arguments()[1]);
    const auto mode=app.arguments()[2];
    if(mode=="--write-demo") {
        const auto result=store.update({{"capture",QJsonObject{{"fps",60}}},
            {"settings",QJsonObject{{"savePath","data/demo-sessions"}}}});
        if(!result.ok()) { out<<result.message<<'\n'; return 1; }
    } else if(mode!="--read") return 2;
    QJsonObject config; const auto loaded=store.load(config);
    if(!loaded.ok()) { out<<loaded.message<<'\n'; return 1; }
    out<<"Config file: "<<store.configPath()<<'\n';
    out<<QJsonDocument(config).toJson(QJsonDocument::Indented)<<'\n';
    out<<"Saved configuration only; device/model apply is separate.\n";
}
