#pragma once
#include "app/AppState.h"
#include <QImage>
#include <QElapsedTimer>
#include <QThread>
#include <opencv2/core/mat.hpp>
#include <optional>

namespace pose { class PoseWorker; }
namespace ui {
// GUI-thread coordinator: one inference in flight and one latest source frame.
class PosePipeline : public QObject {
    Q_OBJECT
public:
    explicit PosePipeline(QObject *parent = nullptr);
    ~PosePipeline() override;
    void start(const UiConfig &, const QString &modelPath, bool synthetic);
    void stop();
    void interruptSource();
    void submit(const cv::Mat &, const QString &captureSession, qint64 frame, qint64 ms);
    bool ready() const { return m_ready; }
    bool loading() const { return m_loading; }
    bool synthetic() const { return m_synthetic; }
    QString backendName() const { return m_backend; }
    QString status() const { return m_status; }
    quint64 droppedFrames() const { return m_dropped; }
signals:
    void stateChanged();
    void modelLoadFinished(bool ready);
    void sourceStarted(const QString &captureSession);
    void sourceEnded();
    void resultReady(const core::PoseResult &, const QImage &, const QString &captureSession);
private:
    struct Frame { cv::Mat bgr; QString session; qint64 id, ms; quint64 epoch; qint64 receivedAt; };
    QElapsedTimer m_clock;
    QThread m_thread;
    pose::PoseWorker *m_worker;
    std::optional<Frame> m_pending;
    quint64 m_epoch = 0, m_dropped = 0;
    bool m_ready = false, m_loading = false, m_busy = false, m_synthetic = false;
    QString m_backend, m_session, m_status = "姿态服务未启动";
    void dispatch();
};
}
