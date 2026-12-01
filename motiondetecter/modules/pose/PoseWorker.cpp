#include "PoseWorker.h"

#include "JointAngleCalculator.h"
#include "OnnxBackend.h"
#include "SyntheticBackend.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QtMath>

namespace pose {

PoseWorker::PoseWorker(QObject *parent) : QObject(parent) {}

PoseWorker::~PoseWorker() = default;

void PoseWorker::resetTracking()
{
    m_prev.clear();
    m_hasPrev = false;
    m_queue.clear();
    m_frameId = 0;
    m_inferHistory.clear();
}
void PoseWorker::unloadBackend()
{
    resetTracking();
    m_backend.reset();
}

bool PoseWorker::configureBackend(const core::PoseConfig &config, const QString &modelPath,
                                  bool synthetic, QString &error, const QString &runtimePath)
{
    resetTracking();
    m_config = config;
    m_backend.reset();
    if (synthetic) m_backend = std::make_unique<SyntheticBackend>();
    else m_backend = std::make_unique<OnnxBackend>(modelPath, runtimePath);
    if (!m_backend->load(config, &error)) {
        m_backend.reset();
        return false;
    }
    return true;
}
QString PoseWorker::backendName() const { return m_backend ? m_backend->name() : QString(); }

void PoseWorker::initialize()
{
    m_config = core::PoseConfig::defaults();

    // 有模型文件就用真模型（ONNX），否则回退到内置合成后端。
    // 换其它模型时，只要实现 IPoseBackend 并在这里创建即可。
    const QString modelPath = OnnxBackend::defaultModelPath();
    if (!modelPath.isEmpty() && QFileInfo::exists(modelPath)) {
        auto onnx = std::make_unique<OnnxBackend>(modelPath);
        QString error;
        if (onnx->load(m_config, &error)) {
            m_backend = std::move(onnx);
            emit backendSelected(m_backend->name(), QString());
            return;
        }
        emit backendSelected(QStringLiteral("synthetic"), error);
    }

    m_backend = std::make_unique<SyntheticBackend>();
    m_backend->load(m_config, nullptr);
    emit backendSelected(m_backend->name(), QString());
}

void PoseWorker::setConfig(const core::PoseConfig &config)
{
    if (config.model != m_config.model) {
        m_hasPrev = false;
        if (m_backend) m_backend->load(config, nullptr);
    }
    m_config = config;
}

void PoseWorker::submit(core::MatPtr frame, qint64 timestampMs)
{
    if (!frame) return;
    if (m_queue.size() >= kQueueCapacity) {
        m_queue.dequeue();
        ++m_dropped;
    }
    m_queue.enqueue(qMakePair(frame, timestampMs));
    if (!m_drainScheduled) {
        m_drainScheduled = true;
        QMetaObject::invokeMethod(this, "drain", Qt::QueuedConnection);
    }
}

void PoseWorker::drain()
{
    if (m_queue.isEmpty()) {
        m_drainScheduled = false;
        return;
    }
    const auto item = m_queue.dequeue();
    const core::PoseResult result = estimate(item.first, item.second);
    emit poseReady(result);
    publishStats();

    if (!m_queue.isEmpty()) {
        QMetaObject::invokeMethod(this, "drain", Qt::QueuedConnection);
    } else {
        m_drainScheduled = false;
    }
}

core::PoseResult PoseWorker::estimate(const core::MatPtr &frame, qint64 timestampMs)
{
    core::PoseResult result;
    result.timestampMs = timestampMs;
    result.frameId = ++m_frameId;
    result.modelName = core::poseModelName(m_config.model);
    result.keypointCount = m_config.keypointPreset;

    QElapsedTimer timer;
    timer.start();

    QVector<core::Keypoint> raw;
    const bool ok = m_backend && m_backend->ready() && frame
                    && m_backend->infer(*frame, timestampMs, &raw)
                    && raw.size() == core::kKeypointCount;

    result.inferenceMs = float(qMax<qint64>(1, timer.elapsed()));
    m_lastEmitMs = double(result.inferenceMs);
    if (!ok) {
        // A lost person breaks temporal interpolation; don't resurrect an old skeleton.
        m_prev.clear();
        m_hasPrev = false;
        return result;
    }

    result.keypoints = raw;

    const float alpha = qBound(0.05f, m_config.smoothingAlpha, 1.0f);
    for (int i = 0; i < result.keypoints.size(); ++i) {
        core::Keypoint &kp = result.keypoints[i];

        if (m_hasPrev && m_prev.size() == result.keypoints.size()) {
            const core::Keypoint &prev = m_prev[i];
            if (prev.valid && kp.valid) {
                // EMA 平滑：alpha 越小越平滑，对应 P3「平滑系数」滑块
                kp.x = alpha * kp.x + (1.0f - alpha) * prev.x;
                kp.y = alpha * kp.y + (1.0f - alpha) * prev.y;
            } else if (!kp.valid && m_config.interpolateMissing && prev.valid) {
                // 低置信度插值补全：沿用上一帧位置，避免骨架闪烁
                kp.x = prev.x;
                kp.y = prev.y;
                kp.confidence = prev.confidence * 0.85f;
                kp.valid = true;
            }
        }

        if (!m_config.keypointEnabled(i)) kp.valid = false;
        if (kp.confidence < m_config.confidenceThreshold) kp.valid = false;
    }

    const float aspect = (frame && frame->height() > 0)
                             ? float(frame->width()) / float(frame->height())
                             : 1.0f;
    JointAngleCalculator::compute(result, m_config, aspect);

    bool any = false;
    for (const auto &kp : result.keypoints) any = any || kp.valid;
    result.detected = any;

    m_prev = result.keypoints;
    m_hasPrev = true;
    return result;
}

void PoseWorker::publishStats()
{
    core::PoseStats stats;
    stats.droppedFrames = int(m_dropped);
    stats.queueDepth = m_queue.size();

    m_inferHistory.push_back(m_lastEmitMs);
    if (m_inferHistory.size() > 30) m_inferHistory.removeFirst();

    if (!m_inferHistory.isEmpty()) {
        double sum = 0.0;
        for (double v : m_inferHistory) sum += v;
        stats.avgInferenceMs = float(sum / m_inferHistory.size());
        stats.fps = stats.avgInferenceMs > 0.0 ? 1000.0 / stats.avgInferenceMs : 0.0;
    }
    emit statsUpdated(stats);
}

} // namespace pose
