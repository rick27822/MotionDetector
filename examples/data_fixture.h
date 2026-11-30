#pragma once
#include <QJsonArray>
#include <QJsonObject>
inline QJsonObject syntheticSession(const QString& id="synthetic-session") {
    QJsonArray frames,poses,points;
    for(int k=0;k<33;++k) points.append(QJsonObject{{"x",0.5},{"y",0.5},{"confidence",0.9},{"valid",true}});
    const double knee[]={170,140,90,140,170};
    for(int i=0;i<5;++i) {
        QJsonObject a{{"leftKnee",knee[i]},{"rightKnee",knee[i]},{"trunk",0},{"neck",QJsonValue()}};
        frames.append(QJsonObject{{"sourceFrameId",10+i},{"timestampMs",4200+i*200},{"pts",i*18000},{"anglesDeg",a}});
        poses.append(QJsonObject{{"sourceSessionId","capture-test"},{"sourceFrameId",10+i},{"timestampMs",4200+i*200},{"detected",true},
            {"keypointsAvailable",true},{"keypoints",points},{"keypointPreset",33},
            {"anglesDeg",a},{"inferenceMs",0},{"modelName","synthetic-fixture"}});
    }
    return {{"schemaVersion",1},{"id",id},{"name","合成深蹲测试"},{"sourceSessionId","capture-test"},
        {"startedAtUtc","2026-11-30T00:00:00.000Z"},{"sourceKind","synthetic"},{"videoPath",""},
        {"frameIndexPath",""},{"timeBase",QJsonArray{1,90000}},{"frames",frames},{"poses",poses}};
}
