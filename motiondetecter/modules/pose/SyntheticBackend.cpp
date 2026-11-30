#include "SyntheticBackend.h"

#include "core/SyntheticBody.h"

#include <QThread>

namespace pose {

SyntheticBackend::SyntheticBackend() = default;

bool SyntheticBackend::load(const core::PoseConfig &config, QString *error)
{
    m_config = config;
    m_rng.seed(20261016u);
    m_ready = true;
    Q_UNUSED(error)
    return true;
}

void SyntheticBackend::unload()
{
    m_ready = false;
}

bool SyntheticBackend::infer(const core::Mat &frame, qint64 timestampMs,
                             QVector<core::Keypoint> *out)
{
    Q_UNUSED(frame)
    if (!m_ready || !out) return false;

    // 模拟真实模型耗时：MoveNet 最轻、HRNet 最重；用 GPU 后约降低 1/3。
    // 真实后端里这一段是实际的 forward()，不需要 sleep。
    int costMs = 6;
    switch (m_config.model) {
    case core::PoseModel::MoveNet:   costMs = 6; break;
    case core::PoseModel::BlazePose: costMs = 9; break;
    case core::PoseModel::HRNet:     costMs = 16; break;
    }
    if (m_config.useGpu) costMs = qMax(3, costMs * 2 / 3);
    QThread::msleep(ulong(costMs));

    out->resize(core::kKeypointCount);
    core::demo::SyntheticBody::fillKeypoints(*out, timestampMs);

    // 检测噪声：真实模型也有抖动，放在后端，后处理（EMA）照常工作。
    // x 的噪声按 H/W 缩放，保证像素空间的抖动幅度与原来一致。
    constexpr float kAspectFix = 720.0f / 1280.0f;
    for (auto &kp : *out) {
        kp.x = core::clampf(kp.x + m_jitter(m_rng) * kAspectFix, 0.0f, 1.0f);
        kp.y = core::clampf(kp.y + m_jitter(m_rng), 0.0f, 1.0f);
    }
    return true;
}

} // namespace pose
