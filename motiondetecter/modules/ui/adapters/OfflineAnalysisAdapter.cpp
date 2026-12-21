#include "OfflineAnalysisAdapter.h"
#include "../../../../modules/analysis/AnalysisEngine.h"

namespace ui {
AnalysisViewData OfflineAnalysisAdapter::analyze(const QVector<core::AngleSample> &samples) const {
    std::vector<motion::PoseResult> poses;
    poses.reserve(samples.size());
    for (const auto &sample : samples) {
        motion::PoseResult pose;
        pose.sessionId="ui-offline-series";
        pose.timestampMs=sample.t;
        auto angle = [&](core::JointAngle joint) {
            return motion::AngleSample{sample.angle(joint),sample.hasAngle(joint)};
        };
        pose.leftKnee=angle(core::JointAngle::LeftKnee);
        pose.rightKnee=angle(core::JointAngle::RightKnee);
        pose.leftHip=angle(core::JointAngle::LeftHip);
        pose.rightHip=angle(core::JointAngle::RightHip);
        pose.trunk=angle(core::JointAngle::Trunk);
        pose.leftElbow=angle(core::JointAngle::LeftElbow);
        pose.rightElbow=angle(core::JointAngle::RightElbow);
        poses.push_back(pose);
    }
    motion::AnalysisConfig config;
    config.exercise = m_exercise;
    config.standingDeg = motion::topAngle(m_exercise);
    config.bottomDeg = motion::bottomAngle(m_exercise);
    const auto response=motion::AnalysisEngine(config).analyze(poses);
    AnalysisViewData view;
    view.simulated=false; // Describes the algorithm; input provenance is stored separately.
    if (!response.result.ok()) {
        view.error=QString::fromStdString(response.result.message);
        return view;
    }
    const auto &metrics=response.metrics;
    view.valid=metrics.valid;
    view.maximum=metrics.kneeMaxDeg;
    view.rom=metrics.kneeRomDeg;
    view.speedAvailable=metrics.angularSpeedAvailable;
    view.peakSpeed=metrics.peakAngularSpeedDegPerSec;
    view.symmetryAvailable=metrics.symmetryAvailable;
    view.symmetryPercent=metrics.symmetryScore*100;
    view.scoreAvailable=metrics.qualityScoreAvailable;
    view.scorePercent=metrics.qualityScore*10;
    view.repetitions=metrics.cycles.size();
    view.ruleVersion=QString::fromStdString(metrics.ruleVersion);
    view.grade=view.scoreAvailable ? QString::fromStdString(metrics.grade) : "未评分";
    return view;
}
}
