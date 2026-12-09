#pragma once
#include "../core/types.h"
namespace ui {
struct AnalysisViewData {
    bool valid = false, simulated = true;
    bool speedAvailable = false, symmetryAvailable = false, scoreAvailable = false;
    quint64 repetitions = 0;
    double maximum = 0, rom = 0, peakSpeed = 0, symmetryPercent = 0, scorePercent = 0;
    QString grade, error, ruleVersion;
    QJsonObject scoring;
};
class IAnalysisProvider {
  public:
    virtual ~IAnalysisProvider() = default;
    virtual AnalysisViewData analyze(const QVector<core::AngleSample> &samples) const = 0;
};
} // namespace ui
