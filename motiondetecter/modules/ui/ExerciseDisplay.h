#pragma once

#include "core/types.h"
#include "../../../modules/analysis/Exercise.h"

namespace ui {
inline core::JointAngle primaryExerciseAngle(motion::Exercise exercise) {
    if (exercise == motion::Exercise::PushUp) return core::JointAngle::LeftElbow;
    return exercise == motion::Exercise::LungeRight ? core::JointAngle::RightKnee : core::JointAngle::LeftKnee;
}

inline core::JointAngle secondaryExerciseAngle(motion::Exercise exercise) {
    if (exercise == motion::Exercise::PushUp) return core::JointAngle::RightElbow;
    return exercise == motion::Exercise::LungeRight ? core::JointAngle::LeftKnee : core::JointAngle::RightKnee;
}

inline QString primaryExerciseLabel(motion::Exercise exercise) {
    return motion::isLunge(exercise) ? QString("前膝（%1）").arg(exercise == motion::Exercise::LungeRight ? "右" : "左")
                                    : core::angleName(primaryExerciseAngle(exercise));
}

inline QString secondaryExerciseLabel(motion::Exercise exercise) {
    return motion::isLunge(exercise) ? QString("后膝（%1）").arg(exercise == motion::Exercise::LungeRight ? "左" : "右")
                                    : core::angleName(secondaryExerciseAngle(exercise));
}
}
