#pragma once
#include "../../../contracts/IAnalysisProvider.h"
#include "../../../../modules/analysis/Exercise.h"
namespace ui {
class OfflineAnalysisAdapter final : public IAnalysisProvider {
public:
    explicit OfflineAnalysisAdapter(motion::Exercise exercise = motion::Exercise::Squat) : m_exercise(exercise) {}
    AnalysisViewData analyze(const QVector<core::AngleSample> &) const override;
private:
    motion::Exercise m_exercise;
};
}
