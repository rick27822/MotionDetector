// core/Mat.h — 统一帧格式
//
// 文档 §2 规定帧格式为 cv::Mat(BGR)。本仓库交付环境未安装 OpenCV，
// 因此这里提供等价的轻量实现 core::Mat：
//   * 内存布局与 cv::Mat 一致（BGR888、行优先、stride 可对齐）
//   * 用 shared_ptr 承载缓冲区，帧跨线程只传递 shared_ptr（零拷贝）
//   * 提供 toImage()/fromImage() 与 cv::Mat 的互转位置（见 FrameAdapter）
// 接入真实采集/推理 SDK 时，只需在 FrameAdapter 中把 core::Mat 与 cv::Mat
// 互换（文档 §3：SDK 封装在实现内部，不暴露到接口层）。
#pragma once

#include <QImage>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace core {

class Mat
{
public:
    Mat() = default;
    Mat(int width, int height)
        : m_width(width), m_height(height)
    {
        if (width > 0 && height > 0) {
            m_stride = width * 3;
            m_buffer = std::make_shared<std::vector<uchar>>(size_t(m_stride) * size_t(height), 0);
        }
    }

    bool empty() const { return !m_buffer || m_width <= 0 || m_height <= 0; }
    int width() const { return m_width; }
    int height() const { return m_height; }
    int stride() const { return m_stride; }
    qsizetype byteCount() const { return qsizetype(m_stride) * qsizetype(m_height); }

    uchar *data() { return m_buffer ? m_buffer->data() : nullptr; }
    const uchar *data() const { return m_buffer ? m_buffer->data() : nullptr; }

    /// 深拷贝一份可写副本（仅跨模块边界或需要长期持有时使用）。
    Mat clone() const
    {
        Mat m(width(), height());
        if (!empty() && !m.empty())
            std::copy(m_buffer->begin(), m_buffer->end(), m.data());
        return m;
    }

    /// 用于绘制的 QImage 视图（深拷贝，保证生命周期独立于帧缓冲）。
    QImage toImage() const
    {
        if (empty()) return QImage();
        const QImage view(data(), m_width, m_height, m_stride, QImage::Format_BGR888);
        return view.copy();
    }

    static Mat fromImage(const QImage &image)
    {
        if (image.isNull()) return Mat();
        const QImage bgr = image.convertToFormat(QImage::Format_BGR888);
        Mat m(bgr.width(), bgr.height());
        if (m.empty()) return Mat();
        for (int y = 0; y < bgr.height(); ++y)
            std::memcpy(m.data() + qsizetype(y) * m.stride(),
                        bgr.constScanLine(y), size_t(bgr.width()) * 3);
        return m;
    }

private:
    int m_width = 0;
    int m_height = 0;
    int m_stride = 0;
    std::shared_ptr<std::vector<uchar>> m_buffer;
};

/// 只读帧引用：跨线程传递的唯一形式（禁止拷贝像素）。
using MatPtr = std::shared_ptr<const Mat>;
using MutableMatPtr = std::shared_ptr<Mat>;

} // namespace core
