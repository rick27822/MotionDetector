// core/SyntheticBody.h — 演示用合成人体（Mock 数据源）
//
// 采集与推理 SDK 未随仓库交付，M0~M2 阶段按文档「Mock 先行」约定：
// CameraManager 用本类绘制合成画面，MockPoseEstimator 用本类生成「检测结果」。
// 两者使用同一时间基与同一套关节几何，因此骨架叠加与画面严格对齐。
// 接入真实 SDK 后删除本文件即可，接口层不受影响。
#pragma once

#include "types.h"

#include <QVector>

namespace core {
namespace demo {

class SyntheticBody
{
public:
    static constexpr float kThigh = 0.155f;
    static constexpr float kShin = 0.155f;
    static constexpr float kTorso = 0.200f;
    static constexpr qint64 kPeriodMs = 4200;

    /// 填充 33 个关键点（归一化坐标）。侧视机位：人物面朝 +x，深蹲时膝盖前移。
    static void fillKeypoints(QVector<Keypoint> &out, qint64 tMs,
                              float centerX = 0.46f, float ankleY = 0.905f);

    /// 下蹲进度 0（站直）~1（蹲底）。
    static float squatPhase(qint64 tMs);

    /// 参考真值膝角（几何反算，用于单测对照）。
    static float referenceKneeAngle(qint64 tMs);
};

} // namespace demo
} // namespace core
