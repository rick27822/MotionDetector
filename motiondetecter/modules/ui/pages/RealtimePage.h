#pragma once
#include "app/AppState.h"
#include "modules/ui/adapters/CameraStream.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/VideoView.h"
#include "modules/ui/controllers/RealtimeController.h"
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QWidget>
namespace ui {
class RealtimePage : public QWidget {
    Q_OBJECT
  public:
    RealtimePage(AppState *, DetectionController *, RealtimeController *, QWidget *parent = nullptr);
    VideoView *video;
    CameraStream *camera;
    void connectCamera(bool phone, int deviceIndex = 0);
    void disconnectCamera();
    bool openVideoFile(const QString &path);
    bool cameraSelected() const { return m_sampleIndex < -1; }
    void selectPoseOnly();
    void setInferencePreview(bool enabled);
    void presentPoseFrame(const QImage &, const QString &captureSession, qint64 frame, qint64 ms);
  signals:
    void sourceChangeRequested(bool cameraInput);
    void cameraModeChanged(bool live);
    void captureSourceChanged(const QString &source);
    void physicalCaptureStarting();
    void openRecordingRequested(const QString &path);

  private:
    AppState *m_state;
    RealtimeController *m_realtime;
    QLabel *m_hintTitle, *m_hintText, *m_repCount, *m_sourceNote;
    QComboBox *m_source, *m_exercise;
    QProgressBar *m_kneeProgress, *m_confidenceProgress;
    QPushButton *m_detect, *m_record;
    QLabel *m_confidence, *m_countRule;
    QVector<QLabel *> m_angleLabels;
    QVector<QPair<core::JointAngle, QLabel *>> m_angleValues;
    QVector<core::PoseResult> m_samples;
    int m_sampleIndex = -1;
    int m_pcIndex = 0;
    bool m_started = false;
    bool m_inferencePreview = false;
    bool m_cameraFrame = false, m_recordingCamera = false, m_recordPending = false;
    QLabel *m_recordResult;
    QString m_phoneHost, m_captureSession;
    QString m_videoPath;
    bool m_openingVideoFile = false;
    QImage m_pairing;
    QWidget *m_hintCard;
    qint64 m_frameId = -1, m_frameTime = -1;
    void toggleCamera();
    void applyCaptureSettings();
    void refreshRecordButton();
    void refresh();
};
} // namespace ui
