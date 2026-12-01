// modules/pose/PoseWorker.h —— 推理线程实现（私有）
#pragma once

#include "core/Mat.h"
#include "core/types.h"

#include <QObject>
#include <QQueue>
#include <QVector>
#include <memory>

namespace pose {

class IPoseBackend;

/// 有界帧队列（容量 2）：推理跟不上采集时丢弃最旧帧，避免 UI 延迟累积。
class PoseWorker : public QObject
{
    Q_OBJECT

public:
    explicit PoseWorker(QObject *parent = nullptr);
    ~PoseWorker() override;

    // UI integration calls these only on the worker thread. No implicit fallback.
    bool configureBackend(const core::PoseConfig &, const QString &modelPath,
                          bool synthetic, QString &error, const QString &runtimePath = {});
    QString backendName() const;
    void resetTracking();
    void unloadBackend();
    core::PoseResult estimateFrame(const core::MatPtr &frame, qint64 timestampMs) {
        return estimate(frame, timestampMs);
    }

public slots:
    void initialize();
    void setConfig(const core::PoseConfig &config);
    void submit(core::MatPtr frame, qint64 timestampMs);
    void drain();

signals:
    void poseReady(const core::PoseResult &result);
    void statsUpdated(const core::PoseStats &stats);
    /// 推理后端选择结果；error 非空表示回退到内置后端的原因。
    void backendSelected(const QString &name, const QString &error);

private:
    core::PoseResult estimate(const core::MatPtr &frame, qint64 timestampMs);
    void publishStats();

    static constexpr int kQueueCapacity = 2;

    core::PoseConfig m_config;
    std::unique_ptr<IPoseBackend> m_backend;

    QQueue<QPair<core::MatPtr, qint64>> m_queue;
    bool m_drainScheduled = false;

    QVector<core::Keypoint> m_prev;
    bool m_hasPrev = false;

    int m_frameId = 0;
    quint64 m_dropped = 0;
    QVector<double> m_inferHistory;
    double m_lastEmitMs = 0.0;
};

} // namespace pose
