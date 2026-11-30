// modules/pose/PoseEngine.h —— IPoseEstimator 的默认实现（线程封装）
#pragma once

#include "IPoseEstimator.h"

#include <QThread>

namespace pose {

class PoseWorker;

class PoseEngine : public IPoseEstimator
{
    Q_OBJECT

public:
    explicit PoseEngine(QObject *parent = nullptr);
    ~PoseEngine() override;

    bool loadModel(const core::PoseConfig &config) override;
    void unloadModel() override;
    bool isModelLoaded() const override { return m_loaded; }

    core::PoseConfig config() const override { return m_config; }
    void applyConfig(const core::PoseConfig &config) override;

    void submitFrame(core::MatPtr frame, qint64 timestampMs) override;

    core::PoseStats stats() const override { return m_stats; }

    /// 当前推理后端名（"onnx-yolov8-pose" / "synthetic"），未初始化时为空。
    QString backendName() const { return m_backendName; }

private:
    void ensureWorker();

    QThread *m_thread = nullptr;
    PoseWorker *m_worker = nullptr;
    core::PoseConfig m_config = core::PoseConfig::defaults();
    core::PoseStats m_stats;
    bool m_loaded = false;
    QString m_backendName;
};

} // namespace pose
