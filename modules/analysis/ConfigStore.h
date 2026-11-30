#pragma once
#include <QJsonObject>
#include <QString>
namespace motion {
enum class ConfigStatus { Ok, NotFound, InvalidData, UnsupportedVersion, IoError, Busy };
struct ConfigResult {
    ConfigStatus status = ConfigStatus::Ok;
    QString message;
    bool ok() const { return status == ConfigStatus::Ok; }
};
// Proposed versioned storage envelope. No dependency on either team's core/types.h.
class ConfigStore {
    QString directory_;
    ConfigResult writeLocked(const QJsonObject& value) const;
public:
    explicit ConfigStore(QString directory);
    QString configPath() const;
    ConfigResult load(QJsonObject& out) const;
    ConfigResult save(const QJsonObject& value) const;
    ConfigResult update(const QJsonObject& patch) const;
    // Recovery must be explicit. Unsupported future versions are never overwritten.
    ConfigResult reset(bool recoverInvalid = false) const;
    static QJsonObject defaults();
    static ConfigResult validate(const QJsonObject& value);
};
}
