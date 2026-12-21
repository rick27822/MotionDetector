#pragma once
#include "app/AppState.h"
#include "contracts/IAnalysisProvider.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QJsonArray>
#include <QHash>
#include <memory>
namespace ui {
class SessionDataService;
class SettingsController : public QObject {
    Q_OBJECT
  public:
    SettingsController(AppState *, QString directory, QObject *parent = nullptr);
    bool apply(const UiConfig &config);
    QString error() const {
        return m_error;
    }
    QString configFile() const;
    void setFailSave(bool fail) {
        m_fail = fail;
    }

  private:
    AppState *m_state;
    QString m_directory, m_error;
    bool m_fail = false;
  signals:
    void feedback(const QString &, bool success);
};
class DeviceController : public QObject {
    Q_OBJECT
  public:
    explicit DeviceController(AppState *, QObject *parent = nullptr);
    void connectDevice(const QString &id);
    void disconnectDevice();
    void refresh();
    void setFailConnection(bool b) {
        m_fail = b;
    }
    bool busy() const {
        return m_busy;
    }

  private:
    AppState *m_state;
    bool m_busy = false, m_fail = false;
    int m_generation = 0;
  signals:
    void busyChanged(bool);
    void feedback(const QString &, bool);
};
class DetectionController : public QObject {
    Q_OBJECT
  public:
    explicit DetectionController(AppState *, QObject *parent = nullptr);
    void setRealtimeMode(bool enabled = true) { m_realtimeMode = enabled; }
    bool realtimeMode() const { return m_realtimeMode; }
    void toggleDetection();
    void toggleRecording();
    void stop();
    qint64 recordingMs() const;
    void setFailRecording(bool fail) {
        m_fail = fail;
    }

  private:
    AppState *m_state;
    QElapsedTimer m_clock;
    QTimer m_tick;
    bool m_fail = false, m_realtimeMode = false;
  signals:
    void elapsedChanged(qint64);
    void sampleRecorded(qint64 duration);
    void feedback(const QString &, bool);
};
class SessionController : public QObject {
    Q_OBJECT
  public:
    SessionController(AppState *, QString directory, QObject *parent = nullptr);
    ~SessionController() override;
    void select(const QString &id);
    void togglePlayback();
    void seek(qint64 t);
    void setRate(double rate);
    void addRecorded(qint64 duration);
    void setFailExport(bool fail) {
        m_failExport = fail;
    }
    bool exportSample(const QString &path, bool csv);
    bool importAngles(const QString &path);
    void importRecording(const QString &path, const QString &sourceKind = "external-unverified",
                         const QJsonArray &poses = {}, const QJsonObject &context = {});
    void beginRecording(const QString &id, const QString &sourceKind, const QJsonObject &context);
    void archivePose(const core::PoseResult &, const QString &captureSession);
    void finishRecording(const QString &id, const QString &path);
    void flushRecordings();
    bool settlingRecordings() const { return !m_recordings.isEmpty(); }
    bool exportReport(const QString &path, const QString &format);
    core::PoseResult poseForFrame(qint64 frame, qint64 captureMs) const;
    struct PlaybackPose {
        core::PoseResult pose;
        bool interpolated = false;
    };
    PlaybackPose playbackPoseForFrame(qint64 frame, qint64 captureMs) const;
    QJsonObject anglesForFrame(qint64 frame, qint64 captureMs) const;
    int recordingFrameIndex(qint64 frame) const { return m_currentFrameRows.value(frame, -1); }
    bool historyReady() const { return m_historyReady; }
    const DemoSession *current() const;
    AnalysisViewData analysis() const;
    bool scoreCurrent(const QJsonObject &rule);
    QJsonObject scoringRule() const;
    bool exportScores(const QString &path);
    qint64 position() const {
        return m_position;
    }
    bool playing() const {
        return m_playing;
    }
    double rate() const {
        return m_rate;
    }
    QString loadError() const {
        return m_loadError;
    }
    void setEmpty();
    void restoreSamples();

  private:
    void acceptDocument(const QJsonObject &, bool activate);
    void activate(const QString &id);
    void submitRecording(const QString &id);
    struct RecordingBuffer {
        QString path, sourceKind;
        QJsonObject context;
        QJsonArray poses;
        bool overflow = false;
    };
    SessionDataService *m_data;
    quint64 m_selectionRequest = 0;
    bool m_historyReady = false;
    QHash<qint64, QJsonObject> m_currentPoses, m_currentFrames;
    QVector<qint64> m_currentPoseFrames;
    QHash<qint64, int> m_currentFrameRows;
    QHash<QString, std::shared_ptr<RecordingBuffer>> m_recordings;
    void saveDemoSessions();
    QVector<DemoSession> m_seed;
    AppState *m_state;
    QString m_directory, m_loadError;
    QTimer m_timer;
    QElapsedTimer m_tick;
    qint64 m_position = 3300;
    bool m_playing = false, m_failExport = false;
    double m_rate = 1.;
  signals:
    void archiveImported(const QString &id);
    void exportFinished(const QString &path, bool success);
    void scoringFinished(const QString &id, bool success);
    void positionChanged(qint64, qint64);
    void playbackChanged(bool);
    void feedback(const QString &, bool);
};
} // namespace ui
