#include "JointAngleCalculator.h"

#include <algorithm>
#include <cmath>

namespace pose {

namespace {

bool usable(const core::PoseResult &r, int index, float minConf)
{
    if (!r.hasKeypoint(index)) return false;
    return r.kp(index).confidence >= minConf;
}

/// 把归一化 x 还原到与 y 等比的像素空间（x *= W/H）。
core::Keypoint equalised(const core::Keypoint &k, float aspect)
{
    core::Keypoint out = k;
    out.x = k.x * aspect;
    return out;
}

bool threePoint(const core::PoseResult &r, int a, int b, int c, float minConf, float aspect,
                float *out)
{
    if (!usable(r, a, minConf) || !usable(r, b, minConf) || !usable(r, c, minConf)) return false;
    const float value = core::angleBetween(equalised(r.kp(a), aspect), equalised(r.kp(b), aspect),
                                           equalised(r.kp(c), aspect));
    if (!std::isfinite(value) || value <= 0.0f || value > 180.0f) return false;
    *out = value;
    return true;
}

} // namespace

bool JointAngleCalculator::computeOne(const core::PoseResult &r, core::JointAngle angle,
                                      float minConfidence, float aspect, float *out)
{
    if (aspect <= 0.0f) aspect = 1.0f;

    float v = 0.0f;
    bool ok = false;
    switch (angle) {
    case core::JointAngle::LeftKnee:
        ok = threePoint(r, core::kpLeftHip, core::kpLeftKnee, core::kpLeftAnkle, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::RightKnee:
        ok = threePoint(r, core::kpRightHip, core::kpRightKnee, core::kpRightAnkle, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::LeftHip:
        ok = threePoint(r, core::kpLeftShoulder, core::kpLeftHip, core::kpLeftKnee, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::RightHip:
        ok = threePoint(r, core::kpRightShoulder, core::kpRightHip, core::kpRightKnee, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::Trunk: {
        const core::Keypoint midS = core::midpoint(equalised(r.kp(core::kpLeftShoulder), aspect),
                                                   equalised(r.kp(core::kpRightShoulder), aspect));
        const core::Keypoint midH = core::midpoint(equalised(r.kp(core::kpLeftHip), aspect),
                                                   equalised(r.kp(core::kpRightHip), aspect));
        if (midS.valid && midH.valid) {
            v = core::angleFromVertical(midS, midH);
            ok = std::isfinite(v);
        }
        break;
    }
    case core::JointAngle::LeftElbow:
        ok = threePoint(r, core::kpLeftShoulder, core::kpLeftElbow, core::kpLeftWrist, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::RightElbow:
        ok = threePoint(r, core::kpRightShoulder, core::kpRightElbow, core::kpRightWrist,
                        minConfidence, aspect, &v);
        break;
    case core::JointAngle::LeftShoulder:
        ok = threePoint(r, core::kpLeftElbow, core::kpLeftShoulder, core::kpLeftHip, minConfidence,
                        aspect, &v);
        break;
    case core::JointAngle::RightShoulder:
        ok = threePoint(r, core::kpRightElbow, core::kpRightShoulder, core::kpRightHip,
                        minConfidence, aspect, &v);
        break;
    case core::JointAngle::Neck: {
        const core::Keypoint midS = core::midpoint(equalised(r.kp(core::kpLeftShoulder), aspect),
                                                   equalised(r.kp(core::kpRightShoulder), aspect));
        const core::Keypoint midH = core::midpoint(equalised(r.kp(core::kpLeftHip), aspect),
                                                   equalised(r.kp(core::kpRightHip), aspect));
        if (usable(r, core::kpNose, minConfidence) && midS.valid && midH.valid) {
            v = core::angleBetween(equalised(r.kp(core::kpNose), aspect), midS, midH);
            ok = std::isfinite(v);
        }
        break;
    }
    case core::JointAngle::LeftAnkle:
        ok = threePoint(r, core::kpLeftKnee, core::kpLeftAnkle, core::kpLeftFootIndex,
                        minConfidence, aspect, &v);
        break;
    case core::JointAngle::RightAnkle:
        ok = threePoint(r, core::kpRightKnee, core::kpRightAnkle, core::kpRightFootIndex,
                        minConfidence, aspect, &v);
        break;
    }
    if (!ok) return false;
    if (out) *out = v;
    return true;
}

void JointAngleCalculator::compute(core::PoseResult &result)
{
    core::PoseConfig cfg;
    compute(result, cfg, 1.0f);
}

void JointAngleCalculator::compute(core::PoseResult &result, const core::PoseConfig &config,
                                   float aspect)
{
    result.validAngles = 0;
    const float minConf = std::max(kMinConfidence, config.confidenceThreshold * 0.8f);

    for (int i = 0; i < core::kAngleCount; ++i) {
        const auto angle = static_cast<core::JointAngle>(i);
        if (angle == core::JointAngle::Neck && !config.enableNose) continue;
        float v = 0.0f;
        if (computeOne(result, angle, minConf, aspect, &v)) result.setAngle(angle, v);
    }
    // 鼻未启用时颈部角度不可用，属预期行为（P3 有对应开关说明）
}

} // namespace pose
