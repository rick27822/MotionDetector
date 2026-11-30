#pragma once
#include "../../../contracts/IAnalysisProvider.h"
namespace ui {
class OfflineAnalysisAdapter final : public IAnalysisProvider {
public:
    AnalysisViewData analyze(const QVector<core::AngleSample> &) const override;
};
}
