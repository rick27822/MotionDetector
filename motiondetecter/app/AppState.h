#pragma once
#include "core/types.h"
#include "../../modules/analysis/Exercise.h"
#include <QJsonObject>
#include <QObject>
namespace ui {
enum class PageId { Realtime, Devices, DetectionConfig, Playback, Analysis, Settings };
struct UiConfig {
    float confidence = .50f, smoothing = .60f;
    bool interpolate = true, nose = false, mirror = false;
    bool adaptiveQuality = true;
    QString networkProtocol = "WebRTC";
    QString resolution = "1920 × 1080";
    int fps = 30, threads = 4;
    QString storagePath;
    QString poseModelPath, poseRuntimePath;
    // OpenAI-compatible endpoint used by the optional AI action advisor.
    QString aiApiKey;
    QString aiBaseUrl = "https://api.openai.com/v1";
    QString aiModel = "gpt-4o-mini";
    QStringList enabledPoints = {"左肩", "右肩", "左肘", "右肘", "左腕", "右腕",
                                 "左髋", "右髋", "左膝", "右膝", "左踝", "右踝"};
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, UiConfig &, QString &error);
    bool samePoseSettings(const UiConfig &other) const {
        return confidence == other.confidence && smoothing == other.smoothing &&
               interpolate == other.interpolate && nose == other.nose && threads == other.threads &&
               poseModelPath == other.poseModelPath && poseRuntimePath == other.poseRuntimePath &&
               enabledPoints == other.enabledPoints;
    }
};
struct DemoSession {
    QString id, name, date, status = "样例会话";
    qint64 durationMs = 12573;
    QVector<core::AngleSample> samples;
    QVector<bool> observedSamples;
    bool synthetic = true;
    bool archived = false, loaded = true;
    QString sourceKind, videoPath;
    QJsonObject document;
    motion::Exercise exercise = motion::Exercise::Squat;
    QString sourceLabel() const {
        if (sourceKind == "real-capture") return "实拍采集";
        if (sourceKind == "synthetic" || synthetic) return "合成样例";
        return "外部文件 · 来源未核验";
    }
};
class AppState : public QObject {
    Q_OBJECT
  public:
    explicit AppState(QObject *parent = nullptr) : QObject(parent) {}
    UiConfig config;
    motion::Exercise exercise = motion::Exercise::Squat;
    QString deviceId, deviceName;
    bool connected = false, detecting = false, recording = false;
    bool realtimeInput = false;
    bool cameraInput = false, cameraStreaming = false;
    bool captureRecording = false;
    bool captureSettingsLocked = false;
    QString cameraName, cameraDetail;
    QString poseStatus = "等待启动姿态服务";
    bool showSkeleton = true, showAngles = true;
    QString sessionId;
    QVector<DemoSession> sessions;
  signals:
    void exerciseChanged();
    void configChanged();
    void deviceChanged();
    void detectionChanged();
    void cameraChanged();
    void captureSettingsLockChanged();
    void poseChanged();
    void sessionsChanged();
    void sessionChanged();
};
} // namespace ui
