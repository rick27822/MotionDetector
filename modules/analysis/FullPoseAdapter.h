#pragma once
#include <QJsonArray>
#include <QJsonObject>
namespace motion {
// Instantiate with the team's JointAngle and PoseResult. Does not include core/types.h.
template<class Joint,class Pose>
QJsonObject archiveFullPose(const Pose& pose,const QString& sourceSessionId) {
    const char* names[]={"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow","rightElbow",
        "leftShoulder","rightShoulder","neck","leftAnkle","rightAnkle"};
    QJsonObject angles;
    for(int i=0;i<12;++i) {
        const auto j=static_cast<Joint>(i);
        angles[QLatin1String(names[i])]=pose.detected && pose.hasAngle(j)?QJsonValue(pose.angle(j)):QJsonValue();
    }
    QJsonArray points;
    for(const auto& p:pose.keypoints) points.append(QJsonObject{{"x",p.x},{"y",p.y},
        {"confidence",p.confidence},{"valid",pose.detected && p.valid}});
    return {{"sourceSessionId",sourceSessionId},{"sourceFrameId",pose.frameId},{"timestampMs",pose.timestampMs},{"detected",pose.detected},
        {"keypointsAvailable",!points.isEmpty()},{"keypoints",points},{"keypointPreset",pose.keypointCount},
        {"anglesDeg",angles},{"inferenceMs",pose.inferenceMs},{"modelName",pose.modelName}};
}
}
