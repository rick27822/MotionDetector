#include "modules/analysis/SessionStore.h"
#include "data_fixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QTextStream>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv); QTextStream out(stdout);
    if(app.arguments().size()!=3) { out<<"Usage: data_demo <directory> --write-demo|--read\n"; return 2; }
    const auto directory=app.arguments()[1]; motion::SessionStore store(directory);
    if(!store.status().ok()) { out<<store.status().message<<'\n'; return 1; }
    if(app.arguments()[2]=="--write-demo") {
        const auto r=store.saveSession(syntheticSession());
        if(!r.ok()) { out<<r.message<<'\n'; return 1; }
    } else if(app.arguments()[2]!="--read") return 2;
    QJsonObject d; const auto loaded=store.loadSession("synthetic-session",d);
    if(!loaded.ok()) { out<<loaded.message<<'\n'; return 1; }
    out<<"Source: synthetic. No real video or real recognition in this demo.\n";
    out<<QJsonDocument(d["metrics"].toObject()).toJson(QJsonDocument::Indented)<<'\n';
    for(const auto format: {QString("csv"),QString("html"),QString("markdown")}) {
        const auto path=QDir(directory).filePath("sample-report."+(format=="markdown"?"md":format));
        const auto r=format=="csv"?store.exportCsv("synthetic-session",path):store.exportReport("synthetic-session",path,format);
        if(!r.ok()) { out<<r.message<<'\n'; return 1; }
        out<<"Exported: "<<path<<'\n';
    }
}
