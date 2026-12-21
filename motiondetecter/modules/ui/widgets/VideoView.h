#pragma once
#include "core/types.h"
#include <QImage>
#include <QWidget>
namespace ui {
class VideoView : public QWidget {
    Q_OBJECT
  public:
    explicit VideoView(bool playback = false, QWidget *parent = nullptr);
    void setSourceNote(const QString &note) { m_sourceNote = note; update(); }
    void setPose(const core::PoseResult &pose);
    const core::PoseResult &pose() const { return m_pose; }
    void setOverlay(bool skeleton, bool angles);
    void setAvailable(bool available);
    void setMirror(bool mirror);
    void setPlaying(bool playing);
    void setPosition(qint64 position, qint64 duration);
    static core::PoseResult referencePose();
    QRectF imageRect() const;
    QPointF mapPoint(const QPointF &) const;
    void setCover(bool cover);
    void setFocusAngles(core::JointAngle primary, core::JointAngle companion) {
        m_primaryAngle = primary;
        m_companionAngle = companion;
        update();
    }
    void setReferenceImageEnabled(bool enabled);
    void setCameraMode(bool enabled);
    void showCameraImage(const QImage &image, bool qr = false);
    void showCameraStatus(const QString &message);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

  private:
    QImage m_image;
    QImage m_cameraImage;
    QString m_cameraStatus;
    bool m_cameraMode = false, m_qr = false;
    QString m_sourceNote;
    core::PoseResult m_pose;
    core::JointAngle m_primaryAngle = core::JointAngle::LeftKnee;
    core::JointAngle m_companionAngle = core::JointAngle::RightHip;
    bool m_reference = true;
    bool m_playback = false, m_skeleton = true, m_angles = true, m_available = true,
         m_mirror = false, m_playing = false, m_cover = true;
    qint64 m_position = 0, m_duration = 12573;
  signals:
    void playRequested();
};
} // namespace ui
