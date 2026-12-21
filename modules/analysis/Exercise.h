#pragma once

#include <string_view>

namespace motion {
enum class Exercise { Squat, PushUp, LungeLeft, LungeRight };

inline constexpr bool isLunge(Exercise exercise) {
    return exercise == Exercise::LungeLeft || exercise == Exercise::LungeRight;
}

inline constexpr const char *exerciseId(Exercise exercise) {
    switch (exercise) {
    case Exercise::PushUp: return "push-up";
    case Exercise::LungeLeft: return "lunge-left";
    case Exercise::LungeRight: return "lunge-right";
    case Exercise::Squat: return "squat";
    }
    return "squat";
}

inline constexpr const char *exerciseName(Exercise exercise) {
    switch (exercise) {
    case Exercise::PushUp: return "俯卧撑";
    case Exercise::LungeLeft: return "弓步蹲（左腿在前）";
    case Exercise::LungeRight: return "弓步蹲（右腿在前）";
    case Exercise::Squat: return "深蹲";
    }
    return "深蹲";
}

inline constexpr Exercise exerciseFromId(std::string_view id) {
    if (id == "push-up") return Exercise::PushUp;
    if (id == "lunge-left") return Exercise::LungeLeft;
    if (id == "lunge-right") return Exercise::LungeRight;
    return Exercise::Squat;
}

inline constexpr double pushUpTopDeg = 155;
inline constexpr double pushUpBottomDeg = 100;
inline constexpr double pushUpMinimumTorsoTiltDeg = 45;
inline constexpr double lungeTopDeg = 145;
inline constexpr double lungeBottomDeg = 105;
inline constexpr double lungeRearBottomDeg = 140;

inline constexpr double topAngle(Exercise exercise) {
    return isLunge(exercise) ? lungeTopDeg : exercise == Exercise::PushUp ? pushUpTopDeg : 160;
}

inline constexpr double bottomAngle(Exercise exercise) {
    return isLunge(exercise) ? lungeBottomDeg : exercise == Exercise::PushUp ? pushUpBottomDeg : 120;
}
}
