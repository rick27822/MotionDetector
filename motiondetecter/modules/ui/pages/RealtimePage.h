#pragma once
#include "app/AppState.h"
#include "modules/ui/adapters/CameraStream.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/VideoView.h"
#include "modules/ui/controllers/RealtimeController.h"
#include <QComboBox>
#include <QCheckBox>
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
    bool openVideoFile(const QString &path, bool useOnnx = false);
    bool recordingPending() const { return m_recordPending; }
    void finishCapturePreparation(bool ready);
    bool cameraSelected() const { return m_sampleIndex < -1; }
    void selectPoseOnly();
    void setInferencePreview(bool enabled);
    void presentPoseFrame(const QImage &, const QString &captureSession, qint64 frame, qint64 ms);
  signals:
    void sourceChangeRequested(bool cameraInput);
    void cameraModeChanged(bool live);
    void captureSourceChanged(const QString &source);
    void capturePreparationRequested();
    void previewOnlyRequested();
    void openRecordingRequested(const QString &path);

  private:
    AppState *m_state;
    RealtimeController *m_realtime;
    QLabel *m_hintTitle, *m_hintText, *m_repCount, *m_sourceNote;
    QComboBox *m_source, *m_exercise;
    QCheckBox *m_useOnnx;
    QProgressBar *m_kneeProgress, *m_confidenceProgress;
    QPushButton *m_detect, *m_record, *m_replaceVideo;
    QLabel *m_confidence, *m_countRule;
    QVector<QLabel *> m_angleLabels;
    QVector<QPair<core::JointAngle, QLabel *>> m_angleValues;
    QVector<core::PoseResult> m_samples;
    int m_sampleIndex = -1;
    int m_pcIndex = 0;
    bool m_started = false, m_preparingCapture = false;
    bool m_inferencePreview = false;
    bool m_cameraFrame = false, m_recordingCamera = false, m_recordPending = false;
    QLabel *m_recordResult;
    QString m_phoneHost, m_captureSession;
    QString m_videoPath, m_recordDirectory, m_pendingRecordDirectory;
    QImage m_pairing;
    qint64 m_frameId = -1, m_frameTime = -1;
    void chooseVideoFile();
    bool selectVideoFile(const QString &path);
    void switchSource(int source);
    void setSourceNote(const QString &status);
    void toggleCamera();
    void startCapture(bool useOnnx);
    void startCamera();
    void applyCaptureSettings();
    void refreshRecordButton();
    void refresh();
};
} // namespace ui
