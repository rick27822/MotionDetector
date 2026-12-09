#pragma once
#include "core/types.h"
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
    QStringList enabledPoints = {"左肩", "右肩", "左肘", "右肘", "左腕", "右腕",
                                 "左髋", "右髋", "左膝", "右膝", "左踝", "右踝"};
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, UiConfig &, QString &error);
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
    QString deviceId = "iphone", deviceName = "iPhone 15 Pro";
    bool connected = true, detecting = true, recording = false;
    bool realtimeInput = false;
    bool cameraInput = false, cameraStreaming = false;
    bool captureRecording = false;
    QString cameraName, cameraDetail;
    QString poseStatus = "姿态服务未启动";
    bool showSkeleton = true, showAngles = true;
    QString sessionId = "sample-042";
    QVector<DemoSession> sessions;
  signals:
    void configChanged();
    void deviceChanged();
    void detectionChanged();
    void cameraChanged();
    void poseChanged();
    void sessionsChanged();
    void sessionChanged();
};
} // namespace ui
