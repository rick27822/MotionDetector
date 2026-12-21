#pragma once
#include "core/types.h"
#include <QWidget>
namespace ui {
class ChartView : public QWidget {
    Q_OBJECT
  public:
    explicit ChartView(QWidget *parent = nullptr);
    void setSamples(const QVector<core::AngleSample> &samples, const QVector<bool> &observed = {});
    void setPosition(qint64 position, int sampleIndex = -1);
    int highlightedSampleIndex() const { return m_highlightedIndex; }
    void setFirstChannel(core::JointAngle channel) { m_first = channel; update(); }
    void setSecondChannel(core::JointAngle channel);
    qint64 position() const {
        return m_position;
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

  private:
    QVector<core::AngleSample> m_samples;
    QVector<bool> m_observed;
    qint64 m_position = 0;
    int m_highlightedIndex = -1;
    core::JointAngle m_first = core::JointAngle::LeftKnee;
    core::JointAngle m_second = core::JointAngle::RightKnee;
    QRectF plotRect() const;
  signals:
    void seekRequested(qint64 position);
};
} // namespace ui
