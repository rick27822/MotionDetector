// modules/pose/SyntheticBackend.h —— 内置合成人体后端（占位推理实现）
//
// 存在的意义：在真实模型文件/运行时到位之前，让整条链路（采集 → 推理线程 → poseReady）
// 可以真实运行、可以联调、可以测时序与帧率。输出语义与真模型完全一致：
// 33 个归一化关键点 + 置信度 + 偶发丢点。
//
// 接入真模型时：新增一个 IPoseBackend 实现（如 OnnxBackend），在 PoseWorker::initialize()
// 里替换 new SyntheticBackend 即可，其余代码不动。
#pragma once

#include "IPoseBackend.h"

#include <random>

namespace pose {

class SyntheticBackend : public IPoseBackend
{
public:
    SyntheticBackend();

    QString name() const override { return QStringLiteral("synthetic"); }

    bool load(const core::PoseConfig &config, QString *error) override;
    void unload() override;
    bool ready() const override { return m_ready; }

    bool infer(const core::Mat &frame, qint64 timestampMs,
               QVector<core::Keypoint> *out) override;

private:
    bool m_ready = false;
    core::PoseConfig m_config;
    std::mt19937 m_rng{20261016u};
    std::normal_distribution<float> m_jitter{0.0f, 0.0016f};
};

} // namespace pose
