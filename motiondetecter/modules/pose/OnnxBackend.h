// modules/pose/OnnxBackend.h —— 真模型推理后端（ONNX Runtime，YOLOv8-pose 布局）
//
// 输入：core::Mat（BGR888）任意尺寸
// 输出：33 槽位关键点，其中 COCO-17 对应的 17 个有效，其余（手指/脚趾/嘴/内外眼角）保持 invalid
//
// 依赖：运行期需要 onnxruntime.dll（放在 exe 同目录或 PATH），编译期只需要 C API 头。
#pragma once

#include "IPoseBackend.h"

#include <QString>
#include <memory>

namespace pose {

class OnnxBackend : public IPoseBackend
{
public:
    explicit OnnxBackend(QString modelPath, QString runtimePath = {});
    ~OnnxBackend() override;

    QString name() const override { return QStringLiteral("onnx-yolov8-pose"); }

    bool load(const core::PoseConfig &config, QString *error) override;
    void unload() override;
    bool ready() const override { return m_ready; }

    bool infer(const core::Mat &frame, qint64 timestampMs,
               QVector<core::Keypoint> *out) override;

    /// Explicit environment override, then bundled/project resources.
    static QString defaultModelPath();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    QString m_modelPath;
    QString m_runtimePath;
    core::PoseConfig m_config;
    bool m_ready = false;
};

} // namespace pose
