#include "ChartView.h"
#include "modules/ui/theme/Theme.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
namespace ui {
ChartView::ChartView(QWidget *p) : QWidget(p) {
    setMinimumHeight(155);
    setMouseTracking(true);
    setAccessibleName("关节角度时间曲线，点击定位视频时间");
    setToolTip("曲线按有效识别结果绘制；未识别到人体或数据中断时断开，孤立采样显示为点。");
}
void ChartView::setSamples(const QVector<core::AngleSample> &s, const QVector<bool> &observed) {
    m_samples = s;
    m_observed = observed.size() == s.size() ? observed : QVector<bool>{};
    m_highlightedIndex = -1;
    update();
}
void ChartView::setPosition(qint64 t, int sampleIndex) {
    m_position = t;
    m_highlightedIndex = sampleIndex >= 0 && sampleIndex < m_samples.size() ? sampleIndex : -1;
    update();
}
void ChartView::setSecondChannel(core::JointAngle c) {
    m_second = c;
    update();
}
QRectF ChartView::plotRect() const {
    return QRectF(40, 20, qMax(1, width() - 58), qMax(1, height() - 54));
}
void ChartView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    auto r = plotRect();
    const double ymin = 0, ymax = 180;
    auto y = [&](double v) { return r.bottom() - (v - ymin) / (ymax - ymin) * r.height(); };
    for (int i = 0; i < 5; i++) {
        double v = ymin + (ymax - ymin) * i / 4.;
        p.setPen(QColor("#303640"));
        p.drawLine(QPointF(r.left(), y(v)), QPointF(r.right(), y(v)));
        p.setPen(Muted);
        p.drawText(QRectF(0, y(v) - 8, 30, 16), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(v, 'f', 0) + "°");
    }
    const bool anyAngles = std::any_of(m_samples.cbegin(), m_samples.cend(), [this](const auto &s) {
        return (s.hasAngle(m_first) && std::isfinite(s.angle(m_first))) ||
               (s.hasAngle(m_second) && std::isfinite(s.angle(m_second)));
    });
    if (!anyAngles) {
        p.setPen(Muted);
        p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap,
                   m_samples.isEmpty() ? "暂无角度数据" : "该片段没有有效角度，请确认录制时已启用姿态识别");
        return;
    }
    qint64 end = qMax<qint64>(1, m_samples.last().t);
    auto x = [&](qint64 t) { return r.left() + double(t) / end * r.width(); };
    for (int i = 0; i < 4; i++) {
        qint64 t = end * i / 3;
        p.setPen(Muted);
        const auto time = QString::number(t / 1000., 'f', i ? 1 : 0) + "s";
        const auto offset = qBound(r.left(), x(t) - p.fontMetrics().horizontalAdvance(time) / 2.,
                                   qMax(r.left(), width() - 4. - p.fontMetrics().horizontalAdvance(time)));
        p.drawText(QPointF(offset, r.bottom() + 22), time);
    }
    p.save();
    p.setClipRect(r.adjusted(-1, -2, 1, 2));
    for (int series = 0; series < 2; series++) {
        core::JointAngle channel = series == 0 ? m_first : m_second;
        QPainterPath path;
        bool active = false;
        qint64 previousTime = -1;
        QVector<QPointF> points;
        for (int index = 0; index < m_samples.size(); ++index) {
            if (!m_observed.isEmpty() && !m_observed[index]) continue;
            const auto &s = m_samples[index];
            float v = s.angle(channel);
            if (!s.hasAngle(channel) || !std::isfinite(v)) {
                active = false;
                continue;
            }
            QPointF pt(x(s.t), y(v));
            if (active && s.t - previousTime <= 500)
                path.lineTo(pt);
            else
                path.moveTo(pt);
            active = true;
            previousTime = s.t;
            points.append(pt);
        }
        p.setPen(QPen(series == 0                           ? Cyan
                      : m_second == core::JointAngle::Trunk ? Orange
                                                            : SecondarySeries,
                      2, series == 0 ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        // moveTo alone has no visible stroke; sparse/isolated observations must
        // remain visible even when no pair can be connected.
        p.setBrush(p.pen().color());
        for (const auto &point : points) p.drawEllipse(point, 1.5, 1.5);
    }
    qint64 clamped = qBound<qint64>(qint64(0), m_position, end);
    p.setPen(QPen(QColor("#8E550B"), 1, Qt::DashLine));
    p.drawLine(QPointF(x(clamped), r.top()), QPointF(x(clamped), r.bottom()));
    auto it = std::upper_bound(m_samples.begin(), m_samples.end(), clamped,
                               [](qint64 t, const auto &s) { return t < s.t; });
    if (it != m_samples.begin()) --it;
    else it = m_samples.end();
    // Several encoded frames can round to the same UI millisecond. The decoder's
    // source-frame identity, not a rounded-time search, selects the actual marker.
    if (m_highlightedIndex >= 0) it = m_samples.begin() + m_highlightedIndex;
    if (it != m_samples.end() && it->hasAngle(m_first)) {
        QPointF pt(x(it->t), y(it->angle(m_first)));
        p.setPen(QPen(Qt::white, 1.4));
        p.setBrush(Cyan);
        p.drawEllipse(pt, 4, 4);
        p.restore();
        const auto angle = QString::number(it->angle(m_first), 'f', 0) + "°";
        const auto textWidth = p.fontMetrics().horizontalAdvance(angle);
        p.setPen(Qt::white);
        const auto offset = pt.x() + textWidth + 12 > width() ? -textWidth - 8 : 8;
        p.drawText(pt + QPointF(offset, pt.y() >= r.top() + 18 ? -9 : 18), angle);
        return;
    }
    p.restore();
}
void ChartView::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && !m_samples.isEmpty()) {
        auto r = plotRect();
        emit seekRequested(qBound<qint64>(
            qint64(0), qRound64((e->position().x() - r.left()) / r.width() * m_samples.last().t),
            m_samples.last().t));
    }
}
} // namespace ui
