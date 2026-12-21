#include "PosePipeline.h"
#include "modules/pose/PoseWorker.h"
#include "modules/pose/PoseResources.h"
#include <limits>

namespace ui {
PosePipeline::PosePipeline(QObject *parent) : QObject(parent), m_worker(new pose::PoseWorker) {
    m_clock.start();
    m_thread.setObjectName("LivePoseWorker");
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}
PosePipeline::~PosePipeline() {
    ++m_epoch;
    m_pending.reset();
    m_thread.quit();
    // Finish the active inference before deleting its receiver/buffers.
    m_thread.wait();
}
void PosePipeline::stop() {
    Q_ASSERT(QThread::currentThread() == thread());
    m_ready = false;
    m_loading = false;
    m_backend.clear();
    m_status = "姿态服务已停止";
    interruptSource();
    QMetaObject::invokeMethod(m_worker, [worker=m_worker] { worker->unloadBackend(); }, Qt::QueuedConnection);
    emit stateChanged();
}
void PosePipeline::interruptSource() {
    ++m_epoch;
    m_pending.reset();
    m_session.clear();
    emit sourceEnded();
    QMetaObject::invokeMethod(m_worker, [worker=m_worker] { worker->resetTracking(); }, Qt::QueuedConnection);
}
void PosePipeline::start(const UiConfig &uiConfig, const QString &modelPath, bool synthetic) {
    stop();
    const auto epoch = m_epoch;
    m_synthetic = synthetic;
    m_loading = true;
    m_dropped = 0;
    m_status = synthetic ? "正在启动合成姿态（不识别人像）…" : "正在加载 YOLOv8-pose ONNX…";
    emit stateChanged();
    auto config = core::PoseConfig::defaults();
    config.useGpu = false;
    config.confidenceThreshold = uiConfig.confidence;
    config.smoothingAlpha = uiConfig.smoothing;
    config.interpolateMissing = uiConfig.interpolate;
    config.enableNose = uiConfig.nose;
    config.threads = uiConfig.threads;
    config.keypointMask = 0;
    // Keep the COCO head slots for detection; body selection controls the actual mask.
    for (int i = 0; i < core::kKeypointCount; ++i)
        if (i <= 10 ? (i != core::kpNose || config.enableNose)
                    : uiConfig.enabledPoints.contains(core::keypointName(i)))
            config.keypointMask |= 1ull << i;
    const auto runtimePath = pose::runtimeResourcePath(uiConfig.poseRuntimePath, modelPath);
    QMetaObject::invokeMethod(m_worker, [this, worker=m_worker, config, modelPath, runtimePath, synthetic, epoch] {
        QString error;
        const bool loaded = worker->configureBackend(config, modelPath, synthetic, error, runtimePath);
        QMetaObject::invokeMethod(this, [this, loaded, error, synthetic, epoch] {
            if (epoch != m_epoch) return;
            m_ready = loaded;
            m_loading = false;
            m_backend = loaded ? (synthetic ? "synthetic" : "onnx-yolov8-pose · CPU") : QString();
            m_status = loaded ? (synthetic ? "合成姿态已就绪 · 不识别人像" : "YOLOv8-pose · CPU 已就绪")
                              : "模型加载失败：" + error;
            emit stateChanged();
            emit modelLoadFinished(loaded);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}
void PosePipeline::submit(const cv::Mat &bgr, const QString &session, qint64 id, qint64 ms) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!m_ready || bgr.empty() || bgr.type() != CV_8UC3 || session.isEmpty() || id < 0 ||
        id > std::numeric_limits<int>::max() || ms < 0) return;
    if (session != m_session) {
        ++m_epoch;
        m_session = session;
        m_pending.reset();
        QMetaObject::invokeMethod(m_worker, [worker=m_worker] { worker->resetTracking(); }, Qt::QueuedConnection);
        emit sourceStarted(session);
    }
    if (m_pending) ++m_dropped;
    m_pending = Frame{bgr, session, id, ms, m_epoch, m_clock.elapsed()};
    dispatch();
}
void PosePipeline::dispatch() {
    if (!m_ready || m_busy || !m_pending) return;
    auto frame = std::move(*m_pending);
    m_pending.reset();
    m_busy = true;
    QMetaObject::invokeMethod(m_worker, [this, worker=m_worker, frame] {
        // The cv::Mat keeps the published source pixels alive; copy only in this worker.
        auto *owner = new cv::Mat(frame.bgr);
        QImage image(static_cast<const uchar *>(owner->data), owner->cols, owner->rows,
                     owner->step, QImage::Format_BGR888,
                     [](void *ptr) { delete static_cast<cv::Mat *>(ptr); }, owner);
        const auto mat = std::make_shared<const core::Mat>(core::Mat::fromImage(image));
        auto result = worker->estimateFrame(mat, frame.ms);
        result.frameId = int(frame.id);
        QMetaObject::invokeMethod(this, [this, frame, image, result]() mutable {
            m_busy = false;
            if (frame.epoch == m_epoch && m_ready && frame.session == m_session) {
                result.modelName = m_backend;
                if (m_clock.elapsed()-frame.receivedAt > 500) {
                    result.detected = false;
                    result.validAngles = 0;
                    result.keypoints.clear();
                }
                emit resultReady(result, image, frame.session);
            }
            dispatch();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}
}
