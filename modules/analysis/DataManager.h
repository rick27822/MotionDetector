#pragma once
#include "IDataManager.h"
#include "ConfigStore.h"
#include "SessionStore.h"
namespace motion {
// Compatibility implementation for the existing personal IDataManager contract.
// UI code using the team's core types should consume SessionStore directly.
class DataManager final : public IDataManager {
    SessionStore sessions_;
    ConfigStore configs_;
    mutable StoreResult last_;
public:
    explicit DataManager(const QString& directory);
    StoreResult lastError() const { return last_; }
    Result saveSession(const SessionRecord&) override;
    std::vector<SessionRecord> listSessions() const override;
    Result loadSession(const std::string&,SessionRecord&) const override;
    Result saveConfig(const AppConfig&) override;
    AppConfig loadConfig() const override;
    Result resetConfig() override;
    Result exportCsv(const std::string&,const std::string&) const override;
    Result exportReport(const std::string&,const std::string&,ReportFormat) const override;
};
}
