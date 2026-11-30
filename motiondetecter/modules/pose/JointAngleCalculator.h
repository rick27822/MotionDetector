// modules/pose/JointAngleCalculator.h —— 关节角度计算（张在庆）
//
// 输入 PoseResult（归一化坐标），输出 12 个角度通道，写入 PoseResult::angles。
// UI 的 P1 HUD 与 P5 曲线共用同一份角度，保证「角度与 HUD 一致」。
//
// 坐标口径：归一化坐标的 x 与 y 量纲不同（x×W、y×H），直接算角度会在非正方形画面里失真。
// 因此计算前把 x 乘以 aspect(=W/H) 还原成像素空间的等比坐标——角度含义就是「画面里看到的夹角」。
#pragma once

#include "core/types.h"

namespace pose {

class JointAngleCalculator
{
public:
    /// 按配置计算全部角度（会覆盖 result.angles / validAngles）。
    /// aspect = 画面宽/高；<=0 时按 1.0 处理（正方形，仅用于自检）。
    static void compute(core::PoseResult &result, const core::PoseConfig &config,
                        float aspect = 1.0f);

    /// 便捷重载：使用默认置信度阈值、正方形坐标。
    static void compute(core::PoseResult &result);

    /// 单通道计算，失败返回 false 且不修改 out。
    static bool computeOne(const core::PoseResult &result, core::JointAngle angle,
                           float minConfidence, float aspect, float *out);

    /// 默认角度置信度门槛（关键点低于此值不参与计算）。
    static constexpr float kMinConfidence = 0.35f;
};

} // namespace pose
