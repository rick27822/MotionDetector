// modules/pose/IPoseBackend.h —— 推理后端接口（内部使用，不属于对外契约）
//
// 目的：把「模型怎么跑」和「结果怎么后处理」拆开。
//   * 现在：SyntheticBackend（内置合成人体，可运行、可联调，不需要模型文件）
//   * 接真模型：新增 OnnxBackend / TfLiteBackend，实现同样 4 个方法，PoseWorker 不用改。
//
// 后端只负责「一帧 → 33 个原始关键点」，置信度过滤、EMA、角度计算都在 PoseWorker 里，
// 因此换模型不会改变输出语义。
#pragma once

#include "core/Mat.h"
#include "core/types.h"

#include <QString>
#include <QVector>

namespace pose {

class IPoseBackend
{
public:
    virtual ~IPoseBackend() = default;

    /// 后端名（日志/调试用），例如 "synthetic" / "movenet-onnx"。
    virtual QString name() const = 0;

    /// 加载模型。失败时写 error 并返回 false。
    virtual bool load(const core::PoseConfig &config, QString *error) = 0;
    virtual void unload() = 0;
    virtual bool ready() const = 0;

    /// 单帧推理：输出固定 core::kKeypointCount 个原始关键点（归一化坐标，未过滤）。
    /// 返回 false 表示本帧无结果（例如模型未就绪）。
    virtual bool infer(const core::Mat &frame, qint64 timestampMs,
                       QVector<core::Keypoint> *out) = 0;
};

} // namespace pose
