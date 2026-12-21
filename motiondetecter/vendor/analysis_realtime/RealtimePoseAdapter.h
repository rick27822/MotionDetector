#pragma once
#include "IRealtimeAnalysisService.h"
namespace motion {
// Instantiate with team core::JointAngle/core::PoseResult in the UI boundary.
// No camera frame, inference SDK or landmark geometry is accessed here.
template<class CoreJoint, class CorePose>
RealtimePoseInput adaptRealtimePose(const CorePose& pose, const std::string& sessionId) {
    RealtimePoseInput out;
    out.sessionId=sessionId; out.timestampMs=pose.timestampMs; out.frameId=pose.frameId;
    if (pose.detected) {
        out.leftKnee.valid=pose.hasAngle(CoreJoint::LeftKnee);
        if(out.leftKnee.valid) out.leftKnee.degrees=pose.angle(CoreJoint::LeftKnee);
        out.rightKnee.valid=pose.hasAngle(CoreJoint::RightKnee);
        if(out.rightKnee.valid) out.rightKnee.degrees=pose.angle(CoreJoint::RightKnee);
        out.trunk.valid=pose.hasAngle(CoreJoint::Trunk);
        if(out.trunk.valid) out.trunk.degrees=pose.angle(CoreJoint::Trunk);
        out.leftElbow.valid=pose.hasAngle(CoreJoint::LeftElbow);
        if(out.leftElbow.valid) out.leftElbow.degrees=pose.angle(CoreJoint::LeftElbow);
    }
    return out;
}
}
