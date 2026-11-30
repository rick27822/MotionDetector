// modules/pose/IPoseEstimator.h —— 推理模块对外契约（张在庆 提供，陈柯睿 消费）
//
// 约定（文档 §2/§3.3）：
//   * 输入 core::MatPtr（BGR 帧），输出 core::PoseResult（归一化关键点 + 关节角度）；
//   * 异步推理：submitFrame 立即返回，结果通过 poseReady 信号回到 UI；
//   * 内部为有界队列，满了丢弃最旧帧（丢帧计数见 stats().droppedFrames）。
#pragma once

#include "core/Mat.h"
#include "core/types.h"

#include <QObject>
#include <QString>

namespace pose {

class IPoseEstimator : public QObject
{
    Q_OBJECT

public:
    explicit IPoseEstimator(QObject *parent = nullptr) : QObject(parent) {}
    ~IPoseEstimator() override = default;

    virtual bool loadModel(const core::PoseConfig &config) = 0;
    virtual void unloadModel() = 0;
    virtual bool isModelLoaded() const = 0;

    virtual core::PoseConfig config() const = 0;
    virtual void applyConfig(const core::PoseConfig &config) = 0;

    virtual void submitFrame(core::MatPtr frame, qint64 timestampMs) = 0;

    virtual core::PoseStats stats() const = 0;

signals:
    void poseReady(const core::PoseResult &result);
    void modelStateChanged(bool loaded, const QString &modelName);
    void statsUpdated(const core::PoseStats &stats);
    void errorOccurred(const QString &message);
};

} // namespace pose

Q_DECLARE_INTERFACE(pose::IPoseEstimator, "mocap.pose.IPoseEstimator/1.0")
